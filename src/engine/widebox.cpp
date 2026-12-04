#include "widebox.h"

#include <algorithm>
#include <cstring>

extern "C" {
#include "snes.h"
#include "ppu.h"
}

namespace ebt {

namespace {

// One 8x8 tile of the text layer, decoded: 0x01RRGGBB per pixel, 0 where transparent;
// idx (optional) gets each pixel's colour number.
void decodeTile(const Ppu* p, uint16_t e, uint32_t* out, uint8_t* idx = nullptr) {
  uint16_t tadr = p->bgLayer[p->textLayer].tileAdr;
  int palBase = p->mode == 0 ? p->textLayer * 32 : 0;   // mode 0 gives each layer its own 32 colours
  int ch = e & 0x3ff, pal = (e >> 10) & 7;
  bool hf = e & 0x4000, vf = e & 0x8000;
  for (int py = 0; py < 8; py++) {
    uint16_t wd = p->vram[(tadr + ch * 8 + (vf ? 7 - py : py)) & 0x7fff];
    for (int px = 0; px < 8; px++) {
      int bit = hf ? px : 7 - px;
      int ci = ((wd >> bit) & 1) | (((wd >> (8 + bit)) & 1) << 1);
      uint16_t c = p->cgram[(palBase + pal * 4 + ci) & 0xff];
      uint32_t rgb = ((c & 31) << 19) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 3);
      out[py * 8 + px] = ci ? (0x01000000 | rgb) : 0;
      if (idx) idx[py * 8 + px] = (uint8_t)ci;
    }
  }
}


}  // namespace

const WideBox::Shape WideBox::kField = {12, 1, 19, 8, 3, false};
const WideBox::Shape WideBox::kBattle = {4, 1, 24, 6, 2, true};

