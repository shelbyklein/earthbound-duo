#include "engine.h"
#include "battlecmd_default.h"
#include "cheats.h"
#include <cctype>
#include <map>
#include <memory>
#include <thread>
#include <set>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include "fileio.h"
extern "C" {
#include "snes.h"
}

namespace ebt {

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {});
}

Engine::Engine() : top_(512 * 224), canvas_(kBottomW, kBottomH), ui_(game_, tracker_, guide_) {}

Engine::~Engine() {
  if (snes_) { flush(); snes_free(snes_); }
}

// Settings file: one "name 0|1" per line.
static Settings readSettings(const std::string& path) {
  Settings s;
  std::ifstream f(path);
  std::string k;
  int v;
  while (f >> k >> v) {
    if (k == "smooth") s.smooth = v;
    else if (k == "wide") s.wide = v;
    else if (k == "battleUi") s.battleUi = v;
    else if (k == "battleHideTop") s.battleHideTop = v;
    else if (k == "popups") s.popups = v;
    else if (k == "menus") s.menus = v;
    else if (k == "modernControls") s.modernControls = v;
    else if (k == "haptics") s.haptics = v;
    else if (k == "tabsBottom") s.tabsBottom = v;
    else if (k == "cheatJeff") s.cheatJeff = v;
    else if (k == "cheatDrops") s.cheatDrops = v;
    else if (k == "cheatWater") s.cheatWater = v;
    else if (k == "cheatToolbox") s.cheatToolbox = v;
    else if (k == "cheatNoDadCall") s.cheatNoDadCall = v;
    else if (k == "cheatTeleport") s.cheatTeleport = v;
    else if (k == "mapHintDone") s.mapHintDone = v;
    else if (k == "tourDone") s.tourDone = v;
  }
  return s;
}

static void writeSettings(const std::string& path, const Settings& s) {
  std::ostringstream f;
  f << "smooth " << s.smooth << "\nwide " << s.wide << "\nbattleUi " << s.battleUi
    << "\nbattleHideTop " << s.battleHideTop << "\npopups " << s.popups << "\nmenus " << s.menus << "\nmodernControls " << s.modernControls << "\nhaptics " << s.haptics << "\ntabsBottom " << s.tabsBottom
    << "\ncheatJeff " << s.cheatJeff << "\ncheatDrops " << s.cheatDrops << "\ncheatWater " << s.cheatWater << "\ncheatToolbox " << s.cheatToolbox << "\ncheatNoDadCall " << s.cheatNoDadCall << "\ncheatTeleport " << s.cheatTeleport << "\nmapHintDone " << s.mapHintDone << "\ntourDone " << s.tourDone << "\n";
  writeFileAtomicLater(path, f.str());
}

void Engine::applySettings() {
  const Settings& s = ui_.settings();
  smoothScroll_ = s.smooth;
  CheatFlags f;   // the Cheats tab
  f.jeffFixes = s.cheatJeff; f.alwaysDrops = s.cheatDrops; f.waterWalk = s.cheatWater; f.toolbox = s.cheatToolbox;
  setCheats(f);
}

bool Engine::loadRom(const uint8_t* data, size_t size, const std::string& saveDir) {
  if (size & 0x200) { data += 0x200; size -= 0x200; }  // copier header
  // Only the game every patch here was written for: EarthBound (USA), unmodified. Any other
  // ROM (Mother 2, a PAL copy, a hack, another game) would load, then have the wrong code
  // patched under it.
  {
    uint32_t crc = 0xffffffffu;
    static uint32_t table[256];
    if (!table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; table[i] = c; }
    for (size_t i = 0; i < size; i++) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    if (size != 0x300000 || (crc ^ 0xffffffffu) != 0xdc9bb451u) return false;
  }
  setPath_ = saveDir + "/settings.txt";
  ui_.setSettings(readSettings(setPath_));
  applySettings();
  // Widescreen is fixed for the session: the screens are laid out for it at start.
  wideExtra_ = ui_.settings().wide ? 72 : 0;
  topW_ = 256 + 2 * wideExtra_;
  rom_.assign(data, data + size);
  std::vector<uint8_t> romOrig(data, data + size);   // hashed below, before anything can touch it
  if (snes_) snes_free(snes_);
  snes_ = snes_init();
  if (!snes_loadRom(snes_, rom_.data(), (int)rom_.size())) return false;
  snes_setPixelFormat(snes_, pixelFormatXRGB);
  snes_->ppu->wideExtra = wideExtra_;
  snes_->ppu->frameStartUser = this;
  snes_->ppu->frameStartHook = [](void* u) { static_cast<Engine*>(u)->applyBg3Mask(); };
  // RAM the sub-pixel scroll reads, captured at vblank for the frame drawn next:
  // the player position block and the entity tables.
  snes_->ppu->snapSrc = snes_->ram;
  snes_->ppu->snapAdr[0] = 0x9870; snes_->ppu->snapLen[0] = 16;
  snes_->ppu->snapAdr[1] = 0x0A60; snes_->ppu->snapLen[1] = 0x200;
  snes_->ppu->noStdOutput = true;
  // A faster emulated CPU: the game never drops a frame when busy (always on).
  snes_->overclock = true;
  snes_->ppu->camAdrX = 0x0031; snes_->ppu->camAdrY = 0x0033;   // the field camera
  patches_.attach(snes_);
  patches_.setWidescreen((wideExtra_ + 7) / 8);
  if (!game_.attach(rom_.data(), rom_.size(), snes_->ram)) return false;
  srmPath_ = saveDir + "/earthbound.srm";
  trkPath_ = saveDir + "/earthbound.ebt";
  mapPath_ = saveDir + "/earthbound.map";
  albumPath_ = saveDir + "/earthbound.album";
  journalPath_ = saveDir + "/journal.txt";
  saveDir_ = saveDir;
  refreshStateSlots();
  ui_.setResume(std::ifstream(saveDir_ + "/resume.st").good());
  lastSram_ = readFile(srmPath_);
  if (!lastSram_.empty() && !snes_loadBattery(snes_, lastSram_.data(), (int)lastSram_.size())) {
    // not this game's save size (from another emulator, say): kept aside, never written over
    writeFileAtomic(srmPath_ + ".unused", lastSram_.data(), lastSram_.size());
    lastSram_.clear();
  }
  tracker_ = Tracker();
  if (!tracker_.load(trkPath_)) tracker_.catchUp = true;   // a save with no companion records yet
  map_.load(mapPath_);
  album_.load(albumPath_);
  ui_.setAlbum(&album_);
  ach_.attach(snes_, romOrig.data(), romOrig.size(), saveDir_);
  ui_.setAchievements(&ach_);
  { auto j = readFile(journalPath_); ui_.journal().load(std::string(j.begin(), j.end())); }
  // Places with a day and a night look show the one the story is in now; a map from
  // before they were kept apart is sorted by palette once.
  map_.setFlagReader([this](int f) { return game_.eventFlag(f); });
  if (map_.needsSplit()) map_.splitVariants(game_.paletteVariants());
  {   // the battle command window, as last seen (see updateBattle)
    // Seen windows first; a member never seen yet starts from the recorded layout.
    for (int k = 0; k < 5; k++)   // (recorded 24 columns wide)
      for (int y = 0; y < 8; y++) for (int x = 0; x < 24; x++) cmdRecs_[k][y * kCmdW + x] = kDefaultCmdRecs[k][y * 24 + x];
    auto c = readFile(saveDir_ + "/battlecmd.bin");
    auto used = [](const uint16_t* r) { return std::any_of(r, r + 8 * kCmdW, [](uint16_t t) { return t != 0; }); };
    if (c.size() == sizeof cmdRecs_)
      for (int k = 0; k < 5; k++) { const uint16_t* r = (const uint16_t*)c.data() + k * 8 * kCmdW; if (used(r)) std::memcpy(cmdRecs_[k], r, sizeof cmdRecs_[k]); }
    for (int k = 4; k >= 0; k--) if (used(cmdRecs_[k])) { std::memcpy(cmdTiles_, cmdRecs_[k], sizeof cmdTiles_); cmdEver_ = true; }
    findCmdLabels();
  }
  ui_.setWorldMap(&map_);
  return true;
}

void Engine::setWidescreen(int extra) {
  wideExtra_ = extra < 0 ? 0 : extra > PPU_WIDE_MAX ? PPU_WIDE_MAX : extra;
  topW_ = 256 + 2 * wideExtra_;
  if (snes_) snes_->ppu->wideExtra = wideExtra_;
  int tiles = (wideExtra_ + 7) / 8;
  patches_.setWidescreen(ui_.settings().wide ? std::max(9, tiles) : tiles);
}

// On the open field with only the world on screen: no menu, no window, no text.
std::string Engine::goodsDebug() const {
  return "idle " + std::to_string(fieldIdle()) + " pend " + std::to_string(ui_.goodsPending()) + " step " +
         (equipStep_ < equipSteps_.size() ? equipSteps_[equipStep_] : std::string("-")) + " after " + std::to_string(goodsAfter_) +
         " menu " + std::to_string(menuNow_.active) + " pick " + std::to_string(snes_ ? snes_->ram[0x1E9B] : 0);
}

bool Engine::fieldIdle(bool fading, bool staleText) const {
  if (!snes_ || !fieldVisible(fading) || patches_.menuActive() || !patches_.inGame() || startFlow_) return false;
  const Ppu* ppu = snes_->ppu;
  if (!ppu->layer[2].mainScreenEnabled) return true;
  // While a fade brings the field back the text layer can still hold the last window's
  // tiles for a frame (the game clears it just after). B (run) may treat those as no window;
  // A and Start keep going to a text box that opens as the field fades in.
  if (staleText && (ppu->forcedBlank || ppu->brightness < 15)) return true;
  uint16_t map = ppu->bgLayer[2].tilemapAdr;
  for (int i = 0; i < 32 * 28; i++)   // any window's top-left corner tile on the text layer
    if ((ppu->vram[(map + i) & 0x7fff] & 0x3ff) == 0x10) return false;
  return true;
}

// Modern controls (Settings): Start opens and closes the menu, A talks/checks on the
// field and confirms everywhere else, B cancels and, held on the field, runs. Each
// press is routed once, when it goes down, so its release always matches.
void Engine::setButton(int button, bool pressed) {
  if (button >= kUp && button <= kRight) {   // remember held directions (intro: first player movement)
    if (pressed) dirHeld_ |= 1 << button; else dirHeld_ &= ~(1 << button);
  }
  if (!snes_ || button < 0 || button > 11) return;
  int target = button;
  if (pressed) {
    if (ui_.settings().modernControls) {
      bool idle = fieldIdle(true);   // a door's fade too: B pressed as it fades back in still runs
      if (button == kStart) target = idle ? kA : patches_.menuActive() ? kB : kStart;
      else if (button == kA) target = idle ? kL : kA;
      else if (button == kB && (idle || fieldIdle(true, true))) target = -1;   // no stats window: hold to run instead
      else if (button == kX) { target = -1; ui_.setTab(TabMap); }
      else if (button == kL) {
        target = -1;
        autoRun_ = !autoRun_;
        ui_.toast(autoRun_ ? "Auto-run on" : "Auto-run off", autoRun_ ? "Ness runs everywhere. L1 again to walk." : "Hold B to run.");
      }
      else if (button == kR) { target = -1; fastForward_ = true; }
      else if (button == kY) { target = -1; if (idle) startBicycle(); }
    } else if (button == kY) {
      target = kL;   // original layout: Y also talks / checks
    }
    pressedAs_[button] = target;
    if (button == kB) running_ = target < 0;
  } else {
    target = pressedAs_[button];
    pressedAs_[button] = button;
    if (button == kB) running_ = false;
    if (button == kR) fastForward_ = false;
  }
  if (target >= 0) snes_setButtonState(snes_, 1, target, pressed);
}

// Y (modern controls): get on the bicycle, or off it. Getting on uses it from the Goods
// menu of whoever carries it, through the same menu automation as the Equip view.
void Engine::startBicycle() {
  if (!equipSteps_.empty()) return;
  if (snes_->ram[0x9883] == 3) { keyQ_.push_back({-1, kA}); return; }   // riding ($9883): A gets off
  static const int kBicycle = 176;
  if (game_.partyCount() > 1) {   // the game only lets Ness ride when he is on his own
    ui_.toast("The bicycle is just for Ness", "He can ride it when he's travelling alone.");
    return;
  }
  for (int s = 0; s < kMaxParty; s++) {
    int id = game_.partyMember(s);
    if (id < 1 || id > 4) continue;
    CharInfo ci = game_.character(id);
    for (uint8_t it : ci.items)
      if (it == kBicycle) {
        equipSteps_ = {"Goods"};
        equipWho_ = s;
        if (game_.partyCount() > 1) equipSteps_.push_back("\x01who");
        equipSteps_.push_back(game_.itemName(kBicycle));
        equipSteps_.push_back("Use");
        equipStep_ = 0; equipTimer_ = 0; equipWait_ = 0; equipIdle_ = 0; equipCloses_ = 0; equipOpened_ = false; equipPickedIn_ = -1;
        return;
      }
  }
  ui_.toast("No bicycle yet", "Y will ride it once someone in the party carries one.");
}

// Running: the game's own faster walk (the Skip Sandwich's, $9840 = 3) while B is held
// on the field. Left alone while a real Skip Sandwich is working ($9E3C = its timer).
void Engine::updateRunning() {
  uint8_t* ram = snes_->ram;
  bool sandwich = ram[0x9E3C] | ram[0x9E3D];
  if ((running_ || autoRun_) && ui_.settings().modernControls && fieldVisible() && !sandwich) {
    if (ram[0x9840] == 0) { ram[0x9840] = 3; runSet_ = true; }
  } else if (runSet_ || (!sandwich && ram[0x9840] == 3)) {
    if (ram[0x9840] == 3 && !sandwich) ram[0x9840] = 0;
    runSet_ = false;
  }
}

// Text scroll speed override:
//   0 = Game default (restores save's GAME_STATE.text_speed at $7E:98B6 when turned off)
//   1 = Fast (SELECTED_TEXT_SPEED $7E:9625 = 0 -> 1 frame/letter; snappy battle wait = 18)
//   2 = Instant (SELECTED_TEXT_SPEED $7E:9625 = 0xFFFF -> INX wraps to 0, skipping the per-letter wait loop)
void Engine::updateTextSpeed() {
  if (!snes_ || !patches_.inGame()) return;
  uint8_t* ram = snes_->ram;
  auto write16 = [&](uint32_t adr, uint16_t v) {
    ram[adr] = (uint8_t)(v & 0xff);
    ram[adr + 1] = (uint8_t)(v >> 8);
  };
  if (textSpeedMode_ == 1) {
    write16(0x9625, 0);
    write16(0x964B, 18);
    textSpeedSet_ = true;
  } else if (textSpeedMode_ == 2) {
    write16(0x9625, 0xFFFF);
    write16(0x964B, 12);
    textSpeedSet_ = true;
  } else if (textSpeedSet_) {
    int saved = ram[0x98B6];
    if (saved < 1 || saved > 3) saved = 2;
    write16(0x9625, (uint16_t)(saved - 1));
    write16(0x964B, saved == 3 ? 0 : (uint16_t)(saved * 30));
    textSpeedSet_ = false;
  }
}

