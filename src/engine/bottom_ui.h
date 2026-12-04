// Bottom-screen companion UI (Party / Adventure / Stats tabs).
#pragma once
#include <array>
#include <atomic>
#include <initializer_list>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>
#include "achievements.h"
#include "album.h"
#include "canvas.h"
#include "journal.h"
#include "gamedata.h"
#include "guide.h"
#include "tracker.h"
#include "worldmap.h"
#include "indoor.h"

namespace ebt {

// An atomic that the whole companion can still be copied with (BottomUI::restoreFrom).
template <class T> struct SharedVal : std::atomic<T> {
  SharedVal(T v = T()) : std::atomic<T>(v) {}
  SharedVal(const SharedVal& o) : std::atomic<T>(o.load()) {}
  SharedVal& operator=(const SharedVal& o) { this->store(o.load()); return *this; }
  using std::atomic<T>::operator=;
};

enum { TabParty, TabGoods, TabMap, TabAdventure, TabStats, TabSettings, TabCount };

// Player options (Settings tab), saved next to the game save.
struct Settings {
  bool smooth = true;          // sub-pixel scrolling
  bool wide = true;            // 16:9 top screen (applies on the next start)
  bool battleUi = true;        // touch battle screen on the bottom
  bool battleHideTop = true;   // hide the game's command window up top while the bottom offers it
  bool popups = true;          // mission pop-ups on other tabs
  bool menus = true;           // game menus as touch buttons on the bottom
  bool modernControls = true;  // Start = menu, A = talk/check/confirm, B = back, hold B to run
  bool haptics = true;         // vibration on taps and big game moments
  bool tabsBottom = false;     // the companion's tabs along the lower edge instead of the top
  // Settings > Cheats (all off by default; see cheats.h)
  bool cheatJeff = false;      // Jeff repairs a broken item every night
  bool cheatDrops = false;     // enemies always leave their item
  bool cheatWater = false;     // full walking speed in water
  bool cheatToolbox = false;   // broken items go to a toolbox (Escargo Express storage)
  bool cheatNoDadCall = false; // Dad never calls to suggest a break
  bool cheatTeleport = false;  // Travel spins like Teleport beta: no long run needed
  bool mapHintDone = false;    // the Map tab's "Flags show where to go" line was dismissed
  bool tourDone = false;       // the first-start cards on what this screen offers were shown
};
// Vibrations the app plays (the strongest asked for in a frame wins). Matches MainActivity.playHaptic.
enum Haptic { HapNone, HapTick, HapClick, HapWin, HapHit, HapEncounter, HapSmash, HapMortal, HapLevelUp, HapDefeat };
enum class UiAction { NextTab, PrevTab, ScrollUp, ScrollDown, PageLeft, PageRight };
enum { kTouchDown = 0, kTouchMove = 1, kTouchUp = 2 };
enum { kBottomW = 412, kBottomH = 360 };

// What the bottom screen shows right now (chosen by the engine every frame).
enum class Screen {
  Companion,   // Party / Adventure / Stats tabs (a game is loaded)
  Ambient,     // title, file select, cutscenes before a save is loaded: plain colour matching the top screen
  Keyboard,    // the game's name entry is open: touch keyboard (the top-screen one is hidden)
  Battle,      // a battle is on: enemies, party meters and touch commands
  Menu,        // a game menu is open on the field: its choices as touch buttons
  PowerOff,    // after saving and choosing End: the game waits for the power switch
  Defeated,    // the whole party is knocked out: the game's "return" scene
};

// A game menu waiting for a choice (any window with selectable items), read from RAM.
struct MenuView {
  struct Item { std::string label; int x = 0, y = 0, slot = 0, itemId = 0, ppCost = -1; };   // itemId: matching item, 0 = none; ppCost: a PSI ability's PP (-1 = not PSI)
  bool active = false;
  std::vector<Item> items;
  int cur = -1;                   // index into items of the game's cursor
  bool goods = false;             // the items are things (Goods, Equip, shop lists)
  int ppHave = -1;                // PSI lists: the PP of whoever is choosing (-1 = not known)
  std::string prompt;             // what the game asked just before (its last paragraph of text)
  int price = -1;                 // a price in that question ($35), -1 = none
  bool shop = false;              // a shop list: its lines carry prices
};

// Equipment change the player asked for on the Goods tab (Equip view).
struct EquipRequest {
  int member = 0;      // character id
  int slot = -1;       // 0 weapon, 1 body, 2 arms, 3 other
  std::string item;    // item name, or "None" to take the slot off
};

// Use, Give or Drop from the Goods tab, run through the game's own Goods menu.
struct GoodsRequest {
  int member = 0;      // character id holding the item
  int slot = -1;       // its place in that member's bag (0..13)
  int action = -1;     // 0 Use, 1 Give, 2 Drop
  int target = 0;      // Give: who gets it; Use: who it is used on (when the game asks); character ids
};

// Live battle state, read from RAM and the screen by the engine.
// A fighter's conditions in battle (its battler record): the game's seven affliction groups,
// guarding, the shield and how many hits it has left, and stats raised or lowered by PSI/items.
struct BattlerStatus {
  uint8_t aff[7] = {};   // 0 ko/diamond/paralysis/nausea/poison/sunstroke/cold, 1 mushroom/possessed,
                         // 2 asleep/crying/immobile/solid, 3 strange, 4 cant concentrate (turns),
                         // 5 homesick, 6 shield (1 PSI power, 2 PSI, 3 power, 4 plain)
  bool guarding = false;
  int shieldHits = 0;
  int8_t stat[5] = {};   // offense, defense, speed, guts, luck: +1 above its base, -1 below
};

struct BattleView {
  struct Foe {
    std::string name;
    int id = 0, hp = 0, maxHp = 0;
    bool known = false;           // defeated before: in the compendium, HP shown
    bool target = false;          // the game's target cursor is on it
    int slot = 0;                 // its battler slot
    BattlerStatus st;
  };
  std::vector<Foe> foes;          // enemies still standing, in the game's order (A, B, C...)
  bool menu = false;              // a party member's command menu is waiting for a choice
  MenuView cmd;                   // that command menu as last seen this battle (the game's layout)
  MenuView list;                  // another menu open in battle (Goods, PSI...)
  int active = 0;                 // character id whose turn it is (0 = not known yet)
  bool started = false;           // the first frame of a new battle (starts the swirl)
  int allyTarget = 0;             // character id the game's target cursor is on (Goods/PSI on a member)
  uint32_t tint = 0x6a8a5a;       // main colour of the battle background: the enemy box's checker
  bool won = false;               // every enemy is gone and the party stands: the victory screen
  std::map<int, CharInfo> start;  // each member as the battle began (to show what it brought)
  int drop = 0;                   // the item this battle's enemies leave (the game picks it as the battle starts)
  int share = 0;                  // each standing member's exp from this battle (the game sets it before YOU WON!)
  std::map<int, BattlerStatus> status;   // party members (character id) and guests (-100 - id)
};

// Live state of the game's naming keyboard, read from RAM by the engine.
struct NameEntryView {
  int prompt = -1;               // 0..6 = Ness, Paula, Jeff, Poo, King, food, thing; -1 = your own name
  std::vector<uint8_t> name;     // game text codes typed so far
  int curX = 0, curY = 0;        // the game's cursor (x in half-columns, as the game stores it)
  bool small = false;            // lowercase page selected
  bool waiting = false;          // between prompts: the game waits for A/B, no keyboard open
};

class BottomUI {
 public:
  BottomUI(GameData& g, Tracker& t, Guide& gd) : g_(g), t_(t), guide_(gd) {}
  void draw(Canvas& c, uint64_t frame);
  void drawScreen(Canvas& c, uint64_t frame);
  void touch(int x, int y, int action);
  void action(UiAction a);
  void setTab(int t) { tab_ = t; }
  int tab() const { return tab_; }
  // A short message on the companion screen (control feedback).
  void toast(const std::string& head, const std::string& body) { toasts_.push_back({head, body, 0xf8cf4a, 240, false}); }
  // An enemy defeated for the first time: shown after the battle, opens its compendium entry.
  void toastItem(int id, const std::string& name, int count) {   // something new in the bag
    std::string what = count > 1 ? name + fmtCount(count) : name;
    toasts_.push_back({"You got an item!", what, 0x6ad46a, 360, false, 0, id});
    if (toasts_.size() > 6) toasts_.erase(toasts_.begin(), toasts_.end() - 6);
  }
  static std::string fmtCount(int n) { return "  x" + std::to_string(n); }
  void toastCompendium(int id, const std::string& name) {
    toasts_.push_back({"New in the enemy compendium", name + ": tap to see what you know about it.", 0xf06262, 480, false, id});
  }
  void setInGame(bool v) { inGame_ = v; }
  void setScreen(Screen s) { if (s != screen_) { down_ = false; } screen_ = s; }
  Screen screen() const { return screen_; }
  // No save loaded yet (title, its demo, file select): the moment the app may ask the player
  // something without getting in the way of play.
  bool beforePlay() const { return screen_ == Screen::Ambient && credits_; }
  // Tests: the tap targets as last drawn, and putting the whole companion back as it was
  struct HitInfo { int x, y, w, h, kind, arg; };
  std::vector<HitInfo> hitList() const { std::vector<HitInfo> v; for (auto& h : hits_) v.push_back({h.x, h.y, h.w, h.h, h.kind, h.arg}); return v; }
  void restoreFrom(const BottomUI& o) { if (this != &o) { this->~BottomUI(); new (this) BottomUI(o); } }
  void setAmbient(uint32_t colour, bool credits) { ambient_ = colour; credits_ = credits; }
  void setNameEntry(const NameEntryView& v) { entry_ = v; }
  void setKeyboardBackdrop(uint32_t a, uint32_t b) { kbBgA_ = a; kbBgB_ = b; }
  void setBattle(const BattleView& v) { battle_ = v; }
  const BattleView& battleView() const { return battle_; }
  // The game's move into a battle: 1 while its swirl runs, 2 after it (the field dims and
  // fades out) until the battle shows; 0 otherwise.
  void setPreBattle(int phase) { preBattle_ = phase; }
  void setTopBright(int b) { topBright_ = b; }   // the top screen's brightness, 0..15: the battle screen fades with it
  // Battle effects shown over whoever they happened to: target > 0 is an enemy's battler slot,
  // < 0 a party member (-character id), 0 the middle of the screen.
  enum FxKind { FxDamage, FxHeal, FxSmash, FxMiss, FxDodge, FxMortal, FxDefeated };
  bool fxLog = false;   // tests: print each effect as it is added
  void setSmashImage(const Image& im) { smashImg_ = im; }
  // The game's YOU WON! letters as it types them; width = the widest seen (to keep it centred).
  void setWinImage(const Image& im) { winImg_ = im; winW_ = std::max(winW_, im.w); }
  void clearWinImage() { winImg_ = Image(); winW_ = 0; }
  const Image& smashImage() const { return smashImg_; }   // the game's SMAAAASH!! as it shows it
  void battleFx(FxKind k, int target, int amount = 0) {
    if (fxLog) printf("fx kind%d target%d amount%d\n", (int)k, target, amount);
    bool member = target < 0 && target > -100;   // a party member (not an enemy or a helper)
    if (k == FxSmash) haptic(HapSmash);
    else if (k == FxMortal && member) haptic(HapMortal);
    else if (k == FxDamage && member && amount > 0) haptic(HapHit);
    fx_.push_back({k, target, amount, 0}); if (fx_.size() > 12) fx_.erase(fx_.begin());
  }
  // Importing a save from another playthrough: a confirmed tap asks the app for its file
  // chooser; the engine reports how it went (Engine::importSave's code).
  bool takeImportRequest() { bool r = importReq_; importReq_ = false; return r; }
  // Launcher art (Settings, Save file): the app makes it from the game in the background
  // and says how it went. 0 not yet, 1 making (artProgress 0..100), 2 ready, 3 failed,
  // 4 not made (the player said no, or has not answered).
  void setArtState(int s) { artState_ = s; }
  std::atomic<int>* artProgress() { return &artPct_; }
  bool takeArtRequest() { return artReq_.exchange(false); }
  void setImportResult(int code) {
    importMsg_ = code == 0 ? "Save imported. Choose your file on the title screen."
               : code == 1 ? "That file is not an EarthBound (USA) save."
               : code == 3 ? "Could not read that file."
                           : "Could not write the save. Nothing was changed.";
    importMsgUntil_ = now_ + 600;
  }
  // A vibration for the app to play; the strongest asked for since the last take wins.
  void haptic(int h) { if (settings_.haptics && h > haptic_) haptic_ = h; }
  int takeHaptic() { int h = haptic_; haptic_ = HapNone; return h; }
  bool takeTapSound() { bool t = tapSound_; tapSound_ = false; return t; }   // a click to mix into the sound
  int takeFoeTap() { int t = foeTap_; foeTap_ = -1; return t; }   // battler slot tapped while choosing a target
  void setMenu(const MenuView& v) { if (v.items.size() != menu_.items.size() || (!v.items.empty() && v.items[0].slot != menu_.items[0].slot)) menuSel_ = -1; menu_ = v; }
  // Menu item the player tapped (its pool slot), -1 = none.
  int takeMenuChoice() { int r = menuChoice_; menuChoice_ = -1; return r; }
  void chooseMenu(int slot) { menuChoice_ = slot; }   // tests: as tapping that item does
  void requestEquip(const EquipRequest& r) { equipReq_ = r; }   // tests: as the Equip view does
  EquipRequest takeEquipRequest() { EquipRequest r = equipReq_; equipReq_ = EquipRequest(); return r; }
  void setEquipBusy(bool b) { if (equipBusy_ && !b) goodsAsk_ = 0; equipBusy_ = b; }
  void requestGoods(const GoodsRequest& r) { goodsReq_ = r; }
  bool goodsPending() const { return goodsReq_.action >= 0; }   // tests: as the Use / Give / Drop buttons do
  GoodsRequest takeGoodsRequest() { GoodsRequest r = goodsReq_; goodsReq_ = GoodsRequest(); return r; }
  const Settings& settings() const { return settings_; }
  void setSettings(const Settings& s) { settings_ = s; }
  bool takeSettingsChanged() { bool r = settingsChanged_; settingsChanged_ = false; return r; }