bool WideBox::prepare(Ppu* p, bool allowed, const Shape& s) {
  active_ = false;
  if (!allowed) { session_ = false; gone_ = 0; cols_ = 0; hist_.clear(); return false; }
  uint16_t map = p->bgLayer[p->textLayer].tilemapAdr;
  auto T = [&](int x, int y) { return (uint16_t)p->vram[(map + (y & 31) * 32 + (x & 31)) & 0x7fff]; };
  if (s.x != shape_.x || s.y != shape_.y || s.w != shape_.w || s.h != shape_.h) { shape_ = s; session_ = false; gone_ = 0; cols_ = 0; hist_.clear(); }
  const int x0 = s.x, y0 = s.y, x1 = s.x + s.w - 1, y1 = s.y + s.h - 1, stripW = (s.w - 2) * 8;
  // The window, whole and with nothing over it: its frame pieces where they belong, and
  // only text (or blank) inside. A prompt piece may sit in its bottom edge.
  // (Its left corners may be the ones for a window over another: the command menu stays up
  // beside a conversation started with Talk to.)
  auto leftCorner = [&](uint16_t t, uint16_t plain) { return t == plain || t == (plain | 3); };
  bool ok = leftCorner(T(x0, y0), 0x3c10) && T(x1, y0) == 0x7c10 && leftCorner(T(x0, y1), 0xbc10) && T(x1, y1) == 0xfc10;
  for (int x = x0 + 1; ok && x < x1; x++) {
    uint16_t b = T(x, y1);
    ok = T(x, y0) == 0x3c11 && (b == 0xbc11 || ((b & 0xfc00) == 0x3c00 && (b & 0x3ff) >= 0x14 && (b & 0x3ff) <= 0x1f));
  }
  for (int y = y0 + 1; ok && y < y1; y++) {
    ok = T(x0, y) == 0x3c12 && T(x1, y) == 0x7c12;
    for (int x = x0 + 1; ok && x < x1; x++) {
      uint16_t t = T(x, y);
      ok = (t & (s.always ? 0xe000 : 0xfc00)) == 0x2000 && (t & 0x3ff) >= 0x40;   // in battle, text in any colours (the SMAAAASH!! banner)
      // A choice in the message (Yes/No, Buy/Sell): its cursor, in the second palette.
      // (A chosen item shows a dot instead, for a moment.)
      const int c = t & 0x3ff;
      if (!ok && (t & 0xfc00) == 0x2400 && (c == 0x041 || c == 0x051 || c == 0x28d || c == 0x29d)) ok = true;
    }
  }
  if (!ok) {
    erasing_ = false;
    older_.clear();
    if (++gone_ > 2) { session_ = false; cols_ = 0; hist_.clear(); }
    return false;
  }
  gone_ = 0;
  // Its text lines, as drawn: ink is any pixel that differs from the blank tile.
  uint32_t tile[64];
  uint8_t idx[64], blankIdx[64];
  decodeTile(p, 0x2040, blank_, blankIdx);
  std::vector<Glyphs> old;
  old.swap(lines_);
  lines_.assign(s.lines, Glyphs());
  bool wrapped = false, bullet = false;
  for (int k = 0; k < s.lines; k++) {
    Glyphs& g = lines_[k];
    g.w = stripW;
    g.px.assign(16 * stripW, 0);
    int first = -1;
    for (int r = 0; r < 2; r++)
      for (int c = 0; c < s.w - 2; c++) {
        uint16_t te = T(x0 + 1 + c, y0 + 1 + 2 * k + r);
        if (te & 0x1c00) g.banner = true;   // (a choice line too: it keeps its own line and spacing)
        decodeTile(p, te, tile, idx);
        for (int i = 0; i < 64; i++)
          if (idx[i] != blankIdx[i]) {
            int px = c * 8 + i % 8;
            g.px[(r * 8 + i / 8) * stripW + px] = tile[i] ? tile[i] : 0x01000000;
            if (first < 0 || px < first) first = px;
          }
      }
    if (first >= 5) wrapped = true;   // an indented line: the game broke a message to fit
    if (first >= 0 && first < 5) bullet = true;   // a message starts here (menus are indented)
    g.start = first >= 0 && first < 5;
    g.lead = first;
    // The game erases a message tile by tile before it moves on (the bullet first): a line
    // that lost its first tiles is still the same line. It keeps starting its message (so
    // it does not join the one above) and where its ink began (so the rest stays put).
    if (first > 0)
      for (const Glyphs& o : old) {
        if (o.lead < 0 || o.lead >= first || o.w != g.w) continue;
        bool same = true;
        for (int y = 0; y < 16 && same; y++)
          for (int x = (first / 8 + 1) * 8; x < g.w && same; x++) same = o.px[y * g.w + x] == g.px[y * g.w + x];
        if (same) { g.start = g.start || o.start; g.lead = o.lead; break; }
      }
  }
  // Only ink taken away since last frame: the game is wiping its window (tile by tile, before
  // the next message). The wide box then keeps its layout, so what is left stays put.
  // (it stays so through the frames between two bites, until new ink shows)
  bool noNew = old.size() == lines_.size(), gone = false;
  for (size_t k = 0; k < lines_.size() && noNew; k++) {
    const Glyphs& g = lines_[k];
    const Glyphs& o = old[k];
    if (o.w != g.w || o.banner != g.banner) { noNew = false; break; }
    for (size_t i = 0; i < g.px.size() && noNew; i++) {
      if (g.px[i] && g.px[i] != o.px[i]) noNew = false;
      else if (!g.px[i] && o.px[i]) gone = true;
    }
  }
  erasing_ = noNew && (gone || erasing_);
  if (wrapped || bullet || s.always) session_ = true;   // dialogue: compact from its first letter
  if (!session_) { hist_.clear(); return false; }
  // The game scrolled a message up before it ended (its window was full): the line that went
  // off the top is kept, so the wide box (which has room for it) still shows the message from
  // its start instead of losing its first words and shrinking. A new message drops it.
  // In battle too: "You encounter the ... and its cohorts" stays on one line as it scrolls.
  // (The game takes a few frames to scroll, the top line half overwritten in between: the
  // line kept is the one from before it started, the oldest recent frame it scrolled from.)
  if (old.size() == lines_.size() && lines_.size() >= 2) {
    auto ink = [](const Glyphs& g) { return std::any_of(g.px.begin(), g.px.end(), [](uint32_t v) { return v != 0; }); };
    auto shiftedFrom = [&](const std::vector<Glyphs>& o) {
      if (o.size() != lines_.size()) return false;
      for (size_t k = 0; k + 1 < lines_.size(); k++) if (o[k + 1].px != lines_[k].px) return false;
      return true;
    };
    bool full = true;
    for (const Glyphs& g : old) full = full && ink(g);
    if (full && shiftedFrom(old) && old[0].px != lines_[0].px) {
      const Glyphs* top = &old[0];
      for (const auto& o : older_)   // newest first
        if (shiftedFrom(o) && ink(o[0])) top = &o[0];
        else break;
      hist_.push_back(*top);
      if (hist_.size() > 4) hist_.erase(hist_.begin());
    }
  }
  older_.insert(older_.begin(), std::move(old));
  if (older_.size() > 4) older_.pop_back();
  if (bullet) hist_.clear();
  // Scroll registers are 10-bit: the game shakes the screen with small offsets either way,
  // and -1 reads as 1023 (the box would land far off screen and blink).
  auto sgn = [](int v) { v &= 0x3ff; return v >= 512 ? v - 1024 : v; };
  gameL_ = x0 * 8 - sgn(p->bgLayer[p->textLayer].hScroll);
  decodeTile(p, 0x3c10, corner_);
  decodeTile(p, 0x3c11, hEdge_);
  decodeTile(p, 0x3c12, vEdge_);
  prompt_.clear();
  for (int x = x0 + 1; x < x1; x++) {
    uint16_t b = T(x, y1);
    if (b == 0xbc11) continue;
    std::vector<uint32_t> px(64);
    decodeTile(p, b, px.data());
    prompt_.push_back({x1 - x, px});
  }
  topY_ = y0 * 8 - sgn(p->bgLayer[p->textLayer].vScroll) - 1;   // screen row 0 is the picture's line 1
  bright_ = p->forcedBlank ? 0 : p->brightness;
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) p->bg3CellMask[(y & 31) * 32 + (x & 31)] = 1;
  active_ = true;
  return true;
}

