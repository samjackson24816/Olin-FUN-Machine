#pragma once

// Drawing for the LED matrix: a small built-in font, text layout, scrolling and the
// countdown text. No ROS and no hardware here, so it is the same in simulation and on the Pi,
// and it can be unit tested (test/test_matrix_render.cpp).

#include <cstdint>
#include <string>
#include <vector>

namespace fun_hardware
{

struct Rgb
{
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Rgb &) const = default;
};

// One picture for the panel: width x height pixels, (0, 0) is the top left.
class Frame
{
public:
  Frame(int width, int height);

  int width() const {return width_;}
  int height() const {return height_;}

  void clear();
  // Pixels outside the frame are ignored, so text can be drawn partly off the edge.
  void set(int x, int y, Rgb color);
  Rgb get(int x, int y) const;

  bool operator==(const Frame &) const = default;

private:
  int width_;
  int height_;
  std::vector<Rgb> pixels_;  // row by row
};

// Every glyph is 7 pixels high. Widths differ: most letters are 5, ':' and '!' are 1.
constexpr int kGlyphHeight = 7;
// Empty columns between two characters.
constexpr int kGlyphSpacing = 1;

// Width in pixels of `text` drawn with the built-in font. Lowercase is drawn as uppercase;
// characters the font does not have are drawn as '?'.
int text_width(const std::string & text);

// Draws `text` with its top-left corner at (x, y). Every font row is drawn `scale_y` pixels
// tall, which makes the 7-pixel font fill a 16-pixel panel (scale_y = 2).
void draw_text(Frame & frame, const std::string & text, int x, int y, int scale_y, Rgb color);

// Left edge of the text at `elapsed_sec` after it was first shown.
// Text that fits is centred and does not move. Wider text starts just off the right edge,
// moves left at `px_per_sec`, and comes in again from the right once it has left the panel.
int text_x(int text_w, int panel_w, double elapsed_sec, double px_per_sec);

// Clears the frame and draws one line of text, centred vertically, scrolling if needed.
void render_text(Frame & frame, const std::string & text, Rgb color,
  double elapsed_sec, double px_per_sec);

// The countdown as shown on the panel, e.g. "10:00", "4:59", "0:07". Partial seconds round
// up, so a fresh 5-minute countdown shows "5:00". Zero or less shows "0:00".
std::string countdown_text(double seconds_left);

// All characters the font can draw, for the tests.
std::string font_characters();

}  // namespace fun_hardware
