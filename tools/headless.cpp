// Headless script runner used for development/testing: runs the core without a
// window, driven by a small command script, and can dump screenshots / RAM.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <map>
#include <chrono>
#include <zlib.h>
#include "indoor.h"
#include "engine.h"
#include "cheats.h"
#include "areas.h"
#include "icons.h"
#include "launcher_art.h"
extern "C" {
#include "snes.h"
int ppu_windowEdge(Ppu* ppu, int w, bool left, int y);
}
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static ebt::Engine eng;
static Snes* snes;
static std::vector<uint8_t> pix(512 * 480 * 4);
static int16_t audio[2 * 800];
static std::string outdir = "out";

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {});
}
// Trailer capture: "rec file" writes every following frame (top picture with its
// sub-pixel scroll and fixed mask, bottom screen, sound) deflated to `file`, until "stop".
static std::vector<uint8_t> pcBits;   // pcprof: code addresses run while on
static void (*pcPrev)(void*, uint32_t) = nullptr;
static void pcHook(void* m, uint32_t pc) { pcBits[pc >> 3 & 0x1fffff] |= 1 << (pc & 7); if (pcPrev) pcPrev(m, pc); }
// watch lo hi [n]: print the code that writes work RAM in [lo,hi) (cheats research)
static uint32_t watchLo = 0, watchHi = 0; static int watchLeft = 0;
static void watchHook(Snes* s, uint32_t adr, uint8_t val) {
  uint32_t a = adr;
  if ((a & 0xFE0000) == 0x7E0000) a &= 0x1FFFF; else if ((a & 0xFFFF) < 0x2000 && !(a & 0x400000)) a &= 0x1FFF; else return;
  if (a >= watchLo && a < watchHi && watchLeft > 0) { watchLeft--; printf("watch f%u [%05x]=%02x pc=%02x%04x\n", s->frames, a, val, s->cpu->k, s->cpu->pc); }
}
// fakewater: as if the leader stood in deep water (surface flags C) at the walking step routines
static void (*waterPrev)(void*, uint32_t) = nullptr;
static void waterHook(void* m, uint32_t pc) { if (pc == 0xC02DAA || pc == 0xC03032) ((Snes*)m)->cpu->x |= 0x0C; if (waterPrev) waterPrev(m, pc); }
static gzFile recF = nullptr;
static void recordFrame() {
  if (!recF) return;
  int hdr[4] = {eng.topW(), eng.topH(), eng.topShiftX4(), eng.topShiftY4()};
  gzwrite(recF, hdr, sizeof hdr);
  gzwrite(recF, eng.topPixels(), eng.topW() * eng.topH() * 4);
  gzwrite(recF, eng.topFixed(), eng.topW() * eng.topH());
  gzwrite(recF, eng.bottomPixels(), eng.bottomW() * eng.bottomH() * 4);
  gzwrite(recF, audio, sizeof audio);
}
// A stand-in RetroAchievements server (raserve dir): each web request is answered with
// dir/<r>.json (r = the request's "r" parameter) and every picture with a test pattern.
static std::string raDir;
static void raServe() {
  if (raDir.empty()) return;
  ebt::Achievements::Request q;
  while (eng.achievements().takeRequest(q)) {
    if (q.image) {
      std::vector<uint32_t> px(64 * 64);
      // a different little picture per address: a coloured disc with a ring, on a tinted ground
      uint32_t hsh = 2166136261u; for (char ch : q.url) hsh = (hsh ^ (uint8_t)ch) * 16777619u;
      uint32_t fg = 0x404040 | (hsh & 0xbfbfbf), bg = (hsh >> 3 & 0x3f3f3f) | 0x101010;
      int cx = 24 + (hsh >> 8) % 16, cy = 24 + (hsh >> 12) % 16, rr = 14 + (hsh >> 16) % 10;
      for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { int d = (x - cx) * (x - cx) + (y - cy) * (y - cy); px[y * 64 + x] = d < rr * rr ? (d > (rr - 5) * (rr - 5) ? 0xffffff : fg) : bg; }
      if (getenv("RAICONS")) {   // trailer footage: one of the app's own item icons, on a tinted tile with a frame
        for (int k = 0; k < 400; k++) {
          const ebt::Image& ic = ebt::itemIcon(eng.game(), 1 + (hsh + k * 7919u) % 250);
          int n = 0; for (uint32_t p : ic.px) n += p != 0;
          if (n < 40) continue;
          for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) px[y * 64 + x] = (x < 3 || y < 3 || x > 60 || y > 60) ? 0x1c1428 : bg + 0x202020;
          int sc = 64 / std::max(ic.w, ic.h) - 1, ox = (64 - ic.w * sc) / 2, oy = (64 - ic.h * sc) / 2;
          for (int y = 0; y < ic.h * sc; y++) for (int x = 0; x < ic.w * sc; x++) { uint32_t p = ic.px[(y / sc) * ic.w + x / sc]; if (p) px[(oy + y) * 64 + ox + x] = p & 0xffffff; }
          break;
        }
      }
      printf("ra image %d %s\n", q.id, q.url.c_str());
      eng.achievements().imageDone(q.id, 64, 64, px.data());
      continue;
    }
    std::string all = q.url + "&" + q.post, r;
    size_t at = all.find("r=");
    while (at != std::string::npos && at > 0 && all[at - 1] != '&' && all[at - 1] != '?') at = all.find("r=", at + 1);
    if (at != std::string::npos) r = all.substr(at + 2, all.find('&', at) - at - 2);
    std::string post = q.post;
    for (const char* k : {"p=", "t="}) { size_t a = post.find(k); if (a != std::string::npos && (a == 0 || post[a - 1] == '&')) post.replace(a + 2, post.find('&', a) == std::string::npos ? std::string::npos : post.find('&', a) - a - 2, "*"); }
    std::ifstream f(raDir + "/" + r + ".json");
    std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    printf("ra request %d r=%s ua=[%s] post=[%s] -> %s\n", q.id, r.c_str(), q.userAgent.c_str(), post.c_str(), body.empty() ? "no answer" : "answered");
    eng.achievements().requestDone(q.id, body.empty() ? 404 : 200, body);
  }
}
static void writePng(const std::string& name, const uint32_t* p, int w, int h, int scale);
static int g_textId = -1;   // textsweep: the text on screen (named in WIDEMOVE lines)
static void frame() {
  static const bool god = getenv("GOD") != nullptr;   // tests: the party's HP kept full
  if (god) {
    uint8_t* r = snes->ram;
    auto w16 = [&](uint32_t a, int v) { r[a] = (uint8_t)v; r[a + 1] = (uint8_t)(v >> 8); };
    for (int s = 0; s < 8; s++) {
      uint32_t b = 0x9FAC + s * 0x4E;
      if (r[b + 0x0C] && r[b + 0x0E] == 0) { w16(b + 0x11, 900); w16(b + 0x13, 900); for (int k = 0; k < 7; k++) r[b + 0x1D + k] = 0; }
    }
    for (int id = 0; id < 4; id++) { uint32_t c = 0x99CE + 95 * id; w16(c + 69, 900); w16(c + 71, 900); for (int k = 0; k < 7; k++) r[c + 14 + k] = 0; }
  }
  eng.runFrame();
  static const bool goodsLog = getenv("GOODSLOG") != nullptr;   // tests: Use / Give / Drop as it goes
  if (goodsLog) { static std::string was; std::string g = eng.goodsDebug(); if (g != was) printf("f%u %s\n", (unsigned)snes->frames, g.c_str()); was = g; }
  raServe();
  static const bool hapLog = getenv("HAPLOG") != nullptr;   // tests: each vibration the app would play
  if (int h = eng.ui().takeHaptic(); h && hapLog) printf("haptic %d at frame %d\n", h, (int)snes->frames);
  eng.audio(audio, 800);
  recordFrame();
  // WIDECHECK=1: any word of the wide message box that moves while it stays up (a sweep's
  // whole run), and the frames it happened on
  static const bool wideCheck = getenv("WIDECHECK") != nullptr;
  // SHOTRANGE="from to": the top screen on each of those frames (fr_<frame>.png)
  static unsigned shotFrom = 0, shotTo = 0;
  static const bool shotRange = getenv("SHOTRANGE") && sscanf(getenv("SHOTRANGE"), "%u %u", &shotFrom, &shotTo) == 2;
  if (shotRange && snes->frames >= shotFrom && snes->frames <= shotTo) {
    char nm[48]; snprintf(nm, sizeof nm, "fr_%u", (unsigned)snes->frames);
    writePng(nm, eng.topPixels(), eng.topW(), eng.topH(), 1);
  }
  if (wideCheck) {
    static std::map<std::pair<int, int>, std::pair<int, int>> was;
    static int pages = -1;
    const auto& g = eng.wideBox().geom();
    if (!eng.wideBox().active()) { was.clear(); return; }
    if (g.pages != pages) { was.clear(); pages = g.pages; }
    std::map<std::pair<int, int>, std::pair<int, int>> now;
    for (const auto& w : g.words) now[{w[0], w[1]}] = {w[2], w[3]};
    // WIDESHOT=1 too: the top screen just before and as the words moved
    static const bool wideShot = getenv("WIDESHOT") != nullptr;
    static std::vector<uint32_t> prev;
    bool moved = false;
    for (const auto& kv : now) {
      auto it = was.find(kv.first);
      if (it != was.end() && it->second.first == kv.second.first && it->second.second != kv.second.second) {
        printf("WIDEMOVE f%u line %d col %d x %d -> %d text %d\n", (unsigned)snes->frames, kv.first.first, kv.first.second, it->second.second, kv.second.second, g_textId);
        moved = true;
      }
    }
    if (wideShot) {
      if (moved && !prev.empty()) {
        char nm[64];
        snprintf(nm, sizeof nm, "wm_f%u_a", (unsigned)snes->frames); writePng(nm, prev.data(), eng.topW(), eng.topH(), 1);
        snprintf(nm, sizeof nm, "wm_f%u_b", (unsigned)snes->frames); writePng(nm, eng.topPixels(), eng.topW(), eng.topH(), 1);
      }
      prev.assign(eng.topPixels(), eng.topPixels() + eng.topW() * eng.topH());
    }
    was.swap(now);
  }
}
static void writePng(const std::string& name, const uint32_t* p, int w, int h, int scale) {
  std::vector<uint8_t> rgb(w * scale * h * scale * 3);
  for (int y = 0; y < h * scale; y++)
    for (int x = 0; x < w * scale; x++) {
      uint32_t v = p[(y / scale) * w + x / scale];
      uint8_t* d = &rgb[(y * w * scale + x) * 3];
      d[0] = v >> 16; d[1] = v >> 8; d[2] = v;
    }
  stbi_write_png((outdir + "/" + name + ".png").c_str(), w * scale, h * scale, 3, rgb.data(), w * scale * 3);
}
static void shot(const std::string& name) { writePng(name, eng.topPixels(), eng.topW(), eng.topH(), 1); }
static const std::map<std::string, int> btn = {{"B",0},{"Y",1},{"SELECT",2},{"START",3},{"UP",4},{"DOWN",5},{"LEFT",6},{"RIGHT",7},{"A",8},{"X",9},{"L",10},{"R",11}};

