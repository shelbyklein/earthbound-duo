#import "EBEngineBridge.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <mutex>
#include <pthread.h>
#include <string>
#include <thread>
#include <vector>

#include "engine.h"
extern "C" {
#include "snes.h"
#include "ppu.h"
}

namespace {

constexpr int kSampleRate = 48000;
constexpr int kFramesPerTick = kSampleRate / 60;  // 800 frames per 60 Hz tick
constexpr size_t kAudioRingCapacity = 16384;      // power of two stereo frames (~340 ms)
constexpr size_t kAudioRingMask = kAudioRingCapacity - 1;

// Lock-free single-producer / single-consumer stereo ring buffer (emulation thread -> CoreAudio render thread).
struct AudioRing {
    int16_t buf[kAudioRingCapacity * 2] = {};
    std::atomic<uint64_t> writePos{0};
    std::atomic<uint64_t> readPos{0};

    void clear() {
        readPos.store(writePos.load(std::memory_order_relaxed), std::memory_order_release);
    }

    int64_t availableFrames() const {
        uint64_t w = writePos.load(std::memory_order_acquire);
        uint64_t r = readPos.load(std::memory_order_acquire);
        return static_cast<int64_t>(w - r);
    }

    void push(const int16_t *interleaved, size_t frames) {
        uint64_t w = writePos.load(std::memory_order_relaxed);
        uint64_t r = readPos.load(std::memory_order_acquire);
        size_t freeSpace = kAudioRingCapacity - static_cast<size_t>(w - r);
        if (frames > freeSpace) {
            // Drop oldest unread audio rather than blocking emulation.
            uint64_t drop = frames - freeSpace;
            readPos.store(r + drop, std::memory_order_release);
        }
        size_t idx = static_cast<size_t>(w & kAudioRingMask);
        size_t first = std::min(frames, kAudioRingCapacity - idx);
        std::memcpy(&buf[idx * 2], interleaved, first * 2 * sizeof(int16_t));
        if (frames > first) {
            std::memcpy(&buf[0], interleaved + first * 2, (frames - first) * 2 * sizeof(int16_t));
        }
        writePos.store(w + frames, std::memory_order_release);
    }

    size_t pull(float *left, float *right, size_t frames) {
        uint64_t w = writePos.load(std::memory_order_acquire);
        uint64_t r = readPos.load(std::memory_order_relaxed);
        size_t avail = static_cast<size_t>(w - r);
        size_t take = std::min(frames, avail);
        constexpr float kScale = 1.0f / 32768.0f;
        for (size_t i = 0; i < take; i++) {
            size_t idx = static_cast<size_t>((r + i) & kAudioRingMask) * 2;
            left[i] = static_cast<float>(buf[idx]) * kScale;
            right[i] = static_cast<float>(buf[idx + 1]) * kScale;
        }
        readPos.store(r + take, std::memory_order_release);
        return take;
    }
};

struct TopSnapshot {
    std::vector<uint32_t> px;
    std::vector<uint8_t> fixed;
    int width = 400;
    int height = 224;
    int shiftX4 = 0;
    int shiftY4 = 0;
    int orbitX = 0;
    int orbitY = 0;
    uint64_t generation = 0;
};

struct BottomSnapshot {
    std::vector<uint32_t> px;
    int width = ebt::kBottomW;
    int height = ebt::kBottomH;
    int orbitX = 0;
    int orbitY = 0;
    bool dimmed = false;
    uint64_t generation = 0;
};

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

void screenShift(int which, int &dx, int &dy) {
    static const int kOrbit[8][2] = {{0, 0}, {1, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 1}, {1, 1}, {2, 0}};
    int k = static_cast<int>((nowMs() / (3 * 60 * 1000) + which * 4) % 8);
    dx = kOrbit[k][0];
    dy = kOrbit[k][1];
}

}  // namespace

@interface EBHTTPRequest ()
@property (nonatomic, readwrite) NSInteger requestId;
@property (nonatomic, readwrite, copy) NSString *url;
@property (nonatomic, readwrite, copy) NSString *postBody;
@property (nonatomic, readwrite, copy) NSString *contentType;
@property (nonatomic, readwrite, copy) NSString *userAgent;
@property (nonatomic, readwrite) BOOL isImage;
@end

@implementation EBHTTPRequest
@end

