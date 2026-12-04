// The Adventure guide: chapters of main and side missions. A mission stays
// hidden until the game itself gives the player that goal (a line of dialogue,
// an item, a new party member, or the previous mission finishing), so the list
// never spoils what comes next. Extra detail sits behind an opt-in hint.
#pragma once
#include <string>
#include <vector>
#include "gamedata.h"
#include "tracker.h"

namespace ebt {

// One condition; a mission's unlock/done lists are "any of".
//   start | after:<id> | open:<id> | text:<phrase> | item:<name> | party:<id>
//   beat:<enemy name> | met:<enemy name> | level:<n> | defeated:<n> | found:<n> | melodies:<n>
//   flags:<hex>,<hex>,...  (every one of these game flags set: presents opened, photos taken)
//   photos:<n>             (the photographer has taken n pictures)
//   items:<name>,<name>,... (has held every one of these items)
//   compendium:            (every enemy still listed in the compendium beaten or met)
struct Cond {
  std::string kind, arg;   // for text, arg is the normalised phrase (lowercase letters/digits)
};

struct Objective {
  std::string id;
  bool side = false;
  std::string title;    // main and side missions (steps have none)
  std::string text, hint;
  std::vector<Cond> unlock, done;
  // Where to go (world pixels), taken from where the relevant people and places
  // stand in the ROM's own placement data. Empty when no single place fits.
  std::vector<std::pair<int, int>> at;
  std::string parent;     // a step of this main mission (empty: a mission of its own)
  bool step() const { return !parent.empty(); }
  bool autoTracked() const { return !done.empty(); }
};
struct Chapter {
  std::string title, blurb;
  std::vector<Objective> objs;
};

struct GuideEvent {
  enum Kind { Unlocked, Completed } kind;
  const Objective* obj;
};

class Guide {
 public:
  Guide();
  const std::vector<Chapter>& chapters() const { return ch_; }
  // Feed one printed game text code (from the game's text printer).
  void onTextChar(uint8_t code, Tracker& t);
  // Unlocks and completes missions whose conditions now hold.
  std::vector<GuideEvent> evaluate(const GameData& g, Tracker& t) const;
  // The player ticks or unticks a mission by hand. Unticking also takes back what that tick
  // brought (steps it closed, missions it revealed) unless the game itself has done them.
  void setTicked(const Objective& o, bool on, const GameData& g, Tracker& t) const;
  int currentChapter(const Tracker& t) const;   // furthest chapter with an unlocked mission
  bool chapterVisible(int i, const Tracker& t) const;
  void counts(const Tracker& t, int& mainDone, int& mainTotal, int& sideDone, int& sideTotal) const;
  std::vector<std::string> unknownItems(const GameData& g) const;   // data validation
  const Objective* nextMain(const Tracker& t) const;                // first unlocked, unfinished main mission
  // The steps of a main mission, in order, and the one it is on (unlocked, not done).
  std::vector<const Objective*> steps(const std::string& mainId) const;
  const Objective* currentStep(const std::string& mainId, const Tracker& t) const;
  // How far a counting mission is (level, defeated, found, melodies, flags, photos): have/need,
  // or need 0 when it is not that kind.
  std::pair<int, int> progress(const Objective& o, const GameData& g, const Tracker& t) const;
  const std::string& recentText() const { return recent_; }        // debugging: normalised printed text

 private:
  bool holds(const Cond& c, const GameData& g, const Tracker& t) const;
  void catchUp(const GameData& g, Tracker& t) const;   // a save not watched being played: see evaluate()
  bool unlockHolds(const Objective& o, const GameData& g, const Tracker& t) const;   // as evaluate() opens it
  bool finishHolds(const Objective& o, const GameData& g, const Tracker& t) const;  // as evaluate() closes it
  std::pair<int, int> count(const Cond& c, const GameData& g, const Tracker& t) const;
  std::vector<Chapter> ch_;
  std::vector<std::string> phrases_;   // every text trigger, normalised
  std::string recent_;                 // rolling normalised text the game printed
};

}  // namespace ebt