int main(int argc, char** argv) {
  if (argc < 3) { fprintf(stderr, "usage: headless rom script [outdir]\n"); return 1; }
  if (getenv("LINEBUF")) setvbuf(stdout, nullptr, _IOLBF, 0);   // keep output when the run aborts at exit
  if (argc > 3) outdir = argv[3];
  auto rom = readFile(argv[1]);
  if (!eng.loadRom(rom.data(), rom.size(), outdir)) return 1;
  snes = eng.snes();
  for (auto& b : eng.guide().unknownItems(eng.game())) fprintf(stderr, "guide: unknown item '%s'\n", b.c_str());
  std::ifstream sc(argv[2]);
  std::string line;
  while (std::getline(sc, line)) {
    fflush(stdout);   // the tool aborts at exit: keep what each command printed
    std::istringstream is(line);
    std::string cmd; is >> cmd;
    if (cmd.empty() || cmd[0] == '#') continue;
    if (cmd == "wait") { int n; is >> n; while (n--) frame(); }
    else if (cmd == "waitmove") {   // waitmove [max]: frames until Ness moves
      int n = 400, k = 0; is >> n; int x = eng.game().posX(), y = eng.game().posY();
      while (k < n && eng.game().posX() == x && eng.game().posY() == y) { frame(); k++; }
      printf("waitmove %d frames, now %d,%d\n", k, eng.game().posX(), eng.game().posY());
    }
    else if (cmd == "trace") {   // trace N every: real frames, printing position and screen
      int n = 100, ev = 5; is >> n >> ev;
      for (int f = 1; f <= n; f++) { frame(); if (f % ev == 0) printf("t%d %d,%d/%d ", f, eng.game().posX(), eng.game().posY(), snes->ppu->forcedBlank ? -1 : snes->ppu->brightness); }
      printf("\n");
    }
    else if (cmd == "hidetop") { int v; is >> v; auto st = eng.ui().settings(); st.battleHideTop = v != 0; eng.ui().setSettings(st); }
    else if (cmd == "menulog") {   // menulog N: N frames, the open menu on each
      int n; is >> n;
      while (n--) {
        frame();
        auto m = eng.menuDebug();
        printf("f%u menu %d cur %d n %zu %s\n", (unsigned)snes->frames, m.active, m.cur, m.items.size(), m.items.empty() ? "" : m.items[0].label.c_str());
      }
    }
    else if (cmd == "rec") { std::string n; is >> n; recF = gzopen(n.c_str(), "wb1"); }
    else if (cmd == "stop") { if (recF) gzclose(recF); recF = nullptr; }
    else if (cmd == "smoothscroll") { int v; is >> v; eng.setSmoothScroll(v != 0); }
    else if (cmd == "touchdown") { int x, y; is >> x >> y; eng.touch(x, y, 0); }
    else if (cmd == "touchup") { int x, y; is >> x >> y; eng.touch(x, y, 2); }
    else if (cmd == "press") { std::string b; int n = 4, after = 12; is >> b >> n >> after;
      eng.setButton(btn.at(b), true); while (n--) frame();
      eng.setButton(btn.at(b), false); while (after--) frame(); }
    else if (cmd == "hold") { std::string b; is >> b; eng.setButton(btn.at(b), true); }
    else if (cmd == "release") { std::string b; is >> b; eng.setButton(btn.at(b), false); }
    else if (cmd == "shot") { std::string n; is >> n; shot(n); }
    else if (cmd == "margins") {   // share of black pixels in the widescreen sides and in the middle
      const uint32_t* p = eng.topPixels(); int W = eng.topW(), H = eng.topH(), ex = (W - 256) / 2;
      long side = 0, sideN = 0, mid = 0, midN = 0;
      for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        bool blk = (p[y * W + x] & 0xffffff) == 0;
        if (x < ex || x >= ex + 256) { side += blk; sideN++; } else { mid += blk; midN++; }
      }
      printf("margins side %ld%% mid %ld%%\n", sideN ? side * 100 / sideN : 0, midN ? mid * 100 / midN : 0);
    }
    else if (cmd == "bshot") { std::string n; is >> n; writePng(n, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 2); }
    else if (cmd == "wide") { int e; is >> e; eng.setWidescreen(e); }
    else if (cmd == "winm") { Ppu* p = snes->ppu; for (int y = 41; y < 190; y += 12) printf("  y%3d e1 %d..%d\n", y, ppu_windowEdge(p, 0, true, y), ppu_windowEdge(p, 0, false, y));
      printf("  raw"); for (int y = 44; y < 62; y++) printf(" %d", p->winEdges[0][0][y]); printf("\n"); }
    else if (cmd == "win") { Ppu* p = snes->ppu; printf("win clip%d prevent%d", p->clipMode, p->preventMathMode); for (int i = 0; i < 6; i++) printf(" L%d:%d%d%d%d m%d mw%d sw%d", i, p->windowLayer[i].window1enabled, p->windowLayer[i].window1inversed, p->windowLayer[i].window2enabled, p->windowLayer[i].window2inversed, p->windowLayer[i].maskLogic, i < 5 ? p->layer[i].mainScreenWindowed : 0, i < 5 ? p->layer[i].subScreenWindowed : 0); printf("\n"); for (int y = 1; y < 225; y++) printf("  y%3d w1 %3d-%3d%c w2 %3d-%3d%c  e1 %d..%d e2 %d..%d\n", y, p->winEdges[0][0][y], p->winEdges[0][1][y], p->winEdges[0][2][y] ? ' ' : 'x', p->winEdges[1][0][y], p->winEdges[1][1][y], p->winEdges[1][2][y] ? ' ' : 'x', ppu_windowEdge(p, 0, true, y), ppu_windowEdge(p, 0, false, y), ppu_windowEdge(p, 1, true, y), ppu_windowEdge(p, 1, false, y)); }
    else if (cmd == "autoplay") {   // autoplay frames [label]: in battle, Paula picks `label` (Pray) from the bottom screen; the rest mash A
      int n; std::string want = "Pray"; is >> n >> want; int lastScr = -1, held = 0, cool = 0, trace = 0;
      for (int f = 0; f < n; f++) {
        const auto& bv = eng.ui().battleView();
        int sc = (int)eng.ui().screen();
        if (sc != lastScr) { printf("autoplay f%u screen %d blank %d bright %d foes %zu won %d\n", (unsigned)snes->frames, sc, snes->ppu->forcedBlank, snes->ppu->brightness, bv.foes.size(), bv.won); lastScr = sc; }
        if (trace > 0 && trace-- % 3 == 0) { printf("  trace f%u menu %d active %d cur %d", (unsigned)snes->frames, bv.menu, bv.active, bv.cmd.cur); if (bv.cmd.cur >= 0 && bv.cmd.cur < (int)bv.cmd.items.size()) printf(" %s", bv.cmd.items[bv.cmd.cur].label.c_str()); printf("\n"); }
        if (held > 0) { if (--held == 0) eng.setButton(btn.at("A"), false); }
        else if (cool > 0) cool--;
        else if (bv.menu && bv.active == 2 && sc == (int)ebt::Screen::Battle) {
          for (const auto& it : bv.cmd.items) if (it.label == want) { eng.ui().chooseMenu(it.slot); printf("autoplay f%u chose %s slot %d cur %d items:", (unsigned)snes->frames, want.c_str(), it.slot, bv.cmd.cur); for (const auto& q : bv.cmd.items) printf(" %s(%d@%d,%d)", q.label.c_str(), q.slot, q.x, q.y); printf("\n"); cool = 90; trace = 90; break; }
        }
        else if (f % 10 == 0) {   // A only where it answers something: another member's commands, or a target prompt
          bool target = bv.allyTarget != 0;
          for (const auto& fo : bv.foes) target = target || fo.target;
          bool hasWant = false;
          for (const auto& it : bv.cmd.items) hasWant = hasWant || it.label == want;
          if ((bv.menu && (bv.active != 2 || !hasWant)) || target || sc != (int)ebt::Screen::Battle) { eng.setButton(btn.at("A"), true); held = 3; }
          else if (f % 60 == 0 && !(bv.menu && bv.active == 2)) { eng.setButton(btn.at("A"), true); held = 1; }   // talk waiting for a press
        }
        frame();
      }
      eng.setButton(btn.at("A"), false);
    }
    else if (cmd == "lum") {   // lum: both screens' average brightness, the game's brightness, our screen and swirl phase
      auto avg = [](const uint32_t* p, size_t n) { long s = 0; for (size_t i = 0; i < n; i += 7) s += ((p[i] >> 16 & 255) + (p[i] >> 8 & 255) + (p[i] & 255)) / 3; return s / (long)((n + 6) / 7); };
      const auto& bv = eng.ui().battleView();
      printf("lum f%u top %ld bottom %ld bright %d blank %d screen %d pre %d won %d menu %d\n", (unsigned)snes->frames,
             avg(eng.topPixels(), (size_t)eng.topW() * eng.topH()), avg(eng.bottomPixels(), (size_t)eng.bottomW() * eng.bottomH()),
             snes->ppu->brightness, snes->ppu->forcedBlank, (int)eng.ui().screen(), eng.ui().preBattle(), bv.won, bv.menu);
    }
    else if (cmd == "bstate") { const auto& bv = eng.ui().battleView(); printf("bstate f%u screen %d won %d foes %zu bright %d blank %d st1 %d hp1 %d\n", (unsigned)snes->frames, (int)eng.ui().screen(), bv.won, bv.foes.size(), snes->ppu->brightness, (int)snes->ppu->forcedBlank, eng.game().character(1).status[0], eng.game().character(1).hp);
      { long s = 0; const uint32_t* bp = eng.bottomPixels(); int n = eng.bottomW() * eng.bottomH(); for (int i = 0; i < n; i++) s += (bp[i] >> 16 & 255) + (bp[i] >> 8 & 255) + (bp[i] & 255); printf("  bottom mean %ld\n", s / n / 3); } }
    else if (cmd == "pcprof") {   // pcprof on | pcprof off file: the set of code addresses run in between
      std::string w, n; is >> w >> n;
      if (w == "on") { pcBits.assign(0x200000, 0); if (snes->cpu->execHook != pcHook) { pcPrev = snes->cpu->execHook; snes->cpu->execHook = pcHook; } }
      else { snes->cpu->execHook = pcPrev; std::ofstream(n, std::ios::binary).write((char*)pcBits.data(), pcBits.size()); }
    }
    else if (cmd == "bcage") { int n; is >> n; std::map<unsigned,int> h; int inB = 0; for (int i = 0; i < n; i++) { frame(); unsigned g = eng.patches().battleCodeAge(); h[g > 9 ? 99 : g]++; inB += eng.ui().screen() == ebt::Screen::Battle; } printf("bcage"); for (auto& e : h) printf(" %u:%d", e.first, e.second); printf(" battleScreen %d\n", inB); }
    else if (cmd == "bcstart") { int n; is >> n; int last = -1; for (int i = 0; i < n; i++) { frame(); const Ppu* p = snes->ppu; bool lay = !p->forcedBlank && !p->bgLayer[0].tilemapWider && ((p->mode == 1 && p->bgLayer[0].tilemapAdr == 0x5800 && p->bgLayer[1].tilemapAdr == 0x5c00) || (p->mode == 0 && p->bgLayer[1].tilemapAdr == 0x5800 && p->bgLayer[2].tilemapAdr == 0x5c00)); unsigned g = eng.patches().battleCodeAge(); int st = lay * 100 + (g > 9 ? 99 : (int)g); if (st != last) printf("bcstart f%d layout %d age %u bright %d\n", i, lay, g, p->brightness); last = st; } }
    else if (cmd == "ppu") { Ppu* p = snes->ppu; printf("mode %d", p->mode); for (int i = 0; i < 4; i++) printf(" | bg%d h%d v%d map%04x %c%c tiles%04x main%d", i + 1, p->bgLayer[i].hScroll, p->bgLayer[i].vScroll, p->bgLayer[i].tilemapAdr, p->bgLayer[i].tilemapWider ? 'W' : '-', p->bgLayer[i].tilemapHigher ? 'H' : '-', p->bgLayer[i].tileAdr, p->layer[i].mainScreenEnabled);
      printf(" | sub %d%d%d%d%d math %d%d%d%d%d%d add%d subtr%d half%d fixed %d,%d,%d | battle %d text %d\n", p->layer[0].subScreenEnabled, p->layer[1].subScreenEnabled, p->layer[2].subScreenEnabled, p->layer[3].subScreenEnabled, p->layer[4].subScreenEnabled,
             p->mathEnabled[0], p->mathEnabled[1], p->mathEnabled[2], p->mathEnabled[3], p->mathEnabled[4], p->mathEnabled[5], p->addSubscreen, p->subtractColor, p->halfColor, p->fixedColorR, p->fixedColorG, p->fixedColorB,
             eng.ui().screen() == ebt::Screen::Battle, p->textLayer); }
    else if (cmd == "sprites") {   // sprites first last name: sheet of overworld sprite groups, facing down
      int a, b; std::string n; is >> a >> b >> n;
      const int cols = 10, cw = 40, chh = 56;
      int rows = (b - a) / cols + 1;
      ebt::Canvas cv(cols * cw, rows * chh);
      cv.clear(0x303040);
      cv.setFont(&eng.game().font());
      for (int gi = a; gi <= b; gi++) {
        int x = ((gi - a) % cols) * cw, y = ((gi - a) / cols) * chh;
        cv.blit(eng.game().sprite(gi, 2, 0), x + 4, y + 2);
        cv.text(x + 2, y + 40, std::to_string(gi), 0xffffff);
      }
      writePng(n, cv.data(), cv.w(), cv.h(), 2);
    }
    else if (cmd == "raserve") { is >> raDir; raServe(); }
    else if (cmd == "ralogin") { std::string u, p; is >> u >> p; eng.achievements().login(u, p); raServe(); }
    else if (cmd == "ralogout") eng.achievements().logout();
    else if (cmd == "rafake") {   // rafake head|title|sub: a pop-up, as an unlock shows one
      std::string rest; std::getline(is, rest); while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
      size_t a = rest.find('|'), b = rest.find('|', a + 1);
      eng.achievements().notify(rest.substr(0, a), rest.substr(a + 1, b - a - 1), rest.substr(b + 1), "https://example.invalid/badge.png");
      raServe();
    }
    else if (cmd == "alphasim") {   // alphasim frames every: from here, hold each of the 8 ways; print where Ness is and the screen's brightness
      int fr = 150, ev = 10; is >> fr >> ev;
      static const int W[8][2] = {{4, -1}, {4, 7}, {7, -1}, {5, 7}, {5, -1}, {5, 6}, {6, -1}, {4, 6}};
      std::vector<uint8_t> base(4 << 20); int n = snes_saveState(snes, base.data()); base.resize(n);
      for (int d = 0; d < 8; d++) {
        snes_loadState(snes, base.data(), n);
        for (int b = 4; b <= 7; b++) snes_setButtonState(snes, 1, b, false);
        for (int b : W[d]) if (b >= 0) snes_setButtonState(snes, 1, b, true);
        printf("way %d:", d);
        for (int f = 1; f <= fr; f++) { snes->ppu->skipRender = true; snes_runFrame(snes); snes->ppu->skipRender = false;
          if (f % ev == 0) printf(" %d,%d/%d", eng.game().posX(), eng.game().posY(), snes->ppu->forcedBlank ? -1 : snes->ppu->brightness); }
        printf("\n");
      }
      for (int b = 4; b <= 7; b++) snes_setButtonState(snes, 1, b, false);
      snes_loadState(snes, base.data(), n);
    }
    else if (cmd == "teleports") { for (auto& d : eng.game().teleportDests()) { printf("teleport %s flag %x %s\n", d.name.c_str(), d.flag, eng.game().eventFlag(d.flag) ? "open" : "closed"); printf("  at %d %d\n", d.x, d.y); } }
    else if (cmd == "compendium") {   // compendium: done/total, and each entry still listed but not done
      auto& g = eng.game(); auto& t = eng.tracker();
      int d, n; t.compendium(g, d, n);
      printf("compendium %d/%d\n", d, n);
      for (int i = 1; i < ebt::kNumEnemies; i++)
        if (g.enemyIsReal(i) && g.enemyKind(i) == i && t.kindListed(g, i) && !t.kindDone(g, i))
          printf("compendium missing %d %s%s\n", i, g.enemyName(i).c_str(), g.enemyMissable(i) ? " (missable)" : "");
    }
    else if (cmd == "rastatus") {
      auto& a = eng.achievements();
      printf("ra hash %s state %d user [%s] game %d [%s] unlocked %d/%d points %d/%d msg [%s] wantLogin %d\n", a.hash().c_str(), (int)a.state(), a.user().c_str(), a.gameLoaded(), a.gameTitle().c_str(), a.unlocked(), a.total(), a.pointsUnlocked(), a.pointsTotal(), a.message().c_str(), a.loginWanted());
      for (auto& e : a.list()) printf("ra  %s %d [%s] %s\n", e.unlocked ? "+" : "-", e.points, e.title.c_str(), e.desc.c_str());
    }
    else if (cmd == "tab") { int t; is >> t; eng.ui().setTab(t); }
    else if (cmd == "importsave") {   // importsave file: as the app does with a chosen save file
      std::string n; is >> n; std::ifstream f(n, std::ios::binary);
      std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      int code = f ? eng.importSave(d.data(), d.size()) : 3; eng.ui().setImportResult(code);
      printf("importsave %s: %d (import asked %d)\n", n.c_str(), code, (int)eng.ui().takeImportRequest());
    }
    else if (cmd == "setopt") {   // setopt tabsBottom 1 (only the options tests need)
      std::string k; int v; is >> k >> v; auto st = eng.ui().settings();
      if (k == "tabsBottom") st.tabsBottom = v; else if (k == "haptics") st.haptics = v; else if (k == "mapHintDone") st.mapHintDone = v; else if (k == "tourDone") st.tourDone = v; else if (k == "cheatNoDadCall") st.cheatNoDadCall = v; else if (k == "cheatTeleport") st.cheatTeleport = v; else if (k == "modernControls") st.modernControls = v;
      eng.ui().setSettings(st);
    }
    else if (cmd == "drag") {   // drag x0 y0 x1 y1 steps: a finger moved across the bottom screen
      int x0, y0, x1, y1, n = 8; is >> x0 >> y0 >> x1 >> y1 >> n;
      eng.touch(x0, y0, 0);
      for (int i = 1; i <= n; i++) eng.touch(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, 1);
      eng.touch(x1, y1, 2);
    }
    else if (cmd == "findgroup") {   // findgroup word: enemy groups whose line-up has an enemy with that word in its name
      std::string wd; is >> wd; const uint8_t* rom = snes->cart->rom;
      for (int g = 0; g < 484; g++) {
        const uint8_t* e = rom + 0x10C60D + g * 8;
        uint32_t p = (e[0] | e[1] << 8 | e[2] << 16) - 0xC00000;
        if (p >= 0x2FFFF0) continue;
        std::string line; bool hit = false;
        for (int k = 0; k < 8 && rom[p] != 0xFF; k++, p += 3) {
          int cnt = rom[p], id = rom[p + 1] | rom[p + 2] << 8;
          const std::string& nm = eng.game().enemyName(id);
          if (nm.find(wd) != std::string::npos) hit = true;
          line += " " + std::to_string(cnt) + "x " + nm;
        }
        if (hit) printf("group %d:%s\n", g, line.c_str());
      }
      fflush(stdout);
    }
    else if (cmd == "findzone") {   // findzone M (hex): every 256x128 sector of music zone M
      std::string m; is >> m; int mz = std::stoi(m, nullptr, 16);
      for (int y = 64; y < 10240; y += 128)
        for (int x = 128; x < 8192; x += 256)
          if (eng.game().sectorMusic(x, y) == mz) printf("zone %x sector %d,%d\n", mz, x, y);
      fflush(stdout);
    }
    else if (cmd == "roam") {   // roam N seed: wander on the Map tab, win any battle (enemies to 1 HP, mash A); log the map recorder and battles
      int n, seed; is >> n >> seed; unsigned rng = (unsigned)seed;
      const char* dirs[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
      int dir = 0, lx = -1, ly = -1, still = 0; bool inB = false; std::string last; unsigned ch = eng.worldMap().changes(); int lastRec = 0;
      eng.ui().setTab(2);
      for (int f = 0; f < n; f++) {
        bool b = eng.ui().screen() == ebt::Screen::Battle;
        if (b != inB) { printf("roam f%d %s pos %d,%d\n", f, b ? "BATTLE" : "battle over", eng.game().posX(), eng.game().posY()); inB = b; for (auto d : dirs) eng.setButton(btn.at(d), false); }
        if (b) {
          for (int s = 8; s < 32; s++) {
            uint8_t* r = snes->ram; uint32_t a = 0x9FAC + s * 0x4E;
            if (r[a + 0x0C] && r[a + 0x0E] && (r[a + 0x11] | r[a + 0x12] << 8) > 1) { r[a + 0x11] = 1; r[a + 0x12] = 0; r[a + 0x13] = 1; r[a + 0x14] = 0; }
          }
          eng.setButton(btn.at("A"), f % 16 < 3);
        } else {
          eng.setButton(btn.at("A"), false);
          int x = eng.game().posX(), y = eng.game().posY();
          still = (x == lx && y == ly) ? still + 1 : 0; lx = x; ly = y;
          if (f % 60 == 0 || still > 8) { eng.setButton(btn.at(dirs[dir]), false); rng = rng * 1103515245u + 12345u; dir = (rng >> 16) % 4; eng.setButton(btn.at(dirs[dir]), true); still = 0; }
          if (f % 200 == 7) eng.setButton(btn.at("B"), true); else eng.setButton(btn.at("B"), false);   // close any text
        }
        frame();
        bool rec = eng.worldMap().changes() != ch; ch = eng.worldMap().changes(); if (rec) lastRec = f;
        std::string s = eng.mapDebug() + " kind " + std::to_string(eng.ui().mapKind());
        if (getenv("ROAMSHOT") && f % 150 == 0) writePng("roam_" + std::to_string(seed) + "_" + std::to_string(f), eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
        if (!b && (s != last || f % 120 == 0)) { printf("roam f%d pos %d,%d %s lastrec %d\n", f, eng.game().posX(), eng.game().posY(), s.c_str(), f - lastRec); last = s; }
      }
      for (auto d : dirs) eng.setButton(btn.at(d), false);
      fflush(stdout);
    }
    else if (cmd == "mapdbg") {   // mapdbg N: N frames; print the map recorder's state each time it changes, and each map change
      int n; is >> n; std::string last; unsigned ch = eng.worldMap().changes();
      for (int f = 0; f < n; f++) {
        frame();
        std::string s = eng.mapDebug() + " kind " + std::to_string(eng.ui().mapKind());
        bool rec = eng.worldMap().changes() != ch; ch = eng.worldMap().changes();
        if (s != last || (rec && f % 30 == 0)) { printf("mapdbg f%d pos %d,%d %s%s\n", f, eng.game().posX(), eng.game().posY(), s.c_str(), rec ? " REC" : ""); last = s; }
      }
      fflush(stdout);
    }
    else if (cmd == "goods") { ebt::GoodsRequest r; is >> r.member >> r.slot >> r.action >> r.target; eng.ui().requestGoods(r); }
    else if (cmd == "tap") { int x, y; is >> x >> y; eng.touch(x, y, 0); eng.touch(x, y, 2); }
    else if (cmd == "ui") { int a; is >> a; eng.uiAction((ebt::UiAction)a); }
    else if (cmd == "poke") { unsigned a, v; is >> std::hex >> a >> v; snes->ram[a & 0x1ffff] = v; }
    else if (cmd == "peek") { unsigned a, n; is >> std::hex >> a >> n; printf("peek %05x:", a); for (unsigned i = 0; i < n; i++) printf(" %02x", snes->ram[(a + i) & 0x1ffff]); printf("\n"); }   // peek addr count (hex)
    else if (cmd == "ramdump") { std::string n; is >> n; FILE* f = fopen(n.c_str(), "wb"); if (f) { fwrite(snes->ram, 1, 0x20000, f); fclose(f); } }   // ramdump path: all 128 KB of work RAM
    else if (cmd == "save") { std::string n; is >> n; std::vector<uint8_t> st(4 << 20); int sz = snes_saveState(snes, st.data());
      std::ofstream(n, std::ios::binary).write((char*)st.data(), sz); }
    else if (cmd == "load") { std::string n; is >> n; if (!eng.loadState(n)) fprintf(stderr, "load failed\n"); }
    else if (cmd == "iteminfo") {   // iteminfo first last: dump decoded item rows
      int a, b; is >> a >> b;
      for (int i = a; i <= b; i++) { ebt::ItemInfo it = eng.game().itemInfo(i);
        printf("%3d %-24s t=%02x $%d who=%x str=%d | %s\n", i, eng.game().itemName(i).c_str(), it.type, it.cost, it.who, it.strength, eng.game().itemHelp(i).c_str()); }
    }
    else if (cmd == "iconsheet") {   // every item's icon, 16 per row
      std::string n; is >> n;
      ebt::Canvas cv(16 * 20, 16 * 20); cv.clear(0x261f44);
      for (int i = 1; i < ebt::kNumItems; i++) if (eng.game().itemIsReal(i)) cv.blit(ebt::itemIcon(eng.game(), i), (i % 16) * 20 + 2, (i / 16) * 20 + 2);
      writePng(n, cv.data(), cv.w(), cv.h(), 3);
    }
    else if (cmd == "times") { double e, cp, u; eng.takeTimes(e, cp, u); printf("worst: emu %.2f capture %.2f ui %.2f ms\n", e, cp, u); }
    else if (cmd == "smooth") { const Ppu* p = snes->ppu; int fixedN = 0; for (int i = 0; i < eng.topW() * 224; i++) fixedN += eng.topFixed()[i]; printf("smooth h%d v%d sx%d sy%d fixed%d\n", p->snapH, p->snapV, eng.topShiftX4(), eng.topShiftY4(), fixedN); }
    else if (cmd == "romw") {   // romw fileoffset b0 b1 ...: patch the ROM copy (tests only)
      unsigned a, v; is >> std::hex >> a; while (is >> v) snes->cart->rom[(a++) % snes->cart->romSize] = (uint8_t)v; }
    else if (cmd == "npcs") {   // NPCs placed in the 3x3 areas around the player, with text pointers
      const uint8_t* rom = snes->cart->rom; const uint8_t* ram = snes->ram;
      int px = ram[0x9877] | ram[0x9878] << 8, py = ram[0x987B] | ram[0x987C] << 8;
      for (int ay = py / 256 - 1; ay <= py / 256 + 1; ay++) for (int ax = px / 256 - 1; ax <= px / 256 + 1; ax++) {
        if (ax < 0 || ay < 0 || ax >= 32 || ay >= 40) continue;
        int p = 0x0F61E7 + 2 * (ay * 32 + ax); int lst = 0x0F0000 | rom[p] | rom[p + 1] << 8;
        int n = rom[lst] | rom[lst + 1] << 8;
        for (int i = 0; i < n && i < 64; i++) {
          const uint8_t* e = rom + lst + 2 + i * 4; int id = e[0] | e[1] << 8;
          int cfg = 0x0F8985 + id * 17; uint32_t tp = rom[cfg + 9] | rom[cfg + 10] << 8 | rom[cfg + 11] << 16;
          printf("npc %4d at %5d,%5d (dist %d,%d) cfg %06x text %06x\n", id, ax * 256 + e[3], ay * 256 + e[2], ax * 256 + e[3] - px, ay * 256 + e[2] - py, cfg, tp);
        }
      }
    }
    else if (cmd == "npcfind") {   // npcfind word: placed objects anywhere whose text mentions it
      std::string w; is >> w;
      const uint8_t* rom = snes->cart->rom;
      for (int ay = 0; ay < 40; ay++) for (int ax = 0; ax < 32; ax++) {
        int p = 0x0F61E7 + 2 * (ay * 32 + ax); int lst = 0x0F0000 | rom[p] | rom[p + 1] << 8;
        int n = rom[lst] | rom[lst + 1] << 8;
        for (int i = 0; i < n && i < 64; i++) {
          const uint8_t* e = rom + lst + 2 + i * 4; int id = e[0] | e[1] << 8;
          int cfg = 0x0F8985 + id * 17; uint32_t tp = rom[cfg + 9] | rom[cfg + 10] << 8 | rom[cfg + 11] << 16;
          int spr = rom[cfg + 1] | rom[cfg + 2] << 8;
          std::string t = tp >= 0xC00000 ? eng.game().decodeScriptPublic(tp - 0xC00000) : std::string();
          std::string lt; for (char ch : t) lt += (char)std::tolower((unsigned char)ch);
          if (lt.find(w) != std::string::npos) printf("npc %4d sprite %3d at %5d,%5d: %.70s\n", id, spr, ax * 256 + e[3], ay * 256 + e[2], t.c_str());
        }
      }
    }
    else if (cmd == "npcsprite" || cmd == "bossnpc") {   // npcsprite n / bossnpc Enemy_Name: placements using that sprite
      int want = -1; std::string nm;
      if (cmd == "npcsprite") is >> want;
      else {
        std::getline(is, nm); while (!nm.empty() && nm[0] == ' ') nm.erase(0, 1);
        for (int i = 1; i < ebt::kNumEnemies; i++) if (eng.game().enemyName(i) == nm) { want = eng.game().enemyInfo(i).sprite; break; }
      }
      printf("== %s sprite %d\n", nm.c_str(), want);
      const uint8_t* rom = snes->cart->rom;
      for (int ay = 0; ay < 40 && want > 0; ay++) for (int ax = 0; ax < 32; ax++) {
        int p = 0x0F61E7 + 2 * (ay * 32 + ax); int lst = 0x0F0000 | rom[p] | rom[p + 1] << 8;
        int n = rom[lst] | rom[lst + 1] << 8;
        for (int i = 0; i < n && i < 64; i++) {
          const uint8_t* e = rom + lst + 2 + i * 4; int id = e[0] | e[1] << 8;
          int cfg = 0x0F8985 + id * 17;
          int spr = rom[cfg + 1] | rom[cfg + 2] << 8;
          if (spr == want) printf("npc %4d sprite %3d at %5d,%5d\n", id, spr, ax * 256 + e[3], ay * 256 + e[2]);
        }
      }
    }
    else if (cmd == "chain") {   // chain x y: the doors that lead to a point, ending outdoors
      int qx, qy; is >> qx >> qy;
      printf("chain %d,%d:", qx, qy);
      for (auto& p : eng.game().entranceChain(qx, qy)) printf(" -> %d,%d", p.first, p.second);
      printf("\n");
    }
    else if (cmd == "npcnear") {   // npcnear x y r: placed objects within r pixels of a point
      int qx, qy, qr; is >> qx >> qy >> qr;
      const uint8_t* rom = snes->cart->rom;
      for (int ay = 0; ay < 40; ay++) for (int ax = 0; ax < 32; ax++) {
        int p = 0x0F61E7 + 2 * (ay * 32 + ax); int lst = 0x0F0000 | rom[p] | rom[p + 1] << 8;
        int n = rom[lst] | rom[lst + 1] << 8;
        for (int i = 0; i < n && i < 64; i++) {
          const uint8_t* e = rom + lst + 2 + i * 4; int id = e[0] | e[1] << 8;
          int x = ax * 256 + e[3], y = ay * 256 + e[2];
          if (std::abs(x - qx) > qr || std::abs(y - qy) > qr) continue;
          int cfg = 0x0F8985 + id * 17; uint32_t tp = rom[cfg + 9] | rom[cfg + 10] << 8 | rom[cfg + 11] << 16;
          int spr = rom[cfg + 1] | rom[cfg + 2] << 8;
          std::string t = tp >= 0xC00000 ? eng.game().decodeScriptPublic(tp - 0xC00000) : std::string();
          printf("npc %4d type %d sprite %3d at %5d,%5d: %.70s\n", id, rom[cfg], spr, x, y, t.c_str());
        }
      }
    }
    else if (cmd == "foenames") {   // foenames [shotdir]: from a battle, each real enemy alone in the enemy box, known and not; how its name fits
      std::string dir; is >> dir;
      ebt::Canvas cv(eng.bottomW(), eng.bottomH());
      ebt::BattleView base = eng.ui().battleView();
      int cuts0 = eng.ui().nameCuts();
      for (int i = 0; i < ebt::kNumEnemies; i++) {
        if (!eng.game().enemyIsReal(i)) continue;
        for (int known = 0; known < 2; known++) {
          ebt::BattleView v = base;
          v.foes.clear();
          ebt::BattleView::Foe f;
          f.name = eng.game().enemyName(i); f.id = i; f.maxHp = f.hp = eng.game().enemyInfo(i).hp; f.known = known; f.slot = 1;
          v.foes.push_back(f);
          v.won = false;
          eng.ui().setBattle(v);
          eng.ui().draw(cv, snes->frames);
          printf("foename %d known%d %s | %s\n", i, known, eng.ui().lastNameFit.c_str(), f.name.c_str());
          if (!dir.empty() && known) writePng(dir + "/foe" + std::to_string(i), cv.data(), cv.w(), cv.h(), 2);
        }
      }
      printf("foenames cut short: %d\n", eng.ui().nameCuts() - cuts0);
    }
    else if (cmd == "enemies") { for (int i = 0; i < ebt::kNumEnemies; i++) if (eng.game().enemyIsReal(i)) printf("enemy %d %s\n", i, eng.game().enemyName(i).c_str()); }
    else if (cmd == "menu") { auto m = eng.menuDebug(); printf("menu active=%d hook=%d dp=%04x cur=%d n=%zu:", m.active, eng.menuDebugActive(), eng.menuDebugDp(), m.cur, m.items.size()); for (auto& it : m.items) printf(" [%d %s @%d,%d id%d]", it.slot, it.label.c_str(), it.x, it.y, it.itemId); printf("\n"); }
    else if (cmd == "sprites1") { const Ppu* p = snes->ppu; printf("spr h%d v%d sx%d sy%d:", p->snapH, p->snapV, eng.topShiftX4(), eng.topShiftY4()); for (int i = 0; i < 128; i++) if (p->sprCx[i] != -1000) printf(" %d:%d,%d", i, p->sprCx[i], p->sprCy[i]); printf("\n"); }
    else if (cmd == "ents") {   // ents: active entity slots: table $0A62 value, world x,y, screen x,y; camera
      const uint8_t* r = snes->ram; auto w = [&](int a) { return (int)(r[a] | r[a + 1] << 8); };
      printf("ents f%u cam %d,%d:", (unsigned)snes->frames, w(0x31), w(0x33));
      for (int s = 0; s < 30; s++) if (w(0x0A62 + 2 * s) != 0xffff) printf(" [%d %04x w%d,%d s%d,%d]", s, w(0x0A62 + 2 * s), w(0x0B8E + 2 * s), w(0x0BCA + 2 * s), (int16_t)w(0x0B16 + 2 * s), (int16_t)w(0x0B52 + 2 * s));
      printf("\n");
    }
    else if (cmd == "watchw") {   // watchw addr: print the code (and its callers) writing that work-RAM byte
      static uint32_t watchAdr; is >> std::hex >> watchAdr; watchAdr &= 0x1ffff;
      snes->writeHook = [](Snes* s, uint32_t adr, uint8_t val) {
        uint32_t a = adr & 0xffffff;
        bool wram = (a >> 16) == 0x7e || (a >> 16) == 0x7f || ((a & 0xffff) < 0x2000 && ((a >> 16) < 0x40 || ((a >> 16) >= 0x80 && (a >> 16) < 0xc0)));
        uint32_t r = (a >> 16) == 0x7f ? 0x10000 + (a & 0xffff) : (a & 0xffff);
        if (!wram || r != watchAdr) return;
        printf("write %05x=%02x f%u pc %02x%04x stack", r, val, (unsigned)s->frames, s->cpu->k, s->cpu->pc);
        for (int i = 1; i <= 9; i++) printf(" %02x", s->ram[(s->cpu->sp + i) & 0x1ffff]);
        printf("\n");
      };
    }
    else if (cmd == "fixedspr") { const Ppu* p = snes->ppu; int off = PPU_WIDE_MAX - eng.widescreen(); printf("fixed:"); for (int i = 0; i < 128; i++) { if (p->sprCx[i] == -1000) continue; int x = p->sprCx[i] + eng.widescreen(), y = p->sprCy[i]; if (x < 0 || x >= eng.topW() || y < 0 || y >= 224) continue; bool fx = false; for (int dy = -2; dy <= 2 && !fx; dy++) for (int dx = -2; dx <= 2 && !fx; dx++) { int yy = y + dy, xx = x + dx; if (yy >= 0 && yy < 224 && xx >= 0 && xx < eng.topW() && (p->wideSource[yy * PPU_WIDE_W + off + xx] == (0x80 | i)) && eng.topFixed()[yy * eng.topW() + xx]) fx = true; } printf(" %d:%d,%d%s", i, p->sprCx[i], p->sprCy[i], fx ? "F" : ""); } printf("\n"); }
    else if (cmd == "maxparty") {   // worst case for layouts: four members, max numbers, longest item names
      uint8_t* r = snes->ram;
      static const char* names[4] = {"Nessy", "Paula", "Jeffy", "Poooo"};
      std::vector<int> ids;
      for (int i = 1; i < ebt::kNumItems; i++) if (eng.game().itemIsReal(i)) ids.push_back(i);
      std::sort(ids.begin(), ids.end(), [&](int a, int b) { return eng.game().itemName(a).size() > eng.game().itemName(b).size(); });
      for (int m = 0; m < 4; m++) {
        r[0x986F + m] = m + 1;
        uint8_t* p = r + 0x99CE + 95 * m;
        for (int k = 0; k < 5; k++) p[k] = names[m][k] + 0x30;
        p[5] = 99;
        uint32_t exp = 9999999; p[6] = exp & 0xff; p[7] = (exp >> 8) & 0xff; p[8] = exp >> 16;
        p[10] = 999 & 0xff; p[11] = 999 >> 8; p[12] = 999 & 0xff; p[13] = 999 >> 8;
        for (int k = 21; k <= 27; k++) p[k] = 255;
        for (int k = 0; k < 14; k++) p[35 + k] = (uint8_t)ids[(m * 3 + k) % ids.size()];
        p[69] = 999 & 0xff; p[70] = 999 >> 8; p[71] = 999 & 0xff; p[72] = 999 >> 8;
        p[75] = 999 & 0xff; p[76] = 999 >> 8; p[77] = 999 & 0xff; p[78] = 999 >> 8;
      }
      uint32_t money = 9999999;
      for (int k = 0; k < 4; k++) { r[0x9831 + k] = (money >> (8 * k)) & 0xff; r[0x9835 + k] = (money >> (8 * k)) & 0xff; }
    }    else if (cmd == "bsprites") {   // bsprites first last name: battle sprites, untrimmed size order
      int a, b; std::string n; is >> a >> b >> n;
      const int cols = 8, cw = 136, chh = 150;
      int rows = (b - a) / cols + 1;
      ebt::Canvas cv(cols * cw, rows * chh);
      cv.clear(0x505070);
      cv.setFont(&eng.game().font());
      for (int id = a; id <= b; id++) {
        int x = ((id - a) % cols) * cw, y = ((id - a) / cols) * chh;
        const auto& im = eng.game().battleSprite(id);
        cv.blit(im, x + 4, y + 2);
        cv.text(x + 2, y + 134, std::to_string(id) + " " + eng.game().enemyName(id).substr(0, 14), 0xffffff);
      }
      writePng(n, cv.data(), cv.w(), cv.h(), 1);
    }
    else if (cmd == "fought") { int a, b; is >> a >> b; for (int i = a; i <= b; i++) eng.tracker().fought[i] = 1; }   // met, not beaten
    else if (cmd == "toastenemy") { int id; is >> id; eng.tracker().enemiesSeen.set(id); eng.ui().toastCompendium(id, eng.game().enemyName(id)); }
    else if (cmd == "corpus") {   // corpus file: ROM text, plus item and enemy name lists
      std::string n; is >> n;
      std::ofstream(n, std::ios::binary) << eng.game().textCorpus();
      std::ofstream il(n + ".items"); for (int i = 1; i < ebt::kNumItems; i++) if (eng.game().itemIsReal(i)) il << i << "|" << eng.game().itemName(i) << "\n";
      std::ofstream el(n + ".enemies"); for (int i = 1; i < ebt::kNumEnemies; i++) if (eng.game().enemyIsReal(i)) el << i << "|" << eng.game().enemyName(i) << "\n";
    }
    else if (cmd == "banner") printf("banner %d\n", eng.bannerSeen() ? 1 : 0);
    else if (cmd == "sayraw") { std::string rest; std::getline(is, rest); while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1); for (char ch : rest) eng.rawText_.push_back((uint8_t)(ch + 0x30)); }   // say text: as if the game had printed it
    else if (cmd == "watch") { unsigned lo, hi; int n = 200; is >> std::hex >> lo >> hi >> std::dec >> n; watchLo = lo; watchHi = hi; watchLeft = n; snes->writeHook = lo < hi ? watchHook : nullptr; }
    else if (cmd == "runtext") {   // runtext hex...: run game text codes (via the "talk to" nothing script, as battlesweep)
      std::vector<uint8_t> code; std::string t; while (is >> t) code.push_back((uint8_t)strtoul(t.c_str(), nullptr, 16));
      for (size_t i = 0; i < code.size(); i++) snes->cart->rom[0x07c58f + i] = code[i];
      eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
      eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false); for (int i = 0; i < 2; i++) frame();
    }
    else if (cmd == "fakewater") { int v; is >> v; if (v && snes->cpu->execHook != waterHook) { waterPrev = snes->cpu->execHook; snes->cpu->execHook = waterHook; } else if (!v && snes->cpu->execHook == waterHook) snes->cpu->execHook = waterPrev; }
    else if (cmd == "cheat") { std::string n; int v; is >> n >> v; ebt::CheatFlags f = ebt::gCheats; if (n == "jeff") f.jeffFixes = v; else if (n == "drops") f.alwaysDrops = v; else if (n == "water") f.waterWalk = v; else if (n == "toolbox") f.toolbox = v; ebt::setCheats(f);
      auto st = eng.ui().settings(); st.cheatJeff = f.jeffFixes; st.cheatDrops = f.alwaysDrops; st.cheatWater = f.waterWalk; st.cheatToolbox = f.toolbox; eng.ui().setSettings(st); }
    else if (cmd == "rawtext") { for (uint8_t ch : eng.rawText_) { if (ch >= 0x50 && ch < 0xB0) putchar(ch - 0x30); else printf("<%02x>", ch); } printf("\n"); eng.rawText_.clear(); }
    else if (cmd == "trk") { for (int i = 1; i < ebt::kNumEnemies; i++) if (eng.tracker().enemiesSeen[i]) printf("beaten %d %s\n", i, eng.game().enemyName(i).c_str()); for (auto& f : eng.tracker().fought) printf("fought %d x%d\n", f.first, f.second); for (auto& d : eng.tracker().done) printf("done %s\n", d.c_str()); printf("kinds beaten %d of %d\n", eng.tracker().enemiesSeenCount(eng.game()), eng.game().realEnemyCount()); }
    else if (cmd == "seen") { int a, b; is >> a >> b; for (int i = a; i <= b && i < 256; i++) eng.tracker().enemiesSeen.set(i); }   // mark enemies met
    else if (cmd == "doors") { int x0, y0, x1, y1; is >> x0 >> y0 >> x1 >> y1; for (auto& d : eng.game().doorLinks()) if (d.sx >= x0 && d.sx <= x1 && d.sy >= y0 && d.sy <= y1) printf("door %d,%d -> %d,%d\n", d.sx, d.sy, d.dx, d.dy); }
    else if (cmd == "kindat") { int x, y; is >> x >> y; printf("kindat %d,%d = %d\n", x, y, eng.worldMap().kindAt(x / 4, y / 4)); }
    else if (cmd == "flush") fflush(stdout);
    else if (cmd == "savemap") eng.flush(true, false);   // write the companion's files (map too) into the output folder
    else if (cmd == "cgdump") { std::string n; is >> n; FILE* f = fopen(n.c_str(), "wb"); if (f) { fwrite(snes->ppu->cgram, 2, 256, f); fclose(f); } }
    else if (cmd == "cgram0") {   // cgram0: colour 0 of every palette (the map palette keeps its event flag and alternate there)
      printf("cgram0 pos %d,%d:", eng.game().posX(), eng.game().posY());
      for (int p = 0; p < 16; p++) printf(" %04x", snes->ppu->cgram[p * 16]);
      printf(" flag422 %d\n", (int)eng.game().eventFlag(422));
      for (const auto& pv : eng.game().paletteVariants()) {   // which day/night palette is on screen
        int sb = 0, sa = 0;
        for (int s = 0; s < 6; s++) for (int c = 1; c < 16; c++) { uint16_t v = snes->ppu->cgram[0x20 + s * 16 + c]; sb += v == pv.base[s * 15 + c - 1]; sa += v == pv.alt[s * 15 + c - 1]; }
        if (sb >= 40 || sa >= 40) printf("  variant flag %d (base when set %d) base %d/90 alt %d/90, flag now %d\n", pv.flag, (int)pv.baseWhenSet, sb, sa, (int)eng.game().eventFlag(pv.flag));
      }
    }
    else if (cmd == "capwalk") {   // capwalk DIR frames: walk, and every 16 frames say whether the map records here and why not
      std::string dir; int n; is >> dir >> n;
      eng.setButton(btn.at(dir), true);
      for (int f = 0; f < n; f++) {
        frame();
        if (f % 16) continue;
        const Ppu* p = snes->ppu;
        int h = p->bgLayer[0].hScroll & 0x3ff, v = p->bgLayer[0].vScroll & 0x3ff;
        int px = eng.game().posX() - 128, py = eng.game().posY() - 112;
        int camX = h + 1024 * (int)std::lround((px - h) / 1024.0), camY = v + 1024 * (int)std::lround((py - v) / 1024.0);
        int mx = eng.game().posX() / 4, my = eng.game().posY() / 4;
        printf("cap f%d pos %d,%d seen %d kind %d fb %d bright %d mode %d wide %d%d main %d cam-d %d,%d\n", f, eng.game().posX(), eng.game().posY(),
               eng.worldMap().at(mx, my) >= 0, eng.worldMap().kindAt(mx, my), p->forcedBlank, p->brightness, p->mode,
               p->bgLayer[0].tilemapWider, p->bgLayer[1].tilemapWider, p->layer[0].mainScreenEnabled, camX - px, camY - py);
      }
      eng.setButton(btn.at(dir), false);
    }
    else if (cmd == "goto") { int x, y; is >> x >> y; snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8; }
    else if (cmd == "areashot") {   // areashot state x y name [frames]: teleport to x,y (as destination 0) from state; top shot name_t, Map tab shot name
      std::string st, name; int x, y, nf = 240; is >> st >> x >> y >> name >> nf;
      eng.loadState(st);
      uint8_t* rom = snes->cart->rom;
      const uint8_t dest[4] = {(uint8_t)(x / 8), (uint8_t)(x / 8 >> 8), (uint8_t)(y / 8), (uint8_t)(y / 8 >> 8)};
      for (int i = 0; i < 4; i++) rom[0x15EBAB + i] = dest[i];
      const uint8_t code[4] = {0x1f, 0x21, 0x00, 0x02};
      for (int i = 0; i < 4; i++) rom[0x07c58f + i] = code[i];
      for (int i = 0; i < 5; i++) frame();
      eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
      eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
      eng.ui().setTab(3);   // the Adventure tab drops the mission pop-ups that would cover the map
      for (int i = 0; i < nf; i++) frame();
      eng.ui().setTab(2);
      for (int i = 0; i < 30; i++) frame();
      if (name != "-") { shot(name + "_t"); writePng(name, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
      int px = eng.game().posX(), py = eng.game().posY();
      printf("areashot %s want %d,%d pos %d,%d zone %02x area '%s'\n", name.c_str(), x, y, px, py, eng.game().sectorMusic(px, py) & 0xff, ebt::areaName(eng.game(), px, py).c_str());
    }
    else if (cmd == "mapchanges") printf("mapchanges %u\n", eng.worldMap().changes());
    else if (cmd == "uiprof") {   // uiprof n: n frames; the companion's drawing time per frame, average and worst
      int n; is >> n; double e, cp, u, sum = 0, mx = 0; int over1 = 0;
      eng.takeTimes(e, cp, u);
      for (int i = 0; i < n; i++) { frame(); eng.takeTimes(e, cp, u); sum += u; mx = std::max(mx, u); over1 += u > 1.0; }
      printf("uiprof avg %.3f max %.2f ms, frames over 1 ms %d of %d\n", sum / n, mx, over1, n);
    }
    else if (cmd == "plantime") {   // plantime x y n: how long building the floor plan at world x,y takes (ms, average of n)
      int x, y, n; is >> x >> y >> n;
      ebt::IndoorPlan plan;
      auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < n; i++) plan.build(eng.worldMap(), eng.game(), x, y);
      double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
      printf("plantime %d,%d rooms %d %.2f ms\n", x, y, plan.rooms(), ms);
    }
    else if (cmd == "uiaudit") {   // uiaudit label: draw the bottom screen (each tab, on the companion) and report text cut off, out of its panel, or on other text
      std::string label; is >> label;
      auto& ui = eng.ui();
      bool comp = ui.screen() == ebt::Screen::Companion;
      int tabWas = ui.tab();
      for (int t = 0; t < (comp ? (int)ebt::TabCount : 1); t++) {
        if (comp) ui.setTab(t);
        ebt::DrawAudit au; ebt::Canvas cv(eng.bottomW(), eng.bottomH());
        cv.setAudit(&au); ui.draw(cv, snes->frames); cv.setAudit(nullptr);
        std::string where = label + (comp ? "_tab" + std::to_string(t) : "_s" + std::to_string((int)ui.screen()));
        int issues = 0;
        auto say = [&](const char* kind, const ebt::DrawAudit::Text& x, const std::string& more) {
          printf("uiaudit %s %s \"%s\" at %d,%d-%d,%d%s\n", where.c_str(), kind, x.s.c_str(), x.x0, x.y0, x.x1, x.y1, more.c_str()); issues++; };
        std::vector<int> shown(au.texts.size());   // pixels each text still owns (0: painted over)
        for (int o : au.owner) if (o >= 0) shown[o]++;
        for (size_t ti = 0; ti < au.texts.size(); ti++) {
          auto& x = au.texts[ti];
          if (x.x1 < 0 || !shown[ti]) continue;
          if (x.cut) say("CUT", x, "");
          const ebt::DrawAudit::Panel* best = nullptr;   // the panel it is on: the last one drawn under its start
          for (size_t pi = 0; pi < x.panels && pi < au.panels.size(); pi++) {
            auto& p = au.panels[pi];
            if (x.x0 >= p.x && x.y0 >= p.y && x.x0 < p.x + p.w && x.y0 < p.y + p.h) best = &p;
          }
          if (best && (x.x1 > best->x + best->w - 2 || x.y1 > best->y + best->h - 2))
            say("SPILL", x, " panel " + std::to_string(best->x) + "," + std::to_string(best->y) + " " + std::to_string(best->w) + "x" + std::to_string(best->h));
        }
        for (auto& o : au.overlaps) say("OVERLAP", au.texts[o.first], " with \"" + au.texts[o.second].s + "\"");
        if (issues) writePng(where, cv.data(), cv.w(), cv.h(), 2);
        printf("uiaudit %s texts %zu panels %zu issues %d\n", where.c_str(), au.texts.size(), au.panels.size(), issues);
      }
      if (comp) ui.setTab(tabWas);
      fflush(stdout);
    }
    else if (cmd == "tapsweep") {   // tapsweep label [depth] [maxnodes]: tap every target on the bottom screen, and on what those taps open
      std::string label; int depth = 2, maxNodes = 120; is >> label >> depth >> maxNodes;
      static const char* kindName[] = {"Tab","Member","ChapPrev","ChapNext","ChapAuto","Objective","StatsPage","Key","Button","Check","Hint","Toast","Slot","Pin","Zoom","Recenter","ShowOnMap","StateSave","StateLoad","BattleCmd","Pad","Toggle","SetPage","Enemy","MenuItem","GoodsView","EquipSlot","EquipPick","ItemCell","Foe","Import","Cheat","MapHintOk","MapPopClose","AdvPage","Photo","PhotoClose","JTool","StoreItem","Travel","TravelPick","Ra"};
      auto kn = [&](int k) { return k >= 0 && k < (int)(sizeof kindName / sizeof *kindName) ? kindName[k] : "?"; };
      auto skip = [&](int k) { return !strcmp(kn(k), "Import") || !strcmp(kn(k), "Ra"); };   // file picker, network sign-in
      auto undoable = [&](int k) { for (const char* n : {"Check","Hint","Toggle","Cheat"}) if (!strcmp(kn(k), n)) return true; return false; };
      struct Snap { std::string st; ebt::Tracker trk; std::shared_ptr<ebt::BottomUI> ui; std::string path; int depth; };
      int snapN = 0;
      auto take = [&](const std::string& path, int d) {
        Snap s; s.st = outdir + "/ts_" + label + "_" + std::to_string(snapN++) + ".st"; eng.saveState(s.st);
        s.trk = eng.tracker(); s.ui = std::make_shared<ebt::BottomUI>(eng.ui()); s.path = path; s.depth = d; return s; };
      auto put = [&](const Snap& s) { eng.loadState(s.st); eng.tracker() = s.trk; eng.ui().restoreFrom(*s.ui); };
      auto trkKey = [&]() { auto& t = eng.tracker(); std::string k;
        for (auto* st : {&t.done, &t.unlocked, &t.hints, &t.ticked, &t.unticked}) { for (auto& x : *st) k += x + ","; k += "|"; } return k; };
      std::set<std::string> issuesSeen;
      std::set<uint64_t> screensSeen;
      // Draw the companion as it is now (a fixed frame count, so animation does not count as change)
      auto render = [&](ebt::Canvas& cv, bool audit, const std::string& where) {
        ebt::DrawAudit au; if (audit) cv.setAudit(&au);
        eng.ui().draw(cv, 1000); cv.setAudit(nullptr);
        int n = 0;
        if (audit) {
          std::vector<int> shown(au.texts.size()); for (int o : au.owner) if (o >= 0) shown[o]++;
          auto say = [&](const char* kind, const std::string& s, const std::string& more) {
            std::string key = std::string(kind) + s + more;
            if (issuesSeen.insert(key).second) { printf("ts %s %s %s \"%s\"%s\n", label.c_str(), where.c_str(), kind, s.c_str(), more.c_str()); n++; } };
          for (size_t ti = 0; ti < au.texts.size(); ti++) {
            auto& x = au.texts[ti]; if (x.x1 < 0 || !shown[ti]) continue;
            if (x.cut && x.y1 < cv.h() - 16) say("CUT", x.s, " at " + std::to_string(x.x0) + "," + std::to_string(x.y0) + "-" + std::to_string(x.x1) + "," + std::to_string(x.y1));   // (not a line running off the bottom of a scrolling list)
            const ebt::DrawAudit::Panel* best = nullptr;
            for (size_t pi = 0; pi < x.panels && pi < au.panels.size(); pi++) { auto& p = au.panels[pi]; if (x.x0 >= p.x && x.y0 >= p.y && x.x0 < p.x + p.w && x.y0 < p.y + p.h) best = &p; }
            if (best && (x.x1 > best->x + best->w - 2 || x.y1 > best->y + best->h - 2)) say("SPILL", x.s, "");
          }
          for (auto& o : au.overlaps) say("OVERLAP", au.texts[o.first].s, " / \"" + au.texts[o.second].s + "\"");
        }
        return n;
      };
      auto hashOf = [&](const ebt::Canvas& cv) { uint64_t h = 1469598103934665603ull; const uint32_t* p = cv.data();
        for (int i = 0; i < cv.w() * cv.h(); i++) { h ^= p[i]; h *= 1099511628211ull; } return h ^ (uint64_t)eng.ui().screen() * 31; };
      auto blank = [&](const ebt::Canvas& cv) { const uint32_t* p = cv.data(); for (int i = 1; i < cv.w() * cv.h(); i++) if (p[i] != p[0]) return false; return true; };
      auto tapAt = [&](int x, int y) { eng.touch(x, y, 0); frame(); eng.touch(x, y, 2); for (int i = 0; i < 20; i++) frame(); };
      std::vector<Snap> queue; queue.push_back(take("", 0));
      int taps = 0, problems = 0;
      for (size_t qi = 0; qi < queue.size(); qi++) {
        Snap node = queue[qi];
        put(node);
        ebt::Canvas c0(eng.bottomW(), eng.bottomH());
        std::string here = node.path.empty() ? "base" : node.path;
        problems += render(c0, true, here);
        uint64_t h0 = hashOf(c0); screensSeen.insert(h0);
        if (blank(c0) && eng.ui().screen() == ebt::Screen::Companion) { printf("ts %s %s BLANK\n", label.c_str(), here.c_str()); problems++; }
        auto hits = eng.ui().hitList();
        std::string k0 = trkKey();
        for (size_t hi = 0; hi < hits.size(); hi++) {
          auto h = hits[hi];
          if (skip(h.kind) || h.w <= 0 || h.h <= 0) continue;
          put(node);
          { ebt::Canvas cx(eng.bottomW(), eng.bottomH()); render(cx, false, ""); }   // (rebuild the targets after the restore)
          int cx = h.x + h.w / 2, cy = h.y + std::min(h.h / 2, 12);
          std::string what = here + ">" + kn(h.kind) + std::to_string(h.arg) + "@" + std::to_string(cx) + "," + std::to_string(cy);
          tapAt(cx, cy); taps++;
          ebt::Canvas c1(eng.bottomW(), eng.bottomH());
          problems += render(c1, true, what);
          uint64_t h1 = hashOf(c1);
          if (blank(c1) && eng.ui().screen() == ebt::Screen::Companion) { printf("ts %s %s BLANK\n", label.c_str(), what.c_str()); problems++; }
          bool changed = h1 != h0 || trkKey() != k0;
          if (!changed && getenv("TSDEAD")) printf("ts %s %s dead\n", label.c_str(), what.c_str());
          if (undoable(h.kind)) {   // a second tap at the same place must take it back
            auto after = eng.ui().hitList();
            bool same = false;
            for (auto& a : after) if (a.kind == h.kind && a.arg == h.arg) { same = cx >= a.x && cy >= a.y && cx < a.x + a.w && cy < a.y + a.h;   // still under the finger
              if (!same) { printf("ts %s %s MOVED to %d,%d %dx%d\n", label.c_str(), what.c_str(), a.x, a.y, a.w, a.h); problems++; ebt::Canvas cm(eng.bottomW(), eng.bottomH()); render(cm, false, ""); writePng("ts_" + label + "_mv" + std::to_string(taps), cm.data(), cm.w(), cm.h(), 2); } break; }
            tapAt(cx, cy);
            ebt::Canvas c2(eng.bottomW(), eng.bottomH()); render(c2, false, "");
            if (trkKey() != k0) { printf("ts %s %s NOT_UNDONE (missions)\n", label.c_str(), what.c_str()); problems++; }
            else if (hashOf(c2) != h0) { printf("ts %s %s NOT_UNDONE (screen)\n", label.c_str(), what.c_str()); problems++;
              writePng("ts_" + label + "_nu" + std::to_string(taps), c2.data(), c2.w(), c2.h(), 2); }
            (void)same;
            continue;
          }
          if (changed && node.depth < depth && !screensSeen.count(h1) && (int)queue.size() < maxNodes) {
            screensSeen.insert(h1);
            queue.push_back(take(what, node.depth + 1));
          }
        }
        fflush(stdout);
      }
      printf("ts %s done: %zu screens, %d taps, %d problems\n", label.c_str(), queue.size(), taps, problems);
      for (auto& s : queue) remove(s.st.c_str());
      fflush(stdout);
    }
    else if (cmd == "missions") {   // missions label: per chapter, the missions still open, and the counts
      std::string label; is >> label;
      auto& t = eng.tracker(); auto& gd = eng.guide();
      int md, mt, sd, st; gd.counts(t, md, mt, sd, st);
      int mel = 0; for (auto& p : t.heard) mel += p.rfind("recordedthemelodyof", 0) == 0;
      printf("missions %s: main %d/%d side %d/%d melodies %d items %d beaten %d catchup %d chapter %d\n", label.c_str(), md, mt, sd, st, mel,
             t.itemsHeldCount(eng.game()), t.enemiesSeenCount(eng.game()), (int)t.catchUp, gd.currentChapter(t) + 1);
      for (size_t ci = 0; ci < gd.chapters().size(); ci++)
        for (auto& o : gd.chapters()[ci].objs)
          if (t.unlocked.count(o.id) && !t.done.count(o.id) && !o.side) printf("  open ch%zu %s %s\n", ci + 1, o.step() ? "step" : "MAIN", o.id.c_str());
      fflush(stdout);
    }
    else if (cmd == "resumeshot") {   // resumeshot name: the title's bottom screen with "Continue where you left off"
      std::string n; is >> n;
      auto& ui = eng.ui(); auto was = ui.screen();
      ui.setAmbient(0x000000, true); ui.setScreen(ebt::Screen::Ambient); ui.setResume(true);
      ebt::Canvas cv(eng.bottomW(), eng.bottomH()); ui.draw(cv, 1000);
      writePng(n, cv.data(), cv.w(), cv.h(), 2);
      ui.setResume(false); ui.setScreen(was);
    }
    else if (cmd == "doorb") {   // doorb x y DIR from to: walk DIR through a door from x,y; for each frame k from..to, press B at k: does a game menu open?
      int x, y, a, z, step = 1; std::string dir; is >> x >> y >> dir >> a >> z >> step; if (step < 1) step = 1;
      eng.saveState("doorb_base.st");
      for (int k = a; k <= z; k += step) {
        eng.loadState("doorb_base.st");
        snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8;
        for (int i = 0; i < 10; i++) frame();
        eng.setButton(btn.at(dir), true);
        int bAt = -1, menuAt = -1, bright = -1;
        for (int f = 0; f < k + 160; f++) {
          if (f == 24) eng.setButton(btn.at(dir), false);
          if (f == k) { eng.setButton(btn.at("B"), true); bAt = eng.fieldIdleNow() ? 1 : 0; bright = snes->ppu->forcedBlank ? -1 : snes->ppu->brightness;
            if (getenv("DOORWHY")) { auto* pp = snes->ppu; int corners = 0; for (int i = 0; i < 32 * 28; i++) corners += (pp->vram[(pp->bgLayer[2].tilemapAdr + i) & 0x7fff] & 0x3ff) == 0x10; printf("  why corners %d k%d mode %d w0 %d w1 %d l0 %d l2 %d menu %d ingame %d\n", corners, k, pp->mode, pp->bgLayer[0].tilemapWider, pp->bgLayer[1].tilemapWider, pp->layer[0].mainScreenEnabled, pp->layer[2].mainScreenEnabled, eng.patches().menuActive(), eng.patches().inGame()); } }
          if (f == k + 6) eng.setButton(btn.at("B"), false);
          frame();
          if (menuAt < 0 && f > k && (eng.patches().menuActive() || !eng.fieldIdleNow())) menuAt = f;
        }
        printf("doorb k%d bright %d pos %d,%d %s\n", k, bright, eng.game().posX(), eng.game().posY(), menuAt >= 0 && !eng.fieldIdleNow() ? "MENU" : "ok"); fflush(stdout);
        (void)bAt;
      }
    }
    else if (cmd == "walklum") {   // walklum x y DIR frames: stand at x,y, walk DIR on the Map tab; every 3 frames the position, the game's brightness and the map area's
      int x, y, n; std::string dir; is >> x >> y >> dir >> n;
      snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8;
      eng.ui().setTab(2);
      for (int i = 0; i < 20; i++) frame();
      eng.setButton(btn.at(dir), true);
      for (int f = 0; f < n; f++) {
        if (f == 30) eng.setButton(btn.at(dir), false);
        frame();
        if (f % 3) continue;
        const uint32_t* p = eng.bottomPixels(); long s = 0; int n2 = 0;
        for (int yy = 40; yy < eng.bottomH() - 34; yy += 2) for (int xx = 0; xx < eng.bottomW(); xx += 2) { uint32_t q = p[yy * eng.bottomW() + xx]; s += (q >> 16 & 255) + (q >> 8 & 255) + (q & 255); n2++; }
        printf("walklum f%d pos %d,%d top %d map %ld kind %d\n", f, eng.game().posX(), eng.game().posY(), snes->ppu->forcedBlank ? 0 : snes->ppu->brightness, s / (3 * n2), eng.ui().mapKind());
      }
      eng.setButton(btn.at(dir), false);
      fflush(stdout);
    }
    else if (cmd == "doorgrade") {   // doorgrade state shots [first count]: teleport to every door's far end (the map records it), then grade each building's plan; Map tab shot per building (ds_N)
      std::string st; int shots = 1, first = 0, count = 100000; is >> st >> shots >> first >> count;
      auto doors = eng.game().doorLinks();
      std::vector<std::pair<int, int>> dest;
      for (auto& d : doors) {
        bool dup = false;
        for (auto& p : dest) if (std::abs(p.first - d.dx) < 64 && std::abs(p.second - d.dy) < 48) { dup = true; break; }
        if (!dup) dest.push_back({d.dx, d.dy});
      }
      printf("doorgrade %zu doors %zu places\n", doors.size(), dest.size()); fflush(stdout);
      uint8_t* rom = snes->cart->rom;
      auto tp = [&](int x, int y, int wait) {
        eng.loadState(st);
        const uint8_t dd[4] = {(uint8_t)(x / 8), (uint8_t)(x / 8 >> 8), (uint8_t)(y / 8), (uint8_t)(y / 8 >> 8)};
        for (int i = 0; i < 4; i++) rom[0x15EBAB + i] = dd[i];
        const uint8_t code[4] = {0x1f, 0x21, 0x00, 0x02};
        for (int i = 0; i < 4; i++) rom[0x07c58f + i] = code[i];
        for (int i = 0; i < 5; i++) frame();
        eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
        eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
        for (int i = 0; i < wait; i++) frame();
      };
      int last = std::min((int)dest.size(), first + count);
      for (int i = first; i < last; i++) {
        tp(dest[i].first, dest[i].second, 140);
        if (i % 50 == 0) { printf("  explored %d/%zu\n", i, dest.size()); fflush(stdout); }
      }
      eng.flush(true, false);   // keep the explored map (savemap)
      // grade every building reached by a door
      const auto& wm = eng.worldMap();
      ebt::IndoorPlan plan;
      std::map<std::pair<int, int>, std::pair<int, int>> seenKey;   // key -> a point inside
      int bad = 0;
      for (auto& d : doors) {
        if (wm.kindAt(d.dx / 4, d.dy / 4) != 1 || !plan.build(wm, eng.game(), d.dx, d.dy)) continue;
        auto key = std::make_pair(plan.keyX(), plan.keyY());
        if (seenKey.count(key)) continue;
        seenKey[key] = {d.dx, d.dy};
        const auto& a = plan.audit();
        bool flag = a.overlaps || a.farPairs || a.unplaced || !a.entrance;
        bad += flag;
        printf("bldg %d key %d,%d at %d,%d '%s' rooms %d unk %d unplaced %d overlaps %d pairs %d far %d worst %d marks %d entrance %d%s\n",
               (int)seenKey.size() - 1, key.first, key.second, d.dx, d.dy, ebt::areaName(eng.game(), d.dx, d.dy).c_str(), a.rooms, a.unknown, a.unplaced, a.overlaps,
               a.pairs, a.farPairs, a.worstGap, a.marks, a.entrance, flag ? "  <<" : "");
      }
      printf("doorgrade buildings %zu flagged %d\n", seenKey.size(), bad); fflush(stdout);
      if (shots) {
        int n = 0;
        for (auto& kv : seenKey) {
          tp(kv.second.first, kv.second.second, 60);
          eng.ui().setTab(3); for (int i = 0; i < 60; i++) frame();
          eng.ui().setTab(2); for (int i = 0; i < 30; i++) frame();
          char nm[32]; std::snprintf(nm, sizeof nm, "ds_%03d", n++);
          writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
        }
      }
      // outdoors: the area name everywhere the map has recorded the outdoors
      std::map<int, int> noName;
      std::map<int, std::pair<int, int>> noNameAt;
      for (int my = 0; my < 2560; my += 8)
        for (int mx = 0; mx < 2048; mx += 8) {
          if (wm.at(mx, my) < 0 || wm.kindAt(mx, my) != 2) continue;
          int wx = mx * 4, wy = my * 4;
          if (!ebt::areaName(eng.game(), wx, wy).empty()) continue;
          int z = eng.game().sectorMusic(wx, wy) & 0xff;
          if (!noName[z]++) noNameAt[z] = {wx, wy};
        }
      for (auto& kv : noNameAt) printf("noname zone %02x at %d,%d (%d spots)\n", kv.first, kv.second.first, kv.second.second, noName[kv.first]);
      fflush(stdout);
    }
    else if (cmd == "where") {   // where x y: the place a world point belongs to (interiors: through their doors)
      int x, y;
      is >> x >> y;
      std::string nm;
      std::string via;
      for (auto& p : eng.game().entranceChain(x, y)) { via += " " + std::to_string(p.first) + "," + std::to_string(p.second); nm = ebt::areaName(eng.game(), p.first, p.second); if (!nm.empty()) break; }
      printf("where %d,%d %s\n", x, y, (nm.empty() ? "? via" + via : nm).c_str());
      fflush(stdout);
    }
    else if (cmd == "tp") {   // tp x y n: the game's own teleport to x,y, then n frames (trailer shots)
      int x, y, n = 120; is >> x >> y >> n;
      uint8_t* rom = snes->cart->rom;
      const uint8_t dest[4] = {(uint8_t)(x / 8), (uint8_t)(x / 8 >> 8), (uint8_t)(y / 8), (uint8_t)(y / 8 >> 8)};
      for (int i = 0; i < 4; i++) rom[0x15EBAB + i] = dest[i];
      const uint8_t code[4] = {0x1f, 0x21, 0x00, 0x02};
      for (int i = 0; i < 4; i++) rom[0x07c58f + i] = code[i];
      eng.grantControl(n + 60);
      eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
      eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
      for (int i = 0; i < n; i++) frame();
      printf("tp %d,%d pos %d,%d area '%s'\n", x, y, eng.game().posX(), eng.game().posY(), ebt::areaName(eng.game(), eng.game().posX(), eng.game().posY()).c_str());
    }
    else if (cmd == "startbattle") {   // startbattle group [level]: as battlesweep sets one up (level > 0: the whole party, strong); no play
      int g, full = 0; is >> g >> full;
      uint8_t* rom = snes->cart->rom;
      std::vector<uint8_t> code = {0x18, 0x04};
      if (full) {
        for (int id = 2; id <= 4; id++) { code.push_back(0x1f); code.push_back(0x11); code.push_back((uint8_t)id); }
        for (int id = 1; id <= 4; id++) {
          uint8_t* c = snes->ram + 0x99CE + 95 * (id - 1);
          auto w16 = [&](int o, int v) { c[o] = v; c[o + 1] = v >> 8; };
          c[5] = (uint8_t)full; w16(10, 600); w16(12, 400); w16(69, 600); w16(71, 600); w16(75, 400); w16(77, 400);
          for (int k = 21; k <= 27; k++) c[k] = 90;
        }
      }
      for (uint8_t b : {(uint8_t)0x1f, (uint8_t)0x23, (uint8_t)(g & 0xff), (uint8_t)(g >> 8), (uint8_t)0x02}) code.push_back(b);
      for (size_t i = 0; i < code.size(); i++) rom[0x07c58f + i] = code[i];
      for (int i = 0; i < 5; i++) frame();
      eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
      eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
    }
    else if (cmd == "tpwatch") {   // tpwatch x y n name: the game's own teleport (with its fade) to x,y on the Map tab; each change of what the map draws, with a shot
      int x, y, n; std::string name; is >> x >> y >> n >> name;
      uint8_t* rom = snes->cart->rom;
      const uint8_t dest[4] = {(uint8_t)(x / 8), (uint8_t)(x / 8 >> 8), (uint8_t)(y / 8), (uint8_t)(y / 8 >> 8)};
      for (int i = 0; i < 4; i++) rom[0x15EBAB + i] = dest[i];
      const uint8_t code[4] = {0x1f, 0x21, 0x00, 0x02};
      for (int i = 0; i < 4; i++) rom[0x07c58f + i] = code[i];
      eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
      eng.ui().setTab(2);
      eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
      int last = -2, shots = 0;
      for (int f = 0; f < n; f++) {
        frame();
        int k = eng.ui().mapKind();
        if (f % 6 == 0) {   // the map area's brightness against the top screen's
          const uint32_t* p = eng.bottomPixels(); long s = 0; int n2 = 0;
          for (int yy = 40; yy < eng.bottomH() - 34; yy += 2) for (int xx = 0; xx < eng.bottomW(); xx += 2) { uint32_t q = p[yy * eng.bottomW() + xx]; s += (q >> 16 & 255) + (q >> 8 & 255) + (q & 255); n2++; }
          printf("  lum f%d top %2d map %3ld kind %d\n", f, snes->ppu->forcedBlank ? 0 : snes->ppu->brightness, s / (3 * n2), k);
        }
        if (k != last) {
          printf("tpwatch %s f%d kind %d pos %d,%d bright %d\n", name.c_str(), f, k, eng.game().posX(), eng.game().posY(), snes->ppu->brightness);
          if (shots < 8) writePng(name + "_" + std::to_string(shots++), eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
          last = k;
        }
      }
      writePng(name + "_end", eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
      fflush(stdout);
    }
    else if (cmd == "mapdump") {   // mapdump name: the explored world map (map pixels), music-zone borders in red
      std::string name; is >> name;
      const int W = 2048, H = 2560;
      std::vector<uint32_t> img(W * H);
      auto& g = eng.game();
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          int32_t v = eng.worldMap().at(x, y);
          int m = g.sectorMusic(x * 4, y * 4);
          bool edge = (x % 64 == 0 && x && g.sectorMusic(x * 4 - 4, y * 4) != m) || (y % 32 == 0 && y && g.sectorMusic(x * 4, y * 4 - 4) != m);
          img[y * W + x] = edge ? 0xff0000 : v >= 0 ? (uint32_t)v : (((x >> 3) + (y >> 3)) & 1 ? 0x202020 : 0x303030);
        }
      writePng(name, img.data(), W, H, 1);
    }
    else if (cmd == "poke") { unsigned a, v; is >> std::hex >> a >> v >> std::dec; snes->ram[a & 0x1ffff] = (uint8_t)v; }   // poke addr value (hex)
    else if (cmd == "setflag") {   // setflag N(hex) 0|1: an event flag, for testing later parts of the story
      unsigned n; int v; is >> std::hex >> n >> std::dec >> v;
      uint8_t& b = snes->ram[0x9C08 + ((n - 1) >> 3)];
      if (v) b |= 1 << ((n - 1) & 7); else b &= ~(1 << ((n - 1) & 7));
    }
    else if (cmd == "maperase") {   // maperase x0 y0 x1 y1: forget a box of the explored map (world pixels)
      int x0, y0, x1, y1; is >> x0 >> y0 >> x1 >> y1;
      unsigned was = eng.worldMap().changes();
      eng.worldMap().erase(x0 / 4, y0 / 4, x1 / 4, y1 / 4);
      printf("maperase %u pixels\n", eng.worldMap().changes() - was);
    }
    else if (cmd == "pos") printf("pos %d %d\n", eng.game().posX(), eng.game().posY());   // the leader's position
    else if (cmd == "area") { int x, y; is >> x >> y; printf("area %d,%d zone %02x '%s'\n", x, y, eng.game().sectorMusic(x, y) & 0xff, ebt::areaName(eng.game(), x, y).c_str()); }
    else if (cmd == "door2") {   // door2 sx sy DIR tx ty [frames]: walk through the door at sx,sy, sent where the door at tx,ty leads, and stay (trailer shots: the party comes along)
      int sx, sy, tx, ty, nf = 120; std::string dir; is >> sx >> sy >> dir >> tx >> ty >> nf;
      uint8_t* rom = snes->cart->rom; int romSize = snes->cart->romSize;
      size_t se = 0, te = 0;
      for (int k = 0; k < 1280; k++) {
        const uint8_t* a = rom + 0x100000 + 4 * k;
        uint32_t p = a[0] | a[1] << 8 | a[2] << 16;
        if (p < 0xC00000 || (int)(p - 0xC00000) + 2 >= romSize) continue;
        size_t o = p - 0xC00000; int n = rom[o] | rom[o + 1] << 8; o += 2;
        for (int i = 0; i < n && i < 64; i++, o += 5) {
          if (rom[o + 2] != 2) continue;
          int x = (k % 32) * 256 + rom[o + 1] * 8, y = (k / 32) * 256 + rom[o] * 8;
          if (x == sx && y == sy) se = o;
          if (x == tx && y == ty) te = o;
        }
      }
      if (!se || !te) { printf("door2: no door\n"); continue; }
      uint8_t k0 = rom[se + 3], k1 = rom[se + 4];
      rom[se + 3] = rom[te + 3]; rom[se + 4] = rom[te + 4];
      { int x = sx + (dir == "LEFT" ? 12 : dir == "RIGHT" ? -12 : 0), y = sy + (dir == "UP" ? 12 : dir == "DOWN" ? -12 : 0); snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8; }
      eng.setButton(btn.at(dir), true);
      for (int f = 0; f < nf; f++) { if (f == 24) eng.setButton(btn.at(dir), false); frame(); }
      eng.setButton(btn.at(dir), false);
      rom[se + 3] = k0; rom[se + 4] = k1;
      printf("door2 -> %d,%d area '%s'\n", eng.game().posX(), eng.game().posY(), ebt::areaName(eng.game(), eng.game().posX(), eng.game().posY()).c_str());
      fflush(stdout);
    }
    else if (cmd == "doorvia") {   // doorvia sx sy DIR tx ty name: walk through the door at sx,sy, sent where the door at tx,ty leads; shots of both screens on the Map tab
      int sx, sy, tx, ty; std::string dir, name; is >> sx >> sy >> dir >> tx >> ty >> name;
      uint8_t* rom = snes->cart->rom; int romSize = snes->cart->romSize;
      size_t se = 0, te = 0;
      for (int k = 0; k < 1280; k++) {
        const uint8_t* a = rom + 0x100000 + 4 * k;
        uint32_t p = a[0] | a[1] << 8 | a[2] << 16;
        if (p < 0xC00000 || (int)(p - 0xC00000) + 2 >= romSize) continue;
        size_t o = p - 0xC00000; int n = rom[o] | rom[o + 1] << 8; o += 2;
        for (int i = 0; i < n && i < 64; i++, o += 5) {
          if (rom[o + 2] != 2) continue;
          int x = (k % 32) * 256 + rom[o + 1] * 8, y = (k / 32) * 256 + rom[o] * 8;
          if (x == sx && y == sy) se = o;
          if (x == tx && y == ty) te = o;
        }
      }
      if (!se || !te) { printf("doorvia: no door\n"); continue; }
      uint8_t k0 = rom[se + 3], k1 = rom[se + 4];
      rom[se + 3] = rom[te + 3]; rom[se + 4] = rom[te + 4];
      eng.saveState("via_base.st");
      { int x = sx + (dir == "LEFT" ? 12 : dir == "RIGHT" ? -12 : 0), y = sy + (dir == "UP" ? 12 : dir == "DOWN" ? -12 : 0); snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8; }
      eng.setButton(btn.at(dir), true);
      for (int f = 0; f < 200; f++) { if (f == 24) eng.setButton(btn.at(dir), false); frame(); }
      eng.setButton(btn.at(dir), false);
      eng.ui().setTab(2);
      for (int f = 0; f < 60; f++) frame();
      const auto& p = eng.ui().indoorPlan();
      printf("via %s from %d,%d: pos %d,%d indoor %d rooms %d key %d,%d\n   %s\n", name.c_str(), tx, ty, eng.game().posX(), eng.game().posY(), p.indoor(), p.rooms(), p.keyX(), p.keyY(), p.describe().c_str());
      writePng("vb_" + name, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
      shot("vt_" + name);
      rom[se + 3] = k0; rom[se + 4] = k1;
      eng.loadState("via_base.st");
      fflush(stdout);
    }
    else if (cmd == "fakeshop") {   // fakeshop out cur "Name $price"...: the lower screen with a shop list up (tests the pop-up)
      std::string out; int cur; is >> out >> cur; std::string rest; std::getline(is, rest);
      ebt::MenuView v; v.active = true; v.goods = true; v.shop = true;
      size_t p = 0; int slot = 0;
      while ((p = rest.find('"', p)) != std::string::npos) {
        size_t e = rest.find('"', p + 1); if (e == std::string::npos) break;
        ebt::MenuView::Item it; it.label = rest.substr(p + 1, e - p - 1); it.slot = slot; it.x = 0; it.y = slot++;
        std::string nm = it.label.substr(0, it.label.find('$')); while (!nm.empty() && nm.back() == ' ') nm.pop_back();
        it.itemId = std::max(0, eng.game().findItem(nm)); v.items.push_back(it); p = e + 1;
      }
      v.cur = cur; eng.ui().setMenu(v); eng.ui().setScreen(ebt::Screen::Menu);
      ebt::Canvas cv(eng.bottomW(), eng.bottomH()); eng.ui().draw(cv, 1000);
      writePng(out, cv.data(), cv.w(), cv.h(), 2);
    }
    else if (cmd == "doorfind") { int x, y, r; is >> x >> y >> r; for (auto& d : eng.game().doorLinks()) if (std::abs(d.dx - x) < r && std::abs(d.dy - y) < r) printf("door %d,%d -> %d,%d\n", d.sx, d.sy, d.dx, d.dy); }   // doorfind x y r: doors that lead near a point
    else if (cmd == "mapkind") {   // mapkind N: N frames on the Map tab; print what the map drew each time it changes (0 held, 1 floor plan, 2 outdoor)
      int n; is >> n; int last = -2; eng.ui().setTab(2);
      for (int f = 0; f < n; f++) { frame(); int k = eng.ui().mapKind(); if (k != last) { printf("mapkind f%d kind %d pos %d,%d bright %d\n", f, k, eng.game().posX(), eng.game().posY(), snes->ppu->brightness); last = k; } }
      fflush(stdout);
    }
    else if (cmd == "doorflash") {   // doorflash x0 y0 x1 y1: walk into each door in the box with the Map tab open; per frame after the jump, what the map drew (outdoor map after entering = the flash)
      int x0, y0, x1, y1; is >> x0 >> y0 >> x1 >> y1;
      eng.saveState("flash_base.st");
      int n = 0, bad = 0;
      for (auto& d : eng.game().doorLinks()) {
        if (d.sx < x0 || d.sx > x1 || d.sy < y0 || d.sy > y1) continue;
        const char* dirs[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
        const int ox[4] = {0, 0, 12, -12}, oy[4] = {12, -12, 0, 0};
        for (int k = 0; k < 4; k++) {
          eng.loadState("flash_base.st"); eng.ui().setTab(2); frame();
          snes->ram[0x9877] = d.sx + ox[k]; snes->ram[0x9878] = (d.sx + ox[k]) >> 8; snes->ram[0x987B] = d.sy + oy[k]; snes->ram[0x987C] = (d.sy + oy[k]) >> 8;
          for (int f = 0; f < 4; f++) frame();
          eng.setButton(btn.at(dirs[k]), true);
          int jumpF = -1; std::string seq;
          for (int f = 0; f < 240; f++) {
            if (f == 30) eng.setButton(btn.at(dirs[k]), false);
            frame();
            if (jumpF < 0 && std::abs(eng.game().posX() - d.dx) < 40 && std::abs(eng.game().posY() - d.dy) < 40) jumpF = f;
            if (jumpF >= 0) seq += (char)('0' + eng.ui().mapKind());
          }
          eng.setButton(btn.at(dirs[k]), false);
          if (jumpF < 0) continue;
          char fin = seq.empty() ? '?' : seq.back();
          size_t first = seq.find_first_not_of('0');
          bool flash = fin == '1' && seq.find('2') != std::string::npos;
          bad += flash;
          printf("door %d %d,%d -> %d,%d end %c held %zu %s\n", n, d.sx, d.sy, d.dx, d.dy, fin, first == std::string::npos ? seq.size() : first, flash ? "FLASH" : "ok");
          if (flash) printf("   %s\n", seq.c_str());
          break;
        }
        n++; fflush(stdout);
      }
      printf("doorflash %d doors, %d flashed\n", n, bad); fflush(stdout);
      eng.loadState("flash_base.st");
    }
    else if (cmd == "doortour") {   // doortour x0 y0 x1 y1 [frames]: walk into each door starting in the box; shots of both screens on the Map tab
      int x0, y0, x1, y1, nf = 150; is >> x0 >> y0 >> x1 >> y1 >> nf;
      eng.saveState("tour_base.st");
      int n = 0;
      for (auto& d : eng.game().doorLinks()) {
        if (d.sx < x0 || d.sx > x1 || d.sy < y0 || d.sy > y1) continue;
        const char* dirs[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
        const int ox[4] = {0, 0, 12, -12}, oy[4] = {12, -12, 0, 0};
        int took = -1;
        for (int k = 0; k < 4 && took < 0; k++) {
          eng.loadState("tour_base.st"); frame();
          snes->ram[0x9877] = d.sx + ox[k]; snes->ram[0x9878] = (d.sx + ox[k]) >> 8; snes->ram[0x987B] = d.sy + oy[k]; snes->ram[0x987C] = (d.sy + oy[k]) >> 8;
          eng.setButton(btn.at(dirs[k]), true);
          for (int f = 0; f < nf; f++) {
            if (f == 30) eng.setButton(btn.at(dirs[k]), false);
            frame();
            if (took < 0 && std::abs(eng.game().posX() - d.dx) < 40 && std::abs(eng.game().posY() - d.dy) < 40) took = k;
          }
          eng.setButton(btn.at(dirs[k]), false);
        }
        eng.ui().setTab(2);
        for (int f = 0; f < 60; f++) frame();
        const auto& p = eng.ui().indoorPlan();
        printf("tour %d door %d,%d -> %d,%d took %d pos %d,%d indoor %d rooms %d key %d,%d\n   %s\n", n, d.sx, d.sy, d.dx, d.dy, took, eng.game().posX(), eng.game().posY(), p.indoor(), p.rooms(), p.keyX(), p.keyY(), p.describe().c_str());
        char nm[48]; snprintf(nm, sizeof nm, "tb%02d", n); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1);
        snprintf(nm, sizeof nm, "tt%02d", n); shot(nm);
        fflush(stdout); n++;
      }
      eng.loadState("tour_base.st");
    }
    else if (cmd == "indoor") { const auto& p = eng.ui().indoorPlan(); printf("indoor %d rooms %d unknown %zu key %d,%d pos %d,%d\n", p.indoor(), p.rooms(), p.unknown().size(), p.keyX(), p.keyY(), eng.game().posX(), eng.game().posY()); printf("  %s\n", p.describe().c_str()); }
    else if (cmd == "doorsweep") {   // doorsweep radius frames: walk into every door near the player; report bottom-screen battle/swirl with no battle
      int r = 600, nf = 180; is >> r >> nf;
      eng.saveState("sweep_base.st");
      int px = eng.game().posX(), py = eng.game().posY();
      auto doors = eng.game().doorLinks();
      int n = 0;
      for (auto& d : doors) {
        if (std::abs(d.sx - px) > r || std::abs(d.sy - py) > r) continue;
        eng.loadState("sweep_base.st"); frame();
        const char* dirs[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
        const int ox[4] = {0, 0, 12, -12}, oy[4] = {12, -12, 0, 0};
        int took = -1, battleFr = 0, swirlFr = 0, firstB = -1;
        for (int k = 0; k < 4 && took < 0; k++) {
          eng.loadState("sweep_base.st"); frame();
          auto setPos = [&](int x, int y) { snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8; };
          setPos(d.sx + ox[k], d.sy + oy[k]);
          eng.setButton(btn.at(dirs[k]), true);
          battleFr = swirlFr = 0; firstB = -1;
          for (int f = 0; f < nf; f++) {
            if (f == 30) eng.setButton(btn.at(dirs[k]), false);
            frame();
            bool b = eng.ui().screen() == ebt::Screen::Battle;
            if (b) { battleFr++; if (firstB < 0) firstB = f; }
            if (eng.patches().swirling()) swirlFr++;
            int x = eng.game().posX(), y = eng.game().posY();
            if (took < 0 && (std::abs(x - d.dx) < 40 && std::abs(y - d.dy) < 40)) took = k;
          }
          eng.setButton(btn.at(dirs[k]), false);
          if (took >= 0 || battleFr) break;
        }
        printf("door %d,%d -> %d,%d took %s battleFrames %d (first %d) swirl %d\n", d.sx, d.sy, d.dx, d.dy, took >= 0 ? dirs[took] : "no", battleFr, firstB, swirlFr);
        if (battleFr) { char nm[64]; snprintf(nm, sizeof nm, "phantom_%d_%d", d.sx, d.sy); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
        n++; fflush(stdout);
      }
      eng.loadState("sweep_base.st");
      printf("doorsweep done %d doors\n", n);
    }
    else if (cmd == "doorall") {   // doorall srcx srcy DIR frames [from to]: send one reachable door to every door destination in turn
      int sx, sy, nf = 200, from = 0, to = 1 << 30; std::string dir; is >> sx >> sy >> dir >> nf >> from >> to;
      uint8_t* rom = snes->cart->rom; int romSize = snes->cart->romSize;
      size_t entry = 0; std::vector<int> dests;
      for (int k = 0; k < 1280; k++) {
        const uint8_t* a = rom + 0x100000 + 4 * k;
        uint32_t p = a[0] | a[1] << 8 | a[2] << 16;
        if (p < 0xC00000 || (int)(p - 0xC00000) + 2 >= romSize) continue;
        size_t o = p - 0xC00000; int n = rom[o] | rom[o + 1] << 8; o += 2;
        for (int i = 0; i < n && i < 64; i++, o += 5) {
          if (rom[o + 2] != 2) continue;
          int x = (k % 32) * 256 + rom[o + 1] * 8, y = (k / 32) * 256 + rom[o] * 8, ptr = rom[o + 3] | rom[o + 4] << 8;
          if (x == sx && y == sy) entry = o;
          if (std::find(dests.begin(), dests.end(), ptr) == dests.end()) dests.push_back(ptr);
        }
      }
      if (!entry) { printf("doorall: no door at %d,%d\n", sx, sy); continue; }
      uint8_t keep0 = rom[entry + 3], keep1 = rom[entry + 4];
      eng.saveState("sweep_base.st");
      int bad = 0, i = 0;
      for (int ptr : dests) {
        if (i < from || i > to) { i++; continue; }
        rom[entry + 3] = ptr & 0xff; rom[entry + 4] = ptr >> 8;
        eng.loadState("sweep_base.st");
        size_t d = 0x0F0000 + ptr;
        int dy = ((rom[d + 6] | rom[d + 7] << 8) & 0x3fff) * 8, dx = ((rom[d + 8] | rom[d + 9] << 8) & 0x3fff) * 8;
        { int x = sx + (dir == "LEFT" ? 12 : dir == "RIGHT" ? -12 : 0), y = sy + (dir == "UP" ? 12 : dir == "DOWN" ? -12 : 0); snes->ram[0x9877] = x; snes->ram[0x9878] = x >> 8; snes->ram[0x987B] = y; snes->ram[0x987C] = y >> 8; }
        eng.setButton(btn.at(dir), true);
        int battleFr = 0, firstB = -1, swirlFr = 0, arrived = -1, lastScr = (int)eng.ui().screen(), flips = 0, foes = 0;
        for (int f = 0; f < nf; f++) {
          if (f == 24) eng.setButton(btn.at(dir), false);
          frame();
          int scr = (int)eng.ui().screen();
          if (scr != lastScr) { flips++; lastScr = scr; }
          if (eng.ui().screen() == ebt::Screen::Battle) { battleFr++; if (firstB < 0) firstB = f; }
          if (eng.patches().swirling()) swirlFr++;
          foes = std::max(foes, (int)eng.ui().battleView().foes.size());
          if (getenv("DOORLOG") && (eng.patches().swirling() || scr != 0)) printf("  f%d swirl %d screen %d foes %zu\n", f, eng.patches().swirling(), scr, eng.ui().battleView().foes.size());
          if (getenv("DOORSHOT") && f >= atoi(getenv("DOORSHOT")) && f % 6 == 0 && f < atoi(getenv("DOORSHOT")) + 240) { char nm[48]; snprintf(nm, sizeof nm, "ds%04d", f); shot(nm); snprintf(nm, sizeof nm, "db%04d", f); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
          if (getenv("DOORRAM") && f % 10 == 0) { char nm[48]; snprintf(nm, sizeof nm, "r%d_%04d.bin", i, f); std::ofstream(nm, std::ios::binary).write((char*)snes->ram, 0x20000); }
          if (arrived < 0 && std::abs(eng.game().posX() - dx) < 48 && std::abs(eng.game().posY() - dy) < 48) arrived = f;
        }
        eng.setButton(btn.at(dir), false);
        bool odd = (battleFr || swirlFr) && !foes;   // a swirl or battle screen with no battle after it
        if (odd) bad++;
        printf("dest %d ptr %04x -> %d,%d style %02x arrived %d screenFlips %d battleFrames %d (first %d) swirl %d foes %d%s\n", i, ptr, dx, dy, rom[d + 10], arrived, flips, battleFr, firstB, swirlFr, foes, odd ? "  <<<" : "");
        if (odd) { char nm[64]; snprintf(nm, sizeof nm, "phantom_%d", i); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); shot(std::string(nm) + "_top"); }
        fflush(stdout); i++;
      }
      rom[entry + 3] = keep0; rom[entry + 4] = keep1;
      eng.loadState("sweep_base.st");
      printf("doorall done %zu destinations, %d odd\n", dests.size(), bad);
    }
    else if (cmd == "warpsweep") {   // warpsweep state from to frames: teleport to each destination, wander; flag spirals with no battle, dark screens
      std::string base; int from, to, nf = 600; is >> base >> from >> to >> nf;
      uint8_t* rom = snes->cart->rom;
      const char* dirs[] = {"UP", "RIGHT", "DOWN", "LEFT"};
      unsigned rng = 777;
      for (int n = from; n <= to; n++) {
        eng.loadState(base);
        const uint8_t code[4] = {0x1f, 0x21, (uint8_t)n, 0x02};
        for (int i = 0; i < 4; i++) rom[0x07c58f + i] = code[i];
        for (int i = 0; i < 5; i++) frame();
        int x0 = eng.game().posX(), y0 = eng.game().posY();
        eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
        eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
        int swirlF = 0, battleF = 0, foes = 0, dark = 0, held = -1, noFoeSwirl = 0, swirlRun = 0;
        std::string why;
        for (int f = 0; f < nf; f++) {
          if (f >= 90 && f % 20 == 0) { if (held >= 0) eng.setButton(held, false); rng = rng * 1103515245 + 12345; held = btn.at(dirs[(rng >> 16) % 4]); eng.setButton(held, true); }
          if (f % 9 == 4) eng.setButton(btn.at("B"), true); if (f % 9 == 6) eng.setButton(btn.at("B"), false);
          frame();
          bool sw = eng.patches().swirling(), inB = eng.ui().screen() == ebt::Screen::Battle;
          int fo = (int)eng.ui().battleView().foes.size();
          if (sw) { swirlF++; swirlRun = 300; }
          if (fo) { foes = std::max(foes, fo); swirlRun = 0; }
          if (swirlRun > 0 && --swirlRun == 0) { noFoeSwirl++; why += " swirlnobattle@" + std::to_string(f); }
          if (inB) battleF++;
          if (getenv("WARPLOG") && (sw || inB || eng.patches().battleCodeAge() == 0)) { const Ppu* pp = snes->ppu; printf("  f%d swirl %d battle %d foes %d age %u bright %d fb %d pos %d,%d win5 %d%d\n", f, sw, inB, fo, eng.patches().battleCodeAge(), pp->brightness, pp->forcedBlank, eng.game().posX(), eng.game().posY(), pp->windowLayer[5].window1enabled, pp->windowLayer[5].window2enabled); }
          if (getenv("WARPSHOT") && f >= atoi(getenv("WARPSHOT")) && f < atoi(getenv("WARPSHOT")) + 40 && f % 2 == 0) { char nm[48]; snprintf(nm, sizeof nm, "ws%d_%03d", n, f); shot(nm); snprintf(nm, sizeof nm, "wsb%d_%03d", n, f); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
          Ppu* p = snes->ppu;
          if (f > 120 && !inB && (p->forcedBlank || p->brightness == 0)) dark++;
          if (f == 100 || f == nf - 1) { char nm[48]; snprintf(nm, sizeof nm, "w%03d_%s", n, f == 100 ? "a" : "z"); shot(nm); snprintf(nm, sizeof nm, "wb%03d_%s", n, f == 100 ? "a" : "z"); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
          if (inB && fo && battleF > 400) break;   // a real battle: enough
        }
        if (held >= 0) eng.setButton(held, false);
        if (dark > 200) why += " dark" + std::to_string(dark);
        printf("warp %d from %d,%d to %d,%d swirl %d battle %d foes %d%s\n", n, x0, y0, eng.game().posX(), eng.game().posY(), swirlF, battleF, foes, why.c_str());
        fflush(stdout);
      }
    }
    else if (cmd == "battlesweep") {   // battlesweep state from to frames: every enemy group, random play; flags top windows shown briefly
      std::string base; int from, to, nf = 2400, full = 0, seed = 12345; is >> base >> from >> to >> nf >> full >> seed;
      uint8_t* rom = snes->cart->rom;
      const char* keys[] = {"A", "A", "A", "B", "UP", "DOWN", "LEFT", "RIGHT", "A", "B"};
      unsigned rng = (unsigned)seed;
      std::vector<uint32_t> snap;
      for (int g = from; g <= to; g++) {
        eng.loadState(base);
        std::vector<uint8_t> code = {0x18, 0x04};
        if (full) {   // the whole party, strong, with their PSI (learned by level)
          for (int id = 2; id <= 4; id++) { code.push_back(0x1f); code.push_back(0x11); code.push_back((uint8_t)id); }
          for (int id = 1; id <= 4; id++) {
            uint8_t* c = snes->ram + 0x99CE + 95 * (id - 1);
            auto w16 = [&](int o, int v) { c[o] = v; c[o + 1] = v >> 8; };
            c[5] = (uint8_t)full; w16(10, 600); w16(12, 400); w16(69, 600); w16(71, 600); w16(75, 400); w16(77, 400);
            for (int k = 21; k <= 27; k++) c[k] = 90;
          }
        }
        for (uint8_t b : {(uint8_t)0x1f, (uint8_t)0x23, (uint8_t)(g & 0xff), (uint8_t)(g >> 8), (uint8_t)0x02}) code.push_back(b);
        for (size_t i = 0; i < code.size(); i++) rom[0x07c58f + i] = code[i];
        for (int i = 0; i < 5; i++) frame();
        eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
        eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false); for (int i = 0; i < 2; i++) frame();
        std::map<int, int> run, total, flashes; std::map<int, std::vector<uint32_t>> first;
        int battleF = 0, dropRun = 0, drops = 0, held = -1, holdLeft = 0, endF = -1, ws = 0;
        // INTROLOG: the battle intro only. When it starts, when the command menu first shows, when it is gone.
        static const bool introLog = getenv("INTROLOG") != nullptr;
        int inStart = -1, inMenu = -1, inOut = -1, inEnd = -1, inMax = 0; bool inCover = false, inFx = false;
        // WINLOG: the game's battle totals when YOU WON! comes up, and what each member really got by the end
        static const bool winLog = getenv("WINLOG") != nullptr;
        bool wlWon = false, wlArmed = false; std::map<int, ebt::CharInfo> wlStart;
        if (winLog) for (int id = 1; id <= 4; id++) wlStart[id] = eng.game().character(id);
        bool seenBattle = false;
        for (int f = 0; f < nf; f++) {
          if (holdLeft > 0 && --holdLeft == 0) { eng.setButton(held, false); }
          if (holdLeft == 0 && f % 7 == 0) { rng = rng * 1103515245 + 12345; held = btn.at(keys[(rng >> 16) % 10]); eng.setButton(held, true); holdLeft = 3; }
          frame();
          if (getenv("FORCEDROP") && snes->ram[0xAA10]) snes->ram[0xAA10] = (uint8_t)strtoul(getenv("FORCEDROP"), nullptr, 16);   // the drop, whatever it was (cheat tests)
          bool inB = eng.ui().screen() == ebt::Screen::Battle;
          if (getenv("FORCEDROP")) { static std::string lastT; std::string t; for (uint8_t ch : eng.rawText_) t += ch >= 0x50 && ch < 0xB0 ? (char)(ch - 0x30) : ' '; static int chAt = -1; static uint8_t lastS = 0, lastJ = 0; uint8_t sNow = snes->ram[0x984B], jNow = snes->ram[0x9AB4]; if (sNow != lastS || jNow != lastJ) { chAt = f; printf("change f%d storage %02x jeff5 %02x\n", f, sNow, jNow); } lastS = sNow; lastJ = jNow; if (chAt >= 0 && (f == chAt + 1 || f == chAt + 300)) printf("window f%d: %s\n", f, t.substr(t.size() > 160 ? t.size() - 160 : 0).c_str()); lastT = t; }
          if (getenv("INTROSHOT") && inB && eng.ui().introFrames() == 60) { char nm[48]; snprintf(nm, sizeof nm, "intro_g%d", g); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 2); }
          if (winLog) {
            const auto& bv = eng.ui().battleView();
            const uint8_t* r = snes->ram;
            if (inB && !bv.won && !eng.ui().preBattle() && !wlArmed) {   // this battle is under way
              wlArmed = true;
              char nm[48]; snprintf(nm, sizeof nm, "pre_g%d.bin", g); FILE* fo = fopen(nm, "wb"); if (fo) { fwrite(snes->ram, 1, 0x20000, fo); fclose(fo); }
            }
            if (wlArmed && bv.won && !wlWon) {
              char nm[48]; snprintf(nm, sizeof nm, "won_g%d.bin", g); FILE* fo = fopen(nm, "wb"); if (fo) { fwrite(snes->ram, 1, 0x20000, fo); fclose(fo); }
              printf("win group %d f%d total exp %u money %u after:", g, f, r[0xa974] | r[0xa975] << 8 | r[0xa976] << 16, r[0xa978] | r[0xa979] << 8);
              for (int k = 0xa97a; k < 0xa984; k++) printf(" %02x", r[k]);
              printf("\n");
            }
            { static unsigned lastTot = 0; unsigned tot = snes->ram[0xA974] | snes->ram[0xA975] << 8 | snes->ram[0xA976] << 16; if (tot != lastTot) { printf("total group %d f%d %u -> %u won %d\n", g, f, lastTot, tot, (int)bv.won); lastTot = tot; } }
            wlWon = wlWon || (wlArmed && bv.won);
            { static int wonAt = -1; if (!wlWon) wonAt = -1; else if (wonAt < 0) wonAt = f; else if (f == wonAt + 150) { char nm[48]; snprintf(nm, sizeof nm, "vic_g%d", g); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 2); } }
            if (wlWon && !inB) {
              if (getenv("FORCEDROP")) { std::string t; for (uint8_t ch : eng.rawText_) t += ch >= 0x50 && ch < 0xB0 ? (char)(ch - 0x30) : ' '; printf("text: %s\n", t.substr(t.size() > 160 ? t.size() - 160 : 0).c_str()); printf("storage:"); for (int i = 0; i < 6; i++) printf(" %02x", snes->ram[0x984B + i]); printf("\n"); }
              printf("got group %d (total now %u, alive members):", g, (unsigned)(snes->ram[0xA974] | snes->ram[0xA975] << 8 | snes->ram[0xA976] << 16));
              for (int id = 1; id <= 4; id++) {
                ebt::CharInfo now = eng.game().character(id), was = wlStart[id];
                printf(" [%d +%ld exp hp%d", id, (long)now.exp - (long)was.exp, now.hp);
                for (int k = 0; k < ebt::kInvSlots; k++) if (now.items[k] != was.items[k]) printf(" item%d:%d->%d", k, was.items[k], now.items[k]);
                printf("]");
              }
              printf("\n"); fflush(stdout); wlWon = false; break;
            }
          }
          if (introLog) {
            int ph = eng.ui().introPhase();
            const auto& bv = eng.ui().battleView();
            bool menu = inB && !eng.ui().preBattle() && (bv.menu || bv.list.active);
            if (ph && inStart < 0) inStart = f;
            if (ph) inMax = std::max(inMax, eng.ui().introFrames());
            if (menu && inMenu < 0) inMenu = f;
            if (ph == 2 && inOut < 0) inOut = f;
            if (inStart >= 0 && !ph && inEnd < 0) inEnd = f;
            if (ph && inMenu >= 0 && f - inMenu > 30) inCover = true;   // still over the battle screen well after the menu
            if (ph == 2 && inMenu < 0 && !bv.won) inFx = true;            // handed off before any menu (the enemy struck first)
            if ((inEnd >= 0 && inMenu >= 0 && f > std::max(inEnd, inMenu) + 10) || (bv.won && f > 0)) {
              printf("intro group %d start %d menu %d handoff %d end %d longest %d%s%s%s%s\n", g, inStart, inMenu, inOut, inEnd, inMax,
                     inStart < 0 ? " NO-INTRO" : "", inCover ? " COVERS-MENU" : "", inMax >= 600 ? " HIT-LIMIT" : "", inFx ? " (enemy first)" : "");
              fflush(stdout);
              break;
            }
            if (f == nf - 1) { printf("intro group %d start %d menu %d handoff %d end %d longest %d NO-MENU-SEEN%s%s\n", g, inStart, inMenu, inOut, inEnd, inMax, inCover ? " COVERS-MENU" : "", inMax >= 600 ? " HIT-LIMIT" : ""); fflush(stdout); }
          }
          if (getenv("SCRLOG")) {   // each change of the bottom screen, with the game's picture state
            static int last = -1; int sc = (int)eng.ui().screen();
            if (sc != last) printf("g%d f%d screen %d blank %d bright %d mode %d bcage %u\n", g, f, sc, snes->ppu->forcedBlank, snes->ppu->brightness, snes->ppu->mode, eng.patches().battleCodeAge());
            last = sc;
          }
          {   // the battle message box: no jumps or blinks while it shows one page
            static ebt::WideBox::Geom pg; static bool pa = false; static int gap = 0, lastG = -1;
            if (lastG != g || f == 0) { pa = false; gap = 0; lastG = g; }
            const auto& wb = eng.wideBox(); auto gg = wb.geom(); bool a = wb.active() && inB;
            { int vs = snes->ppu->bgLayer[snes->ppu->textLayer].vScroll & 0x3ff, hs = snes->ppu->bgLayer[snes->ppu->textLayer].hScroll & 0x3ff;   // the game's own shake moves it too
              gg.top += vs >= 512 ? vs - 1024 : vs; gg.left += hs >= 512 ? hs - 1024 : hs; }
            static int boxShots = 0;
            if (a && pa && gg.pages == pg.pages && (gg.left != pg.left || gg.top != pg.top)) { printf("g%d f%d box moved %d,%d -> %d,%d cols %d->%d rows %d->%d\n", g, f, pg.left, pg.top, gg.left, gg.top, pg.cols, gg.cols, pg.rows, gg.rows); drops++; if (getenv("BOXSHOT")) boxShots = 4; }
            if (boxShots > 0) { char nm[48]; snprintf(nm, sizeof nm, "box_g%d_f%d", g, f); shot(nm); boxShots--; }
            if (a && !pa && gap > 0 && gap <= 3 && gg.pages == pg.pages) { printf("g%d f%d box blinked %d frames\n", g, f, gap); drops++; }
            if (a) { gap = 0; pg = gg; } else if (pa || gap) gap++;
            pa = a;
          }
          if (getenv("BDBG") && f >= atoi(getenv("BDBG")) && f < atoi(getenv("BDBG")) + 80) { const Ppu* p = snes->ppu; int mk = 0; for (int i = 0; i < 9 * 32; i++) mk += p->bg3CellMask[i]; const auto gg = eng.wideBox().geom(); uint16_t m3 = p->bgLayer[2].tilemapAdr; printf("  f%d main3 %d maskOn %d mask0-8 %d wide %d L%d C%d R%d vs %d hs %d bright %d t(4,1) %04x t(15,1) %04x\n", f, p->layer[2].mainScreenEnabled, p->bg3CellMaskOn, mk, eng.wideBox().active(), gg.left, gg.cols, gg.rows, p->bgLayer[2].vScroll, p->bgLayer[2].hScroll, p->brightness, p->vram[(m3 + 32 + 4) & 0x7fff], p->vram[(m3 + 32 + 15) & 0x7fff]); }
          if (getenv("WINSHOT")) {   // the frames around our victory screen appearing: top and bottom
            static std::vector<std::vector<uint32_t>> ring; static bool wasWon = false; static int after = -1;
            ring.push_back(std::vector<uint32_t>((const uint32_t*)eng.topPixels(), (const uint32_t*)eng.topPixels() + eng.topW() * eng.topH()));
            if (ring.size() > 40) ring.erase(ring.begin());
            bool won = eng.ui().battleView().won || eng.ui().screen() == ebt::Screen::Defeated;
            if (won && !wasWon) { for (size_t k = 0; k < ring.size(); k += (getenv("WINEVERY") ? 1 : 4)) { char nm[48]; snprintf(nm, sizeof nm, "win_g%d_m%02d", g, (int)(ring.size() - 1 - k)); writePng(nm, ring[k].data(), eng.topW(), eng.topH(), 1); } after = 0; printf("g%d won at f%d\n", g, f); }
            if (after >= 0 && after % (getenv("WINEVERY") ? 2 : 4) == 0 && after <= 24) { char nm[48]; snprintf(nm, sizeof nm, "win_g%d_p%02d", g, after); shot(nm); snprintf(nm, sizeof nm, "winb_g%d_p%02d", g, after); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); }
            if (after >= 0) after++;
            wasWon = won; if (f == 0) { ring.clear(); wasWon = false; after = -1; }
          }
          if (inB) { if (dropRun > 0 && dropRun < 10 && seenBattle) { drops++; printf("g%d f%d bottom left battle for %d frames\n", g, f, dropRun); } dropRun = 0; seenBattle = true; battleF++; }
          else if (seenBattle) { if (++dropRun > 200 && endF < 0) endF = f; }
          if (endF >= 0) break;
          Ppu* p = snes->ppu;
          if (!inB || p->forcedBlank || p->brightness == 0) { for (auto& r : run) r.second = 0; continue; }
          uint16_t map = p->bgLayer[p->textLayer].tilemapAdr;
          auto T = [&](int x, int y) { return (uint16_t)p->vram[(map + (y & 31) * 32 + (x & 31)) & 0x7fff]; };
          std::map<int, bool> vis;
          for (int y = 0; y < 28; y++) for (int x = 0; x < 32; x++) {
            uint16_t t = T(x, y); int c = t & 0x3ff;
            if ((c != 0x10 && c != 0x13) || (t & 0xc000)) continue;
            if (p->bg3CellMaskOn && p->bg3CellMask[(y & 31) * 32 + x]) continue;
            int w = 0; for (int xx = x + 1; xx < 32; xx++) { uint16_t u = T(xx, y); if (((u & 0x3ff) == 0x10 || (u & 0x3ff) == 0x13) && (u & 0x4000)) { w = xx - x + 1; break; } }
            if (w < 3) continue;
            vis[y * 100 + x + w * 10000] = true;
          }
          if (getenv("WINLOG")) {   // each change of the windows shown, with the button held
            static std::string lastW; std::string s;
            for (auto& v : vis) s += " [" + std::to_string(v.first % 100) + "," + std::to_string(v.first / 100 % 100) + " w" + std::to_string(v.first / 10000) + "]";
            if (s != lastW) { printf("g%d f%d held %d menu %d:%s\n", g, f, held, eng.menuDebug().active ? (int)eng.menuDebug().items.size() : -1, s.c_str()); lastW = s; }
          }
          for (auto& r : run) if (!vis.count(r.first) && r.second > 0) {
            if (r.second <= 4) { flashes[r.first]++; if (flashes[r.first] <= 2) { char nm[64]; snprintf(nm, sizeof nm, "flash_g%d_%d_%d", g, r.first, flashes[r.first]); writePng(nm, first[r.first].data(), eng.topW(), eng.topH(), 1); } }
            r.second = 0;
          }
          for (auto& v : vis) { int& r = run[v.first]; if (r == 0) first[v.first].assign((const uint32_t*)eng.topPixels(), (const uint32_t*)eng.topPixels() + eng.topW() * eng.topH()); r++; total[v.first]++; if (r == 8 && total[v.first] == 8) { char nm[64]; snprintf(nm, sizeof nm, "win_g%d_%d", g, v.first); shot(nm); } }
          ws++;
        }
        if (held >= 0) eng.setButton(held, false);
        printf("group %d battleFrames %d drops %d end %d windows:", g, battleF, drops, endF);
        for (auto& t : total) printf(" [%d,%d w%d: %d%s]", t.first % 100, t.first / 100 % 100, t.first / 10000, t.second, flashes[t.first] ? (" FLASH x" + std::to_string(flashes[t.first])).c_str() : "");
        printf("\n"); fflush(stdout);
      }
    }
    else if (cmd == "textsweep") {   // textsweep state from to frames: show each NPC's text (jump from the check text); flag box jumps
      std::string base; int from, to, nf = 900; is >> base >> from >> to >> nf;
      uint8_t* rom = snes->cart->rom;
      std::vector<uint32_t> seen;
      int texts = 0, flagged = 0;
      for (int id = from; id <= to; id++) {
        int cfg = 0x0F8985 + id * 17; uint32_t tp = rom[cfg + 9] | rom[cfg + 10] << 8 | rom[cfg + 11] << 16;
        if (tp < 0xC00000 || std::find(seen.begin(), seen.end(), tp) != seen.end()) continue;
        seen.push_back(tp);
        g_textId = id;
        eng.loadState(base);
        const uint8_t code[6] = {0x0A, (uint8_t)tp, (uint8_t)(tp >> 8), (uint8_t)(tp >> 16), 0x00, 0x02};
        for (int i = 0; i < 6; i++) rom[0x07c58f + i] = code[i];
        for (int i = 0; i < 5; i++) frame();
        eng.setButton(btn.at("START"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("START"), false); for (int i = 0; i < 30; i++) frame();
        eng.setButton(btn.at("A"), true); for (int i = 0; i < 4; i++) frame(); eng.setButton(btn.at("A"), false);
        ebt::WideBox::Geom pg; bool pa = false, ever = false; int off = 0, gapRun = 0, shots = 0, activeF = 0;
        std::string why;
        auto flag = [&](const char* w, int f) { why += std::string(" ") + w + "@" + std::to_string(f); if (shots < 3) { char nm[64]; snprintf(nm, sizeof nm, "t%d_%s_%d", id, w, f); shot(nm); shots++; } };
        for (int f = 0; f < nf; f++) {
          if (f % 12 == 8) eng.setButton(btn.at("A"), true); if (f % 12 == 11) eng.setButton(btn.at("A"), false);
          frame();
          if (getenv("TXSHOT")) { int a0 = atoi(getenv("TXSHOT")); if (f >= a0 - 12 && f <= a0 + 12) { char nm[64]; snprintf(nm, sizeof nm, "tx%d_%03d", id, f); shot(nm); snprintf(nm, sizeof nm, "txb%d_%03d", id, f); writePng(nm, eng.bottomPixels(), eng.bottomW(), eng.bottomH(), 1); const auto g = eng.wideBox().geom(); printf("  f%d wide %d L%d T%d C%d R%d used %d pages %d\n", f, eng.wideBox().active(), g.left, g.top, g.cols, g.rows, g.used, g.pages); } }
          if (eng.ui().screen() == ebt::Screen::Battle || eng.patches().swirling()) {   // a battle (or a spiral): wait for foes; a spiral with none is a bug
            int k = 0; bool foes = false;
            for (; k < 300 && !foes; k++) { frame(); foes = !eng.ui().battleView().foes.empty(); }
            if (!foes) flag("swirlnobattle", f);
            break;
          }
          const auto& wb = eng.wideBox(); const auto g = wb.geom(); bool a = wb.active();
          if (a) {
            activeF++;
            if (pa && g.pages == pg.pages) {
              if (g.left != pg.left) flag("moved", f);
              if (g.rows < pg.rows) flag("shrank", f);
              if (g.top != pg.top) flag("vmove", f);
            }
            if (g.rows > 2 + 2 * std::max(1, g.used)) flag("emptyrows", f);
            if (!pa && ever && gapRun > 0 && gapRun <= 3) flag("blink", f);
            ever = true; gapRun = 0; off = 0;
          } else { gapRun++; if ((ever && ++off > 120) || (!ever && f > 240)) break; }
          pa = a; pg = g;
        }
        eng.setButton(btn.at("A"), false);
        texts++;
        if (!why.empty()) { flagged++; printf("npc %d text %06x active %d:%s\n", id, tp, activeF, why.substr(0, 200).c_str()); }
        else if (!activeF) printf("npc %d text %06x never wide\n", id, tp);
        fflush(stdout);
      }
      printf("textsweep done %d texts, %d flagged\n", texts, flagged);
    }
    else if (cmd == "swirl") { const Ppu* p = snes->ppu; printf("swirl %d frame %u win", eng.patches().swirling() ? 1 : 0, (unsigned)snes->frames);
      for (int i = 0; i < 6; i++) printf(" %d%d%d%d", p->windowLayer[i].window1enabled, p->windowLayer[i].window2enabled, p->windowLayer[i].window1inversed, p->windowLayer[i].window2inversed);
      printf(" w1 %d-%d w2 %d-%d main%d%d%d%d bright%d cm%d\n", p->window1left, p->window1right, p->window2left, p->window2right, p->layer[0].mainScreenWindowed, p->layer[1].mainScreenWindowed, p->layer[2].mainScreenWindowed, p->layer[3].mainScreenWindowed, p->brightness, p->clipMode); }
    else if (cmd == "equip") {   // equip member slot item name...: as the Goods tab's Equip view asks
      ebt::EquipRequest r; is >> r.member >> r.slot; std::getline(is, r.item);
      while (!r.item.empty() && r.item[0] == ' ') r.item.erase(0, 1);
      eng.ui().requestEquip(r);
    }
    else if (cmd == "artstate") { int s2 = 0, p = 0; is >> s2 >> p; eng.ui().setArtState(s2); eng.ui().artProgress()->store(p); }
    else if (cmd == "debug") { eng.ui().setDebugTools(true); }
    else if (cmd == "judder") { std::string j = eng.takeJudderNote(); if (!j.empty()) printf("%s\n", j.c_str()); }
    else if (cmd == "lag") { printf("lag %d %d\n", snes->ppu->rawFixX, snes->ppu->rawFixY); }
    else if (cmd == "overclock") { int v; is >> v; snes->overclock = v != 0; }
    else if (cmd == "fxlog") eng.ui().fxLog = true;
    else if (cmd == "tmap") { Ppu* p = snes->ppu; uint16_t m = p->bgLayer[p->textLayer].tilemapAdr; printf("tmap layer%d h%d v%d\n", p->textLayer, p->bgLayer[p->textLayer].hScroll, p->bgLayer[p->textLayer].vScroll); for (int y = 0; y < 16; y++) { for (int x = 0; x < 32; x++) printf(" %04x", p->vram[(m + y * 32 + x) & 0x7fff]); printf("\n"); } }
    else if (cmd == "anybanner") eng.anyBanner = true;
    else if (cmd == "cmdvis") { auto r = eng.cmdLabelsShown(); if (r.first) printf("cmdvis f%u %d/%d\n", (unsigned)snes->frames, r.first, r.second); }
    else if (cmd == "fx") { int k, t, a; is >> k >> t >> a; eng.ui().battleFx((ebt::BottomUI::FxKind)k, t, a); }
    else if (cmd == "smashimg") { std::string n; is >> n; const auto& im = eng.ui().smashImage(); printf("smashimg %dx%d\n", im.w, im.h); if (im.w) { std::vector<uint32_t> p(im.px); for (auto& q : p) q = q ? (q & 0xffffff) : 0x202020; writePng(n, p.data(), im.w, im.h, 4); } }
    else if (cmd == "f") printf("frame %u\n", (unsigned)snes->frames);
    else if (cmd == "heardtext") printf("text: %s\n", eng.guide().recentText().c_str());
    else if (cmd == "say") {   // feed text to the guide as if the game printed it
      std::string rest; std::getline(is, rest);
      for (unsigned char ch : rest) if (ch >= 0x20 && ch < 0x80) eng.guide().onTextChar((uint8_t)(ch + 0x30), eng.tracker());
    }
    else if (cmd == "ram") { unsigned a, n; is >> std::hex >> a >> n; printf("%05x:", a); for (unsigned i = 0; i < n; i++) printf(" %02x", snes->ram[(a + i) & 0x1ffff]); printf("\n"); }
    else if (cmd == "dumpram") { std::string n; is >> n; std::ofstream(n, std::ios::binary).write((char*)snes->ram, 0x20000); }
    else if (cmd == "titledump") {   // titledump from to step: a fresh copy of the game from power-on, its frames as PNGs
      int a = 0, b = 0, st = 30, wd = 0; is >> a >> b >> st >> wd;
      ebt::launcher_art::boot(rom, b, [&](int n, const uint32_t* px) { if (n >= a && (n - a) % st == 0) { char nm[64]; snprintf(nm, sizeof nm, "title_%05d", n); writePng(nm, px, 256 + 2 * wd, 224, 1); } return true; }, wd);
    }
    else if (cmd == "titleaudio") {   // titleaudio from to name: the sound from power-on, frames [from, to), as outdir/name.wav, with loudness per second
      int a = 0, b = 0; std::string nm; is >> a >> b >> nm; std::vector<int16_t> all; double acc = 0; int k = 0;
      ebt::launcher_art::listen(rom, b, [&](int n, const int16_t* s) {
        for (int i = 0; i < ebt::launcher_art::kAudioPerFrame * 2; i++) acc += (double)s[i] * s[i];
        if (++k == 30) { printf("f%5d rms %6.0f\n", n, sqrt(acc / (30.0 * ebt::launcher_art::kAudioPerFrame * 2))); acc = 0; k = 0; }
        if (n >= a) all.insert(all.end(), s, s + ebt::launcher_art::kAudioPerFrame * 2);
        return true; });
      ebt::launcher_art::writeWav(outdir + nm + ".wav", all);
    }
    else if (cmd == "inv") {   // inv: each party member's bag (slot:item)
      for (int s = 0; s < ebt::kMaxParty; s++) { int id = eng.game().partyMember(s); if (id < 1 || id > 4) continue;
        auto ci = eng.game().character(id); printf("inv %s(%d):", ci.name.c_str(), id);
        for (int k = 0; k < ebt::kInvSlots; k++) if (ci.items[k]) printf(" %d:%s", k, eng.game().itemName(ci.items[k]).c_str()); printf("\n"); }
    }
    else if (cmd == "untilwon") {   // untilwon frames: mash A until the bottom screen shows YOU WON!
      int n; is >> n; int f = 0;
      for (; f < n && !eng.ui().battleView().won; f++) {
        for (int s = 8; s < 32; s++) {   // the enemies down to 1 HP, so the first hit wins
          uint8_t* r = snes->ram; uint32_t b = 0x9FAC + s * 0x4E;
          if (r[b + 0x0C] && r[b + 0x0E] && (r[b + 0x11] | r[b + 0x12 ] << 8) > 1) { r[b + 0x11] = 1; r[b + 0x12] = 0; r[b + 0x13] = 1; r[b + 0x14] = 0; }
        }
        eng.setButton(btn.at("A"), f % 16 < 3); frame();
      }
      eng.setButton(btn.at("A"), false);
      printf("untilwon %s after %d frames (screen %d)\n", eng.ui().battleView().won ? "won" : "NOT won", f, (int)eng.ui().screen());
    }
    else if (cmd == "scr") printf("scr f%u screen %d won %d\n", (unsigned)snes->frames, (int)eng.ui().screen(), (int)eng.ui().battleView().won);
    else if (cmd == "shiftwatch") {   // shiftwatch frames: mash A; report bright ink in the top 96 rows that slides 1-3 px sideways between frames
      int n; is >> n; int W = eng.topW(); std::vector<std::vector<uint8_t>> prev; std::vector<uint32_t> prevPx;
      int found = 0;
      for (int f = 0; f < n; f++) {
        eng.setButton(btn.at("A"), f % 6 == 0);
        frame();
        const uint32_t* p = eng.topPixels();
        std::vector<std::vector<uint8_t>> cur(96, std::vector<uint8_t>(W));
        for (int y = 0; y < 96; y++)
          for (int x = 0; x < W; x++) { uint32_t c = p[y * W + x]; int l = ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255); cur[y][x] = l > 600; }
        if (!prev.empty()) {
          for (int d = -3; d <= 3; d++) {
            if (!d) continue;
            int lines = 0, inkN = 0;
            for (int y = 0; y < 96; y++) {
              int was = 0, kept = 0, keptShift = 0;
              for (int x = 4; x < W - 4; x++) if (prev[y][x]) { was++; kept += cur[y][x]; keptShift += cur[y][x + d]; }
              if (was >= 6 && kept * 10 < was * 5 && keptShift * 10 >= was * 9) { lines++; inkN += was; }
            }
            if (lines >= 3) { found++; printf("shiftwatch f%u: %d rows of ink moved %+d px (%d px of ink)\n", (unsigned)snes->frames, lines, d, inkN);
              char nm[64]; snprintf(nm, sizeof nm, "sw_%u", (unsigned)snes->frames); shot(nm);
              snprintf(nm, sizeof nm, "sw_%u_before", (unsigned)snes->frames); writePng(nm, prevPx.data(), W, eng.topH(), 1); }
          }
        }
        prev.swap(cur);
        prevPx.assign(p, p + (size_t)W * eng.topH());
      }
      eng.setButton(btn.at("A"), false);
      printf("shiftwatch %d shifts\n", found);
    }
    else if (cmd == "widewatch") {   // widewatch frames: report any word of the wide box that moves while it stays up
      int n; is >> n; std::map<std::pair<int, int>, std::pair<int, int>> was; int pages = -1, moves = 0, up = 0;
      for (int f = 0; f < n; f++) {
        frame();
        const auto& g = eng.wideBox().geom();
        eng.setButton(btn.at("A"), f % 6 == 0);
        if (!eng.wideBox().active()) { was.clear(); continue; }
        up++;
        if (g.pages != pages) { was.clear(); pages = g.pages; }
        std::map<std::pair<int, int>, std::pair<int, int>> now;
        for (const auto& w : g.words) now[{w[0], w[1]}] = {w[2], w[3]};
        for (const auto& kv : now) {
          auto it = was.find(kv.first);
          if (it != was.end() && it->second != kv.second) {
            moves++;
            printf("widewatch f%u: word at line %d col %d moved row %d x %d -> row %d x %d\n", (unsigned)snes->frames, kv.first.first, kv.first.second,
                   it->second.first, it->second.second, kv.second.first, kv.second.second);
          }
        }
        was = now;
      }
      eng.setButton(btn.at("A"), false);
      printf("widewatch %d moves\n", moves);
    }
    else if (cmd == "launcherart") {   // launcherart: hero.gif, hero-bottom.gif, logo.gif and jingle.wav from the title sequence, timed
      auto t0 = std::chrono::steady_clock::now(); std::atomic<int> pr{0};
      bool ok = ebt::launcher_art::make(rom, outdir, &pr);
      printf("launcherart %s in %.1f s (progress %d)\n", ok ? "ok" : "FAILED", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), pr.load());
    }
    else if (cmd == "dumpvram") { std::string n; is >> n; std::ofstream(n, std::ios::binary).write((char*)snes->ppu->vram, 0x10000); }
    else fprintf(stderr, "unknown cmd %s\n", cmd.c_str());
  }
  if (recF) gzclose(recF);
  return 0;
}