@implementation EBEngineBridge {
    std::mutex _engineLock;
    std::unique_ptr<ebt::Engine> _engine;

    std::mutex _topLock;
    TopSnapshot _topSnap;
    std::atomic<uint64_t> _topGen;

    std::mutex _bottomLock;
    BottomSnapshot _bottomSnap;
    std::vector<uint32_t> _lastBottomPx;
    std::atomic<uint64_t> _bottomGen;
    std::atomic<bool> _bottomDim;

    AudioRing _audioRing;
    float _lastL;
    float _lastR;

    std::thread _emuThread;
    std::atomic<bool> _running;
    std::atomic<bool> _paused;

    std::mutex _vsLock;
    std::condition_variable _vsCv;
    int64_t _vsTime;
    uint64_t _vsCount;

    std::atomic<int> _haptic;
    std::atomic<bool> _importReq;
    std::atomic<bool> _loginReq;
    std::atomic<int> _screenKind;
    std::atomic<bool> _fieldIdle;
    std::atomic<bool> _autoRun;
    std::atomic<bool> _fastForward;
    std::atomic<bool> _hasWalkTarget;
    std::atomic<float> _walkTargetNormX;
    std::atomic<float> _walkTargetNormY;
    std::atomic<int> _topW;
    std::atomic<int> _topH;
    std::atomic<int> _bottomW;
    std::atomic<int> _bottomH;
    std::atomic<int> _topExtra;
    std::atomic<bool> _companionVisible;
    std::atomic<int> _textSpeedMode;

    // 60 Hz closed-loop touch-to-move navigator state (guarded by _engineLock)
    int _walkMode;            // 0 = none, 1 = walk to world target, 2 = follow finger on screen
    int _walkTargetWorldX;
    int _walkTargetWorldY;
    float _followScreenX;
    float _followScreenY;
    int _stuckRefX;
    int _stuckRefY;
    int _stuckFrames;
    bool _navHeld[5];         // 0=Up, 1=Down, 2=Left, 3=Right, 4=B(sprint)

    std::vector<uint32_t> _motionPrev;
    std::atomic<int64_t> _lastMotionMs;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _topGen.store(0);
        _bottomGen.store(0);
        _bottomDim.store(false);
        _running.store(false);
        _paused.store(false);
        _haptic.store(0);
        _importReq.store(false);
        _loginReq.store(false);
        _screenKind.store(0);
        _fieldIdle.store(false);
        _autoRun.store(false);
        _fastForward.store(false);
        _hasWalkTarget.store(false);
        _walkTargetNormX.store(0.5f);
        _walkTargetNormY.store(0.5f);
        _topW.store(400);
        _topH.store(224);
        _bottomW.store(ebt::kBottomW);
        _bottomH.store(ebt::kBottomH);
        _topExtra.store(72);
        _companionVisible.store(true);
        _textSpeedMode.store(0);
        _walkMode = 0;
        _walkTargetWorldX = 0;
        _walkTargetWorldY = 0;
        _followScreenX = 200.0f;
        _followScreenY = 112.0f;
        _stuckRefX = 0;
        _stuckRefY = 0;
        _stuckFrames = 0;
        for (int i = 0; i < 5; i++) _navHeld[i] = false;
        _lastMotionMs.store(0);
        _vsTime = 0;
        _vsCount = 0;
        _lastL = 0.0f;
        _lastR = 0.0f;
    }
    return self;
}

- (void)dealloc {
    [self stop];
}

- (BOOL)isRunning {
    return _running.load(std::memory_order_acquire);
}

- (NSInteger)topWidth {
    return _topW.load(std::memory_order_relaxed);
}

- (NSInteger)topHeight {
    return _topH.load(std::memory_order_relaxed);
}

- (NSInteger)bottomWidth {
    return _bottomW.load(std::memory_order_relaxed);
}

- (NSInteger)bottomHeight {
    return _bottomH.load(std::memory_order_relaxed);
}

- (EBBottomScreenKind)currentBottomScreen {
    return static_cast<EBBottomScreenKind>(_screenKind.load(std::memory_order_relaxed));
}

- (BOOL)isFieldIdle {
    return _fieldIdle.load(std::memory_order_relaxed);
}

- (BOOL)isAutoRun {
    return _autoRun.load(std::memory_order_relaxed);
}

- (BOOL)isFastForward {
    return _fastForward.load(std::memory_order_relaxed);
}

- (BOOL)hasWalkTarget {
    return _hasWalkTarget.load(std::memory_order_relaxed);
}

