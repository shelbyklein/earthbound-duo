// Indoor floor plans for the Map tab. EarthBound packs every building's rooms side by
// side in one region of its world map, so drawing that region shows bits of unrelated
// buildings. Instead: find the rooms of the building the player is in (islands of
// explored map, since the black void around rooms is never recorded), joined by the
// game's door table, and lay them out next to their doors like a floor plan.
//
// The layout is the same whichever room the player stands in: it always grows from the
// building's entrance room (the one a door from outside leads into), adding rooms in the
// door table's order. Rooms a door leads to but the player has not seen yet are drawn as
// grey "?" rooms of a standard size until they are explored.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "gamedata.h"
#include "worldmap.h"

namespace ebt {

class IndoorPlan {
 public:
  // Rebuild for the player at world (px, py). Returns false outdoors.
  bool build(const WorldMap& map, const GameData& g, int px, int py);
  bool indoor() const { return indoor_; }
  // The last build found the player in a place too big to be rooms (a large cave seen
  // well enough): no plan will come, so the outdoor map is the one to show.
  bool open() const { return open_; }
  int rooms() const { return (int)rooms_.size(); }
  // The plan in "plan" map pixels: -1 = nothing there. Unexplored rooms are grey.
  int32_t at(int qx, int qy) const;
  // Where a world map pixel appears on the plan (its room's offset added); false if it
  // is not in one of this building's explored rooms.
  bool toPlan(int mx, int my, int& qx, int& qy) const;
  // Whether a world point (pixels) is in one of this building's explored rooms.
  bool contains(int wx, int wy) const;
  // Whether a world point is in one of this building's rooms, explored or not.
  bool reaches(int wx, int wy) const;
  // Unexplored rooms, in plan map pixels (for their "?" labels).
  struct Box { int x, y, w, h; };
  const std::vector<Box>& unknown() const { return unknown_; }
  // Doors found: each end of a door between two explored rooms, and doors out to a place
  // seen as the outdoors; plan map pixels (where the door is in its room).
  // slant: the wall it sits in, 0 level, 1 rising to the right, -1 falling to the right, 2 upright
  struct DoorMark { int x, y, slant; };
  const std::vector<DoorMark>& doorMarks() const { return doorMarks_; }
  // The building's identity: where its entrance leads (world pixels), stable for a building.
  int keyX() const { return keyX_; }
  int centreX() const { return planX_ + planW_ / 2; }   // the middle of the whole plan, map pixels
  int centreY() const { return planY_ + planH_ / 2; }
  int keyY() const { return keyY_; }

  // Tests: how well the plan came out. gap: for each pair of joined explored rooms, the
  // distance on the plan between the two ends of their nearest door (map pixels).
  struct Audit { int rooms = 0, unknown = 0, unplaced = 0, overlaps = 0, pairs = 0, farPairs = 0, worstGap = 0, marks = 0; bool entrance = false; };
  const Audit& audit() const { return audit_; }
  std::string describe() const;   // tests: rooms with their own bounds (world pixels) and offsets
  static constexpr uint32_t kVoid = 0x080808;   // gaps inside a room
  static constexpr uint32_t kUnknownFill = 0x34304a, kUnknownEdge = 0x5a547a;

 private:
  struct Room {
    int minX = 0, minY = 0, maxX = -1, maxY = -1;   // map pixels, own coordinates
    int offX = 0, offY = 0;                         // where it sits in the plan
    std::vector<uint32_t> cells;                    // packed (mx, my) of its pixels, sorted
    bool unknown = false;                           // not explored: a standard grey box
    bool has(int mx, int my) const;
    bool near(int mx, int my, int r) const;
  };
  struct Edge { int door, from, to; };   // door index, room indices
  bool flood(const WorldMap& map, int mx, int my, Room& out) const;   // false: too big (outdoors)
  int roomAt(int mx, int my) const;      // index of the room holding (mx, my), -1 if none
  const GameData* g_ = nullptr;   // for the map sectors (see flood)
  bool indoor_ = false;
  bool open_ = false;
  mutable bool spilled_ = false;   // flood: the last one ran over its size limits
  std::vector<Room> rooms_;
  std::vector<Box> unknown_;
  std::vector<DoorMark> doorMarks_;
  int keyX_ = 0, keyY_ = 0;
  Audit audit_;
  // the plan rendered once, so drawing is a lookup
  int planX_ = 0, planY_ = 0, planW_ = 0, planH_ = 0;
  std::vector<int32_t> plan_;
};

}  // namespace ebt
