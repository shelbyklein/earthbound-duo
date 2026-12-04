// Android glue: owns the emulation thread, blits both screens into their
// Surfaces, plays audio through AAudio and forwards input from Java.
#include <jni.h>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <sched.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <vector>
#include "engine.h"
#include "gl_present.h"
#include "launcher_art.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "ebthor", __VA_ARGS__)

namespace {

std::mutex gLock;                 // guards the engine
std::mutex gWinLock[2];           // guards each window (0 top, 1 bottom)
ebt::Engine* gEngine = nullptr;
ANativeWindow* gWin[2] = {nullptr, nullptr};   // 0 = top (game), 1 = bottom (companion)
std::thread gThread;
std::atomic<bool> gRun{false}, gPaused{false};
AAudioStream* gAudio = nullptr;
const int kRate = 48000, kFramesPerTick = kRate / 60;
void raisePriority();
void pinToCores(int first, int last);
void screenShift(int which, int& dx, int& dy);

// Integer-upscale src into the window buffer (nearest), letting the compositor
// do the final fit. Keeps pixels crisp without a GL dependency.
std::atomic<int> gPresentOk[2], gPresentFail[2], gBufW[2], gBufH[2];
std::atomic<int> gGameFrames{0};   // game frames run (fast-forward runs more than one per refresh)
std::atomic<int> gPresentMaxUs{0}, gLatencyMaxUs{0}, gLateFrames{0};   // worst copy-to-screen time; worst vsync-to-shown time

void present(int which, ANativeWindow* win, const uint32_t* src, int w, int h, int scale,
             const uint8_t* fixed = nullptr, int shiftX = 0, int shiftY = 0) {
  if (!win) return;
  int bw = w * scale, bh = h * scale;
  // Always set size *and* pixel format once per window. Checking only the size missed
  // the case where the surface already had our size (the lower panel at 1236x1080):
  // the format then stayed at the 16-bit default, and writing 32-bit pixels into it
  // garbled both screens and overran the buffer.
  static ANativeWindow* configured[2] = {nullptr, nullptr};
  if (configured[which] != win || ANativeWindow_getWidth(win) != bw || ANativeWindow_getHeight(win) != bh) {
    ANativeWindow_setBuffersGeometry(win, bw, bh, WINDOW_FORMAT_RGBX_8888);
    tagColourSpace(win);
    configured[which] = win;
  }
  ANativeWindow_Buffer buf;
  if (ANativeWindow_lock(win, &buf, nullptr) != 0) { gPresentFail[which]++; return; }
  if (buf.format != WINDOW_FORMAT_RGBX_8888 && buf.format != WINDOW_FORMAT_RGBA_8888) {
    ANativeWindow_unlockAndPost(win);   // never write 32-bit pixels into another format
    configured[which] = nullptr;
    gPresentFail[which]++;
    return;
  }
  gPresentOk[which]++; gBufW[which] = buf.width; gBufH[which] = buf.height;
  int cw = buf.width < bw ? buf.width : bw, chh = buf.height < bh ? buf.height : bh;
  // Build each enlarged row once in local memory, then copy it into its `scale`
  // destination rows. Screen buffers are only ever written (reading them back is slow
  // and unreliable), and the per-pixel work drops by the scale factor.
  thread_local std::vector<uint32_t> line;
  if ((int)line.size() < cw) line.resize(cw);
  auto rgbx = [](uint32_t p) { return 0xff000000u | ((p & 0xff) << 16) | (p & 0xff00) | ((p >> 16) & 0xff); };
  if (fixed && (shiftX || shiftY)) {
    // Sub-pixel scrolling: scrolling layers are sampled `shift` screen pixels further
    // on; text windows and the party's sprites (fixed) stay put. Where the shifted
    // sample lands on a fixed pixel, the scenery under it is hidden, so the unshifted
    // scenery pixel stands in (at most one game pixel out).
    int lastF = -1, lastS = -1;
    for (int oy = 0; oy < chh; oy++) {
      int fr = oy / scale, sr = (oy + shiftY + scale * 64) / scale - 64;   // floor division, any sign
      if (sr >= h) sr = h - 1;
      if (sr < 0) sr = 0;
      if (fr != lastF || sr != lastS) {
        const uint32_t* fp = src + fr * w; const uint8_t* ff = fixed + fr * w;
        const uint32_t* sp = src + sr * w; const uint8_t* sf = fixed + sr * w;
        // Each game column covers `scale` screen pixels: the first scale-rem of them
        // sample column fc+base, the rest fc+base+1 (base, rem: floor split of shiftX).
        int base = (shiftX + scale * 64) / scale - 64, split = scale - (shiftX - base * scale);
        auto clampc = [&](int v) { return v < 0 ? 0 : v >= w ? w - 1 : v; };
        for (int fc = 0, ox = 0; ox < cw; fc++) {
          int s0 = clampc(fc + base), s1 = clampc(fc + base + 1);
          int f0 = clampc(fc);
          uint32_t keep = fp[f0];
          uint32_t a = rgbx(ff[f0] || sf[s0] ? keep : sp[s0]);
          uint32_t b = rgbx(ff[f0] || sf[s1] ? keep : sp[s1]);
          for (int k = 0; k < scale && ox < cw; k++, ox++) line[ox] = k < split ? a : b;
        }
        lastF = fr; lastS = sr;
      }
      memcpy((uint8_t*)buf.bits + (size_t)oy * buf.stride * 4, line.data(), (size_t)cw * 4);
    }
    ANativeWindow_unlockAndPost(win);
    return;
  }
  for (int sy = 0; sy * scale < chh; sy++) {
    const uint32_t* s = src + sy * w;
    for (int x = 0; x < cw; x += scale) {
      uint32_t p = s[x / scale];   // 0x00RRGGBB -> memory order R,G,B,X
      uint32_t q = 0xff000000u | ((p & 0xff) << 16) | (p & 0xff00) | ((p >> 16) & 0xff);
      for (int k = 0; k < scale && x + k < cw; k++) line[x + k] = q;
    }
    for (int k = 0; k < scale && sy * scale + k < chh; k++)
      memcpy((uint8_t*)buf.bits + (size_t)(sy * scale + k) * buf.stride * 4, line.data(), (size_t)cw * 4);
  }
  ANativeWindow_unlockAndPost(win);
}

void openAudio() {
  AAudioStreamBuilder* b = nullptr;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
  AAudioStreamBuilder_setSampleRate(b, kRate);
  AAudioStreamBuilder_setChannelCount(b, 2);
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  if (AAudioStreamBuilder_openStream(b, &gAudio) == AAUDIO_OK) {
    AAudioStream_setBufferSizeInFrames(gAudio, kFramesPerTick * 4);
    AAudioStream_requestStart(gAudio);
  } else {
    gAudio = nullptr;
  }
  AAudioStreamBuilder_delete(b);
}

// Latest finished frame, handed from the emulation thread to the render thread.
struct Frame { std::vector<uint32_t> px; std::vector<uint8_t> fixed; int sx = 0, sy = 0; int w = 0, h = 0; int64_t vsync = 0; };
std::mutex gFrameLock;
std::condition_variable gFrameCv;
Frame gFrame[2];          // released for the screens at the current refresh
Frame gPending[2];        // emulated during this refresh interval, released at the next
bool gFrameNew = false, gHavePending = false;
std::thread gRenderThread;

// Presenting can block on the compositor (ANativeWindow_lock waits for a free
// buffer), so it runs on its own thread and never holds up emulation or audio.
// The bottom screen is handed off on a thread of its own, with its own GL context: its
// window can make a hand-off wait 20-30 ms when its picture changes several frames
// running, and that wait must never hold up the top screen. Only the newest bottom
// picture is kept; one that is still waiting is replaced.
std::mutex gBottomLock;
std::condition_variable gBottomCv;
Frame gBottomNext;
bool gBottomNew = false;
std::thread gBottomThread;

// Idle dimming for the lower panel. Android dims only one of the Thor's panels for a window
// (both share a display group and so a single brightness override), so the companion's
// picture itself is darkened: on an OLED a darker pixel is a dimmer, cooler, less worn one.
std::atomic<bool> gBottomDim{false};

void bottomLoop() {
  pinToCores(3, 6);
  Frame local;
  std::vector<uint32_t> lastBottom;
  ANativeWindow* lastBottomWin = nullptr;
  int lastOx = -1, lastOy = -1;
  bool lastDim = false;
  std::vector<uint32_t> dimmed;
  GlPresenter gl;
  while (gRun) {
    {
      std::unique_lock<std::mutex> b(gBottomLock);
      gBottomCv.wait_for(b, std::chrono::milliseconds(100), [] { return gBottomNew || !gRun; });
      if (!gBottomNew && gBottomDim.load() == lastDim) continue;
      if (gBottomNew) std::swap(local, gBottomNext);
      gBottomNew = false;
    }
    if (local.px.empty()) continue;
    int ox, oy;
    screenShift(1, ox, oy);
    std::lock_guard<std::mutex> g(gWinLock[1]);
    // The bottom screen often does not change between frames: skip identical ones.
    bool dim = gBottomDim.load();
    if (gWin[1] == lastBottomWin && local.px == lastBottom && ox == lastOx && oy == lastOy && dim == lastDim) continue;
    const uint32_t* px = local.px.data();
    if (dim) {   // about a quarter of each colour: roughly 5% of the light
      dimmed.resize(local.px.size());
      for (size_t i = 0; i < local.px.size(); i++) {
        uint32_t p = local.px[i];
        dimmed[i] = (p & 0xFF000000u) | ((p >> 2) & 0x003F3F3Fu);
      }
      px = dimmed.data();
    }
    if (gl.present(1, gWin[1], px, local.w, local.h, 3, nullptr, 0, 0, ox, oy)) { if (gWin[1]) gPresentOk[1]++; }
    else present(1, gWin[1], px, local.w, local.h, 3);
    lastDim = dim;
    lastBottom = local.px;
    lastBottomWin = gWin[1];
    lastOx = ox; lastOy = oy;
  }
}

void renderLoop() {
  raisePriority();
  pinToCores(3, 6);
  gBottomThread = std::thread(bottomLoop);
  Frame local[2];
  GlPresenter gl;
  while (gRun) {
    {
      std::unique_lock<std::mutex> f(gFrameLock);
      gFrameCv.wait_for(f, std::chrono::milliseconds(100), [] { return gFrameNew || !gRun; });
      if (!gFrameNew) continue;
      gFrameNew = false;
      std::swap(local[0], gFrame[0]);
      std::swap(local[1], gFrame[1]);
    }
    {
      std::lock_guard<std::mutex> b(gBottomLock);
      std::swap(gBottomNext, local[1]);
      gBottomNew = true;
    }
    gBottomCv.notify_one();
    std::lock_guard<std::mutex> g(gWinLock[0]);
    auto p0 = std::chrono::steady_clock::now();
    // GPU scaling when available (far cheaper), the CPU copy otherwise.
    int tox, toy;
    screenShift(0, tox, toy);
    if (gl.present(0, gWin[0], local[0].px.data(), local[0].w, local[0].h, 4, local[0].fixed.data(), local[0].sx, local[0].sy, tox, toy)) { if (gWin[0]) gPresentOk[0]++; }
    else present(0, gWin[0], local[0].px.data(), local[0].w, local[0].h, 4, local[0].fixed.data(), local[0].sx, local[0].sy);
    if (local[0].vsync) {   // on time = posted early enough to be shown at the next refresh
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      int64_t lateUs = ((int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec - local[0].vsync) / 1000;
      if (lateUs > gLatencyMaxUs) gLatencyMaxUs = (int)lateUs;
      if (lateUs > 14500) gLateFrames++;
    }
    int us = (int)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - p0).count();
    if (us > gPresentMaxUs) gPresentMaxUs = us;
  }
}

// Screen care (OLED): how long the game picture has stayed nearly still, for the idle
// dimming in Java (a credits roll or a cutscene keeps moving, so it never dims those).
// A sparse grid of the top picture is compared frame to frame.
std::atomic<int64_t> gLastMotionMs{0};
std::atomic<int> gHaptic{0};   // vibration waiting for the app (ebt::Haptic), 0 = none
std::atomic<bool> gRaLoginReq{false};   // the player tapped Sign in (Settings > Achievements)
std::atomic<bool> gImportReq{false};   // the player asked to import a save: the app opens its file chooser
int64_t nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void noteMotion(const uint32_t* px, int w, int h) {
  static std::vector<uint32_t> prev;
  const int step = 8;
  size_t n = (size_t)((w + step - 1) / step) * ((h + step - 1) / step);
  if (prev.size() != n) { prev.assign(n, 0); gLastMotionMs = nowMs(); }
  size_t i = 0, changed = 0;
  for (int y = 0; y < h; y += step)
    for (int x = 0; x < w; x += step, i++) {
      uint32_t c = px[(size_t)y * w + x];
      changed += c != prev[i];
      prev[i] = c;
    }
  if (changed * 100 > n * 3) gLastMotionMs = nowMs();   // over 3% of the picture changed
}

// Pixel shift (OLED): the companion's panels, and on top any window, sprite or HUD that sits
// still for a long time, would wear their outline into the panel, so each screen's whole
// picture moves by up to two pixels, one step every few minutes (the two screens out of step).
void screenShift(int which, int& dx, int& dy) {
  static const int kOrbit[8][2] = {{0, 0}, {1, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 1}, {1, 1}, {2, 0}};
  int k = (int)((nowMs() / (3 * 60 * 1000) + which * 4) % 8);
  dx = kOrbit[k][0]; dy = kOrbit[k][1];
}

void publish(int i, const uint32_t* src, int w, int h) {
  Frame& f = gPending[i];
  f.w = w; f.h = h;
  f.px.assign(src, src + (size_t)w * h);
}

// Display refreshes, posted from Java's Choreographer (one call per vsync).
std::mutex gVsLock;
std::condition_variable gVsCv;
int64_t gVsTime = 0;
uint64_t gVsCount = 0;

// Frame pacing: one game frame per 1/60 s of display time, counted in vsyncs, so
// every frame is shown for the same number of refreshes (no judder while
// scrolling) on a 60 or 120 Hz panel. Audio follows the video clock instead of
// the other way round: each frame produces slightly more or fewer samples to keep
// the device buffer near its target (under 1%, inaudible).
// Launcher art: asked for from Settings, made on a background thread (makeLauncherArt).
std::atomic<bool> gArtReq{false}, gArtCancel{false};

void raisePriority() {   // display-level priority so scheduling hiccups do not cost frames
  if (setpriority(PRIO_PROCESS, gettid(), -8) != 0) setpriority(PRIO_PROCESS, gettid(), -4);
}

// Keep a thread on the fast cores (the Thor: 3-6 performance, 7 prime; 0-2 are the
// efficiency cores, which cannot emulate a frame in time while scrolling).
void pinToCores(int first, int last) {
  cpu_set_t set;
  CPU_ZERO(&set);
  int n = (int)sysconf(_SC_NPROCESSORS_CONF);
  for (int i = first; i <= last && i < n; i++) CPU_SET(i, &set);
  if (first < n) sched_setaffinity(gettid(), sizeof(set), &set);
}

void loop() {
  raisePriority();
  pinToCores(3, 6);
  using clock = std::chrono::steady_clock;
  const int64_t kFrameNs = 1000000000LL / 60;
  std::vector<int16_t> samples((kFramesPerTick + 16) * 2);
  int64_t acc = 0, lastVs = 0;
  uint64_t seen = 0;
  auto statT = clock::now();
  double sumMs = 0, maxMs = 0;
  int statN = 0, statLate = 0;
  while (gRun) {
    if (gPaused) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); lastVs = 0; continue; }
    int64_t vs = 0;
    {
      std::unique_lock<std::mutex> l(gVsLock);
      bool got = gVsCv.wait_for(l, std::chrono::milliseconds(50), [&] { return gVsCount != seen || !gRun; });
      if (got) { seen = gVsCount; vs = gVsTime; }
    }
    if (!gRun) break;
    if (vs) {
      int64_t period = lastVs ? vs - lastVs : kFrameNs;
      lastVs = vs;
      if (period < 4000000 || period > 50000000) period = kFrameNs;   // ignore glitches and long gaps
      acc += period;
      if (acc < kFrameNs - 2000000) continue;   // 120 Hz panel: every other refresh
      acc -= kFrameNs;
      if (acc > kFrameNs) acc = 0;
    }
    // (no vsync for 50 ms, e.g. screen off: just keep going at about 60 Hz)
    // Pipeline: at each refresh, first hand the frame emulated during the last interval
    // to the screens, then emulate the next one. Copying and emulating then each have a
    // whole refresh to themselves (one frame of extra latency, about 16 ms).
    {
      std::lock_guard<std::mutex> f(gFrameLock);
      if (gHavePending) {
        std::swap(gFrame[0], gPending[0]);
        std::swap(gFrame[1], gPending[1]);
        gFrame[0].vsync = vs;
        gHavePending = false;
        gFrameNew = true;
      }
    }
    gFrameCv.notify_one();
    auto t0 = clock::now();
    int n = kFramesPerTick;
    // Headphones unplugged or a Bluetooth headset gone: the stream is disconnected for good,
    // so open a new one (on whatever plays sound now); also retries one that never opened.
    static clock::time_point audioTry = clock::now();
    if (!gPaused && (!gAudio || AAudioStream_getState(gAudio) == AAUDIO_STREAM_STATE_DISCONNECTED) &&
        clock::now() - audioTry > std::chrono::seconds(1)) {
      audioTry = clock::now();
      std::lock_guard<std::mutex> g(gLock);
      if (gAudio) { AAudioStream_close(gAudio); gAudio = nullptr; }
      openAudio();
      if (gAudio) LOGI("audio stream reopened");
    }
    aaudio_stream_state_t st = gAudio ? AAudioStream_getState(gAudio) : AAUDIO_STREAM_STATE_UNINITIALIZED;
    bool audioOn = st == AAUDIO_STREAM_STATE_STARTING || st == AAUDIO_STREAM_STATE_STARTED;
    if (audioOn) {
      int64_t fill = AAudioStream_getFramesWritten(gAudio) - AAudioStream_getFramesRead(gAudio);
      int64_t adj = (kFramesPerTick * 2 - fill) / 64;   // target: two frames buffered
      if (adj > 8) adj = 8;
      if (adj < -8) adj = -8;
      n += (int)adj;
    }
    {
      std::lock_guard<std::mutex> g(gLock);
      // Fast-forward (R1 held): extra game frames before the shown one, as many as fit in
      // the refresh (up to 3 more); their sound is dropped so the music never piles up.
      static double frameMs = 8.0;   // recent cost of one game frame
      auto ms = [&](clock::time_point a) { return std::chrono::duration<double, std::milli>(clock::now() - a).count(); };
      if (gEngine->fastForward()) {
        static std::vector<int16_t> skip((kFramesPerTick + 16) * 2);
        // room for this extra frame and the shown one before the next refresh
        static double hiddenMs = 3.0;   // an unseen frame skips all drawing
        for (int extra = 0; extra < 3 && ms(t0) + hiddenMs + frameMs < 14.0; extra++) {
          auto h0 = clock::now();
          gEngine->runFrame(false);
          gGameFrames++;
          gEngine->audio(skip.data(), kFramesPerTick);
          hiddenMs = hiddenMs * 0.8 + ms(h0) * 0.2;
        }
      }
      auto f0 = clock::now();
      gEngine->runFrame();
      gGameFrames++;
      if (int h = gEngine->ui().takeHaptic()) {   // the app plays the strongest one waiting
        int c = gHaptic.load();
        while (h > c && !gHaptic.compare_exchange_weak(c, h)) {}
      }
      if (gEngine->ui().takeImportRequest()) gImportReq = true;
      if (gEngine->ui().takeArtRequest()) gArtReq = true;
      if (gEngine->achievements().loginWanted()) gRaLoginReq = true;
      { std::string j = gEngine->takeJudderNote(); if (!j.empty()) LOGI("%s", j.c_str()); }
      frameMs = frameMs * 0.8 + ms(f0) * 0.2;
      gEngine->audio(samples.data(), n);
      std::lock_guard<std::mutex> f(gFrameLock);
      publish(0, gEngine->topPixels(), gEngine->topW(), gEngine->topH());
    gPending[0].sx = gEngine->topShiftX4(); gPending[0].sy = gEngine->topShiftY4();
    if (gPending[0].sx || gPending[0].sy)
      gPending[0].fixed.assign(gEngine->topFixed(), gEngine->topFixed() + (size_t)gEngine->topW() * gEngine->topH());
      publish(1, gEngine->bottomPixels(), gEngine->bottomW(), gEngine->bottomH());
      gHavePending = true;
      noteMotion(gEngine->topPixels(), gEngine->topW(), gEngine->topH());
    }
    if (audioOn) {
      aaudio_result_t r = AAudioStream_write(gAudio, samples.data(), n, 0);   // never block the video clock
      if (r < 0) LOGI("audio write failed: %d", (int)r);
    }
    double ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    sumMs += ms; maxMs = ms > maxMs ? ms : maxMs; statN++; statLate += ms > 14.0;
    if (clock::now() - statT > std::chrono::seconds(10)) {   // timing report for tuning
      double te, tc, tu;
      { std::lock_guard<std::mutex> g(gLock); gEngine->takeTimes(te, tc, tu); }
      LOGI("worst parts: emulation %.2f ms, map capture %.2f ms, bottom screen %.2f ms, copy to screens %.2f ms | refresh to ready worst %.2f ms, late frames %d", te, tc, tu,
           gPresentMaxUs.exchange(0) / 1000.0, gLatencyMaxUs.exchange(0) / 1000.0, gLateFrames.exchange(0));
      LOGI("game frames in the last stretch: %d", gGameFrames.exchange(0));
      LOGI("frame cpu avg %.2f ms, max %.2f ms, over 14 ms: %d of %d | presents top %d (fail %d, %dx%d) bottom %d (fail %d, %dx%d)", sumMs / statN, maxMs, statLate, statN,
           gPresentOk[0].exchange(0), gPresentFail[0].exchange(0), gBufW[0].load(), gBufH[0].load(),
           gPresentOk[1].exchange(0), gPresentFail[1].exchange(0), gBufW[1].load(), gBufH[1].load());
      statT = clock::now(); sumMs = maxMs = 0; statN = statLate = 0;
    }
  }
}
}  // namespace