- (CGFloat)walkTargetNormX {
    return static_cast<CGFloat>(_walkTargetNormX.load(std::memory_order_relaxed));
}

- (CGFloat)walkTargetNormY {
    return static_cast<CGFloat>(_walkTargetNormY.load(std::memory_order_relaxed));
}

- (NSInteger)stillSeconds {
    int64_t t = _lastMotionMs.load(std::memory_order_relaxed);
    return t > 0 ? static_cast<NSInteger>((nowMs() - t) / 1000) : 0;
}

- (uint64_t)topGeneration {
    return _topGen.load(std::memory_order_acquire);
}

- (uint64_t)bottomGeneration {
    return _bottomGen.load(std::memory_order_acquire);
}

- (BOOL)startWithROMPath:(NSString *)romPath saveDirectory:(NSString *)saveDir {
    if (_running.load(std::memory_order_acquire)) {
        return YES;
    }
    std::ifstream f([romPath fileSystemRepresentation], std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), {});
    if (data.empty()) {
        return NO;
    }

    bool ok = false;
    {
        std::lock_guard<std::mutex> g(_engineLock);
        if (!_engine) {
            _engine = std::make_unique<ebt::Engine>();
        }
        ok = _engine->loadRom(data.data(), data.size(), [saveDir fileSystemRepresentation]);
        if (ok) {
            int bw = _bottomW.load(std::memory_order_relaxed);
            int bh = _bottomH.load(std::memory_order_relaxed);
            _engine->setBottomSize(bw, bh);
            _engine->setWidescreen(_topExtra.load(std::memory_order_relaxed));
            _engine->setCompanionVisible(_companionVisible.load(std::memory_order_relaxed));
            _engine->setTextSpeedMode(_textSpeedMode.load(std::memory_order_relaxed));
            _bottomW.store(_engine->bottomW(), std::memory_order_relaxed);
            _bottomH.store(_engine->bottomH(), std::memory_order_relaxed);
            _topW.store(_engine->topW(), std::memory_order_relaxed);
            _topH.store(_engine->topH(), std::memory_order_relaxed);
            _screenKind.store(static_cast<int>(_engine->ui().screen()), std::memory_order_relaxed);
            _fieldIdle.store(_engine->fieldIdleNow(), std::memory_order_relaxed);
            _autoRun.store(_engine->autoRun(), std::memory_order_relaxed);
            _engine->setFastForwardToggle(_fastForward.load(std::memory_order_relaxed));
        } else {
            _engine.reset();
        }
    }

    if (!ok) {
        return NO;
    }

    _audioRing.clear();
    _paused.store(false, std::memory_order_release);
    _lastMotionMs.store(nowMs(), std::memory_order_relaxed);
    _running.store(true, std::memory_order_release);
    _emuThread = std::thread([self]() {
        [self emulationLoop];
    });
    return YES;
}

- (void)stop {
    if (!_running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    _vsCv.notify_all();
    if (_emuThread.joinable()) {
        _emuThread.join();
    }
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->suspend();
        _engine.reset();
    }
    _audioRing.clear();
}

- (void)setPaused:(BOOL)paused {
    _paused.store(paused, std::memory_order_release);
    std::lock_guard<std::mutex> g(_engineLock);
    if (paused) {
        [self clearNavLocked];
    }
    if (_engine && paused) {
        _engine->suspend();
    }
    if (paused) {
        _audioRing.clear();
    }
}

- (void)suspend {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->suspend();
    }
}

- (void)vsyncWithTimestampNanos:(int64_t)timestampNanos {
    {
        std::lock_guard<std::mutex> l(_vsLock);
        _vsTime = timestampNanos;
        _vsCount++;
    }
    _vsCv.notify_one();
}

- (void)setButton:(EBButton)button pressed:(BOOL)pressed {
    if (button < 0 || button >= 12) return;
    std::lock_guard<std::mutex> g(_engineLock);
    if (pressed && _walkMode != 0) {
        [self clearNavLocked];
    }
    if (_engine) {
        _engine->setButton(static_cast<int>(button), pressed);
        _autoRun.store(_engine->autoRun(), std::memory_order_relaxed);
    }
}

- (void)releaseAllButtons {
    std::lock_guard<std::mutex> g(_engineLock);
    [self clearNavLocked];
    if (!_engine) return;
    for (int i = 0; i < 12; i++) {
        _engine->setButton(i, false);
    }
}