  // Mission unlocks/completions: pop-up when the player is on another tab, badge on Adventure.
  void notify(const std::vector<GuideEvent>& ev);
  void setWorldMap(const WorldMap* m) { wmap_ = m; }
  void setAlbum(const Album* a) { album_ = a; }
  void setAchievements(Achievements* a) { ach_ = a; }
  Journal& journal() { return journal_; }
  // Travel (Map tab): the Teleport destination the player picked (index into
  // GameData::teleportDests), once; -1 = none.
  int takeTravelRequest() { int r = travelReq_; travelReq_ = -1; return r; }
  void requestTravel(int d) { travelReq_ = d; }   // tests: as picking it does
  void setAdventurePage(int p) { tab_ = TabAdventure; advPage_ = p; }   // tests
  // Indoors or out, as read from the screen with the player at (x, y) (world pixels). It is
  // read only once a door's fade has finished, so it is stale for a while after a door.
  int mapKind() const { return mapKind_; }   // tests: last Map drawing, 0 held, 1 floor plan, 2 outdoor map
  void setIndoorScene(bool v, int x, int y) { indoorScene_ = v; sceneX_ = x; sceneY_ = y; }
  const IndoorPlan& indoorPlan() const { return indoor_; }   // tests
  // Development builds: test save states (slots 1..3). takeStateRequest: +slot = save, -slot = load, 0 = none.
  void setDebugTools(bool on) { debugTools_ = on; }
  bool debugTools() const { return debugTools_; }
  void setStateSlots(int mask) { stateSlots_ = mask; }
  // A snapshot from when the app was last closed mid-game (offered on the title screen).
  static const int kResumeSlot = 99;
  static const int kResetSlot = 98;     // soft reset back to the title screen
  void setResume(bool available) { resume_ = available; }
  void setPowerOffSaved(bool v) { powerOffSaved_ = v; }
  int takeStateRequest() { int r = stateReq_; stateReq_ = 0; return r; }
  // Keyboard cells the player tapped, as game cursor positions (x, y); the engine
  // moves the game's cursor there and presses A, so the game does the typing.
  std::vector<std::pair<int, int>> takeKeyRequests() { auto r = std::move(keyReq_); keyReq_.clear(); return r; }