// Bottom-keyboard taps become "cursor to (x,y), press A" on the game's own
// keyboard, so the game handles typing, limits, sounds and its own redraw.
void Engine::driveKeyboard() {
  for (auto& r : ui_.takeKeyRequests()) keyQ_.push_back(r);
  // Plain button presses (x < 0, y = button) work whether or not the keyboard is open.
  if (!keyQ_.empty() && keyQ_.front().first < 0) {
    int b = keyQ_.front().second;
    if (keyPhase_ == 0) { keyPhase_ = 1; keyTimer_ = 3; }
    if (keyPhase_ == 1) {
      snes_setButtonState(snes_, 1, b, true);
      if (--keyTimer_ <= 0) { snes_setButtonState(snes_, 1, b, false); keyPhase_ = 2; keyTimer_ = 6; }
    } else if (keyPhase_ == 2 && --keyTimer_ <= 0) { keyQ_.erase(keyQ_.begin()); keyPhase_ = 0; }
    return;
  }
  if (!patches_.keyboardActive()) {
    // The game pauses its input loop while it redraws (e.g. switching case);
    // keep queued taps through that, but drop them once the keyboard is gone.
    if (keyQ_.empty()) return;
    if (keyPhase_ > 0) {   // that press was delivered (e.g. OK closed the keyboard)
      snes_setButtonState(snes_, 1, kA, false);
      keyQ_.erase(keyQ_.begin()); keyPhase_ = 0; keyIdle_ = 0;
    } else if (++keyIdle_ > 45) {
      keyQ_.erase(keyQ_.begin()); keyIdle_ = 0;
    }
    return;
  }
  keyIdle_ = 0;
  uint8_t* ram = snes_->ram;
  uint16_t dp = patches_.keyboardDp();
  auto setCursor = [&](int x, int y) {
    ram[(dp + 0x20) & 0x1ffff] = (uint8_t)x; ram[(dp + 0x21) & 0x1ffff] = 0;
    ram[(dp + 0x22) & 0x1ffff] = (uint8_t)y; ram[(dp + 0x23) & 0x1ffff] = 0;
  };
  if (keyPhase_ == 0 && !keyQ_.empty()) { keyPhase_ = 1; keyTimer_ = 3; }
  if (keyPhase_ == 1) {   // hold A with the cursor parked on the key
    setCursor(keyQ_.front().first, keyQ_.front().second);
    snes_setButtonState(snes_, 1, kA, true);
    if (--keyTimer_ <= 0) { snes_setButtonState(snes_, 1, kA, false); keyPhase_ = 2; keyTimer_ = 4; }
  } else if (keyPhase_ == 2 && --keyTimer_ <= 0) {
    keyQ_.erase(keyQ_.begin());
    keyPhase_ = 0;
  }
}

static uint32_t mostCommon(const std::vector<uint32_t>& v) {
  uint32_t best = 0; int bestN = 0;
  for (size_t i = 0; i < v.size(); i++) {
    int n = 0;
    for (size_t j = 0; j < v.size(); j++) n += v[j] == v[i];
    if (n > bestN) { bestN = n; best = v[i]; }
  }
  return best;
}

// ---------------------------------------------------------------------------------
// Game menus. Every selectable item lives in a pool at $89D4, 0x2D bytes each:
// +0 window, +2 next item, +4 previous item (0xFFFF = none), +8 column, +0x0A row,
// +0x13 label. The menu routine keeps a pointer to the selected item at D+4.
namespace {
const uint32_t kMenuPool = 0x89D4, kMenuItemSize = 0x2D;
const int kMenuPoolSlots = 70;
}

MenuView Engine::readMenu() {
  MenuView v;
  if (!patches_.menuActive()) return v;
  const uint8_t* ram = snes_->ram;
  auto w = [&](uint32_t a) { return (int)(ram[a & 0x1ffff] | ram[(a + 1) & 0x1ffff] << 8); };
  int ptr = w(patches_.menuDp() + 4);
  if (ptr < (int)kMenuPool || (ptr - (int)kMenuPool) % kMenuItemSize) return v;
  int cur = (ptr - (int)kMenuPool) / kMenuItemSize;
  if (cur >= kMenuPoolSlots) return v;
  int head = cur;
  for (int n = 0; n < kMenuPoolSlots; n++) {   // back to the first item of this window
    int p = w(kMenuPool + head * kMenuItemSize + 4);
    if (p == 0xffff || p >= kMenuPoolSlots) break;
    head = p;
  }
  for (int s = head, n = 0; s != 0xffff && s < kMenuPoolSlots && n < kMenuPoolSlots; n++) {
    uint32_t b = kMenuPool + s * kMenuItemSize;
    MenuView::Item it;
    it.slot = s;
    it.x = w(b + 8);
    it.y = w(b + 0x0A);
    for (int k = 0; k < 25 && ram[b + 0x13 + k]; k++) {
      uint8_t ch = ram[b + 0x13 + k];
      if (ch >= 0x50 && ch <= 0xAF) it.label += (char)(ch - 0x30);
    }
    while (!it.label.empty() && it.label[0] == ' ') it.label.erase(0, 1);   // the game pads some labels
    while (!it.label.empty() && it.label.back() == ' ') it.label.pop_back();
    if (it.label.empty()) it.label = "?";
    // Battle PSI lists: the items are just level letters beside names written in the window;
    // the item keeps the PSI ability, so name it in full ("PSI Fire " + alpha).
    if (it.label.size() == 1 && it.label[0] >= '[' && it.label[0] <= '_') {
      std::string psi = game_.psiLabel(w(b + 0x0C));
      if (!psi.empty()) { it.label = psi; it.ppCost = game_.psiCost(w(b + 0x0C)); }
    }
    std::string name = it.label.substr(0, it.label.find('$'));   // shop lines may carry a price
    while (!name.empty() && name.back() == ' ') name.pop_back();
    int id = game_.findItem(name);
    it.itemId = id > 0 ? id : 0;
    if (s == cur) v.cur = (int)v.items.size();
    v.items.push_back(it);
    s = w(b + 2);
  }
  // "Who?" lists name party members: remember whose turn it is, for the Equip slots.
  auto memberNamed = [&](const std::string& n) {
    for (int s = 0; s < kMaxParty; s++) {
      int id = game_.partyMember(s);
      if (id >= 1 && id <= 4 && game_.character(id).name == n) return id;
    }
    return 0;
  };
  bool who = !v.items.empty();
  for (auto& it : v.items) who = who && memberNamed(it.label);
  if (who && v.cur >= 0) menuWho_ = memberNamed(v.items[v.cur].label);
  // Equip slots: show what each slot holds now, like the game's own window.
  static const char* kSlots[4] = {"Weapon", "Body", "Arms", "Other"};
  if (v.items.size() == 4) {
    bool slots = true;
    for (int i = 0; i < 4; i++) slots = slots && v.items[i].label.rfind(kSlots[i], 0) == 0;
    if (slots) {
      int id = menuWho_ && memberNamed(game_.character(menuWho_).name) ? menuWho_ : game_.partyMember(0);
      CharInfo ci = game_.character(id);
      for (int i = 0; i < 4; i++) {
        int item = ci.equip[i] ? ci.items[ci.equip[i] - 1] : 0;
        v.items[i].label = std::string(kSlots[i]) + ":  " + (item ? game_.itemName(item) : std::string("(nothing)"));
        v.items[i].itemId = item;
      }
    }
  }
  // A shop's buy list: one column of items whose data field holds the item itself (other
  // menus keep a slot number there). The game prints the prices in a column of their own,
  // outside the labels; take them from the item table, as the game does.
  bool shop = !v.items.empty();
  for (const auto& it : v.items) {
    uint32_t b = kMenuPool + it.slot * kMenuItemSize;
    shop = shop && it.itemId > 0 && it.x == 0 && w(b + 0x0C) == it.itemId && game_.itemInfo(it.itemId).cost > 0;
  }
  if (shop)
    for (auto& it : v.items) it.label += " $" + std::to_string(game_.itemInfo(it.itemId).cost);
  v.shop = shop;
  int things = 0;
  for (auto& it : v.items) things += it.itemId != 0;
  v.goods = things * 2 >= (int)v.items.size() && things > 0;
  v.active = v.cur >= 0 && !v.items.empty();
  return v;
}

// Equip from the Goods tab: walk the game's own menus (menu, Equip, who, slot, item),
// then close them, so the game makes the change itself. Each step waits for the menu it
// needs; steps whose menu never appears (no "Who?" with one member) are skipped.
void Engine::driveEquip() {
  // The cheat's borrowed Teleport beta: the game reads it all through the spin, so it is
  // given back only once the party has landed somewhere else (or after 15 s, whatever happened).
  if (tempBeta_ && equipSteps_.empty() &&
      ((std::abs(game_.posX() - betaFromX_) + std::abs(game_.posY() - betaFromY_) > 256 && fieldIdle()) || frame_ - betaAt_ > 900)) {
    snes_->ram[0x9839] &= ~8;
    tempBeta_ = false;
  }
  int travel = ui_.takeTravelRequest();
  if (travel >= 0 && equipSteps_.empty()) startTravel(travel);
  EquipRequest r = ui_.takeEquipRequest();
  if (r.member && r.slot >= 0 && equipSteps_.empty()) {
    static const char* slots[4] = {"Weapon", "Body", "Arms", "Other"};
    equipSteps_ = {"Equip"};
    equipWho_ = -1;
    for (int s = 0; s < kMaxParty; s++) if (game_.partyMember(s) == r.member) equipWho_ = s;
    if (game_.partyCount() > 1 && equipWho_ >= 0) equipSteps_.push_back("\x01who");
    equipSteps_.push_back(slots[r.slot]);
    equipSteps_.push_back(r.item);
    equipStep_ = 0; equipTimer_ = 0; equipWait_ = 0; equipIdle_ = 0; equipCloses_ = 0; equipOpened_ = false; equipPickedIn_ = -1;
  }
  // Use / Give / Drop from the Goods tab: menu, Goods, who has it, the item, the action,
  // then whoever the game asks for. The game then says what happened; that is left to the
  // player to read, and whatever menus it goes back to are closed afterwards.
  // (taken once the field is quiet: a message still being read finishes first)
  // (and dropped if the field never frees up, so "Working..." does not stay for good)
  GoodsRequest gr;
  if (!ui_.goodsPending()) goodsQueued_ = 0;
  else if (equipSteps_.empty() && goodsAfter_ == 0 && fieldIdle()) gr = ui_.takeGoodsRequest();
  else if (++goodsQueued_ > 600) ui_.takeGoodsRequest();
  if (gr.member && gr.slot >= 0 && gr.slot < kInvSlots && gr.action >= 0 && gr.action <= 2 && equipSteps_.empty()) {
    CharInfo ci = game_.character(gr.member);
    if (ci.items[gr.slot]) {
      static const char* acts[3] = {"Use", "Give", "Drop"};
      int idx = 0;
      for (int k = 0; k < gr.slot; k++) idx += ci.items[k] != 0;
      equipWho_ = -1; goodsPick_ = -1;
      for (int s = 0; s < kMaxParty; s++) {
        if (game_.partyMember(s) == gr.member) equipWho_ = s;
        if (game_.partyMember(s) == (gr.target ? gr.target : gr.member)) goodsPick_ = s;
      }
      equipSteps_ = {"Goods"};
      if (game_.partyCount() > 1 && equipWho_ >= 0) equipSteps_.push_back("\x01who");
      equipSteps_.push_back("\x02item");
      equipSteps_.push_back(acts[gr.action]);
      if (gr.action == 1) equipSteps_.push_back("\x03pick");
      if (gr.action == 0) equipSteps_.push_back("\x04maybe");
      goodsIndex_ = idx; goodsAfter_ = 0; goodsPickWait_ = 0;
      equipStep_ = 0; equipTimer_ = 0; equipWait_ = 0; equipIdle_ = 0; equipCloses_ = 0; equipOpened_ = false; equipPickedIn_ = -1;
      equipNoClose_ = true;
    }
  }
  if (goodsAfter_ > 0 && equipSteps_.empty()) {
    if (++goodsAfter_ > 3600 || (goodsAfter_ > 10 && fieldIdle())) goodsAfter_ = 0;   // all closed (or left alone)
    else if (goodsAfter_ > 10 && keyQ_.empty() && menuGoal_ < 0 && menuNow_.active) keyQ_.push_back({-1, kB});
  }
  ui_.setEquipBusy(!equipSteps_.empty() || ui_.goodsPending());
  if (equipSteps_.empty()) return;
  auto stop = [&] { equipSteps_.clear(); ui_.setEquipBusy(false); equipNoClose_ = false; goodsIndex_ = -1; };
  if (++equipTimer_ > 900) { stop(); return; }   // something else got in the way: leave it to the player
  if (!keyQ_.empty() || menuGoal_ >= 0) return;
  if (equipWait_ > 0) { equipWait_--; return; }
  const MenuView& m = menuNow_;
  if (equipStep_ >= equipSteps_.size() && equipNoClose_) {   // the game closes its menus itself (Teleport runs)
    if (++equipIdle_ > 20) { bool goods = goodsIndex_ >= 0; stop(); if (goods) goodsAfter_ = 1; }
    return;
  }
  if (equipStep_ >= equipSteps_.size()) {   // done: back out of the menus
    // Press B while any window is still up (the Who? step is a window but not a menu
    // the hook sees); stop once the field is clear, so B never reaches the field itself.
    if (!fieldIdle() && equipCloses_ < 8) { keyQ_.push_back({-1, kB}); equipCloses_++; equipWait_ = 4; equipIdle_ = 0; }
    else if (++equipIdle_ > 8) stop();
    return;
  }
  // "Who?" with more than one member: the Equip window flips between members with
  // left/right ($89CA = the member shown, by party order) and A picks one.
  if (equipSteps_[equipStep_] == "\x01who") {
    if (snes_->ram[0x89CA] == equipWho_) { if (!m.active) keyQ_.push_back({-1, kA}); equipStep_++; }
    else keyQ_.push_back({-1, kRight});
    equipWait_ = 6;
    return;
  }
  // Goods: the item, by its place in the list (two of the same are told apart).
  if (equipSteps_[equipStep_] == "\x02item") {
    if (m.active && m.goods && goodsIndex_ >= 0 && goodsIndex_ < (int)m.items.size()) {
      menuGoal_ = m.items[goodsIndex_].slot; menuSteps_ = 0; menuBad_ = 0; menuLastSlot_ = -1;
      equipPickedIn_ = m.items[0].slot; equipIdle_ = 0;
      equipStep_++; equipWait_ = 4;
    }
    return;
  }
  // "Whom?" (Give) and "Who?" (Use, when the game asks): a member's window, flipped with
  // left / right ($1E9B = the one shown, by party order) and picked with A. After Use the
  // game may instead just say what happened (text starts printing): nothing to pick then.
  const std::string& sp = equipSteps_[equipStep_];
  if (sp == "\x03pick" || sp == "\x04maybe") {
    bool actMenu = false;
    for (auto& it : m.items) actMenu = actMenu || it.label == "Use" || it.label == "Give";
    if (m.active && actMenu) {   // still in the Use / Give menu: the choice was missed, make it again
      if (++equipIdle_ > 30) { equipStep_--; equipIdle_ = 0; goodsPickWait_ = 0; }
      return;
    }
    equipIdle_ = 0;
    goodsPickWait_++;
    // a "Who?" list of names (medicine; Give with some parties): pick by name
    if (m.active) {
      std::string want = goodsPick_ >= 0 ? game_.character(game_.partyMember(goodsPick_)).name : std::string();
      for (auto& it : m.items)
        if (it.label == want) { menuGoal_ = it.slot; menuSteps_ = 0; menuBad_ = 0; menuLastSlot_ = -1; break; }
      if (menuGoal_ < 0) keyQ_.push_back({-1, kA});   // not found: the one shown first
      equipStep_++; equipWait_ = 4;
      return;
    }
    if (sp == "\x04maybe") {   // anything else that is used just happens: a message, no question
      if (goodsPickWait_ > 45 || fieldIdle()) equipStep_++;
      return;
    }
    if (goodsPick_ < 0 || snes_->ram[0x1E9B] == goodsPick_ || goodsPickWait_ > 120) { keyQ_.push_back({-1, kA}); equipStep_++; }
    else keyQ_.push_back({-1, kRight});
    equipWait_ = 6;
    return;
  }
  if (!m.active) {
    if (equipStep_ == 0 && !equipOpened_ && fieldVisible()) { keyQ_.push_back({-1, kA}); equipOpened_ = true; equipWait_ = 6; }
    else if (equipStep_ == 0 && equipOpened_ && ++equipIdle_ > 40) { equipOpened_ = false; equipIdle_ = 0; }   // the press was missed: again
    return;
  }
  auto matches = [](const std::string& label, const std::string& want) {
    return label == want || label.rfind(want + ":", 0) == 0;
  };
  for (size_t st = equipStep_; st < equipSteps_.size(); st++)
    for (auto& it : m.items)
      if (matches(it.label, equipSteps_[st])) {
        menuGoal_ = it.slot; menuSteps_ = 0; menuBad_ = 0; menuLastSlot_ = -1;
        equipStep_ = st + 1;
        equipWait_ = 4;
        equipPickedIn_ = m.items[0].slot; equipIdle_ = 0;
        return;
      }
  // Still in the menu where the last choice was made: its confirm was missed (the game
  // ignores input for a moment after a window opens), so choose that step again.
  if (equipStep_ > 0 && m.items[0].slot == equipPickedIn_ && ++equipIdle_ > 30) { equipStep_--; equipIdle_ = 0; }
}
void Engine::driveMenu() {
  int tapped = ui_.takeMenuChoice();
  if (tapped >= 0) { menuGoal_ = tapped; menuSteps_ = 0; menuBad_ = 0; menuLastSlot_ = -1; }
  if (menuGoal_ < 0 || !keyQ_.empty()) return;   // one press at a time
  const MenuView& m = menuNow_;
  if (!m.active || ++menuSteps_ > 40) { menuGoal_ = -1; return; }
  const MenuView::Item* goal = nullptr;
  for (auto& it : m.items) if (it.slot == menuGoal_) goal = &it;
  if (!goal) { menuGoal_ = -1; return; }   // a different menu is open now
  const MenuView::Item& cur = m.items[m.cur];
  if (cur.slot == menuGoal_) { keyQ_.push_back({-1, kA}); menuGoal_ = -1; return; }
  // A press that left the cursor where it was, or further away, is not tried again
  // for this choice (rows and columns in the game's menus are not always full).
  auto dist = [&](const MenuView::Item& a) { return std::abs(a.x - goal->x) * 4 + std::abs(a.y - goal->y) * 16; };
  if (menuLastSlot_ >= 0 && menuLastBtn_ >= 0) {
    const MenuView::Item* last = nullptr;
    for (auto& it : m.items) if (it.slot == menuLastSlot_) last = &it;
    if (!last || dist(cur) >= dist(*last)) menuBad_ |= 1 << menuLastBtn_;
  }
  int want[4], n = 0;   // horizontal first: columns are usually complete, rows often are not
  if (goal->x != cur.x) want[n++] = goal->x > cur.x ? kRight : kLeft;
  if (goal->y != cur.y) want[n++] = goal->y > cur.y ? kDown : kUp;
  if (goal->x == cur.x) { want[n++] = kRight; want[n++] = kLeft; }   // step aside around a gap
  if (goal->y == cur.y) { want[n++] = kDown; want[n++] = kUp; }
  int b = -1;
  for (int i = 0; i < n && b < 0; i++) if (!(menuBad_ & (1 << want[i]))) b = want[i];
  if (b < 0) { menuBad_ = 0; b = want[0]; }   // everything failed once: start over
  menuLastSlot_ = cur.slot; menuLastBtn_ = b;
  keyQ_.push_back({-1, b});
}// ---------------------------------------------------------------------------------
// Battles. Battlers live in a table at $9FAC, 0x4E bytes each: slots 0-7 the party,
// 8 and up the enemies (+0 enemy id, +0x0C in play, +0x0E 1 = enemy side, +0x11 HP).
// The command window's items sit in the menu item pool (0x2D bytes each, label at
// +0x0A) in the game's index order, and $1E08 is the selected index.
namespace {
const uint32_t kBattlers = 0x9FAC, kBattlerSize = 0x4E;
}

