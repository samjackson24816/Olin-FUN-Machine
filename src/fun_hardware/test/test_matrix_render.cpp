// Unit tests for the LED matrix drawing. Run: colcon test --packages-select fun_hardware

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "fun_hardware/matrix_render.hpp"

using fun_hardware::countdown_text;
using fun_hardware::Frame;
using fun_hardware::render_text;
using fun_hardware::Rgb;
using fun_hardware::text_width;
using fun_hardware::text_x;

namespace
{

const Rgb kRed{255, 0, 0};

int lit_pixels(const Frame & f)
{
  int n = 0;
  for (int y = 0; y < f.height(); y++) {
    for (int x = 0; x < f.width(); x++) {
      n += f.get(x, y) == Rgb{} ? 0 : 1;
    }
  }
  return n;
}

}  // namespace

TEST(Font, EveryCharacterHasAWidth)
{
  for (char c : fun_hardware::font_characters()) {
    EXPECT_GT(text_width(std::string(1, c)), 0) << "character '" << c << "'";
  }
}

TEST(Font, LowercaseLooksLikeUppercase)
{
  Frame upper(32, 16), lower(32, 16);
  render_text(upper, "OK", kRed, 0, 20);
  render_text(lower, "ok", kRed, 0, 20);
  EXPECT_EQ(upper, lower);
}

TEST(Font, UnknownCharacterIsAQuestionMark)
{
  Frame unknown(32, 16), question(32, 16);
  render_text(unknown, "~", kRed, 0, 20);
  render_text(question, "?", kRed, 0, 20);
  EXPECT_EQ(unknown, question);
}

TEST(TextWidth, AddsGlyphsAndSpacing)
{
  EXPECT_EQ(text_width(""), 0);
  EXPECT_EQ(text_width("A"), 5);
  EXPECT_EQ(text_width("AB"), 11);     // 5 + 1 + 5
  EXPECT_EQ(text_width("10:00"), 25);  // 5+1+5+1+1+1+5+1+5
}

TEST(Countdown, Format)
{
  EXPECT_EQ(countdown_text(600), "10:00");
  EXPECT_EQ(countdown_text(300), "5:00");
  EXPECT_EQ(countdown_text(299.2), "5:00");  // partial seconds round up
  EXPECT_EQ(countdown_text(299.0), "4:59");
  EXPECT_EQ(countdown_text(7), "0:07");
  EXPECT_EQ(countdown_text(0), "0:00");
  EXPECT_EQ(countdown_text(-3), "0:00");
}

TEST(Countdown, FitsOnThePanelWithoutScrolling)
{
  EXPECT_LE(text_width(countdown_text(600)), 32);
  EXPECT_LE(text_width(countdown_text(99 * 60 + 59)), 32);
}

TEST(Layout, ShortTextIsCentredAndStill)
{
  // "OK" is 11 px wide: (32 - 11) / 2 = 10, whatever the time.
  EXPECT_EQ(text_x(11, 32, 0.0, 20), 10);
  EXPECT_EQ(text_x(11, 32, 5.0, 20), 10);
}

TEST(Layout, LongTextScrollsInFromTheRightAndRepeats)
{
  const int w = text_width("REJECTED");
  ASSERT_GT(w, 32);
  EXPECT_EQ(text_x(w, 32, 0.0, 10), 32);   // starts just off the right edge
  EXPECT_EQ(text_x(w, 32, 1.0, 10), 22);   // 10 px later
  // After w + 32 pixels it has left on the left and starts again on the right.
  const double cycle_sec = (w + 32) / 10.0;
  EXPECT_EQ(text_x(w, 32, cycle_sec, 10), 32);
}

TEST(Render, TextUsesTheGivenColourAndTheMiddleRows)
{
  Frame f(32, 16);
  render_text(f, "8", Rgb{0, 0, 255}, 0, 20);
  EXPECT_GT(lit_pixels(f), 0);
  for (int y = 0; y < 16; y++) {
    for (int x = 0; x < 32; x++) {
      const Rgb px = f.get(x, y);
      if (!(px == Rgb{})) {
        EXPECT_EQ(px, (Rgb{0, 0, 255}));
        EXPECT_GE(y, 1);    // 7 rows drawn twice as tall = 14, centred in 16
        EXPECT_LE(y, 14);
      }
    }
  }
}

TEST(Render, EmptyTextIsBlank)
{
  Frame f(32, 16);
  render_text(f, "", kRed, 0, 20);
  EXPECT_EQ(lit_pixels(f), 0);
}

TEST(Frame, IgnoresPixelsOutside)
{
  Frame f(4, 2);
  f.set(-1, 0, kRed);
  f.set(4, 0, kRed);
  f.set(0, 2, kRed);
  EXPECT_EQ(lit_pixels(f), 0);
  f.set(3, 1, kRed);
  EXPECT_EQ(f.get(3, 1), kRed);
}
