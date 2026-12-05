#include "bottom_ui.h"
#include "icons.h"
#include "areas.h"
#include <algorithm>
#include <set>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <cstdlib>

namespace ebt {

namespace col {
const uint32_t bg = 0x15122a, bg2 = 0x1b1734, panel = 0x261f44, panelHi = 0x35295c;
const uint32_t border = 0xe6dfc4, text = 0xf2f0ea, dim = 0x8f88ad, accent = 0xf8cf4a;
const uint32_t mainC = 0xf2785a, sideC = 0x5ac4f2, ok = 0x6fdb73, hp = 0x6fdb73, hpLow = 0xf06262, pp = 0x6aa8f8;
const uint32_t barBg = 0x0d0b1a;
}

static std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
static std::string fmt(const char* f, ...) {
  char buf[160];
  va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap);
  return buf;
}

static const int kTabH = 32, kContentY = 36;   // tabs tall enough to tap easily

// ---- naming keyboard -------------------------------------------------------
// Mirrors the game's own name-entry grid. gx/gy are the game's cursor values
// for each cell (x counts half-columns); codes are game text codes, which the
// ROM font draws at glyph (code - 0x50), i.e. ASCII char (code - 0x30).
namespace {
enum KeyKind { KChar, KCase, KDontCare, KBack, KOk };
struct KeyDef { int gx, gy; uint8_t code; KeyKind kind; int x, y, w, h; };

const int kKeyW = 30, kKeyH = 36, kPitch = 33, kKeysX = 4, kKeysY = 88, kSymGap = 10;
int keyX(int col) { return kKeysX + col * kPitch + (col >= 10 ? kSymGap : 0); }
int keyY(int row) { return kKeysY + row * 40; }

std::vector<KeyDef> buildKeys() {
  std::vector<KeyDef> k;
  auto ch = [&](int col, int row, int gx, uint8_t code) { k.push_back({gx, row, code, KChar, keyX(col), keyY(row), kKeyW, kKeyH}); };
  for (int i = 0; i < 9; i++) ch(i, 0, 2 * i, 0x71 + i);          // A-I
  for (int i = 0; i < 9; i++) ch(i, 1, 2 * i, 0x7a + i);          // J-R
  for (int i = 0; i < 8; i++) ch(i, 2, 2 * i, 0x83 + i);          // S-Z
  ch(8, 2, 16, 0x50);                                              // space
  for (int i = 0; i < 10; i++) ch(i, 3, 2 * i, 0x60 + i);         // 0-9
  static const uint8_t symA[5] = {0x5d, 0x57, 0x5e, 0x51, 0x6f}, symB[5] = {0x53, 0xae, 0x5f, 0xac, 0xaf};
  for (int r = 0; r < 5; r++) { ch(10, r, 22, symA[r]); ch(11, r, 24, symB[r]); }
  k.push_back({0, 4, 0, KCase, keyX(0), keyY(4), 4 * kPitch - 3, kKeyH});
  int by = keyY(5) + 4;
  k.push_back({0, 6, 0, KDontCare, 4, by, 150, 44});
  k.push_back({0x11, 6, 0, KBack, 158, by, 118, 44});
  k.push_back({0x19, 6, 0, KOk, 280, by, 128, 44});
  return k;
}
const std::vector<KeyDef>& keys() { static const std::vector<KeyDef> k = buildKeys(); return k; }

std::string glyph(uint8_t code) { return std::string(1, (char)(code - 0x30)); }
uint8_t shown(uint8_t code, bool small) { return (small && code >= 0x71 && code <= 0x8a) ? code + 0x20 : code; }

// EarthBound's plain window flavour: near-black fill, white rounded border.
const uint32_t kWin = 0x101018, kWinHi = 0x2c2c50, kWinBorder = 0xf8f8f8, kWinText = 0xf8f8f8, kCursor = 0xf8d848;
}  // namespace

// Development builds only: test save states, reachable from the title screen so the
// opening never has to be replayed. Slots are files next to the save (test1..3.st).
void BottomUI::drawStateButtons(Canvas& c, int y, bool withSave) {
  for (int s = 1; s <= 3; s++) {
    bool has = stateSlots_ & (1 << s);
    int x = 6 + (s - 1) * 136, w = 130;
    if (withSave) {
      c.panel(x, y, 62, 30, col::panel, col::accent);
      std::string a = fmt("Save %d", s);
      c.text(x + (62 - c.textWidth(a)) / 2, y + 7, a, col::accent);
      hit(x, y, 62, 30, HStateSave, s);
      x += 68; w = 62;
    }
    c.panel(x, y, w, 30, has ? col::panelHi : col::panel, has ? col::ok : col::dim);
    std::string l = withSave ? fmt("Load %d", s) : fmt("Load test %d", s);
    c.text(x + (w - c.textWidth(l)) / 2, y + 7, l, has ? col::ok : col::dim);
    if (has) hit(x, y, w, 30, HStateLoad, s);
  }
}

void BottomUI::drawAmbient(Canvas& c) {
  c.clear(ambient_);
  if (debugTools_ && credits_) drawStateButtons(c, 8, false);
  if (!credits_) return;
  int lum = (int)((ambient_ >> 16) & 0xff) * 3 + (int)((ambient_ >> 8) & 0xff) * 6 + (int)(ambient_ & 0xff);
  uint32_t fg = lum < 1280 ? 0x9a98b0 : 0x3a3850;
  const int footerTop = c.h() - 50;
  if (resume_) {   // the app was closed mid-game: offer to pick up right there
    // in the pop-ups' style (see drawToast): accent edge and bar, heading top left, a tap
    // hint top right, the text under it
    const uint32_t acc = 0xf8cf4a;
    int w = std::min(c.w() - 16, 460), x = (c.w() - w) / 2, h = 26 + 13 + 6;
    int y = std::max(12, (footerTop - h) / 2);
    c.panel(x, y, w, h, 0x15122a, acc);
    c.fill(x + 3, y + 3, 4, h - 6, acc);
    c.text(x + 12, y + 4, "Continue where you left off", acc);
    std::string tap = "Tap to resume";
    c.text(x + w - 10 - c.textWidth(tap), y + 4, tap, col::dim);
    c.text(x + 12, y + 20, "Back to the moment you closed the game.", col::text);
    hit(x, y, w, h, HStateLoad, kResumeSlot);
  }
  if (!resume_) {
    int iw = std::min(c.w() - 32, 300);
    int iy = std::max(16, (footerTop - 34) / 2);
    drawImport(c, (c.w() - iw) / 2, iy, iw, fg);   // a save from another playthrough
  }
  std::string a = "Made with Claude", b = "Prompted by dylosama";
  c.text((c.w() - c.textWidth(a)) / 2, c.h() - 44, a, fg);
  c.text((c.w() - c.textWidth(b)) / 2, c.h() - 28, b, fg);
}

// The button that brings in a save from another playthrough (title screen and Settings),
// with a second tap to confirm, since it sets the current save aside.
void BottomUI::drawImport(Canvas& c, int x, int y, int w, uint32_t textCol) {
  bool armed = now_ < importArmUntil_;
  int h = 34;
  c.panel(x, y, w, h, armed ? kWinHi : kWin, armed ? kCursor : kWinBorder);
  std::string t = armed ? "Replace your save? Tap again" : "Import a save file";
  c.text(x + (w - c.textWidth(t)) / 2, y + (h - 13) / 2, t, armed ? kCursor : kWinText);
  hit(x, y, w, h, HImport, 0);
  if (now_ < importMsgUntil_) c.textWrap(x, y + h + 8, w, importMsg_, textCol);
}

// Pictures for a launcher such as Cocoon, made from the player's own game.
void BottomUI::drawLauncherArt(Canvas& c, int y) {
  c.fill(12, y - 6, c.w() - 24, 1, col::dim);
  c.text(12, y, "Launcher art", col::accent);
  int s = artState_.load();
  std::string msg = s == 1 ? "Making a logo, a town scene and a jingle (the title theme) from your game..."
                  : s == 3 ? "Could not make them. Tap to try again."
                  : s == 0 ? "A logo, a town scene and a jingle (the title theme) from your game, made once it has run a little."
                  : s == 4 ? "Not made. A logo, town scene and jingle from your game for launchers, kept inside the app (about 9 MB)."
                           : "Ready. In Cocoon: hold the app, Y, Edit app artwork, Upload, then Earthbound DS in the picker's menu.";
  c.textWrap(12, y + 16, c.w() - 24, msg, col::dim);
  int bx = 60, bw = c.w() - 120, by = y + 50, bh = 28;
  bool busy = s == 1;
  c.panel(bx, by, bw, bh, kWin, kWinBorder);
  if (busy) {
    int p = std::max(0, std::min(100, artPct_.load()));
    c.fill(bx + 3, by + 3, (bw - 6) * p / 100, bh - 6, kWinHi);
  }
  std::string t = busy ? fmt("Making them... %d%%", std::max(0, std::min(100, artPct_.load())))
                : s == 0 || s == 4 ? "Make them now" : "Make them again";
  c.text(bx + (bw - c.textWidth(t)) / 2, by + (bh - 13) / 2, t, kWinText);
  if (!busy) hit(bx, by, bw, bh, HArt, 0);
}

void BottomUI::drawKeyboard(Canvas& c, uint64_t frame) {
  // the same checkerboard the game uses behind its naming screen
  for (int y = 0; y < c.h(); y += 16)
    for (int x = 0; x < c.w(); x += 16) c.fill(x, y, 16, 16, ((x + y) / 16) & 1 ? kbBgB_ : kbBgA_);

  // header: who is being named, and the name so far
  static const char* who[7] = {"Name him.", "Name your friend.", "Name your friend.", "Name your friend.",
                               "Name your dog.", "Favorite food:", "Favorite thing:"};
  static const int maxLen[7] = {5, 5, 5, 5, 6, 6, 6};
  static const int group[5] = {1, 2, 3, 4, 40};   // overworld sprite groups (40 = King)
  int p = entry_.prompt;
  if (entry_.waiting) {
    c.panel(4, 4, c.w() - 8, 76, kWin, kWinBorder);
    std::string m = "Read the screen above, then continue.";
    c.text((c.w() - c.textWidth(m)) / 2, 34, m, kWinText);
    if ((frame / 20) & 1)   // the game's "more text" arrow
      for (int i = 0; i < 5; i++) c.fill(c.w() / 2 - 4 + i, 56 + i, 9 - 2 * i, 1, kCursor);
    // Between name prompts (and on "Are you sure?") the game waits for A or B.
    struct Btn { const char* label; const char* sub; int x, y, w, h; } btns[2] = {
        {"Continue", "A", 40, 130, c.w() - 80, 90},
        {"Back", "B", 40, 236, c.w() - 80, 56}};
    for (int i = 0; i < 2; i++) {
      const Btn& b = btns[i];
      bool pressed = pressedKey_ == 1000 + i && pressedTimer_ > 0;
      c.panel(b.x, b.y, b.w, b.h, pressed ? kWinBorder : kWin, i == 0 ? kCursor : kWinBorder);
      uint32_t fg = pressed ? kWin : kWinText;
      int sc = i == 0 ? 2 : 1;
      c.text(b.x + (b.w - c.textWidth(b.label, sc)) / 2, b.y + (b.h - 16 * sc) / 2, b.label, fg, sc);
      c.text(b.x + b.w - 22, b.y + 4, b.sub, i == 0 ? kCursor : 0x8888a0);
      hit(b.x, b.y, b.w, b.h, HButton, i);
    }
    if (pressedTimer_ > 0) pressedTimer_--;
    return;
  }
  c.panel(4, 4, c.w() - 8, 76, kWin, kWinBorder);
  int tx = 14;
  if (p >= 0 && p < 5) {   // walking sprite from the ROM
    int step = (int)((frame / 14) & 1);
    const Image& sp = g_.sprite(group[p], 2, step);
    c.blit(sp, 14 + (32 - sp.w * 2) / 2, 10 + (56 - sp.h * 2) / 2 + 4, 2);
    tx = 56;
  }
  if (p != -3) c.text(tx, 9, p >= 0 && p < 7 ? who[p] : "Please tell me your name.", kWinText);   // -3: still opening
  int nx = tx, ny = 30, lim = p >= 0 && p < 7 ? maxLen[p] : 0;
  for (uint8_t ch : entry_.name) nx = c.text(nx, ny, glyph(ch), kWinText, 2);
  bool blink = (frame / 20) & 1;
  std::string canon = entry_.name.empty() && p >= 0 && p < 7 ? g_.defaultName(p) : std::string();
  if (!canon.empty()) {   // the canon name, kept if the player just presses OK
    int gx = c.text(nx, ny, canon, 0x6a6a90, 2);
    c.text(gx + 12, ny + 12, "OK keeps this name", 0x8888a0);
    if (blink) c.fill(nx - 3, ny + 4, 2, 24, kCursor);
  } else
  for (int i = (int)entry_.name.size(); i < lim; i++) {   // the game's dot placeholders
    c.fill(nx + 4, ny + 20, 6, 6, i == (int)entry_.name.size() && blink ? kCursor : 0x8888a0);
    nx += 16;
  }
  if (!lim && blink) c.fill(nx + 2, ny + 4, 3, 24, kCursor);

  // keys
  const auto& ks = keys();
  for (size_t i = 0; i < ks.size(); i++) {
    const KeyDef& k = ks[i];
    bool atCursor = k.kind == KCase ? (entry_.curY == 4 && (entry_.curX == 0 || entry_.curX == 7))
                                    : (entry_.curX == k.gx && entry_.curY == k.gy);
    bool pressed = (int)i == pressedKey_ && pressedTimer_ > 0;
    uint32_t bg = pressed ? kWinBorder : atCursor ? kWinHi : kWin;
    uint32_t fg = pressed ? kWin : kWinText;
    c.panel(k.x, k.y, k.w, k.h, bg, atCursor ? kCursor : kWinBorder);
    std::string label;
    int scale = 1;
    switch (k.kind) {
      case KChar: label = glyph(shown(k.code, entry_.small)); scale = 2; break;
      case KCase: label = entry_.small ? "ABC  CAPITAL" : "abc  small"; break;
      case KDontCare: label = "Don't Care"; break;
      case KBack: label = "Backspace"; break;
      case KOk: label = "OK"; break;
    }
    int lw = c.textWidth(label, scale);
    int ly = k.y + (k.h - 16 * scale) / 2 + (scale == 2 ? 1 : 0);
    c.text(k.x + (k.w - lw) / 2, ly, label, fg, scale);
    if (k.kind == KChar && k.code == 0x50) c.fill(k.x + 8, k.y + k.h - 9, k.w - 16, 2, fg);   // space bar mark
    hit(k.x, k.y, k.w, k.h, HKey, (int)i);
  }
  if (pressedTimer_ > 0) pressedTimer_--;
}

void BottomUI::draw(Canvas& c, uint64_t frame) {
  // Leaving a battle the game fades back in from black: the screen after it comes up with it.
  if (screen_ == Screen::Battle) afterBattle_ = topBright_ < 15 || battle_.won;
  else if (topBright_ >= 15) afterBattle_ = false;
  // The first time the companion is up: three cards on what this screen offers (once ever).
  if (screen_ == Screen::Companion && !settings_.tourDone && topBright_ >= 15) {
    settings_.tourDone = true; settingsChanged_ = true;
    toasts_.push_back({"Welcome to the lower screen", "Your companion on this adventure. Tap the tabs to look around.", 0x40f2ff, 420, false});
    toasts_.push_back({"Missions, without spoilers", "Adventure lists only what the game has asked of you so far.", 0x40f2ff, 420, false});
    toasts_.push_back({"A map that fills in", "Map draws towns, and the inside of buildings, as you explore.", 0x40f2ff, 420, false});
  }
  if (screen_ == Screen::Menu && popupMenu()) {   // a short choice: over the tabs, which stay in view
    screen_ = Screen::Companion;
    drawScreen(c, frame);
    screen_ = Screen::Menu;
    hits_.clear();   // the tabs under it do not take taps
    drawChoicePopup(c, frame);
    return;
  }
  drawScreen(c, frame);
  if (afterBattle_ && screen_ != Screen::Battle && topBright_ < 15) c.blendAll(0, 256 - topBright_ * 256 / 15);
}

void BottomUI::drawScreen(Canvas& c, uint64_t frame) {
  hits_.clear();
  now_ = frame;
  if (screen_ != Screen::Defeated) defeatT_ = 0;
  if (screen_ != Screen::Battle) { introArmed_ = true; introT_ = -1; defeats_.clear(); foeSeen_.clear(); }   // the next battle opens with the intro
  c.setFont(&g_.font());
  c.resetClip();
  if (screen_ == Screen::Ambient) { drawAmbient(c); return; }
  if (screen_ == Screen::Keyboard) { drawKeyboard(c, frame); return; }
  if (screen_ == Screen::Battle) {
    drawBattle(c, frame);
    drawBattleIntro(c, frame);
    if (topBright_ < 15) c.blendAll(0, 256 - topBright_ * 256 / 15);   // fading in or out with the game (the victory screen too)
    return;
  }
  if (screen_ == Screen::Menu) { drawMenuScreen(c, frame); return; }
  if (screen_ == Screen::PowerOff) { drawPowerOff(c); return; }
  if (screen_ == Screen::Defeated) { drawDefeated(c, frame); return; }
  // checkerboard backdrop
  c.checker(col::bg, col::bg2, 12);

  static const char* names[TabCount] = {"Party", "Goods", "Map", "Adventure", "Stats", "Settings"};
  for (int i = 0; i < TabCount; i++) {
    int x0 = i * c.w() / TabCount, x1 = (i + 1) * c.w() / TabCount;   // spread over the full width
    int x = x0 + 1, w = x1 - x0 - 2;
    bool sel = i == tab_;
    // Adventure pulses while it holds a mission the player has not looked at yet.
    bool badge = i == TabAdventure && !sel && anyUnseen();
    bool pulse = badge && ((frame / 20) & 1);
    c.panel(x, 1, w, kTabH, sel ? col::panelHi : pulse ? 0x4a3a20 : col::panel,
            sel || badge ? col::accent : col::dim);
    int lw = c.textWidth(names[i]);
    c.text(x + (w - lw) / 2, 1 + (kTabH - 13) / 2, names[i], sel || badge ? col::accent : col::text);
    if (badge) { c.fill(x + w - 7, 3, 5, 5, col::mainC); c.fill(x + w - 6, 2, 3, 7, col::mainC); }
    hit(x, 0, w, kTabH + 2, HTab, i);
  }
  if (tab_ != TabAdventure) { visitFresh_.clear(); tickedHere_.clear(); }
  if (tab_ == TabParty) drawParty(c, frame);
  else if (tab_ == TabGoods) drawGoods(c, frame);
  else if (tab_ == TabMap) drawMap(c, frame);
  else if (tab_ == TabAdventure) drawAdventure(c);
  else if (tab_ == TabStats) drawStats(c);
  else drawSettings(c);
  c.resetClip();
  drawToast(c, frame);
  // Tabs along the lower edge: the strip (a margin row and the tabs) moves from the top to
  // the bottom, everything else up by as much, and the tap areas with them.
  if (settings_.tabsBottom) {
    const int strip = 1 + kTabH;
    c.rotateRowsUp(strip);
    for (Hit& h : hits_) h.y += h.kind == HTab ? c.h() - strip : -strip;
  }
}

// Overworld sprite group for a hero as the game currently draws them: Ness wears his
// pajamas (group 6) while event flag 533 is set, on the first night before he dresses.
int BottomUI::heroSprite(int id) const {
  if (id == 1 && g_.eventFlag(533)) return 6;
  return id;
}

bool BottomUI::anyUnseen() const {
  for (auto& id : t_.unlocked) if (!t_.seen.count(id)) return true;
  return false;
}

void BottomUI::notify(const std::vector<GuideEvent>& ev) {
  if (ev.empty() || !settings_.popups) return;
  // What is worth a pop-up. Finishing a mission's last step also completes the mission and
  // opens the next one, so one moment can bring several of these.
  std::vector<Toast> out;
  auto named = [](const Objective* o) { return o->title.empty() ? o->text : o->title + ": " + o->text; };
  for (auto& e : ev) {
    if (e.obj->step()) {
      // a step opening: news only when its mission was already running (the first step comes
      // with the mission's own pop-up; finished steps are announced by the next one, or by
      // the mission completing)
      if (e.kind != GuideEvent::Unlocked) continue;
      bool parentNew = false, parentDone = false;
      for (auto& f : ev) {
        parentNew = parentNew || (f.kind == GuideEvent::Unlocked && f.obj->id == e.obj->parent);
        parentDone = parentDone || (f.kind != GuideEvent::Unlocked && f.obj->id == e.obj->parent);
      }
      if (!parentNew && !parentDone) out.push_back({"Mission progress", "Next: " + e.obj->text, col::mainC, 420});
      continue;
    }
    if (e.kind == GuideEvent::Unlocked)
      out.push_back({e.obj->side ? "New side mission!" : "New main mission!", named(e.obj),
                     e.obj->side ? col::sideC : col::mainC, 480});
    else
      out.push_back({e.obj->side ? "Side mission complete!" : "Mission complete!", named(e.obj), col::ok, 480});
  }
  // A save loaded mid-story settles many missions at once: one summary, not a flood.
  if (out.size() > 4) {
    toasts_.push_back({"Adventure updated", "Your missions have caught up with your story.", col::accent, 420});
    return;
  }
  // completions first, then what opens next
  std::stable_sort(out.begin(), out.end(), [](const Toast& x, const Toast& y) {
    return (x.colour == col::ok) > (y.colour == col::ok);
  });
  for (auto& t : out) toasts_.push_back(t);
  if (toasts_.size() > 6) toasts_.erase(toasts_.begin(), toasts_.end() - 6);
}
void BottomUI::drawToast(Canvas& c, uint64_t frame) {
  (void)frame;
  // On the Adventure tab the list itself shows what changed (NEW tags): no mission pop-ups
  // there (enemy and item ones still come).
  if (tab_ == TabAdventure)
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) { return !t.enemy && !t.item; }), toasts_.end());
  if (toasts_.empty()) { toastHold_ = 0; return; }
  // Just after a tap: the player is looking at what they opened, so the next one waits.
  if (toastHold_ > 0) { toastHold_--; return; }
  Toast& t = toasts_.front();
  int shown = std::min(14, toasts_.front().timer);   // slide out over the last frames
  int y = (settings_.tabsBottom ? 1 + kTabH + 4 : 30) - (14 - shown) * 5;   // just under the tabs, or the top edge
  int w = c.w() - 16, x = 8;
  int lines = c.textWrap(x + 12, 0, w - 24, t.body, 0, false);
  lines = std::min(lines, 3);
  int h = 26 + lines * 13 + 6;
  c.panel(x, y, w, h, 0x15122a, t.colour);
  c.fill(x + 3, y + 3, 4, h - 6, t.colour);
  c.text(x + 12, y + 4, t.head, t.colour);
  std::string tap = "Tap to view";
  if ((t.mission || t.enemy || t.item) && t.head.find("complete!") == std::string::npos) c.text(x + w - 10 - c.textWidth(tap), y + 4, tap, col::dim);
  c.setClip(x, y, x + w, y + h - 3);
  int bx = x + 12;
  if (t.item) { c.blit(itemIcon(g_, t.item), bx, y + 18); bx += 22; }   // its icon
  c.textWrap(bx, y + 20, w - 24 - (bx - x - 12), t.body, col::text);
  c.resetClip();
  if (t.mission || t.enemy || t.item) hit(x, y, w, h, HToast, 0);
  if (--t.timer <= 0) toasts_.erase(toasts_.begin());
}

// ---------------------------------------------------------------------------------
// Battle: who you are fighting, the party's rolling meters, and the command menu as
// big touch buttons. A tapped command is handed to the engine, which steers the game's
// own cursor there and confirms, so the game runs the battle exactly as usual.

static void arrow(Canvas& c, int cx, int cy, int dir, uint32_t col) {   // 0 left 1 up 2 down 3 right
  for (int i = 0; i < 9; i++) {
    int len = 2 * i + 1;
    if (dir == 0) c.fill(cx - 4 + i, cy - i, 1, len, col);
    if (dir == 3) c.fill(cx + 4 - i, cy - i, 1, len, col);
    if (dir == 1) c.fill(cx - i, cy - 4 + i, len, 1, col);
    if (dir == 2) c.fill(cx - i, cy + 4 - i, len, 1, col);
  }
}

// The game's window look (its HP/PP box): black edge, olive frame with a white line in it.
static void gameFrame(Canvas& c, int x, int y, int w, int h, bool thin) {
  const uint32_t blk = 0x101010, olive = 0x9ca584, white = 0xf7f7f7;
  int r[5] = {1, 2, 2, 2, 1};
  if (thin) r[1] = r[2] = r[3] = 1;
  uint32_t col[5] = {blk, olive, white, olive, blk};
  const int R = thin ? 5 : 7;   // round corners, each ring inside rounder by less
  c.roundFill(x, y, w, h, R, blk);
  for (int k = 1, i = r[0]; k < 5; i += r[k], k++) c.roundFill(x + i, y + i, w - 2 * i, h - 2 * i, R - i, col[k]);
}

// The lavender checker inside the game's HP/PP box.
static void checker(Canvas& c, int x, int y, int w, int h, uint32_t a = 0x9494ef, uint32_t b = 0x9484ad) {
  c.fill(x, y, w, h, a);
  for (int yy = 0; yy < h; yy += 6)
    for (int xx = ((yy / 6) & 1) * 6; xx < w; xx += 12)
      c.fill(x + xx, y + yy, std::min(6, w - xx), std::min(6, h - yy), b);
}

// A colour scaled towards black (k = 0..1).
static uint32_t shade(uint32_t c, double k) {
  auto ch = [&](int s) { return (uint32_t)std::min(255.0, ((c >> s) & 255) * k) << s; };
  return ch(16) | ch(8) | ch(0);
}

// Text with a dark outline, as the game writes on the checker.
static int outlined2(Canvas& c, int x, int y, const std::string& s, uint32_t col, int scale = 1) {
  for (int d = 0; d < 4; d++) c.text(x + (d == 0) - (d == 1), y + (d == 2) - (d == 3), s, 0x101010, scale);
  return c.text(x, y, s, col, scale);
}

static void outlined(Canvas& c, int x, int y, const std::string& s, uint32_t col, int scale = 1) {
  for (int d = 0; d < 4; d++) c.text(x + (d == 0) - (d == 1), y + (d == 2) - (d == 3), s, 0x101010, scale);
  c.text(x, y, s, col, scale);
}

// The name at the top of a battle box: large if it fits, else small, else over two lines,
// keeping every lit pixel (and its outline) off the HP meter and the other labels; a letter
// that hangs below the line, like the g in Runaway Dog, counts. A name that fits no way is
// cut off short of what it would touch.
void BottomUI::fitName(Canvas& c, int x, int maxW, const std::string& s, uint32_t col, std::initializer_list<Area> avoid) {
  auto clear = [&](int y, const std::string& t, int sc) {
    if (c.textWidth(t, sc) - sc > maxW) return false;
    for (const Area& a : avoid) if (c.textTouches(x, y, t, sc, a.x0, a.y0, a.x1, a.y1)) return false;
    return true;
  };
  for (int y : {16, 14})
    if (clear(y, s, 2)) { outlined(c, x, y, s, col, 2); lastNameFit = "large"; return; }
  if (clear(20, s, 1)) { outlined(c, x, 20, s, col); lastNameFit = "small"; return; }
  size_t cut = s.rfind(' ', s.size() / 2 + 4);
  if (cut == std::string::npos) cut = s.size() / 2;
  std::string a = s.substr(0, cut), b = s.substr(cut + (cut < s.size() && s[cut] == ' '));
  for (int y : {14, 13, 12})
    if (clear(y, a, 1) && clear(y + 13, b, 1)) { outlined(c, x, y, a, col); outlined(c, x, y + 13, b, col); lastNameFit = "two lines"; return; }
  int right = x + maxW;   // last resort: one small line, cut before the first thing it would touch
  for (const Area& ar : avoid) if (c.textTouches(x, 20, s, 1, ar.x0, ar.y0, ar.x1, ar.y1)) right = std::min(right, ar.x0 - 1);
  c.setClip(x - 1, 0, right, c.h());
  outlined(c, x, 20, s, col);
  c.resetClip();
  nameCuts_++;
  lastNameFit = "cut";
}


// ---- Battle conditions: small pixel icons ----
// 9x9 pictures: '#' the icon's colour, 'w' white, 'k' dark, '.' clear; drawn with a dark edge.
namespace {
struct StatusIcon { const char* rows[9]; uint32_t col; };
const StatusIcon kIcPoison = {{"....#....", "...###...", "...###...", "..#####..", "..#####..", ".###w###.", ".##w####.", "..#####..", "...###..."}, 0x78d058};
const StatusIcon kIcTear = {{"....#....", "...###...", "...###...", "..#####..", "..#####..", ".###w###.", ".##w####.", "..#####..", "...###..."}, 0x58a8f0};
const StatusIcon kIcBolt = {{".....###.", "....###..", "...###...", "..######.", ".....##..", "....##...", "...##....", "..##.....", ".#......."}, 0xf8d848};
const StatusIcon kIcSleep = {{".........", "....#####", ".......#.", "......#..", ".#####...", "....#####", "...#.....", "..#......", ".#####..."}, 0x98c8ff};
const StatusIcon kIcNausea = {{"..#####..", ".#.....#.", "#..###..#", "#.#...#.#", "#.#.#.#.#", "#.#..#..#", "#..#....#", ".#..###..", "..#......"}, 0xb8d860};
const StatusIcon kIcSun = {{"#...#...#", ".#.....#.", "...###...", "..#####..", "#.#####.#", "..#####..", "...###...", ".#.....#.", "#...#...#"}, 0xf89838};
const StatusIcon kIcCold = {{"....#....", ".#..#..#.", "..#.#.#..", "...###...", "#########", "...###...", "..#.#.#..", ".#..#..#.", "....#...."}, 0xb0e8ff};
const StatusIcon kIcDiamond = {{".........", "..#####..", ".#w###w#.", "#########", ".#######.", "..#####..", "...###...", "....#....", "........."}, 0x68e0e8};
const StatusIcon kIcMushroom = {{"...###...", ".##w###w.", "#########", "#w#####w#", ".#######.", "...www...", "...www...", "...www...", "..wwwww.."}, 0xe04848};
const StatusIcon kIcGhost = {{"...###...", "..#####..", ".##k#k##.", ".#######.", ".#######.", ".#######.", ".#######.", ".#.#.#.#.", "........."}, 0xb088f0};
const StatusIcon kIcLock = {{"...###...", "..#...#..", "..#...#..", ".#######.", ".###k###.", ".###k###.", ".#######.", ".#######.", "........."}, 0xb8b8c8};
const StatusIcon kIcStone = {{".........", ".#######.", ".##k####.", ".###k###.", ".####k##.", ".###k###.", ".##k####.", ".#######.", "........."}, 0x9898a0};
const StatusIcon kIcStrange = {{"..####...", ".#....#..", "......#..", ".....#...", "....#....", "....#....", ".........", "....#....", "....#...."}, 0xf878c8};
const StatusIcon kIcNoPsi = {{"#...#...#", "#...#...#", "#...#...#", ".#..#..#.", "..#####..", "....#....", "....#....", "...###...", "........."}, 0xb088f0};
const StatusIcon kIcHome = {{"....#....", "...###...", "..#####..", ".#######.", "#########", ".##...##.", ".##.w.##.", ".##.w.##.", ".#######."}, 0xe0a060};
const StatusIcon kIcShield = {{"#########", "#########", "#########", "#########", ".#######.", ".#######.", "..#####..", "...###...", "....#...."}, 0x5890f0};
const StatusIcon kIcPowerShield = {{"#########", "#w#####w#", "##w###w##", "###w#w###", ".###w###.", ".#######.", "..#####..", "...###...", "....#...."}, 0x5890f0};
const StatusIcon kIcGuard = {{"#########", "#.......#", "#.......#", "#.......#", ".#.....#.", ".#.....#.", "..#...#..", "...#.#...", "....#...."}, 0xd0d0d0};
const StatusIcon kIcUp = {{"....#....", "...###...", "..#####..", ".#######.", "...###...", "...###...", "...###...", "...###...", "........."}, 0x70e070};
const StatusIcon kIcDown = {{".........", "...###...", "...###...", "...###...", "...###...", ".#######.", "..#####..", "...###...", "....#...."}, 0xff6a5a};

struct Badge { const StatusIcon* ic; uint32_t col; std::string word; };

// What a fighter is under, most serious first.
std::vector<Badge> badgesOf(const BattlerStatus& s) {
  std::vector<Badge> b;
  auto add = [&](const StatusIcon& ic, const std::string& w, uint32_t col = 0) { b.push_back({&ic, col ? col : ic.col, w}); };
  switch (s.aff[0]) {   // 1 (knocked out) shows on the picture itself
    case 2: add(kIcDiamond, "Diamond"); break;
    case 3: add(kIcBolt, "Numb"); break;
    case 4: add(kIcNausea, "Nausea"); break;
    case 5: add(kIcPoison, "Poison"); break;
    case 6: add(kIcSun, "Sunstroke"); break;
    case 7: add(kIcCold, "Cold"); break;
  }
  if (s.aff[1] == 1) add(kIcMushroom, "Mushroom");
  else if (s.aff[1] == 2) add(kIcGhost, "Possessed");
  switch (s.aff[2]) {
    case 1: add(kIcSleep, "Asleep"); break;
    case 2: add(kIcTear, "Crying"); break;
    case 3: add(kIcLock, "Can't move"); break;
    case 4: add(kIcStone, "Solid"); break;
  }
  if (s.aff[3]) add(kIcStrange, "Strange");
  if (s.aff[4]) add(kIcNoPsi, "No PSI");
  if (s.aff[5]) add(kIcHome, "Homesick");
  if (s.aff[6] >= 1 && s.aff[6] <= 4) {   // 1/2 against PSI, 3/4 against attacks; 1/3 bounce it back
    bool psi = s.aff[6] <= 2, power = s.aff[6] == 1 || s.aff[6] == 3;
    std::string w = std::string(psi ? "PSI shield" : "Shield");
    if (s.shieldHits > 0) w += fmt(" %d", s.shieldHits);
    add(power ? kIcPowerShield : kIcShield, w, psi ? 0xb088f0 : 0x5890f0);
  }
  if (s.guarding) add(kIcGuard, "Guard");
  static const char* sn[5] = {"Off", "Def", "Spd", "Guts", "Luck"};
  for (int k = 0; k < 5; k++)
    if (s.stat[k]) add(s.stat[k] > 0 ? kIcUp : kIcDown, sn[k]);
  return b;
}

void drawIcon(Canvas& c, int x, int y, const Badge& b) {
  auto at = [&](int i, int j) { return i >= 0 && i < 9 && j >= 0 && j < 9 && b.ic->rows[i][j] != '.'; };
  for (int i = -1; i <= 9; i++)   // the dark edge
    for (int j = -1; j <= 9; j++)
      if (!at(i, j) && (at(i - 1, j) || at(i + 1, j) || at(i, j - 1) || at(i, j + 1))) c.fill(x + j, y + i, 1, 1, 0x101010);
  for (int i = 0; i < 9; i++)
    for (int j = 0; j < 9; j++) {
      char ch = b.ic->rows[i][j];
      if (ch != '.') c.fill(x + j, y + i, 1, 1, ch == 'w' ? 0xf8f8f8 : ch == 'k' ? 0x202028 : b.col);
    }
}
}  // namespace

