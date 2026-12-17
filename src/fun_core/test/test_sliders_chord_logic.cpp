// Unit tests for the sliders_chord mix. Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <cmath>

#include "fun_core/sliders_chord_logic.hpp"

using namespace fun_core::chord;

TEST(ParseTransition, NamesAndDefault)
{
  EXPECT_EQ(parse_transition("gentle"), Transition::GENTLE);
  EXPECT_EQ(parse_transition("sharp"), Transition::SHARP);
  EXPECT_EQ(parse_transition("snap"), Transition::SNAP);
  EXPECT_EQ(parse_transition("bogus"), Transition::SHARP);
}

TEST(YesAmount, FullInRangeNoneOutsideZone)
{
  for (auto t : {Transition::GENTLE, Transition::SHARP, Transition::SNAP}) {
    EXPECT_DOUBLE_EQ(yes_amount(0.0, 0.05, 0.4, t), 1.0);
    EXPECT_DOUBLE_EQ(yes_amount(0.05, 0.05, 0.4, t), 1.0);
    EXPECT_DOUBLE_EQ(yes_amount(0.4, 0.05, 0.4, t), 0.0);
    EXPECT_DOUBLE_EQ(yes_amount(0.9, 0.05, 0.4, t), 0.0);
  }
}

TEST(YesAmount, GentleIsSmoothAndRisesTowardTheTarget)
{
  double last = 0.0;
  for (double d = 0.4; d >= 0.05; d -= 0.01) {
    const double y = yes_amount(d, 0.05, 0.4, Transition::GENTLE);
    EXPECT_GE(y, last - 1e-12);
    last = y;
  }
  EXPECT_NEAR(yes_amount(0.225, 0.05, 0.4, Transition::GENTLE), 0.5, 1e-9);  // halfway
}

TEST(YesAmount, SharpStaysUnderHalfUntilInRange)
{
  EXPECT_LE(yes_amount(0.0501, 0.05, 0.4, Transition::SHARP), 0.45);
  EXPECT_GT(yes_amount(0.0501, 0.05, 0.4, Transition::SHARP), 0.44);
  EXPECT_LT(yes_amount(0.2, 0.05, 0.4, Transition::SHARP), 0.2);
}

TEST(YesAmount, SnapIsNoUntilInRange)
{
  EXPECT_DOUBLE_EQ(yes_amount(0.051, 0.05, 0.4, Transition::SNAP), 0.0);
}

TEST(YesAmount, ZoneNarrowerThanToleranceDoesNotDivideByZero)
{
  const double y = yes_amount(0.055, 0.05, 0.02, Transition::GENTLE);
  EXPECT_TRUE(std::isfinite(y));
  EXPECT_GE(y, 0.0);
  EXPECT_LE(y, 1.0);
}

TEST(SliderTolerance, HighSliderWindowIsThirtyPercentWider)
{
  const double tol = 0.05;
  EXPECT_DOUBLE_EQ(slider_tolerance(0, tol, 1.3), tol);
  EXPECT_DOUBLE_EQ(slider_tolerance(1, tol, 1.3), tol);
  EXPECT_NEAR(slider_tolerance(HIGH_VOICE, tol, 1.3), 0.065, 1e-12);

  // 30% further out than the shared window (and a bit less): on target only for the high slider.
  for (double d : {0.06, tol * 1.3}) {
    for (int i = 0; i < 3; i++) {
      const double y = yes_amount(d, slider_tolerance(i, tol, 1.3), 0.4, Transition::SNAP);
      EXPECT_DOUBLE_EQ(y, i == HIGH_VOICE ? 1.0 : 0.0) << "slider " << i << ", distance " << d;
    }
  }
  // Just past the high window: not on target either.
  EXPECT_DOUBLE_EQ(
    yes_amount(0.066, slider_tolerance(HIGH_VOICE, tol, 1.3), 0.4, Transition::SNAP), 0.0);
}

TEST(Widen, OnlyAfterTheDelayAndNeverWhenOff)
{
  EXPECT_FALSE(should_widen(0.0, 30.0));
  EXPECT_FALSE(should_widen(29.99, 30.0));
  EXPECT_TRUE(should_widen(30.0, 30.0));
  EXPECT_TRUE(should_widen(95.0, 30.0));
  EXPECT_FALSE(should_widen(1000.0, 0.0));  // 0 = never
}

