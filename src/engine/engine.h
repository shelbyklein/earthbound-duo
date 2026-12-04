// Public engine API shared by every frontend (desktop SDL, headless, Android).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "achievements.h"
#include "album.h"
#include "bottom_ui.h"
#include "patches.h"
#include "widebox.h"
#include "worldmap.h"

struct Snes;

namespace ebt {

// SNES pad bit order used by setButton().
enum Button { kB, kY, kSelect, kStart, kUp, kDown, kLeft, kRight, kA, kX, kL, kR };

class Engine {
 public:
  void grantControl(int frames) { controlGrace_ = frames; }   // tools: a teleport counts as the player's own move
  bool anyBanner = false;   // tests: keep any banner's letters as the smash picture (YOU WON! too)
  // tests: the command window's own label tiles on screen and not hidden (and how many it has)
  std::pair<int, int> cmdLabelsShown() const;
  const WideBox& wideBox() const { return wide_; }   // tests
  Engine();
  ~Engine();
  // saveDir: where the battery save (.srm) and companion data (.ebt) live.
  bool loadRom(const uint8_t* data, size_t size, const std::string& saveDir);
  void setButton(int button, bool pressed);
  // Extra columns rendered on each side of the 256-pixel picture (0 = 4:3 original, 72 = 16:9).
  void setWidescreen(int extraColumns);
  int widescreen() const { return wideExtra_; }
  void runFrame(bool shown = true);      // one 60 Hz game tick + UI redraw (shown = false: no drawing)
  void flush(bool all = true, bool later = false);   // write saves (all: the map too; later: in the background, else now and on storage, for pause/exit)
  void suspend();                        // flush, plus a resume snapshot if a game is under way

  // Video. Pixels are 0x00RRGGBB.
  const uint32_t* topPixels() const { return top_.data(); }
  const Patches& patches() const { return patches_; }
  std::vector<uint8_t> rawText_;
  bool fieldIdleNow() const { return fieldIdle(); }   // tests: free on the field, nothing on screen
  std::string goodsDebug() const;
  std::string mapDebug() const;   // tests: why the explored map is or is not recording   // tests: where a Use / Give / Drop has got to
  bool bannerSeen() const { return bannerPrev_; }   // tests: the big-letter banner is up   // tests: the last codes the game's text printer drew
  int topW() const { return topW_; }
  int topH() const { return 224; }
  // Sub-pixel scrolling. When the camera is following the walking player, the game
  // can only scroll whole pixels, so the picture steps 1 or 2 pixels in turn. The
  // frontend instead draws the scrolling layers offset by the leftover fraction,
  // in quarter pixels toward +x/+y (negative when the drawn frame is ahead). Pixels flagged 1 in topFixed() (text
  // windows and the party's own sprites) are drawn without the offset.
  MenuView menuDebug() { return readMenu(); }
  int menuDebugDp() const { return patches_.menuDp(); }
  bool menuDebugActive() const { return patches_.menuActive(); }
  int topShiftX4() const { return shiftX4_; }
  int topShiftY4() const { return shiftY4_; }
  const uint8_t* topFixed() const { return topFixed_.data(); }
  void setSmoothScroll(bool on) { smoothScroll_ = on; }
  // R1 held (modern controls) or touch FF toggle: the frontend runs extra game frames per refresh.
  // also while Equip / bicycle automation runs: its menus are hidden, so finish it fast
  bool fastForward() const { return fastForward_ || fastForwardToggle_ || !equipSteps_.empty(); }
  bool fastForwardToggled() const { return fastForwardToggle_; }
  void setFastForwardToggle(bool on) { fastForwardToggle_ = on; }
  bool toggleFastForward() { fastForwardToggle_ = !fastForwardToggle_; return fastForwardToggle_; }
  bool autoRun() const { return autoRun_; }
  // When false (single-screen closed landscape), keep the native SNES battle HUD and shop hints visible on the main screen.
  void setCompanionVisible(bool visible) { companionVisible_ = visible; }
  // Dialogue & battle text scroll speed override: 0 = Game default, 1 = Fast, 2 = Instant.
  void setTextSpeedMode(int mode) { textSpeedMode_ = mode < 0 ? 0 : mode > 2 ? 2 : mode; }
  // Test builds: the last judder recorded (see watchJudder), once.
  std::string takeJudderNote() { std::string s = judderLog_; judderLog_.clear(); return s; }
  const uint32_t* bottomPixels() const { return canvas_.data(); }
  int bottomW() const { return canvas_.w(); }
  int bottomH() const { return canvas_.h(); }
  void setBottomSize(int w, int h) {
    if (w < 340) w = 340;
    if (w > 860) w = 860;
    if (h < 268) h = 268;
    if (h > 620) h = 620;
    if (canvas_.w() != w || canvas_.h() != h) canvas_ = Canvas(w, h);
  }