// A row of condition icons from x, y within maxW pixels; with words, each icon has its word
// while they all fit. Returns the width used (0: nothing to show).
int BottomUI::drawStatus(Canvas& c, int x, int y, int maxW, const BattlerStatus& s, bool words) {
  std::vector<Badge> b = badgesOf(s);
  if (b.empty()) return 0;
  int need = 0;
  for (const auto& e : b) need += 12 + c.textWidth(e.word) + 6;
  bool w = words && need <= maxW;
  int cx = x;
  for (size_t i = 0; i < b.size(); i++) {
    int iw = w ? 12 + c.textWidth(b[i].word) + 6 : 11;
    int left = (int)b.size() - (int)i - 1;
    if (cx + iw > x + maxW || (left > 0 && cx + iw + 14 > x + maxW && !w)) {   // no room: "+n"
      std::string more = fmt("+%d", (int)b.size() - (int)i);
      if (cx + 1 + c.textWidth(more) <= x + maxW + 2) outlined(c, cx + 1, y - 1, more, 0xf7f7f7);   // (never over what comes after)
      break;
    }
    drawIcon(c, cx + 1, y + 1, b[i]);
    if (w) outlined(c, cx + 13, y - 1, b[i].word, b[i].col);
    cx += iw;
  }
  return cx - x;
}
// Rolling-number cells like the game's HP/PP meter: white cells, blank before the first
// digit, and the digits scroll like an odometer as the value rolls (v carries the
// fraction the game keeps). unknown shows "?" cells. Returns the width; draw = false
// only measures.
static int roller(Canvas& c, int x, int y, double v, uint32_t col, bool draw, int digits = 3,
                  bool small = false, bool unknown = false, bool zeros = false) {
  const int cw = small ? 10 : 17, ch = small ? 15 : 24, sc = small ? 1 : 2, wTot = digits * cw + 2;
  if (!draw) return wTot;
  int top = std::pow(10, digits) - 1;
  v = std::max(0.0, std::min((double)top, v));
  int base = (int)std::floor(v);
  double f = v - base;
  c.fill(x, y, wTot, ch + 2, 0x101010);
  int inner = ch, pw10 = 1;
  for (int i = 0; i < digits; i++) {
    int p = digits - 1 - i;
    pw10 = 1; for (int k = 0; k < p; k++) pw10 *= 10;
    int cx = x + 1 + i * cw;
    c.fill(cx, y + 1, cw - 1, ch, 0xf7f7f7);
    c.fill(cx, y + ch - 2, cw - 1, 3, 0x9ca584);
    auto glyph = [&](int d, int dy) {
      std::string s(1, (char)('0' + d));
      c.text(cx + (cw - 1 - c.textWidth(s, sc)) / 2, y + (small ? 2 : 2) + dy, s, col, sc);
    };
    c.setClip(cx, y + 1, cx + cw - 1, y + 1 + ch);
    if (unknown) { std::string q = "?"; c.text(cx + (cw - 1 - c.textWidth(q, sc)) / 2, y + 2, q, col, sc); }
    else {
      // this digit turns while every digit below it is 9 and the meter is between values
      double t = (p == 0 || base % pw10 == pw10 - 1) ? f : 0;
      int off = (int)std::lround(t * inner);
      int d = (base / pw10) % 10, n = ((base + 1) / pw10) % 10;
      if (zeros || base / pw10 > 0 || p == 0) glyph(d, -off);
      if (off > 0 && (zeros || (base + 1) / pw10 > 0 || p == 0)) glyph(n, inner - off);
    }
    c.resetClip();
  }
  return wTot;
}
// The game moves its meters a step every few frames and scrolls the digits in between;
// follow it at that pace so ours scroll smoothly too.
double BottomUI::rolled(int key, double v) {
  auto it = rollShown_.find(key);
  if (it == rollShown_.end() || std::fabs(v - it->second) > 60) return rollShown_[key] = v;
  double diff = v - it->second, step = std::max(0.3, std::fabs(diff) / 4);
  it->second += diff > 0 ? std::min(diff, step) : std::max(diff, -step);
  return it->second;
}

// The swirl into battle, in the spirit of the game's own: covers the screen, and opens out
// from the centre as reveal goes from 0 to 1.
void BottomUI::drawSwirl(Canvas& c, double reveal) {
  double cx = c.w() / 2.0, cy = c.h() / 2.0, maxR = std::hypot(cx, cy);
  static const uint32_t pal[3] = {0x1c1040, 0x6a2c9a, 0xe0a0f0};
  double t = swirlT_ * 0.09;
  for (int y = 0; y < c.h(); y += 6)
    for (int x = 0; x < c.w(); x += 6) {
      double dx = x + 3 - cx, dy = y + 3 - cy, r = std::hypot(dx, dy);
      if (r < (reveal * 1.6 - 0.25) * maxR) continue;   // the battle screen shows through
      double a = std::atan2(dy, dx) / (2 * 3.14159265);
      double band = a * 4 + r / 46.0 - t;
      band -= std::floor(band);
      c.fill(x, y, 6, 6, pal[(int)(band * 3) % 3]);
    }
  swirlT_++;
}

// After a won battle: each member's box with the experience the battle brought, a level
// gained and the stats that went up. It fills in as the game hands them out.
void BottomUI::drawVictory(Canvas& c, uint64_t frame) {
  const BattleView& b = battle_;
  c.checker(0x0e0b1c, 0x161130, 12);
  // A tap anywhere here is the A button: it moves the game's messages on (the exp, the level
  // up, the stats) and leaves the battle, as A does. The boxes light up for a moment.
  hit(0, 0, c.w(), c.h(), HPad, 8);
  const bool tapped = pressedTimer_ > 0 && pressedKey_ == 3000 + 8;
  if (pressedTimer_ > 0) pressedTimer_--;
  // the game's own YOU WON! (its blue letters, as it types them), else the same words in its blue
  int bob = (int)((frame / 20) % 2);
  if (winImg_.w && winImg_.h) {
    const int s = 2, x0 = (c.w() - std::max(winW_, 72) * s) / 2, y0 = 4 - bob;   // centred on the whole banner as it types
    for (int dy = -2; dy <= 2; dy++)   // a dark edge, as the game's black backing
      for (int dx = -2; dx <= 2; dx++)
        if (dx || dy)
          for (int j = 0; j < winImg_.h; j++)
            for (int i = 0; i < winImg_.w; i++)
              if (winImg_.px[(size_t)j * winImg_.w + i]) c.fill(x0 + dx + i * s, y0 + dy + j * s, s, s, 0x101010);
    c.blit(winImg_, x0, y0, s);
  } else {
    std::string title = "YOU WON!";
    outlined(c, (c.w() - c.textWidth(title, 3)) / 2, 8 - bob, title, 0x7050f8, 3);
  }
  // what the enemies left behind
  if (b.drop > 0 && g_.itemIsReal(b.drop)) {
    std::string what = "Got " + g_.itemName(b.drop);
    int w = 18 + c.textWidth(what), x = (c.w() - w) / 2;
    c.blit(itemIcon(g_, b.drop), x, 34);
    outlined(c, x + 18, 34, what, 0x9ef09e);
  }

  int members[4], m = 0;
  for (int s = 0; s < kMaxParty && m < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[m++] = id;
  }
  if (!m) return;
  // the boxes of a four-member party; fewer members keep that size, centred
  const int top = 50, gap = 6, cols = 2;
  int bw = (c.w() - 8 - gap) / 2, bh = (c.h() - top - 4 - gap) / 2;
  int rows = (m + 1) / 2;
  int y0 = top + (c.h() - top - 4 - (rows * bh + (rows - 1) * gap)) / 2;
  const int s = 1;
  for (int i = 0; i < m; i++) {
    int id = members[i];
    int inRow = (i / cols == rows - 1 && m % 2) ? 1 : 2;   // a lone box in the last row sits in the middle
    int x = inRow == 1 ? (c.w() - bw) / 2 : 4 + (i % cols) * (bw + gap), y = y0 + (i / cols) * (bh + gap);
    CharInfo now = g_.character(id);
    auto st = b.start.find(id);
    CharInfo was = st != b.start.end() ? st->second : now;
    bool up = now.level > was.level;
    gameFrame(c, x, y, bw, bh, false);
    checker(c, x + 8, y + 8, bw - 16, bh - 16);
    if (tapped || (up && (frame / 15) % 2)) c.frame(x + 7, y + 7, bw - 14, bh - 14, kCursor);
    // name; level, with an arrow when it went up (the game's font has no arrow)
    outlined(c, x + 14, y + 12, now.name, 0xf7f7f7, 2);
    {
      int ly = y + (s == 2 ? 12 : 16);
      std::string a = fmt("Lv %d", up ? was.level : now.level), bnum = fmt("%d", now.level);
      int aw = c.textWidth(a, s), arrow = up ? 6 * s + 8 : 0, w = aw + (up ? arrow + c.textWidth(bnum, s) : 0);
      int lx = x + bw - 14 - w;
      outlined(c, lx, ly, a, up ? 0xf7f7f7 : 0xf7f7f7, s);
      if (up) {
        int ax = lx + aw + 4, ay = ly + 6 * s, hh = 4 * s;
        for (int k = 0; k <= hh; k++) c.fill(ax + k / 1, ay - (hh - k), 1, 2 * (hh - k) + 1, 0x101010);   // outline
        for (int k = 0; k < hh; k++) c.fill(ax + k, ay - (hh - 1 - k), 1, 2 * (hh - 1 - k) + 1, kCursor);
        outlined(c, ax + arrow - 4, ly, bnum, kCursor, s);
      }
    }
    // the member, hopping if they levelled up
    bool down = now.status[0] == 1;
    const Image& sp = g_.sprite(heroSprite(id), 2, down ? 0 : (int)((frame / (up ? 8 : 16)) & 1));
    int sps = s == 2 ? 3 : 2, sy = y + (s == 2 ? 44 : 40);
    c.blit(sp, x + 14, sy - (up ? (int)((frame / 8) % 2) * 2 : 0), sps, down);
    // experience
    int tx = x + 14 + sp.w * sps + 12, ty = sy;
    long gained = (long)now.exp - (long)was.exp;
    if (gained <= 0 && b.share > 0 && now.status[0] != 1) gained = b.share;   // the game's share, before it lands
    // (the victory screen comes up with the game's YOU WON!, a moment before it hands out exp)
    if (gained > 0) outlined(c, tx, ty, fmt("+%ld exp", gained), 0x8ec8ff, s);
    else outlined(c, tx, ty, "Counting exp...", 0xa0a0b8, s);
    int nx = g_.expToNext(now);
    outlined(c, tx, ty + 14 * s + 2, nx < 0 ? std::string("Top level") : fmt("%d to next level", nx), 0xd8d8d8);
    if (up && (frame / 20) % 3) outlined(c, tx, ty + 14 * s + 18, "Level up!", kCursor, s);
    // stats that went up: new value and the gain
    struct D { const char* k; int a, b; } ds[] = {
        {"Max HP", was.maxHp, now.maxHp}, {"Max PP", was.maxPp, now.maxPp}, {"Offense", was.offense, now.offense},
        {"Defense", was.defense, now.defense}, {"Speed", was.speed, now.speed}, {"Guts", was.guts, now.guts},
        {"Vitality", was.vitality, now.vitality}, {"IQ", was.iq, now.iq}, {"Luck", was.luck, now.luck}};
    int rowH = 14 * s + (s == 2 ? 4 : 0), colW = (bw - 28) / 2;
    int ly = std::max(sy + sp.h * sps + 8, ty + 14 * s + 18 + 14 * s + 6), col = 0, shown = 0;
    for (const auto& d : ds) {
      if (d.b == d.a) continue;
      if (ly + rowH > y + bh - 10) break;
      int cx = x + 14 + col * colW;
      int ex = outlined2(c, cx, ly, d.k, 0xd8d8d8, s);
      // one member: the new value and the gain; several (narrow boxes): the gain alone
      std::string v = s == 2 ? fmt("%d", d.b) : std::string(), g = s == 2 ? fmt(" (%+d)", d.b - d.a) : fmt("%+d", d.b - d.a);
      int vx = std::max(ex + 6 * s, cx + colW - 10 - c.textWidth(v, s) - c.textWidth(g, s));
      int gx = v.empty() ? vx : outlined2(c, vx, ly, v, 0xf7f7f7, s);
      outlined(c, gx, ly, g, d.b > d.a ? 0x9ef09e : 0xff8080, s);
      shown++;
      if (++col == 2) { col = 0; ly += rowH; }
    }
    if (!shown && !up && gained > 0 && ly + rowH <= y + bh - 10) outlined(c, x + 14, ly, "No stat changes", 0xd8d8d8, s);
  }
}
// The battle screen's two big boxes share one layout: the name top left, the member or
// enemy in a column on the left standing on the same line, the meters to its right.
static const int kBattleSpriteX = 12, kBattleSpriteW = 60, kBattleMeterX = 94;
static int battleFeet(int H) { return 4 + H - 14; }

// ---- Battle intro: "fighter A vs fighter B" ----
// As a battle opens, the two sides slide in from the edges over a split, slanted backdrop
// and a big VS slams down between them (a white flash, a short shake). It holds while the
// game shows its opening text; the moment the player can act (the command menu, or the
// enemy strikes first) the backdrop dissolves into the battle screen while the leader, the
// enemy and the VS fly and shrink into their own places there, so the last frame of the
// intro is the battle screen itself. A tap during the hold starts that hand-off at once.
void BottomUI::drawBattleIntro(Canvas& c, uint64_t frame) {
  const BattleView& b = battle_;
  if (preBattle_) { introArmed_ = true; introT_ = -1; return; }
  if (b.won) { introArmed_ = false; introT_ = -1; return; }
  if (introArmed_) {   // a new battle: from the start, unless it is already waiting on the player
    introArmed_ = false;
    introOut_ = -1;
    introT_ = (b.menu || b.list.active || b.foes.empty()) ? -1 : 0;
    if (introT_ == 0) fx_.clear();
  }
  if (introT_ < 0) return;
  const int kSlam = 14, kOut = 24;   // VS lands at kSlam + 3; the hand-off takes kOut frames
  if (introOut_ < 0 && (b.menu || b.list.active || (introT_ >= kSlam + 12 && !fx_.empty()) || introT_ > 600))
    introOut_ = 0;
  if (introOut_ >= kOut || b.foes.empty()) { introT_ = -1; return; }
  const int t = introT_;
  if (topBright_ >= 15 || introOut_ >= 0) introT_++;   // starts once the game has faded the battle in
  double p = 0;
  if (introOut_ >= 0) {
    p = (introOut_ + 1) / (double)kOut;
    p = p * p * (3 - 2 * p);   // ease in and out
    introOut_++;
  }
  const int W = c.w(), Hc = c.h();
  if (introC_.w() != W || introC_.h() != Hc) introC_ = Canvas(W, Hc);
  Canvas& ic = introC_;
  ic.setFont(&g_.font());
  ic.resetClip();

  // the battle screen's own layout (as drawBattle), where everything lands
  int members[4], m = 0;
  for (int s = 0; s < kMaxParty && m < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[m++] = id;
  }
  const int active = b.active ? b.active : (m ? members[0] : 1);
  const int n = (int)b.foes.size();
  const int gap = 30, pw = (W - 8 - gap) / 2, lx = 4, rx = W - 4 - pw;
  const int rowH = n <= 4 ? 26 : 20;
  const int H = std::min(184, std::max(118, n <= 1 ? 100 : 20 + n * rowH));
  const int bw = gap - 2, bx = lx + pw + 1, by = 4 + H / 2 - 10;

  // the two sides slide in; the VS lands with a flash and a shake
  double e = 1 - std::pow(1 - std::min(1.0, t / 16.0), 3);
  int offL = (int)((1 - e) * -W * 0.7), offR = (int)((1 - e) * W * 0.7);
  int land = t - (kSlam + 3);
  int shake = land >= 0 && land < 12 ? ((t & 1) ? 1 : -1) * (12 - land) / 3 : 0;

  // backdrop: party blue on the left, the battle's own colour on the right, a slanted seam
  ic.clear(0x0a0816);
  const uint32_t l1 = 0x1c2766, l2 = 0x2a3a94, r1 = shade(b.tint, 0.38), r2 = shade(b.tint, 0.62);
  for (int y = 0; y < Hc; y++) {
    int seam = W / 2 + 28 - y * 56 / Hc;
    int le = seam - 2 + offL, rs = seam + 2 + offR;
    bool band = ((y + t / 2) / 8) & 1;
    if (le > 0) ic.fill(0, y, le, 1, band ? l1 : shade(l1, 0.9));
    if (rs < W) ic.fill(rs, y, W - rs, 1, band ? r1 : shade(r1, 0.9));
    unsigned hsh = (unsigned)(y * 2654435761u) >> 24;   // speed lines: inward on both sides
    if (hsh % 9 == 0) {
      int len = 24 + hsh % 48, sp = 5 + hsh % 6;
      int xl = (int)((hsh * 7 + t * sp) % (unsigned)(W / 2 + 80)) - 80;
      ic.setClip(0, y, std::max(0, le), y + 1);
      ic.fill(xl, y, len, 1, l2);
      ic.setClip(std::min(W, std::max(0, rs)), y, W, y + 1);
      ic.fill(W - xl - len, y, len, 1, r2);
      ic.resetClip();
    }
    if (land >= 0) ic.fill(seam - 2 + shake, y, 4, 1, ((t / 6) & 1) ? 0xf8e8a0 : kCursor);
  }

  // where the leader and the enemy stand now: large in the intro, their battle-box places at the end
  auto lerp = [&](double a, double z) { return (int)std::lround(a + (z - a) * p); };
  const int feetY = Hc * 2 / 3 + 4;
  const int heroX0 = W / 4;
  const int heroScale = (int)std::lround(5 - 3 * p);
  int ex0 = W * 3 / 4 - 78, ey0 = feetY - 150, ew0 = 156, eh0 = 150;
  int ex1, ey1, ew1, eh1;
  if (n == 1) { ex1 = rx + kBattleSpriteX; ey1 = 42; ew1 = kBattleSpriteW; eh1 = battleFeet(H) - 42; }
  else {   // the first row's picture (the rows share the box equally: see the battle screen)
    const int S = std::max(rowH, (H - 14) / n);
    ew1 = std::clamp(S - 8, 22, 34); eh1 = std::min(S - 2, 40);
    ex1 = rx + 12; ey1 = 11 + (S - 2 - eh1) / 2;
  }
  const int vsX0 = W / 2, vsY0 = Hc * 2 / 5;

  // the rest of each side stands behind, and fades with the backdrop
  {
    // the other members, then guests who come along (Pokey, Buzz Buzz...), furthest back first
    std::vector<int> back;   // sprite ids, nearest first
    for (int i = 0; i < m; i++) if (members[i] != active) back.push_back(heroSprite(members[i]));
    for (int s = 0; s < kMaxParty; s++) {
      int id = g_.partyMember(s);
      if (id >= 5 && id <= 17 && guestSprite(id)) back.push_back(guestSprite(id));
    }
    if (g_.eventFlag(18) && !t_.done.count("on_h_stone")) back.push_back(guestSprite(18));
    int nb = std::min((int)back.size(), 5);
    for (int k = nb - 1; k >= 0; k--) {
      if (!back[k]) continue;
      const Image& sp = g_.sprite(back[k], 2, (int)((frame / 14 + k) & 1));
      int step = nb > 1 ? std::min(26, (heroX0 - 46 - 20) / (nb - 1)) : 26;   // closer together when many, all on screen
      int x = heroX0 - 46 - k * step + offL + shake, fy = feetY - 26 - k * 7;
      ic.blit(sp, x - sp.w, fy - sp.h * 2, 2);
    }
  }
  for (int i = std::min(n, 4) - 1; i >= 1; i--) {
    const auto& f = b.foes[i];
    ic.blitFit(enemyLook(f.id), W * 3 / 4 + 40 + (i - 1) * 26 + offR + shake, feetY - 106 - (i - 1) * 8, 70, 80, f.known ? 0 : 0x141020);
  }

  // names under each side
  {
    CharInfo ci = g_.character(active);
    int nx = heroX0 + offL + shake;
    outlined(ic, nx - ic.textWidth(ci.name, 2) / 2, feetY + 10, ci.name, 0xf7f7f7, 2);
    std::string lv = fmt("Lv %d", ci.level);
    outlined(ic, nx - ic.textWidth(lv) / 2, feetY + 40, lv, 0xd8d8d8);
    // the game letters its copies (Black Antoid A, B...): one name for them all
    auto base = [](std::string s) {
      if (s.size() > 2 && s[s.size() - 2] == ' ' && s.back() >= 'A' && s.back() <= 'Z') s.resize(s.size() - 2);
      return s;
    };
    std::string en = b.foes[0].name;
    if (n > 1) {
      bool same = true;
      for (const auto& f : b.foes) same = same && base(f.name) == base(en);
      en = same ? base(en) + fmt(" x%d", n) : en + fmt(" and %d more", n - 1);
    }
    int ecx = W * 3 / 4 + offR + shake, room = W / 2 - 16;
    if (ic.textWidth(en, 2) - 2 <= room) outlined(ic, ecx - ic.textWidth(en, 2) / 2, feetY + 10, en, 0xf7f7f7, 2);
    else {
      int w1 = std::min(room, ic.textWidth(en));
      ic.setClip(ecx - room / 2 - 1, 0, ecx + room / 2 + 1, Hc);
      outlined(ic, ecx - w1 / 2, feetY + 16, en, 0xf7f7f7);
      ic.resetClip();
    }
  }
  if (land >= 0 && land < 8) ic.blendAll(0xffffff, (8 - land) * 26);   // the VS lands

  // the backdrop over the battle screen: whole while the intro holds, dissolving in the hand-off
  c.mix(ic, (int)std::lround(256 * (1 - p)));

  // the leader, the enemy and the VS: on top, flying to their places as the backdrop goes
  Canvas& d = c;
  {
    CharInfo ci = g_.character(active);
    bool down = ci.status[0] == 1;
    const Image& sp = g_.sprite(heroSprite(active), 2, down ? 0 : (int)((frame / 12) & 1));
    // its top left: centred large in the intro, exactly where drawBattle puts it at the end
    int x0 = heroX0 + offL + shake - sp.w * 5 / 2, x1 = lx + kBattleSpriteX + (kBattleSpriteW - sp.w * 2) / 2;
    int y0 = feetY - sp.h * 5, y1 = battleFeet(H) - sp.h * 2;
    d.blit(sp, lerp(x0, x1), lerp(y0, y1), heroScale, down);
  }
  {
    const auto& f = b.foes[0];
    int x = lerp(ex0 + offR + shake, ex1), y = lerp(ey0, ey1), w = lerp(ew0, ew1), h = lerp(eh0, eh1);
    const Image& im = enemyLook(f.id);
    if (p < 0.5 && im.w && im.h && im.w * 2 <= w && im.h * 2 <= h) {   // large: as big as fits, in whole steps
      int s = std::max(2, std::min(w / im.w, h / im.h));
      s = std::min(s, 4);
      int ox = x + (w - im.w * s) / 2, oy = y + h - im.h * s;
      for (int j = 0; j < im.h * s; j++)
        for (int i = 0; i < im.w * s; i++) {
          uint32_t px = im.px[(size_t)(j / s) * im.w + i / s];
          if (px) d.fill(ox + i, oy + j, 1, 1, f.known ? (px & 0xffffff) : 0x141020);
        }
    } else d.blitFit(im, x, y, w, h, f.known ? 0 : 0x141020);
  }
  if (t >= kSlam) {
    int k = t - kSlam;
    int s0 = k == 0 ? 11 : k == 1 ? 9 : k == 2 ? 7 : 6;
    int s = std::max(1, (int)std::lround(s0 - (s0 - 1) * p));
    int bob = land >= 12 && p == 0 ? (int)((t / 16) % 2) : 0;
    // top left: centred while big, the badge's own text position at the end
    int x0 = vsX0 + shake - (d.textWidth("VS", s0) - s0) / 2, y0 = vsY0 + bob - 8 * s0;
    int x = lerp(x0, bx + (bw - d.textWidth("VS")) / 2), y = lerp(y0, by + 3);
    if (s >= 3) {   // a thick dark edge and a red drop shadow while it is big
      for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
          if (dx || dy) d.text(x + dx + s, y + dy + s, "VS", 0x801818, s);
      for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
          if (dx || dy) d.text(x + dx, y + dy, "VS", 0x101010, s);
      uint32_t col = land >= 12 && (t / 10) % 6 == 0 ? 0xffffff : kCursor;
      d.text(x, y, "VS", p > 0.6 ? 0xf06262 : col, s);
    } else d.text(x, y, "VS", 0xf06262, s);
  }
}

// Where blitFit puts a picture inside a box: x, y, w, h.
static std::array<int, 4> fitRect(const Image& im, int x, int y, int bw, int bh) {
  if (!im.w || !im.h) return {x, y, 0, 0};
  if (im.w * 2 <= bw && im.h * 2 <= bh) return {x + (bw - im.w * 2) / 2, y + bh - im.h * 2, im.w * 2, im.h * 2};
  int f = 1;
  while (im.w > bw * f || im.h > bh * f) f++;
  int w = im.w / f, h = im.h / f;
  return {x + (bw - w) / 2, y + bh - h, w, h};
}

// An enemy that left the field since the last frame was defeated (the game takes it away
// once its HP is gone): it flashes out where it stood. The last one stays, flashing, until
// the game's YOU WON!, then flies up into the banner.
void BottomUI::trackDefeats(const BattleView& b) {
  std::set<int> standing;
  for (const auto& f : b.foes) standing.insert(f.slot);
  for (auto it = foeSeen_.begin(); it != foeSeen_.end();) {
    if (standing.count(it->first)) { ++it; continue; }
    Defeat d = it->second;
    d.t = 0;
    d.last = b.foes.empty();
    if (d.w > 0) defeats_.push_back(d);
    it = foeSeen_.erase(it);
  }
}

void BottomUI::drawDefeats(Canvas& c, bool victory) {
  // its picture at any size: bottom centre at (cx, by), every lit pixel in one colour or its own
  auto draw = [&](const Image& im, double cx, double by, double s, uint32_t solid, int gone = 0) {   // gone 0..4: dissolved quarters
    int w = std::max(1, (int)std::lround(im.w * s)), h = std::max(1, (int)std::lround(im.h * s));
    int x0 = (int)std::lround(cx - w / 2.0), y0 = (int)std::lround(by - h);
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++) {
        uint32_t p = im.px[(size_t)std::min(im.h - 1, (int)(j / s)) * im.w + std::min(im.w - 1, (int)(i / s))];
        if (p && ((i + 2 * j) & 3) >= gone) c.fill(x0 + i, y0 + j, 1, 1, solid ? solid : p & 0xffffff);
      }
  };
  const int kFlash = 36, kFly = 28, kBurst = 14;
  for (auto& d : defeats_) {
    const Image& im = enemyLook(d.id);
    if (!im.w || !im.h) { d.t = 1 << 20; continue; }
    int t = d.t++;
    double s0 = d.w / (double)im.w, cx0 = d.x + d.w / 2.0, by0 = d.y + d.h;
    bool white = (t / 3) % 2 == 0;   // the game's defeat flash
    if (!d.last) {   // others: flash, then sink away
      if (t < kFlash) draw(im, cx0, by0, s0, white ? 0xffffff : 0);
      else if (t < kFlash + 12) {
        double k = 1 - (t - kFlash) / 12.0;
        draw(im, cx0, by0, s0 * (0.4 + 0.6 * k), (t & 1) ? 0xffffff : 0x8a86a8);
      }
      continue;
    }
    if (!victory || d.fly < 0) {   // the last: flashing in its place until the victory screen
      if (victory) d.fly = 0;
      else { draw(im, cx0, by0, s0, white || t > kFlash ? ((t / 4) % 2 ? 0xffffff : 0xb8c8ff) : 0); continue; }
    }
    int f = d.fly++;
    // up into the banner's place: the YOU WON! letters, centred near the top
    double p = std::min(1.0, f / (double)kFly);
    p = p * p * (3 - 2 * p);
    double s1 = std::min(s0, 30.0 / im.h), cx1 = c.w() / 2.0, by1 = 4 + 30;
    double cx = cx0 + (cx1 - cx0) * p, by = by0 + (by1 - by0) * p - std::sin(p * 3.14159) * 30, s = s0 + (s1 - s0) * p;
    // on the way it turns from the flash into the banner's own blue (the game's YOU WON! colour)
    auto mixc = [](uint32_t a, uint32_t b, double k) {
      auto ch = [&](int sh) { return (uint32_t)std::lround(((a >> sh) & 255) * (1 - k) + ((b >> sh) & 255) * k) << sh; };
      return ch(16) | ch(8) | ch(0);
    };
    const uint32_t blue = 0x7050f8, light = 0xa898ff;
    if (f < kFly) {
      double q = std::min(1.0, p * 1.25);   // settled on the blue a little before it lands
      uint32_t flash = (f / 3) % 2 ? 0xffffff : 0xb8c8ff;
      draw(im, cx, by, s, mixc(flash, (f / 3) % 2 ? light : blue, q));
    } else if (f < kFly + kBurst) {   // lands: a burst in the banner's blues that fades into the letters
      int k = f - kFly, r = 6 + k * 5;
      uint32_t col = mixc(light, blue, k / (double)kBurst);
      for (int a = 0; a < 24; a++) {
        double ang = a * 3.14159 * 2 / 24;
        int px = (int)std::lround(cx1 + std::cos(ang) * r * 1.6), py = (int)std::lround(by1 - im.h * s1 / 2 + std::sin(ang) * r * 0.7);
        c.fill(px - 1, py - 1, 3 - k / 6, 3 - k / 6, col);
      }
      if (k < 8) draw(im, cx1, by1, s1 * (1 + k * 0.06), blue, k / 2);   // the blue shape dissolving into the letters
    }
  }
  defeats_.erase(std::remove_if(defeats_.begin(), defeats_.end(), [](const Defeat& d) {
    return d.last ? d.fly > 28 + 14 : d.t > 36 + 12;
  }), defeats_.end());
}