- (void)toggleFastForward {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        bool on = _engine->toggleFastForward();
        _fastForward.store(on, std::memory_order_relaxed);
    } else {
        bool next = !_fastForward.load(std::memory_order_relaxed);
        _fastForward.store(next, std::memory_order_relaxed);
    }
}

- (void)setFastForwardToggle:(BOOL)enabled {
    _fastForward.store(enabled, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->setFastForwardToggle(enabled);
    }
}

- (void)nessScreenPosLockedOutX:(int *)outX outY:(int *)outY {
    int tw = _engine->topW();
    int wideExtra = (tw - 256) / 2;
    int sx = 128;
    int sy = 112;
    if (Snes *snes = _engine->snes()) {
        if (Ppu *ppu = snes->ppu) {
            int px = _engine->game().posX();
            int py = _engine->game().posY();
            int camH = (ppu->snapH + ppu->scrollFixX) & 0x3ff;
            int camV = (ppu->snapV + ppu->scrollFixY) & 0x3ff;
            int dx = (px - camH) & 0x3ff;
            if (dx >= 512) dx -= 1024;
            int dy = (py - camV) & 0x3ff;
            if (dy >= 512) dy -= 1024;
            if (dx >= -16 && dx <= 272) sx = dx;
            if (dy >= -16 && dy <= 240) sy = dy;
        }
    }
    *outX = wideExtra + sx;
    *outY = sy;
}

- (void)applyNavLockedUp:(bool)up down:(bool)down left:(bool)left right:(bool)right sprint:(bool)sprint {
    if (!_engine) return;
    const bool want[5] = {up, down, left, right, sprint};
    const int btns[5] = {ebt::kUp, ebt::kDown, ebt::kLeft, ebt::kRight, ebt::kB};
    for (int i = 0; i < 5; i++) {
        if (_navHeld[i] != want[i]) {
            _navHeld[i] = want[i];
            _engine->setButton(btns[i], want[i]);
        }
    }
}

- (void)clearNavLocked {
    _walkMode = 0;
    _stuckFrames = 0;
    _hasWalkTarget.store(false, std::memory_order_relaxed);
    [self applyNavLockedUp:false down:false left:false right:false sprint:false];
}

- (void)stepTouchNavLocked {
    if (!_engine || _walkMode == 0) return;

    if (!_engine->fieldIdleNow()) {
        if (_walkMode == 1) {
            // Arrived at a door, battle, cutscene, or dialogue: finish tap-to-walk cleanly.
            [self clearNavLocked];
        } else {
            // Follow-finger: pause steering while not on open field, resume smoothly if still held.
            [self applyNavLockedUp:false down:false left:false right:false sprint:false];
        }
        return;
    }

    int px = _engine->game().posX();
    int py = _engine->game().posY();
    int nessSX = 200, nessSY = 112;
    [self nessScreenPosLockedOutX:&nessSX outY:&nessSY];
    int tw = _engine->topW();
    int th = _engine->topH();

    float dx = 0.0f;
    float dy = 0.0f;
    bool allowSprint = false;

    if (_walkMode == 1) {
        dx = static_cast<float>(_walkTargetWorldX - px);
        dy = static_cast<float>(_walkTargetWorldY - py);
        float dist = std::hypot(dx, dy);

        // Update screen-space beacon position so it stays glued to the ground as the camera scrolls.
        float bsx = static_cast<float>(nessSX) + dx;
        float bsy = static_cast<float>(nessSY) + dy;
        _walkTargetNormX.store(std::clamp(bsx / std::max(1, tw), 0.0f, 1.0f), std::memory_order_relaxed);
        _walkTargetNormY.store(std::clamp(bsy / std::max(1, th), 0.0f, 1.0f), std::memory_order_relaxed);
        _hasWalkTarget.store(true, std::memory_order_relaxed);

        if (dist <= 5.0f) {
            [self clearNavLocked];
            return;
        }

        // Obstacle / stuck detector: if Ness hasn't moved at least 2 px over 18 frames (~0.3s), stop cleanly.
        _stuckFrames++;
        if (_stuckFrames >= 18) {
            if (std::abs(px - _stuckRefX) + std::abs(py - _stuckRefY) < 2) {
                [self clearNavLocked];
                return;
            }
            _stuckRefX = px;
            _stuckRefY = py;
            _stuckFrames = 0;
        }
        allowSprint = false;
    } else if (_walkMode == 2) {
        dx = _followScreenX - static_cast<float>(nessSX);
        dy = _followScreenY - static_cast<float>(nessSY);
        float dist = std::hypot(dx, dy);
        _hasWalkTarget.store(false, std::memory_order_relaxed);
        if (dist < 14.0f) {
            [self applyNavLockedUp:false down:false left:false right:false sprint:false];
            return;
        }
        allowSprint = false;
    }

    float ax = std::fabs(dx);
    float ay = std::fabs(dy);
    bool left = false, right = false, up = false, down = false;
    // Crisp 8-way octant steering (tan 22.5 deg ~= 0.414)
    if (ax > 3.0f && ax > ay * 0.414f) {
        if (dx < 0) left = true; else right = true;
    }
    if (ay > 3.0f && ay > ax * 0.414f) {
        if (dy < 0) up = true; else down = true;
    }
    [self applyNavLockedUp:up down:down left:left right:right sprint:allowSprint];
}