bool Engine::updateBattle() {
  Ppu* ppu = snes_->ppu;
  // Battle screen layout: field tilemaps gone, battle background maps in place.
  // Most battles: mode 1, the background on BG1/BG2 and text on BG3. Some backgrounds (two
  // four-colour layers) use mode 0 instead: the background on BG2/BG3 and text on BG1.
  bool modeOne = !ppu->forcedBlank && ppu->mode == 1 && !ppu->bgLayer[0].tilemapWider &&
                 ppu->bgLayer[0].tilemapAdr == 0x5800 && ppu->bgLayer[1].tilemapAdr == 0x5c00;
  bool modeZero = !ppu->forcedBlank && ppu->mode == 0 && !ppu->bgLayer[0].tilemapWider &&
                  ppu->bgLayer[1].tilemapAdr == 0x5800 && ppu->bgLayer[2].tilemapAdr == 0x5c00;
  // Some scenes borrow the battle backgrounds and their layout (the Magic Cake vision): only
  // a screen while the game runs its battle code is one (it starts a couple of frames before
  // the battle shows and never pauses for more than a few frames).
  bool battle = (modeOne || modeZero) && patches_.battleCodeAge() <= 120;
  ppu->textLayer = modeZero ? 0 : 2;
  battleBg_ = modeZero ? 0x0e : 0x03;   // every layer but the text one (mode 0 blends BG3 with BG4 on the sub screen)
  // Battle backgrounds repeat seamlessly side to side (the game scrolls them round), so let
  // them fill the widescreen margins; text windows stay out.
  if (battle) ppu->wideWrap = battleBg_;
  // The screen gone dark mid-battle, its code paused a moment (the final battle blanks the
  // screen and swaps backgrounds as the foe changes shape): still the same battle. Not after
  // a win or with the party down: those leave the battle as the game does.
  // (After a battle ends the screen also goes dark, but with the field's maps going back in.)
  bool battleMaps = !ppu->bgLayer[0].tilemapWider &&
      ((ppu->mode == 1 && ppu->bgLayer[0].tilemapAdr == 0x5800 && ppu->bgLayer[1].tilemapAdr == 0x5c00) ||
       (ppu->mode == 0 && ppu->bgLayer[1].tilemapAdr == 0x5800 && ppu->bgLayer[2].tilemapAdr == 0x5c00));
  bool dark = (ppu->forcedBlank || ppu->brightness == 0) && battleMaps;
  bool partyDown = true;
  for (int s = 0; s < kMaxParty && partyDown; s++) {
    int id = game_.partyMember(s);
    if (id >= 1 && id <= 4 && game_.character(id).status[0] != 1) partyDown = false;
  }
  if (!battle && dark && battleGone_ == 0 && !battleWon_ && !partyDown && patches_.battleCodeAge() <= 120) {
    battleMenu_ = false;
    bg3Battle_ = false;
    ppu->bg3CellMaskOn = false;
    return true;
  }
  if (!battle) {
    battleMenu_ = false;
    bg3Battle_ = false;
    ppu->bg3CellMaskOn = false;
    if (++battleGone_ > 120) {   // a later battle is a new one
      battleCounted_ = false; battleFrames_ = 0; cmdRecorded_ = false;
      lastCmd_ = MenuView(); lastList_ = MenuView(); listGrace_ = 0; listWasUp_ = noPP_ = psiInfoOk_ = false; lastActive_ = 0; battleWon_ = false; dropItem_ = 0; ui_.clearWinImage(); battleStart_.clear(); memberHp_.clear(); smashWait_ = mortalWait_ = 0;
      for (int& g : guestHp_) g = -1;
      for (int& i : prevId_) i = 0;
      for (int& i : stable_) i = 0;
      battleKinds_.clear();
    }
    // After a win the victory screen stays a moment while the field comes back.
    return battleWon_ && battleGone_ < 75;
  }
  battleGone_ = 0;
  const uint8_t* ram = snes_->ram;
  auto w = [&](uint32_t a) { return (int)(ram[a] | ram[a + 1] << 8); };
  // A battler's conditions: afflictions +0x1D..0x23, guarding +0x24, shield hits +0x25,
  // offense/defense/speed/guts/luck words from +0x26 and their bases as bytes from +0x32.
  auto statusOf = [&](uint32_t b) {
    BattlerStatus st;
    for (int k = 0; k < 7; k++) st.aff[k] = ram[b + 0x1D + k];
    st.guarding = ram[b + 0x24] != 0;
    st.shieldHits = st.aff[6] ? ram[b + 0x25] : 0;
    for (int k = 0; k < 5; k++) {   // (a base above 255 does not fit its byte: no comparison)
      int now = w(b + 0x26 + 2 * k), base = ram[b + 0x32 + k];
      st.stat[k] = now > 255 || base == 255 ? 0 : now > base ? 1 : now < base ? -1 : 0;
    }
    return st;
  };
  BattleView v;
  v.started = battleFrames_++ == 0;
  if (v.started || battleStart_.empty())   // everyone as the battle begins
    for (int s = 0; s < kMaxParty; s++) {
      int id = game_.partyMember(s);
      if (id >= 1 && id <= 4) battleStart_[id] = game_.character(id);
    }
  std::map<std::string, int> count, seenSoFar;
  std::vector<int> slots;
  for (int s = 8; s < 32; s++) {
    uint32_t b = kBattlers + s * kBattlerSize;
    int id = w(b), hp = w(b + 0x11);
    bool enemy = ram[b + 0x0C] && ram[b + 0x0E] == 1 && game_.enemyIsReal(id);
    // Only an enemy that has stood in its slot for a few frames counts: as a battle opens or
    // winds down, a slot can hold leftover data for a moment.
    bool steady = enemy && prevId_[s] == id && stable_[s] >= 8;
    // Defeated: its HP ran down to 0 in this battle (an enemy that flees keeps its HP).
    if (steady && prevHp_[s] > 0 && hp == 0 && !tracker_.enemiesSeen[id]) {
      bool known = tracker_.kindSeen(game_, id);   // beaten before under its other entry
      tracker_.enemiesSeen[id] = true;   // the compendium lists enemies once defeated
      tracker_.dirty = true;
      if (!known) ui_.toastCompendium(id, game_.enemyName(id));
    }
    if (enemy && prevId_[s] == id && hp != prevHp_[s]) {   // its HP moved: show it on its box
      if (hp < prevHp_[s]) {
        ui_.battleFx(BottomUI::FxDamage, s, prevHp_[s] - hp);
        if (smashWait_ > 0) { ui_.battleFx(BottomUI::FxSmash, s); smashWait_ = 0; }
        if (hp == 0) ui_.battleFx(BottomUI::FxDefeated, s);
      } else ui_.battleFx(BottomUI::FxHeal, s, hp - prevHp_[s]);
    }
    stable_[s] = enemy && prevId_[s] == id && hp > 0 ? stable_[s] + 1 : enemy && prevId_[s] == id ? stable_[s] : 0;
    if (stable_[s] == 8 && battleKinds_.insert(id).second) { tracker_.fought[id]++; tracker_.dirty = true; }   // one more fight against this kind
    prevId_[s] = enemy ? id : 0;
    prevHp_[s] = hp;
    if (!enemy || hp == 0) continue;
    slots.push_back(s);
    count[game_.enemyName(id)]++;
  }
  if (!slots.empty()) battleCounted_ = true;   // enemies are on the field
  for (int s : slots) {   // the game tells look-alikes apart as A, B, C...
    uint32_t b = kBattlers + s * kBattlerSize;
    BattleView::Foe f;
    f.id = w(b);
    std::string n = game_.enemyName(f.id);
    f.name = count[n] > 1 ? n + " " + (char)('A' + seenSoFar[n]++) : n;
    f.known = tracker_.kindSeen(game_, f.id);
    f.hp = w(b + 0x11);
    f.maxHp = std::max(f.hp, game_.enemyInfo(f.id).hp);
    f.target = ram[b + 0x4A] == 1;   // set on the battler the target cursor points at
    f.slot = s;
    f.st = statusOf(b);
    v.foes.push_back(f);
  }
  for (int s = 0; s < 8; s++) {   // party battlers: +0 = character id
    uint32_t b = kBattlers + s * kBattlerSize;
    int id = w(b);
    if (ram[b + 0x0C] && ram[b + 0x0E] == 0 && id >= 1 && id <= 4 && ram[b + 0x4A] == 1) v.allyTarget = id;
    if (ram[b + 0x0C] && ram[b + 0x0E] == 0) {
      if (id >= 1 && id <= 4) v.status[id] = statusOf(b);
      else if (id >= 0x80) { int gid = ram[b + 0x0F] >= 5 && ram[b + 0x0F] <= 17 ? ram[b + 0x0F] : 18; v.status[-100 - gid] = statusOf(b); }
    }
  }
  // The enemy box takes the battle background's main colour: averaged over the middle of
  // the top screen now and then, leaving out black and near-greys.
  if (battleFrames_ % 30 == 1) {
    long r = 0, g = 0, bl = 0, n = 0;
    for (int y = 60; y < 150; y += 3)
      for (int x = wideExtra_; x < wideExtra_ + 256; x += 3) {
        uint32_t p = top_[y * topW_ + x];
        int pr = p >> 16 & 255, pg = p >> 8 & 255, pb = p & 255;
        int mx = std::max(pr, std::max(pg, pb)), mn = std::min(pr, std::min(pg, pb));
        if (mx < 40 || mx - mn < 24) continue;
        r += pr; g += pg; bl += pb; n++;
      }
    if (n > 50) battleTint_ = (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(bl / n);
  }
  v.tint = battleTint_;
  // Command menu: the open menu whose first item is "Bash" (every member's menu starts so),
  // kept with the game's own layout (Paula's has Pray, Jeff's Spy...). $89CA = whose turn.
  const MenuView& m = menuNow_;
  bool cmd = m.active && !m.items.empty() && m.items[0].label == "Bash";
  if (cmd || (m.active && !lastActive_)) {   // (or any battle menu, until a command menu says who)
    if (cmd) lastCmd_ = m;
    int idx = ram[0x89CA];
    int id = idx < kMaxParty ? game_.partyMember(idx) : 0;
    if (id >= 1 && id <= 4) lastActive_ = id;
  }
  v.cmd = lastCmd_;
  v.menu = cmd;
  v.active = lastActive_;
  // Going between the PSI windows (into Recover, or back out with B) the game closes one
  // menu a couple of frames before the next takes input: keep the list up through that gap
  // instead of falling back to the command screen for those frames. Not over a target choice.
  bool targeting = v.allyTarget != 0;
  for (const auto& f : v.foes) targeting = targeting || f.target;
  bool listUp = !cmd && m.active;
  if (listUp) { v.list = lastList_ = m; listGrace_ = 8; }
  else if (!cmd && !targeting && listGrace_ > 0 && lastList_.active) { v.list = lastList_; listGrace_--; }
  else listGrace_ = 0;
  if (v.list.active && lastActive_ >= 1 && lastActive_ <= 4) v.list.ppHave = game_.character(lastActive_).pp;
  // A PSI ability picked without the PP for it: the game says so over its PSI windows. Its
  // "To one of us / PP Cost" window is kept (moved clear of the message, applyBg3Mask).
  bool psiList = false;
  for (const auto& it : m.items) psiList = psiList || it.ppCost >= 0;
  if (listUp && psiList) recordPsiInfo();
  if (cmd || m.active) noPP_ = false;
  else if (listWasUp_ && lastList_.cur >= 0 && lastList_.cur < (int)lastList_.items.size()) {
    int cost = lastList_.items[lastList_.cur].ppCost;
    noPP_ = cost >= 0 && lastActive_ >= 1 && lastActive_ <= 4 && cost > game_.character(lastActive_).pp;
  }
  listWasUp_ = listUp;
  battleMenu_ = cmd;
  // Something being picked (a command, a target, an item): the only time the command window
  // can still be up behind another one.
  bool picking = cmd || m.active || v.allyTarget;
  for (const auto& f : v.foes) picking = picking || f.target;
  choosing_ = picking ? 6 : std::max(0, choosing_ - 1);   // and a few frames after, while the game takes it down
  // Keep the command window off the top screen the whole battle: remember its tiles while
  // it is up, then hide the cells that still show exactly those tiles (a window opened over
  // it, like the target choice, changes its cells and so stays visible).
  uint16_t map = ppu->bgLayer[ppu->textLayer].tilemapAdr;
  auto tile = [&](int x, int y) { return ppu->vram[(map + y * 32 + x) & 0x7fff]; };
  if (cmd) {
    const int slot = lastActive_ >= 1 && lastActive_ <= 4 ? lastActive_ : 0;   // each member has a window of their own
    uint16_t* was = cmdRecs_[slot];
    for (int y = 0; y < 8; y++) for (int x = 0; x < kCmdW; x++) cmdTiles_[y * kCmdW + x] = tile(x, y);
    cmdRecorded_ = cmdEver_ = true;
    findCmdLabels();
    // Kept for the next run too: the first menu of the first battle after starting the app
    // is drawn a frame before it takes input, and without a record it showed for that frame.
    bool changed = false;   // (the cursor moving or blinking is no change)
    auto isCursor = [](uint16_t t) { t &= 0x3ff; return t == 0x041 || t == 0x051 || t == 0x28d || t == 0x29d; };
    for (int i = 0; i < 8 * kCmdW && !changed; i++) changed = was[i] != cmdTiles_[i] && !isCursor(was[i]) && !isCursor(cmdTiles_[i]);
    if (changed) {
      std::memcpy(was, cmdTiles_, sizeof cmdTiles_);
      if (!saveDir_.empty()) writeFileAtomicLater(saveDir_ + "/battlecmd.bin", std::string((const char*)cmdRecs_, sizeof cmdRecs_));
    }
  }
  // The bottom screen also shows the party's HP/PP and the battle Goods/PSI lists, so their
  // windows go too: the HP/PP boxes fill BG3 rows 14-27, a list rows 0-16. The enemy target
  // prompt is not a menu, so it stays.
  // The game draws the Goods/PSI window a few frames before its menu loop runs: once the
  // command cursor leaves the menu on one of those, hide the rows until the list is up,
  // and a few frames after it closes.
  if (cmd) {
    const std::string& sel = m.cur >= 0 && m.cur < (int)m.items.size() ? m.items[m.cur].label : std::string();
    listChosen_ = sel == "Goods" || sel == "PSI";
    listHold_ = 0;
  } else if (listChosen_) { listHold_ = 40; listChosen_ = false; }
  if (!cmd && m.active) listHold_ = std::max(listHold_, 6);
  bg3List_ = (!cmd && m.active) || listHold_ > 0;
  if (listHold_ > 0 && !(!cmd && m.active)) listHold_--;
  bg3Battle_ = companionVisible_ && ui_.settings().battleHideTop;
  applyBg3Mask();  // Won: enemies were there and are all gone, and the party is still standing.
  bool standing = false;
  for (int s = 0; s < kMaxParty; s++) {
    int id = game_.partyMember(s);
    if (id >= 1 && id <= 4 && game_.character(id).status[0] != 1) standing = true;
  }
  // The win shows once the game hands out experience (its own victory moment), not the
  // instant the last enemy falls.
  bool gained = false;
  for (auto& kv : battleStart_) gained = gained || game_.character(kv.first).exp > kv.second.exp;
  // The final battle has no win of its own: each of Giygas's forms falls and the next comes
  // (its talk in between would pass for the YOU WON! banner), and the end is the ending.
  bool finalBattle = false;
  for (int k : {0xDA, 0xDB, 0xDC, 0xDD, 0xE5}) finalBattle = finalBattle || battleKinds_.count(k);
  if (battleCounted_ && v.foes.empty() && standing && gained && !finalBattle) battleWon_ = true;
  // Party members: their HP target moves the moment a blow or a heal lands.
  for (int s = 0; s < kMaxParty; s++) {
    int id = game_.partyMember(s);
    if (id < 1 || id > 4) continue;
    int now = game_.character(id).hpTarget;
    auto p = memberHp_.find(id);
    if (p != memberHp_.end() && p->second != now && battleFrames_ > 2) {
      if (now < p->second) {
        ui_.battleFx(BottomUI::FxDamage, -id, p->second - now);
        if (mortalWait_ > 0) { ui_.battleFx(BottomUI::FxMortal, -id); mortalWait_ = 0; }
      } else ui_.battleFx(BottomUI::FxHeal, -id, now - p->second);
    }
    memberHp_[id] = now;
  }
  // Guests who fight alongside (Buzz Buzz, and Pokey and Picky can be hit too): their battler
  // slots on the party side; a hit or a heal shows on their tile.
  for (int s = 0; s < 8; s++) {
    uint32_t b = kBattlers + s * kBattlerSize;
    int bid = w(b), hp = w(b + 0x11);
    bool guest = ram[b + 0x0C] && ram[b + 0x0E] == 0 && bid >= 0x80;   // a party-side battler that is not a member
    int gid = ram[b + 0x0F] >= 5 && ram[b + 0x0F] <= 17 ? ram[b + 0x0F] : 18;
    int& prev = guestHp_[s];
    if (guest && prev >= 0 && hp != prev && battleFrames_ > 2) {
      if (hp < prev) ui_.battleFx(BottomUI::FxDamage, -100 - gid, prev - hp);
      else ui_.battleFx(BottomUI::FxHeal, -100 - gid, hp - prev);
    }
    prev = guest ? hp : -1;
  }
  // The game's big-letter banner (SMAAAASH!!, YOU WON!): a run of consecutive tiles with the
  // row under it 0x10 further on. While enemies stand it is a smash; it lands on the next hit.
  {
    bool banner = false, winStart = false;
    int bx = 0, by = 0, bn = 0;
    for (int y = 0; y < 10 && !banner; y++)
      for (int x = 0; x + 4 < 32 && !banner; x++) {
        int run = 0;
        for (int k = 0; x + k < 32; k++) {
          int a = tile(x + k, y) & 0x3ff, b = tile(x + k, y + 1) & 0x3ff;
          if (a < 0x40 || b != a + 0x10 || (k && a != (tile(x + k - 1, y) & 0x3ff) + 1)) break;
          run++;
        }
        winStart = winStart || run >= 2;   // YOU WON! as its first letters type
        banner = run >= 5;
        if (run >= 2 && run > bn) { bx = x; by = y; bn = run; }
      }
    if (banner && !bannerPrev_ && !v.foes.empty()) smashWait_ = 90;
    // The banner's own picture (the game's blue SMAAAASH!! letters), for the bottom screen's
    // smash: its tiles decoded from VRAM in their palette, kept while it is up.
    bool winning = winStart && v.foes.empty() && battleCounted_;   // the game typing YOU WON!
    if ((banner && (!v.foes.empty() || anyBanner)) || winning) {
      Image im;
      im.w = bn * 8; im.h = 16; im.px.assign(im.w * im.h, 0);
      uint16_t tadr = ppu->bgLayer[ppu->textLayer].tileAdr;
      int palBase = ppu->mode == 0 ? ppu->textLayer * 32 : 0;   // 2bpp: mode 0 gives each layer its own 32 colours
      for (int k = 0; k < bn; k++)
        for (int r = 0; r < 2; r++) {
          uint16_t e = tile(bx + k, by + r);
          int ch = e & 0x3ff, pal = (e >> 10) & 7;
          bool hf = e & 0x4000, vf = e & 0x8000;
          for (int py = 0; py < 8; py++) {
            uint16_t wd = ppu->vram[(tadr + ch * 8 + (vf ? 7 - py : py)) & 0x7fff];
            for (int px = 0; px < 8; px++) {
              int bit = hf ? px : 7 - px;
              int ci = ((wd >> bit) & 1) | (((wd >> (8 + bit)) & 1) << 1);
              if (!ci) continue;
              uint16_t c = ppu->cgram[(palBase + pal * 4 + ci) & 0xff];
              uint32_t rgb = ((c & 31) << 19) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 3);
              if ((c & 31) + ((c >> 5) & 31) + ((c >> 10) & 31) < 12) continue;   // the banner's black backing: the letters alone
              im.px[(r * 8 + py) * im.w + k * 8 + px] = 0x01000000 | rgb;
            }
          }
        }
      if (winning) ui_.setWinImage(im);
      if (banner && (!v.foes.empty() || anyBanner)) ui_.setSmashImage(im);
    }
    // A banner that comes up once every enemy is gone is the game's YOU WON!: the victory
    // screen shows with it (experience fills in as the game hands it out).
    // (Once two of its letters are up, so the victory screen comes with the game's banner.)
    if (winStart && v.foes.empty() && battleCounted_ && standing && !finalBattle) battleWon_ = true;
    bannerPrev_ = banner;
    if (smashWait_ > 0) smashWait_--;
    if (mortalWait_ > 0) mortalWait_--;
  }
  // A tapped enemy while choosing a target: step the game's cursor over to it, then confirm.
  {
    int cur = -1;
    for (const auto& f : v.foes) if (f.target) cur = f.slot;
    int tap = ui_.takeFoeTap();
    if (tap >= 0 && cur >= 0) { targetWant_ = tap; targetTries_ = 0; targetCool_ = 0; targetDir_ = 0; targetLast_ = -1; }
    if (targetWant_ >= 0 && cur < 0) targetWant_ = -1;   // the choice is over
    if (targetWant_ >= 0 && keyQ_.empty() && --targetCool_ <= 0) {
      // Right walks along a row; back-row enemies need Up (or Down). When a press no longer
      // moves the cursor, try the next direction.
      static const int dirs[4] = {kRight, kUp, kLeft, kDown};
      if (cur == targetWant_) { keyQ_.push_back({-1, kA}); targetWant_ = -1; }
      else if (++targetTries_ > 20) targetWant_ = -1;
      else {
        if (cur == targetLast_) targetDir_ = (targetDir_ + 1) % 4;
        targetLast_ = cur;
        keyQ_.push_back({-1, dirs[targetDir_]});
        targetCool_ = 8;
      }
    }
  }
  if (int d = ram[0xAA10]) dropItem_ = d;   // the item the enemies leave: picked as the battle starts, cleared once given
  v.drop = battleWon_ ? dropItem_ : 0;
  v.share = (int)(ram[0xA974] | ram[0xA975] << 8 | ram[0xA976] << 16);   // per standing member once the enemies are gone
  v.won = battleWon_;
  v.start = battleStart_;
  ui_.setBattle(v);
  return true;
}
// The BG3 cells to hide in battle. Worked out as each picture starts (the PPU calls this at
// line 1), so a window the game uploaded in the vblank just before is hidden in that very
// picture rather than one frame late.
void Engine::applyBg3Mask() {
  Ppu* ppu = snes_->ppu;
  ppu->bg3CellMaskOn = bg3Battle_;
  // The battle letterbox: the game turns the background layer (BG2) off above and below a
  // band, leaving black where its text and HP windows sit. With those windows on the bottom
  // screen the bands are just empty, so the background fills the screen instead.
  ppu->forceMain = bg3Battle_ ? (battleBg_ & 0x06) : 0;   // mode 1: BG2; mode 0: BG2 and BG3
  if (!bg3Battle_) {
    // On the field: the dialogue window, widened when a message runs over lines.
    bool allow = game_.partyMember(0) != 0 && wideExtra_ > 0 && ppu->textLayer == 2 && ppu->mode == 1 && !patches_.keyboardActive();
    if (allow) {
      std::memset(ppu->bg3CellMask, 0, sizeof ppu->bg3CellMask);
      std::memset(ppu->bg3CellSwap, 0, sizeof ppu->bg3CellSwap);
    }
    ppu->bg3CellMaskOn = wide_.prepare(ppu, allow, WideBox::kField);
    return;
  }
  uint16_t map = ppu->bgLayer[ppu->textLayer].tilemapAdr;
  auto tile = [&](int i) { return ppu->vram[(map + i)  & 0x7fff]; };
  std::memset(ppu->bg3CellMask, 0, sizeof ppu->bg3CellMask);
  std::memset(ppu->bg3CellSwap, 0, sizeof ppu->bg3CellSwap);
  for (int y = bg3List_ ? 0 : 14; y < 28; y++)   // the HP/PP boxes (the active one rises a little)
    for (int x = 0; x < 32; x++) ppu->bg3CellMask[y * 32 + x] = 1;
  // The battle message window, widened when a message runs over lines.
  wide_.prepare(ppu, wideExtra_ > 0, WideBox::kBattle);
  // "Not enough PP": the message and the PSI's "To one of us / PP Cost" window only. The game
  // draws the message over that window and leaves the command, category and ability windows
  // around it; the bottom screen has those, so they go, and the cost window moves three rows
  // down: still tucked under the message's edge as the game overlaps windows, its text clear.
  if (noPP_) {
    // The message, framed at its spot; once it closes the game redraws its windows a few
    // frames before the PSI list takes input again: those stay hidden too.
    uint16_t map = ppu->bgLayer[ppu->textLayer].tilemapAdr;
    auto T = [&](int x, int y) { return (int)(ppu->vram[(map + y * 32 + x) & 0x7fff] & 0x3ff); };
    bool msgUp = wide_.active() || ((T(4, 1) | 3) == 0x13 && (T(27, 1) | 3) == 0x13 && T(4, 6) == T(4, 1) && T(27, 6) == T(27, 1) && T(15, 1) == 0x11);
    bool show = msgUp && psiInfoOk_;
    for (int y = 0; y < 14; y++)
      for (int x = 0; x < 32; x++) {
        bool msg = y >= 1 && y <= 6 && x >= 4 && x <= 27;   // the battle message window
        ppu->bg3CellMask[y * 32 + x] = msg && show ? wide_.active() : 1;
      }
    for (int y = 0; show && y < 6; y++)
      for (int x = 0; x < 11; x++) {
        int cy = 6 + y, cx = 1 + x, c = cy * 32 + cx;   // three rows down, under the message's lower edge
        if (cy <= 6 && cx >= 4) continue;            // the message lies over it there, as in the game
        uint16_t t = psiInfo_[y * 11 + x];
        if (y == 0 && x == 0) t = 0x3c10;          // plain corners: nothing under it now
        else if (y == 0 && x == 10) t = 0x7c10;
        else if (y == 5 && x == 0) t = 0xbc10;
        else if (y == 5 && x == 10) t = 0xfc10;
        ppu->bg3CellMask[c] = 0;
        ppu->bg3CellSwap[c] = t;
      }
    return;
  }
  // Only while something is being picked: once the turn plays out, the game prints its
  // messages into the same spot and reuses the command window's tile numbers for their
  // letters, and matching those punched holes in the message window.
  // Also whenever the window is back whole (nearly every recorded cell as it was): the game
  // draws it a frame before its menu takes input, and waiting for that showed it for a frame
  // each turn. Its tiles are kept from the last battle too, for a battle's first menu.
  if (!cmdEver_) return;
  int recN = 0, same = 0;
  for (int i = 0; i < 8 * kCmdW; i++)
    if (cmdTiles_[i]) { recN++; same += tile(i) == cmdTiles_[i]; }
  bool whole = recN > 0 && same * 10 >= recN * 9;
  // Another member's window (the turn passed on): switch to their record.
  for (int k = 0; k < 5 && !whole; k++) {
    int n = 0, s = 0;
    for (int i = 0; i < 8 * kCmdW; i++) if (cmdRecs_[k][i]) { n++; s += tile(i) == cmdRecs_[k][i]; }
    if (n > 0 && s * 10 >= n * 9) { std::memcpy(cmdTiles_, cmdRecs_[k], sizeof cmdTiles_); findCmdLabels(); whole = true; }
  }
  if (!whole && (!cmdRecorded_ || !choosing_)) return;
  // The command window (or part of it, as the game puts it back when the target prompt
  // closes): its left border, or at least two of its own label tiles, still in place.
  bool present = true;
  for (int y = 2; y <= 5 && present; y++) present = tile(y * kCmdW + 1) == cmdTiles_[y * kCmdW + 1];
  int labels = 0;
  for (int i : cmdLabels_) labels += tile(i) == cmdTiles_[i];
  if (!present && labels < 2) return;
  // Cells still showing the command window: they match what was recorded (the cursor's cell
  // changes once the menu is left, so it counts too). Only those joined, cell to cell, to its
  // own label text are hidden: a window drawn over it (the target prompt) can share blank and
  // border tiles at the same spots, and must not get holes.
  std::vector<char> match(8 * kCmdW, 0), keep(8 * kCmdW, 0);
  for (int i = 0; i < 8 * kCmdW; i++) {
    int rec = cmdTiles_[i] & 0x3ff;
    bool cursor = rec == 0x041 || rec == 0x051 || rec == 0x28d || rec == 0x29d;
    match[i] = cursor || tile(i) == cmdTiles_[i];
  }
  // (Only cells joined to its own labels: the message window shares its border and blank
  // tiles at the same spots, and going by those alone blanked it out.)
  std::vector<int> q;
  for (int l : cmdLabels_) if (tile(l) == cmdTiles_[l] && !keep[l]) { keep[l] = 1; q.push_back(l); }
  for (size_t k = 0; k < q.size(); k++) {
    int i = q[k], x = i % kCmdW, y = i / kCmdW;
    const int nb[4] = {x > 0 ? i - 1 : -1, x < kCmdW - 1 ? i + 1 : -1, y > 0 ? i - kCmdW : -1, y < 7 ? i + kCmdW : -1};
    for (int j : nb) if (j >= 0 && match[j] && !keep[j]) { keep[j] = 1; q.push_back(j); }
  }
  for (int i = 0; i < 8 * kCmdW; i++) if (keep[i]) ppu->bg3CellMask[i] = 1;
  // A window drawn over it (the target prompt) starts with the game's corner for one
  // overlapping another window: the outside of the curve filled black like the window under
  // it. With that window hidden, it gets the plain rounded corner.
  for (int i = 0; i < 8 * kCmdW; i++) {
    uint16_t t = tile(i);
    if (!keep[i] && (t & 0x3ff) == 0x013) ppu->bg3CellSwap[i] = (uint16_t)((t & ~0x3ff) | 0x010);
  }
}