void BottomUI::drawBattle(Canvas& c, uint64_t frame) {
  const BattleView& b = battle_;
  // The battle on its way: our spiral turns while the game's swirl runs, then holds, dimmed
  // like the field behind the game's, and fades out with the top screen.
  if (preBattle_) { defeats_.clear(); foeSeen_.clear(); }
  if (preBattle_ == 1) { drawSwirl(c, 0); return; }
  if (preBattle_ == 2) { swirlT_--; drawSwirl(c, 0); c.blendAll(0, 150); return; }
  trackDefeats(b);
  if (b.won) { drawVictory(c, frame); drawDefeats(c, true); return; }
  c.checker(0x0e0b1c, 0x161130, 12);
  if (pressedTimer_ > 0) pressedTimer_--;

  int members[4], m = 0;
  for (int s = 0; s < kMaxParty && m < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[m++] = id;
  }
  int active = b.active ? b.active : (m ? members[0] : 1);
  int n = (int)b.foes.size();
  // "Who?" for an item or PSI on the party: the game lists the members by name. Instead of
  // that list, the party's own boxes light up and take the tap.
  int allyT = b.allyTarget;
  std::map<int, int> allySlot;   // member id -> the list entry that picks them
  bool allyPick = !b.menu && b.list.active && !b.list.items.empty();
  for (size_t k = 0; allyPick && k < b.list.items.size(); k++) {
    int who = 0;
    for (int i = 0; i < m; i++) if (g_.character(members[i]).name == b.list.items[k].label) who = members[i];
    if (!who) allyPick = false;
    else {
      allySlot[who] = b.list.items[k].slot;
      if ((int)k == b.list.cur) allyT = who;
    }
  }

  // Two equal panels in the style of the game's HP/PP box (which the top screen no longer
  // shows): the active member against the enemies, with the VS badge between them. Their
  // height fits the enemies (one: a large name; several: a row each).
  const int gap = 30, pw = (c.w() - 8 - gap) / 2, lx = 4, rx = c.w() - 4 - pw;
  const bool tight = c.h() < 320;
  int rowH = n <= 4 ? (tight ? 22 : 26) : 20;
  int need = n <= 1 ? (tight ? 104 : 100) : 20 + n * rowH;
  const int cmdRowH = tight ? 40 : 50;
  int cmdRowsEst = 2;
  if (!b.cmd.items.empty()) {
    std::set<int> ys;
    for (const auto& it : b.cmd.items) ys.insert(it.y);
    cmdRowsEst = std::max(1, (int)ys.size());
  }
  const int phEst = tight ? 50 : 60;
  const int maxH = std::max(106, c.h() - 4 - (cmdRowsEst * cmdRowH - 4) - (tight ? 6 : 8) - phEst - 8);
  const int H = std::min(std::min(184, maxH), std::max(tight ? 108 : 118, need));
  if (b.started) fxBox_.clear();   // kept between frames: a defeated enemy's box is still where it was
  fxBox_[-active] = {lx, 4, pw, H};
  gameFrame(c, lx, 4, pw, H, false);
  checker(c, lx + 8, 12, pw - 16, H - 16);
  bool blink = (frame / 8) & 1;
  if (allyPick && allySlot.count(active)) hit(lx, 4, pw, H, HMenuItem, allySlot[active]);
  if (b.menu || (allyT == active && (blink || allyPick))) {
    c.frame(lx + 7, 11, pw - 14, H - 14, kCursor);
    c.frame(lx + 8, 12, pw - 16, H - 16, kCursor);
  }
  {
    CharInfo ci = g_.character(active);
    bool down = ci.status[0] == 1;
    bool low = ci.maxHp > 0 && ci.hp * 5 <= ci.maxHp;
    std::string lv = fmt("Lv %d", ci.level);
    outlined(c, lx + pw - 14 - c.textWidth(lv), 22, lv, 0xf7f7f7);
    // HP and PP meters with the totals beside them (Jeff has no PP: HP alone); the member
    // in a column of its own on the left (the enemy box puts the enemy in the same place),
    // and the experience still needed under the meters.
    bool hasPp = ci.maxPp > 0;
    const int areaL = lx + kBattleSpriteX + kBattleSpriteW + 2;
    const int areaR = lx + pw - 10;
    const int rw0 = roller(c, 0, 0, 0, 0, false);
    const int totW = c.textWidth(fmt("/%d", std::max(ci.maxHp, ci.maxPp)));
    const int groupW = 20 + rw0 + 3 + totW;
    const int idealMx = lx + (pw - groupW) / 2 + 20;
    const int maxMx = std::max(areaL + 20, areaR - rw0 - 3 - totW);
    const int mx = std::clamp(idealMx, areaL + 20, maxMx);
    const int hpY = hasPp ? (H < 120 ? 31 : 40) : (H < 120 ? 44 : 52);
    const int ppY = H < 120 ? 57 : 68;
    fitName(c, lx + 14, pw - 28, ci.name, 0xf7f7f7,
            {{lx + pw - 16 - c.textWidth(lv), 20, lx + pw - 9, 38}, {mx - 22, hpY - 2, lx + pw - 9, 4 + H}});
    outlined(c, mx - 20, hpY + 6, "HP", 0xf7f7f7);
    int rw = roller(c, mx, hpY, rolled(active * 2, ci.hpRoll), low ? 0xd02828 : 0x101010, true);
    outlined(c, mx + rw + 3, hpY + 12, fmt("/%d", ci.maxHp), 0xf7f7f7);
    if (hasPp) {
      outlined(c, mx - 20, ppY + 6, "PP", 0xf7f7f7);
      roller(c, mx, ppY, rolled(active * 2 + 1, ci.ppRoll), 0x101010, true);
      outlined(c, mx + rw + 3, ppY + 12, fmt("/%d", ci.maxPp), 0xf7f7f7);
    }
    const Image& sp = g_.sprite(heroSprite(active), 2, down ? 0 : (int)((frame / 12) & 1));   // facing front
    c.blit(sp, lx + kBattleSpriteX + (kBattleSpriteW - sp.w * 2) / 2, battleFeet(H) - sp.h * 2, 2, down);
    int nx = g_.expToNext(ci);
    std::string t = nx < 0 ? std::string("Top level") : fmt("%d exp to next level", nx);
    const int expY = 4 + H - 8 - 15;
    const int expW = c.textWidth(t);
    const int expX = std::clamp(lx + (pw - expW) / 2, areaL, std::max(areaL, areaR - expW));
    auto st = b.status.find(active);   // conditions take the line when there are any
    if (st == b.status.end() || !drawStatus(c, mx - 20, expY, lx + pw - 12 - (mx - 20), st->second, true))
      outlined(c, expX, expY, t, 0xf7f7f7);
  }  // The enemy box: the same window with the checker in the battle background's colour.
  gameFrame(c, rx, 4, pw, H, false);
  checker(c, rx + 8, 12, pw - 16, H - 16, shade(b.tint, 0.62), shade(b.tint, 0.48));
  const uint32_t dimText = 0xd8d8d8;
  if (n == 1) {   // one enemy: its name large, HP underneath once known
    const auto& f = b.foes[0];
    if (f.target && blink) {
      c.frame(rx + 7, 11, pw - 14, H - 14, kCursor);
      c.frame(rx + 8, 12, pw - 16, H - 16, kCursor);
    }
    fxBox_[f.slot] = {rx + 8, 12, pw - 16, H - 16};   // effects land on its box
    if (f.target) hit(rx, 4, pw, H, HFoe, f.slot);   // choosing a target: tap it
    // the same layout as the member's box: name top left, the enemy in the left column
    // standing on the member's line, its HP centred in the card
    const int feet = battleFeet(H), top = 42, nameW = pw - 28;
    c.blitFit(enemyLook(f.id), rx + kBattleSpriteX, top, kBattleSpriteW, feet - top, f.known ? 0 : 0x141020);   // a silhouette until defeated once
    { auto r = fitRect(enemyLook(f.id), rx + kBattleSpriteX, top, kBattleSpriteW, feet - top); foeSeen_[f.slot] = {f.id, r[0], r[1], r[2], r[3], f.hp}; }
    uint32_t nc = f.target ? kCursor : 0xf7f7f7;
    // its HP on the same meter as the party's ("?" until defeated once)
    int dg = std::max(3, (int)std::to_string(std::max(f.maxHp, f.hp)).size());
    int rw = roller(c, 0, 0, 0, 0, false, dg);
    std::string tot = f.known ? fmt("/%d", f.maxHp) : std::string("/???");
    const int eAreaL = rx + kBattleSpriteX + kBattleSpriteW + 2;
    const int eAreaR = rx + pw - 10;
    const int eGroupW = 20 + rw + 3 + c.textWidth(tot);
    const int idealColX = rx + (pw - eGroupW) / 2 + 20;
    const int maxColX = std::max(eAreaL + 20, eAreaR - rw - 3 - c.textWidth(tot));
    const int colX = std::clamp(idealColX, eAreaL + 20, maxColX);
    const int enemyHpY = H < 120 ? 44 : 46;
    fitName(c, rx + 14, nameW, f.name, nc, {{colX - 22, enemyHpY - 2, rx + pw - 9, 4 + H}});
    outlined(c, colX - 20, enemyHpY + 6, "HP", 0xf7f7f7);
    roller(c, colX, enemyHpY, f.hp, 0x101010, true, dg, false, !f.known);
    outlined(c, colX + rw + 3, enemyHpY + 12, tot, 0xf7f7f7);
    drawStatus(c, colX - 20, 4 + H - 8 - 15, rx + pw - 12 - (colX - 20), f.st, true);
  } else {
    // The rows share the box's height equally (two enemies: a half each), the picture
    // growing with its row.
    const int S = std::max(rowH, (H - 14) / std::max(1, n));
    const int sw = std::clamp(S - 8, 22, 34), sh = std::min(S - 2, 40), nx = rx + 16 + sw;
    for (int i = 0; i < n && 11 + (i + 1) * S <= H + 1; i++) {
      const auto& f = b.foes[i];
      const int T = 11 + i * S, y = T + (S - 2) / 2 - 9;   // the row's top; y: its text line
      if (f.target) {   // the target cursor's enemy: a lit row
        c.fill(rx + 10, T, pw - 20, S - 2, 0x101010);
        if (blink) c.frame(rx + 10, T, pw - 20, S - 2, kCursor);
      }
      uint32_t tc = f.target ? kCursor : 0xf7f7f7;
      bool choosing = false;
      for (const auto& o : b.foes) choosing = choosing || o.target;
      if (choosing) hit(rx + 8, T - 1, pw - 16, S, HFoe, f.slot);   // choosing a target: tap one
      fxBox_[f.slot] = {rx + 8, T - 1, pw - 16, S};
      c.setClip(rx + 10, T, rx + pw - 10, T + S - 2);
      const int sy = T + (S - 2 - sh) / 2;
      c.blitFit(enemyLook(f.id), rx + 12, sy, sw, sh, f.known ? 0 : 0x141020);   // a picture of it
      { auto r = fitRect(enemyLook(f.id), rx + 12, sy, sw, sh); foeSeen_[f.slot] = {f.id, r[0], r[1], r[2], r[3], f.hp}; }
      int dg = std::max(3, (int)std::to_string(std::max(f.maxHp, f.hp)).size());
      int rw = roller(c, 0, 0, 0, 0, false, dg, true);
      std::string tot = f.known ? fmt("/%d", f.maxHp) : std::string("/???");
      int tw2 = c.textWidth(fmt("/%d", std::max(f.maxHp, 999)));
      int ex = rx + pw - 12 - tw2 - 3 - rw;
      // The name up to the meter: over two lines when it is too long and the row is tall
      // enough, else cut short. With conditions on it, the name leaves room for one icon
      // (or a "+n"), so they never spill onto the HP meter.
      const int nameR = ex - 6 - (badgesOf(f.st).empty() ? 0 : 18);
      int stX = nx, stY = y + 1;   // where its conditions go: after the name
      auto fits = [&](std::string t) {   // too long for its room: shortened with "...", never cut mid-letter
        if (c.textWidth(t) <= nameR - nx) return t;
        while (!t.empty() && c.textWidth(t + "...") > nameR - nx) t.pop_back();
        while (!t.empty() && t.back() == ' ') t.pop_back();
        return t + "...";
      };
      if (c.textWidth(f.name) > nameR - nx && S >= 32 && f.name.find(' ') != std::string::npos) {
        size_t cut = f.name.rfind(' ', f.name.size() / 2 + 4);
        if (cut == std::string::npos || cut == 0) cut = f.name.find(' ');
        std::string a = fits(f.name.substr(0, cut)), bb = fits(f.name.substr(cut + 1));
        c.setClip(rx + 10, T, nameR, T + S - 2);
        outlined(c, nx, y - 5, a, tc);
        outlined(c, nx, y + 8, bb, tc);
        c.resetClip();
        stX += std::min(c.textWidth(bb), nameR - nx) + 4; stY = y + 8;
      } else {
        c.setClip(rx + 10, y, nameR, y + rowH);
        std::string nm = fits(f.name);
        outlined(c, nx, y + 1, nm, tc);
        c.resetClip();
        stX += std::min(c.textWidth(nm), nameR - nx) + 4;
      }
      roller(c, ex, y - 2, f.hp, 0x101010, true, dg, true, !f.known);
      drawStatus(c, stX, stY, ex - 4 - stX, f.st, false);
      outlined(c, ex + rw + 3, y + 2, tot, 0xf7f7f7);
    }
    if (!n) outlined(c, rx + 14, 16, "...", dimText);
  }
  // VS badge in the gap between the panels
  int bw = gap - 2, bx = lx + pw + 1, by = 4 + H / 2 - 10;
  c.panel(bx, by, bw, 20, 0x2a1420, 0xf06262);
  c.text(bx + (bw - c.textWidth("VS")) / 2, by + 3, "VS", 0xf06262);
  // Bottom up: the command grid along the bottom edge, and above it three slots for the
  // rest of the party (empty ones stay as placeholders until someone joins).
  int cmdRows = 2;
  if (!b.cmd.items.empty()) {
    std::set<int> ys;
    for (const auto& it : b.cmd.items) ys.insert(it.y);
    cmdRows = std::max(1, (int)ys.size());
  }
  const int cmdH = cmdRows * cmdRowH - 4, cy = c.h() - 4 - cmdH;
  const int ph = phEst, py = cy - (tight ? 6 : 8) - ph, ow = (c.w() - 8 - 2 * 4) / 3;
  int others[3], o = 0;
  for (int i = 0; i < m; i++) if (members[i] != active && o < 3) others[o++] = members[i];
  // Followers who don't fight (Pokey, Picky, Buzz Buzz...) take the boxes left over.
  std::vector<int> guests;
  for (int s = 0; s < kMaxParty; s++) {
    int id = g_.partyMember(s);
    if (id >= 5 && id <= 17 && guestSprite(id)) guests.push_back(id);
  }
  if (g_.eventFlag(18) && !t_.done.count("on_h_stone")) guests.push_back(18);
  for (int i = 0; i < 3; i++) {
    int x = 4 + i * (ow + 4);
    if (i >= o && i - o < (int)guests.size()) {   // a follower
      int gid = guests[i - o];
      fxBox_[-100 - gid] = {x, py, ow, ph};   // its hits show here
      gameFrame(c, x, py, ow, ph, true);
      checker(c, x + 5, py + 5, ow - 10, ph - 10);
      const Image& sp = g_.sprite(guestSprite(gid), 2, (int)((frame / 18) & 1));
      c.setClip(x + 5, py + 5, x + ow - 5, py + ph - 5);
      c.blit(sp, x + 7, py + 18 + (ph - 23 - sp.h) / 2);
      c.resetClip();
      outlined(c, x + 9, py + 5, guestName(gid), 0xf7f7f7);
      outlined(c, x + 42, py + 32, "Guest", 0xd8d8d8);
      { auto gs = b.status.find(-100 - gid); if (gs != b.status.end()) drawStatus(c, x + 6, py + ph - 17, 22, gs->second, false); }
      continue;
    }
    if (i >= o) {   // nobody here yet
      c.panel(x, py, ow, ph, 0x14112a, 0x3a3458);
      c.text(x + (ow - c.textWidth("- - -")) / 2, py + (ph - 12) / 2, "- - -", 0x3a3458);
      continue;
    }
    CharInfo ci = g_.character(others[i]);
    bool low = ci.maxHp > 0 && ci.hp * 5 <= ci.maxHp;
    fxBox_[-others[i]] = {x, py, ow, ph};
    gameFrame(c, x, py, ow, ph, true);
    checker(c, x + 5, py + 5, ow - 10, ph - 10);
    if (allyPick && allySlot.count(others[i])) hit(x, py, ow, ph, HMenuItem, allySlot[others[i]]);
    if (allyT == others[i] && (blink || allyPick)) { c.frame(x + 4, py + 4, ow - 8, ph - 8, kCursor); c.frame(x + 5, py + 5, ow - 10, ph - 10, kCursor); }
    else if (low) c.frame(x + 4, py + 4, ow - 8, ph - 8, col::hpLow);
    const Image& sp = g_.sprite(heroSprite(others[i]), 2, 0);
    c.blit(sp, x + 7, py + 18 + (ph - 23 - sp.h) / 2, 1, ci.status[0] == 1);
    { auto os = b.status.find(others[i]); if (os != b.status.end()) drawStatus(c, x + 6, py + ph - 17, 22, os->second, false); }
    outlined(c, x + 9, py + 5, ci.name, 0xf7f7f7);
    std::string lv = fmt("Lv %d", ci.level);
    outlined(c, x + ow - 8 - c.textWidth(lv), py + 5, lv, 0xf7f7f7);
    // small meters with totals: HP, and PP for those who have it
    int rw = roller(c, 0, 0, 0, 0, false, 3, true), mx = x + 42;
    int hy = ci.maxPp > 0 ? py + 19 : py + 28;
    outlined(c, mx - 15, hy + 3, "HP", 0xf7f7f7);
    roller(c, mx, hy, rolled(others[i] * 2, ci.hpRoll), low ? 0xd02828 : 0x101010, true, 3, true);
    outlined(c, mx + rw + 3, hy + 4, fmt("/%d", ci.maxHp), 0xf7f7f7);
    if (ci.maxPp > 0) {
      outlined(c, mx - 15, py + 39, "PP", 0xf7f7f7);
      roller(c, mx, py + 37, rolled(others[i] * 2 + 1, ci.ppRoll), 0x101010, true, 3, true);
      outlined(c, mx + rw + 3, py + 41, fmt("/%d", ci.maxPp), 0xf7f7f7);
    }
  }

  // Commands, in the game's own layout. Another open menu (Goods, PSI...) takes all the
  // room under the panels.
  if (allyPick) {   // the party boxes above are the choice
    std::string t = "Who? Tap someone in your party.";
    c.panel(4, cy, c.w() - 8, cmdH, 0x14112a, 0x3a3458);
    c.text((c.w() - c.textWidth(t)) / 2, cy + cmdH / 2 - 6, t, col::accent);
  } else if (!b.menu && b.list.active) {
    int ly = 4 + H + 6;
    c.fill(0, ly - 2, c.w(), c.h() - ly + 2, 0x0e0b1c);
    drawMenuItems(c, b.list, 4, ly, c.w() - 8, c.h() - ly - 4, frame, true);
  } else if (!b.cmd.items.empty()) drawMenuItems(c, b.cmd, 4, cy, c.w() - 8, cmdH, frame, b.menu, true);
  else {
    std::string t = "Waiting for the battle...";
    c.text((c.w() - c.textWidth(t)) / 2, cy + cmdH / 2 - 6, t, col::dim);
  }
  drawDefeats(c, false);
  drawFx(c);
}

// Effects over the battle boxes: numbers rising from whoever was hit or healed, the game's
// SMAAAASH!! in its own letters, misses, mortal blows and knock-outs.
void BottomUI::drawFx(Canvas& c) {
  auto lifeOf = [](const Fx& e) { return e.kind == FxSmash ? 70 : e.kind == FxMortal ? 90 : 60; };
  for (auto it = fx_.begin(); it != fx_.end();) {
    if (++it->age > lifeOf(*it)) it = fx_.erase(it);
    else ++it;
  }
  // a smash first, so the number it did shows over it rather than under
  for (int pass = 0; pass < 2; pass++)
  for (Fx& e : fx_) {
    if ((e.kind == FxSmash) != (pass == 0)) continue;
    int life = lifeOf(e);
    auto bx = fxBox_.find(e.target);
    int x, y, w, h;
    if (bx != fxBox_.end()) { x = bx->second[0]; y = bx->second[1]; w = bx->second[2]; h = bx->second[3]; }
    else { x = c.w() / 2 - 60; y = 30; w = 120; h = 60; }
    int cx = x + w / 2, cy = y + h / 2;
    double t = e.age / (double)life;
    // Words stay inside their box (and the screen): too wide at double size, they drop to single.
    auto label = [&](const std::string& s, uint32_t col, int scale, int dy) {
      if (scale > 1 && c.textWidth(s, scale) > w - 6) scale = 1;
      int tw = c.textWidth(s, scale), lx = cx - tw / 2;
      lx = std::max(std::max(2, x + 3), std::min(lx, std::min(c.w() - 2, x + w - 3) - tw));
      outlined(c, lx, cy - 7 * scale + dy, s, col, scale);
    };
    bool smashed = false;   // a SMAAAASH on this box: other words make room under it
    for (auto& o : fx_) smashed = smashed || (o.kind == FxSmash && o.target == e.target && &o != &e);
    switch (e.kind) {
      case FxDamage:
      case FxHeal: {
        if (e.kind == FxDamage && e.age < 10 && (e.age / 2) % 2 == 0) c.frame(x + 1, y + 1, w - 2, h - 2, 0xff5050);   // the hit
        int rise = (int)(t * 26);
        std::string s = fmt(e.kind == FxDamage ? "-%d" : "+%d", e.amount);
        // under a smash the number sits below the banner, rising less
        int dy = smashed ? 24 - rise / 3 : -rise;
        // a second number close behind another on the same box (a hit, then a heal) starts a
        // line lower, so the two never print over each other
        int stack = 0;
        for (auto& o : fx_)
          if (&o != &e && o.target == e.target && (o.kind == FxDamage || o.kind == FxHeal) && o.age > e.age && o.age - e.age < 24) stack++;
        dy += std::min(stack * 16, std::max(0, y + h - 2 - (cy + dy)));
        if (t < 0.85 || (e.age / 3) % 2) label(s, e.kind == FxDamage ? 0xff6a5a : 0x7dff8a, 2, dy);
        break;
      }
      case FxSmash: {   // the game's own SMAAAASH!! letters, popping in over the box
        int pop = e.age < 6 ? 6 - e.age : 0;
        if (smashImg_.w) {
          int sc = smashImg_.w * 2 <= w - 6 ? 2 : 1;
          int iw = smashImg_.w * sc, ih = smashImg_.h * sc;
          int ix = std::max(x + 3, cx - iw / 2), iy = cy - ih / 2 - 10 - pop;
          // the letters alone, with a thin dark edge so they read on the checker
          for (int d = 0; d < 4; d++) {
            int ox = (d == 0) - (d == 1), oy = (d == 2) - (d == 3);
            for (int yy = 0; yy < smashImg_.h; yy++)
              for (int xx = 0; xx < smashImg_.w; xx++)
                if (smashImg_.px[yy * smashImg_.w + xx]) c.fill(ix + xx * sc + ox, iy + yy * sc + oy, sc, sc, 0x101010);
          }
          c.blit(smashImg_, ix, iy, sc);
        } else label("SMAAAASH!!", 0x5a8cff, 2, -10 - pop);
        break;
      }
      case FxMiss: case FxDodge:
        label(e.kind == FxMiss ? "MISS" : "DODGE", 0xd8d8d8, 2, -(int)(t * 16));
        break;
      case FxMortal:
        if ((e.age / 6) % 2 == 0) label("MORTAL!", 0xff3a3a, 2, -10);
        break;
      case FxDefeated:
        if (e.age < 8 && e.age % 2 == 0) c.fill(x + 2, y + 2, w - 4, h - 4, 0xffffff);   // a white flash
        label("DEFEATED!", 0xffe45a, 1, smashed ? 42 : (int)(-t * 10));
        break;
    }
  }
}
// Pad: the same buttons as the controller, for targets, lists and text.
void BottomUI::drawPad(Canvas& c, int padY) {
  struct PadKey { int button, w; const char* label; int arrowDir; };
  static const PadKey pad[6] = {{6, 56, "", 0}, {4, 56, "", 1}, {5, 56, "", 2}, {7, 56, "", 3}, {0, 80, "Back", -1}, {8, 84, "OK", -1}};
  int px = 4;
  for (const PadKey& k : pad) {
    bool pressed = pressedTimer_ > 0 && pressedKey_ == 3000 + k.button;
    c.panel(px, padY, k.w, 46, pressed ? kCursor : kWin, k.button == 8 ? kCursor : kWinBorder);
    uint32_t fg = pressed ? 0x101018 : kWinText;
    if (k.arrowDir >= 0) arrow(c, px + k.w / 2, padY + 23, k.arrowDir, fg);
    else c.text(px + (k.w - c.textWidth(k.label, 2)) / 2, padY + 10, k.label, fg, 2);
    hit(px, padY, k.w, 46, HPad, k.button);
    px += k.w + 4;
  }
}

static const char* itemKind(const ItemInfo& it);

// ---------------------------------------------------------------------------------
// Game menus as touch buttons, in the game's own layout (columns and rows of the
// window). A tapped choice goes to the engine, which moves the game's cursor there
// and confirms, so the game does everything as usual (sounds, prompts, checks).

void BottomUI::drawMenuItems(Canvas& c, const MenuView& m, int x0, int y0, int w, int h, uint64_t frame, bool enabled, bool tight) {
  (void)frame;
  // Wide Goods menus (battle Goods picker & in-game Goods lists): render as a roomy 4-column
  // grid with chunky 2x (32x32) pixel-art item icons, matching the Companion Goods tab.
  if (m.goods && !m.shop && w >= 460 && m.items.size() > 4 && m.items.size() <= 16) {
    const int cols = 4;
    const int rows = ((int)m.items.size() + cols - 1) / cols;
    const int gapX = 4, gapY = 3;
    const int bw = (w - (cols - 1) * gapX) / cols;
    const int bh = std::max(28, std::min(46, (h - (rows - 1) * gapY) / rows));
    for (int i = 0; i < (int)m.items.size(); i++) {
      const auto& it = m.items[i];
      int col = i % cols, row = i / cols;
      int x = x0 + col * (bw + gapX), y = y0 + row * (bh + gapY);
      if (y + bh > y0 + h + 2) continue;
      bool cur = enabled && i == m.cur;
      bool pressed = pressedTimer_ > 0 && pressedKey_ == 4000 + it.slot;
      c.panel(x, y, bw, bh, pressed ? kCursor : cur ? kWinHi : kWin, cur ? kCursor : enabled ? kWinBorder : 0x3a3458);
      uint32_t tc = pressed ? 0x101018 : cur ? kCursor : enabled ? kWinText : 0x4a4468;
      if (it.itemId) {
        int s = bh >= 32 ? 2 : 1;
        int icoY = y + std::max(1, (bh - 16 * s) / 2);
        c.blit(itemIcon(g_, it.itemId), x + 3, icoY, s);
        int tx = x + 6 + 16 * s;
        int maxTW = bw - (tx - x) - 3;
        c.setClip(tx, y + 1, x + bw - 3, y + bh - 1);
        int lines = c.textWrap(tx, y + 2, maxTW, it.label, tc, false, 13);
        int ty = y + std::max(2, (bh - lines * 13) / 2);
        c.textWrap(tx, ty, maxTW, it.label, tc, true, 13);
        c.resetClip();
      } else {
        int lw = c.textWidth(it.label);
        c.setClip(x + 3, y + 1, x + bw - 3, y + bh - 1);
        c.text(x + std::max(4, (bw - lw) / 2), y + (bh - 13) / 2, it.label, tc);
        c.resetClip();
      }
      if (enabled) hit(x, y, bw, bh, HMenuItem, it.slot);
    }
    return;
  }
  std::vector<int> xs, ys;
  for (auto& it : m.items) {
    if (std::find(xs.begin(), xs.end(), it.x) == xs.end()) xs.push_back(it.x);
    if (std::find(ys.begin(), ys.end(), it.y) == ys.end()) ys.push_back(it.y);
  }
  std::sort(xs.begin(), xs.end());
  std::sort(ys.begin(), ys.end());
  int cols = std::max(1, (int)xs.size()), rows = std::max(1, (int)ys.size());
  int bw = (w - (cols - 1) * 4) / cols;
  int bh = std::min(46, (h - (rows - 1) * 4) / rows);
  if (bh < 18) bh = 18;
  int totalH = rows * bh + (rows - 1) * 4;
  int yStart = y0 + std::max(0, (h - totalH) / 2);
  // One text size for the whole menu: large only when every label fits large.
  bool menuBig = bh >= 34;
  for (const auto& it : m.items) {
    // (tight: the battle commands, centred labels that may run close to the edges, so a
    // seven-command window's four columns keep the large text)
    int room = bw - (tight && !it.itemId ? 6 : 16) - (it.itemId ? 2 + 16 * (bh >= 40 ? 2 : 1) : 0);
    if (c.textWidth(it.label, 2) > room) menuBig = false;
  }
  for (int i = 0; i < (int)m.items.size(); i++) {
    const auto& it = m.items[i];
    int cx = (int)(std::find(xs.begin(), xs.end(), it.x) - xs.begin());
    int ry = (int)(std::find(ys.begin(), ys.end(), it.y) - ys.begin());
    int x = x0 + cx * (bw + 4), y = yStart + ry * (bh + 4);
    if (y + bh > y0 + h + 2) continue;
    bool cur = enabled && i == m.cur;
    bool pressed = pressedTimer_ > 0 && pressedKey_ == 4000 + it.slot;
    c.panel(x, y, bw, bh, pressed ? kCursor : cur ? kWinHi : kWin, cur ? kCursor : enabled ? kWinBorder : 0x3a3458);
    int tx = x + 8;
    if (it.itemId) {
      int s = bh >= 40 ? 2 : 1;
      c.blit(itemIcon(g_, it.itemId), x + 6, y + (bh - 16 * s) / 2, s);
      tx = x + 10 + 16 * s;
    }
    int sc = menuBig ? 2 : 1;
    uint32_t tc = pressed ? 0x101018 : cur ? kCursor : enabled ? kWinText : 0x4a4468;
    // PSI: its PP cost at the right, in red when whoever is choosing has too little.
    int costW = 0;
    if (it.ppCost >= 0) {
      std::string cs = fmt("%d PP", it.ppCost);
      bool short_ = m.ppHave >= 0 && it.ppCost > m.ppHave;
      costW = c.textWidth(cs) + 10;
      c.text(x + bw - costW, y + (bh - 13) / 2, cs, pressed ? 0x101018 : short_ ? 0xff6a5a : enabled ? 0xb8b0d8 : 0x4a4468);
      if (short_ && !pressed) tc = cur ? 0xd8a080 : 0x8a6a78;
    }
    // shops: a line costing more than the wallet holds is dimmed
    if (m.shop && !pressed) {
      size_t d = it.label.find('$');
      if (d != std::string::npos && (uint32_t)atoi(it.label.c_str() + d + 1) > g_.money()) tc = cur ? 0xd8a080 : 0x8a6a78;
    }
    int lw = c.textWidth(it.label, sc);
    int lx = it.itemId ? tx : m.goods ? x + 12 + 16 * (bh >= 40 ? 2 : 1) : x + (bw - costW - lw) / 2;
    c.setClip(x, y, x + bw - (tight ? 2 : 4) - costW, y + bh);
    c.text(lx, y + (bh - 13 * sc) / 2, it.label, tc, sc);
    c.resetClip();
    if (enabled) hit(x, y, bw, bh, HMenuItem, it.slot);
  }
}

void BottomUI::drawItemCard(Canvas& c, int x, int y, int w, int h, int id) {
  c.panel(x, y, w, h, kWin, kWinBorder);
  if (!id) return;
  ItemInfo it = g_.itemInfo(id);
  c.blit(itemIcon(g_, id), x + 8, y + 8, 2);
  c.setClip(x + 46, y + 2, x + w - 4, y + 60);
  c.text(x + 48, y + 5, g_.itemName(id), kCursor);
  int slot = it.type == 0x10 || it.type == 0x11 ? 0 : it.type == 0x14 ? 1 : it.type == 0x18 ? 2 : it.type == 0x1C ? 3 : -1;
  std::string line = itemKind(it);
  if (slot >= 0) line += fmt("  %s +%d", slot == 0 ? "Offense" : "Defense", it.strength);
  if (it.cost) line += fmt("   $%d", it.cost);
  c.text(x + 48, y + 20, line, kWinText);
  // Who can use it, and for gear how it compares with what each of them wears now.
  int px = x + 48, py = y + 36;
  for (int s = 0; s < kMaxParty; s++) {
    int mid = g_.partyMember(s);
    if (mid < 1 || mid > 4) continue;
    bool can = it.who & (1 << (mid - 1));
    if (it.equippable() && !can) continue;
    const Image& sp = g_.sprite(heroSprite(mid), 2, 0);
    c.blit(sp, px, py - 4, 1, it.equippable() ? false : !can);
    px += sp.w + 2;
    if (slot >= 0) {
      CharInfo ci = g_.character(mid);
      int cur = ci.equip[slot] ? ci.items[ci.equip[slot] - 1] : 0;
      int d = it.strength - (cur ? g_.itemInfo(cur).strength : 0);
      std::string t = cur == id ? "worn" : d == 0 ? "=" : fmt("%+d", d);
      px = c.text(px, py + 4, t, cur == id ? col::dim : d > 0 ? col::ok : d < 0 ? col::hpLow : col::dim) + 8;
    } else px += 4;
  }
  c.resetClip();
  std::string help = g_.itemHelp(id);
  if (!help.empty()) {
    c.setClip(x + 4, y, x + w - 4, y + h - 3);
    c.textWrap(x + 10, y + 62, w - 20, help, 0xd8d0f0, true, 13);
    c.resetClip();
  }
}

