#pragma once

// Drawing for the LED matrix: a small built-in font, text layout, scrolling and the
// countdown text. No ROS and no hardware here, so it is the same in simulation and on the Pi,
// and it can be unit tested (test/test_matrix_render.cpp).

#include <cstdint>
#include <optional>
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

// Two built-in fonts. Both have the same characters.
//   LARGE: 7 pixels high, most letters 5 wide. The normal font.
//   SMALL: 5 pixels high, most letters 3 wide. For fitting long text on the panel at once.
enum class Font {LARGE, SMALL};

// Height in pixels of a font's glyphs (before scale_y).
int font_height(Font font);

// Height of the large font, kept for older code.
constexpr int kGlyphHeight = 7;
// Empty columns between two characters, and empty rows between two lines of text.
constexpr int kGlyphSpacing = 1;
constexpr int kLineSpacing = 1;

// Width in pixels of `text` drawn with a built-in font. Lowercase is drawn as uppercase;
// characters the font does not have are drawn as '?'.
int text_width(const std::string & text, Font font = Font::LARGE);

// Draws `text` with its top-left corner at (x, y). Every font row is drawn `scale_y` pixels
// tall, which makes the 7-pixel font fill a 16-pixel panel (scale_y = 2).
void draw_text(Frame & frame, const std::string & text, int x, int y, int scale_y, Rgb color,
  Font font = Font::LARGE);

// Left edge of the text at `elapsed_sec` after it was first shown.
// Text that fits is centred and does not move. Wider text starts just off the right edge,
// moves left at `px_per_sec`, and comes in again from the right once it has left the panel.
int text_x(int text_w, int panel_w, double elapsed_sec, double px_per_sec);

// Clears the frame and draws one line of text, centred vertically, scrolling if needed.
void render_text(Frame & frame, const std::string & text, Rgb color,
  double elapsed_sec, double px_per_sec);

// Text laid out to fit on the panel at once: one or more lines, each centred.
struct TextBlock
{
  Font font = Font::LARGE;
  int scale_y = 1;
  std::vector<std::string> lines;
};

// Finds the biggest way to show all of `text` at once on a panel_w x panel_h panel.
// It tries, from biggest to smallest: the large font, the small font stretched twice as
// tall, the large font, the small font; for each it wraps the text at spaces onto as many
// lines as fit. As a last resort it breaks words in the middle (small font). "\n" in `text`
// always starts a new line. Returns nothing if the text does not fit even then.
std::optional<TextBlock> fit_text(const std::string & text, int panel_w, int panel_h);

// Clears the frame and draws `block`, centred both ways.
void render_block(Frame & frame, const TextBlock & block, Rgb color);

// For typing: the end of `text` that fits on one panel_w-wide line in `font`. Whole
// characters are dropped from the front, so nothing is cut in half.
std::string text_tail(const std::string & text, int panel_w, Font font = Font::LARGE);

// Clears the frame and draws the end of `text` that fits (text_tail), big and centred.
// Each character typed pushes the older ones to the left; the oldest drop off the edge.
void render_tail(Frame & frame, const std::string & text, Rgb color);

// Clears the frame and draws full-height bars, BAR_WIDTH pixels wide, at the left and/or
// right edge (MODE_BARS).
constexpr int BAR_WIDTH = 3;
void render_bars(Frame & frame, bool left, bool right, Rgb color);

// MODE_PIXELS: any picture, or an animation. `rgb` holds the frames back to back, each
// width x height pixels of 3 bytes (r g b), row by row from the top left.
// How many whole frames `rgb_bytes` bytes hold; 0 if the size is not a whole number of frames.
int pixel_frame_count(size_t rgb_bytes, int width, int height);
// Which frame shows at `elapsed_sec`: each one for `frame_sec`, looping. 0 if frame_sec <= 0.
int pixel_frame_at(double elapsed_sec, double frame_sec, int frame_count);
// Clears the frame and draws frame number `index` of the grid, centred on the panel (a bigger
// grid is cut off at the edges). Draws nothing if `index` is not one of the frames.
void render_pixels(Frame & frame, const std::vector<uint8_t> & rgb, int width, int height,
  int index);

// The countdown as shown on the panel, e.g. "10:00", "4:59", "0:07". Partial seconds round
// up, so a fresh 5-minute countdown shows "5:00". Past zero it goes negative: "0:00" for the
// first second, then "-0:01", "-0:02", ...
std::string countdown_text(double seconds_left);

// All characters a font can draw, for the tests.
std::string font_characters(Font font = Font::LARGE);

}  // namespace fun_hardware