- (BOOL)setWalkTargetNormX:(CGFloat)nx y:(CGFloat)ny {
    std::lock_guard<std::mutex> g(_engineLock);
    if (!_engine || !_engine->fieldIdleNow()) {
        [self clearNavLocked];
        return NO;
    }
    int tw = _engine->topW();
    int th = _engine->topH();
    float gx = static_cast<float>(std::clamp(nx, 0.0, 1.0)) * tw;
    float gy = static_cast<float>(std::clamp(ny, 0.0, 1.0)) * th;
    int nessSX = 200, nessSY = 112;
    [self nessScreenPosLockedOutX:&nessSX outY:&nessSY];

    float dx = gx - static_cast<float>(nessSX);
    float dy = gy - static_cast<float>(nessSY);
    // Tapping right on/next to Ness means Talk / Check instead of walking.
    if (std::hypot(dx, dy) <= 20.0f) {
        [self clearNavLocked];
        return NO;
    }

    int px = _engine->game().posX();
    int py = _engine->game().posY();
    _walkTargetWorldX = px + static_cast<int>(std::lround(dx));
    _walkTargetWorldY = py + static_cast<int>(std::lround(dy));
    _stuckRefX = px;
    _stuckRefY = py;
    _stuckFrames = 0;
    _walkMode = 1;
    _walkTargetNormX.store(static_cast<float>(std::clamp(nx, 0.0, 1.0)), std::memory_order_relaxed);
    _walkTargetNormY.store(static_cast<float>(std::clamp(ny, 0.0, 1.0)), std::memory_order_relaxed);
    _hasWalkTarget.store(true, std::memory_order_relaxed);
    return YES;
}

- (void)setFollowFingerNormX:(CGFloat)nx y:(CGFloat)ny {
    std::lock_guard<std::mutex> g(_engineLock);
    if (!_engine) return;
    _followScreenX = static_cast<float>(std::clamp(nx, 0.0, 1.0)) * _engine->topW();
    _followScreenY = static_cast<float>(std::clamp(ny, 0.0, 1.0)) * _engine->topH();
    _walkMode = 2;
    _hasWalkTarget.store(false, std::memory_order_relaxed);
}

- (void)clearWalkTarget {
    std::lock_guard<std::mutex> g(_engineLock);
    [self clearNavLocked];
}

- (void)sendTouchX:(NSInteger)x y:(NSInteger)y action:(EBTouchAction)action {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->touch(static_cast<int>(x), static_cast<int>(y), static_cast<int>(action));
    }
}

- (void)sendUIAction:(EBUIAction)action {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->uiAction(static_cast<ebt::UiAction>(action));
    }
}

- (void)setBottomDimmed:(BOOL)dimmed {
    _bottomDim.store(dimmed, std::memory_order_release);
}

- (void)setBottomSizeWidth:(NSInteger)width height:(NSInteger)height {
    int w = std::clamp(static_cast<int>(width), 340, 860);
    int h = std::clamp(static_cast<int>(height), 268, 620);
    _bottomW.store(w, std::memory_order_relaxed);
    _bottomH.store(h, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->setBottomSize(w, h);
        _bottomW.store(_engine->bottomW(), std::memory_order_relaxed);
        _bottomH.store(_engine->bottomH(), std::memory_order_relaxed);
    }
}

- (void)setTopExtraColumns:(NSInteger)extraColumns {
    int clamped = std::clamp(static_cast<int>(extraColumns), 0, 96);
    _topExtra.store(clamped, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->setWidescreen(clamped);
        _topW.store(_engine->topW(), std::memory_order_relaxed);
    }
}