  // Audio: interleaved stereo for the frame just run (sampleRate / 60 frames).
  void audio(int16_t* out, int frames);
  // Inverse APU clock scaling so music stays at normal 1x speed & pitch during fast-forward.
  void setApuSpeed(double scale);
  void catchupApuFraction(double frameFraction);

  // Bottom-screen input, in bottom-canvas coordinates.
  void touch(int x, int y, int action) { ui_.touch(x, y, action); }
  void uiAction(UiAction a) { ui_.action(a); }

  // Development access.
  Snes* snes() { return snes_; }
  GameData& game() { return game_; }
  Tracker& tracker() { return tracker_; }
  Guide& guide() { return guide_; }
  BottomUI& ui() { return ui_; }
  WorldMap& worldMap() { return map_; }
  Album& album() { return album_; }
  Achievements& achievements() { return ach_; }
  // Worst time (ms) in each part of a frame since the last call: emulation, map capture, bottom screen.
  void takeTimes(double& emu, double& capture, double& ui) { emu = timeEmu_; capture = timeCapture_; ui = timeUi_; timeEmu_ = timeCapture_ = timeUi_ = 0; }
  bool loadState(const std::string& path);
  // A battery save from another EarthBound (USA) playthrough (an emulator's .srm, or one
  // dumped from a cartridge) replaces this one; the old files are kept as *.before-import
  // and the game restarts at its file select. 0 = done, 1 = not an EarthBound save,
  // 2 = could not be written.
  int importSave(const uint8_t* data, size_t size);
  // Development: hold a pad button for a number of frames (for scripted testing).
  void holdButton(int button, int frames);
  bool saveState(const std::string& path);

