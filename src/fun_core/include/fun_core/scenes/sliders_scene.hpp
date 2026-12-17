#pragma once
// FROM THE SCRIPT
//   1. Voice line + video: "You know you haven't really been all that helpful..." (character walks off).
//   2. Each of the 3 sliders gets a random target, somewhat far from where it is now.
//      Pointer: pointer_delay_sec later the screen says "Sliders", until step 4.
//   3. As soon as the targets are picked, a droning "noooo" fades in. As the sliders get closer to
//      their targets, it crossfades into a droning "yeeessss".
//   4. All 3 sliders on target (plus or minus a margin): stop the countdown, ding,
//      "Self Destruct Sequence Cancelled", LED matrix shows "STATUS GOOD" in green.
//   5. Character comes back: "I think I figured out how to disab- oh..." Then the LED matrix shows
//      "STATUS :(" in blue, a sad idle animation loops, and the next scene is "reconciliation".
//
// With short_ending (the "slider_demo" scene) step 5 is skipped: after "Self Destruct Sequence
// Cancelled" the show goes straight to next_scene.

#include <string>
#include <vector>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct SlidersConfig
{
  int min_target_distance = 350;  // a target is at least this far from the slider's start (0..1023)
  int edge_margin = 80;           // targets stay this far from both ends
  int target_margin = 258;        // "on target" = within this much of the target: 258 each way is a zone 50% of the travel (0..1023) wide
  double hold_sec = 0.5;          // all sliders must stay on target this long
  double fade_in_sec = 1.5;       // how long the drone takes to fade in once the targets are picked
  // "Sliders" on the screen this long after the targets are picked, until solved (< 0 = never)
  double pointer_delay_sec = 5.0;
  bool short_ending = false;      // stop after "Self Destruct Sequence Cancelled" (no return line)
  std::string next_scene = "reconciliation";
};

class SlidersScene : public Scene
{
public:
  SlidersScene(Machine & machine, const SlidersConfig & config);

  void enter() override;
  void tick() override;
  void on_slider(int id, int value) override;

private:
  enum class State { INTRO_LINE, WAIT_POSITIONS, PLAYING, FINISHED };

  void start_game();       // after the intro line
  void update_drones();    // set the noooo / yeesss volumes
  bool all_on_target() const;
  void finish();           // the ending: ding, lines, matrix text, next scene

  SlidersConfig cfg_;
  Steps steps_;
  State state_ = State::INTRO_LINE;
  std::vector<int> start_;      // position when the targets were chosen
  std::vector<int> target_;
  double fade_start_ = 0.0;
  double on_target_since_ = -1.0;  // < 0 = not all on target right now
  double last_volume_time_ = -1.0;
  float sent_no_ = -1.0f;       // last volumes sent, to send only real changes
  float sent_yes_ = -1.0f;
  int pointer_timer_ = 0;       // shows the "Sliders" pointer (0 = none)
};

}  // namespace fun_core