// New things in the bag (dropped in battle, found in presents, given, bought): a pop-up
// each. The whole party's goods are counted together, so passing items between members
// or equipping does not count; a member joining or leaving starts the count afresh.
// Battle lines that have no number to read from memory: a miss, a dodge, a mortal blow.
void Engine::battleText(const std::vector<uint8_t>& printed) {
  if (battleGone_ > 0) { battleTxt_.clear(); return; }
  for (uint8_t code : printed) {
    if (code < 0x50 || code >= 0xB0) continue;
    char ch = (char)(code - 0x30);
    if (!std::isalnum((unsigned char)ch)) continue;
    battleTxt_ += (char)std::tolower((unsigned char)ch);
    if (battleTxt_.size() > 64) battleTxt_.erase(0, battleTxt_.size() - 32);
    auto ends = [&](const char* s) { size_t n = std::strlen(s); return battleTxt_.size() >= n && battleTxt_.compare(battleTxt_.size() - n, n, s) == 0; };
    if (ends("dodgedquickly")) ui_.battleFx(BottomUI::FxDodge, 0);
    else if (ends("justmissed")) ui_.battleFx(BottomUI::FxMiss, 0);
    else if (ends("mortaldamage")) mortalWait_ = 60;
  }
}

void Engine::noticeNewItems() {
  std::map<int, int> have;
  std::vector<int> party;
  for (int s = 0; s < kMaxParty; s++) {
    int id = game_.partyMember(s);
    if (id < 1 || id > 4) continue;
    party.push_back(id);
    for (uint8_t it : game_.character(id).items) if (game_.itemIsReal(it)) have[it]++;
  }
  if (party != invParty_ || !invKnown_) { invParty_ = party; invPrev_ = have; invKnown_ = true; return; }
  for (auto& kv : have) {
    auto p = invPrev_.find(kv.first);
    int before = p == invPrev_.end() ? 0 : p->second;
    if (kv.second > before) ui_.toastItem(kv.first, game_.itemName(kv.first), kv.second - before);
  }
  invPrev_ = have;
}