void BottomUI::drawMenuScreen(Canvas& c, uint64_t frame) {
  c.checker(0x0e0b1c, 0x161130, 12);
  if (pressedTimer_ > 0) pressedTimer_--;
  // Just the choices: tap one to pick it (the Thor's own buttons still move and cancel).
  if (menu_.goods) {
    int cardH = 104, cardY = c.h() - 4 - cardH;
    drawMenuItems(c, menu_, 4, 4, c.w() - 8, cardY - 10, frame, true);
    int id = menu_.cur >= 0 ? menu_.items[menu_.cur].itemId : 0;
    drawItemCard(c, 4, cardY, c.w() - 8, cardH, id);
    if (menu_.shop) {   // the wallet, as the game shows it beside a shop: on the card's top edge
      std::string wl = fmt("Wallet $%u", g_.money());
      int ww = c.textWidth(wl) + 14;
      c.panel(c.w() - 10 - ww, cardY - 8, ww, 18, kWin, kWinBorder);
      c.text(c.w() - 10 - ww + 7, cardY - 5, wl, 0x6ad46a);
    }
  } else {
    // a few choices (Yes / No and the like) sit in the middle of the screen
    std::set<int> ys;
    for (const auto& it : menu_.items) ys.insert(it.y);
    int rows = std::max(1, (int)ys.size());
    int h = std::min(c.h() - 8, rows * 50 - 4);
    drawMenuItems(c, menu_, 4, (c.h() - h) / 2, c.w() - 8, h, frame, true);
  }
}
bool BottomUI::popupMenu() const {
  if (screen_ != Screen::Menu || menu_.items.empty()) return false;
  return menu_.shop || (!menu_.goods && menu_.items.size() <= 4);
}

// A game choice as a pop-up over the tabs (dimmed behind it), in the tabs' own look: one
// window with the game's question, the wallet when money is involved, and the choices as
// buttons like the tabs (a row of two, else a stack). Shops get the same window with one
// line per item: icon, name and its price in green (red when the wallet is short), the
// highlighted item's details under the list. A tap picks, as on the menu screen; the
// Thor's buttons still work.
void BottomUI::drawChoicePopup(Canvas& c, uint64_t frame) {
  (void)frame;
  if (pressedTimer_ > 0) pressedTimer_--;
  c.blendAll(0x000000, 130);
  const MenuView& m = menu_;
  const int W = c.w(), Hc = c.h();
  const uint32_t wallet = g_.money();
  const int n = (int)m.items.size();

  if (m.shop) {
    // a line's name and price ("Cracked bat $18")
    auto split = [](const std::string& l, std::string& name, int& price) {
      size_t d = l.find('$');
      name = l.substr(0, d);
      while (!name.empty() && name.back() == ' ') name.pop_back();
      price = d == std::string::npos ? -1 : atoi(l.c_str() + d + 1);
    };
    const int cw = W - 16, cx = 8, pad = 10, infoH = 96;
    // big letters when every line fits them; the wallet's amount uses the same size
    bool big = true;
    for (const auto& it : m.items) {
      std::string nm; int pr; split(it.label, nm, pr);
      if (c.textWidth(nm, 2) + c.textWidth(fmt("$%d", pr), 2) + 52 > cw - 2 * pad) big = false;
    }
    int headH = big ? 34 : 22;
    int rowH = std::min(30, std::max(18, (Hc - 16 - 2 * pad - headH - infoH - 8) / std::max(1, n)));
    if (rowH < 26) { big = false; headH = 22; }
    const int s = big ? 2 : 1;
    int ch = pad + headH + n * rowH + 6 + infoH + pad;
    int cy = std::max(4, (Hc - ch) / 2);
    c.panel(cx, cy, cw, ch, col::bg, col::accent);
    // an amount as the game writes it: "$18" with a small underlined "00" after it, every
    // amount flush right in one column; the dollar sign sits a pixel higher so it clears
    // the line's border
    const int right = cx + cw - pad - 8;
    auto amountX = [&](uint32_t v) {
      return right - c.textWidth("00") - 1 - c.textWidth(fmt("%u", v), s) - c.textWidth("$", s);
    };
    auto amount = [&](int y, uint32_t v, uint32_t colr) {
      std::string d = fmt("%u", v);
      int cx0 = right - c.textWidth("00"), dx = cx0 - 1 - c.textWidth(d, s);
      c.text(dx - c.textWidth("$", s), y - s, "$", colr, s);
      c.text(dx, y, d, colr, s);
      c.text(cx0, y, "00", colr);
      c.fill(cx0, y + 12, c.textWidth("00") - 1, 1, colr);
    };
    const int dollarX = amountX(wallet);
    // the heading, and the wallet over the prices
    int hy = cy + pad + (headH - 8 - 13 * s) / 2;
    c.text(cx + pad + 2, cy + pad + (headH - 8 - 13) / 2, "What will you buy?", col::text);
    c.text(dollarX - 8 - c.textWidth("Wallet"), cy + pad + (headH - 8 - 13) / 2, "Wallet", col::dim);
    amount(hy, wallet, col::ok);
    int y = cy + pad + headH;
    for (int i = 0; i < n; i++) {
      const auto& it = m.items[i];
      std::string nm; int pr; split(it.label, nm, pr);
      bool cur = i == m.cur, pressed = pressedTimer_ > 0 && pressedKey_ == 4000 + it.slot;
      bool shortOf = pr >= 0 && (uint32_t)pr > wallet;
      int bx = cx + pad, bw = cw - 2 * pad, by = y + i * rowH, bh = rowH - 3;
      c.panel(bx, by, bw, bh, pressed ? col::accent : cur ? col::panelHi : col::panel, cur ? col::accent : col::dim);
      int tx = bx + 8;
      if (it.itemId) { c.blit(itemIcon(g_, it.itemId), bx + 6, by + (bh - 16) / 2); tx = bx + 28; }
      uint32_t nc = pressed ? 0x101018 : shortOf ? col::dim : cur ? col::accent : col::text;
      c.text(tx, by + (bh - 13 * s) / 2 - (s - 1) * 2, nm, nc, s);   // (raised: a y or p clears the border)
      if (pr >= 0) amount(by + (bh - 13 * s) / 2, (uint32_t)pr, pressed ? 0x101018 : shortOf ? col::hpLow : col::ok);
      hit(bx, by, bw, bh, HMenuItem, it.slot);
    }
    // the highlighted item: what it is, and how it compares for each member
    int iy = y + n * rowH + 6;
    int id = m.cur >= 0 && m.cur < n ? m.items[m.cur].itemId : 0;
    drawItemCard(c, cx + pad, iy, cw - 2 * pad, infoH, id);
    return;
  }

  const int cw = std::min(W - 40, 330), pad = 14;
  bool money = m.price >= 0 || m.prompt.find('$') != std::string::npos;
  bool shortOf = m.price >= 0 && (uint32_t)m.price > wallet;
  // measure: the question (up to 4 lines), the wallet line, the buttons
  const std::string& q = m.prompt;
  int qh = q.empty() ? 0 : std::min(4, c.textWrap(0, 0, cw - 2 * pad, q, 0, false, 14)) * 14;
  int mh = money ? 18 + (shortOf ? 14 : 0) : 0;
  bool row = n == 2;
  const int bh = 36, gap = 6;
  int buttonsH = row ? bh : n * bh + (n - 1) * gap;
  int head = (qh || mh) ? qh + (qh && mh ? 8 : 0) + mh + 10 : 0;
  int ch = pad + head + buttonsH + pad;
  int cx = (W - cw) / 2, cy = (Hc - ch) / 2;
  c.panel(cx, cy, cw, ch, col::bg, col::accent);
  int y = cy + pad;
  if (qh) {
    c.setClip(cx + pad, cy, cx + cw - pad, y + qh);
    c.textWrap(cx + pad, y, cw - 2 * pad, q, col::text, true, 14);
    c.resetClip();
    y += qh + (mh ? 8 : 0);
  }
  if (money) {
    int x = c.text(cx + pad, y, "Wallet  ", col::dim);
    c.text(x, y, fmt("$%u", wallet), shortOf ? col::hpLow : col::ok);
    if (m.price >= 0) {
      std::string pr = fmt("$%d", m.price);
      int px = cx + cw - pad - c.textWidth(pr);
      c.text(px - c.textWidth("Costs  "), y, "Costs  ", col::dim);
      c.text(px, y, pr, col::ok);
    }
    if (shortOf) c.text(cx + pad, y + 14, fmt("You need $%u more", (uint32_t)m.price - wallet), col::hpLow);
  }
  y = cy + pad + head;
  // the choices: buttons like the tabs, the game's cursor lit in gold
  int inner = cw - 2 * pad;
  for (int i = 0; i < n; i++) {
    const auto& it = m.items[i];
    int bw = row ? (inner - gap) / 2 : inner;
    int bx = cx + pad + (row ? i * (bw + gap) : 0), by = row ? y : y + i * (bh + gap);
    bool cur = i == m.cur, pressed = pressedTimer_ > 0 && pressedKey_ == 4000 + it.slot;
    bool warn = shortOf && (it.label == "Yes" || it.label == "Buy");   // the game will say it is not enough
    c.panel(bx, by, bw, bh, pressed ? col::accent : cur ? col::panelHi : col::panel, cur ? col::accent : col::dim);
    const std::string& lab = it.label;
    int s = c.textWidth(lab, 2) <= bw - 16 ? 2 : 1;
    int lw = c.textWidth(lab, s);
    uint32_t tc = pressed ? 0x101018 : warn ? col::hpLow : cur ? col::accent : col::text;
    c.text(bx + (bw - lw) / 2, by + (bh - 13 * s) / 2, lab, tc, s);
    hit(bx, by, bw, bh, HMenuItem, it.slot);
  }
}

// After "End" on the phone: the original wants the console switched off. Offer the reset.
void BottomUI::drawPowerOff(Canvas& c) {
  c.checker(0x0e0b1c, 0x161130, 12);
  std::string a = powerOffSaved_ ? "Your game is saved." : "The game is waiting.";
  std::string b = "The original game waits here for the power switch.";
  c.text((c.w() - c.textWidth(a, 2)) / 2, 70, a, kCursor, 2);
  c.text((c.w() - c.textWidth(b)) / 2, 110, b, kWinText);
  int w = 300, h = 70, x = (c.w() - w) / 2, y = 160;
  c.panel(x, y, w, h, kWin, kCursor);
  std::string t = "Back to the title screen";
  c.text(x + (w - c.textWidth(t)) / 2, y + (h - 13) / 2, t, kCursor);
  hit(x, y, w, h, HStateLoad, kResetSlot);
}

// The party is down: the game's "return" scene, in its look: black, a pale beam of light
// with the party standing in it, and a window in the game's dark red death colours.
void BottomUI::drawDefeated(Canvas& c, uint64_t frame) {
  defeatT_++;
  double fade = std::min(1.0, defeatT_ / 45.0);
  auto dim = [&](uint32_t col) {
    auto ch = [&](int s) { return (uint32_t)(((col >> s) & 255) * fade) << s; };
    return ch(16) | ch(8) | ch(0);
  };
  c.clear(0x000000);
  // the beam, softly brighter in the middle, shimmering a little
  int cx = c.w() / 2, bw = 120;
  for (int x = cx - bw / 2; x < cx + bw / 2; x += 2) {
    double e = 1.0 - std::fabs(x + 1 - cx) / (bw / 2.0);
    double sh = 0.85 + 0.15 * std::sin(frame * 0.05 + x * 0.08);
    int r = (int)(0x10 * e * sh), g = (int)(0x21 * e * sh), b = (int)(0x31 * e * sh);
    c.fill(x, 0, 2, c.h(), dim((uint32_t)(r + 0x02) << 16 | (uint32_t)(g + 0x06) << 8 | (uint32_t)(b + 0x0a)));
  }
  // the party, faint, at the foot of the beam
  int members[4], n = 0;
  for (int s = 0; s < kMaxParty && n < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[n++] = id;
  }
  int footY = c.h() - 46;
  for (int dx = -50; dx <= 50; dx += 2) {   // the pool of light they stand in
    double e = 1.0 - (dx * dx) / 2500.0;
    c.fill(cx + dx, footY - (int)(6 * e), 2, (int)(12 * e) + 1, dim(0x0c2a3a));
  }
  for (int i = 0; i < n; i++) {
    const Image& sp = g_.sprite(heroSprite(members[i]), 2, 0);
    int x = cx - (n * 36) / 2 + i * 36 + (36 - sp.w * 2) / 2;
    if (fade >= 1.0) c.blit(sp, x, footY - sp.h * 2 + 4, 2, true);
  }
  // the window, as the game draws its death text
  const int wx = 16, wy = 18, ww = c.w() - 32, wh = 132;
  uint32_t ring[6] = {0x000000, 0x73294a, 0xc6424a, 0xffd694, 0xc6424a, 0x73294a};
  int th[6] = {1, 2, 2, 2, 2, 4};
  c.fill(wx + 2, wy, ww - 4, wh, dim(ring[0])); c.fill(wx, wy + 2, ww, wh - 4, dim(ring[0]));
  for (int k = 1, i = th[0]; k < 6; i += th[k], k++)
    c.fill(wx + i, wy + i, ww - 2 * i, wh - 2 * i, dim(ring[k]));
  c.fill(wx + 13, wy + 13, ww - 26, wh - 26, dim(0x290829));
  uint32_t txt = dim(0xff845a), soft = dim(0xffd694);
  std::string name = n ? g_.character(members[0]).name : std::string("You");
  std::string head = n > 1 ? name + " and friends were defeated" : name + " was defeated";
  int sc = c.textWidth(head, 2) <= ww - 40 ? 2 : 1;
  c.text(wx + (ww - c.textWidth(head, sc)) / 2, wy + 24, head, soft, sc);
  c.textWrap(wx + 24, wy + 62, ww - 48,
             "Don't give up! Everyone wakes up back where you last saved. Levels and goods are "
             "kept, but half the money you were carrying is lost.", txt, true, 16);
  if (fade >= 1.0 && (frame / 30) % 2 == 0) {
    std::string t = "Press A to go on";
    c.text((c.w() - c.textWidth(t)) / 2, wy + wh - 26, t, dim(0xc6424a));
  }
}

// Party characters who follow without fighting (ids 5 and up in the party list). Their
// names are the enemy-table entries the game uses when they act in battle; the dog has the
// name the player chose. Sprite groups from the ROM's sprite table.
int BottomUI::guestSprite(int id) const {
  switch (id) {
    case 5: return 44;    // Pokey
    case 6: return 45;    // Picky
    case 7: return 40;    // the dog
    case 8: return 48;    // Tony
    case 9: return 46;    // Bubble Monkey
    case 10: return 41;   // Dungeon Man
    case 16: case 17: return 39;   // the bears
    case 18: return 413;  // Buzz Buzz (not in the party list: see drawParty)
    default: return id >= 11 && id <= 15 ? 42 : 0;   // the Flying Men
  }
}
std::string BottomUI::guestName(int id) const {
  if (id == 18) return "Buzz Buzz";
  if (id == 7) {   // the dog: the name the player gave it
    std::string s = g_.petName();
    return s.empty() ? std::string("Your dog") : s;
  }
  static const int enemyOf[18] = {0, 0, 0, 0, 0, 161, 162, 160, 163, 164, 165, 166, 166, 166, 166, 166, 167, 168};
  return id >= 5 && id <= 17 ? g_.enemyName(enemyOf[id]) : std::string("Guest");
}

// What a condition a member carries on the field does, and how to get rid of it.
static std::string conditionHelp(const CharInfo& ci) {
  std::string who = ci.name;
  switch (ci.status[0]) {
    case 1: return who + " is knocked out and can't do anything until revived. A hospital brings them back.";
    case 2: return who + " has been turned to diamond and can't act. A hospital can cure it.";
    case 3: return who + " is numb and can't move in battle. Healing PSI or a hospital cures it.";
    case 4: return who + " feels sick and may lose turns in battle. Healing PSI or a hospital cures it.";
    case 5: return who + " is poisoned and loses HP over time. Healing PSI, medicine or a hospital cures it.";
    case 6: return who + " has sunstroke from the heat and loses HP over time. Healing PSI or a hospital cures it.";
    case 7: return who + " has a cold and loses HP now and then. Healing PSI, cold medicine or a hospital cures it.";
  }
  if (ci.status[1] == 1) return "A mushroom has sprouted on " + who + "'s head: it scrambles which way you walk and can turn them on friends. A healer in town can pluck it off.";
  if (ci.status[1] == 2) return who + " is possessed: a ghost tags along and gets in the way in battle. A healer in town can drive it off.";
  if (ci.status[5]) return who + " is homesick and sometimes loses a turn in battle thinking about home. Phone Mom to feel better.";
  return "";
}

void BottomUI::drawParty(Canvas& c, uint64_t frame) {
  int members[4], n = 0;
  std::vector<int> guests;
  for (int s = 0; inGame_ && s < kMaxParty; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4 && n < 4) members[n++] = id;
    else if (id >= 5 && id <= 17 && guestSprite(id)) guests.push_back(id);
  }
  // Buzz Buzz follows as a game entity, not a party slot: event flag 18 is set when he
  // joins; he leaves for good before you are given the Sound Stone.
  if (inGame_ && g_.eventFlag(18) && !t_.done.count("on_h_stone")) guests.push_back(18);
  if (n == 0) {
    c.panel(40, 140, c.w() - 80, 40, col::panel, col::border);
    std::string m = "Start or load a game to see your party.";
    c.text((c.w() - c.textWidth(m)) / 2, 152, m, col::dim);
    return;
  }
  if (selMember_ >= n) selMember_ = 0;
  const bool tight = c.h() < 340;
  const int gap = 3, cw = (c.w() - 4 - 3 * gap) / 4, ch = tight ? 72 : 78;
  // Followers take the empty slots while they fit; once fighters and followers are more than
  // four, the followers move to a row of small tiles under the slots.
  bool miniRow = n + (int)guests.size() > 4;
  for (int i = 0; i < 4; i++) {
    int x = 2 + i * (cw + gap), y = kContentY;
    bool sel = i == selMember_ && i < n;
    if (i >= n) {   // an empty slot: someone tagging along who does not fight, if any
      int gi = i - n;
      if (!miniRow && gi < (int)guests.size()) {
        int gid = guests[gi];
        c.panel(x, y, cw, ch, 0x1c1836, 0x5a547a);
        const Image& sp = g_.sprite(guestSprite(gid), 2, (int)((frame / 18) & 1));
        c.setClip(x + 2, y + 2, x + 40, y + ch - 2);
        c.blit(sp, x + 6 + (32 - sp.w * 2) / 2, y + ch - 8 - sp.h * 2, 2);
        c.resetClip();
        std::string nm = guestName(gid);
        c.setClip(x + 40, y, x + cw - 4, y + ch);
        outlined(c, x + 42, y + 7, nm, 0xf7f7f7);
        c.resetClip();
        c.text(x + 42, y + 22, "Guest", 0x8ec8ff);
        c.textWrap(x + 42, y + 38, cw - 46, "Following you", col::dim, true, 12);
      } else c.panel(x, y, cw, ch, col::panel, col::dim);
      continue;
    }
    // the battle screen's window and meters, on a plain inside
    gameFrame(c, x, y, cw, ch, true);
    c.fill(x + 5, y + 5, cw - 10, ch - 10, sel ? 0x2a2450 : 0x161230);
    if (sel) c.frame(x + 4, y + 4, cw - 8, ch - 8, kCursor);
    hit(x, y, cw, ch, HMember, i);
    CharInfo ci = g_.character(members[i]);
    bool down = ci.status[0] == 1;  // unconscious
    // walking animation straight from the ROM's overworld sprite frames
    int step = down ? 0 : (int)((frame / 14) & 1);
    static const int turn[8] = {2, 2, 2, 3, 2, 2, 2, 1};
    int dir = sel && !down ? turn[(frame / 90) & 7] : 2;
    const Image& sp = g_.sprite(heroSprite(members[i]), dir, step);
    c.blit(sp, x + 6 + (32 - sp.w * 2) / 2, y + (ch - sp.h * 2) / 2, 2, down);
    outlined(c, x + 42, y + 8, ci.name, sel ? kCursor : 0xf7f7f7);
    std::string lv = fmt("Lv %d", ci.level);
    outlined(c, x + cw - 8 - c.textWidth(lv), y + 8, lv, 0xd8d8d8);
    bool low = ci.maxHp > 0 && ci.hp * 5 <= ci.maxHp;
    // rolling meters vertically centered below the name row: HP, and PP for those who have it
    int meterAreaTop = y + 23;
    int meterAreaH = ch - 28;
    int metersH = ci.maxPp > 0 ? 35 : 16;
    int my = meterAreaTop + std::max(0, (meterAreaH - metersH) / 2);
    int mx = x + cw - 7 - roller(c, 0, 0, 0, 0, false, 3, true);
    outlined(c, mx - 15, my + 2, "HP", 0xf7f7f7);
    roller(c, mx, my, rolled(members[i] * 2, ci.hpRoll), low ? 0xd02828 : 0x101010, true, 3, true);
    if (ci.maxPp > 0) {
      outlined(c, mx - 15, my + 21, "PP", 0xf7f7f7);
      roller(c, mx, my + 19, rolled(members[i] * 2 + 1, ci.ppRoll), 0x101010, true, 3, true);
    }
  }
  int below = kContentY + ch + 4;
  if (miniRow) {
    const int th = 24, tg = 3, cols = std::max(1, std::min(5, (int)guests.size()));
    const int tw = std::min(cw, (c.w() - 4 - (cols - 1) * tg) / cols);
    for (size_t g = 0; g < guests.size() && g < 10; g++) {
      int gid = guests[g];
      int tx = 2 + (int)(g % 5) * (tw + tg), ty = below + (int)(g / 5) * (th + tg);
      c.panel(tx, ty, tw, th, 0x1c1836, 0x5a547a);
      const Image& sp = g_.sprite(guestSprite(gid), 2, (int)((frame / 18) & 1));
      c.setClip(tx + 2, ty + 2, tx + 22, ty + th - 2);
      c.blit(sp, tx + 4 + (16 - sp.w) / 2, ty + th - 2 - sp.h, 1);   // miniature: half the slots' size
      c.resetClip();
      c.setClip(tx + 22, ty, tx + tw - 3, ty + th);
      c.text(tx + 24, ty + 5, guestName(gid), 0xd8d8d8);
      c.resetClip();
    }
    below += ((std::min((int)guests.size(), 10) + 4) / 5) * (th + tg);
  }
  // detail for the selected member
  CharInfo ci = g_.character(members[selMember_]);
  int y0 = below, h = c.h() - y0 - 2;   // fill down to the bottom edge
  static const char* sn[7] = {"Offense", "Defense", "Speed", "Guts", "Vitality", "IQ", "Luck"};
  int sv[7] = {ci.offense, ci.defense, ci.speed, ci.guts, ci.vitality, ci.iq, ci.luck};
  const uint32_t moneyGreen = 0x6ad46a;
  int md, mt, sd, st;
  guide_.counts(t_, md, mt, sd, st);
  const auto& chs = guide_.chapters();
  int cur = guide_.currentChapter(t_);
  std::string cond = conditionHelp(ci);

  if (c.w() >= 440) {
    // Wide layout: left 2/3 for selected member stats & goods, right 1/3 column for Wallet / ATM / Now.
    const int leftW = (c.w() - 8) * 2 / 3;
    const int rightX = 2 + leftW + 4;
    const int rightW = c.w() - 2 - rightX;
    const int detailBottom = y0 + h - 4;

    c.panel(2, y0, leftW, h, col::panel, col::accent);
    c.panel(rightX, y0, rightW, h, col::panel, col::border);

    // Left 2/3 header
    c.setClip(6, y0 + 2, 2 + leftW - 4, y0 + 34);
    c.text(10, y0 + 4, ci.name, col::accent);
    int ex = c.text(10 + c.textWidth(ci.name) + 8, y0 + 4, fmt("Level %d   Exp %u", ci.level, ci.exp), col::text);
    {
      int nx = g_.expToNext(ci);
      std::string t = nx < 0 ? std::string("(top level)") : fmt("(%d to next level)", nx);
      c.text(ex + 8, y0 + 4, t, 0x6aa8ff);
    }
    int hx = c.text(10, y0 + 18, ci.maxPp > 0 ? fmt("HP %d/%d    PP %d/%d", ci.hp, ci.maxHp, ci.pp, ci.maxPp) : fmt("HP %d/%d", ci.hp, ci.maxHp), col::text);
    {
      BattlerStatus bs;
      for (int k = 0; k < 7; k++) bs.aff[k] = ci.status[k];
      bs.aff[2] = bs.aff[3] = bs.aff[4] = bs.aff[6] = 0;
      drawStatus(c, hx + 12, y0 + 18, 2 + leftW - 8 - (hx + 12), bs, true);
    }
    c.resetClip();
    c.fill(8, y0 + 34, leftW - 12, 1, col::dim);

    // Left 2/3 body: Stats + 2-column Goods
    const int availH = std::max(70, detailBottom - (y0 + 38));
    const int sRow = std::max(12, std::min(16, availH / 7));
    c.setClip(4, y0 + 35, 2 + leftW - 4, detailBottom);
    for (int i = 0; i < 7; i++) {
      c.text(10, y0 + 38 + i * sRow, sn[i], col::dim);
      std::string v = fmt("%d", sv[i]);
      c.text(94 - c.textWidth(v), y0 + 38 + i * sRow, v, col::text);
    }
    c.fill(102, y0 + 38, 1, std::min(7 * sRow, availH), col::dim);
    c.text(110, y0 + 37, "Goods", col::dim);
    const int gRow = std::max(12, std::min(15, std::max(60, detailBottom - (y0 + 51)) / 7));
    const int gCol = std::max(110, (leftW - 114) / 2);
    int count = 0;
    for (int i = 0; i < kInvSlots; i++) {
      if (!ci.items[i]) continue;
      int cx = 110 + (count / 7) * gCol;
      int cy = y0 + 51 + (count % 7) * gRow;
      bool eq = false;
      for (uint8_t e : ci.equip) if (e == i + 1) eq = true;
      c.setClip(cx, y0 + 35, std::min(2 + leftW - 4, cx + gCol - 2), detailBottom);
      if (eq) c.text(cx, cy, "E", col::ok);
      c.blit(itemIcon(g_, ci.items[i]), cx + (eq ? 8 : 0), cy - 2);
      c.text(cx + (eq ? 26 : 18), cy, g_.itemName(ci.items[i]), col::text);
      count++;
    }
    if (!count) {
      c.setClip(4, y0 + 35, 2 + leftW - 4, detailBottom);
      c.text(116, y0 + 52, "(empty)", col::dim);
    }
    c.resetClip();

    // Right 1/3 column: Whole party (Wallet, ATM, Condition or Now + current goal)
    const int rx = rightX + 8;
    const int rw = rightW - 16;
    c.setClip(rightX + 2, y0 + 2, rightX + rightW - 2, detailBottom);
    c.text(rx, y0 + 5, "Whole party", col::dim);
    c.text(c.text(rx, y0 + 20, "Wallet  ", col::text), y0 + 20, fmt("$%u", g_.money()), moneyGreen);
    c.text(c.text(rx, y0 + 35, "ATM     ", col::text), y0 + 35, fmt("$%u", g_.bank()), moneyGreen);
    c.fill(rx, y0 + 52, rw, 1, col::dim);
    if (!cond.empty()) {
      c.text(rx, y0 + 58, "Condition", col::hpLow);
      c.textWrap(rx, y0 + 73, rw, cond, col::text, true, 13);
    } else {
      c.text(rx, y0 + 58, "Now:", col::dim);
      c.text(rx + 30, y0 + 58, guide_.chapterVisible(cur, t_) ? chs[cur].title : std::string("Your adventure"), col::accent);
      const Objective* nx = guide_.nextMain(t_);
      if (nx) if (const Objective* stp = guide_.currentStep(nx->id, t_)) nx = stp;
      c.textWrap(rx, y0 + 74, rw, nx ? nx->text : std::string("Explore! A new goal will appear here when you find one."),
                 nx ? col::text : col::dim, true, 14);
    }
    c.resetClip();
    return;
  }

  // Narrow portrait fallback: stacked boxes
  const int row = miniRow ? 12 : (tight ? 13 : 16), foot = y0 + h - (miniRow ? 56 : (tight ? 54 : 70));
  c.panel(2, y0, c.w() - 4, foot - 4 - y0, col::panel, col::accent);
  c.panel(2, foot, c.w() - 4, y0 + h - foot, col::panel, col::border);
  c.text(10, y0 + 4, ci.name, col::accent);
  int ex = c.text(10 + c.textWidth(ci.name) + 8, y0 + 4, fmt("Level %d   Exp %u", ci.level, ci.exp), col::text);
  {
    int nx = g_.expToNext(ci);
    std::string t = nx < 0 ? std::string("(top level)") : fmt("(%d to next level)", nx);
    c.text(ex + 8, y0 + 4, t, 0x6aa8ff);
  }
  int hx = c.text(10, y0 + 18, ci.maxPp > 0 ? fmt("HP %d/%d    PP %d/%d", ci.hp, ci.maxHp, ci.pp, ci.maxPp) : fmt("HP %d/%d", ci.hp, ci.maxHp), col::text);
  {
    BattlerStatus bs;
    for (int k = 0; k < 7; k++) bs.aff[k] = ci.status[k];
    bs.aff[2] = bs.aff[3] = bs.aff[4] = bs.aff[6] = 0;
    drawStatus(c, hx + 12, y0 + 18, c.w() - 12 - (hx + 12), bs, true);
  }
  c.fill(8, y0 + 34, c.w() - 16, 1, col::dim);
  const int detailBottom = foot - 6;
  c.setClip(4, y0 + 35, c.w() - 4, detailBottom);
  for (int i = 0; i < 7; i++) {
    c.text(10, y0 + 40 + i * row, sn[i], col::dim);
    std::string v = fmt("%d", sv[i]);
    c.text(96 - c.textWidth(v), y0 + 40 + i * row, v, col::text);
  }
  c.fill(106, y0 + 40, 1, std::min(7 * row, std::max(0, detailBottom - (y0 + 40))), col::dim);
  c.text(114, y0 + 38, "Goods", col::dim);
  int count = 0;
  int gCol = std::max(146, (c.w() - 122) / 2);
  for (int i = 0; i < kInvSlots; i++) {
    if (!ci.items[i]) continue;
    int cx = 114 + (count / 7) * gCol, cy = y0 + 52 + (count % 7) * row;
    bool eq = false;
    for (uint8_t e : ci.equip) if (e == i + 1) eq = true;
    c.setClip(cx, y0 + 35, std::min(c.w() - 6, cx + gCol - 2), detailBottom);
    if (eq) c.text(cx, cy, "E", col::ok);
    c.blit(itemIcon(g_, ci.items[i]), cx + 9, cy - 2);
    c.text(cx + 28, cy, g_.itemName(ci.items[i]), col::text);
    count++;
  }
  if (!count) {
    c.setClip(4, y0 + 35, c.w() - 4, detailBottom);
    c.text(124, y0 + 52, "(empty)", col::dim);
  }
  c.resetClip();
  c.text(c.text(10, foot + 6, "Wallet  ", col::text), foot + 6, fmt("$%u", g_.money()), moneyGreen);
  c.text(c.text(150, foot + 6, "ATM  ", col::text), foot + 6, fmt("$%u", g_.bank()), moneyGreen);
  { std::string t = "Whole party"; c.text(c.w() - 10 - c.textWidth(t), foot + 6, t, col::dim); }
  if (!cond.empty()) {
    c.text(10, foot + 22, "Condition", col::hpLow);
    c.setClip(0, 0, c.w() - 8, y0 + h - 2);
    c.textWrap(10, foot + 36, c.w() - 24, cond, col::text);
    c.resetClip();
    return;
  }
  c.text(10, foot + 22, "Now:", col::dim);
  c.text(40, foot + 22, guide_.chapterVisible(cur, t_) ? chs[cur].title : std::string("Your adventure"), col::accent);
  const Objective* nx = guide_.nextMain(t_);
  if (nx) if (const Objective* stp = guide_.currentStep(nx->id, t_)) nx = stp;
  c.setClip(0, 0, c.w() - 8, y0 + h - 2);
  c.textWrap(10, foot + 36, c.w() - 24, nx ? nx->text : std::string("Explore! A new goal will appear here when you find one."),
             nx ? col::text : col::dim);
  c.resetClip();
}

