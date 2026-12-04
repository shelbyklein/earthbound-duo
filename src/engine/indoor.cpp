#include "indoor.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace ebt {

namespace {
const int kMaxRoomCells = 20000;   // more than this is the open outdoors, not a room
const int kMaxRooms = 24;
const int kUnknownW = 40, kUnknownH = 28;   // an unexplored room's stand-in, map pixels
inline uint32_t pack(int x, int y) { return (uint32_t)(x & 0xffff) << 16 | (uint32_t)(y & 0xffff); }
}

bool IndoorPlan::Room::has(int mx, int my) const {
  if (mx < minX || mx > maxX || my < minY || my > maxY) return false;
  if (unknown) return true;
  return std::binary_search(cells.begin(), cells.end(), pack(mx, my));
}

bool IndoorPlan::Room::near(int mx, int my, int r) const {
  for (int dy = -r; dy <= r; dy++)
    for (int dx = -r; dx <= r; dx++)
      if (has(mx + dx, my + dy)) return true;
  return false;
}

int IndoorPlan::roomAt(int mx, int my) const {
  for (size_t i = 0; i < rooms_.size(); i++)
    if (!rooms_[i].unknown && rooms_[i].near(mx, my, 2)) return (int)i;
  return -1;
}

bool IndoorPlan::flood(const WorldMap& map, int sx, int sy, Room& out) const {
  // start on the nearest recorded pixel (doors and the player can stand on unrecorded black)
  bool found = false;
  for (int r = 0; r <= 3 && !found; r++)
    for (int dy = -r; dy <= r && !found; dy++)
      for (int dx = -r; dx <= r && !found; dx++)
        if (map.at(sx + dx, sy + dy) >= 0) { sx += dx; sy += dy; found = true; }
  spilled_ = false;
  if (!found) return false;
  std::deque<std::pair<int, int>> q{{sx, sy}};
  out = Room();
  out.minX = out.maxX = sx; out.minY = out.maxY = sy;
  std::vector<uint32_t> cells;
  // visited pixels, in a window around the start (leaving it means the open outdoors)
  const int W = 512, H = 512, ox = sx - W / 2, oy = sy - H / 2;
  std::vector<uint8_t> mark((size_t)W * H, 0);
  auto inWin = [&](int x, int y) { return x >= ox && y >= oy && x < ox + W && y < oy + H; };
  mark[(size_t)(sy - oy) * W + (sx - ox)] = 1;
  while (!q.empty()) {
    auto [x, y] = q.front();
    q.pop_front();
    cells.push_back(pack(x, y));
    if ((int)cells.size() > kMaxRoomCells) { spilled_ = true; return false; }
    out.minX = std::min(out.minX, x); out.maxX = std::max(out.maxX, x);
    out.minY = std::min(out.minY, y); out.maxY = std::max(out.maxY, y);
    static const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (auto& v : d) {
      int nx = x + v[0], ny = y + v[1];
      if (!inWin(nx, ny)) { spilled_ = true; return false; }   // spills over a huge area: outdoors
      uint8_t& m = mark[(size_t)(ny - oy) * W + (nx - ox)];
      if (m || map.at(nx, ny) < 0) continue;
      // EarthBound packs the rooms of different buildings edge to edge (the burger shop
      // right under Ness's living room): never spill into a sector of another tileset or
      // palette, which is another building.
      if (g_ && (nx * WorldMap::kScale / 256 != x * WorldMap::kScale / 256 || ny * WorldMap::kScale / 128 != y * WorldMap::kScale / 128) &&
          g_->sectorStyle(nx * WorldMap::kScale, ny * WorldMap::kScale) != g_->sectorStyle(x * WorldMap::kScale, y * WorldMap::kScale)) continue;
      m = 1;
      q.push_back({nx, ny});
    }
  }
  std::sort(cells.begin(), cells.end());
  out.cells = std::move(cells);
  return true;
}

