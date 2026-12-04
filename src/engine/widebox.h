// The game's message windows, widened into the widescreen margins.
//
// The field dialogue window and the battle message window have line breaks written for
// their width. When a message runs over more than one line, the game's window is hidden and
// a wide copy is drawn in its place: the game's own rendered text (read back from VRAM, so
// font, colours, names and the typing all stay the game's), split into words at the spaces
// and laid out again across the wide box. Lines that start a message (with the bullet) start
// a paragraph; the indented lines after them join on.
//
// Only a plain message window is replaced, and only while nothing overlaps it: any other
// window over it (a Yes/No choice, a menu, a battle banner) and the game's own window shows
// as it is.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

struct Ppu;

namespace ebt {

class WideBox {
 public:
  // The game's message windows, in tilemap cells, with their text lines (16 px each).
  struct Shape { int x, y, w, h, lines; bool always; };   // always: wide even for one line
  static const Shape kField, kBattle;

  // At the start of a picture, with VRAM as it will be drawn: looks for the window `shape`
  // on the text layer and, when the wide box replaces it, hides its cells in
  // ppu->bg3CellMask (returns true). Does not clear the mask.
  bool prepare(Ppu* ppu, bool allowed, const Shape& shape);
  // After the picture: the wide box over the top screen (fixed[] marks pixels that must not
  // follow the smooth scroll).
  void draw(uint32_t* top, uint8_t* fixed, int topW, int extra) const;   // extra: the margin each side
  bool active() const { return active_; }
  struct Geom {   // as last drawn (tests)
    int left = -1, cols = 0, rows = 0, used = 0, pages = 0, top = 0;
    std::vector<std::array<int, 4>> words;   // each word: its line (kept lines first), first column, line shown on, x
  };
  const Geom& geom() const { return geom_; }

 private:
  struct Glyphs {   // one source text line: ink pixels (0 = none) of a strip 16 high
    int w = 0;
    bool banner = false;   // a picture in its own colours (SMAAAASH!!), not text
    bool start = false;    // a message starts on this line (it had the bullet)
    int lead = -1;         // where its ink began before the game started erasing it
    std::vector<uint32_t> px;
  };
  Shape shape_ = kField;
  bool active_ = false;
  bool session_ = false;   // this window went wide; it stays wide until it closes
  int gone_ = 0;           // pictures since the window was last seen
  int topY_ = 0;           // the box's top on screen
  int bright_ = 15;
  int gameL_ = 0;           // the game's window's left edge, before the widescreen margin
  // The box's size and place: as tall as its lines and as wide as its longest line (never narrower than the game's
  // window), growing while a message types and never shrinking mid-message, so it doesn't jump.
  mutable int cols_ = 0, rows_ = 0, left_ = -1, words_ = 0;
  // The space put where a line the game broke joins the one before: measured once, when the
  // first join is laid out, and kept for the message. (Measured afresh each picture, it
  // changed as later words typed in, and the joined words slid a pixel or two.)
  mutable int joinSpace_ = 0;
  mutable int contIndent_ = -1;   // where wrapped lines start, fixed for the page once seen
  bool erasing_ = false;   // this frame the game only took ink away (it is wiping the window)
  mutable std::vector<std::array<int, 5>> placed_;   // last layout: source line, c0, c1, row, x
  mutable size_t placedHist_ = 0;
  mutable Geom geom_;
  uint32_t corner_[64] = {}, hEdge_[64] = {}, vEdge_[64] = {}, blank_[64] = {};
  std::vector<std::pair<int, std::vector<uint32_t>>> prompt_;   // bottom-edge pieces: cells from the right, pixels
  std::vector<Glyphs> lines_;   // the source lines, as the game drew them
  std::vector<std::vector<Glyphs>> older_;   // the lines of the few frames before last (a scroll takes the game a few frames)
  std::vector<Glyphs> hist_;    // lines of the current message the game has scrolled off its window
};

}  // namespace ebt