- (void)setCompanionVisible:(BOOL)visible {
    _companionVisible.store(visible, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->setCompanionVisible(visible);
    }
}

- (void)setTextSpeedMode:(NSInteger)mode {
    int clamped = std::clamp(static_cast<int>(mode), 0, 2);
    _textSpeedMode.store(clamped, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->setTextSpeedMode(clamped);
    }
}

- (void)setDebugTools:(BOOL)enabled {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->ui().setDebugTools(enabled);
    }
}

- (nullable NSData *)copyROMFontData {
    std::lock_guard<std::mutex> g(_engineLock);
    if (!_engine) return nil;
    const ebt::Font &f = _engine->game().font();
    if (!f.loaded) return nil;
    NSMutableData *out = [NSMutableData dataWithCapacity:96 + 96 * 32];
    [out appendBytes:f.width length:96];
    [out appendBytes:f.glyph length:96 * 32];
    return out;
}

- (NSInteger)pullAudioFrames:(NSInteger)frameCount
                    intoLeft:(float *)left
                       right:(float *)right {
    if (frameCount <= 0) return 0;
    size_t want = static_cast<size_t>(frameCount);
    size_t got = _audioRing.pull(left, right, want);
    if (got > 0) {
        _lastL = left[got - 1];
        _lastR = right[got - 1];
    }
    if (got < want) {
        // Gentle decay to zero on underrun to avoid clicks.
        float l = _lastL;
        float r = _lastR;
        for (size_t i = got; i < want; i++) {
            l *= 0.94f;
            r *= 0.94f;
            left[i] = l;
            right[i] = r;
        }
        _lastL = l;
        _lastR = r;
    }
    return static_cast<NSInteger>(got);
}

- (void)withTopFrame:(EBTopFrameBlock)block {
    std::lock_guard<std::mutex> l(_topLock);
    if (_topSnap.px.empty()) return;
    const uint8_t *maskPtr = _topSnap.fixed.empty() ? nullptr : _topSnap.fixed.data();
    block(_topSnap.px.data(),
          maskPtr,
          _topSnap.width,
          _topSnap.height,
          _topSnap.shiftX4,
          _topSnap.shiftY4,
          _topSnap.orbitX,
          _topSnap.orbitY,
          _topSnap.generation);
}

- (void)withBottomFrame:(EBBottomFrameBlock)block {
    std::lock_guard<std::mutex> l(_bottomLock);
    if (_bottomSnap.px.empty()) return;
    block(_bottomSnap.px.data(),
          _bottomSnap.width,
          _bottomSnap.height,
          _bottomSnap.orbitX,
          _bottomSnap.orbitY,
          _bottomSnap.dimmed,
          _bottomSnap.generation);
}

- (EBHaptic)takeHaptic {
    return static_cast<EBHaptic>(_haptic.exchange(0, std::memory_order_acq_rel));
}

- (BOOL)takeImportRequest {
    return _importReq.exchange(false, std::memory_order_acq_rel);
}

- (BOOL)takeLoginRequest {
    return _loginReq.exchange(false, std::memory_order_acq_rel);
}

- (NSInteger)importSaveData:(NSData *)data {
    std::lock_guard<std::mutex> g(_engineLock);
    if (!_engine) return 2;
    int code = 3;
    if (data && data.length > 0) {
        code = _engine->importSave(static_cast<const uint8_t *>(data.bytes), static_cast<size_t>(data.length));
    }
    _engine->ui().setImportResult(code);
    return code;
}

- (nullable EBHTTPRequest *)takeHTTPRequest {
    ebt::Achievements::Request req;
    {
        std::lock_guard<std::mutex> g(_engineLock);
        if (!_engine || !_engine->achievements().takeRequest(req)) {
            return nil;
        }
    }
    EBHTTPRequest *out = [[EBHTTPRequest alloc] init];
    out.requestId = req.id;
    out.url = [NSString stringWithUTF8String:req.url.c_str()] ?: @"";
    out.postBody = [NSString stringWithUTF8String:req.post.c_str()] ?: @"";
    out.contentType = [NSString stringWithUTF8String:req.contentType.c_str()] ?: @"";
    out.userAgent = [NSString stringWithUTF8String:req.userAgent.c_str()] ?: @"";
    out.isImage = req.image;
    return out;
}