static const char* itemKind(const ItemInfo& it) {
  switch (it.type) {
    case 0x10: case 0x11: return "Weapon";
    case 0x14: return "Body gear";
    case 0x18: return "Arm gear";
    case 0x1c: return "Other gear";
    case 0x20: case 0x2c: return "Food";
    case 0x24: return "Drink / medicine";
    case 0x28: return "Condiment";
    case 0x30: return "Recovery";
    case 0x34: case 0x35: return "Battle item";
    case 0x08: return "Broken item";
    case 0x04: return "Companion doll";
    default: return "Key item";
  }
}

// Ness and friends in the party (the Party and Goods pages), at least 1
int BottomUI::fighters() const {
  int n = 0;
  for (int s = 0; inGame_ && s < kMaxParty && n < 4; s++) { int id = g_.partyMember(s); if (id >= 1 && id <= 4) n++; }
  return std::max(1, n);
}

void BottomUI::drawGoods(Canvas& c, uint64_t frame) {
  int members[4], n = 0;
  for (int s = 0; inGame_ && s < kMaxParty && n < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[n++] = id;
  }
  if (n == 0) {
    c.panel(40, 140, c.w() - 80, 40, col::panel, col::border);
    std::string m = "Start or load a game to see your goods.";
    c.text((c.w() - c.textWidth(m)) / 2, 152, m, col::dim);
    return;
  }
  if (selMember_ >= n) selMember_ = 0;
  // member chips: walking sprite, name, slots used
  const bool tight = c.h() < 340;
  const bool bigGrid = c.w() >= 460;
  const int cw = (c.w() - 4 - 9) / 4, chH = (tight && bigGrid) ? 26 : (tight ? 32 : 38);
  for (int i = 0; i < 4; i++) {
    int x = 2 + i * (cw + 3), y = kContentY;
    bool sel = i == selMember_ && i < n;
    c.panel(x, y, cw, chH, sel ? col::panelHi : col::panel, i < n ? (sel ? col::accent : col::border) : col::dim);
    if (i >= n) continue;
    CharInfo ci = g_.character(members[i]);
    const Image& sp = g_.sprite(heroSprite(members[i]), 2, sel ? (int)((frame / 14) & 1) : 0);
    c.blit(sp, x + 5, y + (chH - sp.h) / 2);
    int used = 0;
    for (int k = 0; k < kInvSlots; k++) used += ci.items[k] != 0;
    std::string cnt = fmt("%d/%d", used, kInvSlots);
    if (chH <= 28) {
      c.text(x + 25, y + (chH - 14) / 2, ci.name, sel ? col::accent : col::text);
      c.text(x + cw - 6 - c.textWidth(cnt), y + (chH - 14) / 2, cnt, used == kInvSlots ? col::hpLow : col::dim);
    } else {
      c.text(x + 26, y + (tight ? 2 : 3), ci.name, sel ? col::accent : col::text);
      c.text(x + 26, y + (tight ? 16 : 19), cnt, used == kInvSlots ? col::hpLow : col::dim);
    }
    hit(x, y, cw, chH, HMember, i);
  }
  CharInfo ci = g_.character(members[selMember_]);
  // Items | Equip (| Toolbox: Jeff's toolbox cheat, or broken items still waiting in it)
  int sy = kContentY + chH + (tight ? 2 : 3);
  std::vector<int> toolbox;
  for (int id : g_.storage()) if (g_.itemInfo(id).broken()) toolbox.push_back(id);
  int nv = settings_.cheatToolbox || !toolbox.empty() ? 4 : 3;
  if (goodsView_ >= nv) goodsView_ = 0;
  static const char* views[4] = {"Items", "Equip", "Escargo", "Toolbox"};
  int vw = (c.w() - 4 - (nv - 1) * 4) / nv;
  const int subH = (tight && bigGrid) ? 18 : 20;
  for (int i = 0; i < nv; i++) {
    int x = 2 + i * (vw + 4);
    bool sel = goodsView_ == i;
    std::string label = i == 3 && !toolbox.empty() ? fmt("Toolbox (%d)", (int)toolbox.size()) : std::string(views[i]);
    c.panel(x, sy, vw, subH, sel ? col::panelHi : col::panel, sel ? col::accent : col::dim);
    c.text(x + (vw - c.textWidth(label)) / 2, sy + (subH - 14) / 2, label, sel ? col::accent : col::text);
    hit(x, sy, vw, subH + 2, HGoodsView, i);
  }
  if (goodsView_ == 1) { drawEquip(c, frame, ci, members[selMember_], sy + subH + 4); return; }
  if (goodsView_ == 2) { drawStorage(c, sy + subH + 4); return; }
  if (goodsView_ == 3) { drawToolbox(c, toolbox, sy + subH + 4); return; }

  static const char* eqTag[4] = {"W", "B", "A", "O"};
  int dy = 0;
  if (bigGrid) {
    // Wide layout: 4 columns x 4 rows with chunky 2x (32x32) item icons & roomy tap targets!
    const int cols = 4, rows = 4, gapX = 3;
    const int gy = sy + subH + 2;
    const int cellW = (c.w() - 4 - (cols - 1) * gapX) / cols;
    const int detailReserve = tight ? 50 : 66;
    const int cellH = std::max(34, std::min(46, (c.h() - gy - detailReserve - 2) / rows));
    for (int k = 0; k < kInvSlots; k++) {
      int col = k % cols, row = k / cols;
      int x = 2 + col * (cellW + gapX), y = gy + row * cellH;
      int bh = cellH - 2;
      int id = ci.items[k];
      bool sel = k == goodsSel_ && id;
      c.panel(x, y, cellW, bh, sel ? col::panelHi : id ? col::panel : col::bg2, sel ? col::accent : id ? col::border : 0x3a3458);
      if (!id) continue;
      // 2x scaled 32x32 pixel-art item icon
      int icoY = y + std::max(1, (bh - 32) / 2);
      c.blit(itemIcon(g_, id), x + 3, icoY, 2);
      int eqIdx = -1;
      for (int e = 0; e < 4; e++) if (ci.equip[e] == k + 1) eqIdx = e;
      int tx = x + 37;
      int maxTW = cellW - 40 - (eqIdx >= 0 ? 18 : 0);
      std::string name = g_.itemName(id);
      c.setClip(tx, y + 1, x + cellW - (eqIdx >= 0 ? 20 : 3), y + bh - 1);
      int lines = c.textWrap(tx, y + 2, maxTW, name, col::text, false, 13);
      int ty = y + std::max(2, (bh - lines * 13) / 2);
      c.textWrap(tx, ty, maxTW, name, col::text, true, 13);
      c.resetClip();
      if (eqIdx >= 0) {
        int eh = 15, ey = y + (bh - eh) / 2;
        c.panel(x + cellW - 19, ey, 16, eh, col::ok, col::ok);
        c.text(x + cellW - 15, ey - 1, eqTag[eqIdx], col::bg);
      }
      hit(x, y, cellW, bh, HSlot, k);
    }
    dy = gy + rows * cellH + 1;
  } else {
    // Classic narrow layout: two columns of seven like the game's own Goods window
    const int gy = sy + (tight ? 22 : 24), cellW = (c.w() - 8) / 2, cellH = tight ? 19 : 24;
    for (int k = 0; k < kInvSlots; k++) {
      int x = 2 + (k / 7) * (cellW + 4), y = gy + (k % 7) * cellH;
      int id = ci.items[k];
      bool sel = k == goodsSel_ && id;
      c.panel(x, y, cellW, cellH - 2, sel ? col::panelHi : id ? col::panel : col::bg2, sel ? col::accent : id ? col::border : 0x3a3458);
      if (!id) continue;
      int icoY = y + std::max(1, (cellH - 2 - 16) / 2);
      int txtY = y + std::max(1, (cellH - 2 - 14) / 2);
      c.blit(itemIcon(g_, id), x + 4, icoY);
      c.setClip(x, y, x + cellW - 22, y + cellH);
      c.text(x + 24, txtY, g_.itemName(id), col::text);
      c.resetClip();
      for (int e = 0; e < 4; e++)
        if (ci.equip[e] == k + 1) {   // equipped: weapon / body / arms / other
          int eh = std::min(15, cellH - 4);
          int ey = y + (cellH - 2 - eh) / 2;
          c.panel(x + cellW - 20, ey, 16, eh, col::ok, col::ok);
          c.text(x + cellW - 16, ey - 1, eqTag[e], col::bg);
        }
      hit(x, y, cellW, cellH - 2, HSlot, k);
    }
    dy = gy + 7 * cellH + 2;
  }
  // details for the selected item
  int dh = std::max(40, c.h() - dy - 2);
  c.panel(2, dy, c.w() - 4, dh, col::panel, col::border);
  int id = goodsSel_ >= 0 && goodsSel_ < kInvSlots ? ci.items[goodsSel_] : 0;
  if (!id) {
    std::string m = equipBusy_ ? "Working..." : "Tap an item to see what it does.";
    c.text((c.w() - c.textWidth(m)) / 2, dy + dh / 2 - 7, m, equipBusy_ ? col::accent : col::dim);
    return;
  }
  ItemInfo it = g_.itemInfo(id);
  c.blit(itemIcon(g_, id), 10, dy + (dh < 64 ? 4 : 8), 2);
  c.text(50, dy + (dh < 64 ? 2 : 4), g_.itemName(id), col::accent);
  bool equipped = false;
  for (int e = 0; e < 4; e++) equipped = equipped || ci.equip[e] == goodsSel_ + 1;
  std::string line = itemKind(it);
  if (equipped) line += "  -  equipped";
  // Equipment: what it gives, and how that compares with what this member wears now.
  int slot = it.type == 0x10 || it.type == 0x11 ? 0 : it.type == 0x14 ? 1 : it.type == 0x18 ? 2 : it.type == 0x1C ? 3 : -1;
  if (slot >= 0) line += fmt("  -  %s +%d", slot == 0 ? "Offense" : "Defense", it.strength);
  // Use / Give / Drop, top right: done through the game's own Goods menu (the engine
  // drives it), so the game says what happened and applies it just as if done by hand.
  const int bw = 44, bh = dh < 56 ? 22 : (dh < 64 ? 26 : 30), bx0 = c.w() - 6 - 3 * (bw + 2), by = dy + 3;
  const int askKey = selMember_ * 100 + goodsSel_;
  if (goodsAsk_ && goodsAskSlot_ != askKey) goodsAsk_ = 0;   // another item was picked
  static const char* acts[3] = {"Use", "Give", "Drop"};
  for (int a = 0; a < 3; a++) {
    int bx = bx0 + a * (bw + 2);
    bool can = !equipBusy_ && (a != 1 || n > 1);
    bool on = (goodsAsk_ == 1 && a == 0) || (goodsAsk_ == 2 && a == 1) || (goodsAsk_ == 3 && a == 2);
    c.panel(bx, by, bw, bh, on ? col::panelHi : col::bg2, on ? col::accent : can ? col::border : col::dim);
    std::string lb = a == 2 && goodsAsk_ == 3 ? "Sure?" : acts[a];
    c.text(bx + (bw - c.textWidth(lb)) / 2, by + (bh - 14) / 2, lb, can ? (on ? col::accent : col::text) : col::dim);
    if (can) hit(bx, by, bw, bh, HGoodsAct, a);
  }
  const int lineY = dy + (dh < 56 ? 15 : 18);
  c.setClip(0, 0, bx0 - 4, c.h());
  int lx = c.text(50, lineY, line, equipped ? col::ok : col::text);
  c.resetClip();
  if (slot >= 0 && !equipped && (it.who & (1 << (members[selMember_] - 1)))) {
    int cur = ci.equip[slot] ? ci.items[ci.equip[slot] - 1] : 0;
    int curStr = cur ? g_.itemInfo(cur).strength : 0;
    int d = it.strength - curStr;
    std::string cmp = d == 0 ? "same as now" : fmt("%+d", d) + (cur ? " over " + g_.itemName(cur) : std::string(" (nothing worn)"));
    c.setClip(0, 0, bx0 - 4, c.h());
    c.text(lx + 8, lineY, cmp, d > 0 ? col::ok : d < 0 ? col::hpLow : col::dim);
    c.resetClip();
  }
  int x = 50, y2 = dy + (dh < 56 ? 29 : (dh < 64 ? 32 : 38));
  if (equipBusy_ || goodsAsk_) {
    // who to use it on / give it to (the game's "Who?" / "Whom?"), or a second tap to drop
    int ay = dy + (dh < 56 ? 27 : (dh < 64 ? 31 : 36)), ah = std::max(18, dh - (dh < 56 ? 29 : (dh < 64 ? 33 : 38)));
    if (equipBusy_) {
      c.text(12, ay + (ah - 14) / 2, "Working...", col::accent);
      return;
    }
    if (goodsAsk_ == 3) {
      c.setClip(0, 0, c.w() - 70, c.h());
      c.textWrap(12, ay + 2, c.w() - 90, "Tap Sure? to throw the " + g_.itemName(id) + " away.", col::text, true, 13);
      c.resetClip();
    } else {
      int ax = c.text(12, ay + (ah - 14) / 2, goodsAsk_ == 1 ? "Use on:" : "Give to:", col::dim) + 6;
      for (int i = 0; i < n; i++) {
        if (goodsAsk_ == 2 && i == selMember_) continue;
        CharInfo who = g_.character(members[i]);
        int mw = std::max(62, c.textWidth(who.name) + 30);
        if (ax + mw > c.w() - 66) break;
        c.panel(ax, ay, mw, ah, col::bg2, col::border);
        const Image& sp = g_.sprite(heroSprite(members[i]), 2, 0);
        c.blit(sp, ax + 4, ay + (ah - sp.h) / 2);
        c.text(ax + 24, ay + (ah - 14) / 2, who.name, col::text);
        hit(ax, ay, mw, ah, HGoodsAct, 10 + i);
        ax += mw + 3;
      }
    }
    int cx = c.w() - 6 - 58;
    c.panel(cx, ay, 58, ah, col::bg2, col::dim);
    c.text(cx + (58 - c.textWidth("Cancel")) / 2, ay + (ah - 14) / 2, "Cancel", col::text);
    hit(cx, ay, 58, ah, HGoodsAct, 99);
    return;
  }
  if (it.equippable()) {   // who can equip it, as small sprites of the four heroes
    x = c.text(x, y2, "Equip:", col::dim) + 4;
    for (int w = 0; w < 4; w++) {
      if (!(it.who & (1 << w))) continue;
      const Image& sp = g_.sprite(w + 1, 2, 0);
      c.blit(sp, x, y2 - 5);
      x += sp.w + 2;
    }
    x += 8;
  }
  c.text(x, y2, it.cost ? fmt("Sells for $%d", it.cost / 2) : std::string("Can't be sold"), col::dim);
  std::string help = g_.itemHelp(id);
  c.setClip(8, dy + 58, c.w() - 8, dy + dh - 2);
  c.textWrap(10, dy + 60, c.w() - 22, help.empty() ? std::string(itemKind(it)) + "." : help, 0xd8d0f0, true, 13);
  c.resetClip();
}

// A tap on Use / Give / Drop or on whom: either asks the next question or sends the
// request to the engine. Medicine asks who it is for, as the game does (food and drinks
// go to whoever holds them).
void BottomUI::goodsAct(int a) {
  int members[4], n = 0;
  for (int s = 0; s < kMaxParty && n < 4; s++) {
    int id = g_.partyMember(s);
    if (id >= 1 && id <= 4) members[n++] = id;
  }
  if (selMember_ >= n || goodsSel_ < 0 || goodsSel_ >= kInvSlots || equipBusy_) return;
  int holder = members[selMember_];
  int item = g_.character(holder).items[goodsSel_];
  if (!item) return;
  if (a == 99) { goodsAsk_ = 0; return; }
  GoodsRequest r;
  r.member = holder; r.slot = goodsSel_;
  if (a >= 10) {
    if (a - 10 >= n || !goodsAsk_ || goodsAsk_ == 3) return;
    r.action = goodsAsk_ == 1 ? 0 : 1;
    r.target = members[a - 10];
  } else if (a == 0) {
    int t = g_.itemInfo(item).type;
    if (n > 1 && t == 0x30 && goodsAsk_ != 1) {
      goodsAsk_ = 1; goodsAskSlot_ = selMember_ * 100 + goodsSel_; return;
    }
    if (goodsAsk_ == 1) { goodsAsk_ = 0; return; }   // second tap on Use: put the question away
    r.action = 0;
  } else if (a == 1) {
    if (n < 2) return;
    goodsAsk_ = goodsAsk_ == 2 ? 0 : 2; goodsAskSlot_ = selMember_ * 100 + goodsSel_;
    return;
  } else if (a == 2) {
    if (goodsAsk_ != 3) { goodsAsk_ = 3; goodsAskSlot_ = selMember_ * 100 + goodsSel_; return; }
    r.action = 2;
  } else return;
  goodsAsk_ = 0;
  goodsSel_ = -1;   // it moves or goes once done
  requestGoods(r);
  equipBusy_ = true;   // "Working..." straight away
}

// Equip view: the four slots, and what in the bag fits the chosen one. Picking a piece
// asks the engine to equip it through the game's own Equip menu, so the game applies
// it (stats, sounds) exactly as if done by hand.
void BottomUI::drawEquip(Canvas& c, uint64_t frame, const CharInfo& ci, int memberId, int y0) {
  (void)frame;
  static const char* slotName[4] = {"Weapon", "Body", "Arms", "Other"};
  auto slotOf = [](const ItemInfo& it) {
    return it.type == 0x10 || it.type == 0x11 ? 0 : it.type == 0x14 ? 1 : it.type == 0x18 ? 2 : it.type == 0x1C ? 3 : -1;
  };
  const int rowH = 30;
  for (int s = 0; s < 4; s++) {
    int y = y0 + s * (rowH + 3);
    int item = ci.equip[s] ? ci.items[ci.equip[s] - 1] : 0;
    // the change just asked for shows at once; the game catches up a moment later
    bool pending = equipBusy_ && pendingMember_ == memberId && pendingSlot_ == s;
    if (pending) item = pendingItem_;
    bool sel = equipSlotSel_ == s;
    c.panel(2, y, c.w() - 4, rowH, sel ? col::panelHi : col::panel, sel ? col::accent : col::border);
    c.text(10, y + 8, slotName[s], col::dim);
    if (item) {
      ItemInfo it = g_.itemInfo(item);
      c.blit(itemIcon(g_, item), 70, y + 7);
      c.text(92, y + 8, g_.itemName(item), col::text);
      std::string v = fmt("%s +%d", s == 0 ? "Offense" : "Defense", it.strength);
      c.text(c.w() - 12 - c.textWidth(v), y + 8, v, col::ok);
    } else {
      c.text(92, y + 8, "(nothing)", col::dim);
    }
    hit(2, y, c.w() - 4, rowH, HEquipSlot, s);
  }
  int y = y0 + 4 * (rowH + 3) + 2;
  c.text(10, y, fmt("Offense %d    Defense %d", ci.offense, ci.defense), col::text);
  if (equipBusy_) c.text(c.w() - 12 - c.textWidth("Equipping..."), y, "Equipping...", col::accent);
  y += 16;
  int listH = c.h() - y - 2;
  c.panel(2, y, c.w() - 4, listH, col::panel, col::border);
  if (equipSlotSel_ < 0) {
    std::string m = "Tap a slot to change what's in it.";
    c.text((c.w() - c.textWidth(m)) / 2, y + listH / 2 - 7, m, col::dim);
    return;
  }
  int s = equipSlotSel_;
  int worn = ci.equip[s] ? ci.items[ci.equip[s] - 1] : 0;
  int wornStr = worn ? g_.itemInfo(worn).strength : 0;
  int ry = y + 4, n = 0;
  for (int k = 0; k < kInvSlots; k++) {
    int id = ci.items[k];
    if (!id) continue;
    ItemInfo it = g_.itemInfo(id);
    if (slotOf(it) != s || !(it.who & (1 << (memberId - 1)))) continue;
    bool isWorn = ci.equip[s] == k + 1;
    if (ry + 24 > y + listH) break;
    c.panel(6, ry, c.w() - 12, 24, isWorn ? col::bg2 : kWin, isWorn ? col::dim : kWinBorder);
    c.blit(itemIcon(g_, id), 12, ry + 4);
    c.text(34, ry + 5, g_.itemName(id), isWorn ? col::dim : kWinText);
    int d = it.strength - wornStr;
    std::string t = isWorn ? "worn" : d == 0 ? "same" : fmt("%+d", d);
    c.text(c.w() - 16 - c.textWidth(t), ry + 5, t, isWorn ? col::dim : d > 0 ? col::ok : d < 0 ? col::hpLow : col::dim);
    if (!isWorn && !equipBusy_) hit(6, ry, c.w() - 12, 24, HEquipPick, k);
    ry += 27; n++;
  }
  if (worn && ry + 24 <= y + listH) {
    c.panel(6, ry, c.w() - 12, 24, kWin, kWinBorder);
    c.text(34, ry + 5, "Take it off", kWinText);
    if (!equipBusy_) hit(6, ry, c.w() - 12, 24, HEquipPick, 100);
    n++;
  }
  if (!n) {
    std::string m = fmt("Nothing in %s's bag fits this slot.", ci.name.c_str());
    c.text((c.w() - c.textWidth(m)) / 2, y + listH / 2 - 7, m, col::dim);
  }
}
// The one control layout, shown on the device so it is always discoverable.
// Settings > Controls: the Thor's lower half drawn to scale (from its published size and
// product photos: 150 x 94 mm; left stick above the d-pad, ABXY above the right stick,
// Select / Start by the front corners, two buttons on the front tab, shoulders at the
// back corners), each control labelled with what it does in this game.
void BottomUI::drawControls(Canvas& c) {
  int top = kContentY + 24;
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  const bool modern = settings_.modernControls;
  c.text(12, top + 4, modern ? "Modern controls" : "Classic controls", col::accent);
  std::string sw = "Switch in Options";
  c.text(c.w() - 12 - c.textWidth(sw), top + 4, sw, col::dim);
  // millimetres on the device -> pixels here (x right, y towards the hinge)
  const double s = 1.18;
  const int cx = c.w() / 2, baseTop = top + 74, baseH = (int)(94 * s), baseW = (int)(150 * s);
  auto X = [&](double mm) { return cx + (int)std::lround(mm * s); };
  auto Y = [&](double mm) { return baseTop + (int)std::lround((47 - mm) * s); };
  auto disc = [&](int x0, int y0, int r, uint32_t col) {
    for (int dy = -r; dy <= r; dy++) {
      int w = (int)std::sqrt((double)(r * r - dy * dy) + 0.3);
      c.fill(x0 - w, y0 + dy, 2 * w + 1, 1, col);
    }
  };
  // Drawn like one of the game's sprites: flat pastel colours, a heavy dark outline and a
  // single highlight on each part, with a drop shadow under the whole thing.
  const uint32_t ink = 0x1c1428, shadow = 0x15122a, body = 0xd9d0bd, bodyHi = 0xf2ecdc, bodyLo = 0xb3a993;
  const uint32_t key = 0x4c4868, keyHi = 0x8a86b0, stickRing = 0x9f8fe0, scr = 0x1b1734;
  auto inkRect = [&](int x, int y, int w, int h, int r, uint32_t fill) {
    c.roundFill(x - 2, y - 2, w + 4, h + 4, r + 2, ink);
    c.roundFill(x, y, w, h, r, fill);
  };
  auto button = [&](int x0, int y0, int r, uint32_t fill, uint32_t hi) {
    disc(x0, y0, r + 2, ink);
    disc(x0, y0, r, fill);
    if (r >= 3) disc(x0 - r / 3, y0 - r / 3, std::max(1, r / 3), hi);
    else c.fill(x0 - 1, y0 - 1, 1, 1, hi);
  };
  const int bx0 = cx - baseW / 2;
  // shadow
  c.roundFill(bx0 + 5, baseTop - 22 + 5, baseW, baseH + 22, 10, shadow);
  // shoulders (L2 behind L1) at the back corners
  for (int sd = -1; sd <= 1; sd += 2) {
    inkRect(X(sd * 61.0) - 14, baseTop - 9, 28, 10, 3, key);
    inkRect(X(sd * 61.0) - 12, baseTop - 4, 24, 6, 2, keyHi);
  }
  // the lid, open, with the bottom of the top screen in view
  inkRect(bx0, baseTop - 24, baseW, 22, 6, body);
  c.fill(bx0 + 3, baseTop - 22, baseW - 6, 2, bodyHi);
  inkRect(cx - (int)(132.8 * s / 2), baseTop - 19, (int)(132.8 * s), 12, 1, scr);
  c.text(cx - c.textWidth("top screen") / 2, baseTop - 20, "top screen", 0x6a64a0);
  // hinge
  inkRect(bx0 + 8, baseTop - 4, baseW - 16, 5, 2, bodyLo);
  // the base: body, a lighter face, a shade along the front edge
  inkRect(bx0, baseTop, baseW, baseH, 9, body);
  c.roundFill(bx0 + 3, baseTop + 3, baseW - 6, 3, 1, bodyHi);
  c.fill(bx0 + 8, baseTop + baseH - 6, baseW - 16, 4, bodyLo);
  // lower screen
  int bw = (int)(75.1 * s), bh = (int)(65.4 * s), bx = X(0) - bw / 2, by = Y(-6.5) - bh / 2;
  inkRect(bx, by, bw, bh, 2, scr);
  c.fill(bx + 3, by + 3, 10, 2, 0x3a3268);   // glint
  c.fill(bx + 3, by + 3, 2, 8, 0x3a3268);
  c.text(bx + (bw - c.textWidth("this screen")) / 2, by + bh / 2 - 6, "this screen", 0x6a64a0);
  // speaker grilles by the front corners (under the right stick's ring)
  for (int sd = -1; sd <= 1; sd += 2)
    for (int k = 0; k < 3; k++) c.fill(X(sd * 63.0) - 6, Y(-33) - 2 + k * 2, 12, 1, bodyLo);
  // sticks, with their light rings
  for (auto st : {std::pair<double, double>{-57, 18}, {57, -27}}) {
    int x0 = X(st.first), y0 = Y(st.second);
    disc(x0, y0, (int)(10.8 * s) + 2, ink);
    disc(x0, y0, (int)(10.8 * s), stickRing);
    disc(x0, y0, (int)(9.0 * s), ink);
    button(x0, y0, (int)(7.0 * s), key, keyHi);
  }
  // d-pad: a plus with one outline
  {
    int x0 = X(-57), y0 = Y(-9.5), L = (int)(9.75 * s), W = (int)(3.3 * s);
    c.fill(x0 - L - 2, y0 - W - 2, 2 * L + 4, 2 * W + 4, ink);
    c.fill(x0 - W - 2, y0 - L - 2, 2 * W + 4, 2 * L + 4, ink);
    c.fill(x0 - L, y0 - W, 2 * L, 2 * W, key);
    c.fill(x0 - W, y0 - L, 2 * W, 2 * L, key);
    c.fill(x0 - W + 1, y0 - L + 1, 2 * W - 2, 2, keyHi);
    c.fill(x0 - L + 1, y0 - W + 1, 2, 2 * W - 2, keyHi);
    disc(x0, y0, 1, ink);
  }
  // ABXY
  const double ax = 57, ay = 6, o = 7.2;
  struct Face { const char* n; double x, y; } faces[] = {{"Y", ax - o, ay}, {"A", ax + o, ay}, {"X", ax, ay + o}, {"B", ax, ay - o}};
  for (auto& f : faces) button(X(f.x), Y(f.y), (int)(3.4 * s), key, keyHi);
  // Select / Start, speaker grilles, the front tab with its two buttons
  for (int sd = -1; sd <= 1; sd += 2) {
    button(X(sd * 47.5), Y(-33), 2, key, keyHi);
  }
  inkRect(X(-30), Y(-38), (int)(60 * s), (int)(9 * s) - 2, 3, bodyHi);
  c.text(X(0) - c.textWidth("AYN") / 2, Y(-38), "AYN", 0x8a8070);
  for (int sd = -1; sd <= 1; sd += 2) button(X(sd * 23.0), Y(-42) - 1, 2, key, keyHi);

  // labels: what each control does, with a line to it
  struct Call { int side; const char* key; const char* what; int tx, ty; };
  std::vector<Call> calls;
  auto add = [&](int side, const char* key, const char* what, int tx, int ty) { calls.push_back({side, key, what, tx, ty}); };
  add(-1, "L2", "Previous tab", X(-61) - 8, baseTop - 1);
  add(-1, "L1", modern ? "Auto-run" : "Talk / check", X(-61) + 4, baseTop - 4);
  add(-1, "Left stick", "Move; click: back a page", X(-57) - (int)(10.8 * s), Y(18));
  add(-1, "D-pad", "Move", X(-57) - (int)(9.75 * s), Y(-9.5));
  add(-1, "Select", modern ? "Party HP and money" : "As on the SNES pad", X(-47.5), Y(-33));
  add(-1, "Back (twice)", "Quit", X(-23), Y(-42));
  add(1, "R2", "Next tab", X(61) + 8, baseTop - 1);
  add(1, "R1", modern ? "Hold: fast-forward" : "Bicycle bell", X(61) - 4, baseTop - 4);
  add(1, "X", modern ? "Map tab" : "Town map", X(ax), Y(ay + o));
  add(1, "A", modern ? "Talk, check; confirm" : "Menu; confirm", X(ax + o), Y(ay));
  add(1, "Y", modern ? "Bicycle on / off" : "Talk / check", X(ax - o), Y(ay));
  add(1, "B", modern ? "Back; hold to run" : "Back; party HP", X(ax), Y(ay - o));
  add(1, "Right stick", "Scroll; click: next page", X(57) + (int)(10.8 * s), Y(-27));
  add(1, "Start", modern ? "Menu" : "As on the SNES pad", X(47.5), Y(-33));
  const int colW = cx - baseW / 2 - 10;
  for (int side = -1; side <= 1; side += 2) {
    std::vector<Call*> list;
    for (auto& k : calls) if (k.side == side) list.push_back(&k);
    std::sort(list.begin(), list.end(), [](Call* a, Call* b) { return a->ty < b->ty; });
    int n = (int)list.size(), y0 = top + 22, y1 = c.h() - 38;
    for (int i = 0; i < n; i++) {
      Call& k = *list[i];
      int ly = y0 + (y1 - y0 - 24) * i / std::max(1, n - 1);   // two lines each, spread down the side
      int tx = side < 0 ? 8 : c.w() - 8 - colW;
      c.setClip(tx, ly, tx + colW, ly + 28);
      int kw = c.textWidth(k.key), ww = c.textWidth(k.what);
      c.text(side < 0 ? tx : tx + colW - kw, ly, k.key, col::text);
      c.text(side < 0 ? tx : tx + colW - ww, ly + 12, k.what, col::dim);
      c.resetClip();
      // leader: across from the label's first line, then to the control
      int mw = std::min(colW, std::max(kw, ww));   // from beside the wider line: clear of its own words
      int sx = side < 0 ? tx + mw + 4 : tx + colW - mw - 5, sy = ly + 7;
      int ex = k.tx, ey = k.ty, steps = std::max(std::abs(ex - sx), std::abs(ey - sy));
      for (int t = 0; t <= steps; t += 2) c.fill(sx + (ex - sx) * t / std::max(1, steps), sy + (ey - sy) * t / std::max(1, steps), 1, 1, col::accent);
      disc(ex, ey, 2, 0x1c1428);
      disc(ex, ey, 1, col::accent);
    }
  }
  std::string foot = "Touch this screen for everything else.";
  c.text(cx - c.textWidth(foot) / 2, c.h() - 22, foot, col::dim);
}

// ---- map --------------------------------------------------------------------
// Whose place a building is: a point inside it (where a door from outside leads, world
// pixels). Each was checked by walking in; a building not listed is named after its area
// when that has a name (caves, dungeons), else just "Indoors".
struct KnownBuilding { int x, y; const char* name; };
static const KnownBuilding kBuildings[] = {
    {7784, 336, "Ness's house"},
    {7360, 872, "Pokey's house"},
    {7560, 1232, "Lier's house"},
    {7904, 1512, "Drugstore"},
    {7648, 488, "Burger shop"},
    {7968, 712, "Arcade"},
    {7360, 1384, "Bakery"},
    {8160, 1512, "Hotel"},
    {7200, 392, "Police station"},
};
static std::string buildingName(const IndoorPlan& p) {
  for (const auto& b : kBuildings)
    if (p.contains(b.x, b.y)) return b.name;
  return "";
}

static const uint32_t kRoomEdge = 0xd84848, kDoorLine = 0x58a8ff;   // floor plans: room outlines, doors
static const int kWorldW = 8192, kWorldH = 10240;   // the game's whole map, in world pixels
static const double kZoom[4] = {0.5, 1, 2, 3};   // canvas pixels per map pixel (1 map px = 4 world px)

// A full-width footer while it has something to say (the tip, a chosen flag's mission);
// otherwise the map reaches the edge and the buttons sit in a small box in its corner.
// The tapped flag's mission while it is still open (finished, or from another playthrough
// after a load: no longer shown).
const Objective* BottomUI::mapSelObj() const {
  if (mapSel_.empty() || !t_.unlocked.count(mapSel_) || t_.done.count(mapSel_)) return nullptr;
  for (auto& ch : guide_.chapters()) for (auto& ob : ch.objs) if (ob.id == mapSel_) return &ob;
  return nullptr;
}

