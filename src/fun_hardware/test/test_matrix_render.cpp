// Unit tests for the LED matrix drawing. Run: colcon test --packages-select fun_hardware

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "fun_hardware/matrix_render.hpp"

using fun_hardware::countdown_text;
using fun_hardware::fit_text;
using fun_hardware::Font;
using fun_hardware::Frame;
using fun_hardware::render_bars;
using fun_hardware::render_block;
using fun_hardware::render_tail;
using fun_hardware::text_tail;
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

TEST(Font, BothFontsHaveTheSameCharacters)
{
  EXPECT_EQ(fun_hardware::font_characters(Font::LARGE), fun_hardware::font_characters(Font::SMALL));
}

TEST(Font, EveryGlyphRowHasTheSameWidth)
{
  // A ragged glyph would draw garbage, so check every row is as wide as the first.
  for (Font font : {Font::LARGE, Font::SMALL}) {
    for (char c : fun_hardware::font_characters(font)) {
      Frame f(16, 8);
      fun_hardware::draw_text(f, std::string(1, c), 0, 0, 1, kRed, font);
      for (int y = fun_hardware::font_height(font); y < 8; y++) {
        for (int x = 0; x < 16; x++) {
          EXPECT_EQ(f.get(x, y), Rgb{}) << "'" << c << "' draws below its font height";
        }
      }
      for (int x = text_width(std::string(1, c), font); x < 16; x++) {
        for (int y = 0; y < 8; y++) {
          EXPECT_EQ(f.get(x, y), Rgb{}) << "'" << c << "' draws past its width";
        }
      }
    }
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
  EXPECT_EQ(countdown_text(-0.5), "0:00");  // first second past zero
  EXPECT_EQ(countdown_text(-1), "-0:01");
  EXPECT_EQ(countdown_text(-3), "-0:03");
  EXPECT_EQ(countdown_text(-75), "-1:15");
}

TEST(Countdown, FitsOnThePanelWithoutScrolling)
{
  EXPECT_LE(text_width(countdown_text(600)), 32);
  EXPECT_LE(text_width(countdown_text(99 * 60 + 59)), 32);
  EXPECT_LE(text_width(countdown_text(-(99 * 60 + 59))), 32);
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

TEST(Fit, ShortTextIsBigOnOneLine)
{
  const auto b = fit_text("OK", 32, 16);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->font, Font::LARGE);
  EXPECT_EQ(b->scale_y, 2);
  EXPECT_EQ(b->lines, (std::vector<std::string>{"OK"}));

  // Looks the same as the scrolling layout when it fits.
  Frame fitted(32, 16), scrolled(32, 16);
  render_block(fitted, *b, kRed);
  render_text(scrolled, "OK", kRed, 0, 20);
  EXPECT_EQ(fitted, scrolled);
}

TEST(Fit, LongTextWrapsAndShrinks)
{
  const auto b = fit_text("FAVORITE NUMBER?", 32, 16);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->lines, (std::vector<std::string>{"FAVORITE", "NUMBER?"}));
  for (const auto & line : b->lines) {
    EXPECT_LE(text_width(line, b->font), 32) << line;
  }
}

TEST(Fit, PrefersTheBiggestFontThatFits)
{
  // "HELLO" and "WORLD" are each 29 px in the large font: two large lines, unstretched.
  const auto b = fit_text("HELLO WORLD", 32, 16);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->font, Font::LARGE);
  EXPECT_EQ(b->scale_y, 1);
  EXPECT_EQ(b->lines.size(), 2u);
}

TEST(Fit, LineBreakStartsANewLine)
{
  const auto b = fit_text("A\nB", 32, 16);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->lines, (std::vector<std::string>{"A", "B"}));
}

TEST(Fit, BreaksAWordTooLongForALine)
{
  const auto b = fit_text("ABCDEFGHIJKL", 32, 16);  // 12 letters: too wide for any one line
  ASSERT_TRUE(b);
  EXPECT_EQ(b->font, Font::SMALL);
  EXPECT_EQ(b->lines.size(), 2u);
  EXPECT_EQ(b->lines[0] + b->lines[1], "ABCDEFGHIJKL");
}

TEST(Fit, TextTooLongForThePanelDoesNotFit)
{
  EXPECT_FALSE(fit_text("THIS SENTENCE IS FAR TOO LONG FOR THE PANEL", 32, 16));
}

TEST(Fit, DrawsInsideThePanel)
{
  const auto b = fit_text("STATUS GOOD", 32, 16);
  ASSERT_TRUE(b);
  Frame f(32, 16);
  render_block(f, *b, kRed);
  EXPECT_GT(lit_pixels(f), 0);
  // Nothing was cut off: drawing on a bigger frame lights the same number of pixels.
  Frame big(64, 32);
  render_block(big, *b, kRed);
  EXPECT_EQ(lit_pixels(f), lit_pixels(big));
}