- (void)completeHTTPRequest:(NSInteger)requestId status:(NSInteger)status body:(NSData *)body {
    std::string str;
    if (body && body.length > 0) {
        str.assign(static_cast<const char *>(body.bytes), static_cast<size_t>(body.length));
    }
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->achievements().requestDone(static_cast<int>(requestId), static_cast<int>(status), str);
    }
}

- (void)completeHTTPImageRequest:(NSInteger)requestId
                           width:(NSInteger)width
                          height:(NSInteger)height
                      argbPixels:(const uint32_t *)pixels {
    std::lock_guard<std::mutex> g(_engineLock);
    if (_engine) {
        _engine->achievements().imageDone(static_cast<int>(requestId),
                                          static_cast<int>(width),
                                          static_cast<int>(height),
                                          pixels);
    }
}

- (void)loginRetroAchievementsUser:(NSString *)username password:(NSString *)password {
    std::string u(username.UTF8String ?: "");
    std::string p(password.UTF8String ?: "");
    {
        std::lock_guard<std::mutex> g(_engineLock);
        if (_engine) {
            _engine->achievements().login(u, p);
        }
    }
    std::fill(p.begin(), p.end(), '\0');
}

#pragma mark - Emulation Thread

- (void)noteMotionPixels:(const uint32_t *)px width:(int)w height:(int)h {
    constexpr int step = 8;
    size_t n = static_cast<size_t>((w + step - 1) / step) * ((h + step - 1) / step);
    if (_motionPrev.size() != n) {
        _motionPrev.assign(n, 0);
        _lastMotionMs.store(nowMs(), std::memory_order_relaxed);
    }
    size_t idx = 0, changed = 0;
    for (int y = 0; y < h; y += step) {
        for (int x = 0; x < w; x += step, idx++) {
            uint32_t c = px[static_cast<size_t>(y) * w + x];
            changed += (c != _motionPrev[idx]);
            _motionPrev[idx] = c;
        }
    }
    if (changed * 100 > n * 3) {
        _lastMotionMs.store(nowMs(), std::memory_order_relaxed);
    }
}