void Engine::chooseBottomScreen() {
  bool kbLoop = patches_.keyboardActive();
  Ppu* ppu = snes_->ppu;
  // first, before any screen below returns early: a screen that follows the game's fades
  // (the one after a lost battle among them) must not keep the last one it saw
  ui_.setTopBright(ppu->forcedBlank ? 0 : ppu->brightness);
  // Fixed screens (file select, naming): a background that repeats side to side (the
  // checkerboard) wraps seamlessly, so let it fill the widescreen margins. A battle
  // background sets its own below.
  ppu->wideWrap = 0;
  if (!ppu->forcedBlank && ppu->mode == 1 && !ppu->bgLayer[0].tilemapWider) {
    for (int l = 0; l < 2; l++) {
      const BgLayer& bl = ppu->bgLayer[l];
      if (!ppu->layer[l].mainScreenEnabled || bl.tilemapWider || bl.bigTiles) continue;
      if ((bl.tilemapAdr & 0x7fff) + 32 * 32 > 0x8000) continue;
      const uint16_t* m = &ppu->vram[bl.tilemapAdr & 0x7fff];
      for (int per = 1; per <= 16; per <<= 1) {
        bool rep = true;
        for (int i = 0; rep && i < 32 * 32; i++) rep = m[i] == m[(i & ~31) | ((i + per) & 31)];
        if (rep) { ppu->wideWrap |= 1 << l; break; }
      }
    }
  }
  // The game pauses its keyboard loop for a few frames while it redraws (after a
  // letter, or when switching case); during those frames the loop test alone would
  // let the original keyboard flash on the top screen. So remember what the
  // keyboard window's tiles look like and keep treating it as open while they stay.
  // border tiles only: the game empties the window's inside while it redraws
  static const int kSig[6][2] = {{1, 12}, {1, 20}, {30, 12}, {30, 20}, {12, 9}, {18, 24}};
  uint16_t mapBase = ppu->bgLayer[2].tilemapAdr;
  auto tileAt = [&](int i) { return ppu->vram[(mapBase + kSig[i][1] * 32 + kSig[i][0]) & 0x7fff]; };
  if (kbLoop) { for (int i = 0; i < 6; i++) kbSig_[i] = tileAt(i); kbSigValid_ = true; }
  bool kb = kbLoop;
  if (!kbLoop && kbSigValid_) {
    kb = true;
    for (int i = 0; i < 6; i++) if (tileAt(i) != kbSig_[i]) kb = false;
    if (!kb) kbSigValid_ = false;
  }
  // Hide the game's on-screen keyboard window (BG3 tiles 1..30 x 9..24) while ours is up.
  ppu->bg3Mask = kb;
  ppu->bg3MaskX0 = 8; ppu->bg3MaskX1 = 248; ppu->bg3MaskY0 = 71; ppu->bg3MaskY1 = 199;
  if (kb) {
    patches_.setInGame(true);   // the naming keyboard never appears in the attract demo
    const uint8_t* ram = snes_->ram;
    uint16_t dp = patches_.keyboardDp();
    // The keyboard routine's locals (cursor, case, prompt number) live in stack memory
    // that other code reuses while the routine is paused for a redraw (after a letter,
    // Don't Care or OK). Only read them while the routine is actually running; during
    // a pause keep showing what was last read, so no other character flashes up.
    NameEntryView v = lastEntry_;
    if (kbLoop) {
      // New-game naming: right after the file-select menu, or (e.g. a loaded snapshot)
      // while the party is still empty. Story prompts later on ask for the player's name.
      bool newGameNaming = startFlow_ || !game_.partyMember(0);
      v.prompt = !newGameNaming ? -1 : ram[(dp + 0x28) & 0x1ffff];
      // junk while the keyboard opens or closes: keep the last prompt if it was already
      // open, otherwise show no one rather than the previous character
      if (v.prompt > 6) v.prompt = kbPrev_ ? lastPrompt_ : -3;
      if (v.prompt >= 0) lastPrompt_ = v.prompt;
      v.curX = ram[(dp + 0x20) & 0x1ffff];
      v.curY = ram[(dp + 0x22) & 0x1ffff];
      v.small = ram[(dp + 0x1e) & 0x1ffff] != 0;
      v.waiting = false;
    } else if (!kbPrev_) {
      v = NameEntryView();
      v.prompt = -3;
    }
    v.name.clear();   // the typed name has its own fixed buffer, always safe to read
    for (int i = 0; i < 24 && ram[0x1b86 + i]; i++) v.name.push_back(ram[0x1b86 + i]);
    lastEntry_ = v;
    ui_.setNameEntry(v);
    // checker colours from the bottom rows of the picture behind the windows
    std::vector<uint32_t> s;
    for (int y = 212; y < 224; y += 3)
      for (int x = 0; x < 256; x += 5) s.push_back(top_[y * topW_ + wideExtra_ + x]);
    uint32_t a = mostCommon(s), b = a;
    std::vector<uint32_t> rest;
    for (uint32_t p : s) if (p != a) rest.push_back(p);
    if (!rest.empty()) b = mostCommon(rest);
    ui_.setKeyboardBackdrop(a, b);
    ui_.setScreen(Screen::Keyboard);
    kbPrev_ = true;
    if (v.prompt >= 0) {   // a new game's naming screens
      namingSeq_ = newGame_ = true;   // namingSeq_ clears once the party exists
      driven_ = false; ctlX_ = -1;   // the opening's cutscenes are not visits
      // a fresh playthrough has its opening ahead of it, whatever an earlier game reached
      if (tracker_.introDone) { tracker_.introDone = false; tracker_.dirty = true; }
    }
    return;
  }
  kbPrev_ = false;
  // Equip / bicycle from the bottom screen: the game's menus do the work, but the
  // player already chose on the bottom screen, so keep them off the top screen.
  if (!equipSteps_.empty()) {
    ppu->bg3Mask = true;
    ppu->bg3MaskX0 = 0; ppu->bg3MaskX1 = 256; ppu->bg3MaskY0 = 0; ppu->bg3MaskY1 = 224;
  }
  if (powerOff_) { ui_.setScreen(Screen::PowerOff); return; }
  // The ending's cast and staff credits: nothing of the companion applies, so the bottom
  // screen is the plain fill that matches the top, as before a save is loaded. The cast runs
  // its own loop; the staff roll is a script that scrolls the names on its own layout
  // (text map at 6C00 over a tall map at 7000), after a short dark scene.
  {
    const auto& L = ppu->bgLayer;
    bool staffRoll = L[2].tilemapAdr == 0x6c00 && L[1].tilemapAdr == 0x7000 && L[1].tilemapWider && L[1].tilemapHigher;
    if (patches_.creditsRolling()) { creditsPhase_ = 1; creditsWait_ = 0; }
    else if (creditsPhase_ == 1) { if (staffRoll) creditsPhase_ = 2; else if (++creditsWait_ > 6000) creditsPhase_ = 0; }
    else if (creditsPhase_ == 2 && !staffRoll) { creditsPhase_ = 3; creditsWait_ = 0; }
    // after the roll, plain until the next scene is lit on the field's layout
    else if (creditsPhase_ == 3 && ((!topFlat_ && !ppu->forcedBlank && ppu->brightness == 15 && L[0].tilemapWider) || ++creditsWait_ > 1800)) creditsPhase_ = 0;
  }
  if (creditsPhase_) {
    std::vector<uint32_t> edge;
    for (int y = 0; y < 224; y += 4) { edge.push_back(top_[y * topW_]); edge.push_back(top_[y * topW_ + topW_ - 1]); }
    ui_.setAmbient(mostCommon(edge), false);
    ui_.setScreen(Screen::Ambient);
    return;
  }
  // The whole party knocked out: the battle is lost and the game plays its "return" scene
  // (it revives everyone as it sends them back). Show our own screen for it, not the battle
  // or the companion.
  if (patches_.inGame() && game_.partyMember(0) && !startFlow_) {
    bool down = false;
    for (int s = 0; s < kMaxParty; s++) {
      int id = game_.partyMember(s);
      if (id < 1 || id > 4) continue;
      if (game_.character(id).status[0] != 1) { down = false; break; }
      down = true;
    }
    // While the game still shows the lost battle ("...collapsed" and its fade), both screens
    // stay with it; ours turns to the defeat once the battle has gone, as the game's does.
    if (down && battleGone_ > 0) {
      bg3Battle_ = false;
      ppu->bg3CellMaskOn = false;
      preBattle_ = 0;
      ui_.setPreBattle(0);
      if (ui_.screen() != Screen::Defeated) ui_.haptic(HapDefeat);
      ui_.setScreen(Screen::Defeated);
      return;
    }
  }
  // Vibrations for the game's big moments: the YOU WON! screen, and a level up (a level that
  // climbs during play; loading a save or another file only takes the new levels in).
  if (battleWon_ && !hapWon_) ui_.haptic(HapWin);
  hapWon_ = battleWon_;
  for (int id = 1; id <= 4; id++) {
    int lv = patches_.inGame() ? game_.character(id).level : 0;
    if (hapLevel_[id] > 0 && lv > hapLevel_[id]) ui_.haptic(HapLevelUp);
    hapLevel_[id] = lv;
  }
  // The game's move into a battle, mirrored on the bottom screen in step with it: our spiral
  // turns while the game's swirl runs (phase 1); after a full swirl, while the game dims the
  // field and fades out, ours holds dimmed and fades with it (phase 2) until the battle shows.
  // A swirl much shorter than the game's battle swirl (~46 frames) is not one: ours ends with
  // it. So does phase 2 if no battle comes, or the party warps (an encounter a door cut short).
  {
    bool sw = patches_.swirling() && !battleMenu_ && battleGone_ > 0;
    int px = game_.posX(), py = game_.posY();
    if (sw && prePhase_ != 2) {
      if (prePhase_ == 0) swirlRun_ = 0;
      prePhase_ = 1; swirlRun_++; preBattle_ = 150; swirlX_ = px; swirlY_ = py;
      if (swirlRun_ == 30) ui_.haptic(HapEncounter);   // long enough to be a battle's swirl
    } else if (prePhase_ == 1) {
      prePhase_ = swirlRun_ >= 30 ? 2 : 0;
      if (!prePhase_) preBattle_ = 0;
    }
    if (prePhase_ == 2 && std::abs(px - swirlX_) + std::abs(py - swirlY_) > 96) preBattle_ = 0;
    if (preBattle_ <= 0) prePhase_ = 0;
  }
  if (ui_.settings().battleUi && patches_.inGame() && game_.partyMember(0) && !startFlow_ && updateBattle()) {
    preBattle_ = 0; prePhase_ = 0;
    ui_.setPreBattle(0);
    ui_.setScreen(Screen::Battle);
    return;
  }
  battleMenu_ = false;
  if (preBattle_ > 0 && ui_.settings().battleUi && patches_.inGame()) {   // swirl until the battle shows
    preBattle_--;
    ui_.setPreBattle(prePhase_ ? prePhase_ : 2);
    ui_.setScreen(Screen::Battle);
    return;
  }
  ui_.setPreBattle(0);
  // "Yep" on the summary fades the screen out into the opening cutscene (the party is
  // only filled in a few seconds later): end the naming screens the moment it fades.
  if (namingSeq_ && (ppu->forcedBlank || ppu->brightness < 15)) namingSeq_ = false;
  bool party = game_.partyMember(0) != 0 && !startFlow_;
  if (namingSeq_ && patches_.inGame() && (startFlow_ || !game_.partyMember(0))) {
    // New-game naming: between prompts and on "Are you sure?" the game waits for
    // A/B with no keyboard open; keep the bottom screen useful for touch players.
    NameEntryView v;
    v.waiting = true;
    ui_.setNameEntry(v);
    ui_.setScreen(Screen::Keyboard);
    return;
  }
  namingSeq_ = false;
  // A game menu on the field: its choices as touch buttons. Held briefly while the game
  // swaps one window for the next, so the screen does not flicker back to the tabs.
  menuNow_ = readMenu();
  patches_.setShopOpen(companionVisible_ && menuNow_.active && menuNow_.shop);
  if (menuNow_.active) {
    // The question the game just asked (its last paragraph, which starts with its bullet),
    // and a price in it: the pop-up shows them with the wallet.
    std::string t;
    for (uint8_t ch : rawText_) t += ch >= 0x50 && ch <= 0xAF ? (char)(ch - 0x30) : ' ';
    size_t at = t.rfind('@');
    // (no bullet: what is left is older text, such as a battle's menu words, not a question)
    std::string p = at == std::string::npos ? std::string() : t.substr(at + 1);
    auto trim = [](std::string& s) {
      std::string o; bool sp = false;
      for (char ch : s) { if (ch == ' ') { sp = !o.empty(); continue; } if (sp) o += ' '; sp = false; o += ch; }
      s = o;
    };
    trim(p);
    for (int k = (int)menuNow_.items.size() - 1; k >= 0; k--) {   // the choices print after it
      const std::string& l = menuNow_.items[k].label;
      if (p.size() >= l.size() && p.compare(p.size() - l.size(), l.size(), l) == 0) { p.resize(p.size() - l.size()); trim(p); }
    }
    menuNow_.prompt = p;
    size_t d = p.rfind('$');
    if (d != std::string::npos) {
      size_t e2 = d + 1;
      while (e2 < p.size() && p[e2] == ' ') e2++;
      int v = 0, nd = 0;
      while (e2 < p.size() && (isdigit((unsigned char)p[e2]) || p[e2] == ',')) { if (p[e2] != ',') { v = v * 10 + (p[e2] - '0'); nd++; } e2++; }
      if (nd) menuNow_.price = v;
    }
    for (const auto& it : menuNow_.items) menuNow_.shop = menuNow_.shop || it.label.find('$') != std::string::npos;
    menuLinger_ = 20; ui_.setMenu(menuNow_);
  }
  else if (menuLinger_ > 0) menuLinger_--;
  // Equip / bicycle from the bottom screen opens and closes the game's menus by itself:
  // those are not the player's, so no menu screen during it or just after (the menus
  // close over a few frames).
  if (!equipSteps_.empty()) { equipQuiet_ = 30; menuLinger_ = 0; }
  else if (equipQuiet_ > 0) { equipQuiet_--; menuLinger_ = 0; }
  if (ui_.settings().menus && menuLinger_ > 0 && equipSteps_.empty() && patches_.inGame() && party && (!newGame_ || tracker_.introDone)) {
    ui_.setScreen(Screen::Menu);
    return;
  }
  // A new game keeps the bottom screen plain through the opening cutscene, until the
  // player first walks Ness themselves.
  if (patches_.inGame() && party && (!newGame_ || tracker_.introDone)) { ui_.setScreen(Screen::Companion); return; }
  // No save loaded yet: match the top screen's edge colour so both screens read as one.
  std::vector<uint32_t> edge;
  for (int y = 0; y < 224; y += 4) { edge.push_back(top_[y * topW_]); edge.push_back(top_[y * topW_ + topW_ - 1]); }
  // The opening cutscene pans over the town, so its edge colour keeps changing: stay
  // black from naming until the player takes control instead of flickering along.
  bool opening = newGame_ && !tracker_.introDone && patches_.inGame();
  ui_.setAmbient(opening ? 0 : mostCommon(edge), !patches_.inGame());
  ui_.setScreen(Screen::Ambient);
}