// Anything recorded within r pixels of (mx, my)?
static bool seenNear(const WorldMap& map, int mx, int my, int r) {
  for (int dy = -r; dy <= r; dy++)
    for (int dx = -r; dx <= r; dx++)
      if (map.at(mx + dx, my + dy) >= 0) return true;
  return false;
}

bool IndoorPlan::build(const WorldMap& map, const GameData& g, int px, int py) {
  rooms_.clear();
  unknown_.clear();
  doorMarks_.clear();
  plan_.clear();
  indoor_ = false;
  open_ = false;
  g_ = &g;
  Room first;
  int fx = px / WorldMap::kScale, fy = py / WorldMap::kScale;
  if (!seenNear(map, fx, fy, 3)) {
    // over the void (on a ladder or a rope above a cave's floor): the nearest room
    bool got = false;
    for (int r = 4; r <= 24 && !got; r++)
      for (int dy = -r; dy <= r && !got; dy++)
        for (int dx = -r; dx <= r && !got; dx++)
          if ((std::abs(dx) == r || std::abs(dy) == r) && map.at(fx + dx, fy + dy) >= 0) { fx += dx; fy += dy; got = true; }
    if (!got) return false;
  }
  if (!flood(map, fx, fy, first)) { open_ = spilled_; return false; }
  if (first.cells.size() < 64) {   // a scrap (a ladder's rung in the void): the floor nearest it
    Room alt;
    bool got = false;
    for (int r = 1; r <= 24 && !got; r++)
      for (int dy = -r; dy <= r && !got; dy++)
        for (int dx = -r; dx <= r && !got; dx++)
          if ((std::abs(dx) == r || std::abs(dy) == r) && map.at(fx + dx, fy + dy) >= 0 && !first.has(fx + dx, fy + dy) &&
              flood(map, fx + dx, fy + dy, alt) && alt.cells.size() >= 64) got = true;
    if (got) first = std::move(alt);
  }
  rooms_.push_back(first);
  auto doors = g.doorLinks();
  const int S = WorldMap::kScale;

  // 1. The building: every room the doors join to this one. Explored rooms are flooded
  //    from the map; a door into a place never seen gives an unexplored room.
  std::vector<Edge> edges;
  std::vector<std::pair<int, int>> exits;   // doors out to the seen outdoors: door, room
  for (size_t i = 0; i < rooms_.size(); i++) {
    if (rooms_[i].unknown) continue;   // an unexplored room's own doors are not known
    for (int k = 0; k < (int)doors.size(); k++) {
      const auto& d = doors[k];
      if (!rooms_[i].near(d.sx / S, d.sy / S, 2)) continue;
      int tx = d.dx / S, ty = d.dy / S;
      int j = -1;
      for (size_t r = 0; r < rooms_.size() && j < 0; r++) {
        const Room& o = rooms_[r];
        if (o.unknown ? (std::abs(tx - (o.minX + kUnknownW / 2)) < kUnknownW && std::abs(ty - (o.minY + kUnknownH / 2)) < kUnknownH)
                      : o.near(tx, ty, 2)) j = (int)r;
      }
      if (j < 0) {
        if ((int)rooms_.size() >= kMaxRooms) continue;
        // The way out: a place only ever seen as the outdoors (a small explored patch of
        // street would otherwise pass for a room).
        // (Seen both ways, as a dark night scene can be: outdoors if it is drawn in another
        // tileset or palette than the room the door is in.)
        int kd = map.kindAt(tx, ty);
        if (kd == 2 || (kd == 3 && g.sectorStyle(d.dx, d.dy) != g.sectorStyle(d.sx, d.sy))) { exits.push_back({k, (int)i}); continue; }
        Room b;
        if (flood(map, tx, ty, b)) {
          // an explored room (it may be a room of this building we already hold)
        } else if (!seenNear(map, tx, ty, 3) && g.sectorStyle(d.dx, d.dy) == g.sectorStyle(d.sx, d.sy)) {
          // (a door into a sector of another tileset or palette leads out of the building,
          // usually to the outdoors: not a room of it)
          b = Room();   // never seen: a stand-in of a standard size around where the door leads
          b.unknown = true;
          b.minX = tx - kUnknownW / 2; b.maxX = b.minX + kUnknownW - 1;
          b.minY = ty - kUnknownH / 2; b.maxY = b.minY + kUnknownH - 1;
        } else {
          continue;   // the open outdoors: the way out
        }
        rooms_.push_back(std::move(b));
        j = (int)rooms_.size() - 1;
      }
      if (j != (int)i) edges.push_back({k, (int)i, j});
    }
  }

  // 2. Its entrance: a door from outside the building (not in any of its rooms) into one
  //    of them. The layout always grows from there, so it is the same from every room.
  //    Best a door from a place seen as the outdoors; then any door from outside all of
  //    its rooms (explored or not).
  int root = -1;
  auto inBuilding = [&](int mx, int my) {
    for (const Room& r : rooms_) if (r.near(mx, my, 2)) return true;
    return false;
  };
  //    Failing both, a door in from another indoor place (a dungeon reached from a cave).
  for (int pass = 0; pass < 3 && root < 0; pass++)
    for (int k = 0; k < (int)doors.size() && root < 0; k++) {
      const auto& d = doors[k];
      int r = roomAt(d.dx / S, d.dy / S);
      if (r < 0 || inBuilding(d.sx / S, d.sy / S)) continue;
      int kind = map.kindAt(d.sx / S, d.sy / S);
      if (pass == 0 ? kind != 2 : pass == 1 ? kind == 1 : false) continue;
      root = r;
      keyX_ = d.dx; keyY_ = d.dy;
    }
  audit_ = Audit();
  audit_.entrance = root >= 0;
  if (root < 0) {   // no entrance seen: the explored room nearest the map's top-left
    for (size_t i = 0; i < rooms_.size(); i++) {
      if (rooms_[i].unknown) continue;
      if (root < 0 || std::make_pair(rooms_[i].minY, rooms_[i].minX) < std::make_pair(rooms_[root].minY, rooms_[root].minX)) root = (int)i;
    }
    keyX_ = rooms_[root].minX * S; keyY_ = rooms_[root].minY * S;
  }

  // The wall a door is in: the slant of its room's edge around it (EarthBound's rooms
  // have level and 45-degree walls), from the edge cells nearby.
  auto slantAt = [&](const Room& r, int mx, int my) {
    // The line the floor meets the wall along, in the room's own picture around the door:
    // for each way a line can run (level, rising, falling), how many pixels sit on a
    // colour edge across it while matching their neighbour along it. Upright lines (the
    // door frame's sides) are not walls and are left out.
    auto col = [&](int x, int y) { return r.has(x, y) ? map.at(x, y) : -1; };
    auto diff = [](int32_t p, int32_t q) {
      if (p < 0 || q < 0) return 0;
      int d = std::abs((p >> 16 & 255) - (q >> 16 & 255)) + std::abs((p >> 8 & 255) - (q >> 8 & 255)) + std::abs((p & 255) - (q & 255));
      return d;
    };
    const int along[3][2] = {{1, 0}, {1, -1}, {1, 1}}, across[3][2] = {{0, 1}, {1, 1}, {1, -1}};
    int score[3] = {0, 0, 0};
    for (int y = my - 5; y <= my + 3; y++)
      for (int x = mx - 5; x <= mx + 5; x++) {
        int32_t p = col(x, y);
        if (p < 0) continue;
        for (int k = 0; k < 3; k++) {
          int32_t q = col(x + along[k][0], y + along[k][1]);
          int32_t o = col(x + across[k][0], y + across[k][1]);
          if (q >= 0 && o >= 0 && diff(p, q) < 30 && diff(p, o) > 90) score[k]++;
        }
      }
    int best = 0;
    if (std::max(score[1], score[2]) > score[0] * 3 / 2 + 2) best = score[1] >= score[2] ? 1 : 2;   // a slant must clearly win
    return best == 0 ? 0 : best == 1 ? 1 : -1;
  };

  // 3. Lay it out from the entrance room, room by room in door-table order: each new room
  //    with its door next to the door it is reached by, moved out until nothing overlaps.
  std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.door < b.door; });
  std::vector<char> placed(rooms_.size(), 0);
  std::vector<int> order{root};
  placed[root] = 1;
  rooms_[root].offX = rooms_[root].offY = 0;
  auto overlaps = [&](const Room& r, size_t self) {
    for (size_t o = 0; o < rooms_.size(); o++) {
      if (o == self || !placed[o]) continue;
      const Room& q = rooms_[o];
      if (r.minX + r.offX - 3 <= q.maxX + q.offX && r.maxX + r.offX + 3 >= q.minX + q.offX &&
          r.minY + r.offY - 3 <= q.maxY + q.offY && r.maxY + r.offY + 3 >= q.minY + q.offY) return true;
    }
    return false;
  };
  for (size_t n = 0; n < order.size(); n++) {
    int u = order[n];
    for (const Edge& e : edges) {
      if (e.from != u && e.to != u) continue;
      int v = e.from == u ? e.to : e.from;
      if (placed[v]) continue;
      const auto& d = doors[e.door];
      // the door's two ends: (pu) in room u, (pv) in room v
      int pux = (e.from == u ? d.sx : d.dx) / S, puy = (e.from == u ? d.sy : d.dy) / S;
      int pvx = (e.from == u ? d.dx : d.sx) / S, pvy = (e.from == u ? d.dy : d.sy) / S;
      Room& a = rooms_[u];
      Room& b = rooms_[v];
      // Which side of room u the door leads out of: the edge its end in u is nearest to,
      // agreeing with the edge its end in v is nearest to on the opposite side (a door near
      // the top of u comes in near the bottom of v). Room v goes on that side, beside u,
      // its door lined up with u's; it slides along that edge if it would overlap.
      auto frac = [](const Room& r, int x, int y, int side) {   // 0 top, 1 bottom, 2 left, 3 right
        double w = std::max(1, r.maxX - r.minX), h = std::max(1, r.maxY - r.minY);
        switch (side) {
          case 0: return (y - r.minY) / h;
          case 1: return (r.maxY - y) / h;
          case 2: return (x - r.minX) / w;
          default: return (r.maxX - x) / w;
        }
      };
      const int opposite[4] = {1, 0, 3, 2};
      int side = 0;
      double best = 1e9;
      for (int s = 0; s < 4; s++) {
        double f = frac(a, pux, puy, s) + (b.unknown ? 0.5 : frac(b, pvx, pvy, opposite[s]));
        if (f < best) { best = f; side = s; }
      }
      // Better, the wall the door is in, as the picture shows it: a level doorway is in the
      // back or front wall (above or below), a rising one in the left wall, a falling one in
      // the right.
      if (!a.unknown) {
        int sl = slantAt(a, pux, puy);
        if (sl == 1) side = 2;
        else if (sl == -1) side = 3;
        else if (sl == 0) {
          double up = frac(a, pux, puy, 0) + (b.unknown ? 0.5 : frac(b, pvx, pvy, 1));
          double down = frac(a, pux, puy, 1) + (b.unknown ? 0.5 : frac(b, pvx, pvy, 0));
          side = up <= down ? 0 : 1;
        }
      }
      const int gap = 4;
      int ax = a.offX + pux, ay = a.offY + puy;   // u's door on the plan
      if (side <= 1) {   // above or below: the doors' x lined up
        b.offX = ax - pvx;
        b.offY = side == 0 ? a.minY + a.offY - gap - b.maxY : a.maxY + a.offY + gap - b.minY;
      } else {           // left or right: the doors' y lined up
        b.offY = ay - pvy;
        b.offX = side == 2 ? a.minX + a.offX - gap - b.maxX : a.maxX + a.offX + gap - b.minX;
      }
      // in the way of another room: slide along the edge (either way, nearest first), then
      // if that fails, further out
      int baseX = b.offX, baseY = b.offY;
      bool ok = !overlaps(b, v);
      for (int out = 0; out < 40 && !ok; out++)
        for (int k = 0; k <= 60 && !ok; k++)
          for (int sg = -1; sg <= 1 && !ok; sg += 2) {
            int along = sg * k * 2, away = out * 3;
            if (side <= 1) { b.offX = baseX + along; b.offY = baseY + (side == 0 ? -away : away); }
            else { b.offY = baseY + along; b.offX = baseX + (side == 2 ? -away : away); }
            ok = !overlaps(b, v);
          }
      if (!ok) { b.offX = baseX; b.offY = baseY; }
      placed[v] = 1;
      order.push_back(v);
    }
  }
  indoor_ = true;
  {   // the doors found: both ends once both rooms are explored, and the ways out
    // A bar sits where the door is: on its trigger tiles (EarthBound puts one on each tile
    // of a doorway), centred on all of them and lying along them when there are several.
    // Where the player comes out of a door is a step in front of it, so that end is used
    // only for a doorway with no trigger of its own (a one-way door).
    struct Trig { int room, x, y; };   // world pixels
    std::vector<Trig> trig, arrive;
    for (const Edge& e : edges) {
      if (!placed[e.from] || !placed[e.to] || rooms_[e.from].unknown || rooms_[e.to].unknown) continue;
      const auto& d = doors[e.door];
      trig.push_back({e.from, d.sx + 4, d.sy + 4});
      arrive.push_back({e.to, d.dx, d.dy});
    }
    for (const auto& x : exits)
      if (placed[x.second]) trig.push_back({x.second, doors[x.first].sx + 4, doors[x.first].sy + 4});
    std::vector<std::vector<Trig>> groups;   // one per doorway: tiles next to each other
    for (const Trig& t : trig) {
      bool dup = false;
      std::vector<Trig>* into = nullptr;
      for (auto& gr : groups) {
        if (gr[0].room != t.room) continue;
        for (const Trig& o : gr) {
          if (o.x == t.x && o.y == t.y) dup = true;
          if (std::abs(o.x - t.x) <= 8 && std::abs(o.y - t.y) <= 8) into = &gr;
        }
        if (into) break;
      }
      if (dup) continue;
      if (into) into->push_back(t); else groups.push_back({t});
    }
    auto put = [&](int room, int wx, int wy, int slant) {
      const Room& r = rooms_[room];
      int x = wx / S + r.offX, y = wy / S + r.offY;
      for (const auto& m : doorMarks_) if (std::abs(m.x - x) <= 3 && std::abs(m.y - y) <= 3) return;
      doorMarks_.push_back({x, y, slant});
    };
    for (const auto& gr : groups) {
      long sx = 0, sy = 0;
      int x0 = gr[0].x, x1 = x0, y0 = gr[0].y, y1 = y0;
      for (const Trig& t : gr) { sx += t.x; sy += t.y; x0 = std::min(x0, t.x); x1 = std::max(x1, t.x); y0 = std::min(y0, t.y); y1 = std::max(y1, t.y); }
      int cx = (int)(sx / (long)gr.size()), cy = (int)(sy / (long)gr.size());
      const Room& r = rooms_[gr[0].room];
      int slant;
      // the wall it is in, from the picture; a diagonal run of tiles settles it
      if (gr.size() < 2 || y0 == y1 || x0 == x1) {
        // (a doorway at the foot of the picture: its wall is just above)
        slant = slantAt(r, cx / S, cy / S);
        if (slant == 0) slant = slantAt(r, cx / S, cy / S - 3);
        // a doorway in a bottom corner is in that side wall (an arch at the foot of the slant)
        int mx = cx / S, my = cy / S, rw = r.maxX - r.minX + 1, rh = r.maxY - r.minY + 1;
        if (slant == 0 && my >= r.maxY - rh / 4) {
          if (mx <= r.minX + rw / 5) slant = 1;
          else if (mx >= r.maxX - rw / 5) slant = -1;
        }
      }
      else {                                 // a diagonal run of tiles
        const Trig& p = *std::min_element(gr.begin(), gr.end(), [](const Trig& a, const Trig& b) { return a.x < b.x; });
        const Trig& q = *std::max_element(gr.begin(), gr.end(), [](const Trig& a, const Trig& b) { return a.x < b.x; });
        slant = q.y < p.y ? 1 : -1;
      }
      put(gr[0].room, cx, cy, slant);
    }
    for (const Trig& t : arrive) {
      bool near = false;
      for (const auto& gr : groups)
        if (gr[0].room == t.room)
          for (const Trig& o : gr) near = near || (std::abs(o.x - t.x) <= 48 && std::abs(o.y - t.y) <= 48);
      if (!near) put(t.room, t.x, t.y, slantAt(rooms_[t.room], t.x / S, t.y / S));
    }
  }

  {   // tests: how it came out
    audit_.rooms = (int)rooms_.size();
    for (size_t i = 0; i < rooms_.size(); i++) {
      audit_.unknown += rooms_[i].unknown;
      audit_.unplaced += !placed[i];
      for (size_t j = i + 1; j < rooms_.size(); j++) {
        const Room& p = rooms_[i]; const Room& q = rooms_[j];
        if (placed[i] && placed[j] && p.minX + p.offX <= q.maxX + q.offX && p.maxX + p.offX >= q.minX + q.offX &&
            p.minY + p.offY <= q.maxY + q.offY && p.maxY + p.offY >= q.minY + q.offY) audit_.overlaps++;
      }
    }
    std::vector<std::vector<int>> gap(rooms_.size(), std::vector<int>(rooms_.size(), -1));
    for (const Edge& e : edges) {
      if (!placed[e.from] || !placed[e.to] || rooms_[e.from].unknown || rooms_[e.to].unknown) continue;
      const auto& d = doors[e.door];
      int ax = d.sx / S + rooms_[e.from].offX, ay = d.sy / S + rooms_[e.from].offY;
      int bx = d.dx / S + rooms_[e.to].offX, by = d.dy / S + rooms_[e.to].offY;
      // how far each end is from the other room (zero: the rooms touch at that door)
      auto boxDist = [](const Room& r, int x, int y) {
        int dx = std::max({r.minX + r.offX - x, 0, x - (r.maxX + r.offX)});
        int dy = std::max({r.minY + r.offY - y, 0, y - (r.maxY + r.offY)});
        return (int)std::lround(std::hypot(dx, dy));
      };
      int dist = std::min(boxDist(rooms_[e.to], ax, ay), boxDist(rooms_[e.from], bx, by));
      int a = std::min(e.from, e.to), b = std::max(e.from, e.to);
      if (gap[a][b] < 0 || dist < gap[a][b]) gap[a][b] = dist;
    }
    for (auto& row : gap) for (int v : row) if (v >= 0) {
      audit_.pairs++;
      audit_.worstGap = std::max(audit_.worstGap, v);
      if (v > 16) audit_.farPairs++;
    }
    audit_.marks = (int)doorMarks_.size();
  }

  // 4. Render the plan once.
  int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
  for (size_t i = 0; i < rooms_.size(); i++) {
    if (!placed[i]) continue;
    const Room& r = rooms_[i];
    x0 = std::min(x0, r.minX + r.offX); y0 = std::min(y0, r.minY + r.offY);
    x1 = std::max(x1, r.maxX + r.offX); y1 = std::max(y1, r.maxY + r.offY);
  }
  planX_ = x0; planY_ = y0; planW_ = x1 - x0 + 1; planH_ = y1 - y0 + 1;
  plan_.assign((size_t)planW_ * planH_, -1);
  for (size_t i = 0; i < rooms_.size(); i++) {
    if (!placed[i]) continue;
    const Room& r = rooms_[i];
    if (r.unknown) {
      int bx = r.minX + r.offX, by = r.minY + r.offY, bw = r.maxX - r.minX + 1, bh = r.maxY - r.minY + 1;
      unknown_.push_back({bx, by, bw, bh});
      for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
          bool edge = x == 0 || y == 0 || x == bw - 1 || y == bh - 1;
          plan_[(size_t)(by + y - planY_) * planW_ + (bx + x - planX_)] = edge ? kUnknownEdge : kUnknownFill;
        }
      continue;
    }
    for (uint32_t cell : r.cells) {
      int mx = (int16_t)(cell >> 16), my = (int16_t)(cell & 0xffff);
      int qx = mx + r.offX - planX_, qy = my + r.offY - planY_;
      plan_[(size_t)qy * planW_ + qx] = map.at(mx, my);
    }
    // Gaps closed in by the room (pits, pillars of the void, spots not recorded yet) are
    // part of it: filled with the game's black, so only its outer edge gets a red line.
    int bw = r.maxX - r.minX + 3, bh = r.maxY - r.minY + 3;   // its box, one pixel all round
    std::vector<uint8_t> out((size_t)bw * bh, 0);
    std::vector<int> st;
    auto cellAt = [&](int bx, int by) { return r.has(r.minX - 1 + bx, r.minY - 1 + by); };
    for (int bx = 0; bx < bw; bx++) { st.push_back(bx); st.push_back((bh - 1) * bw + bx); }
    for (int by = 0; by < bh; by++) { st.push_back(by * bw); st.push_back(by * bw + bw - 1); }
    while (!st.empty()) {
      int i = st.back(); st.pop_back();
      if (out[i]) continue;
      int bx = i % bw, by = i / bw;
      if (cellAt(bx, by)) continue;
      out[i] = 1;
      if (bx > 0) st.push_back(i - 1);
      if (bx < bw - 1) st.push_back(i + 1);
      if (by > 0) st.push_back(i - bw);
      if (by < bh - 1) st.push_back(i + bw);
    }
    for (int by = 1; by < bh - 1; by++)
      for (int bx = 1; bx < bw - 1; bx++) {
        if (out[by * bw + bx] || cellAt(bx, by)) continue;
        int qx = r.minX - 1 + bx + r.offX - planX_, qy = r.minY - 1 + by + r.offY - planY_;
        plan_[(size_t)qy * planW_ + qx] = kVoid;
      }
  }
  return true;
}

