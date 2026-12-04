// Persistent companion data that the original game does not keep: playtime,
// items ever held, enemies met, and guide progress. Stored next to the save.
#pragma once
#include <bitset>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include "gamedata.h"

namespace ebt {

struct Tracker {
  uint64_t playFrames = 0;
  std::bitset<256> itemsHeld;
  std::bitset<256> enemiesSeen;
  std::map<int, int> fought;         // battles fought against each enemy id
  std::bitset<8> membersJoined;      // by character id
  int maxLevel = 0;
  bool introDone = false;            // the player has walked Ness themselves after the opening
  std::set<std::string> done;        // guide objective ids completed (auto-latched or ticked)
  std::set<std::string> ticked;      // done because the player ticked it by hand
  std::set<std::string> unticked;    // the player unticked it while the game says it is done: stays open
  std::set<std::string> unlocked;    // missions the game has given the player
  std::set<std::string> seen;        // unlocked missions the player has looked at (clears the NEW badge)
  std::set<std::string> hints;       // missions whose hint the player chose to reveal
  std::set<std::string> heard;       // text-trigger phrases the game has printed
  // A save the companion has not watched being played (imported): for its first moments
  // in the game, what the save proves closes the missions that must come before it.
  bool catchUp = false;
  bool dirty = false;

  void update(const GameData& g);    // call once per game frame
  bool load(const std::string& path);
  bool save(const std::string& path, bool later = false);   // later: on the background writer
  int itemsHeldCount(const GameData& g) const;   // per name (see GameData::itemRep)
  int itemsTotal(const GameData& g) const;       // what 100% means: obtainable, or already held
  bool itemGroupHeld(const GameData& g, int id) const;
  bool itemListed(const GameData& g, int id) const;   // one Stats > Items square per name
  int enemiesSeenCount(const GameData& g) const;
  bool kindSeen(const GameData& g, int id) const;
  // The compendium: an entry is done when beaten (or, for an enemy that can vanish, met);
  // it is listed while done or still possible to meet. done/total over the listed ones.
  bool kindDone(const GameData& g, int id) const;
  bool kindListed(const GameData& g, int id) const;
  void compendium(const GameData& g, int& done, int& total) const;   // this enemy, or another entry for it, beaten
};

}  // namespace ebt