int BottomUI::mapFoot() const {
  if (!settings_.mapHintDone) return 30;
  return mapSelObj() ? 30 : 0;
}

// Purple fog over the parts of the map not explored yet: two layers of soft noise, fixed
// to the world (it pans and zooms with the map) and drifting slowly. Worked out once per
// 2x2 block, and only on unexplored pixels.
void BottomUI::drawFog(Canvas& c, int top, int bottom, double cmx, double cmy, double z, uint64_t frame) {
  static uint8_t grid[64 * 64];
  static bool made = false;
  if (!made) { uint32_t s = 0x9e3779b9u; for (auto& g : grid) { s = s * 1664525u + 1013904223u; g = (uint8_t)(s >> 24); } made = true; }
  auto noise = [&](double x, double y) {   // smooth value noise, 0..1, repeating every 64
    double fx = std::floor(x), fy = std::floor(y);
    int ix = (int)fx & 63, iy = (int)fy & 63, jx = (ix + 1) & 63, jy = (iy + 1) & 63;
    double tx = x - fx, ty = y - fy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    double a = grid[iy * 64 + ix] + (grid[iy * 64 + jx] - grid[iy * 64 + ix]) * tx;
    double b = grid[jy * 64 + ix] + (grid[jy * 64 + jx] - grid[jy * 64 + ix]) * tx;
    return (a + (b - a) * ty) / 255.0;
  };
  auto mix = [](uint32_t p, uint32_t q, double t) {
    auto ch = [&](int s) { int u = p >> s & 255, v = q >> s & 255; return (uint32_t)(u + (v - u) * t) << s; };
    return ch(16) | ch(8) | ch(0);
  };
  const int w = c.w(), midX = w / 2, midY = top + (bottom - top) / 2;
  const double t = (double)(frame / 6 * 6);   // ten steps a second: too slow a drift to see steps, and the screen is resent less
  uint32_t* px = c.pixels();
  for (int y = top; y < bottom; y += 2)
    for (int x = 0; x < w; x += 2) {
      const uint8_t* m0 = &mapFog_[(size_t)(y - top) * w + x];
      bool down = y + 1 < bottom, right = x + 1 < w;
      if (!(m0[0] | (right && m0[1]) | (down && m0[w]) | (down && right && m0[w + 1]))) continue;
      double mx = cmx + (x + 1 - midX) / z, my = cmy + (y + 1 - midY) / z;   // map pixels
      double f = 0.62 * noise(mx / 44.0 + t * 0.0013, my / 44.0 + t * 0.0006)
               + 0.38 * noise(mx / 17.0 - t * 0.0024 + 17.3, my / 17.0 + t * 0.0016 + 5.1);
      f = std::clamp((f - 0.22) / 0.62, 0.0, 1.0);
      uint32_t col = f < 0.7 ? mix(0x140a22, 0x34195a, f / 0.7) : mix(0x34195a, 0x6a46a0, (f - 0.7) / 0.3);
      uint32_t* p = px + (size_t)y * w + x;
      if (m0[0]) p[0] = col;
      if (right && m0[1]) p[1] = col;
      if (down && m0[w]) p[w] = col;
      if (down && right && m0[w + 1]) p[w + 1] = col;
    }
}

void BottomUI::drawMap(Canvas& c, uint64_t frame) {
  const int top = kContentY, foot = mapFoot(), bottom = c.h() - foot;
  const int w = c.w(), h = bottom - top, midX = w / 2, midY = top + h / 2;
  if (!wmap_ || wmap_->empty() || !inGame_ || !g_.partyMember(0)) {
    c.panel(30, 140, w - 60, 54, col::panel, col::border);
    std::string a = "Your map fills in as you explore.", b = "Walk around and it will draw itself here.";
    c.text((w - c.textWidth(a)) / 2, 148, a, col::text);
    c.text((w - c.textWidth(b)) / 2, 166, b, col::dim);
    return;
  }
  double z = kZoom[mapZoom_];
  wmap_->newPass();   // day or night may have changed since the last drawing
  // Indoors: only this building, its rooms stitched at their doors (see IndoorPlan).
  int ppx = g_.posX(), ppy = g_.posY();
  // Through a door the player jumps far and the game swaps indoor/outdoor a moment later:
  // rebuild at once on either, then often while it settles, so the plan is right from the
  // first frame (never the raw region where the game packs every building's rooms).
  bool jumped = std::abs(ppx - indoorPX_) > 64 || std::abs(ppy - indoorPY_) > 64;
  // (A mission's Map button keeps its view: a door gone through while the map was not
  // showing is old news, not a reason to snap back to the player.)
  const bool aimed = mapAimed_;
  mapAimed_ = false;
  if (jumped) { mapJumpAt_ = frame; if (!aimed) { mapFollow_ = true; mapPop_ = false; } }   // through a door: back on the player
  // A place seen before is known to be indoors or out at once, so its map is ready while
  // the game is still dark and fades in with it. (A new place waits for the screen.)
  if (std::abs(ppx - sceneX_) > 96 || std::abs(ppy - sceneY_) > 96) {
    int k = wmap_->kindAt(ppx / WorldMap::kScale, ppy / WorldMap::kScale);
    if (k == 1 || k == 2) { indoorScene_ = k == 1; sceneX_ = ppx; sceneY_ = ppy; }
  }
  bool settling = frame - mapJumpAt_ < 45;
  // (Otherwise only when the map has recorded something new, or now and then for day and
  // night: a big building takes a few milliseconds to lay out.)
  bool due = settling ? frame - indoorAt_ >= 3u : frame - indoorAt_ >= 30u && (wmap_->changes() != planChanges_ || frame - indoorAt_ >= 300u);
  if (jumped || indoorScene_ != indoorSceneWas_ || due) {
    if (indoorScene_) indoor_.build(*wmap_, g_, ppx, ppy); else indoor_ = IndoorPlan();
    planBuilds_++;
    indoorAt_ = frame; indoorPX_ = ppx; indoorPY_ = ppy; planChanges_ = wmap_->changes();
  }
  indoorSceneWas_ = indoorScene_;
  bool inside = indoorScene_ && indoor_.indoor();
  // Not ready yet: indoors with no plan, or through a door and the screen not read since
  // (the reading waits for the door's fade, which can take a second). The plain backdrop
  // for that moment rather than the wrong map. (Not forever: some scenes are never read.)
  bool stale = std::abs(ppx - sceneX_) > 96 || std::abs(ppy - sceneY_) > 96;
  // (A dark place too big to be rooms, like a large cave explored well, has no plan to
  // wait for: the outdoor map shows it.)
  bool open = indoorScene_ && !inside && indoor_.open();
  bool hold = (indoorScene_ && !inside && !open) || (stale && frame - mapJumpAt_ < 300);
  mapKind_ = hold ? 0 : inside ? 1 : 2;
  if (indoorScene_ != indoorSceneWas2_) { if (!aimed) mapFollow_ = true; indoorSceneWas2_ = indoorScene_; }
  // While it settles, the last picture stays up (where the player just was) rather than a
  // blank: the new map replaces it in one step once it is ready.
  // The map fades with the top screen: down as the game fades out through a door, dark
  // while the new place is not ready (even if the game is already fading back in), then up
  // again once it is, a little behind the game at most, never brighter than it.
  // Except between rooms of one building: as the fade starts, the door the player is at
  // leads into this same plan, so the map stays lit and nothing changes but the marker.
  if (topBright_ < 15 && fadeWas_ >= 15) {
    mapStay_ = false;
    if (inside) {
      int best = 40 * 40;
      for (const auto& d : g_.doorLinks()) {
        int dd = (d.sx - ppx) * (d.sx - ppx) + (d.sy - ppy) * (d.sy - ppy);
        if (dd < best) { best = dd; mapStay_ = indoor_.reaches(d.dx, d.dy); }
      }
    }
  }
  if (topBright_ >= 15 && !hold) mapStay_ = false;
  fadeWas_ = topBright_;
  if (mapStay_) mapDim_ = 0;
  else {
    int dimTop = (15 - std::clamp(topBright_, 0, 15)) * 256 / 15;
    mapDim_ = hold ? std::max(mapDim_, dimTop) : std::max(dimTop, mapDim_ - 26);
  }
  if (hold && (int)mapFrozen_.size() == (bottom - top) * w) {
    c.pasteRows(top, mapFrozen_);
    if (mapDim_ > 0) c.blendRows(top, bottom, col::bg, mapDim_);
    drawMapFooter(c);
    return;
  }
  // A world position as drawn: indoors, moved with its room on the floor plan.
  const int S = WorldMap::kScale;
  auto onMap = [&](int wx, int wy, int& ox, int& oy) {
    ox = wx; oy = wy;
    if (!inside) return true;
    int qx, qy;
    if (!indoor_.toPlan(wx / S, wy / S, qx, qy)) return false;
    ox = qx * S + wx % S; oy = qy * S + wy % S;
    return true;
  };
  int meX, meY;
  onMap(ppx, ppy, meX, meY);
  if (mapFollow_) {   // indoors the whole building is in view; outdoors, follow the player
    if (inside) { mapCX_ = indoor_.centreX() * S; mapCY_ = indoor_.centreY() * S; }
    else { mapCX_ = meX; mapCY_ = meY; }
  }
  double cmx = mapCX_ / WorldMap::kScale, cmy = mapCY_ / WorldMap::kScale;   // centre in map pixels
  // the explored map; unseen places stay as the dark checkerboard. Drawn again only when
  // something it shows has changed (indoors the plan stands still: the same picture).
  const std::array<double, 10> cacheKey = {inside ? 1.0 : 0.0, hold ? 1.0 : 0.0, cmx, cmy, z, (double)top, (double)bottom, (double)w,
                                           (double)planBuilds_, inside ? 0.0 : (double)wmap_->changes() + 4294967296.0 * (double)(frame / 60)};
  bool cached = cacheKey == mapCacheKey_ && (int)mapCache_.size() == (bottom - top) * w;
  if (cached) c.pasteRows(top, mapCache_);
  else {
  mapFog_.assign((size_t)(bottom - top) * w, 0);
  for (int y = top; y < bottom; y++) {
    int my = (int)std::floor(cmy + (y - midY) / z);
    for (int x = 0; x < w; x++) {
      int mx = (int)std::floor(cmx + (x - midX) / z);
      int32_t v = hold ? -1 : inside ? indoor_.at(mx, my) : wmap_->at(mx, my);
      bool beyond = !inside && (mx < 0 || my < 0 || mx >= kWorldW / S || my >= kWorldH / S);
      bool chk = ((x >> 4) + (y >> 4)) & 1;
      if (v < 0 && inside) {   // a red line round each room, just outside its edge
        auto room = [&](int dx, int dy) {
          return indoor_.at((int)std::floor(cmx + (x + dx - midX) / z), (int)std::floor(cmy + (y + dy - midY) / z)) >= 0;
        };
        if (room(1, 0) || room(-1, 0) || room(0, 1) || room(0, -1)) { c.fill(x, y, 1, 1, kRoomEdge); continue; }
      }
      if (v < 0 && !beyond && !inside) mapFog_[(size_t)(y - top) * w + x] = 1;
      c.fill(x, y, 1, 1, v >= 0 ? (uint32_t)v : beyond ? (chk ? 0x2c1424 : 0x24101c) : chk ? col::bg2 : col::bg);
    }
  }
  // The end of the world: a red line where the map stops, so you can tell you can go no further.
  if (!inside) {
    int x0 = midX + (int)std::lround((0 - cmx) * z), x1 = midX + (int)std::lround((kWorldW / S - cmx) * z);
    int y0 = midY + (int)std::lround((0 - cmy) * z), y1 = midY + (int)std::lround((kWorldH / S - cmy) * z);
    const uint32_t red = 0xe04848;
    int ya = std::max(top, y0 - 2), yb = std::min(bottom, y1 + 2);
    int xa = std::max(0, x0 - 2), xb = std::min(w, x1 + 2);
    if (x0 - 2 >= 0 && x0 < w && yb > ya) c.fill(x0 - 2, ya, 2, yb - ya, red);
    if (x1 >= 0 && x1 + 2 <= w && yb > ya) c.fill(x1, ya, 2, yb - ya, red);
    if (y0 - 2 >= top && y0 < bottom && xb > xa) c.fill(xa, y0 - 2, xb - xa, 2, red);
    if (y1 >= top && y1 + 2 <= bottom && xb > xa) c.fill(xa, y1, xb - xa, 2, red);
  }
  c.copyRows(top, bottom, mapCache_);
  mapCacheKey_ = cacheKey;
  }
  if (!inside && (int)mapFog_.size() == (bottom - top) * w) drawFog(c, top, bottom, cmx, cmy, z, frame);
  auto toCanvas = [&](int wx, int wy, int& x, int& y) {
    x = midX + (int)std::lround((wx / (double)WorldMap::kScale - cmx) * z);
    y = midY + (int)std::lround((wy / (double)WorldMap::kScale - cmy) * z);
  };
  c.setClip(0, top, w, bottom);
  // Doors found: a short blue bar where each one is (a door is about four map pixels wide).
  if (inside) {
    int th = std::max(2, (int)std::lround(z));
    int half = std::max(3, (int)std::lround(2 * z));
    for (const auto& d : indoor_.doorMarks()) {
      int x = midX + (int)std::lround((d.x + 0.5 - cmx) * z), y = midY + (int)std::lround((d.y + 0.5 - cmy) * z);
      // along its wall: level, either 45-degree slant, or upright
      int ux = d.slant == 2 ? 0 : 1, uy = d.slant == 2 ? 1 : d.slant == 1 ? -1 : d.slant == -1 ? 1 : 0;
      int len = d.slant == 1 || d.slant == -1 ? half * 3 / 4 : half;   // the same length on a slant
      for (int pass = 0; pass < 2; pass++) {   // a dark rim so it reads on any floor, then the bar
        int t = pass ? th : th + 2;
        for (int i = -len; i <= len; i++)
          c.fill(x + ux * i - t / 2, y + uy * i - t / 2, t, t, pass ? kDoorLine : 0x101830);
      }
    }
  }
  // Flags: where to go for each active mission. Indoor destinations resolve to the
  // building entrance while you are elsewhere; off-screen flags become edge arrows.
  pinIds_.clear();
  pinPos_.clear();
  for (auto& ch : guide_.chapters())
    for (auto& o : ch.objs) {
      if (o.at.empty() || !t_.unlocked.count(o.id) || t_.done.count(o.id)) continue;
      // one flag per mission: its current step's place when that has one, else the mission's
      if (o.step() && guide_.currentStep(o.parent, t_) != &o) continue;
      if (!o.step()) if (const Objective* cs = guide_.currentStep(o.id, t_)) if (!cs->at.empty()) continue;
      auto& chains = destCache_[o.id];
      // mission places are outdoor spots (building doors, cave mouths, town centres)
      if (chains.empty()) for (auto& p : o.at) chains.push_back({p});
      for (auto& chain : chains) {
        // the step of the route closest to where the player is now
        std::pair<int, int> best = chain[0];
        long bestD = -1;
        for (auto& p : chain) {
          long dx = p.first - g_.posX(), dy = p.second - g_.posY(), d = dx * dx + dy * dy;
          if (bestD < 0 || d < bestD) { bestD = d; best = p; }
        }
        // Indoors the map shows only this building: a goal elsewhere has no place on it.
        int fwx, fwy;
        if (!onMap(best.first, best.second, fwx, fwy)) continue;
        int x, y;
        toCanvas(fwx, fwy, x, y);
        bool sel = o.id == mapSel_;
        uint32_t fc = o.side ? col::sideC : col::mainC;
        pinIds_.push_back(o.id);
        pinPos_.push_back(best);
        int idx = (int)pinIds_.size() - 1;
        if (x >= 6 && x < w - 6 && y >= top + 20 && y < bottom - 2) {
          int bob = (int)((frame / 10) % 4 == 0);
          c.fill(x, y - 18 - bob, 2, 18, 0x281c30);                                     // pole
          for (int i = 0; i < 7; i++) c.fill(x + 2, y - 18 - bob + i, 12 - i * 2 + (sel ? 3 : 0), 1, fc);   // pennant
          c.fill(x - 3, y - 1, 8, 2, 0x281c30);                                        // base
          if (sel) c.frame(x - 5, y - 23, 22, 26, col::accent);
          hit(x - 10, y - 26, 28, 32, HPin, idx);
        } else {
          // arrow on the edge of the view, pointing the way
          double ang = std::atan2(y - midY, x - midX);
          double ex = std::cos(ang), ey = std::sin(ang);
          double t = std::min((w / 2 - 12) / std::max(1e-6, std::fabs(ex)), (h / 2 - 12) / std::max(1e-6, std::fabs(ey)));
          int ax = midX + (int)(ex * t), ay = midY + (int)(ey * t);
          for (int i = 0; i < 9; i++)
            for (int j = -(8 - i) / 2; j <= (8 - i) / 2; j++) {   // its point at the edge, toward the flag
              double bx = ex * (i - 8), by = ey * (i - 8);
              c.fill(ax + (int)std::lround(bx - ey * j), ay + (int)std::lround(by + ex * j), 2, 2, fc);
            }
          if (sel) c.frame(ax - 10, ay - 10, 20, 20, col::accent);
          hit(ax - 12, ay - 12, 24, 24, HPin, idx);
        }
      }
    }
  // the player: lead character's sprite with a pulsing ring
  // unexplored rooms of this building: a "?" on each
  if (inside)
    for (const auto& b : indoor_.unknown()) {
      int bx, by;
      toCanvas((b.x + b.w / 2) * S, (b.y + b.h / 2) * S, bx, by);
      c.text(bx - c.textWidth("?") / 2, by - 6, "?", IndoorPlan::kUnknownEdge + 0x303030);
    }
  int px, py;
  toCanvas(meX, meY, px, py);
  int r = 9 + (int)((frame / 6) % 6);
  for (int a = 0; a < 48; a++) {
    double t = a * 3.14159265 / 24;
    c.fill(px + (int)(std::cos(t) * r), py - 8 + (int)(std::sin(t) * r * 0.6), 1, 1, col::accent);
  }
  const Image& sp = g_.sprite(heroSprite(g_.partyMember(0)), 2, (int)((frame / 14) & 1));
  c.blit(sp, px - sp.w / 2, py - sp.h);
  c.resetClip();
  // Where this is: indoors, whose building (or the cave or dungeon); outdoors, the town or
  // road the player is walking in (see areas.h). The area goes by the player's position
  // alone, so it shows even while the map waits for a floor plan (dark caves). Outdoors with
  // the view moved away (dragged, or a mission's Map button), the place in the middle of it.
  std::string name = inside ? buildingName(indoor_) : std::string();
  if (name.empty() && !inside && !mapFollow_) name = areaName(g_, (int)mapCX_, (int)mapCY_);
  if (name.empty()) name = areaName(g_, ppx, ppy);
  if (name.empty() && inside) name = "Indoors";
  if (!name.empty()) {
    int bw = c.textWidth(name) + 20;
    c.panel(6, top + 6, bw, 22, col::panel, col::accent);
    c.text(16, top + 11, name, col::accent);
  }
  c.copyRows(top, bottom, mapFrozen_);
  if (mapDim_ > 0) c.blendRows(top, bottom, col::bg, mapDim_);
  drawMapFooter(c);
}

void BottomUI::drawMapFooter(Canvas& c) {
  const int top = kContentY, foot = mapFoot(), bottom = c.h() - foot;
  const int w = c.w(), h = bottom - top;
  // footer: the selected mission's line, or the first-time tip with its OK; zoom, recentre
  int btnY = bottom + 4;
  if (foot) c.panel(0, bottom, w, foot, col::panel, col::border);
  else {   // just the buttons, in the corner away from the tabs (the canvas is turned over
           // when the tabs are at the bottom: drawn at the top, they end up at the top)
    int bw = 116, bh = 30, by = settings_.tabsBottom ? top : c.h() - bh;
    c.panel(w - bw, by, bw, bh, col::panel, col::border);
    btnY = by + 4;
  }
  const Objective* selObj = mapSelObj();
  bool tip = !selObj && !settings_.mapHintDone;
  int textRight = w - 116 - (tip ? 42 : 0);
  c.setClip(4, bottom, textRight, c.h());
  if (selObj) c.text(8, bottom + 7, selObj->text, col::text);
  else if (tip) c.text(8, bottom + 7, "Flags show where to go. Tap one to see the mission.", col::dim);
  c.resetClip();
  if (tip) {
    int bx = w - 152, by = bottom + 4;
    c.panel(bx, by, 36, 22, col::panelHi, col::accent);
    c.text(bx + (36 - c.textWidth("OK")) / 2, by + 3, "OK", col::accent);
    hit(bx, by, 36, 22, HMapHintOk, 0);
  }
  struct B { const char* l; int kind, arg; } btn[3] = {{"-", HZoom, -1}, {"+", HZoom, 1}, {"Me", HRecenter, 0}};
  for (int i = 0; i < 3; i++) {
    int bx = w - 110 + i * 36, by = btnY;
    bool on = btn[i].kind == HRecenter && mapFollow_;
    c.panel(bx, by, 32, 22, on ? col::panelHi : col::panel, col::accent);
    c.text(bx + (32 - c.textWidth(btn[i].l)) / 2, by + 3, btn[i].l, col::accent);
    hit(bx, by, 32, 22, btn[i].kind, btn[i].arg);
  }
  // Travel: once Ness knows Teleport and a destination is open, a button at the map's top
  // right lists them.
  bool canTravel = false;
  if (g_.teleportKnown())
    for (auto& d : g_.teleportDests()) canTravel = canTravel || g_.eventFlag(d.flag);
  if (canTravel && !mapPop_) {
    // under the corner buttons when those are up here too
    int bw = c.textWidth("Travel") + 20, bx = w - bw - 6, by = top + 6 + (!foot && settings_.tabsBottom ? 30 : 0);
    c.panel(bx, by, bw, 22, travelOpen_ ? col::panelHi : col::panel, col::sideC);
    c.text(bx + 10, by + 3, "Travel", col::sideC);
    hit(bx - 4, by - 4, bw + 8, 30, HTravel, 1);
  } else travelOpen_ = false;
  if (travelOpen_) { drawTravel(c); return; }
  // A tapped flag's mission, as a card over the map (the choice pop-up's look): what it is
  // and what to do, nothing more. OK, or a tap anywhere on the map, puts it away.
  if (mapPop_ && selObj) {
    const Objective* main = selObj;
    if (selObj->step()) for (auto& ch : guide_.chapters()) for (auto& ob : ch.objs) if (ob.id == selObj->parent) main = &ob;
    c.setClip(0, top, w, bottom);
    c.blendAll(0x000000, 110);
    c.resetClip();
    hit(0, top, w, h, HMapPopClose, 0);
    const int cw = std::min(w - 40, 330), pad = 14;
    std::string kind = main->side ? "Side mission" : "Main mission";
    const std::string& title = main->title.empty() ? selObj->text : main->title;
    bool sameText = selObj->text == title;
    int titleH = std::min(2, c.textWrap(0, 0, cw - 2 * pad, title, 0, false, 14)) * 14;
    int textH = sameText ? 0 : std::min(5, c.textWrap(0, 0, cw - 2 * pad, selObj->text, 0, false, 14)) * 14;
    const int bh = 32;
    int ch = pad + 14 + 4 + titleH + (textH ? 6 + textH : 0) + 12 + bh + pad;
    int cx = (w - cw) / 2, cy = top + std::max(4, (h - ch) / 2);
    c.panel(cx, cy, cw, ch, col::bg, col::accent);
    int y = cy + pad;
    c.text(cx + pad, y, kind, main->side ? col::sideC : col::mainC);
    y += 18;
    c.setClip(cx + pad, y, cx + cw - pad, y + titleH);
    c.textWrap(cx + pad, y, cw - 2 * pad, title, col::accent, true, 14);
    c.resetClip();
    y += titleH;
    if (textH) {
      y += 6;
      c.setClip(cx + pad, y, cx + cw - pad, y + textH);
      c.textWrap(cx + pad, y, cw - 2 * pad, selObj->text, col::text, true, 14);
      c.resetClip();
      y += textH;
    }
    y += 12;
    int bw = 96, bx = cx + (cw - bw) / 2;
    c.panel(bx, y, bw, bh, col::panelHi, col::accent);
    c.text(bx + (bw - c.textWidth("OK", 2)) / 2, y + (bh - 26) / 2, "OK", col::accent, 2);
    hit(cx, cy, cw, ch, HMapPopClose, -1);   // taps on the card itself do nothing...
    hit(bx, y, bw, bh, HMapPopClose, 0);     // ...but its OK
  }
}

// Adventure: the missions first (the default page), then the photo album, the Sound
// Stone's melodies and the player's own journal.
void BottomUI::drawAdventure(Canvas& c) {
  static const char* pages[4] = {"Missions", "Album", "Sound Stone", "Journal"};
  if (advPage_ < 0 || advPage_ > 3) advPage_ = 0;
  for (int i = 0; i < 4; i++) {
    int w = (c.w() - 4) / 4 - 3, x = 2 + i * (w + 3), y = kContentY;
    bool sel = i == advPage_;
    c.panel(x, y, w, 20, sel ? col::panelHi : col::panel, sel ? col::accent : col::dim);
    c.text(x + (w - c.textWidth(pages[i])) / 2, y + 2, pages[i], sel ? col::accent : col::text);
    hit(x, y, w, 22, HAdvPage, i);
  }
  int y = kContentY + 24;
  if (advPage_ == 1) drawAlbum(c, y);
  else if (advPage_ == 2) drawMelodies(c, y);
  else if (advPage_ == 3) drawJournal(c, y);
  else drawMissions(c, y);
}

void BottomUI::drawMissions(Canvas& c, int y) {
  const auto& chs = guide_.chapters();
  int cur = guide_.currentChapter(t_);
  int ci = advChapter_ < 0 ? cur : std::min(advChapter_, cur);   // never page past the story so far
  if (!guide_.chapterVisible(ci, t_)) {
    c.panel(30, 140, c.w() - 60, 54, col::panel, col::border);
    std::string a = "Your adventure hasn't begun yet.", b = "Missions appear here as the game gives them to you.";
    c.text((c.w() - c.textWidth(a)) / 2, 148, a, col::text);
    c.text((c.w() - c.textWidth(b)) / 2, 166, b, col::dim);
    return;
  }
  const Chapter& ch = chs[ci];
  c.panel(2, y, c.w() - 4, 58, col::panel, col::border);
  bool canPrev = ci > 0 && guide_.chapterVisible(ci - 1, t_), canNext = ci < cur;
  for (int i = 0; i < 9; i++) {  // the ROM font has no angle brackets, so draw the arrows
    c.fill(10 + i, y + 28 - i, 1, 1 + 2 * i, canPrev ? col::accent : col::dim);
    c.fill(c.w() - 11 - i, y + 28 - i, 1, 1 + 2 * i, canNext ? col::accent : col::dim);
  }
  hit(0, y, 34, 58, HChapPrev, 0);
  hit(c.w() - 34, y, 34, 58, HChapNext, 0);
  hit(34, y, c.w() - 68, 58, HChapAuto, 0);
  std::string head = fmt("Chapter %d", ci + 1);
  if (ci == cur) head += "  (you are here)";
  c.text(34, y + 3, head, ci == cur ? col::ok : col::dim);
  c.text(34, y + 16, ch.title, col::accent);
  int md = 0, mt = 0, sd = 0, st = 0;   // the whole chapter, including missions not yet revealed
  for (auto& o : ch.objs) {
    if (o.step()) continue;   // steps count towards their mission
    bool d = t_.done.count(o.id);
    if (o.side) { st++; sd += d; } else { mt++; md += d; }
  }
  std::string pr = st ? fmt("Main %d/%d   Side %d/%d", md, mt, sd, st) : fmt("Main %d/%d", md, mt);
  c.text(c.w() - 36 - c.textWidth(pr), y + 16, pr, col::text);
  c.textWrap(34, y + 30, c.w() - 70, ch.blurb, col::dim, true, 12);

  int top = y + 62, bottom = c.h() - 2;
  c.setClip(0, top, c.w(), bottom);
  int oy = top - advScroll_;
  bool nextShown = false;
  auto card = [&](size_t i) {
    const Objective& o = ch.objs[i];
    bool done = t_.done.count(o.id);
    bool fresh = !t_.seen.count(o.id) || visitFresh_.count(o.id);
    bool showHint = !o.hint.empty() && t_.hints.count(o.id);
    int tx = 34, tw = c.w() - tx - 10;
    int lines = c.textWrap(tx, 0, tw, o.text, 0, false);
    int hintLines = showHint ? c.textWrap(tx, 0, tw, "Hint: " + o.hint, 0, false) : 0;
    // its steps the game has given so far (later ones stay hidden), and the current one's hint
    std::vector<const Objective*> steps;
    for (auto* s : guide_.steps(o.id)) if (t_.unlocked.count(s->id) || done) steps.push_back(s);
    const Objective* curStep = done ? nullptr : guide_.currentStep(o.id, t_);
    int stepLines = 0;
    const int sx = tx + 14, sw = tw - 14;
    for (auto* s : steps) {
      if (!t_.unlocked.count(s->id)) continue;
      stepLines += c.textWrap(sx, 0, sw, s->text, 0, false);
      if (showHint && s == curStep && !s->hint.empty()) stepLines += c.textWrap(sx, 0, sw, "Hint: " + s->hint, 0, false);
    }
    int stepH = stepLines ? stepLines * 13 + 6 : 0;
    int h = std::max(30, 18 + lines * 13 + 4 + (hintLines ? hintLines * 13 + 4 : 0) + stepH);
    bool next = !done && !o.side && !nextShown && ci == cur;
    if (next) nextShown = true;
    if (oy + h > top && oy < bottom) {
      c.panel(2, oy, c.w() - 4, h - 2, next ? col::panelHi : col::panel, fresh ? col::accent : next ? col::accent : col::dim);
      c.fill(4, oy + 2, 3, h - 6, o.side ? col::sideC : col::mainC);
      // checkbox (tap to tick by hand)
      c.frame(12, oy + 6, 14, 14, done ? col::ok : col::border);
      if (done) { c.fill(15, oy + 9, 8, 8, col::ok); }
      // just the box and a margin round it, so a tap beside one of the steps below never
      // ticks the whole mission
      if (oy + 26 > top) hit(2, std::max(oy, top), 30, oy + 26 - std::max(oy, top), HCheck, (int)i);
      std::string tag = o.side ? "SIDE" : "MAIN";
      int ex = c.text(tx, oy + 2, tag, o.side ? col::sideC : col::mainC);
      // The title, then NEW/NEXT, kept clear of the Hint and Map buttons on the right.
      int right = c.w() - 10;
      if (!o.hint.empty() && !done) {
        right -= c.textWidth(showHint ? "Hide hint" : "Hint") + 18;
        if (!o.at.empty()) right -= c.textWidth("Map") + 18;
      }
      const char* badge = fresh ? "NEW" : next ? "NEXT" : nullptr;
      auto prog = done ? std::make_pair(0, 0) : guide_.progress(o, g_, t_);   // "3/8" for counting missions
      std::string progS = prog.second > 1 ? fmt("%d/%d", prog.first, prog.second) : std::string();
      if (!progS.empty()) { right -= c.textWidth(progS) + 8; c.text(right + 4, oy + 2, progS, col::sideC); }
      if (!o.title.empty()) {
        int room = right - (ex + 8) - (badge ? c.textWidth(badge) + 8 : 0);
        std::string t = o.title;
        if (c.textWidth(t) > room) {
          while (!t.empty() && c.textWidth(t + "...") > room) t.pop_back();
          while (!t.empty() && t.back() == ' ') t.pop_back();
          t += "...";
        }
        ex = c.text(ex + 8, oy + 2, t, done ? col::dim : col::text);
      }
      if (badge) ex = c.text(ex + 8, oy + 2, badge, col::accent);
      if (!o.hint.empty() && !done) {   // opt-in hint, so the mission text itself never spoils
        std::string hl = showHint ? "Hide hint" : "Hint";
        int hw = c.textWidth(hl) + 12, hx = c.w() - 10 - hw;
        if (!o.at.empty()) {   // show where to go on the Map tab
          int mw = c.textWidth("Map") + 12, mx = hx - mw - 6;
          c.panel(mx, oy + 2, mw, 15, col::panel, col::sideC);   // 15: room for the p's descender
          c.text(mx + 6, oy + 2, "Map", col::sideC);
          if (oy + 8 >= top) hit(mx - 4, std::max(oy, top), mw + 8, oy + 20 - std::max(oy, top), HShowOnMap, (int)i);   // not while scrolled out of sight
        }
        c.panel(hx, oy + 2, hw, 15, showHint ? col::panelHi : col::panel, col::accent);
        c.text(hx + 6, oy + 2, hl, col::accent);
        if (oy + 8 >= top) hit(hx - 6, std::max(oy, top), hw + 12, oy + 20 - std::max(oy, top), HHint, (int)i);
      }
      c.textWrap(tx, oy + 15, tw, o.text, done ? col::dim : 0xd2cee2);   // (a little softer than its title)
      if (showHint) c.textWrap(tx, oy + 15 + lines * 13 + 4, tw, "Hint: " + o.hint, 0xc8b878);
      if (stepLines) {   // the steps: ticked when done, the current one lit
        int y = oy + 15 + lines * 13 + 4 + (hintLines ? hintLines * 13 + 4 : 0);
        for (auto* s : steps) {
          if (!t_.unlocked.count(s->id)) continue;
          bool sd = done || t_.done.count(s->id);
          bool now = s == curStep;
          uint32_t mc = sd ? col::ok : now ? col::accent : col::dim;
          if (sd) { c.fill(tx + 1, y + 4, 2, 3, mc); c.fill(tx + 3, y + 6, 2, 2, mc); c.fill(tx + 5, y + 2, 2, 4, mc); c.fill(tx + 7, y + 1, 2, 2, mc); }
          else c.fill(tx + 2, y + 3, 5, 5, mc);
          bool sfresh = !t_.seen.count(s->id);
          int n = c.textWrap(sx, y, sw, s->text, sd ? col::dim : now ? col::text : col::dim);
          if (sfresh) { t_.seen.insert(s->id); t_.dirty = true; }
          y += n * 13;
          if (showHint && now && !s->hint.empty()) y += 13 * c.textWrap(sx, y, sw, "Hint: " + s->hint, 0xc8b878);
        }
      }
      if (fresh && t_.seen.insert(o.id).second) { visitFresh_.insert(o.id); t_.dirty = true; }   // NEW stays for this visit
    }
    oy += h;
  };
  // Active missions first, finished ones in their own section underneath. Steps are drawn
  // inside their mission's card; missions the game has not given yet stay hidden.
  std::vector<size_t> active, finished;
  for (size_t i = 0; i < ch.objs.size(); i++) {
    const Objective& o = ch.objs[i];
    if (o.step() || !t_.unlocked.count(o.id)) continue;
    auto kept = tickedHere_.find(o.id);   // ticked or unticked this visit: it keeps its place
    bool fin = kept != tickedHere_.end() ? kept->second : t_.done.count(o.id) > 0;
    (fin ? finished : active).push_back(i);
  }
  auto heading = [&](const std::string& t, uint32_t colr) {
    if (oy + 16 > top && oy < bottom) {
      int ex = c.text(8, oy + 1, t, colr);
      c.fill(ex + 6, oy + 8, c.w() - ex - 16, 1, 0x3a3458);
    }
    oy += 18;
  };
  heading(fmt("Active  %d", (int)active.size()), col::accent);
  if (active.empty()) {
    if (oy + 16 > top && oy < bottom) c.text(12, oy, "Nothing open right now: the game will hand you more.", col::dim);
    oy += 20;
  }
  for (size_t i : active) card(i);
  if (!finished.empty()) {
    oy += 6;
    heading(fmt("Completed  %d", (int)finished.size()), col::ok);
    for (size_t i : finished) card(i);
  }
  advMax_ = std::max(0, oy + advScroll_ - bottom + 4);
  advScroll_ = std::clamp(advScroll_, 0, advMax_);
  c.resetClip();
}

