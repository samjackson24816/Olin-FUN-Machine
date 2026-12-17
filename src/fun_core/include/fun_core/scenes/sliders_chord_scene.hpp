#pragma once
// Sliders, chord version. Same story as SlidersScene (intro line, three hidden targets,
// "Self Destruct Sequence Cancelled"), but each slider has its own voice:
//   slider 1 = low, slider 2 = mid, slider 3 = high, each a looping "nooo" and "yeees".
// All six loops start together and keep running in sync; only their volumes change.
//
//   - A voice is silent until its slider is first moved, then stays in (join_on_touch).
//   - Each voice crossfades "nooo" -> "yeees" on its own slider's distance to its target
//     (see chord::yes_amount and `transition`).
//   - The slider being moved is loud; the two others drop to `focus_others` of that.
//     With no slider moving, all three are equally loud.
//   - All three on target: once no slider has moved for `chorus_delay_sec`, all three sing
//     "yeees" together for `chorus_sec`, then the ending plays (ding, lines, next scene).
//     Moving a slider during the chorus stops it; it comes back after the delay if still solved.
//     Both default to 0: the ending plays the moment all three land on target.
//   - Pointer: `pointer_delay_sec` after the sliders go live (the intro line has asked the
//     visitor to play with them), the screen says "Sliders" until they are solved.
//   - Easy mode: `widen_after_sec` after the sliders go live (not the scene's start: the intro
//     line comes first), every target window gets `widen_scale` times as wide.

#include <string>
#include <vector>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/sliders_chord_logic.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct SlidersChordConfig
{
  int min_target_distance = 350;  // a target is at least this far from the slider's start (0..1023)
  int edge_margin = 80;           // targets stay this far from both ends
  double tolerance = 0.05;        // full "yes" within this much of the target (fraction of travel)
  double high_tolerance_scale = 1.3;  // the high slider's (3rd) window is this much wider
  double widen_after_sec = 30.0;  // after this long playing, the windows widen (0 = never)
  double widen_scale = 2.0;       // ... to this many times as wide (same centre)
  double yes_zone = 0.40;         // "yes" starts fading in this far from the target
  std::string transition = "sharp";  // gentle, sharp or snap (see chord::Transition)
  double focus_others = 0.10;     // the sliders not being moved, relative to the one that is
  double active_sec = 0.7;        // a slider counts as "being moved" this long after it moves
  bool join_on_touch = true;      // each voice starts silent until its slider is first moved
  double chorus_delay_sec = 0.0;  // all on target and untouched this long -> the chorus (0 = at once)
  double chorus_sec = 0.0;        // how long the chorus sings before the ending (0 = no chorus)
  double volume = 1.0;            // overall level of the six loops (0..1)
  // "Sliders" on the screen this long after the sliders go live, until solved (< 0 = never)
  double pointer_delay_sec = 5.0;
  bool short_ending = false;      // stop after "Self Destruct Sequence Cancelled" (no return line)
  std::string next_scene = "reconciliation";
};

class SlidersChordScene : public Scene
{
public:
  SlidersChordScene(Machine & machine, const SlidersChordConfig & config);

  void enter() override;
  void exit() override;
  void tick() override;
  void on_slider(int id, int value) override;

private:
  enum class State { INTRO_LINE, WAIT_POSITIONS, PLAYING, FINISHED, DONE };  // DONE = faded out

  void start_game();           // after the intro line
  void update_voices(double now);
  void send_volumes(double now, bool force);
  void finish();               // the ending: ding, lines, matrix text, next scene
  void stop_loops();

  SlidersChordConfig cfg_;
  chord::Transition transition_;
  Steps steps_;
  State state_ = State::INTRO_LINE;
  std::vector<int> target_;
  std::vector<int> seen_;           // last position seen per slider, to tell a move from a repeat
  std::vector<double> touched_at_;  // < 0 = not touched yet
  std::vector<double> active_until_;
  double last_move_ = -1.0;
  double solved_since_ = -1.0;  // < 0 = not all on target right now
  double chorus_since_ = -1.0;  // < 0 = no chorus right now
  double last_tick_ = -1.0;
  double last_send_ = -1.0;
  int pointer_timer_ = 0;       // shows the "Sliders" pointer (0 = none)
  bool widened_ = false;        // the target windows are widen_scale times as wide
  bool loops_on_ = false;
  std::vector<double> no_;      // smoothed gains per voice
  std::vector<double> yes_;
  std::vector<float> sent_no_;  // last mpv volumes sent, to send only real changes
  std::vector<float> sent_yes_;
};

}  // namespace fun_core
