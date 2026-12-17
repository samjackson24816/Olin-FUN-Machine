#pragma once
// Pure functions for the sliders_chord scene. No ROS here, so they can be unit tested
// (see test/test_sliders_chord_logic.cpp).
//
// The mix follows the "Slider scene test" bench, method "Three voices, focus":
//   - slider 1 sings low, slider 2 mid, slider 3 high;
//   - each voice crossfades "nooo" -> "yeees" on its own slider's distance to its target;
//   - the slider being moved is loud, the other two drop back;
//   - once all three are on target and left alone, all three sing "yes" together.

#include <algorithm>
#include <cmath>
#include <string>

namespace fun_core::chord
{

// How "no" turns into "yes" as a slider gets close.
//   GENTLE: smooth all the way.
//   SHARP:  mostly "no" until close, then a jump to full "yes" (at most 45% "yes" outside range).
//   SNAP:   "no" until in range, then straight to "yes".
enum class Transition { GENTLE, SHARP, SNAP };

// "gentle" / "sharp" / "snap"; anything else is SHARP.
inline Transition parse_transition(const std::string & name)
{
  if (name == "gentle") {
    return Transition::GENTLE;
  }
  if (name == "snap") {
    return Transition::SNAP;
  }
  return Transition::SHARP;
}

// How much "yes" (0..1) a voice sings at `distance` from its target.
// distance, tolerance and zone are fractions of the slider's full travel (0..1).
//   distance <= tolerance: 1 (on target)
//   distance >= zone:      0
inline double yes_amount(double distance, double tolerance, double zone, Transition transition)
{
  zone = std::max(zone, tolerance + 0.01);
  if (distance <= tolerance) {
    return 1.0;
  }
  if (transition == Transition::SNAP || distance >= zone) {
    return 0.0;
  }
  const double u = 1.0 - (distance - tolerance) / (zone - tolerance);
  const double smooth = u * u * (3.0 - 2.0 * u);  // smoothstep
  // Sharp tops out at 45% "yes" just outside the range, so landing in range is a clear jump.
  return transition == Transition::SHARP ? 0.45 * smooth * smooth : smooth;
}

const int HIGH_VOICE = 2;  // slider 3 (index 2) sings the high voice

// The on-target tolerance for one slider: the high voice's window is `high_scale` times as
// wide (same centre), the others use `tolerance` as is.
inline double slider_tolerance(int slider, double tolerance, double high_scale)
{
  return slider == HIGH_VOICE ? tolerance * high_scale : tolerance;
}

// The easy mode: `widen_after_sec` after the sliders go live, every window gets `widen_scale`
// times as wide (same centre). 0 (or less) = never.
inline bool should_widen(double elapsed_sec, double widen_after_sec)
{
  return widen_after_sec > 0.0 && elapsed_sec >= widen_after_sec;
}

// One slider's on-target tolerance, widened or not.
inline double window_tolerance(
  int slider, double tolerance, double high_scale, bool widened, double widen_scale)
{
  const double base = slider_tolerance(slider, tolerance, high_scale);
  return widened ? base * widen_scale : base;
}

const double LEVEL_ALL = 0.62;     // each voice when no slider is moving (and in the chorus)
const double LEVEL_FOCUS = 0.95;   // the voice of a slider being moved

// Loudness of one voice. any_active = some slider is being moved; others = the level of the
// voices whose sliders are not moving, relative to a moving one (0 = silent).
inline double focus_level(bool any_active, bool this_active, double others)
{
  if (!any_active) {
    return LEVEL_ALL;
  }
  return this_active ? LEVEL_FOCUS : LEVEL_FOCUS * std::clamp(others, 0.0, 1.0);
}

struct Gains
{
  double no;
  double yes;
};

// Equal-power split of one voice's level between its "no" and "yes" loops.
inline Gains voice_gains(double yes, double level)
{
  const double p = std::clamp(yes, 0.0, 1.0) * M_PI / 2;
  return {std::cos(p) * level, std::sin(p) * level};
}

// Move `current` toward `target` like a first-order lag with time constant `tau` seconds.
inline double approach(double current, double target, double dt, double tau)
{
  if (tau <= 0.0 || dt <= 0.0) {
    return tau <= 0.0 ? target : current;
  }
  return current + (target - current) * (1.0 - std::exp(-dt / tau));
}

// mpv's volume is cubic (gain = (volume/100)^3), so to get a linear gain, send its cube root.
inline double mpv_volume(double gain)
{
  return std::cbrt(std::clamp(gain, 0.0, 1.0));
}

}  // namespace fun_core::chord