// A photo spot as the explored map shows it (map pixels around it, each scale x scale):
// for photos taken before the album kept them. Unseen map is near-black.
std::vector<uint32_t> BottomUI::mapPhoto(int spot, int w, int h, int scale, int* seenPct) const {
  std::vector<uint32_t> out((size_t)w * scale * h * scale, 0x101018);
  const auto& spots = g_.photoSpots();
  if (seenPct) *seenPct = 0;
  if (!wmap_ || spot < 0 || spot >= (int)spots.size()) return out;
  int seen = 0;
  wmap_->newPass();
  int mx0 = spots[spot].x / WorldMap::kScale - w / 2, my0 = spots[spot].y / WorldMap::kScale - h / 2;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      int32_t v = wmap_->at(mx0 + i, my0 + j);
      uint32_t p = v >= 0 ? (uint32_t)v : 0x101018;
      seen += v >= 0;
      for (int b = 0; b < scale; b++)
        for (int a = 0; a < scale; a++) out[(size_t)(j * scale + b) * w * scale + i * scale + a] = p;
    }
  if (seenPct) *seenPct = seen * 100 / (w * h);
  return out;
}

static std::string spotName(const GameData& g, int x, int y) {
  std::string n = areaName(g, x, y);
  if (n.empty())   // a room: the place its building stands in
    for (auto& p : g.entranceChain(x, y)) { n = areaName(g, p.first, p.second); if (!n.empty()) break; }
  return n;
}

// Album: the photographer's 32 pictures. Each is the top screen the moment he took it;
// photos from before the album existed show their spot from the explored map. Spots not
// yet photographed stay blank, with nothing said about where they are.
void BottomUI::drawAlbum(Canvas& c, int y) {
  const auto& spots = g_.photoSpots();
  auto taken = [&](int i) { return (album_ && album_->get(i)) || (i < (int)spots.size() && g_.eventFlag(spots[i].flag)); };
  int n = 0;
  for (int i = 0; i < 32; i++) n += taken(i);
  c.panel(2, y, c.w() - 4, 30, col::panel, col::border);
  c.text(10, y + 2, fmt("Photos  %d/32", n), col::accent);
  c.text(10, y + 15, "The photographer's pictures, kept here as he takes them.", col::dim);
  const int top = y + 34, bottom = c.h() - 2;
  const int cw = (c.w() - 4 - 3 * 4) / 4, th = Album::kThumbH, rowH = th + 2 + 16;
  c.setClip(0, top, c.w(), bottom);
  int oy = top - albumScroll_;
  for (int i = 0; i < 32; i++) {
    int x = 2 + (i % 4) * (cw + 4), yy = oy + (i / 4) * rowH;
    if (yy + rowH < top || yy > bottom) continue;
    bool has = taken(i);
    c.panel(x, yy, cw, th + 2, has ? 0xf4ecd8 : col::bg2, has ? 0xf4ecd8 : 0x3a3458);
    int px = x + (cw - Album::kThumbW) / 2;
    if (const Album::Photo* p = album_ ? album_->get(i) : nullptr) c.picture(p->thumb.data(), Album::kThumbW, th, px, yy + 1);
    else if (has) {
      int seen = 0;
      auto m = mapPhoto(i, Album::kThumbW / 2, th / 2, 2, &seen);
      if (seen >= 50) c.picture(m.data(), Album::kThumbW, th, px, yy + 1);
      else {   // nothing on the map there yet: an undeveloped print until the party passes by
        c.panel(px, yy + 1, Album::kThumbW, th, 0xd8ccb0, 0xd8ccb0);
        c.panel(px + 6, yy + 7, Album::kThumbW - 12, th - 12, 0xc4b694, 0xb0a07c);
        std::string q = "Pass by";
        c.text(px + (Album::kThumbW - c.textWidth(q)) / 2, yy + th / 2 - 6, q, 0x5a4c34);
      }
    } else {
      std::string q = "?";
      c.text(x + (cw - c.textWidth(q, 2)) / 2, yy + (th - 26) / 2, q, 0x4a4470, 2);
    }
    std::string cap = has ? fmt("%d  ", i + 1) + spotName(g_, spots[i].x, spots[i].y) : fmt("%d", i + 1);
    c.setClip(x, std::max(top, yy), x + cw, std::min(bottom, yy + rowH));
    c.text(x + 2, yy + th + 3, cap, has ? col::text : col::dim);
    c.setClip(0, top, c.w(), bottom);
    if (has) hit(x, std::max(top, yy), cw, rowH, HPhoto, i);
  }
  albumMax_ = std::max(0, 8 * rowH - (bottom - top));
  albumScroll_ = std::clamp(albumScroll_, 0, albumMax_);
  c.resetClip();
  if (photoOpen_ < 0) return;
  // one photo, large, over the page: a tap anywhere puts it away
  int i = photoOpen_;
  c.blendAll(0x000000, 170);
  hit(0, 0, c.w(), c.h(), HPhotoClose, 0);
  const Album::Photo* p = album_ ? album_->get(i) : nullptr;
  int w = p ? p->w : 400, h = p ? p->h : 224;
  int x0 = (c.w() - w) / 2, y0 = kContentY + 30;
  c.fill(x0 - 4, y0 - 4, w + 8, h + 8, 0xf4ecd8);
  if (p) {
    if (photoBigOf_ != i) {
      photoBig_.resize(p->px.size());
      for (size_t k = 0; k < p->px.size(); k++) {
        uint16_t v = p->px[k];
        uint32_t r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31;
        photoBig_[k] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
      }
      photoBigOf_ = i;
    }
    c.picture(photoBig_.data(), w, h, x0, y0);
  } else {
    int seen = 0;
    auto m = mapPhoto(i, 100, 56, 4, &seen);
    if (seen >= 50) c.picture(m.data(), 400, 224, x0, y0);
    else c.fill(x0, y0, w, h, 0xc4b694);
    photoSeen_ = seen;
  }
  std::string cap = fmt("Photo %d  -  ", i + 1) + spotName(g_, spots[i].x, spots[i].y);
  c.fill(0, y0 + h + 4, c.w(), p ? 26 : 42, 0x0c0b14);   // its caption on a plain strip, not over the page
  c.text((c.w() - c.textWidth(cap)) / 2, y0 + h + 8, cap, col::accent);
  if (!p) {
    std::string a = photoSeen_ >= 50 ? "Taken before your album began: the spot on your map, until you pass by again."
                                     : "Taken before your album began. Pass by this spot and it fills in.";
    c.text((c.w() - c.textWidth(a)) / 2, y0 + h + 24, a, col::dim);
  }
}

// The Sound Stone: its eight lights, lit for each sanctuary's melody recorded so far.
// A sanctuary is named only once its melody is in the stone.
void BottomUI::drawMelodies(Canvas& c, int y) {
  static const struct { const char* key; const char* name; uint32_t col; } mel[8] = {
      {"giantstep", "Giant Step", 0xf8a858},     {"lilliputsteps", "Lilliput Steps", 0x88d858},
      {"milkywell", "Milky Well", 0xe8e8f8},     {"rainycircle", "Rainy Circle", 0x58a8f8},
      {"magnethill", "Magnet Hill", 0xc878f0},   {"pinkcloud", "Pink Cloud", 0xf890c0},
      {"luminehall", "Lumine Hall", 0xf8e858},   {"firespring", "Fire Spring", 0xf86048}};
  bool got[8] = {};
  int n = 0;
  for (int k = 0; k < 8; k++) {
    for (auto& p : t_.heard)
      if (p.rfind("recordedthemelodyof", 0) == 0 && p.find(mel[k].key) != std::string::npos) got[k] = true;
    n += got[k];
  }
  int stoneId = g_.findItem("Sound Stone");
  bool stone = stoneId > 0 && t_.itemsHeld[stoneId];
  c.panel(2, y, c.w() - 4, c.h() - y - 2, col::panel, col::border);
  auto disc = [&](int cx, int cy, int r, uint32_t colr) {
    for (int dy = -r; dy <= r; dy++) {
      int dx = (int)std::sqrt((double)(r * r - dy * dy));
      c.fill(cx - dx, cy + dy, 2 * dx + 1, 1, colr);
    }
  };
  const int cx = c.w() / 2, cy = y + 78;
  disc(cx, cy, 64, 0x101018);
  disc(cx, cy, 61, 0x5a5878);
  disc(cx, cy, 56, 0x3c3a58);
  for (int k = 0; k < 8; k++) {   // the lights, clockwise from the top
    double a = -M_PI / 2 + k * M_PI / 4;
    int lx = cx + (int)std::lround(std::cos(a) * 40), ly = cy + (int)std::lround(std::sin(a) * 40);
    disc(lx, ly, 10, 0x101018);
    disc(lx, ly, 8, got[k] ? mel[k].col : 0x2a2840);
    if (got[k]) disc(lx - 2, ly - 3, 2, 0xffffff);
  }
  std::string cnt = fmt("%d/8", n);
  outlined(c, cx - c.textWidth(cnt, 2) / 2, cy - 12, cnt, 0xf7f7f7, 2);
  int ly = cy + 74;
  for (int k = 0; k < 8; k++) {
    int x = k < 4 ? 20 : c.w() / 2 + 10, yy = ly + (k % 4) * 17;
    disc(x + 4, yy + 7, 4, got[k] ? mel[k].col : 0x2a2840);
    c.text(x + 14, yy, got[k] ? std::string(mel[k].name) : fmt("Melody %d", k + 1), got[k] ? col::text : col::dim);
  }
  std::string foot = !stone ? "You don't have the Sound Stone yet."
                   : n == 8 ? "Every melody is in the stone."
                            : "Each sanctuary you reach records its melody.";
  c.text(std::max(10, (c.w() - c.textWidth(foot)) / 2), c.h() - 22, foot, col::dim);
}

// Journal paper: cream with faint rules and a margin line (what the eraser brings back).
static uint32_t paperAt(int x, int y) {
  if (x == 30 || x == 31) return 0xe8b8b0;
  if (y % 22 == 21) return 0xd8cfb8;
  return 0xf4ecd8;
}
static const uint32_t kInks[3] = {0x283048, 0x2860c8, 0xc83838};

void BottomUI::paperStamp(int x0, int y0, int x1, int y1, int ink) {
  if (paperW_ <= 0 || (int)paper_.size() != paperW_ * paperH_) return;
  bool erase = ink == Journal::kEraser;
  int r = erase ? 9 : 2;
  int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
  for (int s = 0; s <= steps; s++) {
    int x = steps ? x0 + (x1 - x0) * s / steps : x0, y = steps ? y0 + (y1 - y0) * s / steps : y0;
    for (int dy = -r; dy <= r; dy++)
      for (int dx = -r; dx <= r; dx++) {
        if (dx * dx + dy * dy > r * r) continue;
        int px = x + dx, py = y + dy;
        if (px < 0 || py < 0 || px >= paperW_ || py >= paperH_) continue;
        paper_[(size_t)py * paperW_ + px] = erase ? paperAt(px, py) : kInks[ink % 3];
      }
  }
}

void BottomUI::paperRebuild() {
  paper_.resize((size_t)paperW_ * paperH_);
  for (int y = 0; y < paperH_; y++)
    for (int x = 0; x < paperW_; x++) paper_[(size_t)y * paperW_ + x] = paperAt(x, y);
  for (const auto& s : journal_.page(jPage_))
    for (size_t k = 0; k < s.pts.size(); k++) {
      auto a = s.pts[k == 0 ? 0 : k - 1], b = s.pts[k];
      paperStamp(a.first, a.second, b.first, b.second, s.ink);
    }
  paperOf_ = jPage_;
}

// Journal: eight pages to write or draw on with a finger (phone numbers, codes, maps).
void BottomUI::drawJournal(Canvas& c, int y) {
  // tools: page back / forward, three inks, eraser, undo, clear (tap twice)
  auto button = [&](int x, int w, const std::string& l, bool on, int arg, uint32_t colr = 0) {
    c.panel(x, y, w, 22, on ? col::panelHi : col::panel, on ? col::accent : col::dim);
    if (colr) c.fill(x + 6, y + 6, w - 12, 10, colr);
    else c.text(x + (w - c.textWidth(l)) / 2, y + 3, l, on ? col::accent : col::text);
    hit(x, y, w, 24, HJTool, arg);
  };
  button(2, 26, " ", false, 0);
  for (int i = 0; i < 6; i++) c.fill(11 + i, y + 11 - i, 1, 1 + 2 * i, jPage_ > 0 ? col::accent : col::dim);   // (the font has no angle brackets)
  std::string pg = fmt("Page %d/%d", jPage_ + 1, Journal::kPages);
  c.text(32 + (70 - c.textWidth(pg)) / 2, y + 3, pg, col::text);
  button(104, 26, " ", false, 1);
  for (int i = 0; i < 6; i++) c.fill(121 - i, y + 11 - i, 1, 1 + 2 * i, jPage_ < Journal::kPages - 1 ? col::accent : col::dim);
  for (int k = 0; k < 3; k++) button(140 + k * 32, 28, "", jInk_ == k, 10 + k, kInks[k]);
  button(240, 52, "Erase", jInk_ == 3, 13);
  button(296, 50, "Undo", false, 20);
  bool armed = now_ < jClearArm_;
  button(350, c.w() - 352, armed ? "Sure?" : "Clear", armed, 21);
  paperX_ = 2; paperY_ = y + 26; paperW_ = c.w() - 4; paperH_ = c.h() - paperY_ - 2;
  if (paperOf_ != jPage_ || (int)paper_.size() != paperW_ * paperH_) paperRebuild();
  c.picture(paper_.data(), paperW_, paperH_, paperX_, paperY_);
  if (journal_.page(jPage_).empty()) {
    std::string a = "Write or draw here with your finger:", b = "phone numbers, clues, little maps...";
    c.text(paperX_ + (paperW_ - c.textWidth(a)) / 2, paperY_ + paperH_ / 2 - 16, a, 0xa89e86);
    c.text(paperX_ + (paperW_ - c.textWidth(b)) / 2, paperY_ + paperH_ / 2, b, 0xa89e86);
  }
}

// Escargo Express storage: what the delivery service is holding for the party.
void BottomUI::drawStorage(Canvas& c, int top) {
  std::vector<int> items = g_.storage();
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  c.text(10, top + 4, "Escargo Express storage", col::accent);
  std::string cap = fmt("%d/36 used", (int)items.size());
  c.text(c.w() - 10 - c.textWidth(cap), top + 4, cap, items.size() >= 36 ? col::hpLow : col::dim);
  c.text(10, top + 19, "Phone them to send things here or have them delivered.", col::dim);
  if (storageSel_ >= (int)items.size()) storageSel_ = -1;
  int ly = top + 36, detailH = storageSel_ >= 0 ? 58 : 0;
  if (items.empty()) {
    std::string m = "Nothing stored yet.";
    c.text((c.w() - c.textWidth(m)) / 2, ly + 40, m, col::dim);
    return;
  }
  const int cols = 3, cellW = (c.w() - 12 - (cols - 1) * 3) / cols, cellH = 20;
  int rows = (c.h() - 6 - detailH - ly) / cellH, fit = rows * cols;
  for (int i = 0; i < (int)items.size() && i < fit; i++) {
    int x = 6 + (i % cols) * (cellW + 3), y = ly + (i / cols) * cellH;
    if (i == fit - 1 && (int)items.size() > fit) { c.text(x + 8, y + 3, fmt("+%d more", (int)items.size() - fit + 1), col::dim); break; }
    bool sel = i == storageSel_;
    c.panel(x, y, cellW, cellH - 2, sel ? col::panelHi : col::bg2, sel ? col::accent : col::border);
    c.blit(itemIcon(g_, items[i]), x + 2, y + 1);
    c.setClip(x, y, x + cellW - 3, y + cellH);
    c.text(x + 20, y + 2, g_.itemName(items[i]), col::text);
    c.resetClip();
    hit(x, y, cellW, cellH - 2, HStoreItem, i);
  }
  if (storageSel_ < 0) return;
  int id = items[storageSel_], dy = c.h() - detailH - 4;
  c.fill(8, dy, c.w() - 16, 1, col::dim);
  c.blit(itemIcon(g_, id), 10, dy + 6, 2);
  c.text(48, dy + 4, g_.itemName(id), col::accent);
  std::string help = g_.itemHelp(id);
  c.setClip(46, dy + 18, c.w() - 8, c.h() - 4);
  c.textWrap(48, dy + 19, c.w() - 60, help.empty() ? std::string(itemKind(g_.itemInfo(id))) + "." : help, 0xd8d0f0, true, 12);
  c.resetClip();
}

// Travel (Map tab): the Teleport destinations the party has unlocked; picking one has
// Ness teleport there through the game's own PSI menu.
void BottomUI::drawTravel(Canvas& c) {
  std::vector<int> open;
  const auto& ds = g_.teleportDests();
  for (int i = 0; i < (int)ds.size(); i++) if (g_.eventFlag(ds[i].flag)) open.push_back(i);
  c.blendAll(0x000000, 130);
  hit(0, 0, c.w(), c.h(), HTravel, 0);   // a tap outside closes it
  int rows = ((int)open.size() + 1) / 2;
  int cw = c.w() - 40, ch = 54 + rows * 32 + 10;
  int cx = 20, cy = kContentY + std::max(4, (c.h() - kContentY - ch) / 2);
  c.panel(cx, cy, cw, ch, col::bg, col::accent);
  hit(cx, cy, cw, ch, HTravelPick, -1);
  c.text(cx + 12, cy + 8, "Teleport to...", col::accent);
  bool spin = settings_.cheatTeleport || !(g_.teleportKnown() & 1);
  c.text(cx + 12, cy + 24, spin ? "Ness spins, then the party lands there. Needs a little room." : "Ness runs, then the party lands there. Needs room to run.", col::dim);
  int bw = (cw - 36) / 2;
  for (size_t k = 0; k < open.size(); k++) {
    int bx = cx + 12 + (int)(k % 2) * (bw + 12), by = cy + 46 + (int)(k / 2) * 32;
    c.panel(bx, by, bw, 28, col::panel, col::sideC);
    const std::string& nm = ds[open[k]].name;
    c.text(bx + (bw - c.textWidth(nm)) / 2, by + 6, nm, col::text);
    hit(bx, by, bw, 28, HTravelPick, open[k]);
  }
}

// An enemy's look: its battle sprite, else its sprite on the field in its fullest frame (some, like the Antoids, are
// nearly empty facing the camera: they pop out of the ground).
const Image& BottomUI::enemyLook(int id) {
  const Image& b = g_.battleSprite(id);   // as it looks in battle, when the ROM has one
  if (b.w) return b;
  int group = g_.enemyInfo(id).sprite;
  // Neither picture (Giygas's later forms: the battle background is all of him): nothing,
  // not sprite set 0 (that one is Ness).
  static const Image kNone;
  if (group <= 0) return kNone;
  auto it = enemyFrame_.find(group);
  if (it == enemyFrame_.end()) {
    int best = 4, most = -1;   // facing front first
    for (int k : {4, 0, 2, 6, 1, 3, 5, 7}) {
      const Image& im = g_.sprite(group, k / 2, k & 1);
      int n = 0;
      for (uint32_t p : im.px) n += p != 0;
      if (n > most + 8) { most = n; best = k; }
    }
    it = enemyFrame_.emplace(group, best).first;
  }
  return g_.sprite(group, it->second / 2, it->second & 1);
}

// Stats: every item / enemy of the game as a grid of tiles, scrollable. Items you have held
// show their icon; enemies you have defeated show as they look in battle, ones you have
// only met as a silhouette, the rest as "?". Tap one for its card underneath.
void BottomUI::drawList(Canvas& c, bool items) {
  int idx = items ? 0 : 1;
  int top = kContentY + 24, bottom = c.h() - 2;
  auto met = [&](int id) { auto f = t_.fought.find(id); return f != t_.fought.end() && f->second > 0; };
  int sel = items ? itemSel_ : enemySel_;
  if (items && sel > 0 && !t_.itemGroupHeld(g_, sel)) sel = itemSel_ = 0;
  if (!items && sel > 0 && !t_.enemiesSeen[sel] && !met(sel)) sel = enemySel_ = 0;

  const bool twoCol = c.w() >= 460;
  int gridX = 2;
  int gridW = c.w() - 4;
  int gridBottom = bottom;

  if (twoCol) {
    // Two-column layout: scrollable icon grid on the left, full-height detail card on the right.
    gridW = (c.w() - 7) * 58 / 100;
    int cardX = gridX + gridW + 3;
    int cardW = c.w() - 2 - cardX;
    int cardH = bottom - top;
    if (sel > 0) {
      if (items) {
        drawItemCard(c, cardX, top, cardW, cardH, sel);
      } else {
        c.panel(cardX, top, cardW, cardH, col::panelHi, col::accent);
        auto f = t_.fought.find(sel);
        int times = f == t_.fought.end() ? 0 : f->second;
        std::string tf = times == 1 ? "Fought once" : fmt("Fought %d times", times);
        c.setClip(cardX + 4, top + 2, cardX + cardW - 4, top + cardH - 3);
        c.text(cardX + 10, top + 6, g_.enemyName(sel), col::accent);
        c.text(cardX + 10, top + 21, tf, col::dim);
        int boxY = top + 38;
        c.panel(cardX + 10, boxY, 54, 64, 0x6a6490, 0x8a84b0);
        if (t_.enemiesSeen[sel]) {
          EnemyInfo e = g_.enemyInfo(sel);
          c.blitFit(enemyLook(sel), cardX + 11, boxY, 52, 62);
          struct S { const char* k; long v; } st[] = {
              {"HP", e.hp}, {"PP", e.pp}, {"Off", e.offense}, {"Def", e.defense},
              {"Spd", e.speed}, {"EXP", (long)e.exp}, {"Money", e.money}
          };
          int sx0 = cardX + 70;
          int sw = cardX + cardW - 8 - sx0;
          for (int i = 0; i < 4; i++) {
            int sy = boxY + 1 + i * 16;
            c.text(sx0, sy, st[i].k, col::dim);
            std::string v = fmt("%ld", st[i].v);
            c.text(sx0 + sw - c.textWidth(v), sy, v, col::text);
          }
          int ry = boxY + 70;
          int fullW = cardW - 20;
          for (int i = 4; i < 7; i++) {
            int sy = ry + (i - 4) * 16;
            c.text(cardX + 10, sy, st[i].k, col::dim);
            std::string v = i == 6 ? fmt("$%ld", st[i].v) : fmt("%ld", st[i].v);
            c.text(cardX + 10 + fullW - c.textWidth(v), sy, v, col::text);
          }
          std::string drop = g_.itemIsReal(e.drop) ? "May drop: " + g_.itemName(e.drop) : std::string("Drops nothing");
          c.textWrap(cardX + 10, ry + 52, fullW, drop, g_.itemIsReal(e.drop) ? col::text : col::dim, true, 13);
        } else {
          c.blitFit(enemyLook(sel), cardX + 11, boxY, 52, 62, 0x141020);
          c.textWrap(cardX + 70, boxY + 4, cardW - 80, "Defeat it once to learn its HP, stats and what it may drop.", col::dim, true, 13);
        }
        c.resetClip();
      }
    } else {
      c.panel(cardX, top, cardW, cardH, kWin, col::border);
      std::string hint = items
          ? "Tap a found item to see what it does."
          : "Tap an enemy to inspect its stats and drops.";
      c.textWrap(cardX + 14, top + cardH / 2 - 14, cardW - 28, hint, col::dim, true, 14);
    }
  } else if (sel > 0) {
    int ch = items ? 112 : 92, cy = bottom - ch;
    gridBottom = cy - 3;
    if (items) drawItemCard(c, 2, cy, c.w() - 4, ch, sel);
    else {
      c.panel(2, cy, c.w() - 4, ch, col::panelHi, col::accent);
      auto f = t_.fought.find(sel);
      int times = f == t_.fought.end() ? 0 : f->second;
      std::string tf = times == 1 ? "Fought once" : fmt("Fought %d times", times);
      c.text(c.w() - 12 - c.textWidth(tf), cy + 5, tf, col::dim);
      c.text(12, cy + 5, g_.enemyName(sel), col::accent);
      c.panel(8, cy + 22, 54, 64, 0x6a6490, 0x8a84b0);
      if (t_.enemiesSeen[sel]) {
        EnemyInfo e = g_.enemyInfo(sel);
        c.blitFit(enemyLook(sel), 9, cy + 22, 52, 62);
        struct S { const char* k; long v; } st[] = {{"HP", e.hp}, {"PP", e.pp}, {"Offense", e.offense}, {"Defense", e.defense},
                                                    {"Speed", e.speed}, {"EXP", (long)e.exp}, {"Money", e.money}};
        for (int i = 0; i < 7; i++) {
          int x = 68 + (i % 4) * 86, y = cy + 24 + (i / 4) * 18;
          c.text(x, y, st[i].k, col::dim);
          std::string v = i == 6 ? fmt("$%ld", st[i].v) : fmt("%ld", st[i].v);
          c.text(x + 80 - c.textWidth(v), y, v, col::text);
        }
        std::string drop = g_.itemIsReal(e.drop) ? "May drop:  " + g_.itemName(e.drop) : std::string("Drops nothing");
        c.text(68, cy + 66, drop, g_.itemIsReal(e.drop) ? col::text : col::dim);
      } else {   // met but never beaten: only its outline
        c.blitFit(enemyLook(sel), 9, cy + 22, 52, 62, 0x141020);
        c.textWrap(68, cy + 30, c.w() - 84, "Defeat it once to learn its HP, stats and what it may drop.", col::dim);
      }
    }
  }

  c.panel(gridX, top, gridW, gridBottom - top, col::panel, col::border);
  c.setClip(gridX + 2, top + 2, gridX + gridW - 2, gridBottom - 2);
  int& sc = listScroll_[idx];
  int total = items ? kNumItems : kNumEnemies, selY = -1, selH = 0;
  int cy = 0;   // content height so far (before scrolling)
  // The enemy table repeats some enemies (bosses met twice): one square per name,
  // standing for whichever copy you have beaten (or met) first.
  std::vector<int> rep(total, 0);
  if (!items) {
    std::map<std::string, int> first;
    auto rank = [&](int i) { return t_.enemiesSeen[i] ? 2 : met(i) ? 1 : 0; };
    for (int i = 1; i < total; i++) {
      if (!g_.enemyIsReal(i)) continue;
      auto it = first.find(g_.enemyName(i));
      if (it == first.end()) first[g_.enemyName(i)] = i;
      else if (rank(i) > rank(it->second)) it->second = i;
    }
    for (int i = 1; i < total; i++) if (g_.enemyIsReal(i)) rep[i] = first[g_.enemyName(i)];
    if (sel > 0 && sel < total && rep[sel]) sel = rep[sel];
  }
  // One grid section: items, or enemies of one kind (bosses get fewer, bigger squares).
  auto section = [&](int cols, int pass, const char* title) {
    const int tw = (gridW - 8) / cols, th = tw;
    if (title) {
      int y = top + 4 + cy - sc;
      if (y + 16 > top && y < gridBottom) {
        c.text(gridX + 6, y + 1, title, col::accent);
        c.fill(gridX + 6 + c.textWidth(title) + 6, y + 8, gridW - 18 - c.textWidth(title), 1, 0x3a3458);
      }
      cy += 18;
    }
    int n = 0;
    for (int i = 1; i < total; i++) {
      bool real = items ? t_.itemListed(g_, i) : g_.enemyIsReal(i) && (int)g_.enemyIsBoss(i) == pass && rep[i] == i && t_.kindListed(g_, i);
      if (!real) continue;
      int x = gridX + 4 + (n % cols) * tw, y = top + 4 + cy + (n / cols) * th - sc;
      if (i == sel) { selY = cy + (n / cols) * th; selH = th; }
      n++;
      if (y + th <= top || y >= gridBottom) continue;
      bool have = items ? t_.itemGroupHeld(g_, i) : t_.kindDone(g_, i);   // (met counts for one that can vanish)
      bool shadow = !items && !have && met(i);
      bool on = i == sel;
      c.panel(x + 1, y + 1, tw - 2, th - 2, have || shadow ? 0x2c2846 : 0x1a1730, on ? kCursor : have ? 0x5a547a : 0x34304a);
      if (have && items) c.blit(itemIcon(g_, i), x + (tw - 32) / 2, y + (th - 32) / 2, 2);
      else if (have || shadow) {
        c.panel(x + 3, y + 3, tw - 6, th - 6, pass ? 0x7a5a70 : 0x6a6490, pass ? 0x7a5a70 : 0x6a6490);
        c.blitFit(enemyLook(i), x + 4, y + 4, tw - 8, th - 8, shadow ? 0x141020 : 0);
      } else {
        std::string q = "?";
        c.text(x + (tw - c.textWidth(q, 2)) / 2, y + (th - 24) / 2, q, 0x3a3458, 2);
      }
      if (!items) c.text(x + 5, y + 3, fmt("%d", n), have ? 0xf7f7f7 : 0x5a547a);
      if ((have || shadow) && y >= top - th / 2 && y + th / 2 < gridBottom) hit(x, std::max(y, top), tw, th, items ? HItemCell : HEnemy, i);
    }
    cy += ((n + cols - 1) / cols) * th + (items ? 0 : 6);
  };
  if (items) section(twoCol ? 7 : 10, 0, nullptr);
  else { section(twoCol ? 5 : 6, 0, "Enemies"); section(4, 1, "Bosses"); }
  listMax_[idx] = std::max(0, cy + 8 - (gridBottom - top));
  // Opened from a pop-up: bring its entry into the middle of the view.
  if (showSel_ && selY >= 0) { sc = selY + selH / 2 - (gridBottom - top) / 2; showSel_ = false; }
  sc = std::clamp(sc, 0, listMax_[idx]);
  c.resetClip();
}
void BottomUI::drawStats(Canvas& c) {
  static const char* pages[3] = {"Overview", "Items", "Enemies"};
  int np = 3;
  if (statsPage_ >= np) statsPage_ = 0;
  for (int i = 0; i < np; i++) {
    int w = (c.w() - 4) / np - 3, x = 2 + i * (w + 3), y = kContentY;
    bool sel = i == statsPage_;
    c.panel(x, y, w, 20, sel ? col::panelHi : col::panel, sel ? col::accent : col::dim);
    c.text(x + (w - c.textWidth(pages[i])) / 2, y + 2, pages[i], sel ? col::accent : col::text);
    hit(x, y, w, 22, HStatsPage, i);
  }
  if (statsPage_ == 1) { drawList(c, true); return; }
  if (statsPage_ == 2) { drawList(c, false); return; }

  int top = kContentY + 24;
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  uint64_t secs = t_.playFrames / 60;
  int y = top + 8;
  c.text(12, y, "Play time", col::dim);
  {   // the play-time clock on rolling cells: each second rolls over in its last fifth,
      // minutes and hours with it as they turn
    int hh = (int)(secs / 3600), mm = (int)(secs / 60 % 60), ss = (int)(secs % 60);
    double t = std::max(0.0, ((int)(t_.playFrames % 60) - 48) / 12.0);
    double vs = ss + t, vm = mm + (ss == 59 ? t : 0), vh = hh + (ss == 59 && mm == 59 ? t : 0);
    int x = 120, cw = roller(c, 0, 0, 0, 0, false, 2);
    roller(c, x, y - 6, vh, 0x101010, true, 2, false, false, true);
    outlined(c, x + cw + 3, y, ":", 0xf7f7f7, 2);
    roller(c, x + cw + 14, y - 6, vm, 0x101010, true, 2, false, false, true);
    outlined(c, x + 2 * cw + 17, y, ":", 0xf7f7f7, 2);
    roller(c, x + 2 * cw + 28, y - 6, vs, 0x101010, true, 2, false, false, true);
  }
  y += 34;
  int md, mt, sd, st;
  guide_.counts(t_, md, mt, sd, st);
  int sanct = 0;
  for (auto& p : t_.heard) sanct += p.rfind("recordedthemelodyof", 0) == 0;   // the game's own melody lines
  int compDone, compTotal;
  t_.compendium(g_, compDone, compTotal);
  struct Row { const char* label; int v, m; uint32_t colr; } rows[] = {
      {"Story", md, mt, col::mainC},
      {"Side quests", sd, st, col::sideC},
      {"Melodies", sanct, 8, col::accent},
      {"Items found", t_.itemsHeldCount(g_), t_.itemsTotal(g_), col::ok},
      {"Enemies", compDone, compTotal, col::hpLow},
  };
  int totV = 0, totM = 0;
  for (auto& r : rows) {
    c.text(12, y, r.label, col::text);
    c.bar(120, y + 4, 180, 8, r.v, r.m, r.colr, col::barBg);
    c.frame(119, y + 3, 182, 10, col::dim);
    std::string s = fmt("%d/%d", r.v, r.m);
    c.text(c.w() - 12 - c.textWidth(s), y, s, col::text);
    totV += r.m ? r.v * 1000 / r.m : 0; totM += 1000;
    y += 22;
  }
  y += 6;
  c.fill(10, y, c.w() - 20, 1, col::dim);
  y += 8;
  c.text(12, y, "Overall completion", col::dim);
  {   // completion on rolling cells, rolling up as it grows
    int pct = totM ? totV * 100 / totM : 0;
    int rw = roller(c, 180, y - 6, rolled(1000, pct), 0x101010, true, 3);
    outlined(c, 180 + rw + 4, y - 2, "%", 0xf7f7f7, 2);
  }
  y += 34;
  c.text(12, y, fmt("Highest level  %d", t_.maxLevel), col::text);
  c.text(200, y, fmt("Wallet  $%u", g_.money()), col::text);
  y += 16;
  int members = 0;
  for (int i = 1; i <= 4; i++) members += t_.membersJoined[i];
  c.text(12, y, fmt("Party members  %d/4", members), col::text);
  c.text(200, y, fmt("ATM  $%u", g_.bank()), col::text);
}