// Copies what the game is drawing of the map into the explored-area map.
// Only on the field (64-tile-wide map layers, full brightness, camera centred on
// the player), so battles, fades and cutscene cameras are left out.
// The game world is on screen: map layers use the 64-tile-wide tilemaps and are lit.
bool Engine::fieldVisible(bool fading) const {
  const Ppu* ppu = snes_->ppu;
  return (fading || (!ppu->forcedBlank && ppu->brightness == 15)) && ppu->mode == 1 &&
         ppu->bgLayer[0].tilemapWider && ppu->bgLayer[1].tilemapWider && ppu->layer[0].mainScreenEnabled;
}

// Who moved the party last: the player (a held direction that agrees with the step) or
// the game (a cutscene walking them, a camera pan the party follows). Standing still
// keeps the answer; a door or warp's jump keeps it too, since the party is now there.
void Engine::trackControl() {
  int x = game_.posX(), y = game_.posY();
  if (ctlX_ < 0) { ctlX_ = x; ctlY_ = y; }
  else if (x != ctlX_ || y != ctlY_) {
    int dx = x - ctlX_, dy = y - ctlY_;
    auto held = [&](int b) { return (dirHeld_ >> b & 1) != 0; };
    if (controlGrace_ > 0) driven_ = true;
    else if (std::abs(dx) <= 64 && std::abs(dy) <= 64) {
      // (sliding along a slanted wall moves on an axis with nothing held: one axis agreeing is enough)
      bool agree = (dx > 0 && held(kRight)) || (dx < 0 && held(kLeft)) || (dy > 0 && held(kDown)) || (dy < 0 && held(kUp));
      bool against = (dx > 0 && held(kLeft) && !held(kRight)) || (dx < 0 && held(kRight) && !held(kLeft)) ||
                     (dy > 0 && held(kUp) && !held(kDown)) || (dy < 0 && held(kDown) && !held(kUp));
      driven_ = agree && !against;
    }
    ctlX_ = x; ctlY_ = y;
  }
  if (controlGrace_ > 0) controlGrace_--;
}

// The photographer. After his "fuzzy pickles" every clean, lit frame is kept as the
// picture until his flash (the screen fades to white) freezes it; the photo's flag
// turning on then files it under that photo. Flags already on when watching starts
// (a loaded game) are not news.
void Engine::trackPhotos(bool printedNow) {
  const auto& spots = game_.photoSpots();
  if (printedNow && frame_ - photoCueAt_ > 600) {
    const std::string& t = guide_.recentText();
    size_t at = t.rfind("fuzzypickles");
    if (at != std::string::npos && t.size() - at < 24) {
      photoCueAt_ = frame_; photoArm_ = 60 * 20; photoFrozen_ = photoHave_ = false;
    }
  }
  if (photoArm_ > 0) {
    photoArm_--;
    const Ppu* ppu = snes_->ppu;
    if (!photoFrozen_) {
      if (photoHave_ && fadeMix_ > 40) photoFrozen_ = true;   // the flash: keep the frame before it
      else if (!ppu->forcedBlank && ppu->brightness == 15 && fadeMix_ < 8 && fieldVisible()) { photoCand_ = top_; photoHave_ = true; }
    }
  }
  uint32_t mask = 0;
  for (size_t i = 0; i < spots.size() && i < 32; i++) if (game_.eventFlag(spots[i].flag)) mask |= 1u << i;
  if (photoMaskOk_) {
    uint32_t fresh = mask & ~photoMask_;
    for (int i = 0; i < 32 && fresh; i++)
      if (fresh >> i & 1) {
        if (photoHave_ && photoArm_ > 0) {
          album_.put(i, photoCand_.data(), topW_, 224);
          ui_.toast("New photo in your album", "The photographer's picture is in Adventure > Album.");
        }
        photoArm_ = 0; photoHave_ = false;
      }
  }
  photoMask_ = mask; photoMaskOk_ = true;
  // A photo taken before the album kept them (an imported or older save) has no picture: the
  // next time the party stands at its spot, free on the field, that scene is filed instead.
  if (photoArm_ == 0 && (frame_ & 15) == 0 && mask) {
    int px = game_.posX(), py = game_.posY();
    for (int i = 0; i < 32 && i < (int)spots.size(); i++)
      if ((mask >> i & 1) && !album_.get(i) && std::abs(px - spots[i].x) < 40 && std::abs(py - spots[i].y) < 40) {
        const Ppu* ppu = snes_->ppu;
        if (ppu->forcedBlank || ppu->brightness < 15 || fadeMix_ > 8 || !fieldIdle()) break;
        album_.put(i, top_.data(), topW_, 224);
        ui_.toast("Photo filled in", "An old photo from before your album now shows this spot in the album.");
        break;
      }
  }
}

// Travel (Map tab): PSI Teleport through the game's own menus: PSI, Ness, Teleport alpha,
// the destination. The game then runs and teleports him, and closes its windows itself.
void Engine::startTravel(int dest) {
  const auto& ds = game_.teleportDests();
  if (dest < 0 || dest >= (int)ds.size()) return;
  int ness = -1;
  for (int s = 0; s < kMaxParty; s++) if (game_.partyMember(s) == 1) ness = s;
  if (ness < 0) { ui_.toast("Ness isn't in the party", "Only Ness can teleport the party."); return; }
  if (!fieldIdle()) { ui_.toast("Not right now", "Teleport from the open field, with no window up."); return; }
  equipSteps_ = {"PSI"};
  equipWho_ = ness;
  int users = 0;
  for (int s = 0; s < kMaxParty; s++) { int id = game_.partyMember(s); users += id == 1 || id == 2 || id == 4; }
  if (users > 1) equipSteps_.push_back("\x01who");
  // Cheat "Easy teleport": Teleport alpha needs a long, clear run and crashes into whatever is
  // in the way. With it on, Ness uses beta's spin instead, which needs only a little room: its "known" bit is set
  // just while the game's PSI menu is driven, and cleared again once the choice is made.
  bool beta = !(game_.teleportKnown() & 1);
  if (ui_.settings().cheatTeleport && !(game_.teleportKnown() & 2)) {
    snes_->ram[0x9839] |= 8; tempBeta_ = beta = true;
    betaAt_ = frame_; betaFromX_ = game_.posX(); betaFromY_ = game_.posY();
  }
  std::string tele = game_.psiLabel(beta ? 52 : 51);   // Teleport alpha (else beta)
  if (tele.rfind("PSI ", 0) == 0) tele.erase(0, 4);   // the field list names it without "PSI"
  equipSteps_.push_back(tele);
  equipSteps_.push_back(ds[dest].name);
  equipNoClose_ = true;
  equipStep_ = 0; equipTimer_ = 0; equipWait_ = 0; equipIdle_ = 0; equipCloses_ = 0; equipOpened_ = false; equipPickedIn_ = -1;
}

std::string Engine::mapDebug() const {
  const Ppu* p = snes_->ppu;
  char b[200];
  int h = p->bgLayer[0].hScroll & 0x3ff, v = p->bgLayer[0].vScroll & 0x3ff;
  int px = game_.posX() - 128, py = game_.posY() - 112;
  int camX = h + 1024 * (int)std::lround((px - h) / 1024.0), camY = v + 1024 * (int)std::lround((py - v) / 1024.0);
  snprintf(b, sizeof b, "drv %d fade %d blank %d br %d mode %d wide %d%d l0 %d cam %d,%d kb %d cap %d blk %d play %d", (int)driven_, fadeMix_, (int)p->forcedBlank, p->brightness, p->mode,
           (int)p->bgLayer[0].tilemapWider, (int)p->bgLayer[1].tilemapWider, (int)p->layer[0].mainScreenEnabled, camX - px, camY - py, (int)patches_.keyboardActive(), capN_, capBlack_, (int)(patches_.inGame() && game_.partyMember(0) && !startFlow_));
  return b;
}

void Engine::captureMap() {
  Ppu* ppu = snes_->ppu;
  if (!driven_) return;   // a cutscene's camera: the player hasn't been there
  if (ppu->forcedBlank || ppu->brightness < 15 || ppu->mode != 1) return;
  // A palette fade to a colour (e.g. the white flash) is not the real map. The fade
  // detector also reads a little on a bright scene that has no near-black pixel at all
  // (Onett's town by day: its darkest outline is just over its cut-off), and that
  // reading holds still; a real fade climbs fast. Skip only a strong or a changing one.
  int fadeWas = capFade_;
  capFade_ = fadeMix_;
  if (fadeMix_ > 40 || std::abs(fadeMix_ - fadeWas) > 4) return;
  if (!ppu->bgLayer[0].tilemapWider || !ppu->bgLayer[1].tilemapWider) return;
  if (!ppu->layer[0].mainScreenEnabled) return;
  int h = ppu->bgLayer[0].hScroll & 0x3ff, v = ppu->bgLayer[0].vScroll & 0x3ff;
  int px = game_.posX() - 128, py = game_.posY() - 112;
  // scroll holds the camera modulo 1024; pick the copy nearest the player
  int camX = h + 1024 * (int)std::lround((px - h) / 1024.0), camY = v + 1024 * (int)std::lround((py - v) / 1024.0);
  if (std::abs(camX - px) > 64 || std::abs(camY - py) > 64) return;
  // nothing new to record while the camera stands still
  if (std::abs(camX - lastCapX_) < 8 && std::abs(camY - lastCapY_) < 8 && frame_ - lastCapFrame_ < 240) return;
  lastCapX_ = camX; lastCapY_ = camY; lastCapFrame_ = frame_;
  // Only the screen pixels that land on the map's 4-pixel grid are drawn (1 in 16).
  const int k = WorldMap::kScale;
  int xs = -wideExtra_ + (((k - ((camX - wideExtra_) % k)) % k + k) % k);
  int ys = ((k - (camY % k)) % k + k) % k;
  int cols = (256 + wideExtra_ - 1 - xs) / k + 1, rows = (223 - ys) / k + 1;
  mapBuf_.resize((size_t)cols * rows);
  ppu_renderMapLayers(ppu, mapBuf_.data(), xs, ys, k, cols, rows);
  // The map palette on screen: one of the game's day/night (event flag) pairs? Then this
  // picture belongs to the flag's state now. (Its colours sit in palette slots 2..7.)
  {
    uint32_t hsh = 2166136261u;
    for (int i = 0x20; i < 0x80; i++) hsh = (hsh ^ ppu->cgram[i]) * 16777619u;
    if (hsh != palHash_) {
      palHash_ = hsh;
      palFlag_ = 0;
      // A palette can be one flag's own and another's stand-in (Ness's house by day is
      // both): its own flag first, which is the one that switches it here.
      for (int pass = 0; pass < 2 && !palFlag_; pass++)
        for (const auto& pv : game_.paletteVariants()) {
          const auto& set = pass == 0 ? pv.base : pv.alt;
          int same = 0;   // (water and the like cycle a few colours: most must match)
          for (int s = 0; s < 6; s++)
            for (int c = 1; c < 16; c++) same += ppu->cgram[0x20 + s * 16 + c] == set[s * 15 + c - 1];
          if (same >= 80) { palFlag_ = pv.flag; break; }
        }
    }
  }
  map_.capture(mapBuf_.data(), cols, rows, (camX + xs) / k, (camY + ys) / k, palFlag_, palFlag_ && game_.eventFlag(palFlag_));
  // Indoors (and in caves) the game draws a black void around the rooms; outdoor
  // scenery never uses pure black. A real share of void means: floor-plan map.
  size_t black = 0;
  for (uint32_t p : mapBuf_) black += (p & 0xffffff) == 0;
  bool indoorScene = black * 100 >= mapBuf_.size() * 12;
  capN_++; capBlack_ = mapBuf_.empty() ? -1 : (int)(black * 100 / mapBuf_.size());
  ui_.setIndoorScene(indoorScene, game_.posX(), game_.posY());
  map_.markKind((camX + xs) / k, (camY + ys) / k, cols, rows, indoorScene);
}