 private:
  void saveBattery(bool later);
  void driveKeyboard();        // feeds queued bottom-keyboard taps to the game
  void chooseBottomScreen();   // companion / ambient / keyboard / battle
  bool updateBattle();         // battle on screen: fills the battle view, returns false otherwise
  MenuView readMenu();         // the open game menu (empty if none)
  void driveMenu();            // steers a game menu's cursor to a tapped item, then confirms
  MenuView menuNow_;
  void driveEquip();           // runs an equipment change through the game's Equip menu
  std::vector<std::string> equipSteps_;
  size_t equipStep_ = 0;
  int equipTimer_ = 0, equipWait_ = 0, equipIdle_ = 0, equipWho_ = -1, equipCloses_ = 0, equipPickedIn_ = -1;
  bool equipOpened_ = false;
  int menuGoal_ = -1, menuSteps_ = 0, menuLinger_ = 0;
  int menuWho_ = 0;            // party member last picked in a "Who?" menu
  int menuBad_ = 0, menuLastSlot_ = -1, menuLastBtn_ = -1;   // steering memory for the current choice
  MenuView lastCmd_;            // the command menu as last seen this battle
  int lastActive_ = 0;          // whose turn it was then
  int prevId_[32] = {}, prevHp_[32] = {};   // enemy slots last frame (defeats)
  int stable_[32] = {};                      // frames each enemy slot has held the same living enemy
  std::set<int> battleKinds_;                // kinds counted as fought in this battle
  uint8_t battleBg_ = 0x03;                   // the battle background's layers (bit per BG)
  int battleFrames_ = 0;
  int preBattle_ = 0;           // frames left of the pre-battle swirl (no battle yet)
  int swirlX_ = 0, swirlY_ = 0; // where the party was when the swirl last ran
  int prePhase_ = 0, swirlRun_ = 0;   // the pre-battle phase (1 swirl, 2 fading out) and the swirl's length so far
  static constexpr int kCmdW = 32;   // command window record: BG3 rows 0-7, all 32 columns (a 7-command window reaches column 28)
  uint16_t cmdTiles_[8 * kCmdW] = {};
  uint16_t cmdRecs_[5][8 * kCmdW] = {};   // each member's command window as last seen (0: anyone else)
  std::vector<int> cmdLabels_;  // cells of cmdTiles_ holding the window's own text tiles
  bool bg3Battle_ = false;      // hide battle windows on the top screen (applyBg3Mask)
  bool bg3List_ = false;        // ... including the Goods/PSI list rows
  void applyBg3Mask();
  std::map<int, int> invPrev_;   // the party's goods as last counted (item id -> how many)
  std::vector<int> invParty_;
  bool invKnown_ = false;
  void noticeNewItems();
  bool battleWon_ = false;
  std::map<int, int> memberHp_;   // battle effects: each member's HP as last seen
  bool bannerPrev_ = false;
  int smashWait_ = 0, mortalWait_ = 0;
  int guestHp_[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // party-side guest battlers HP (-1 none)
  std::string battleTxt_;
  void battleText(const std::vector<uint8_t>& printed);
  int targetWant_ = -1, targetTries_ = 0, targetCool_ = 0, targetDir_ = 0, targetLast_ = -1;   // stepping the target cursor to a tapped enemy            // this battle was won (victory screen)
  std::map<int, CharInfo> battleStart_;   // the party as this battle began
  int dropItem_ = 0;                       // this battle's item drop (RAM 0xAA10 as last seen)
  int equipQuiet_ = 0;          // frames after a bottom-screen equip with no menu screen
  int fadeMix_ = 0;             // how far the top screen has faded to a colour (0..256)
  int fadeFrames_ = 0;          // frames in a row the top screen has had no dark pixel
  uint32_t flatColor_ = 0;
  int flatMix_ = 0;             // how far the bottom screen is mixed towards it (0..256)
  bool listChosen_ = false;     // the command cursor is on Goods/PSI
  int listHold_ = 0;            // frames to keep the list rows hidden
  MenuView lastList_;           // the battle list (Goods, PSI...) last open
  int listGrace_ = 0;           // frames it stays on the bottom screen after it closes
  bool listWasUp_ = false;      // a battle list took input last frame
  bool noPP_ = false;           // the game is saying "Not enough PP" for the PSI just picked
  uint16_t psiInfo_[6 * 11] = {};   // the PSI "To one of us / PP Cost" window's cells, as last seen whole
  bool psiInfoOk_ = false;
  void recordPsiInfo();
  void findCmdLabels();
  uint32_t battleTint_ = 0x6a8a5a;
  bool cmdRecorded_ = false;
  bool cmdEver_ = false;    // cmdTiles_ were recorded at some point (kept across battles)
  WideBox wide_;            // the field text box across the widescreen
  bool battleMenu_ = false;
  bool companionVisible_ = true;
  int choosing_ = 0;            // in battle: a command, target or item being picked (frames left)
  bool battleCounted_ = false; // this battle's enemies have been counted in the compendium
  int battleGone_ = 0;
  // The ending's credits: 1 = cast (and the dark scene after it), 2 = staff roll, 3 = dark after it.
  int creditsPhase_ = 0, creditsWait_ = 0;
  bool hapWon_ = false;
  int hapLevel_[5] = {};   // each character's level last frame, for the level-up vibration
  bool topFlat_ = false;   // the game's 4:3 picture is all one colour this frame
  std::vector<std::pair<int, int>> keyQ_;
  int keyPhase_ = 0, keyTimer_ = 0, keyIdle_ = 0;
  bool namingSeq_ = false;     // inside the new-game naming screens
  int lastPrompt_ = -1;
  double timeEmu_ = 0, timeCapture_ = 0, timeUi_ = 0;
  bool newGame_ = false;
  bool startFlow_ = false;
  bool kbPrev_ = false;         // the keyboard was open last frame
  NameEntryView lastEntry_;     // keyboard state as last read while its routine ran      // between the file-select menu and the first view of the world
  int lastFileSelects_ = 0;
  bool fieldVisible(bool fading = false) const;   // the field on screen; fading: also while it fades (a door)
  int dirHeld_ = 0, lastPX_ = -1, lastPY_ = -1;
  // The map records only where the player has been: the last step the party took was
  // the player's own (a held direction that agrees with it), not a cutscene's.
  bool driven_ = true;
  int ctlX_ = -1, ctlY_ = -1, controlGrace_ = 0;
  void trackControl();
  uint16_t kbSig_[6] = {};
  bool kbSigValid_ = false;
  int lastCapX_ = -9999, lastCapY_ = -9999;
  uint64_t lastCapFrame_ = 0;
  int capN_ = 0, capBlack_ = -1;   // tests: captures taken, and the last one's share of black (%)
  int capFade_ = 0;                  // the fade reading at the last map capture check
  uint32_t palHash_ = 0;             // the map palette last checked for a day/night pair
  int palFlag_ = 0;                  // its event flag (0: none)
  Snes* snes_ = nullptr;
  std::vector<uint8_t> rom_;
  std::vector<uint32_t> top_;
  std::vector<uint8_t> topFixed_ = std::vector<uint8_t>(512 * 224);
  int shiftX4_ = 0, shiftY4_ = 0;
  int clickAt_ = -1;            // the tap click being mixed in (samples into it; -1 none)
  double clickPhase_ = 0;
  bool smoothScroll_ = true;
  void computeSmoothScroll();
  void watchJudder(int px, int fx, int py, int fy, bool followX, bool followY);
  bool judderHave_ = false, judderFollowX_ = false, judderFollowY_ = false;
  long judderPos4x_ = 0, judderPos4y_ = 0, judderCam4x_ = 0, judderCam4y_ = 0;
  uint64_t judderLast_ = 0;
  int judderCount_ = 0;
  std::string judderLog_;
  void applySettings();
  bool fieldIdle(bool fading = false, bool staleText = false) const;   // open field, nothing but the world on screen
  void updateRunning();        // hold-B running (modern controls)
  void updateTextSpeed();      // optional dialogue / battle text scroll speed override
  int pressedAs_[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};   // what each held button was sent as
  bool powerOff_ = false;      // the game is waiting for the power to be switched off
  bool powerOffSaved_ = false; // ...and it said so right after a save
  int haltFrames_ = 0;
  bool running_ = false, runSet_ = false, autoRun_ = false, fastForward_ = false, fastForwardToggle_ = false;
  int textSpeedMode_ = 0;
  bool textSpeedSet_ = false;
  void startBicycle();         // Y: get on / off the bicycle through the game's Goods menu
  std::string setPath_;
  int topW_ = 400;
  int wideExtra_ = 72;   // 400x224, 16:9
  Canvas canvas_;
  GameData game_;
  Tracker tracker_;
  Guide guide_;
  BottomUI ui_;
  Patches patches_;
  WorldMap map_;
  std::vector<uint32_t> mapBuf_;
  void captureMap();
  // The photographer: his "fuzzy pickles" line arms a watch that keeps the last clean
  // frame before his flash; the photo's own flag turning on puts that frame in the album.
  Album album_;
  Achievements ach_;
  void drawAchievement();   // the RetroAchievements pop-up, top right of the top screen
  void trackPhotos(bool printedNow);
  int photoArm_ = 0;
  bool photoFrozen_ = false, photoHave_ = false, photoMaskOk_ = false;
  uint32_t photoMask_ = 0;
  uint64_t photoCueAt_ = 0;
  std::vector<uint32_t> photoCand_;
  bool equipNoClose_ = false;
  // Goods (Use / Give / Drop): the item's place in the game's list, who to pick when the
  // game asks "Whom?" / "Who?", and afterwards: the game's message is left for the player
  // to read, and the menus it returns to are closed once it is done.
  int goodsIndex_ = -1, goodsPick_ = -1, goodsAfter_ = 0;
  int goodsPickWait_ = 0, goodsQueued_ = 0;   // menu automation that ends by itself (Teleport): no backing out
  bool tempBeta_ = false;   // cheat: Teleport beta lent for one Travel
  uint64_t betaAt_ = 0;
  int betaFromX_ = 0, betaFromY_ = 0;
  void startTravel(int dest);   // PSI Teleport to a destination, through the game's PSI menu
  std::string srmPath_, trkPath_, mapPath_, albumPath_, journalPath_, saveDir_;
  std::string statePath(int slot) const;
  void refreshStateSlots();
  int heldFrames_[12] = {};
  std::vector<uint8_t> lastSram_;
  uint64_t frame_ = 0;
};

}  // namespace ebt