extern "C" {

JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_start(JNIEnv* env, jclass, jstring jrom, jstring jdir) {
  // Already running (the activity was made again, say after a system font or language
  // change): the game carries on as it is, never rebooted to the title.
  if (gRun) { LOGI("start: already running"); return true; }
  const char* rom = env->GetStringUTFChars(jrom, nullptr);
  const char* dir = env->GetStringUTFChars(jdir, nullptr);
  std::ifstream f(rom, std::ios::binary);
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), {});
  bool ok = false;
  {
    std::lock_guard<std::mutex> g(gLock);
    if (!gEngine) gEngine = new ebt::Engine();
    ok = !data.empty() && gEngine->loadRom(data.data(), data.size(), dir);
  }
  env->ReleaseStringUTFChars(jrom, rom);
  env->ReleaseStringUTFChars(jdir, dir);
  if (ok && !gRun) {
    openAudio();
    gRun = true;
    gThread = std::thread(loop);
    gRenderThread = std::thread(renderLoop);
  }
  LOGI("start: %s", ok ? "ok" : "failed");
  return ok;
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_setSurface(JNIEnv* env, jclass, jint which, jobject surface) {
  if (which < 0 || which > 1) return;
  std::lock_guard<std::mutex> g(gWinLock[which]);
  if (gWin[which]) { ANativeWindow_release(gWin[which]); gWin[which] = nullptr; }
  if (surface) gWin[which] = ANativeWindow_fromSurface(env, surface);
  LOGI("setSurface %d -> %p", which, (void*)gWin[which]);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_button(JNIEnv*, jclass, jint button, jboolean down) {
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->setButton(button, down);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_touch(JNIEnv*, jclass, jint x, jint y, jint action) {
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->touch(x, y, action);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_uiAction(JNIEnv*, jclass, jint action) {
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->uiAction((ebt::UiAction)action);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_setPaused(JNIEnv*, jclass, jboolean paused) {
  gPaused = paused;
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine && paused) gEngine->suspend();
  if (gAudio) { if (paused) AAudioStream_requestPause(gAudio); else AAudioStream_requestStart(gAudio); }
}

JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_saveState(JNIEnv* env, jclass, jstring jpath) {
  const char* p = env->GetStringUTFChars(jpath, nullptr);
  bool ok;
  { std::lock_guard<std::mutex> g(gLock); ok = gEngine && gEngine->saveState(p); }
  LOGI("saveState %s: %s", p, ok ? "ok" : "failed");
  env->ReleaseStringUTFChars(jpath, p);
  return ok;
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_dumpFrames(JNIEnv* env, jclass, jstring jdir) {
  const char* d = env->GetStringUTFChars(jdir, nullptr);
  {
    std::lock_guard<std::mutex> g(gLock);
    if (gEngine) {
      std::ofstream(std::string(d) + "/top.raw", std::ios::binary).write((const char*)gEngine->topPixels(), (size_t)gEngine->topW() * gEngine->topH() * 4);
      std::ofstream(std::string(d) + "/bottom.raw", std::ios::binary).write((const char*)gEngine->bottomPixels(), (size_t)gEngine->bottomW() * gEngine->bottomH() * 4);
    }
  }
  LOGI("dumpFrames %s", d);
  env->ReleaseStringUTFChars(jdir, d);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_setDebug(JNIEnv*, jclass, jboolean on) {
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->ui().setDebugTools(on);
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_debugHold(JNIEnv*, jclass, jint button, jint frames) {
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->holdButton(button, frames);
}

JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_loadState(JNIEnv* env, jclass, jstring jpath) {
  const char* p = env->GetStringUTFChars(jpath, nullptr);
  bool ok;
  { std::lock_guard<std::mutex> g(gLock); ok = gEngine && gEngine->loadState(p); }
  LOGI("loadState %s: %s", p, ok ? "ok" : "failed");
  env->ReleaseStringUTFChars(jpath, p);
  return ok;
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_vsync(JNIEnv*, jclass, jlong frameTimeNanos) {
  { std::lock_guard<std::mutex> l(gVsLock); gVsTime = frameTimeNanos; gVsCount++; }
  gVsCv.notify_one();
}

JNIEXPORT void JNICALL Java_com_ebthor_app_Native_setBottomDim(JNIEnv*, jclass, jboolean on) {
  gBottomDim = on;
  gBottomCv.notify_all();
}

JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_takeHaptic(JNIEnv*, jclass) { return gHaptic.exchange(0); }
JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_takeImportRequest(JNIEnv*, jclass) { return gImportReq.exchange(false); }
JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_takeArtRequest(JNIEnv*, jclass) { return gArtReq.exchange(false); }
JNIEXPORT void JNICALL Java_com_ebthor_app_Native_setArtState(JNIEnv*, jclass, jint s) { if (gEngine) gEngine->ui().setArtState(s); }
JNIEXPORT void JNICALL Java_com_ebthor_app_Native_cancelLauncherArt(JNIEnv*, jclass) { gArtCancel = true; }

// Makes hero.gif and logo.gif in dir from the game (a second, silent emulator playing the
// title from power-on). Runs on the caller's thread, kept to the efficiency cores at the
// lowest priority so the game never waits for it; about a minute on the Thor.
JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_makeLauncherArt(JNIEnv* env, jclass, jstring jrom, jstring jdir) {
  if (!gEngine) return false;
  pinToCores(0, 2);
  setpriority(PRIO_PROCESS, gettid(), 19);
  const char* rom = env->GetStringUTFChars(jrom, nullptr);
  const char* dir = env->GetStringUTFChars(jdir, nullptr);
  std::ifstream f(rom, std::ios::binary);
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), {});
  std::string out = dir;
  env->ReleaseStringUTFChars(jrom, rom);
  env->ReleaseStringUTFChars(jdir, dir);
  gArtCancel = false;
  gEngine->ui().artProgress()->store(0);
  gEngine->ui().setArtState(1);
  bool ok = ebt::launcher_art::make(data, out, gEngine->ui().artProgress(), &gArtCancel);
  LOGI("launcher art: %s", ok ? "made" : "failed");
  return ok;
}

// The chosen save file's bytes (null: it could not be read). Returns Engine::importSave's code.
JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_importSave(JNIEnv* env, jclass, jbyteArray data) {
  std::lock_guard<std::mutex> g(gLock);
  if (!gEngine) return 2;
  int code = 3;
  if (data) {
    jsize n = env->GetArrayLength(data);
    std::vector<uint8_t> buf((size_t)n);
    env->GetByteArrayRegion(data, 0, n, (jbyte*)buf.data());
    code = gEngine->importSave(buf.data(), buf.size());
  }
  gEngine->ui().setImportResult(code);
  LOGI("importSave: %d", code);
  return code;
}

// RetroAchievements: the engine queues its web requests; the app sends them and answers.
// A request as {id, url, post data, content type, user agent, "1" for a picture}, or null.
JNIEXPORT jobjectArray JNICALL Java_com_ebthor_app_Native_takeHttpRequest(JNIEnv* env, jclass) {
  ebt::Achievements::Request r;
  {
    std::lock_guard<std::mutex> g(gLock);
    if (!gEngine || !gEngine->achievements().takeRequest(r)) return nullptr;
  }
  jobjectArray out = env->NewObjectArray(6, env->FindClass("java/lang/String"), nullptr);
  std::string f[6] = {std::to_string(r.id), r.url, r.post, r.contentType, r.userAgent, r.image ? "1" : "0"};
  for (int i = 0; i < 6; i++) {
    jstring s = env->NewStringUTF(f[i].c_str());
    env->SetObjectArrayElement(out, i, s);
    env->DeleteLocalRef(s);
  }
  return out;
}

// status < 0: no connection. body: the response (null when there is none).
JNIEXPORT void JNICALL Java_com_ebthor_app_Native_httpDone(JNIEnv* env, jclass, jint id, jint status, jbyteArray body) {
  std::string b;
  if (body) {
    jsize n = env->GetArrayLength(body);
    b.resize((size_t)n);
    env->GetByteArrayRegion(body, 0, n, (jbyte*)&b[0]);
  }
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->achievements().requestDone(id, status, b);
}

// A badge picture, decoded by the app (w = 0: it could not be fetched).
JNIEXPORT void JNICALL Java_com_ebthor_app_Native_httpImage(JNIEnv* env, jclass, jint id, jint w, jint h, jintArray argb) {
  std::vector<uint32_t> px;
  if (argb && w > 0 && h > 0 && env->GetArrayLength(argb) >= w * h) {
    px.resize((size_t)w * h);
    env->GetIntArrayRegion(argb, 0, w * h, (jint*)px.data());
  } else w = h = 0;
  std::lock_guard<std::mutex> g(gLock);
  if (gEngine) gEngine->achievements().imageDone(id, w, h, px.empty() ? nullptr : px.data());
}

JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_takeLoginRequest(JNIEnv*, jclass) { return gRaLoginReq.exchange(false); }

// The player's own account, typed into the app's sign-in dialog. The password is passed on
// to the site once and not kept.
JNIEXPORT void JNICALL Java_com_ebthor_app_Native_raLogin(JNIEnv* env, jclass, jstring juser, jstring jpass) {
  const char* u = env->GetStringUTFChars(juser, nullptr);
  const char* p = env->GetStringUTFChars(jpass, nullptr);
  std::string user(u), pass(p);
  env->ReleaseStringUTFChars(juser, u);
  env->ReleaseStringUTFChars(jpass, p);
  {
    std::lock_guard<std::mutex> g(gLock);
    if (gEngine) gEngine->achievements().login(user, pass);
  }
  std::fill(pass.begin(), pass.end(), '\0');
}

JNIEXPORT jboolean JNICALL Java_com_ebthor_app_Native_beforePlay(JNIEnv*, jclass) { return gEngine && gEngine->ui().beforePlay(); }

JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_stillSeconds(JNIEnv*, jclass) {
  int64_t t = gLastMotionMs.load();
  return t ? (jint)((nowMs() - t) / 1000) : 0;
}

JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_topWidth(JNIEnv*, jclass) { return gEngine ? gEngine->topW() : 256; }
JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_topHeight(JNIEnv*, jclass) { return gEngine ? gEngine->topH() : 224; }
JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_bottomWidth(JNIEnv*, jclass) { return ebt::kBottomW; }
JNIEXPORT jint JNICALL Java_com_ebthor_app_Native_bottomHeight(JNIEnv*, jclass) { return ebt::kBottomH; }

}  // extern "C"