// Test save states (development builds): slot files next to the save.
std::string Engine::statePath(int slot) const { return saveDir_ + "/test" + std::to_string(slot) + ".st"; }

void Engine::refreshStateSlots() {
  int mask = 0;
  for (int s = 1; s <= 3; s++) if (std::ifstream(statePath(s)).good()) mask |= 1 << s;
  ui_.setStateSlots(mask);
}

void Engine::holdButton(int button, int frames) {
  if (button < 0 || button > 11) return;
  heldFrames_[button] = frames;
  setButton(button, true);
}

// Test builds: watch the picture while Ness walks. When the camera follows him, the
// picture must move exactly as far as he does (in quarter pixels); anything else is a
// judder the player would see. Log where, and save a snapshot to reproduce it.
void Engine::watchJudder(int px, int fx, int py, int fy, bool followX, bool followY) {
  const Ppu* ppu = snes_->ppu;
  long pos4x = (long)px * 4 + (fx * 4 + 128) / 256, pos4y = (long)py * 4 + (fy * 4 + 128) / 256;
  long cam4x = (long)ppu->snapH * 4 + shiftX4_, cam4y = (long)ppu->snapV * 4 + shiftY4_;
  auto wrap = [](long d) { d %= 4096; if (d > 2048) d -= 4096; if (d < -2048) d += 4096; return d; };
  if (judderHave_) {
    long mx = pos4x - judderPos4x_, my = pos4y - judderPos4y_;
    long cx = wrap(cam4x - judderCam4x_), cy = wrap(cam4y - judderCam4y_);
    bool moving = (mx || my) && std::labs(mx) < 64 && std::labs(my) < 64;   // walking, not a warp
    std::string why;
    if (moving && followX && judderFollowX_ && std::labs(cx - mx) > 1) why = "x";
    if (moving && followY && judderFollowY_ && std::labs(cy - my) > 1) why += "y";
    if (moving && (cx || cy) && !followX && !followY) why = "off-centre";
    if (!why.empty() && frame_ - judderLast_ > 600 && judderCount_ < 5) {
      judderLast_ = frame_;
      judderCount_++;
      std::string path = saveDir_ + "/judder" + std::to_string(judderCount_) + ".st";
      saveState(path);
      std::fprintf(stderr, "judder %s at %d,%d: moved %ld,%ld screen %ld,%ld -> %s\n", why.c_str(), px, py, mx, my, cx, cy, path.c_str());
      judderLog_ = "judder " + why + " at " + std::to_string(px) + "," + std::to_string(py);
    }
  }
  judderHave_ = true;
  judderPos4x_ = pos4x; judderPos4y_ = pos4y; judderCam4x_ = cam4x; judderCam4y_ = cam4y;
  judderFollowX_ = followX; judderFollowY_ = followY;
}

void Engine::computeSmoothScroll() {
  shiftX4_ = shiftY4_ = 0;
  const Ppu* ppu = snes_->ppu;
  // Field map only: mode 1 with the wide tilemap the map loader uses.
  if (!smoothScroll_ || ppu->mode != 1 || !ppu->bgLayer[0].tilemapWider || ppu->forcedBlank) return;
  // Everything read here was captured as this frame started drawing, so it matches
  // the scroll the frame was drawn with.
  const uint8_t* p = ppu->snapBuf[0];   // from $9870: player position, 8.8 fixed point
  const uint8_t* e = ppu->snapBuf[1];   // from $0A60: entity tables, 30 slots
  auto w = [](const uint8_t* b, int i) { return (int)(b[i] | b[i + 1] << 8); };
  int px = w(p, 7), py = w(p, 11), fx = p[6], fy = p[10];
  // The camera follows the player only away from map edges and outside scripted
  // moves; anywhere else it has no fraction to smooth.
  // The drawn frame may also be held a few pixels behind the camera (scrollFix, see
  // the PPU): the whole picture then moves by that much more.
  bool followX = ((ppu->snapH + ppu->scrollFixX) & 0x3ff) == ((px - 128) & 0x3ff);
  bool followY = ((ppu->snapV + ppu->scrollFixY) & 0x3ff) == ((py - 112) & 0x3ff);
  if (followX) shiftX4_ = ppu->scrollFixX * 4 + ((fx * 4 + 128) >> 8);
  if (followY) shiftY4_ = ppu->scrollFixY * 4 + ((fy * 4 + 128) >> 8);
  if (ui_.debugTools()) watchJudder(px, fx, py, fy, followX, followY);
  if (!shiftX4_ && !shiftY4_) return;
  // Sprites belonging to the party (entity slots 24-29) move with the camera, so they
  // already sit where they should; only world-fixed things need the offset.
  // Party members are drawn centred on their position, in pieces stacked above it, and the
  // game writes one character's pieces next to each other. A piece of something else (a
  // column of a car, a person behind) can sit on the same line for a moment; marking it
  // would leave that slice a fraction of a pixel behind the rest of its sprite. So each
  // member takes one run of neighbouring pieces: the one whose lowest piece is nearest its
  // feet, the longer run on a tie.
  bool partySprite[128] = {};
  for (int slot = 24; slot < 30; slot++) {
    if (w(e, 2 + 2 * slot) == 0xffff) continue;
    int sx = (int16_t)w(e, 0xB6 + 2 * slot), sy = (int16_t)w(e, 0xF2 + 2 * slot);
    auto on = [&](int s) {
      int cx = ppu->sprCx[s], cy = ppu->sprCy[s];
      return cx != -1000 && cx >= sx - 1 && cx <= sx + 1 && cy >= sy - 34 && cy <= sy + 2;
    };
    int best = -1, bestLen = 0, bestGap = 1 << 30;
    for (int s = 0; s < 128; s++) {
      if (!on(s) || (s > 0 && on(s - 1))) continue;   // the start of a run
      int len = 0, low = -1000;
      while (s + len < 128 && on(s + len)) { low = std::max(low, (int)ppu->sprCy[s + len]); len++; }
      int gap = std::abs(low - (sy - 1));
      if (gap < bestGap || (gap == bestGap && len > bestLen)) { best = s; bestLen = len; bestGap = gap; }
    }
    for (int k = 0; best >= 0 && k < bestLen; k++) partySprite[best + k] = true;
  }
  int off = PPU_WIDE_MAX - wideExtra_;
  for (int y = 0; y < 224; y++) {
    const uint8_t* src = &ppu->wideSource[y * PPU_WIDE_W + off];
    uint8_t* dst = &topFixed_[y * topW_];
    for (int x = 0; x < topW_; x++) {
      uint8_t s = src[x];
      dst[x] = s == 1 || (s & 0x80 && partySprite[s & 0x7f]);
    }
  }
}

void Engine::runFrame(bool shown) {
  if (!snes_) return;
  int req = ui_.takeStateRequest();   // between frames, never mid-frame
  if (req > 0) { saveState(statePath(req)); refreshStateSlots(); }
  if (req == -BottomUI::kResetSlot) { flush(); snes_reset(snes_, true); patches_.setInGame(false); powerOff_ = powerOffSaved_ = false; haltFrames_ = 0;
    std::remove((saveDir_ + "/resume.st").c_str()); ui_.setResume(false); startFlow_ = namingSeq_ = newGame_ = false; ach_.reset(); }
  if (req == -BottomUI::kResumeSlot) { if (loadState(saveDir_ + "/resume.st")) ui_.setResume(false); }
  else if (req < 0) loadState(statePath(-req));
  for (int b = 0; b < 12; b++)   // timed holds from the debug interface
    if (heldFrames_[b] > 0 && --heldFrames_[b] == 0) setButton(b, false);
  driveKeyboard();
  updateRunning();
  updateTextSpeed();
  menuNow_ = readMenu();
  driveEquip();
  driveMenu();
  if (ui_.takeSettingsChanged()) { applySettings(); writeSettings(setPath_, ui_.settings()); }
  auto t0 = std::chrono::steady_clock::now();
  snes_->ppu->skipRender = !shown;   // fast-forward frames nobody sees: no drawing
  snes_runFrame(snes_);
  snes_->ppu->skipRender = false;
  ach_.frame();
  ach_.tickPopup();
  auto t1 = std::chrono::steady_clock::now();
  frame_++;
  if (!shown) {   // keep the game state and companion data current, skip all drawing
    std::vector<uint8_t> printed = patches_.takeText();
    battleText(printed);
    bool playing = patches_.inGame() && game_.partyMember(0) && !startFlow_;
    if (playing) { for (uint8_t ch : printed) guide_.onTextChar(ch, tracker_); tracker_.update(game_); }
    return;
  }
  // The core fills widePixels for every line; copy out the centred window we want.
  const Ppu* ppu = snes_->ppu;
  int off = PPU_WIDE_MAX - wideExtra_;
  for (int y = 0; y < 224; y++)
    memcpy(&top_[y * topW_], &ppu->widePixels[y * PPU_WIDE_W + off], topW_ * sizeof(uint32_t));
  // The game has blanked its whole 4:3 picture to one colour (a scene change it covers
  // by clearing what it shows, as after the staff credits): background left in the
  // widescreen margins is stale tiles there, so they take that colour too. Sprites stay,
  // so characters can still walk in from the sides.
  topFlat_ = false;
  {
    uint32_t c0 = top_[wideExtra_];
    bool flat = true;
    for (int y = 0; y < 224 && flat; y++) {
      const uint32_t* row = &top_[y * topW_ + wideExtra_];
      for (int x = 0; x < 256; x++) if (row[x] != c0) { flat = false; break; }
    }
    topFlat_ = flat;
    if (flat && wideExtra_ > 0)
      for (int y = 0; y < 224; y++) {
        const uint8_t* src = &ppu->wideSource[y * PPU_WIDE_W + off];
        uint32_t* row = &top_[y * topW_];
        for (int x = 0; x < topW_; x++) {
          if (x == wideExtra_) x += 256;
          if (x < topW_ && !(src[x] & 0x80)) row[x] = c0;
        }
      }
  }
  computeSmoothScroll();
  wide_.draw(top_.data(), topFixed_.data(), topW_, wideExtra_);
  // Fades to a colour (the white flash when the party is sent home, and the like): the
  // whole picture lifts, so even its darkest pixel is bright, while a normal scene always
  // has near-black outlines somewhere. Follow that in the margins and on the bottom screen.
  // Every pixel is checked (stopping at the first dark one, usually within a few rows): a
  // sparse grid could miss all the outlines on a bright map like Onett's grass, and as the
  // camera scrolled it did on some frames but not others, flickering the lower screen green.
  // A real fade also builds up over many frames, so one frame alone never counts.
  {
    int minLum = 255;
    for (int y = 0; y < 224 && minLum > 36; y++) {
      const uint32_t* row = &top_[y * topW_ + wideExtra_];
      for (int x = 0; x < 256; x++) {
        uint32_t p = row[x];
        int l = ((p >> 16 & 255) + (p >> 8 & 255) + (p & 255)) / 3;
        if (l < minLum) { minLum = l; if (l <= 36) break; }
      }
    }
    fadeFrames_ = minLum > 36 ? fadeFrames_ + 1 : 0;
    fadeMix_ = fadeFrames_ >= 2 ? std::max(0, std::min(256, (minLum - 36) * 256 / (200 - 36))) : 0;
    long r = 0, g = 0, b = 0, total = 0;
    if (fadeMix_ > 0)   // the colour it fades to: the picture's average
      for (int y = 4; y < 224; y += 11)
        for (int x = wideExtra_ + 3; x < wideExtra_ + 256; x += 9) {
          uint32_t p = top_[y * topW_ + x];
          r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; total++;
        }
    // Only during play: the boot intro's TV static and white flash, the title and the file
    // select are bright everywhere too, and would tint the black 4:3 margins (green).
    if (!patches_.inGame() || startFlow_) fadeMix_ = 0;
    if (fadeMix_ > 0) flatColor_ = (uint32_t)(r / total) << 16 | (uint32_t)(g / total) << 8 | (uint32_t)(b / total);
    snes_->ppu->wideBackdrop = fadeMix_ > 0;
  }  // Only track once a real game is in progress: the title screen's attract demo
  // loads demo parties and story flags that must not tick objectives.
  // Between the file-select menu and the first view of the game world, party memory
  // can still hold the title demo's party, so nothing is tracked or shown from it.
  if (patches_.fileSelectCount() != lastFileSelects_) { lastFileSelects_ = patches_.fileSelectCount(); startFlow_ = true; }
  if (startFlow_ && fieldVisible()) startFlow_ = false;
  bool playing = patches_.inGame() && game_.partyMember(0) && !startFlow_;
  ui_.setInGame(patches_.inGame());
  // Every character the game prints feeds the guide's dialogue triggers.
  std::vector<uint8_t> printed = patches_.takeText();
  if (playing) for (uint8_t ch : printed) guide_.onTextChar(ch, tracker_);
  for (uint8_t ch : printed) { rawText_.push_back(ch); if (rawText_.size() > 400) rawText_.erase(rawText_.begin()); }
  battleText(printed);
  // After saving, "End" makes the game ask for the power to be switched off, and it then
  // waits forever. Offer the console's reset instead (the save is already written).
  if (!printed.empty()) {
    const std::string& t = guide_.recentText();
    size_t at = t.rfind("poweroffinsteadofjustpressingreset");
    if (at != std::string::npos && t.size() - at < 60) powerOff_ = powerOffSaved_ = true;
  }
  // Also when a snapshot is loaded at that screen: the game spinning in its wait-forever
  // loop for a whole second means it is waiting for the power switch.
  haltFrames_ = patches_.halted() ? haltFrames_ + 1 : 0;
  if (haltFrames_ >= 60) powerOff_ = true;
  ui_.setPowerOffSaved(powerOffSaved_);
  {   // Jeff's toolbox: say where an overnight repair from it went. Its own note is the
      // only one: the fixed item counts as already seen, so no "You got an item!" follows.
    ToolboxRepair r;
    while (takeToolboxRepair(r)) {
      std::string what = game_.itemName(r.from) + " is now " + game_.itemName(r.to);
      if (r.wentTo == 0) ui_.toast("Fixed in the toolbox", what + ". No one has room, so it waits in the toolbox.");
      else if (r.wentTo != 3) ui_.toast("Fixed from the toolbox", what + ", in " + game_.character(r.wentTo).name + "'s Goods (Jeff's are full).");
      else ui_.toast("Fixed from the toolbox", what + ", in Jeff's Goods.");
      if (r.wentTo != 0 && invKnown_) invPrev_[r.to]++;
    }
  }
  if (playing && frame_ % 10 == 0) noticeNewItems();
  if (playing) trackPhotos(!printed.empty()); else photoMaskOk_ = false;
  if (playing && ui_.settings().cheatNoDadCall) {
    // Dad's "take a break" call: the game counts a timer at $9E54 down by one every 256
    // frames from 1687 (about two hours) and phones when it reaches 0. Keep it full.
    uint8_t* r = snes_->ram;
    if ((r[0x9E54] | r[0x9E55] << 8) < 1687) { r[0x9E54] = 1687 & 255; r[0x9E55] = 1687 >> 8; }
  }
  if (playing) {
    tracker_.update(game_);
    if (frame_ % 30 == 0) {
      ui_.notify(guide_.evaluate(game_, tracker_));
    }
    trackControl();
    if (frame_ % 8 == 0 && !patches_.keyboardActive()) {
      auto c0 = std::chrono::steady_clock::now();
      captureMap();
      double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c0).count();
      if (ms > timeCapture_) timeCapture_ = ms;
    }
    if (newGame_ && !tracker_.introDone) {   // the player has control once their own input moves Ness
      int x = game_.posX(), y = game_.posY();
      if (dirHeld_ && lastPX_ >= 0 && (x != lastPX_ || y != lastPY_)) { tracker_.introDone = true; tracker_.dirty = true; }
      lastPX_ = x; lastPY_ = y;
    }
  }
  auto u0 = std::chrono::steady_clock::now();
  chooseBottomScreen();
  ui_.draw(canvas_, frame_);
  // The bottom screen joins the top screen's fades to a colour, easing back afterwards.
  flatMix_ = std::max(fadeMix_, flatMix_ - 16);
  if (flatMix_ > 0) canvas_.blendAll(flatColor_, flatMix_);
  auto u1 = std::chrono::steady_clock::now();
  double emu = std::chrono::duration<double, std::milli>(t1 - t0).count();
  double ui = std::chrono::duration<double, std::milli>(u1 - u0).count();
  if (emu > timeEmu_) timeEmu_ = emu;
  if (ui > timeUi_) timeUi_ = ui;
  if (frame_ % 600 == 0) flush(frame_ % 3600 == 0, true);   // the map (larger) once a minute
  // Every minute of play, refresh the resume snapshot (copied here, written off-thread),
  // so even a forced close loses at most a minute.
  if (frame_ % 3600 == 0 && playing && !namingSeq_ && !powerOff_) {
    auto st = std::make_shared<std::vector<uint8_t>>(4 << 20);
    st->resize(snes_saveState(snes_, st->data()));
    std::string path = saveDir_ + "/resume.st";
    writeFileAtomicLater(path, std::string(st->begin(), st->end()));
  }
  drawAchievement();   // last: nothing after it reads the picture
}

