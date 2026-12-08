#pragma once
// DEMO COPY of SlidersScene (sliders_scene.hpp), registered as "slider_demo".
// Same game, but it stops once every slider is on target:
//   1. Voice line + video: "You know you haven't really been all that helpful..."
//   2. Each of the 3 sliders gets a random target, somewhat far from where it is now.
//   3. As soon as a slider moves, a droning "noooo" fades in and crossfades into "yeeessss"
//      as the sliders get closer to their targets.
//   4. All 3 sliders on target: stop the countdown, ding, "Self Destruct Sequence Cancelled",
//      LED matrix shows "STATUS GOOD" in green. No "I think I figured out how to disab- oh..."
//      line: the next scene is "loop".
// Uses the same SlidersConfig (the sliders.* parameters) as the real scene.

#include <vector>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/scenes/sliders_scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

class SliderDemoScene : public Scene
{
public:
  SliderDemoScene(Machine & machine, const SlidersConfig & config);

  void enter() override;
  void tick() override;
  void on_slider(int id, int value) override;

private:
  enum class State { INTRO_LINE, WAIT_POSITIONS, PLAYING, FINISHED };

  void start_game();       // after the intro line
  void update_drones();    // set the noooo / yeesss volumes
  bool all_on_target() const;
  void finish();           // the ending: ding, cancelled line, matrix text, then stop

  SlidersConfig cfg_;
  Steps steps_;
  State state_ = State::INTRO_LINE;
  std::vector<int> start_;      // position when the targets were chosen
  std::vector<int> target_;
  bool moved_ = false;          // has any slider moved since the targets were chosen?
  double fade_start_ = 0.0;
  double on_target_since_ = -1.0;  // < 0 = not all on target right now
  double last_volume_time_ = -1.0;
  float sent_no_ = -1.0f;       // last volumes sent, to send only real changes
  float sent_yes_ = -1.0f;
};

}  // namespace fun_core
