#include "launcher_art.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>

extern "C" {
#include "snes.h"
}

namespace ebt {
namespace launcher_art {

namespace {
// Both pictures each frame: the console's own 256 x 224 (as the player's TV shows it) and,
// when wide > 0, the widescreen view's (256 + 2 * wide) x 224, both 0x00RRGGBB; and the
// frame's sound, kAudioPerFrame stereo samples at kAudioRate.
bool play(const std::vector<uint8_t>& rom, int maxFrames, int wide,
          const std::function<bool(int, const uint32_t*, const uint32_t*, const int16_t*)>& f) {
  if (rom.empty()) return false;
  wide = std::max(0, std::min(PPU_WIDE_MAX, wide));
  Snes* s = snes_init();
  if (!snes_loadRom(s, rom.data(), (int)rom.size())) { snes_free(s); return false; }
  snes_setPixelFormat(s, pixelFormatXRGB);
  s->ppu->wideExtra = wide;
  const int W = 256 + 2 * wide;
  std::vector<uint8_t> raw(512 * 480 * 4);
  std::vector<uint32_t> px(256 * 224), wpx(wide ? (size_t)W * 224 : 0);
  std::vector<int16_t> snd(kAudioPerFrame * 2);
  for (int n = 0; n < maxFrames; n++) {
    snes_runFrame(s);
    snes_setSamples(s, snd.data(), kAudioPerFrame);
    snes_setPixels(s, raw.data());
    // 512 x 480 (each line twice, each pixel as a sub/main pair): take the main pixel of the
    // first copy of each of the 224 lines (which start 16 lines down)
    for (int y = 0; y < 224; y++) {
      const uint8_t* row = raw.data() + (size_t)(16 + y * 2) * 2048;
      for (int x = 0; x < 256; x++) {
        const uint8_t* p = row + (x * 2 + 1) * 4;
        px[y * 256 + x] = (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
      }
    }
    if (wide)
      for (int y = 0; y < 224; y++)
        memcpy(&wpx[(size_t)y * W], &s->ppu->widePixels[y * PPU_WIDE_W + PPU_WIDE_MAX - wide], W * 4);
    if (!f(n, px.data(), wide ? wpx.data() : nullptr, snd.data())) break;
  }
  snes_free(s);
  return true;
}
}  // namespace

bool boot(const std::vector<uint8_t>& rom, int maxFrames, const std::function<bool(int, const uint32_t*)>& f,
          int wide) {
  return play(rom, maxFrames, wide, [&](int n, const uint32_t* px, const uint32_t* wpx, const int16_t*) { return f(n, wide > 0 ? wpx : px); });
}

bool listen(const std::vector<uint8_t>& rom, int maxFrames, const std::function<bool(int, const int16_t*)>& f) {
  return play(rom, maxFrames, 0, [&](int n, const uint32_t*, const uint32_t*, const int16_t* a) { return f(n, a); });
}

bool writeWav(const std::string& path, const std::vector<int16_t>& stereo) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  auto u32 = [&](uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; fwrite(b, 1, 4, f); };
  auto u16 = [&](uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; fwrite(b, 1, 2, f); };
  uint32_t bytes = (uint32_t)stereo.size() * 2;
  fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(1); u16(2); u32(kAudioRate); u32(kAudioRate * 4); u16(4); u16(16);
  fwrite("data", 1, 4, f); u32(bytes);
  bool ok = fwrite(stereo.data(), 2, stereo.size(), f) == stereo.size();   // little-endian, as Android devices are
  return fclose(f) == 0 && ok;
}

// ---------------------------------------------------------------- GIF

namespace {

struct Out {
  FILE* f;
  bool ok = true;
  void byte(int b) { if (fputc(b & 255, f) == EOF) ok = false; }
  void word(int w) { byte(w); byte(w >> 8); }
  void bytes(const void* p, size_t n) { if (fwrite(p, 1, n, f) != n) ok = false; }
};

// LZW-compresses idx (values < 1 << minBits) into GIF sub-blocks.
void lzw(Out& o, const std::vector<uint8_t>& idx, int minBits) {
  o.byte(minBits);
  const int clear = 1 << minBits, eoi = clear + 1;
  std::vector<uint8_t> block;
  uint32_t acc = 0; int nacc = 0, size = minBits + 1, next = eoi + 1;
  auto emit = [&](int code) {
    acc |= (uint32_t)code << nacc; nacc += size;
    while (nacc >= 8) {
      block.push_back((uint8_t)acc); acc >>= 8; nacc -= 8;
      if (block.size() == 255) { o.byte(255); o.bytes(block.data(), 255); block.clear(); }
    }
  };
  std::unordered_map<uint32_t, int> dict;
  dict.reserve(8192);
  emit(clear);
  int cur = -1;
  for (uint8_t k : idx) {
    if (cur < 0) { cur = k; continue; }
    uint32_t key = (uint32_t)cur << 8 | k;
    auto it = dict.find(key);
    if (it != dict.end()) { cur = it->second; continue; }
    emit(cur);
    if (next < 4096) {
      dict.emplace(key, next++);
      if (next > (1 << size) && size < 12) size++;
    } else {   // table full: start again
      emit(clear);
      dict.clear(); size = minBits + 1; next = eoi + 1;
    }
    cur = k;
  }
  if (cur >= 0) emit(cur);
  emit(eoi);
  if (nacc > 0) block.push_back((uint8_t)acc);
  if (!block.empty()) { o.byte((int)block.size()); o.bytes(block.data(), block.size()); }
  o.byte(0);
}

// Colours of a region, at most 256: when there are more, fewer bits per channel until they fit.
std::vector<uint32_t> palette(const std::vector<uint32_t>& px, int maxColours, int& shift) {
  for (shift = 0; shift <= 5; shift++) {
    std::unordered_map<uint32_t, int> seen;
    const uint32_t mask = (0xffu >> shift << shift) * 0x010101u;
    for (uint32_t p : px) {
      seen.emplace(p >> 24 ? p : (p & mask), 0);
      if ((int)seen.size() > maxColours) break;
    }
    if ((int)seen.size() <= maxColours) {
      std::vector<uint32_t> pal;
      for (auto& kv : seen) pal.push_back(kv.first);
      std::sort(pal.begin(), pal.end());
      return pal;
    }
  }
  return {};
}

}  // namespace

bool writeGif(const std::string& path, const std::vector<std::vector<uint32_t>>& framesIn, int w, int h,
              int scale, int delayCs, int64_t transparent) {
  if (framesIn.empty() || w <= 0 || h <= 0 || scale <= 0) return false;
  // Identical frames in a row become one, shown for longer.
  std::vector<std::pair<const std::vector<uint32_t>*, int>> frames;
  for (auto& fr : framesIn) {
    if ((int)fr.size() != w * h) return false;
    if (!frames.empty() && *frames.back().first == fr) frames.back().second += delayCs;
    else frames.push_back({&fr, delayCs});
  }
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  Out o{f};
  const bool clear = transparent >= 0;
  const uint32_t key = clear ? (uint32_t)transparent : 0;
  o.bytes("GIF89a", 6);
  o.word(w * scale); o.word(h * scale);
  o.byte(0); o.byte(0); o.byte(0);   // no global colour table
  // loop for ever
  o.byte(0x21); o.byte(0xff); o.byte(11); o.bytes("NETSCAPE2.0", 11); o.byte(3); o.byte(1); o.word(0); o.byte(0);
  const std::vector<uint32_t>* prev = nullptr;
  for (auto& [fr, delay] : frames) {
    // the part that changed (all of it for the first frame, and for see-through pictures,
    // which are cleared between frames)
    int x0 = 0, y0 = 0, x1 = w, y1 = h;
    if (prev && !clear) {
      x0 = w; y0 = h; x1 = 0; y1 = 0;
      for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        if ((*fr)[y * w + x] != (*prev)[y * w + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
      if (x1 <= x0) { x0 = 0; y0 = 0; x1 = 1; y1 = 1; }   // (cannot happen: identical frames were merged)
    }
    std::vector<uint32_t> region;
    region.reserve((size_t)(x1 - x0) * (y1 - y0));
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
      uint32_t p = (*fr)[y * w + x];
      region.push_back(clear && p == key ? 0xff000000u : (p & 0xffffff));
    }
    int shift = 0;
    std::vector<uint32_t> pal = palette(region, 256, shift);
    if (pal.empty()) { fclose(f); remove(path.c_str()); return false; }
    int bits = 1; while ((1 << bits) < (int)pal.size()) bits++;
    std::unordered_map<uint32_t, uint8_t> at;
    for (size_t i = 0; i < pal.size(); i++) at[pal[i]] = (uint8_t)i;
    int transIdx = -1;
    if (clear) { auto it = at.find(0xff000000u); if (it != at.end()) transIdx = it->second; }
    // graphic control: delay, disposal, transparency
    o.byte(0x21); o.byte(0xf9); o.byte(4);
    o.byte((clear ? 2 : 1) << 2 | (transIdx >= 0 ? 1 : 0));
    o.word(delay); o.byte(transIdx >= 0 ? transIdx : 0); o.byte(0);
    // image, with its own colour table
    o.byte(0x2c);
    o.word(x0 * scale); o.word(y0 * scale); o.word((x1 - x0) * scale); o.word((y1 - y0) * scale);
    o.byte(0x80 | (bits - 1));
    for (int i = 0; i < (1 << bits); i++) {
      uint32_t c = i < (int)pal.size() && pal[i] != 0xff000000u ? pal[i] : 0;
      o.byte(c >> 16); o.byte(c >> 8); o.byte(c);
    }
    const uint32_t mask = (0xffu >> shift << shift) * 0x010101u;
    std::vector<uint8_t> idx;
    idx.reserve((size_t)(x1 - x0) * scale * (y1 - y0) * scale);
    std::vector<uint8_t> line((size_t)(x1 - x0) * scale);
    for (int y = 0; y < y1 - y0; y++) {
      for (int x = 0; x < x1 - x0; x++) {
        uint32_t p = region[(size_t)y * (x1 - x0) + x];
        uint8_t v = at[p >> 24 ? p : (p & mask)];
        std::fill_n(line.begin() + (size_t)x * scale, scale, v);
      }
      for (int r = 0; r < scale; r++) idx.insert(idx.end(), line.begin(), line.end());
    }
    lzw(o, idx, std::max(2, bits));
    prev = fr;
  }
  o.byte(0x3b);
  bool ok = o.ok && fclose(f) == 0;
  if (!ok) remove(path.c_str());
  return ok;
}

// ---------------------------------------------------------------- the title sequence

namespace {

// Frames of the title sequence (from power-on, nothing pressed; EarthBound (USA), the only
// ROM the app takes). Every third frame is kept: 20 pictures a second.
constexpr int kStep = 3;
constexpr int kHeroFrom = 1500, kHeroTo = 1740;      // the town under attack: UFOs, lightning (12 s)
constexpr int kLogoFrom = 2540, kLogoTo = 2950;      // the name fading and flying in, then in colour
constexpr int kTuneFrom = 2565, kTuneTo = 3445;      // the title theme, which starts with the name and ends on its own
constexpr int kEnd = kTuneTo;
constexpr int kHeroX = 0, kHeroY = 66, kHeroW = 256, kHeroH = 88, kHeroScale = 7;   // 1792 x 616
// The whole picture, title and all, for a second screen such as the Thor's 1240 x 1080 one
// (the scene spans rows 20 to 207; this is it with 4 pixels off each side, which is exactly
// that shape at 5 times the size).
constexpr int kLowX = 4, kLowY = 4, kLowW = 248, kLowH = 216, kLowScale = 5;        // 1240 x 1080
constexpr int kLogoScale = 5;
constexpr int kLogoWide = 96;   // the letters start spread past the screen's edges: show them as the widescreen view does
constexpr int kLW = 256 + 2 * kLogoWide;
constexpr int kLogoHold = 40;                        // frames the finished logo stays (2 s) before it loops

}  // namespace

bool make(const std::vector<uint8_t>& rom, const std::string& dir, std::atomic<int>* progress,
          const std::atomic<bool>* cancel) {
  std::vector<std::vector<uint32_t>> hero, low, logo;
  std::vector<int16_t> tune;
  bool stopped = false;
  bool booted = play(rom, kEnd, kLogoWide, [&](int n, const uint32_t* px, const uint32_t* wpx, const int16_t* snd) {
    if (cancel && cancel->load()) { stopped = true; return false; }
    if (progress && n % 60 == 0) progress->store(n * 80 / kEnd);
    if (n >= kTuneFrom && n < kTuneTo) tune.insert(tune.end(), snd, snd + kAudioPerFrame * 2);
    if (n >= kHeroFrom && n < kHeroTo && (n - kHeroFrom) % kStep == 0) {
      std::vector<uint32_t> fr((size_t)kHeroW * kHeroH);
      for (int y = 0; y < kHeroH; y++) memcpy(&fr[(size_t)y * kHeroW], px + (kHeroY + y) * 256 + kHeroX, kHeroW * 4);
      hero.push_back(std::move(fr));
      std::vector<uint32_t> lf((size_t)kLowW * kLowH);
      for (int y = 0; y < kLowH; y++) memcpy(&lf[(size_t)y * kLowW], px + (kLowY + y) * 256 + kLowX, kLowW * 4);
      low.push_back(std::move(lf));
    }
    // (the flash between the white and the coloured name lights the whole screen: left out,
    // as only a black background can become see-through)
    if (n >= kLogoFrom && n < kLogoTo && (n - kLogoFrom) % kStep == 0 && !(wpx[0] | wpx[kLW - 1] | wpx[223 * kLW] | wpx[223 * kLW + kLW - 1]))
      logo.emplace_back(wpx, wpx + kLW * 224);
    return true;
  });
  if (!booted || stopped || hero.empty() || logo.empty() || tune.empty()) return false;
  // a few milliseconds of fade at each end, so it starts and stops without a click
  const size_t ramp = kAudioRate / 200, frames = tune.size() / 2;
  for (size_t i = 0; i < ramp && i < frames; i++)
    for (int c = 0; c < 2; c++) {
      tune[i * 2 + c] = (int16_t)(tune[i * 2 + c] * (double)i / ramp);
      tune[(frames - 1 - i) * 2 + c] = (int16_t)(tune[(frames - 1 - i) * 2 + c] * (double)i / ramp);
    }

  // The logo is drawn on black, and has no black of its own (its outlines are dark purple):
  // black becomes see-through, the holes in letters such as B included. Then cut to what
  // the letters ever cover, widened on the short side so the finished name sits in the
  // middle (the letters fly in from further out on one side than the other, and a launcher
  // centres the picture, not the name).
  const uint32_t kKey = 0x01000000u;
  int bx0 = kLW, by0 = 224, bx1 = 0, by1 = 0, fx0 = kLW, fy0 = 224, fx1 = 0, fy1 = 0;
  for (size_t i = 0; i < logo.size(); i++)
    for (int y = 0; y < 224; y++) for (int x = 0; x < kLW; x++) {
      uint32_t& p = logo[i][y * kLW + x];
      if (p == 0) { p = kKey; continue; }
      bx0 = std::min(bx0, x); bx1 = std::max(bx1, x + 1); by0 = std::min(by0, y); by1 = std::max(by1, y + 1);
      if (i + 1 == logo.size()) { fx0 = std::min(fx0, x); fx1 = std::max(fx1, x + 1); fy0 = std::min(fy0, y); fy1 = std::max(fy1, y + 1); }
    }
  if (bx1 <= bx0 || fx1 <= fx0) return false;
  // twice the centre, so an odd width stays exact
  const int cx2 = fx0 + fx1, cy2 = fy0 + fy1;
  const int hw2 = std::max(cx2 - 2 * bx0, 2 * bx1 - cx2) + 4, hh2 = std::max(cy2 - 2 * by0, 2 * by1 - cy2) + 4;
  const int ox = (cx2 - hw2) / 2, oy = (cy2 - hh2) / 2, lw = hw2, lh = hh2;   // (may start off the picture)
  for (auto& fr : logo) {
    std::vector<uint32_t> cut((size_t)lw * lh, kKey);
    for (int y = 0; y < lh; y++) {
      const int sy = oy + y;
      if (sy < 0 || sy >= 224) continue;
      for (int x = 0; x < lw; x++) {
        const int sx = ox + x;
        if (sx >= 0 && sx < kLW) cut[(size_t)y * lw + x] = fr[(size_t)sy * kLW + sx];
      }
    }
    fr = std::move(cut);
  }
  for (int i = 0; i < kLogoHold; i++) logo.push_back(logo.back());   // (merged into one long frame)
  if (progress) progress->store(85);
  if (cancel && cancel->load()) return false;

  const std::string heroPath = dir + "/hero.gif", lowPath = dir + "/hero-bottom.gif", logoPath = dir + "/logo.gif",
                    tunePath = dir + "/jingle.wav";
  auto drop = [&] {
    for (auto* p : {&heroPath, &lowPath, &logoPath, &tunePath}) remove((*p + ".part").c_str());
  };
  if (!writeGif(heroPath + ".part", hero, kHeroW, kHeroH, kHeroScale, kStep * 100 / 60)) { drop(); return false; }
  if (progress) progress->store(89);
  if (!writeGif(lowPath + ".part", low, kLowW, kLowH, kLowScale, kStep * 100 / 60)) { drop(); return false; }
  if (progress) progress->store(93);
  if (!writeGif(logoPath + ".part", logo, lw, lh, kLogoScale, kStep * 100 / 60, kKey)) { drop(); return false; }
  if (progress) progress->store(97);
  if (!writeWav(tunePath + ".part", tune)) { drop(); return false; }
  if (rename((heroPath + ".part").c_str(), heroPath.c_str()) != 0 || rename((lowPath + ".part").c_str(), lowPath.c_str()) != 0 ||
      rename((logoPath + ".part").c_str(), logoPath.c_str()) != 0 ||
      rename((tunePath + ".part").c_str(), tunePath.c_str()) != 0) { drop(); return false; }
  if (progress) progress->store(100);
  return true;
}

}  // namespace launcher_art
}  // namespace ebt