- (void)emulationLoop {
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

    using clock = std::chrono::steady_clock;
    constexpr int64_t kFrameNs = 1000000000LL / 60;
    std::vector<int16_t> samples((kFramesPerTick + 16) * 2);

    int64_t acc = 0;
    int64_t lastVs = 0;
    uint64_t seen = 0;
    double frameMs = 4.0;
    double hiddenMs = 1.5;

    while (_running.load(std::memory_order_acquire)) {
        if (_paused.load(std::memory_order_acquire)) {
            {
                std::lock_guard<std::mutex> g(_engineLock);
                if (_engine) {
                    _engine->achievements().idle();
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            lastVs = 0;
            continue;
        }

        int64_t vs = 0;
        {
            std::unique_lock<std::mutex> l(_vsLock);
            bool got = _vsCv.wait_for(l, std::chrono::milliseconds(34), [&]() {
                return _vsCount != seen || !_running.load(std::memory_order_relaxed);
            });
            if (got) {
                seen = _vsCount;
                vs = _vsTime;
            }
        }
        if (!_running.load(std::memory_order_acquire)) break;

        if (vs > 0) {
            int64_t period = lastVs ? (vs - lastVs) : kFrameNs;
            lastVs = vs;
            if (period < 4000000 || period > 50000000) period = kFrameNs;
            acc += period;
            if (acc < kFrameNs - 2000000) continue;  // 120 Hz display: run every other vsync
            acc -= kFrameNs;
            if (acc > kFrameNs) acc = 0;
        }

        auto t0 = clock::now();
        auto elapsedMs = [&](clock::time_point a) {
            return std::chrono::duration<double, std::milli>(clock::now() - a).count();
        };

        int n = kFramesPerTick;
        int64_t fill = _audioRing.availableFrames();
        int64_t adj = (kFramesPerTick * 2 - fill) / 64;
        if (adj > 8) adj = 8;
        if (adj < -8) adj = -8;
        n += static_cast<int>(adj);

        {
            std::lock_guard<std::mutex> g(_engineLock);
            if (!_engine) continue;

            [self stepTouchNavLocked];

            constexpr int kFFMaxFrames = 4;  // up to 3 hidden + 1 visible = 4x game speed
            const bool ff = _engine->fastForward();
            int ranFrames = 0;
            if (ff) {
                // Slow the SNES APU inversely (1/4x) so all 4 fast-forward frames together
                // generate exactly 1.0x real-time music with normal pitch, tempo, and no skipping.
                _engine->setApuSpeed(1.0 / kFFMaxFrames);
                for (int extra = 0; extra < kFFMaxFrames - 1 && elapsedMs(t0) + hiddenMs + frameMs < 13.5; extra++) {
                    auto h0 = clock::now();
                    _engine->runFrame(false);
                    ranFrames++;
                    hiddenMs = hiddenMs * 0.8 + elapsedMs(h0) * 0.2;
                    if (!_engine->fastForward()) break;
                }
            } else {
                _engine->setApuSpeed(1.0);
            }

            auto f0 = clock::now();
            _engine->runFrame(true);
            ranFrames++;
            frameMs = frameMs * 0.8 + elapsedMs(f0) * 0.2;

            if (ff && ranFrames < kFFMaxFrames) {
                // Top up the remaining APU fraction if CPU budget or an early FF end ran fewer than 4 frames.
                _engine->catchupApuFraction(static_cast<double>(kFFMaxFrames - ranFrames) / kFFMaxFrames);
            }
            if (ff) {
                _engine->setApuSpeed(1.0);
            }

            if (int h = _engine->ui().takeHaptic()) {
                int cur = _haptic.load(std::memory_order_relaxed);
                while (h > cur && !_haptic.compare_exchange_weak(cur, h, std::memory_order_acq_rel)) {}
            }
            if (_engine->ui().takeImportRequest()) {
                _importReq.store(true, std::memory_order_release);
            }
            if (_engine->achievements().loginWanted()) {
                _loginReq.store(true, std::memory_order_release);
            }

            _engine->audio(samples.data(), n);
            _audioRing.push(samples.data(), static_cast<size_t>(n));

            const int tw = _engine->topW();
            const int th = _engine->topH();
            _topW.store(tw, std::memory_order_relaxed);
            _topH.store(th, std::memory_order_relaxed);
            _screenKind.store(static_cast<int>(_engine->ui().screen()), std::memory_order_relaxed);
            _fieldIdle.store(_engine->fieldIdleNow(), std::memory_order_relaxed);
            _autoRun.store(_engine->autoRun(), std::memory_order_relaxed);
            _fastForward.store(_engine->fastForwardToggled(), std::memory_order_relaxed);

            int tox = 0, toy = 0;
            screenShift(0, tox, toy);
            {
                std::lock_guard<std::mutex> tl(_topLock);
                _topSnap.width = tw;
                _topSnap.height = th;
                _topSnap.shiftX4 = _engine->topShiftX4();
                _topSnap.shiftY4 = _engine->topShiftY4();
                _topSnap.orbitX = tox;
                _topSnap.orbitY = toy;
                _topSnap.px.assign(_engine->topPixels(), _engine->topPixels() + static_cast<size_t>(tw) * th);
                if (_topSnap.shiftX4 || _topSnap.shiftY4) {
                    _topSnap.fixed.assign(_engine->topFixed(), _engine->topFixed() + static_cast<size_t>(tw) * th);
                } else {
                    _topSnap.fixed.clear();
                }
                _topSnap.generation++;
                _topGen.store(_topSnap.generation, std::memory_order_release);
            }

            [self noteMotionPixels:_engine->topPixels() width:tw height:th];

            const int bw = _engine->bottomW();
            const int bh = _engine->bottomH();
            const uint32_t *bpx = _engine->bottomPixels();
            const size_t bcount = static_cast<size_t>(bw) * bh;
            int box = 0, boy = 0;
            screenShift(1, box, boy);
            bool dim = _bottomDim.load(std::memory_order_acquire);

            bool changed = _lastBottomPx.size() != bcount ||
                           std::memcmp(_lastBottomPx.data(), bpx, bcount * sizeof(uint32_t)) != 0 ||
                           box != _bottomSnap.orbitX || boy != _bottomSnap.orbitY || dim != _bottomSnap.dimmed;
            if (changed) {
                _lastBottomPx.assign(bpx, bpx + bcount);
                std::lock_guard<std::mutex> bl(_bottomLock);
                _bottomSnap.width = bw;
                _bottomSnap.height = bh;
                _bottomSnap.orbitX = box;
                _bottomSnap.orbitY = boy;
                _bottomSnap.dimmed = dim;
                _bottomSnap.px = _lastBottomPx;
                _bottomSnap.generation++;
                _bottomGen.store(_bottomSnap.generation, std::memory_order_release);
            }
        }
    }
}

@end