TEST(Widen, WindowsDoubleAfterTheDelayNotBefore)
{
  const double tol = 0.05;
  const double after = 30.0;
  for (double t : {0.0, 10.0, 29.9, 30.0, 45.0}) {
    const bool widened = should_widen(t, after);
    EXPECT_NEAR(window_tolerance(0, tol, 1.3, widened, 2.0), t < after ? 0.05 : 0.10, 1e-12);
    EXPECT_NEAR(window_tolerance(1, tol, 1.3, widened, 2.0), t < after ? 0.05 : 0.10, 1e-12);
    EXPECT_NEAR(
      window_tolerance(HIGH_VOICE, tol, 1.3, widened, 2.0), t < after ? 0.065 : 0.13, 1e-12);
  }
  // A slider 0.08 off: no "yes" before, full "yes" (on target) after, with the same fade zone.
  for (int i = 0; i < 3; i++) {
    EXPECT_DOUBLE_EQ(
      yes_amount(0.08, window_tolerance(i, tol, 1.3, false, 2.0), 0.4, Transition::SNAP), 0.0);
    EXPECT_DOUBLE_EQ(
      yes_amount(0.08, window_tolerance(i, tol, 1.3, true, 2.0), 0.4, Transition::SNAP), 1.0);
  }
  // Past the doubled high window: still off target.
  EXPECT_LT(
    yes_amount(0.14, window_tolerance(HIGH_VOICE, tol, 1.3, true, 2.0), 0.4, Transition::SHARP),
    1.0);
}

TEST(Widen, ZoneInsideTheWidenedWindowStillFades)
{
  // A widened window wider than yes_zone: yes_amount keeps the zone just past the window.
  const double tol = window_tolerance(HIGH_VOICE, 0.2, 1.3, true, 2.0);  // 0.52 > 0.4
  EXPECT_DOUBLE_EQ(yes_amount(tol, tol, 0.4, Transition::GENTLE), 1.0);
  EXPECT_DOUBLE_EQ(yes_amount(tol + 0.02, tol, 0.4, Transition::GENTLE), 0.0);
  const double y = yes_amount(tol + 0.005, tol, 0.4, Transition::GENTLE);
  EXPECT_TRUE(std::isfinite(y));
  EXPECT_GT(y, 0.0);
  EXPECT_LT(y, 1.0);
}

TEST(FocusLevel, MovingSliderLeadsOthersDropBack)
{
  EXPECT_DOUBLE_EQ(focus_level(false, false, 0.1), LEVEL_ALL);
  EXPECT_DOUBLE_EQ(focus_level(true, true, 0.1), LEVEL_FOCUS);
  EXPECT_NEAR(focus_level(true, false, 0.1), LEVEL_FOCUS * 0.1, 1e-12);
  EXPECT_DOUBLE_EQ(focus_level(true, false, 0.0), 0.0);
}

TEST(VoiceGains, EqualPower)
{
  const auto no = voice_gains(0.0, 0.8);
  EXPECT_NEAR(no.no, 0.8, 1e-12);
  EXPECT_NEAR(no.yes, 0.0, 1e-12);
  const auto yes = voice_gains(1.0, 0.8);
  EXPECT_NEAR(yes.no, 0.0, 1e-12);
  EXPECT_NEAR(yes.yes, 0.8, 1e-12);
  const auto mid = voice_gains(0.5, 1.0);
  EXPECT_NEAR(mid.no * mid.no + mid.yes * mid.yes, 1.0, 1e-12);
}

TEST(Approach, FirstOrderLag)
{
  EXPECT_NEAR(approach(0.0, 1.0, 0.07, 0.07), 1.0 - std::exp(-1.0), 1e-12);
  EXPECT_DOUBLE_EQ(approach(0.3, 1.0, 0.0, 0.07), 0.3);   // no time passed
  EXPECT_DOUBLE_EQ(approach(0.3, 1.0, 0.02, 0.0), 1.0);   // no smoothing
  double v = 0.0;
  for (int i = 0; i < 100; i++) {
    v = approach(v, 1.0, 0.02, 0.25);
  }
  EXPECT_NEAR(v, 1.0, 1e-3);  // 2 s = 8 time constants
}

TEST(MpvVolume, CubeRootOfGain)
{
  EXPECT_DOUBLE_EQ(mpv_volume(0.0), 0.0);
  EXPECT_DOUBLE_EQ(mpv_volume(1.0), 1.0);
  EXPECT_NEAR(std::pow(mpv_volume(0.095), 3), 0.095, 1e-12);
  EXPECT_DOUBLE_EQ(mpv_volume(2.0), 1.0);
}
