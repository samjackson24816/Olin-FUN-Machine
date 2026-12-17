#pragma once
// Pictures and animations for the LED matrix (32 x 16), drawn as text so they are easy to read
// and to change. Each frame is a list of rows; each character is one pixel, and its colour comes
// from a palette. A character that is not in the palette ('.', ' ', ...) is off.
//
//   const PixelGrid heart = pixel_grid({{
//       ".#.#.",
//       "#####",
//       ".###.",
//       "..#..",
//     }}, {{'#', {255, 0, 0}}});
//   m_.matrix_pixels(heart);
//
// With several frames and a frame_sec, matrix_node loops them by itself until the next command.
// No ROS here, so it can be unit tested (test/test_pixel_art.cpp).

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fun_core
{

struct Color
{
  uint8_t r = 0, g = 0, b = 0;
};

using Palette = std::map<char, Color>;

// One picture or an animation, ready to send to the matrix (MatrixCommand MODE_PIXELS).
struct PixelGrid
{
  int width = 0;
  int height = 0;
  double frame_sec = 0.0;    // how long each frame shows; the last is followed by the first
  std::vector<uint8_t> rgb;  // r g b per pixel, row by row from the top left, frame after frame

  int frames() const;
};

// Builds a grid from frames drawn as text. The grid is as wide as the longest row and as tall as
// the frame with the most rows; shorter rows and frames are filled with off pixels.
// A grid smaller than the panel is shown centred.
PixelGrid pixel_grid(
  const std::vector<std::vector<std::string>> & frames, const Palette & palette,
  double frame_sec = 0.0);

}  // namespace fun_core