 private:
  struct Hit { int x, y, w, h, kind, arg; };
  enum { HTab, HMember, HChapPrev, HChapNext, HChapAuto, HObjective, HStatsPage, HKey, HButton, HCheck, HHint, HToast, HSlot, HPin, HZoom, HRecenter, HShowOnMap, HStateSave, HStateLoad, HBattleCmd, HPad, HToggle, HSetPage, HEnemy, HMenuItem, HGoodsView, HEquipSlot, HEquipPick, HItemCell, HFoe, HImport, HCheat, HMapHintOk, HMapPopClose, HAdvPage, HPhoto, HPhotoClose, HJTool, HStoreItem, HTravel, HTravelPick, HRa, HArt, HGoodsAct };
  void drawStateButtons(Canvas& c, int y, bool withSave);
  bool debugTools_ = false;
  int stateSlots_ = 0, stateReq_ = 0;
  bool resume_ = false, powerOffSaved_ = false;
  void drawMap(Canvas& c, uint64_t frame);
  void drawFog(Canvas& c, int top, int bottom, double cmx, double cmy, double z, uint64_t frame);
  const WorldMap* wmap_ = nullptr;
  IndoorPlan indoor_;           // the building the player is in (Map tab)
  int sceneX_ = -100000, sceneY_ = -100000, mapKind_ = -1;   // where that reading was taken
  bool indoorScene_ = false, indoorSceneWas_ = false, indoorSceneWas2_ = false;   // the game is drawing an indoor (void-surrounded) area
  uint64_t mapJumpAt_ = 0;      // the player last moved far at once (a door): the map settles first
  uint64_t indoorAt_ = 0;
  int indoorPX_ = -9999, indoorPY_ = -9999;
  int mapZoom_ = 2;              // index into the zoom levels
  bool mapFollow_ = true;        // keep the player centred until the view is dragged
  bool mapAimed_ = false;        // a mission's Map button set the view: the next drawing keeps it
  double mapCX_ = 0, mapCY_ = 0; // view centre in world pixels when not following
  std::string mapSel_;           // mission whose flag was tapped
  bool mapPop_ = false;          // its card is up over the map
  uint32_t planChanges_ = 0, planBuilds_ = 0;
  std::vector<uint8_t> mapFog_;               // per pixel of mapCache_: 1 = not explored yet (fog drifts there)
  std::vector<uint32_t> mapCache_;            // the map area as last drawn, and what it showed
  std::array<double, 10> mapCacheKey_{};   // the map's change count when the floor plan was last built
  bool mapStay_ = false;   // this fade is a door to another room of the same building: the map stays lit
  int fadeWas_ = 15;
  int mapDim_ = 0;                    // how dark the map is drawn (0..256): it fades with the top screen through doors
  std::vector<uint32_t> mapFrozen_;   // the map's last picture, shown while a door settles
  void drawMapFooter(Canvas& c);
  const Objective* mapSelObj() const;
  int fighters() const;
  int mapFoot() const;   // the Map tab's footer strip: 0 when only the corner buttons show
  std::vector<std::string> pinIds_;
  std::vector<std::pair<int, int>> pinPos_;
  std::map<std::string, std::vector<std::vector<std::pair<int, int>>>> destCache_;   // routes per mission
  struct Toast { std::string head, body; uint32_t colour; int timer; bool mission = true; int enemy = 0; int item = 0; };
  std::vector<Toast> toasts_;
  int toastHold_ = 0;                  // frames before the next pop-up, after one was tapped
  std::set<std::string> visitFresh_;   // NEW tags kept while the player stays on Adventure
  std::map<std::string, bool> tickedHere_;   // (un)ticked by hand this visit: in Finished or not, they stay put
  void drawToast(Canvas& c, uint64_t frame);
  bool anyUnseen() const;
  int heroSprite(int id) const;
  int guestSprite(int id) const;          // someone following who does not fight
  std::string guestName(int id) const;
  void drawAmbient(Canvas& c);
  void drawKeyboard(Canvas& c, uint64_t frame);
  void drawBattle(Canvas& c, uint64_t frame);
  // Fighting-game style opening as a battle begins: the leader against the enemy with a big
  // VS, held while the game shows its opening text, then flown into the battle screen.
  void drawBattleIntro(Canvas& c, uint64_t frame);
  bool introArmed_ = true;      // the next battle screen opens with the intro
  int introT_ = -1, introOut_ = -1;   // intro frames shown (-1 none); frames into its hand-off
  Canvas introC_{1, 1};
  BattleView battle_;
  int swirl_ = 0;               // battle transition frames left
  int swirlT_ = 0;              // swirl animation clock
  int preBattle_ = 0;
  int topBright_ = 15;
  bool afterBattle_ = false;   // a battle just ended: the next screen fades in with the game
  int foeTap_ = -1;
  int haptic_ = 0;
  bool tapSound_ = false;
  bool importReq_ = false;
  SharedVal<int> artState_{0}, artPct_{0};
  SharedVal<bool> artReq_{false};
  void drawLauncherArt(Canvas& c, int y);
  uint64_t now_ = 0, importArmUntil_ = 0, importMsgUntil_ = 0;   // frames
  std::string importMsg_;
  void drawImport(Canvas& c, int x, int y, int w, uint32_t textCol);
  int setPages() const { return debugTools_ ? 6 : 5; }
  // A battle box's name, as large as fits without touching the boxes in avoid (x0, y0, x1, y1).
  struct Area { int x0, y0, x1, y1; };
  void fitName(Canvas& c, int x, int maxW, const std::string& s, uint32_t col, std::initializer_list<Area> avoid);
 public:
  int nameCuts() const { return nameCuts_; }   // tests: names that had to be cut short
  int introPhase() const { return introT_ < 0 ? 0 : introOut_ < 0 ? 1 : 2; }   // tests: 0 none, 1 holding, 2 handing off
  int introFrames() const { return introT_; }
  int preBattle() const { return preBattle_; }
  std::string lastNameFit;                     // tests: how the last name was laid out
 private:
  int nameCuts_ = 0;
  struct Fx { int kind, target, amount, age; };
  std::vector<Fx> fx_;
  Image smashImg_, winImg_;
  int winW_ = 0;
  // Enemies defeated: each flashes out where it stood; the last one flies up into YOU WON!
  struct Defeat { int id = 0, x = 0, y = 0, w = 0, h = 0, hp = 0, t = 0, fly = -1; bool last = false; };
  std::vector<Defeat> defeats_;
  std::map<int, Defeat> foeSeen_;   // battler slot: where each standing enemy was drawn last
  void trackDefeats(const BattleView& b);
  void drawDefeats(Canvas& c, bool victory);
  std::map<int, std::array<int, 4>> fxBox_;   // where each target's box is drawn (x, y, w, h)
  void drawFx(Canvas& c);
  int drawStatus(Canvas& c, int x, int y, int maxW, const BattlerStatus& s, bool words);
  std::map<int, double> rollShown_;   // meter values as drawn (member id * 2 + 0 HP / 1 PP)
  double rolled(int key, double v);   // eases a meter towards the game's rolling value      // the game's swirl is on: cover the screen until the battle shows
  void drawSwirl(Canvas& c, double reveal);
  MenuView menu_;
  int menuChoice_ = -1, menuSel_ = -1;
  int goodsView_ = 0, equipSlotSel_ = -1;
  bool equipBusy_ = false;
  int pendingMember_ = 0, pendingSlot_ = -1, pendingItem_ = 0;   // shown while the game applies it
  EquipRequest equipReq_;
  GoodsRequest goodsReq_;
  int goodsAsk_ = 0;          // Goods: 1 choosing who to use it on, 2 who to give it to, 3 drop asked once (tap again)
  int goodsAskSlot_ = -1;     // the bag slot that question is about
  void drawEquip(Canvas& c, uint64_t frame, const CharInfo& ci, int memberId, int y0);
  void drawMenuScreen(Canvas& c, uint64_t frame);
  bool popupMenu() const;                         // a short choice (Yes/No...): a pop-up over the tabs
  void drawChoicePopup(Canvas& c, uint64_t frame);
  void drawPowerOff(Canvas& c);
  void drawVictory(Canvas& c, uint64_t frame);
  void drawDefeated(Canvas& c, uint64_t frame);
  int defeatT_ = 0;             // frames the Defeated screen has been up (fade in)
  void drawMenuItems(Canvas& c, const MenuView& m, int x0, int y0, int w, int h, uint64_t frame, bool enabled, bool tight = false);
  void drawPad(Canvas& c, int y);
  void drawItemCard(Canvas& c, int x, int y, int w, int h, int itemId);
  Settings settings_;
  bool settingsChanged_ = false;
  int settingsPage_ = 0;
  int enemySel_ = 0;          // compendium entry shown in detail
  int itemSel_ = 0;           // Stats item shown in detail
  bool showSel_ = false;      // scroll the selected entry into view (opened from a pop-up)
  std::map<int, int> enemyFrame_;   // sprite group -> its fullest frame (dir * 2 + step)
  const Image& enemyLook(int id);
  void drawSettings(Canvas& c);
  void drawCheats(Canvas& c, int top);
  void drawAchievements(Canvas& c, int top);
  void drawToolbox(Canvas& c, const std::vector<int>& items, int top);
  void goodsAct(int a);
  Screen screen_ = Screen::Ambient;
  uint32_t ambient_ = 0;
  uint32_t kbBgA_ = 0x6870d8, kbBgB_ = 0x78d090;   // checker sampled from the top screen
  bool credits_ = false;
  NameEntryView entry_;
  std::vector<std::pair<int, int>> keyReq_;
  int pressedKey_ = -1, pressedTimer_ = 0;   // brief highlight on the key just tapped
  void hit(int x, int y, int w, int h, int kind, int arg) { hits_.push_back({x, y, w, h, kind, arg}); }
  void tap(int x, int y);
  void drawParty(Canvas& c, uint64_t frame);
  void drawAdventure(Canvas& c);
  // Adventure's pages: Missions, Album, Sound Stone, Journal
  int advPage_ = 0;
  void drawMissions(Canvas& c, int y);
  void drawAlbum(Canvas& c, int y);
  void drawMelodies(Canvas& c, int y);
  void drawJournal(Canvas& c, int y);
  const Album* album_ = nullptr;
  Achievements* ach_ = nullptr;
  int raScroll_ = 0, raMax_ = 0;
  int cheatScroll_ = 0, cheatMax_ = 0;
  uint64_t raOutArmUntil_ = 0;
  int albumScroll_ = 0, albumMax_ = 0, photoOpen_ = -1;
  std::vector<uint32_t> photoBig_;   // the open photo, as drawn
  int photoBigOf_ = -1;
  std::vector<uint32_t> mapPhoto(int spot, int w, int h, int scale, int* seenPct = nullptr) const;
  int photoSeen_ = 0;   // a spot seen on the explored map
  Journal journal_;
  int jPage_ = 0, jInk_ = 0;
  uint64_t jClearArm_ = 0;
  bool jDrawing_ = false;
  int paperX_ = 0, paperY_ = 0, paperW_ = 0, paperH_ = 0;   // where the paper is drawn
  std::vector<uint32_t> paper_;      // the page as drawn (rebuilt when it changes)
  int paperOf_ = -1;
  void paperStamp(int x0, int y0, int x1, int y1, int ink);
  void paperRebuild();
  void drawStorage(Canvas& c, int top);
  int storageSel_ = -1;
  bool travelOpen_ = false;
  int travelReq_ = -1;
  void drawTravel(Canvas& c);
  void drawGoods(Canvas& c, uint64_t frame);
  void drawControls(Canvas& c);
  int goodsSel_ = -1;        // selected inventory slot on the Goods tab
  void drawStats(Canvas& c);
  void drawList(Canvas& c, bool items);
  int* scrollVar();

  GameData& g_;
  Tracker& t_;
  Guide& guide_;
  std::vector<Hit> hits_;
  int tab_ = 0;
  bool inGame_ = false;     // false on the title screen and its attract demo
  int selMember_ = 0;       // party slot
  int advChapter_ = -1;     // -1 = follow the player's progress
  int advScroll_ = 0, advMax_ = 0;
  int statsPage_ = 0;
  int listScroll_[2] = {0, 0}, listMax_[2] = {0, 0};
  // touch state
  bool down_ = false, dragging_ = false;
  int downX_ = 0, downY_ = 0, lastY_ = 0, lastX_ = 0;
};

}  // namespace ebt
