#include "fun_hardware/matrix_render.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <sstream>

namespace fun_hardware
{

namespace
{

// The fonts, drawn as text so they are easy to check and to extend: '#' = lit, ' ' = off.
// All rows of one glyph have the same length; that length is the glyph's width.
// To add a character, add a row to BOTH fonts (7 lines in the large one, 5 in the small).
constexpr int kMaxGlyphRows = 7;

struct Glyph
{
  char c;
  const char * rows[kMaxGlyphRows];  // the small font uses the first 5
};

const Glyph kLargeFont[] = {
  {'A', {" ### ", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"}},
  {'B', {"#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### "}},
  {'C', {" ### ", "#   #", "#    ", "#    ", "#    ", "#   #", " ### "}},
  {'D', {"#### ", "#   #", "#   #", "#   #", "#   #", "#   #", "#### "}},
  {'E', {"#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"}},
  {'F', {"#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#    "}},
  {'G', {" ### ", "#   #", "#    ", "# ###", "#   #", "#   #", " ### "}},
  {'H', {"#   #", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"}},
  {'I', {"###", " # ", " # ", " # ", " # ", " # ", "###"}},
  {'J', {"  ###", "   # ", "   # ", "   # ", "   # ", "#  # ", " ##  "}},
  {'K', {"#   #", "#  # ", "# #  ", "##   ", "# #  ", "#  # ", "#   #"}},
  {'L', {"#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####"}},
  {'M', {"#   #", "## ##", "# # #", "# # #", "#   #", "#   #", "#   #"}},
  {'N', {"#   #", "#   #", "##  #", "# # #", "#  ##", "#   #", "#   #"}},
  {'O', {" ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "}},
  {'P', {"#### ", "#   #", "#   #", "#### ", "#    ", "#    ", "#    "}},
  {'Q', {" ### ", "#   #", "#   #", "#   #", "# # #", "#  # ", " ## #"}},
  {'R', {"#### ", "#   #", "#   #", "#### ", "# #  ", "#  # ", "#   #"}},
  {'S', {" ####", "#    ", "#    ", " ### ", "    #", "    #", "#### "}},
  {'T', {"#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  "}},
  {'U', {"#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "}},
  {'V', {"#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  "}},
  {'W', {"#   #", "#   #", "#   #", "# # #", "# # #", "# # #", " # # "}},
  {'X', {"#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #"}},
  {'Y', {"#   #", "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  "}},
  {'Z', {"#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####"}},
  {'0', {" ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### "}},
  {'1', {"  #  ", " ##  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### "}},
  {'2', {" ### ", "#   #", "    #", "   # ", "  #  ", " #   ", "#####"}},
  {'3', {"#####", "   # ", "  #  ", "   # ", "    #", "#   #", " ### "}},
  {'4', {"   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # "}},
  {'5', {"#####", "#    ", "#### ", "    #", "    #", "#   #", " ### "}},
  {'6', {"  ## ", " #   ", "#    ", "#### ", "#   #", "#   #", " ### "}},
  {'7', {"#####", "    #", "   # ", "  #  ", " #   ", " #   ", " #   "}},
  {'8', {" ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### "}},
  {'9', {" ### ", "#   #", "#   #", " ####", "    #", "   # ", " ##  "}},
  {' ', {"   ", "   ", "   ", "   ", "   ", "   ", "   "}},
  {':', {" ", "#", "#", " ", "#", "#", " "}},
  {'!', {"#", "#", "#", "#", "#", " ", "#"}},
  {'.', {" ", " ", " ", " ", " ", " ", "#"}},
  {',', {"  ", "  ", "  ", "  ", "  ", " #", "# "}},
  {'\'', {"#", "#", " ", " ", " ", " ", " "}},
  {'?', {" ### ", "#   #", "    #", "   # ", "  #  ", "     ", "  #  "}},
  {'-', {"   ", "   ", "   ", "###", "   ", "   ", "   "}},
  {'+', {"     ", "  #  ", "  #  ", "#####", "  #  ", "  #  ", "     "}},
  {'=', {"     ", "     ", "#####", "     ", "#####", "     ", "     "}},
  {'/', {"    #", "    #", "   # ", "  #  ", " #   ", "#    ", "#    "}},
  {'%', {"##   ", "##  #", "   # ", "  #  ", " #   ", "#  ##", "   ##"}},
  {'(', {"  #", " # ", "#  ", "#  ", "#  ", " # ", "  #"}},
  {')', {"#  ", " # ", "  #", "  #", "  #", " # ", "#  "}},
};

const Glyph kSmallFont[] = {
  {'A', {" # ", "# #", "###", "# #", "# #"}},
  {'B', {"## ", "# #", "## ", "# #", "## "}},
  {'C', {" ##", "#  ", "#  ", "#  ", " ##"}},
  {'D', {"## ", "# #", "# #", "# #", "## "}},
  {'E', {"###", "#  ", "## ", "#  ", "###"}},
  {'F', {"###", "#  ", "## ", "#  ", "#  "}},
  {'G', {" ##", "#  ", "# #", "# #", " ##"}},
  {'H', {"# #", "# #", "###", "# #", "# #"}},
  {'I', {"###", " # ", " # ", " # ", "###"}},
  {'J', {"  #", "  #", "  #", "# #", " # "}},
  {'K', {"# #", "# #", "## ", "# #", "# #"}},
  {'L', {"#  ", "#  ", "#  ", "#  ", "###"}},
  {'M', {"#   #", "## ##", "# # #", "#   #", "#   #"}},
  {'N', {"#  #", "## #", "# ##", "#  #", "#  #"}},
  {'O', {" # ", "# #", "# #", "# #", " # "}},
  {'P', {"## ", "# #", "## ", "#  ", "#  "}},
  {'Q', {" # ", "# #", "# #", "## ", " ##"}},
  {'R', {"## ", "# #", "## ", "# #", "# #"}},
  {'S', {" ##", "#  ", " # ", "  #", "## "}},
  {'T', {"###", " # ", " # ", " # ", " # "}},
  {'U', {"# #", "# #", "# #", "# #", "###"}},
  {'V', {"# #", "# #", "# #", "# #", " # "}},
  {'W', {"#   #", "#   #", "# # #", "## ##", "#   #"}},
  {'X', {"# #", "# #", " # ", "# #", "# #"}},
  {'Y', {"# #", "# #", " # ", " # ", " # "}},
  {'Z', {"###", "  #", " # ", "#  ", "###"}},
  {'0', {"###", "# #", "# #", "# #", "###"}},
  {'1', {" # ", "## ", " # ", " # ", "###"}},
  {'2', {"## ", "  #", " # ", "#  ", "###"}},
  {'3', {"## ", "  #", " # ", "  #", "## "}},
  {'4', {"# #", "# #", "###", "  #", "  #"}},
  {'5', {"###", "#  ", "## ", "  #", "## "}},
  {'6', {" ##", "#  ", "###", "# #", "###"}},
  {'7', {"###", "  #", " # ", " # ", " # "}},
  {'8', {"###", "# #", "###", "# #", "###"}},
  {'9', {"###", "# #", "###", "  #", "## "}},
  {' ', {"  ", "  ", "  ", "  ", "  "}},
  {':', {" ", "#", " ", "#", " "}},
  {'!', {"#", "#", "#", " ", "#"}},
  {'.', {" ", " ", " ", " ", "#"}},
  {',', {"  ", "  ", "  ", " #", "# "}},
  {'\'', {"#", "#", " ", " ", " "}},
  {'?', {"## ", "  #", " # ", "   ", " # "}},
  {'-', {"   ", "   ", "###", "   ", "   "}},
  {'+', {"   ", " # ", "###", " # ", "   "}},
  {'=', {"   ", "###", "   ", "###", "   "}},
  {'/', {"  #", "  #", " # ", "#  ", "#  "}},
  {'%', {"# #", "  #", " # ", "#  ", "# #"}},
  {'(', {" #", "# ", "# ", "# ", " #"}},
  {')', {"# ", " #", " #", " #", "# "}},
};

struct FontTable
{
  const Glyph * glyphs;
  size_t count;
  int height;
};

FontTable table_for(Font font)
{
  if (font == Font::SMALL) {
    return {kSmallFont, std::size(kSmallFont), 5};
  }
  return {kLargeFont, std::size(kLargeFont), 7};
}

const Glyph & glyph_for(char c, Font font)
{
  const FontTable t = table_for(font);
  const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (size_t i = 0; i < t.count; i++) {
    if (t.glyphs[i].c == upper) {
      return t.glyphs[i];
    }
  }
  for (size_t i = 0; i < t.count; i++) {
    if (t.glyphs[i].c == '?') {
      return t.glyphs[i];
    }
  }
  return t.glyphs[0];  // not reached: both fonts have '?'
}

int glyph_width(const Glyph & g)
{
  return static_cast<int>(std::strlen(g.rows[0]));
}

}  // namespace

Frame::Frame(int width, int height)
: width_(std::max(width, 0)), height_(std::max(height, 0)),
  pixels_(static_cast<size_t>(width_) * static_cast<size_t>(height_))
{
}

void Frame::clear()
{
  std::fill(pixels_.begin(), pixels_.end(), Rgb{});
}

void Frame::set(int x, int y, Rgb color)
{
  if (x < 0 || y < 0 || x >= width_ || y >= height_) {
    return;
  }
  pixels_[static_cast<size_t>(y) * width_ + x] = color;
}

Rgb Frame::get(int x, int y) const
{
  if (x < 0 || y < 0 || x >= width_ || y >= height_) {
    return Rgb{};
  }
  return pixels_[static_cast<size_t>(y) * width_ + x];
}

int font_height(Font font)
{
  return table_for(font).height;
}

int text_width(const std::string & text, Font font)
{
  int width = 0;
  for (char c : text) {
    width += glyph_width(glyph_for(c, font));
  }
  if (text.size() > 1) {
    width += kGlyphSpacing * static_cast<int>(text.size() - 1);
  }
  return width;
}

void draw_text(Frame & frame, const std::string & text, int x, int y, int scale_y, Rgb color,
  Font font)
{
  scale_y = std::max(scale_y, 1);
  const int height = font_height(font);
  for (char c : text) {
    const Glyph & g = glyph_for(c, font);
    const int w = glyph_width(g);
    for (int row = 0; row < height; row++) {
      for (int col = 0; col < w; col++) {
        if (g.rows[row][col] != '#') {
          continue;
        }
        for (int dy = 0; dy < scale_y; dy++) {
          frame.set(x + col, y + row * scale_y + dy, color);
        }
      }
    }
    x += w + kGlyphSpacing;
  }
}

int text_x(int text_w, int panel_w, double elapsed_sec, double px_per_sec)
{
  if (text_w <= panel_w) {
    return (panel_w - text_w) / 2;
  }
  // One loop: from just off the right edge until the last column has left on the left.
  const long cycle = static_cast<long>(text_w) + panel_w;
  const long moved = static_cast<long>(std::floor(std::max(elapsed_sec, 0.0) * std::max(px_per_sec, 0.0)));
  return panel_w - static_cast<int>(moved % cycle);
}

void render_text(Frame & frame, const std::string & text, Rgb color,
  double elapsed_sec, double px_per_sec)
{
  frame.clear();
  // Twice as tall when the panel has room (16 rows: 14 used), otherwise the plain 7 rows.
  const int scale_y = frame.height() >= 2 * kGlyphHeight ? 2 : 1;
  const int y = (frame.height() - kGlyphHeight * scale_y) / 2;
  const int x = text_x(text_width(text), frame.width(), elapsed_sec, px_per_sec);
  draw_text(frame, text, x, y, scale_y, color);
}

namespace
{

// Splits on spaces; empty words (several spaces in a row) are dropped.
std::vector<std::string> split_words(const std::string & line)
{
  std::vector<std::string> words;
  std::istringstream in(line);
  std::string word;
  while (in >> word) {
    words.push_back(word);
  }
  return words;
}

// Splits on '\n'. "A\n\nB" gives an empty line in the middle.
std::vector<std::string> split_lines(const std::string & text)
{
  std::vector<std::string> lines;
  size_t start = 0;
  while (true) {
    const size_t nl = text.find('\n', start);
    lines.push_back(text.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
    if (nl == std::string::npos) {
      return lines;
    }
    start = nl + 1;
  }
}

// Wraps `text` into lines at most `width` wide. Breaks at spaces; with `break_words` it also
// breaks a word that is too wide on its own. Returns nothing if a word does not fit (or, with
// break_words, if not even one character fits).
std::optional<std::vector<std::string>> wrap(
  const std::string & text, int width, Font font, bool break_words)
{
  std::vector<std::string> out;
  for (const std::string & paragraph : split_lines(text)) {
    std::string line;
    for (std::string word : split_words(paragraph)) {
      // A word too wide for a line of its own: break it (or give up).
      while (text_width(word, font) > width) {
        if (!break_words) {
          return std::nullopt;
        }
        if (!line.empty()) {
          out.push_back(line);
          line.clear();
        }
        size_t n = 0;  // the most characters of `word` that fit
        while (n < word.size() && text_width(word.substr(0, n + 1), font) <= width) {
          n++;
        }
        if (n == 0) {
          return std::nullopt;
        }
        out.push_back(word.substr(0, n));
        word = word.substr(n);
      }
      const std::string joined = line.empty() ? word : line + " " + word;
      if (text_width(joined, font) <= width) {
        line = joined;
      } else {
        out.push_back(line);
        line = word;
      }
    }
    out.push_back(line);
  }
  return out;
}

int block_height(const TextBlock & b)
{
  const int n = static_cast<int>(b.lines.size());
  return n * font_height(b.font) * b.scale_y + std::max(n - 1, 0) * kLineSpacing;
}

}  // namespace

std::optional<TextBlock> fit_text(const std::string & text, int panel_w, int panel_h)
{
  struct Try
  {
    Font font;
    int scale_y;
    bool break_words;
  };
  // Biggest first: glyphs 14, 10, 7 and 5 pixels tall.
  const Try tries[] = {
    {Font::LARGE, 2, false},
    {Font::SMALL, 2, false},
    {Font::LARGE, 1, false},
    {Font::SMALL, 1, false},
    {Font::SMALL, 1, true},
  };
  for (const Try & t : tries) {
    if (font_height(t.font) * t.scale_y > panel_h) {
      continue;
    }
    auto lines = wrap(text, panel_w, t.font, t.break_words);
    if (!lines) {
      continue;
    }
    TextBlock block{t.font, t.scale_y, std::move(*lines)};
    if (block_height(block) <= panel_h) {
      return block;
    }
  }
  return std::nullopt;
}

void render_block(Frame & frame, const TextBlock & block, Rgb color)
{
  frame.clear();
  const int line_h = font_height(block.font) * block.scale_y;
  int y = (frame.height() - block_height(block)) / 2;
  for (const std::string & line : block.lines) {
    const int x = (frame.width() - text_width(line, block.font)) / 2;
    draw_text(frame, line, x, y, block.scale_y, color, block.font);
    y += line_h + kLineSpacing;
  }
}

std::string text_tail(const std::string & text, int panel_w, Font font)
{
  size_t start = 0;
  while (start < text.size() && text_width(text.substr(start), font) > panel_w) {
    start++;
  }
  return text.substr(start);
}

void render_tail(Frame & frame, const std::string & text, Rgb color)
{
  // Same size and place as render_text, so short text looks the same in both; the tail
  // always fits, so it never scrolls.
  render_text(frame, text_tail(text, frame.width()), color, 0.0, 0.0);
}

std::string countdown_text(double seconds_left)
{
  // Rounds up, so "0:00" shows for the first second past zero, then "-0:01", "-0:02", ...
  const long total = static_cast<long>(std::ceil(seconds_left));
  const long mag = total < 0 ? -total : total;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%s%ld:%02ld", total < 0 ? "-" : "", mag / 60, mag % 60);
  return buf;
}

std::string font_characters(Font font)
{
  const FontTable t = table_for(font);
  std::string chars;
  for (size_t i = 0; i < t.count; i++) {
    chars += t.glyphs[i].c;
  }
  return chars;
}

void render_bars(Frame & frame, bool left, bool right, Rgb color)
{
  frame.clear();
  for (int y = 0; y < frame.height(); y++) {
    for (int i = 0; i < BAR_WIDTH; i++) {
      if (left) {
        frame.set(i, y, color);
      }
      if (right) {
        frame.set(frame.width() - 1 - i, y, color);
      }
    }
  }
}

int pixel_frame_count(size_t rgb_bytes, int width, int height)
{
  if (width <= 0 || height <= 0) {
    return 0;
  }
  const size_t frame_bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 3;
  if (rgb_bytes == 0 || rgb_bytes % frame_bytes != 0) {
    return 0;
  }
  return static_cast<int>(rgb_bytes / frame_bytes);
}

int pixel_frame_at(double elapsed_sec, double frame_sec, int frame_count)
{
  if (frame_count <= 1 || frame_sec <= 0) {
    return 0;
  }
  const long step = static_cast<long>(std::floor(std::max(elapsed_sec, 0.0) / frame_sec));
  return static_cast<int>(step % frame_count);
}

void render_pixels(Frame & frame, const std::vector<uint8_t> & rgb, int width, int height,
  int index)
{
  frame.clear();
  const int count = pixel_frame_count(rgb.size(), width, height);
  if (index < 0 || index >= count) {
    return;
  }
  const int x0 = (frame.width() - width) / 2;
  const int y0 = (frame.height() - height) / 2;
  size_t i = static_cast<size_t>(index) * static_cast<size_t>(width) * height * 3;
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++, i += 3) {
      frame.set(x0 + x, y0 + y, Rgb{rgb[i], rgb[i + 1], rgb[i + 2]});
    }
  }
}

}  // namespace fun_hardware