TEST(Tail, ShortTextIsUnchanged)
{
  EXPECT_EQ(text_tail("123", 32), "123");
  Frame tail(32, 16), scrolled(32, 16);
  render_tail(tail, "123", kRed);
  render_text(scrolled, "123", kRed, 0, 20);
  EXPECT_EQ(tail, scrolled);
}

TEST(Tail, LongTextKeepsItsEndAndNeverScrolls)
{
  // Digits are 5 px + 1 spacing: 5 of them (29 px) fit in 32.
  EXPECT_EQ(text_tail("1234567", 32), "34567");
  EXPECT_EQ(text_tail("12345678", 32), "45678");

  // Typing one more digit moves the digits one place (6 px) to the left: "4567" was drawn
  // from x = 7 and is now drawn from x = 1, and the new "8" takes the last place.
  Frame before(32, 16), after(32, 16);
  render_tail(before, "1234567", kRed);
  render_tail(after, "12345678", kRed);
  for (int y = 0; y < 16; y++) {
    for (int x = 0; x < 1 + 4 * 6; x++) {
      EXPECT_EQ(after.get(x, y), before.get(x + 6, y)) << x << "," << y;
    }
  }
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

TEST(RenderBars, LeftRightBothNone)
{
  Frame f(32, 16);
  render_bars(f, true, false, kRed);
  EXPECT_EQ(lit_pixels(f), fun_hardware::BAR_WIDTH * 16);
  EXPECT_EQ(f.get(0, 0), kRed);
  EXPECT_EQ(f.get(fun_hardware::BAR_WIDTH - 1, 15), kRed);
  EXPECT_EQ(f.get(fun_hardware::BAR_WIDTH, 0), Rgb{});
  EXPECT_EQ(f.get(31, 0), Rgb{});

  render_bars(f, false, true, kRed);
  EXPECT_EQ(lit_pixels(f), fun_hardware::BAR_WIDTH * 16);
  EXPECT_EQ(f.get(31, 15), kRed);
  EXPECT_EQ(f.get(32 - fun_hardware::BAR_WIDTH, 0), kRed);
  EXPECT_EQ(f.get(0, 0), Rgb{});

  render_bars(f, true, true, kRed);
  EXPECT_EQ(lit_pixels(f), 2 * fun_hardware::BAR_WIDTH * 16);

  render_bars(f, false, false, kRed);
  EXPECT_EQ(lit_pixels(f), 0);
}

TEST(RenderPixels, FrameCount)
{
  using fun_hardware::pixel_frame_count;
  EXPECT_EQ(pixel_frame_count(2 * 3 * 3, 2, 3), 1);
  EXPECT_EQ(pixel_frame_count(4 * 2 * 3 * 3, 2, 3), 4);
  EXPECT_EQ(pixel_frame_count(2 * 3 * 3 + 1, 2, 3), 0);  // not a whole frame
  EXPECT_EQ(pixel_frame_count(0, 2, 3), 0);
  EXPECT_EQ(pixel_frame_count(18, 0, 3), 0);
}

TEST(RenderPixels, FrameAtLoops)
{
  using fun_hardware::pixel_frame_at;
  EXPECT_EQ(pixel_frame_at(0.0, 0.1, 4), 0);
  EXPECT_EQ(pixel_frame_at(0.15, 0.1, 4), 1);
  EXPECT_EQ(pixel_frame_at(0.35, 0.1, 4), 3);
  EXPECT_EQ(pixel_frame_at(0.45, 0.1, 4), 0);  // back to the first
  EXPECT_EQ(pixel_frame_at(5.0, 0.0, 4), 0);   // no frame time: the first frame stays
  EXPECT_EQ(pixel_frame_at(5.0, 0.1, 1), 0);
}

TEST(RenderPixels, CentredAndPerFrame)
{
  // Two 2x1 frames: frame 0 = red, green; frame 1 = blue, off.
  const std::vector<uint8_t> rgb = {255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0};
  Frame f(6, 3);
  fun_hardware::render_pixels(f, rgb, 2, 1, 0);
  EXPECT_EQ(lit_pixels(f), 2);
  EXPECT_EQ(f.get(2, 1), kRed);  // centred: x (6-2)/2 = 2, y (3-1)/2 = 1
  EXPECT_EQ(f.get(3, 1), (Rgb{0, 255, 0}));

  fun_hardware::render_pixels(f, rgb, 2, 1, 1);
  EXPECT_EQ(lit_pixels(f), 1);
  EXPECT_EQ(f.get(2, 1), (Rgb{0, 0, 255}));

  fun_hardware::render_pixels(f, rgb, 2, 1, 2);  // no such frame: blank
  EXPECT_EQ(lit_pixels(f), 0);
}

TEST(RenderPixels, BiggerThanThePanelIsCut)
{
  std::vector<uint8_t> rgb(4 * 4 * 3, 255);
  Frame f(2, 2);
  fun_hardware::render_pixels(f, rgb, 4, 4, 0);
  EXPECT_EQ(lit_pixels(f), 4);
}
