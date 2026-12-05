#include "fun_hardware/matrix_render.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fun_hardware
{

namespace
{

// The font, drawn as text so it is easy to check and to extend: '#' = lit, ' ' = off.
// All rows of one glyph have the same length; that length is the glyph's width.
// To add a character, add a row here with the same 7 lines.
struct Glyph
{
  char c;
  const char * rows[kGlyphHeight];
};

const Glyph kFont[] = {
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

const Glyph & glyph_for(char c)
{
  const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (const Glyph & g : kFont) {
    if (g.c == upper) {
      return g;
    }
  }
  for (const Glyph & g : kFont) {
    if (g.c == '?') {
      return g;
    }
  }
  return kFont[0];  // not reached: the font has '?'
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

int text_width(const std::string & text)
{
  int width = 0;
  for (char c : text) {
    width += glyph_width(glyph_for(c));
  }
  if (text.size() > 1) {
    width += kGlyphSpacing * static_cast<int>(text.size() - 1);
  }
  return width;
}

void draw_text(Frame & frame, const std::string & text, int x, int y, int scale_y, Rgb color)
{
  scale_y = std::max(scale_y, 1);
  for (char c : text) {
    const Glyph & g = glyph_for(c);
    const int w = glyph_width(g);
    for (int row = 0; row < kGlyphHeight; row++) {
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

std::string countdown_text(double seconds_left)
{
  const long total = seconds_left > 0 ? static_cast<long>(std::ceil(seconds_left)) : 0;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%ld:%02ld", total / 60, total % 60);
  return buf;
}

std::string font_characters()
{
  std::string chars;
  for (const Glyph & g : kFont) {
    chars += g.c;
  }
  return chars;
}

}  // namespace fun_hardware