bool IndoorPlan::contains(int wx, int wy) const {
  return indoor_ && roomAt(wx / WorldMap::kScale, wy / WorldMap::kScale) >= 0;
}

bool IndoorPlan::reaches(int wx, int wy) const {
  if (!indoor_) return false;
  int mx = wx / WorldMap::kScale, my = wy / WorldMap::kScale;
  for (const Room& r : rooms_) if (r.near(mx, my, 2)) return true;
  return false;
}

int32_t IndoorPlan::at(int qx, int qy) const {
  qx -= planX_; qy -= planY_;
  if (qx < 0 || qy < 0 || qx >= planW_ || qy >= planH_) return -1;
  return plan_[(size_t)qy * planW_ + qx];
}

bool IndoorPlan::toPlan(int mx, int my, int& qx, int& qy) const {
  int r = roomAt(mx, my);
  if (r < 0) {   // over the void beside a room (a ladder, a rope): with the nearest one
    int best = 25;
    for (size_t i = 0; i < rooms_.size(); i++) {
      const Room& o = rooms_[i];
      if (o.unknown) continue;
      int d = std::max({o.minX - mx, mx - o.maxX, o.minY - my, my - o.maxY, 0});
      if (d < best) { best = d; r = (int)i; }
    }
    if (r < 0) return false;
  }
  qx = mx + rooms_[r].offX; qy = my + rooms_[r].offY;
  return true;
}

std::string IndoorPlan::describe() const {
  std::string s;
  char buf[160];
  for (const Room& r : rooms_) {
    std::snprintf(buf, sizeof buf, " [%s %d,%d-%d,%d off %d,%d]", r.unknown ? "?" : "room", r.minX * 4, r.minY * 4, r.maxX * 4, r.maxY * 4, r.offX, r.offY);
    s += buf;
  }
  return s;
}

}  // namespace ebt
