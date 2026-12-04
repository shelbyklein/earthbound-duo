#include "tracker.h"
#include <cstdlib>
#include <fstream>
#include <sstream>
#include "fileio.h"

namespace ebt {

void Tracker::update(const GameData& g) {
  playFrames++;
  if (playFrames % 30) return;  // scan twice a second
  for (int s = 0; s < kMaxParty; s++) {
    int id = g.partyMember(s);
    if (id < 1 || id > 4) continue;
    if (!membersJoined[id]) { membersJoined[id] = true; dirty = true; }
    CharInfo c = g.character(id);
    if (c.level > maxLevel && c.level <= 99) { maxLevel = c.level; dirty = true; }
    for (uint8_t it : c.items)
      if (g.itemIsReal(it) && !itemsHeld[it]) { itemsHeld[it] = true; dirty = true; }
  }
  for (int it : g.storage())   // kept by Escargo Express: held too
    if (it > 0 && it < kNumItems && g.itemIsReal(it) && !itemsHeld[it]) { itemsHeld[it] = true; dirty = true; }
  if (catchUp && playFrames > 600) { catchUp = false; dirty = true; }   // ten seconds in: caught up
}

bool Tracker::itemGroupHeld(const GameData& g, int id) const {
  int r = g.itemRep(id);
  for (int i = 1; r && i < kNumItems; i++) if (itemsHeld[i] && g.itemIsReal(i) && g.itemRep(i) == r) return true;
  return false;
}
bool Tracker::itemListed(const GameData& g, int id) const {
  if (!g.itemIsReal(id) || g.itemRep(id) != id) return false;
  return g.itemGroupObtainable(id) || itemGroupHeld(g, id);
}
int Tracker::itemsHeldCount(const GameData& g) const {
  int n = 0;
  for (int i = 1; i < kNumItems; i++) if (g.itemIsReal(i) && g.itemRep(i) == i && itemGroupHeld(g, i)) n++;
  return n;
}
int Tracker::itemsTotal(const GameData& g) const {
  int n = 0;
  for (int i = 1; i < kNumItems; i++) n += itemListed(g, i);
  return n;
}
bool Tracker::kindSeen(const GameData& g, int id) const {
  int k = g.enemyKind(id);
  for (int i = 1; k && i < kNumEnemies; i++) if (enemiesSeen[i] && g.enemyKind(i) == k) return true;
  return false;
}

bool Tracker::kindDone(const GameData& g, int id) const {
  if (kindSeen(g, id)) return true;
  if (!g.enemyMissable(id)) return false;
  int k = g.enemyKind(id);
  for (auto& p : fought) if (p.second > 0 && g.enemyKind(p.first) == k) return true;
  return false;
}

bool Tracker::kindListed(const GameData& g, int id) const {
  return kindDone(g, id) || (g.enemyInGame(id) && !g.enemyGone(id));
}

void Tracker::compendium(const GameData& g, int& done, int& total) const {
  done = total = 0;
  for (int i = 1; i < kNumEnemies; i++) {
    if (!g.enemyIsReal(i) || g.enemyKind(i) != i) continue;   // one per name
    if (!kindListed(g, i)) continue;
    total++;
    done += kindDone(g, i);
  }
}

int Tracker::enemiesSeenCount(const GameData& g) const {
  int n = 0;
  std::bitset<kNumEnemies> kinds;   // an enemy the table lists twice counts once
  for (int i = 1; i < kNumEnemies; i++) if (enemiesSeen[i] && g.enemyKind(i)) kinds.set(g.enemyKind(i));
  n = (int)kinds.count();
  return n;
}

bool Tracker::save(const std::string& path, bool later) {
  std::ostringstream f;
  f << "ebthor 1\n" << "frames " << playFrames << "\nmaxlevel " << maxLevel << "\n";
  f << "items " << itemsHeld.to_string() << "\nenemies " << enemiesSeen.to_string() << "\n";
  f << "members " << membersJoined.to_string() << "\n";
  f << "intro " << (introDone ? 1 : 0) << "\n";
  if (catchUp) f << "catchup 1\n";
  for (auto& p : fought) f << "fought " << p.first << ":" << p.second << "\n";
  for (auto& d : done) f << "done " << d << "\n";
  for (auto& d : ticked) f << "ticked " << d << "\n";
  for (auto& d : unticked) f << "unticked " << d << "\n";
  for (auto& d : unlocked) f << "unlocked " << d << "\n";
  for (auto& d : seen) f << "seen " << d << "\n";
  for (auto& d : hints) f << "hint " << d << "\n";
  for (auto& d : heard) f << "heard " << d << "\n";
  if (later) writeFileAtomicLater(path, f.str());
  else if (!writeFileAtomic(path, f.str())) return false;
  dirty = false;
  return true;
}

bool Tracker::load(const std::string& path) {
  std::ifstream f(path);
  if (!f) return false;
  std::string k;
  while (f >> k) {
    std::string v;
    f >> v;
    bool bits = v.find_first_not_of("01") == std::string::npos;   // (a bitset throws on anything else)
    if (k == "frames") playFrames = std::strtoull(v.c_str(), nullptr, 10);   // (garbage reads as 0, never throws)
    else if (k == "maxlevel") maxLevel = std::atoi(v.c_str());
    else if (k == "items" && v.size() == 256 && bits) itemsHeld = std::bitset<256>(v);
    else if (k == "enemies" && v.size() == 256 && bits) enemiesSeen = std::bitset<256>(v);
    else if (k == "members" && v.size() == 8 && bits) membersJoined = std::bitset<8>(v);
    else if (k == "done") done.insert(v);
    else if (k == "ticked") ticked.insert(v);
    else if (k == "unticked") unticked.insert(v);
    else if (k == "fought" && v.find(':') != std::string::npos) fought[std::atoi(v.c_str())] = std::atoi(v.c_str() + v.find(':') + 1);
    else if (k == "intro") introDone = v == "1";
    else if (k == "catchup") catchUp = v == "1";
    else if (k == "unlocked") unlocked.insert(v);
    else if (k == "seen") seen.insert(v);
    else if (k == "hint") hints.insert(v);
    else if (k == "heard") heard.insert(v);
  }
  return true;
}

}  // namespace ebt
