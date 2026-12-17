// Unit tests for pixel_grid and the drawn animations. Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include "fun_core/matrix_art.hpp"
#include "fun_core/pixel_art.hpp"

using fun_core::Color;
using fun_core::pixel_grid;
using fun_core::PixelGrid;

namespace
{
Color at(const PixelGrid & g, int frame, int x, int y)
{
  const size_t i = ((static_cast<size_t>(frame) * g.height + y) * g.width + x) * 3;
  return {g.rgb[i], g.rgb[i + 1], g.rgb[i + 2]};
}

bool same(Color a, Color b) {return a.r == b.r && a.g == b.g && a.b == b.b;}
}  // namespace

TEST(PixelGrid, OneFrameFromText)
{
  const PixelGrid g = pixel_grid({{"#.", ".x"}}, {{'#', {255, 0, 0}}, {'x', {0, 0, 9}}});
  EXPECT_EQ(g.width, 2);
  EXPECT_EQ(g.height, 2);
  EXPECT_EQ(g.frames(), 1);
  EXPECT_TRUE(same(at(g, 0, 0, 0), {255, 0, 0}));
  EXPECT_TRUE(same(at(g, 0, 1, 0), {0, 0, 0}));  // '.' is not in the palette: off
  EXPECT_TRUE(same(at(g, 0, 1, 1), {0, 0, 9}));
}

TEST(PixelGrid, RaggedRowsAndFramesArePadded)
{
  const PixelGrid g = pixel_grid({{"###"}, {"#", "##"}}, {{'#', {1, 2, 3}}}, 0.25);
  EXPECT_EQ(g.width, 3);
  EXPECT_EQ(g.height, 2);
  EXPECT_EQ(g.frames(), 2);
  EXPECT_DOUBLE_EQ(g.frame_sec, 0.25);
  EXPECT_EQ(g.rgb.size(), 2u * 3 * 2 * 3);
  EXPECT_TRUE(same(at(g, 0, 2, 0), {1, 2, 3}));
  EXPECT_TRUE(same(at(g, 0, 0, 1), {0, 0, 0}));  // frame 0 has one row only
  EXPECT_TRUE(same(at(g, 1, 1, 1), {1, 2, 3}));
  EXPECT_TRUE(same(at(g, 1, 2, 1), {0, 0, 0}));
}

TEST(PixelGrid, EmptyIsNoFrames)
{
  EXPECT_EQ(pixel_grid({}, {}).frames(), 0);
  EXPECT_EQ(pixel_grid({{}}, {}).frames(), 0);
}

TEST(MatrixArt, KeypadWaitingFillsThePanel)
{
  const PixelGrid & g = fun_core::keypad_waiting();
  EXPECT_EQ(g.width, 32);
  EXPECT_EQ(g.height, 16);
  EXPECT_GT(g.frames(), 1);
  EXPECT_GT(g.frame_sec, 0.0);
  EXPECT_EQ(g.rgb.size(), static_cast<size_t>(g.frames()) * 32 * 16 * 3);
}