void WideBox::draw(uint32_t* top, uint8_t* fixed, int topW, int extra) const {
  if (!active_ || bright_ <= 0) return;
  const int maxCols = std::min(64, (topW - 16) / 8);
  int rows = shape_.h;
  int cols = maxCols, boxL = (topW - maxCols * 8) / 2;
  auto shade = [&](uint32_t c) {
    if (bright_ >= 15) return c & 0xffffff;
    uint32_t r = (c >> 16 & 255) * bright_ / 15, g = (c >> 8 & 255) * bright_ / 15, b = (c & 255) * bright_ / 15;
    return r << 16 | g << 8 | b;
  };
  auto put = [&](int x, int y, uint32_t c) {
    if (!c || x < 0 || x >= topW || y < 0 || y >= 224) return;
    top[y * topW + x] = shade(c);
    fixed[y * topW + x] = 1;
  };
  auto cell = [&](int cx, int cy, const uint32_t* px, bool hf, bool vf) {
    for (int i = 0; i < 64; i++) {
      int sx = i % 8, sy = i / 8;
      put(boxL + cx * 8 + (hf ? 7 - sx : sx), topY_ + cy * 8 + (vf ? 7 - sy : sy), px[i]);
    }
  };
  // Words: runs of ink with less than three clear columns inside; a wider gap is a space.
  struct Word { int line, c0, c1, gap; bool starts; };
  std::vector<Word> words;
  std::vector<const Glyphs*> all;
  for (const Glyphs& g : hist_) all.push_back(&g);
  for (const Glyphs& g : lines_) all.push_back(&g);
  int contIndent = 1000, spaceW = 0, spaces = 0;
  for (int k = 0; k < (int)all.size(); k++) {
    const Glyphs& g = *all[k];
    std::vector<char> ink(g.w, 0);
    for (int x = 0; x < g.w; x++)
      for (int y = 0; y < 16 && !ink[x]; y++) ink[x] = g.px[y * g.w + x] != 0;
    int x = 0;
    bool firstWord = true;
    while (x < g.w) {
      if (!ink[x]) { x++; continue; }
      int s = x, e = x, clear = 0;
      for (int xx = x; xx < g.w; xx++) {
        if (ink[xx]) { e = xx; clear = 0; }
        else if (++clear >= 3) break;
      }
      if (firstWord) {
        bool starts = g.start || g.banner;   // the bullet at the line's start: a new message (a banner stands alone)
        if (!starts && !g.banner) contIndent = std::min(contIndent, s);   // (a choice line has its own spacing)
        words.push_back({k, s, e, 0, starts});
        firstWord = false;
      } else {
        int gp = s - (words.back().c1 + 1);
        words.push_back({k, s, e, gp, false});
        if (!g.banner) { spaceW += gp; spaces++; }   // (a choice line's wide gaps are not spaces)
      }
      x = e + 1;
    }
  }
  const int seenIndent = contIndent;
  // Earlier text above a new message goes, so the new one is on the top line from its first
  // letter and never moves: in field dialogue everything before the newest message (the game
  // waited for a button before it, so it was read), in battle the tail of one the game has
  // scrolled up (battle lines follow each other without a button, so they stay together).
  int firstStart = -1;
  for (const Word& w : words)
    if (w.starts && !all[w.line]->banner && (firstStart < 0 || !shape_.always)) firstStart = w.line;
  if (firstStart > 0)
    words.erase(std::remove_if(words.begin(), words.end(), [&](const Word& w) { return w.line < firstStart && !all[w.line]->banner; }), words.end());
  int space = spaces ? std::max(3, std::min(8, spaceW / spaces)) : 4;
  // Lay them out again across the wide box: a message starts a line, its words follow on.
  // The box stays where the game's own window sits (where the message started typing): it
  // grows to the right as far as the screen allows and the text wraps there; it never moves.
  // A new message at the top with fewer words than before (the window was cleared or moved
  // on) starts it afresh.
  if (erasing_ && !placed_.empty() && placedHist_ == hist_.size() && cols_ > 0 && !words.empty()) {
    boxL = left_; cols = cols_; rows = rows_;
  } else {
  if (words.empty() || (words.front().starts && (int)words.size() < words_)) cols_ = 0;   // cleared, or a new page: start small
  // Text gone from the window (the game scrolled it up between messages): the box gets only
  // as tall as what is left. It still never moves or narrows, and never shrinks while typing.
  else if ((int)words.size() < words_) rows_ = 0;
  words_ = (int)words.size();
  if (cols_ == 0) { left_ = -1; rows_ = 0; joinSpace_ = 0; contIndent_ = -1; geom_.pages++; }
  // (once a page has an indented line, wrapped lines start there for good: something the
  // game draws for a moment, a choice's cursor say, does not nudge text already shown)
  if (contIndent_ < 0 && seenIndent != 1000) contIndent_ = seenIndent;
  contIndent = contIndent_ >= 0 ? contIndent_ : 8;
  if (left_ < 0) left_ = std::max(8, std::min(extra + gameL_, topW - 8 - shape_.w * 8));
  const int roomCols = std::max(shape_.w, std::min(maxCols, (topW - 8 - left_) / 8));
  const int maxW = roomCols * 8 - 16;
  struct Placed { int word, x; };
  std::vector<std::vector<Placed>> out;
  int x = 0, prevLine = -1;
  for (int i = 0; i < (int)words.size(); i++) {
    const Word& w = words[i];
    int width = w.c1 - w.c0 + 1;
    bool newLine = w.line != prevLine;
    // (the top line keeps its own place: when the game erases a message's bullet just before
    // it moves on, the rest of that line must not jump to where continuation lines start)
    if (out.empty() || (newLine && w.starts)) { out.push_back({}); x = w.c0; }
    else {
      if (newLine && !joinSpace_) joinSpace_ = space;
      // (a line's first word, if the game has begun erasing it, sits where its whole was)
      const int lead = all[w.line]->lead;
      int gap = newLine ? joinSpace_ + (lead >= 0 && lead < w.c0 ? w.c0 - lead : 0) : w.gap;
      if (x + gap + width > maxW) { out.push_back({}); x = contIndent; }
      else x += gap;
    }
    out.back().push_back({i, x});
    x += width;
    prevLine = w.line;
  }
  int first = std::max(0, (int)out.size() - shape_.lines);
  int widest = 0;
  for (int li = first; li < (int)out.size(); li++)
    for (const Placed& pl : out[li]) widest = std::max(widest, pl.x + words[pl.word].c1 - words[pl.word].c0 + 1);
  // As wide as its longest line (never narrower than the game's window), growing while a
  // message types and never shrinking mid-message.
  cols_ = std::max(cols_, std::min(roomCols, std::max(shape_.w, (widest + 16 + 7) / 8)));
  rows_ = std::max(rows_, 2 + 2 * std::max(1, (int)out.size() - first));   // a frame cell above and below, 2 cells a line
  cols = cols_;
  rows = rows_;
  boxL = left_;
  geom_.left = left_; geom_.cols = cols; geom_.rows = rows; geom_.top = topY_; geom_.used = std::max(0, (int)out.size() - first);
  geom_.words.clear();
  for (int li = first; li < (int)out.size(); li++)
    for (const Placed& pl : out[li])
      geom_.words.push_back({words[pl.word].line, words[pl.word].c0, li - first, pl.x});   // (counting kept lines: steady through a scroll)
  placed_.clear();
  placedHist_ = hist_.size();
  for (int li = first; li < (int)out.size(); li++)
    for (const Placed& pl : out[li]) placed_.push_back({words[pl.word].line, words[pl.word].c0, words[pl.word].c1, li - first, pl.x});
  }
  // The frame, as the game draws its windows, then the blank inside.
  for (int cy = 0; cy < rows; cy++)
    for (int cx = 0; cx < cols; cx++) {
      bool l = cx == 0, r = cx == cols - 1, t = cy == 0, b = cy == rows - 1;
      if ((l || r) && (t || b)) cell(cx, cy, corner_, r, b);
      else if (t || b) cell(cx, cy, hEdge_, false, b);
      else if (l || r) cell(cx, cy, vEdge_, r, false);
      else cell(cx, cy, blank_, false, false);
    }
  for (const auto& pr : prompt_) cell(cols - 1 - pr.first, rows - 1, pr.second.data(), false, false);

  for (const auto& pl : placed_) {   // (while the game wipes its window, what it took is blank here too)
    if (pl[0] >= (int)all.size()) continue;
    const Glyphs& g = *all[pl[0]];
    int y0 = topY_ + 8 + 16 * pl[3];
    for (int yy = 0; yy < 16; yy++)
      for (int xx = pl[1]; xx <= pl[2] && xx < g.w; xx++) put(boxL + 8 + pl[4] + (xx - pl[1]), y0 + yy, g.px[yy * g.w + xx]);
  }
}

}  // namespace ebt
