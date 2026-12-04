// Tiny software canvas used for the bottom-screen UI. Pixels are 0x00RRGGBB.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ebt {

struct Font {            // variable-width 16x16 1bpp font, loaded from the ROM at runtime
  uint8_t width[96] = {};
  uint8_t glyph[96][32] = {};
  bool loaded = false;
};

struct Image {           // small RGBA-less sprite: 0 = transparent, else 0x01RRGGBB
  int w = 0, h = 0;
  std::vector<uint32_t> px;
};

// Tests: where text and panels were drawn on a canvas, to find text that is cut off,
// spills out of its panel, or lands on other text.
struct DrawAudit {
  struct Text { int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1; bool cut = false; std::string s; size_t panels = 0; };   // its lit pixels' bounds; panels drawn before it
  struct Panel { int x, y, w, h; };
  std::vector<Text> texts;
  std::vector<Panel> panels;
  std::vector<int> owner;                      // per pixel: the text that lit it (-1 none)
  std::vector<std::pair<int, int>> overlaps;   // texts lighting the same pixels
};

class Canvas {
 public:
  Canvas(int w, int h) : w_(w), h_(h), px_(w * h) {}
  void setAudit(DrawAudit* a) { audit_ = a; if (a) { *a = DrawAudit(); a->owner.assign((size_t)w_ * h_, -1); } }
  int w() const { return w_; }
  int h() const { return h_; }
  const uint32_t* data() const { return px_.data(); }
  uint32_t* pixels() { return px_.data(); }   // (no clip or audit: for whole-area effects)
  void setFont(const Font* f) { font_ = f; }
  void setClip(int x0, int y0, int x1, int y1) {   // always kept inside the canvas
    cx0_ = x0 < 0 ? 0 : x0; cy0_ = y0 < 0 ? 0 : y0;
    cx1_ = x1 > w_ ? w_ : x1; cy1_ = y1 > h_ ? h_ : y1;
  }
  void resetClip() { cx0_ = 0; cy0_ = 0; cx1_ = w_; cy1_ = h_; }