// A RetroAchievements pop-up: slides in at the top right of the top screen, holds about
// four seconds, slides back out. Drawn over the finished picture and kept out of the
// smooth-scroll offset, like the game's own windows.
void Engine::drawAchievement() {
  Achievements::Popup* p = ach_.popup();
  if (!p) return;
  const Font& f = game_.font();
  Canvas probe(1, 1);
  probe.setFont(&f);
  int textW = std::max({probe.textWidth(p->head), probe.textWidth(p->title), probe.textWidth(p->sub)});
  int w = std::min(topW_ - 8, std::max(150, 46 + textW + 6)), h = 42;
  Canvas c(w, h);
  c.setFont(&f);
  const uint32_t key = 0xff00ff;
  c.clear(key);
  c.panel(0, 0, w, h, 0x261f44, 0xf8cf4a);
  if (!p->badge.empty()) c.picture(p->badge.data(), 32, 32, 5, 5);
  else { c.fill(5, 5, 32, 32, 0x15122a); c.frame(5, 5, 32, 32, 0x8f88ad); c.text(15, 13, "RA", 0x8f88ad); }
  c.setClip(42, 0, w - 4, h);
  c.text(43, 1, p->head, 0xf8cf4a);
  c.text(43, 14, p->title, 0xf2f0ea);
  c.text(43, 27, p->sub, 0x8f88ad);
  c.resetClip();
  int t = p->t, slide = 0;
  const int in = Achievements::kPopupIn, hold = Achievements::kPopupHold, out = Achievements::kPopupOut;
  if (t < in) slide = (w + 8) * (in - t) * (in - t) / (in * in);
  else if (t >= in + hold) slide = (w + 8) * (t - in - hold) * (t - in - hold) / (out * out);
  int x0 = topW_ - w - 4 + slide, y0 = 4;
  const uint32_t* src = c.data();
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int tx = x0 + x;
      if (tx < 0 || tx >= topW_) continue;
      uint32_t px = src[y * w + x];
      if (px == key) continue;
      top_[(y0 + y) * topW_ + tx] = px;
      topFixed_[(y0 + y) * topW_ + tx] = 1;
    }
}

void Engine::setApuSpeed(double scale) {
  if (snes_) snes_->apuSpeed = scale > 0.0 ? scale : 1.0;
}

void Engine::catchupApuFraction(double frameFraction) {
  if (snes_ && frameFraction > 0.0) snes_runApuFrames(snes_, frameFraction);
}

void Engine::audio(int16_t* out, int frames) {
  if (!snes_) return;
  snes_setSamples(snes_, out, frames);
  if (ui_.takeTapSound()) clickAt_ = 0;
  if (clickAt_ < 0) return;
  // A tap on the lower screen: a short, soft blip a little like the game's own, falling
  // from 1.9 to 1.3 kHz over 40 ms, mixed under the game's sound.
  const double rate = frames * 60.0, len = 0.04 * rate;
  for (int i = 0; i < frames && clickAt_ < len; i++, clickAt_++) {
    double u = clickAt_ / len, t = clickAt_ / rate;
    clickPhase_ += 6.283185307179586 * (1900 - 600 * u) / rate;
    double s = std::sin(clickPhase_), sq = s > 0 ? 1.0 : -1.0;
    double env = std::exp(-t * 80.0) * std::min(1.0, clickAt_ / (0.002 * rate));
    int v = (int)(2400 * env * (0.6 * s + 0.4 * sq));
    for (int ch = 0; ch < 2; ch++) out[2 * i + ch] = (int16_t)std::clamp((int)out[2 * i + ch] + v, -32768, 32767);
  }
  if (clickAt_ >= len) { clickAt_ = -1; clickPhase_ = 0; }
}

void Engine::saveBattery(bool later) {
  std::vector<uint8_t> buf(0x20000);
  int n = snes_saveBattery(snes_, buf.data());
  if (n <= 0) return;
  buf.resize(n);
  if (buf == lastSram_) return;
  // A failed or interrupted write never damages the save (see writeFileAtomic); only a
  // save that really reached storage counts as written (else it is tried again).
  if (later) { writeFileAtomicLater(srmPath_, std::string(buf.begin(), buf.end())); lastSram_ = buf; }
  else if (writeFileAtomic(srmPath_, buf.data(), buf.size())) lastSram_ = buf;
}

// The app is going to the background or closing: if a game is under way, keep an
// exact snapshot so the next start can carry on from this very moment.
void Engine::suspend() {
  if (!snes_) return;
  flush();
  if (patches_.inGame() && game_.partyMember(0) && !startFlow_ && !namingSeq_ && !powerOff_)
    saveState(saveDir_ + "/resume.st");
}

void Engine::flush(bool all, bool later) {
  if (!snes_) return;
  if (!later) waitForWrites();   // nothing queued may land after these
  // a background write that failed (storage full, say) is written again
  if (takeWriteFailed(srmPath_)) lastSram_.clear();
  saveBattery(later);
  if (takeWriteFailed(trkPath_)) tracker_.dirty = true;
  if (takeWriteFailed(mapPath_)) map_.touched();
  if (takeWriteFailed(albumPath_)) album_.touched();
  if (tracker_.dirty || frame_ % 600 == 0) tracker_.save(trkPath_, later);
  if (all && map_.dirty()) map_.save(mapPath_, later);
  if (album_.dirty()) album_.save(albumPath_, later);
  if (ui_.journal().dirty()) {
    std::string j = ui_.journal().save();
    if (later) writeFileAtomicLater(journalPath_, std::move(j)); else writeFileAtomic(journalPath_, j);
  }
}

bool Engine::saveState(const std::string& path) {
  std::vector<uint8_t> st(4 << 20);
  int n = snes_saveState(snes_, st.data());
  return n > 0 && writeFileAtomic(path, st.data(), (size_t)n);
}
int Engine::importSave(const uint8_t* d, size_t n) {
  // The game's save: 0x2000 bytes, three files each written twice, every copy in a 0x500
  // block that starts with the game's own signature.
  const size_t kSram = 0x2000;
  if (!snes_ || !d || n < kSram || n > 0x10000) return 1;
  bool sig = false;
  for (size_t k = 0; k < 6; k++) sig = sig || memcmp(d + k * 0x500, "HAL Laboratory, inc.", 20) == 0;
  if (!sig) return 1;
  flush();   // what is on screen now, saved as it stands, before it is set aside
  waitForWrites();   // and no older write still queued can land on top of the new save
  for (const std::string& p : {srmPath_, trkPath_, mapPath_, saveDir_ + "/resume.st"}) {
    auto old = readFile(p);
    if (!old.empty() && !writeFileAtomic(p + ".before-import", old.data(), old.size())) return 2;
  }
  std::vector<uint8_t> s(d, d + kSram);
  if (!writeFileAtomic(srmPath_, s.data(), s.size())) return 2;
  lastSram_ = s;
  // A different playthrough: the companion's own records start again with it (missions
  // catch up with the story by themselves; the map fills in as it is walked).
  std::remove((saveDir_ + "/resume.st").c_str());
  std::remove(trkPath_.c_str());
  std::remove(mapPath_.c_str());
  tracker_ = Tracker();
  tracker_.catchUp = true;   // the save's own progress, caught up as it loads
  map_ = WorldMap();
  album_.clear(); std::remove(albumPath_.c_str());
  map_.setFlagReader([this](int f) { return game_.eventFlag(f); });
  for (int& lv : hapLevel_) lv = 0;
  // Back to the title, as a reset does, with the new save in the cartridge.
  snes_reset(snes_, true);
  snes_loadBattery(snes_, s.data(), (int)s.size());
  patches_.setInGame(false); patches_.forgetFrames();
  powerOff_ = powerOffSaved_ = false; haltFrames_ = 0;
  ui_.setResume(false);
  startFlow_ = namingSeq_ = newGame_ = false;
  creditsPhase_ = 0; preBattle_ = prePhase_ = 0; ui_.setPreBattle(0);
  invKnown_ = false;
  ach_.reset();
  return 0;
}

bool Engine::loadState(const std::string& path) {
  auto st = readFile(path);
  // A snapshot carries the cartridge's save memory as it was when taken, which can be
  // older than the game's own saves since (a save, then quitting from the power-off
  // prompt, keeps the older snapshot). The in-game save files stay as they are now.
  std::vector<uint8_t> battery(0x20000);
  int nb = snes_saveBattery(snes_, battery.data());
  bool ok = !st.empty() && snes_loadState(snes_, st.data(), (int)st.size());
  if (ok && nb > 0) snes_loadBattery(snes_, battery.data(), nb);
  if (ok) {
    tempBeta_ = false;   // the loaded game has its own PSI flags
    patches_.setInGame(game_.partyMember(0) != 0);
    patches_.forgetFrames();
    creditsPhase_ = 0;
    for (int& lv : hapLevel_) lv = 0;   // its levels are where the count starts
    preBattle_ = prePhase_ = 0; ui_.setPreBattle(0);
    // a snapshot starts mid-game: no naming flow, no opening in progress
    startFlow_ = namingSeq_ = newGame_ = kbSigValid_ = false;
    driven_ = true; ctlX_ = -1;   // a snapshot: the party stands where the player left it
    photoMaskOk_ = false; photoArm_ = 0;   // its photos were taken before: not news
    powerOff_ = powerOffSaved_ = false; haltFrames_ = 0;
    invKnown_ = false;   // its goods are where the count starts, not news
    lastFileSelects_ = patches_.fileSelectCount();
    ach_.reset();
  }
  return ok;
}

}  // namespace ebt

namespace ebt {
std::pair<int, int> Engine::cmdLabelsShown() const {
  Ppu* p = snes_->ppu;
  uint16_t map = p->bgLayer[p->textLayer].tilemapAdr;
  int n = 0;
  for (int i : cmdLabels_)
    n += p->vram[(map + i)  & 0x7fff] == cmdTiles_[i] ? (p->bg3CellMaskOn && p->bg3CellMask[i] ? 1000 : 1) : 0;   // shown + 1000 * hidden
  return {n, (int)cmdLabels_.size()};
}
}  // namespace ebt

namespace ebt {
// The battle PSI list's "To one of us / PP Cost" window (columns 1-11, rows 3-8 of the text
// layer), kept while it is whole so it can be shown on its own when the game refuses a PSI.
void Engine::recordPsiInfo() {
  Ppu* ppu = snes_->ppu;
  uint16_t map = ppu->bgLayer[ppu->textLayer].tilemapAdr;
  auto T = [&](int x, int y) { return (uint16_t)ppu->vram[(map + y * 32 + x) & 0x7fff]; };
  auto corner = [&](uint16_t t) { return (t & 0x3ff) == 0x010 || (t & 0x3ff) == 0x013; };   // plain, or over another window
  bool ok = corner(T(1, 3)) && corner(T(11, 3)) && T(1, 8) == 0xbc10 && T(11, 8) == 0xfc10;
  for (int x = 2; ok && x <= 10; x++) ok = T(x, 3) == 0x3c11 && T(x, 8) == 0xbc11;
  for (int y = 4; ok && y <= 7; y++) {
    ok = T(1, y) == 0x3c12 && T(11, y) == 0x7c12;
    for (int x = 2; ok && x <= 10; x++) ok = (T(x, y) & 0x3ff) >= 0x40;
  }
  if (!ok) return;
  for (int y = 0; y < 6; y++)
    for (int x = 0; x < 11; x++) psiInfo_[y * 11 + x] = T(1 + x, 3 + y);
  psiInfoOk_ = true;
}
}  // namespace ebt

namespace ebt {
// The command window's label tiles: text is drawn into tiles of its own, so a tile used once
// in the window is its own (border pieces and blanks repeat; corners share one tile, flipped).
void Engine::findCmdLabels() {
  std::map<int, int> uses;
  for (uint16_t t : cmdTiles_) uses[t & 0x3ff]++;
  cmdLabels_.clear();
  for (int i = 0; i < 8 * kCmdW; i++) {
    int t = cmdTiles_[i] & 0x3ff;
    bool cursor = t == 0x041 || t == 0x051 || t == 0x28d || t == 0x29d;
    if (t && !cursor && uses[t] == 1) cmdLabels_.push_back(i);
  }
}
}  // namespace ebt