void BottomUI::drawSettings(Canvas& c) {
  static const char* pages[6] = {"Options", "Controls", "Cheats", "Achievements", "Save file", "Testing"};
  int np = setPages();
  if (settingsPage_ >= np) settingsPage_ = 0;
  for (int i = 0; i < np; i++) {
    int w = (c.w() - 4) / np - 3, x = 2 + i * (w + 3), y = kContentY;
    bool sel = i == settingsPage_;
    c.panel(x, y, w, 20, sel ? col::panelHi : col::panel, sel ? col::accent : col::dim);
    c.text(x + (w - c.textWidth(pages[i])) / 2, y + 2, pages[i], sel ? col::accent : col::text);
    hit(x, y, w, 22, HSetPage, i);
  }
  int top = kContentY + 24;
  if (settingsPage_ == 1) { drawControls(c); return; }
  if (settingsPage_ == 2) { drawCheats(c, top); return; }
  if (settingsPage_ == 3) { drawAchievements(c, top); return; }
  if (settingsPage_ == 4) {   // bring in a save from another playthrough
    c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
    c.text(12, top + 8, "Import a save file", col::accent);
    int lines = c.textWrap(12, top + 26, c.w() - 24,
        "Carry on a playthrough from a console or another emulator: choose its EarthBound (USA) "
        "battery save, usually a .srm file. It replaces the save here, which is kept as a backup, "
        "and the game restarts at its file select. Missions, melodies and items you carry or "
        "keep with Escargo Express catch up with your story. The map fills in as you explore, and "
        "the enemy compendium as you fight: a save does not record them.", col::dim);
    drawImport(c, 40, top + 26 + lines * 13 + 14, c.w() - 80, col::text);
#if !defined(__APPLE__)
    if (now_ >= importMsgUntil_) drawLauncherArt(c, c.h() - 98);   // Android Cocoon launcher art
#endif
    return;
  }
  if (settingsPage_ == 5) {   // development builds only
    c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
    c.text(12, top + 8, "Test save states", col::accent);
    c.textWrap(12, top + 26, c.w() - 24, "Snapshots of the whole game for testing. Load one from here, or from the title screen to skip the opening. They do not replace your real save.", col::dim);
    drawStateButtons(c, top + 80, true);
    return;
  }
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  struct Opt { bool* v; const char* name; const char* desc; } opts[] = {
      {&settings_.smooth, "Smooth scrolling", "Glides the camera between pixels as you walk."},
      {&settings_.wide, "Widescreen", "More world on the top screen (from next start)."},
      {&settings_.battleUi, "Touch battles", "Commands, enemies and HP on this screen."},
      {&settings_.battleHideTop, "Clean battle view", "Hide the top command window in battles."},
      {&settings_.popups, "Mission pop-ups", "Announce new and finished missions."},
      {&settings_.modernControls, "Modern controls", "Start menu, A talk, B run, Y bike (see Controls)."},
      {&settings_.menus, "Touch menus", "Game menus as buttons on this screen."},
      {&settings_.haptics, "Tap feedback", "A click and a buzz on taps; a buzz on hits and wins."},
      {&settings_.tabsBottom, "Tabs at the bottom", "These tabs along the lower edge."},
  };
  int y = top + 6;
  for (int i = 0; i < (int)(sizeof opts / sizeof opts[0]); i++) {
    const Opt& o = opts[i];
    int lines = c.textWrap(14, 0, c.w() - 110, o.desc, 0, false);
    int h = 16 + lines * 13;   // nine fit with their switches
    c.panel(6, y, c.w() - 12, h, col::bg2, col::dim);
    c.text(14, y + 1, o.name, col::text);
    c.textWrap(14, y + 14, c.w() - 110, o.desc, col::dim);
    // switch
    int sx = c.w() - 70, sy = y + (h - 22) / 2;
    c.panel(sx, sy, 54, 22, *o.v ? 0x2f6b3a : col::barBg, *o.v ? col::ok : col::dim);
    c.fill(*o.v ? sx + 32 : sx + 4, sy + 4, 18, 14, *o.v ? col::ok : col::dim);
    c.text(*o.v ? sx + 7 : sx + 26, sy + 4, *o.v ? "On" : "Off", col::text);
    hit(6, y, c.w() - 12, h, HToggle, i);
    y += h + 3;
  }
}

// Jeff's toolbox (a cheat): the broken items waiting in Escargo Express storage, the IQ
// each needs, and whether Jeff already has it. He fixes one a night, the first he can.
void BottomUI::drawToolbox(Canvas& c, const std::vector<int>& items, int top) {
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  bool jeff = false;
  for (int s = 0; s < kMaxParty; s++) jeff = jeff || g_.partyMember(s) == 3;
  int iq = jeff ? g_.character(3).iq : -1;
  int used = (int)g_.storage().size();
  c.text(10, top + 4, fmt("%d broken item%s waiting", (int)items.size(), items.size() == 1 ? "" : "s"), col::accent);
  std::string cap = fmt("%d of 36 storage spaces used", used);
  c.text(c.w() - 10 - c.textWidth(cap), top + 4, cap, used >= 36 ? col::hpLow : col::dim);
  std::string sub = jeff ? fmt("Jeff's IQ is %d. Each night he fixes the first one he can.", iq)
                         : std::string("Jeff hasn't joined yet. They wait here until he sleeps.");
  c.text(10, top + 19, sub, col::dim);
  if (!settings_.cheatToolbox) c.text(10, top + 33, "The toolbox is off (Settings > Cheats): broken items go to Goods.", col::hpLow);
  int ly = top + (settings_.cheatToolbox ? 36 : 50);
  if (items.empty()) {
    std::string m = "Empty. Broken items you find will land here.";
    c.text((c.w() - c.textWidth(m)) / 2, ly + 40, m, col::dim);
    return;
  }
  const int cellW = (c.w() - 16) / 2, cellH = 22;
  int rows = (c.h() - 6 - ly) / cellH, fit = rows * 2;
  for (int i = 0; i < (int)items.size() && i < fit; i++) {
    int x = 6 + (i % 2) * (cellW + 4), y = ly + (i / 2) * cellH;
    if (i == fit - 1 && (int)items.size() > fit) {
      c.text(x + 8, y + 4, fmt("+%d more", (int)items.size() - fit + 1), col::dim);
      break;
    }
    int id = items[i];
    ItemInfo it = g_.itemInfo(id);
    c.panel(x, y, cellW, cellH - 2, col::bg2, col::border);
    c.blit(itemIcon(g_, id), x + 3, y + 2);
    std::string need = fmt("IQ %d", it.repairIq);
    int nw = c.textWidth(need);
    c.setClip(x, y, x + cellW - nw - 10, y + cellH);
    c.text(x + 22, y + 3, g_.itemName(id), col::text);
    c.resetClip();
    uint32_t nc = !jeff ? col::dim : iq >= it.repairIq ? col::ok : col::hpLow;
    c.text(x + cellW - nw - 5, y + 3, need, nc);
  }
}

// Cheats: game changes some players like, each off until switched on. They take effect at
// once (the next night, battle or step) and are kept with the other options.
void BottomUI::drawCheats(Canvas& c, int top) {
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  c.textWrap(12, top + 6, c.w() - 24, "Changes to the game's rules, for a smoother run. Off unless you switch them on; your save is not changed.", col::dim);
  struct Opt { bool* v; const char* name; const char* desc; } opts[] = {
      {&settings_.cheatJeff, "Jeff always repairs", "Each night Jeff fixes a broken item he is clever enough for (normally a 1 in 4 chance)."},
      {&settings_.cheatDrops, "Enemies always drop", "Every win brings the enemy's item, the rarest gear included (normally as little as 1 in 128)."},
      {&settings_.cheatWater, "Wade at full speed", "Walk through water as fast as on land."},
      {&settings_.cheatToolbox, "Jeff's toolbox", "Broken items go to a toolbox (Escargo Express storage) instead of Goods; Jeff fixes them overnight too. See Goods."},
      {&settings_.cheatNoDadCall, "No break calls from Dad", "Dad no longer phones every two hours or so to suggest a break. Calling him to save still works."},
      {&settings_.cheatTeleport, "Easy teleport", "Travel on the Map tab uses Teleport beta's spin even before Ness learns it: a little room around him, not a long, clear run."},
  };
  const int listTop = top + 34, bottom = c.h() - 4;
  c.setClip(0, listTop, c.w(), bottom);
  int y = listTop + 2 - cheatScroll_;
  for (int i = 0; i < (int)(sizeof opts / sizeof opts[0]); i++) {
    const Opt& o = opts[i];
    int lines = c.textWrap(14, 0, c.w() - 110, o.desc, 0, false);
    int h = 22 + lines * 13;
    if (y + h < listTop || y > bottom) { y += h + 4; continue; }
    c.panel(6, y, c.w() - 12, h, col::bg2, *o.v ? col::ok : col::dim);
    c.text(14, y + 3, o.name, *o.v ? col::ok : col::text);
    c.textWrap(14, y + 18, c.w() - 110, o.desc, col::dim);
    int sx = c.w() - 70, sy = y + (h - 22) / 2;
    c.panel(sx, sy, 54, 22, *o.v ? 0x2f6b3a : col::barBg, *o.v ? col::ok : col::dim);
    c.fill(*o.v ? sx + 32 : sx + 4, sy + 4, 18, 14, *o.v ? col::ok : col::dim);
    c.text(*o.v ? sx + 7 : sx + 26, sy + 4, *o.v ? "On" : "Off", col::text);
    int hy = std::max(y, listTop);
    if (std::min(y + h, bottom) > hy) hit(6, hy, c.w() - 12, std::min(y + h, bottom) - hy, HCheat, i);
    y += h + 4;
  }
  c.resetClip();
  cheatMax_ = std::max(0, y + cheatScroll_ - bottom);
  cheatScroll_ = std::clamp(cheatScroll_, 0, cheatMax_);
}

// Settings > Achievements: RetroAchievements sign-in and this game's set.
void BottomUI::drawAchievements(Canvas& c, int top) {
  c.panel(2, top, c.w() - 4, c.h() - top - 2, col::panel, col::border);
  c.text(12, top + 6, "RetroAchievements", col::accent);
  if (!ach_) return;
  using St = Achievements::State;
  St st = ach_->state();
  // the button on the right of the heading: sign in, or sign out (tap twice)
  bool signedIn = st == St::SignedIn;
  std::string bl = st == St::SigningIn ? "" : !signedIn ? "Sign in" : now_ < raOutArmUntil_ ? "Tap to confirm" : "Sign out";
  if (!bl.empty()) {
    int bw = c.textWidth(bl) + 24, bx = c.w() - 12 - bw;
    c.panel(bx, top + 4, bw, 22, signedIn ? col::bg2 : col::panelHi, signedIn ? col::dim : col::accent);
    c.text(bx + 12, top + 8, bl, signedIn && now_ >= raOutArmUntil_ ? col::text : col::accent);
    hit(bx, top + 2, bw, 26, HRa, signedIn ? 1 : 0);
  }
  int y = top + 30;
  if (st == St::Off || st == St::Failed) {
    if (st == St::Failed) {
      c.textWrap(12, y, c.w() - 24, "Couldn't sign in: " + ach_->message(), col::hpLow);
      y += 30;
    }
    y += 13 * c.textWrap(12, y, c.w() - 24,
        "Earn this game's achievements from retroachievements.org as you play. Sign in with your own "
        "account (it's free to make one on their site). Only the sign-in token the site gives back is "
        "kept on this device, never your password.", col::text);
    c.textWrap(12, y + 10, c.w() - 24,
        "Softcore mode: save states and cheats are allowed, so unlocks count as softcore on the site. "
        "Unlocks need an internet connection; any made offline are sent once you're back online.", col::dim);
    return;
  }
  if (st == St::SigningIn) { c.text(12, y, "Signing in as " + ach_->user() + "...", col::dim); return; }
  c.text(12, y, "Signed in as " + ach_->user() + " (softcore)", col::text);
  y += 15;
  if (!ach_->message().empty()) { y += 13 * c.textWrap(12, y, c.w() - 24, ach_->message(), col::hpLow); y += 2; }
  if (!ach_->gameLoaded()) { c.text(12, y, ach_->message().empty() ? "Loading this game's achievements..." : "", col::dim); return; }
  c.text(12, y, fmt("%d of %d unlocked   %d of %d points", ach_->unlocked(), ach_->total(), ach_->pointsUnlocked(), ach_->pointsTotal()), col::accent);
  y += 17;
  const auto& l = ach_->list();
  const int rowH = 38, bottom = c.h() - 4, listTop = y;
  // a tick, drawn: 11 x 8, two pixels thick
  auto tick = [&](int x, int y0, uint32_t col) {
    for (int k = 0; k < 4; k++) c.fill(x + k, y0 + 3 + k, 2, 2, col);
    for (int k = 0; k < 7; k++) c.fill(x + 4 + k, y0 + 6 - k, 2, 2, col);
  };
  c.setClip(0, listTop, c.w(), bottom);
  int oy = listTop - raScroll_;
  for (int i = 0; i < (int)l.size(); i++) {
    int yy = oy + i * rowH;
    if (yy + rowH < listTop || yy > bottom) continue;
    const auto& e = l[i];
    c.panel(6, yy, c.w() - 12, rowH - 2, e.unlocked ? 0x1f2a3a : col::bg2, e.unlocked ? col::ok : 0x3a3458);
    // the badge (grey until earned); a plain square while it downloads
    if (const uint32_t* b = ach_->badge(e.id, !e.unlocked)) c.picture(b, 32, 32, 9, yy + 2);
    else { c.fill(9, yy + 2, 32, 32, 0x15122a); c.frame(9, yy + 2, 32, 32, 0x3a3458); }
    std::string pts = fmt("%d", e.points);
    int pw = c.textWidth(pts);
    int rx = c.w() - 14 - pw;
    c.text(rx, yy + 3, pts, e.unlocked ? col::accent : col::dim);
    if (e.unlocked) tick(rx + (pw - 12) / 2, yy + 21, col::ok);
    c.setClip(48, std::max(listTop, yy), rx - 8, std::min(bottom, yy + rowH));
    c.text(48, yy + 3, e.title, e.unlocked ? col::ok : col::text);
    std::string d = e.progress.empty() || e.unlocked ? e.desc : e.desc + "  (" + e.progress + ")";
    c.text(48, yy + 18, d, col::dim);
    c.setClip(0, listTop, c.w(), bottom);
  }
  raMax_ = std::max(0, (int)l.size() * rowH - (bottom - listTop));
  raScroll_ = std::clamp(raScroll_, 0, raMax_);
  c.resetClip();
}

int* BottomUI::scrollVar() {
  if (tab_ == TabSettings && settingsPage_ == 3) return &raScroll_;
  if (tab_ == TabSettings && settingsPage_ == 2) return &cheatScroll_;
  if (tab_ == TabAdventure) return advPage_ == 0 ? &advScroll_ : advPage_ == 1 && photoOpen_ < 0 ? &albumScroll_ : nullptr;
  if (tab_ == TabStats && statsPage_ > 0 && statsPage_ < 3) return &listScroll_[statsPage_ - 1];
  return nullptr;
}

void BottomUI::tap(int x, int y) {
  if (screen_ == Screen::Battle && introT_ >= 0 && introOut_ < 0) { introOut_ = 0; return; }   // a tap skips to the battle
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
    const Hit& h = *it;
    if (x < h.x || y < h.y || x >= h.x + h.w || y >= h.y + h.h) continue;
    int story = guide_.currentChapter(t_);
    int cur = advChapter_ < 0 ? story : std::min(advChapter_, story);
    // tabs and the battle screen's buttons a firm click (the light tick is hard to feel
    // in the middle of a fight), the companion's other buttons a tick
    haptic(h.kind == HTab || screen_ == Screen::Battle ? HapClick : HapTick);
    // and a soft click, for this screen's own buttons (what moves the game's cursor gets
    // the game's own blip)
    if (settings_.haptics && screen_ != Screen::Battle && h.kind != HMenuItem && h.kind != HPad && h.kind != HKey) tapSound_ = true;
    switch (h.kind) {
      case HTab: tab_ = h.arg; break;
      case HMember: if (selMember_ != h.arg) { goodsSel_ = -1; equipSlotSel_ = -1; } selMember_ = h.arg; break;
      case HSlot: goodsSel_ = goodsSel_ == h.arg ? -1 : h.arg; break;
      case HGoodsAct: goodsAct(h.arg); break;
      case HPin:
        if (h.arg < (int)pinIds_.size()) {   // select it and bring it into view
          mapSel_ = pinIds_[h.arg]; mapFollow_ = false; mapPop_ = true;
          mapCX_ = pinPos_[h.arg].first; mapCY_ = pinPos_[h.arg].second;
        }
        break;
      case HZoom: mapZoom_ = std::clamp(mapZoom_ + h.arg, 0, 3); break;
      case HMapHintOk: settings_.mapHintDone = true; settingsChanged_ = true; break;
      case HMapPopClose: if (h.arg == 0) mapPop_ = false; break;
      case HRecenter: mapFollow_ = true; break;
      case HShowOnMap: {
        const Objective& o = guide_.chapters()[cur].objs[h.arg];
        if (!o.at.empty()) {
          std::pair<int, int> best = o.at[0];
          tab_ = TabMap; mapFollow_ = false; mapAimed_ = true; mapCX_ = best.first; mapCY_ = best.second; mapSel_ = o.id;
        }
        break;
      }
      case HChapPrev: if (guide_.chapterVisible(cur - 1, t_)) { advChapter_ = cur - 1; advScroll_ = 0; } break;
      case HChapNext: advChapter_ = std::min(story, cur + 1); advScroll_ = 0; break;
      case HChapAuto: advChapter_ = -1; advScroll_ = 0; break;
      case HStatsPage: statsPage_ = h.arg; break;
      case HAdvPage: advPage_ = h.arg; photoOpen_ = -1; break;
      case HPhoto: photoOpen_ = h.arg; break;
      case HPhotoClose: photoOpen_ = -1; break;
      case HStoreItem: storageSel_ = storageSel_ == h.arg ? -1 : h.arg; break;
      case HTravel: travelOpen_ = h.arg == 1 && !travelOpen_; break;
      case HTravelPick: if (h.arg >= 0) { travelReq_ = h.arg; travelOpen_ = false; } break;
      case HJTool: {
        auto& pg = journal_.page(jPage_);
        if (h.arg == 0) jPage_ = std::max(0, jPage_ - 1);
        else if (h.arg == 1) jPage_ = std::min(Journal::kPages - 1, jPage_ + 1);
        else if (h.arg >= 10 && h.arg <= 13) jInk_ = h.arg - 10;
        else if (h.arg == 20 && !pg.empty()) { pg.pop_back(); journal_.touched(); paperOf_ = -1; }
        else if (h.arg == 21) {
          if (now_ < jClearArm_) { pg.clear(); journal_.touched(); paperOf_ = -1; jClearArm_ = 0; }
          else jClearArm_ = now_ + 180;   // 3 s to confirm
        }
        break;
      }
      case HSetPage: settingsPage_ = h.arg; importArmUntil_ = raOutArmUntil_ = 0; break;
      case HRa:
        if (!ach_) break;
        if (h.arg == 0) ach_->askLogin();
        else if (now_ < raOutArmUntil_) { ach_->logout(); raOutArmUntil_ = 0; }
        else raOutArmUntil_ = now_ + 240;   // 4 s to confirm
        break;
      case HImport:
        if (now_ < importArmUntil_) { importReq_ = true; importArmUntil_ = 0; }
        else { importArmUntil_ = now_ + 240; importMsgUntil_ = 0; }   // 4 s to confirm
        break;
      case HArt: if (artState_.load() != 1) { artReq_ = true; artState_ = 1; artPct_ = 0; } break;
      case HGoodsView: goodsView_ = h.arg; equipSlotSel_ = -1; break;
      case HEquipSlot: equipSlotSel_ = equipSlotSel_ == h.arg ? -1 : h.arg; break;
      case HEquipPick: {
        int members[4], n = 0;
        for (int s = 0; s < kMaxParty && n < 4; s++) { int id = g_.partyMember(s); if (id >= 1 && id <= 4) members[n++] = id; }
        if (selMember_ < n && equipSlotSel_ >= 0) {
          CharInfo ci = g_.character(members[selMember_]);
          EquipRequest r;
          r.member = members[selMember_]; r.slot = equipSlotSel_;
          r.item = h.arg == 100 ? std::string("None") : g_.itemName(ci.items[h.arg]);
          equipReq_ = r;
          pendingMember_ = r.member; pendingSlot_ = r.slot;
          pendingItem_ = h.arg == 100 ? 0 : ci.items[h.arg];
        }
        break;
      }
      case HEnemy: enemySel_ = enemySel_ == h.arg ? 0 : h.arg; break;
      case HItemCell: itemSel_ = itemSel_ == h.arg ? 0 : h.arg; break;
      case HFoe: foeTap_ = h.arg; pressedTimer_ = 6; break;
      case HToggle: {
        bool* v[9] = {&settings_.smooth, &settings_.wide, &settings_.battleUi, &settings_.battleHideTop, &settings_.popups, &settings_.modernControls, &settings_.menus, &settings_.haptics, &settings_.tabsBottom};
        if (h.arg >= 0 && h.arg < 9) { *v[h.arg] = !*v[h.arg]; settingsChanged_ = true; }
        if (h.arg == 7 && settings_.haptics) haptic(HapClick);   // just turned on: a taste of it
        break;
      }
      case HCheat: {
        bool* v[6] = {&settings_.cheatJeff, &settings_.cheatDrops, &settings_.cheatWater, &settings_.cheatToolbox, &settings_.cheatNoDadCall, &settings_.cheatTeleport};
        if (h.arg >= 0 && h.arg < 6) { *v[h.arg] = !*v[h.arg]; settingsChanged_ = true; }
        break;
      }
      case HStateSave: stateReq_ = h.arg; break;
      case HStateLoad: stateReq_ = -h.arg; break;
      case HKey: {
        const KeyDef& k = keys()[h.arg];
        if (k.kind == KCase) keyReq_.push_back(entry_.small ? std::make_pair(0, 4) : std::make_pair(7, 4));
        else if (k.kind == KOk && entry_.name.empty() && entry_.prompt >= 0) {
          keyReq_.push_back({0, 6});      // Don't Care fills in the canon name first...
          keyReq_.push_back({0x19, 6});   // ...then OK accepts it
        }
        else keyReq_.push_back({k.gx, k.gy});
        pressedKey_ = h.arg; pressedTimer_ = 8;
        break;
      }
      case HButton:   // plain pad press: x = -1, y = SNES button (8 = A, 0 = B)
        keyReq_.push_back({-1, h.arg == 0 ? 8 : 0});
        pressedKey_ = 1000 + h.arg; pressedTimer_ = 8;
        break;
      case HCheck: {   // tick or untick by hand
        const Objective& o = guide_.chapters()[cur].objs[h.arg];
        tickedHere_.emplace(o.id, t_.done.count(o.id) > 0);   // the section it is in now: it stays
        guide_.setTicked(o, !t_.done.count(o.id), g_, t_);      // under the finger, so a second tap takes it back
        break;
      }
      case HHint: {
        const Objective& o = guide_.chapters()[cur].objs[h.arg];
        if (t_.hints.count(o.id)) t_.hints.erase(o.id); else t_.hints.insert(o.id);
        t_.dirty = true;
        break;
      }
      case HMenuItem: menuChoice_ = h.arg; menuSel_ = h.arg; pressedKey_ = 4000 + h.arg; pressedTimer_ = 8; break;
      case HPad: keyReq_.push_back({-1, h.arg}); pressedKey_ = 3000 + h.arg; pressedTimer_ = 8; break;
      case HToast: {   // open what it is about; the rest of the queue follows 3 s later, one by one
        if (toasts_.empty()) break;
        Toast t = toasts_.front();
        toasts_.erase(toasts_.begin());
        toastHold_ = 180;
        if (t.item) { tab_ = TabStats; statsPage_ = 1; itemSel_ = t.item; showSel_ = true; }   // Stats > Items
        else if (t.enemy) { tab_ = TabStats; statsPage_ = 2; enemySel_ = t.enemy; showSel_ = true; }
        else { tab_ = TabAdventure; advPage_ = 0; advChapter_ = -1; advScroll_ = 0; }
        break;
      }
    }
    return;
  }
}

void BottomUI::touch(int x, int y, int action) {
  // Journal: a finger on the paper draws (in drawing coordinates: with the tabs at the
  // bottom everything else is drawn a strip higher than it shows)
  int dyDraw = settings_.tabsBottom ? 1 + kTabH : 0;
  int px = x - paperX_, py = y + dyDraw - paperY_;
  bool onToast = false;   // a pop-up over the paper opens on a tap, as anywhere else
  for (auto& h : hits_) onToast = onToast || (h.kind == HToast && x >= h.x && y >= h.y && x < h.x + h.w && y < h.y + h.h);
  if (action == kTouchDown && screen_ == Screen::Companion && tab_ == TabAdventure && advPage_ == 3 &&
      paperW_ > 0 && px >= 0 && py >= 0 && px < paperW_ && py < paperH_ && !onToast) {
    Journal::Stroke s;
    s.ink = jInk_ == 3 ? Journal::kEraser : jInk_;
    s.pts.push_back({(int16_t)px, (int16_t)py});
    journal_.page(jPage_).push_back(s);
    paperStamp(px, py, px, py, s.ink);
    jDrawing_ = true; down_ = false;
    return;
  }
  if (jDrawing_) {
    auto& pg = journal_.page(jPage_);
    if (pg.empty()) { jDrawing_ = false; return; }
    px = std::clamp(px, 0, paperW_ - 1); py = std::clamp(py, 0, paperH_ - 1);
    auto& st = pg.back();
    auto last = st.pts.back();
    if (action == kTouchMove && (last.first != px || last.second != py)) {
      st.pts.push_back({(int16_t)px, (int16_t)py});
      paperStamp(last.first, last.second, px, py, st.ink);
    }
    if (action == kTouchUp) { jDrawing_ = false; journal_.touched(); }
    return;
  }
  if (action == kTouchDown) { down_ = true; dragging_ = false; downX_ = lastX_ = x; downY_ = lastY_ = y; }
  else if (action == kTouchMove && down_) {
    if (!dragging_ && (std::abs(y - downY_) > 6 || std::abs(x - downX_) > 6)) dragging_ = true;
    if (dragging_ && tab_ == TabMap && screen_ == Screen::Companion) {   // drag the map around
      mapFollow_ = false;   // from the centre shown now (a building indoors, the player outdoors)
      double k = WorldMap::kScale / kZoom[mapZoom_];
      mapCX_ -= (x - lastX_) * k; mapCY_ -= (y - lastY_) * k;
    } else if (dragging_) if (int* s = scrollVar()) *s -= y - lastY_;
    lastX_ = x; lastY_ = y;
  } else if (action == kTouchUp && down_) {
    down_ = false;
    if (!dragging_) tap(x, y);
  }
}

void BottomUI::action(UiAction a) {
  int story = guide_.currentChapter(t_);
  int cur = advChapter_ < 0 ? story : std::min(advChapter_, story);
  switch (a) {
    case UiAction::NextTab: tab_ = (tab_ + 1) % TabCount; break;
    case UiAction::PrevTab: tab_ = (tab_ + TabCount - 1) % TabCount; break;
    case UiAction::ScrollUp: if (int* s = scrollVar()) *s -= 28; break;
    case UiAction::ScrollDown: if (int* s = scrollVar()) *s += 28; break;
    case UiAction::PageLeft:
      if (tab_ == TabParty || tab_ == TabGoods) { int n = fighters(); selMember_ = (std::min(selMember_, n - 1) + n - 1) % n; goodsSel_ = -1; }
      else if (tab_ == TabMap) mapZoom_ = std::max(0, mapZoom_ - 1);
      else if (tab_ == TabAdventure && advPage_ == 3) jPage_ = std::max(0, jPage_ - 1);
      else if (tab_ == TabAdventure) { if (advPage_ == 0 && guide_.chapterVisible(cur - 1, t_)) advChapter_ = cur - 1; advScroll_ = 0; }
      else if (tab_ == TabStats) statsPage_ = (statsPage_ + 2) % 3;
      else settingsPage_ = (settingsPage_ + setPages() - 1) % setPages();
      break;
    case UiAction::PageRight:
      if (tab_ == TabParty || tab_ == TabGoods) { selMember_ = (selMember_ + 1) % fighters(); goodsSel_ = -1; }
      else if (tab_ == TabMap) mapZoom_ = std::min(3, mapZoom_ + 1);
      else if (tab_ == TabAdventure && advPage_ == 3) jPage_ = std::min(Journal::kPages - 1, jPage_ + 1);
      else if (tab_ == TabAdventure) { if (advPage_ == 0) advChapter_ = std::min(story, cur + 1); advScroll_ = 0; }
      else if (tab_ == TabStats) statsPage_ = (statsPage_ + 1) % 3;
      else settingsPage_ = (settingsPage_ + 1) % setPages();
      break;
  }
}

}  // namespace ebt