  void clear(uint32_t c);
  // The whole canvas as a checkerboard of cell-sized squares, b on a (a in the top-left).
  void checker(uint32_t a, uint32_t b, int cell);
  void blendAll(uint32_t c, int a256) {   // mix every pixel towards c (a256 = 0..256)
    for (uint32_t& p : px_) {
      uint32_t r = ((p >> 16 & 255) * (256 - a256) + (c >> 16 & 255) * a256) >> 8;
      uint32_t g = ((p >> 8 & 255) * (256 - a256) + (c >> 8 & 255) * a256) >> 8;
      uint32_t b = ((p & 255) * (256 - a256) + (c & 255) * a256) >> 8;
      p = r << 16 | g << 8 | b;
    }
  }
  void mix(const Canvas& o, int a256) {   // blend another canvas of the same size over this one
    if (o.w_ != w_ || o.h_ != h_) return;
    if (a256 >= 256) { px_ = o.px_; return; }
    for (size_t i = 0; i < px_.size(); i++) {
      uint32_t p = px_[i], q = o.px_[i];
      uint32_t r = ((p >> 16 & 255) * (256 - a256) + (q >> 16 & 255) * a256) >> 8;
      uint32_t g = ((p >> 8 & 255) * (256 - a256) + (q >> 8 & 255) * a256) >> 8;
      uint32_t b = ((p & 255) * (256 - a256) + (q & 255) * a256) >> 8;
      px_[i] = r << 16 | g << 8 | b;
    }
  }
  // rows y0..y1-1 out to a buffer and back (the Map tab holds its last picture through a door)
  void copyRows(int y0, int y1, std::vector<uint32_t>& out) const { out.assign(px_.begin() + y0 * w_, px_.begin() + y1 * w_); }
  void blendRows(int y0, int y1, uint32_t c, int a256) {   // blendAll, for rows y0..y1-1 only
    for (int i = y0 * w_; i < y1 * w_ && i < (int)px_.size(); i++) {
      uint32_t p = px_[i];
      uint32_t r = ((p >> 16 & 255) * (256 - a256) + (c >> 16 & 255) * a256) >> 8;
      uint32_t g = ((p >> 8 & 255) * (256 - a256) + (c >> 8 & 255) * a256) >> 8;
      uint32_t b = ((p & 255) * (256 - a256) + (c & 255) * a256) >> 8;
      px_[i] = r << 16 | g << 8 | b;
    }
  }
  void pasteRows(int y0, const std::vector<uint32_t>& in) {
    if (y0 * w_ + (int)in.size() <= (int)px_.size()) std::copy(in.begin(), in.end(), px_.begin() + y0 * w_);
  }
  void rotateRowsUp(int n) {   // the top n rows move to the bottom, the rest up by n
    if (n <= 0 || n >= h_) return;
    std::vector<uint32_t> top(px_.begin(), px_.begin() + n * w_);
    std::copy(px_.begin() + n * w_, px_.end(), px_.begin());
    std::copy(top.begin(), top.end(), px_.end() - n * w_);
  }
  void fill(int x, int y, int w, int h, uint32_t c);
  // A picture (0x00RRGGBB, w x h) at (x, y), each pixel scale x scale, inside the clip.
  void picture(const uint32_t* src, int w, int h, int x, int y, int scale = 1) {
    for (int j = 0; j < h * scale; j++) {
      int yy = y + j;
      if (yy < cy0_ || yy >= cy1_) continue;
      const uint32_t* row = src + (size_t)(j / scale) * w;
      for (int i = 0; i < w * scale; i++) {
        int xx = x + i;
        if (xx >= cx0_ && xx < cx1_) px_[(size_t)yy * w_ + xx] = row[i / scale] & 0xffffff;
      }
    }
  }
  void frame(int x, int y, int w, int h, uint32_t c);            // 1px outline
  void panel(int x, int y, int w, int h, uint32_t bg, uint32_t border); // rounded window
  void roundFill(int x, int y, int w, int h, int r, uint32_t c);        // filled, round corners
  void bar(int x, int y, int w, int h, int val, int max, uint32_t fg, uint32_t bg);
  int text(int x, int y, const std::string& s, uint32_t c, int scale = 1); // returns end x
  int textWidth(const std::string& s, int scale = 1) const;
  // Whether text drawn at (x, y) with the 1-pixel dark outline would put any pixel inside
  // the box x0..x1, y0..y1 (ends included): letters are checked by the pixels they light.
  bool textTouches(int x, int y, const std::string& s, int scale, int x0, int y0, int x1, int y1) const;
  // word-wraps into maxW; returns number of lines drawn (draws nothing if !draw)
  int textWrap(int x, int y, int maxW, const std::string& s, uint32_t c, bool draw = true, int lineH = 13);
  void blit(const Image& im, int x, int y, int scale = 1, bool dim = false);
  // Fit a sprite in a box (standing on its bottom edge, centred): doubled when it fits
  // that way, shrunk by whole steps when too big.
  // solid != 0 draws it as a silhouette in that colour.
  void blitFit(const Image& im, int x, int y, int bw, int bh, uint32_t solid = 0) {
    if (!im.w || !im.h) return;
    int f = 1, up = im.w * 2 <= bw && im.h * 2 <= bh ? 2 : 1;
    if (up == 2) {
      int ox = x + (bw - im.w * 2) / 2, oy = y + bh - im.h * 2;
      for (int j = 0; j < im.h * 2; j++)
        for (int i = 0; i < im.w * 2; i++) {
          uint32_t p = im.px[(size_t)(j / 2) * im.w + i / 2];
          if (p) put(ox + i, oy + j, solid ? solid : p & 0xffffff);
        }
      return;
    }
    while (im.w > bw * f || im.h > bh * f) f++;
    int w = im.w / f, h = im.h / f, ox = x + (bw - w) / 2, oy = y + bh - h;
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++) {
        uint32_t p = im.px[(size_t)(j * f) * im.w + i * f];
        if (p) put(ox + i, oy + j, solid ? solid : p & 0xffffff);
      }
  }

 private:
  void put(int x, int y, uint32_t c) {
    if (x >= cx0_ && x < cx1_ && y >= cy0_ && y < cy1_) px_[y * w_ + x] = c;
  }
  void auditPixel(int idx, int x, int y);
  DrawAudit* audit_ = nullptr;
  bool inText_ = false;   // a scaled letter's pixels are fills: not paint over other text
  int w_, h_;
  int cx0_ = 0, cy0_ = 0, cx1_ = w_, cy1_ = h_;   // clip starts as the whole canvas
  std::vector<uint32_t> px_;
  const Font* font_ = nullptr;
};

}  // namespace ebt
