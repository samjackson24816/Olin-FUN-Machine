#pragma once
// FROM THE SCRIPT (A Big Problem)
//   1. "Now I don't mean to alarm you but the button may have started a self destruct sequence".
//   2. "Uh let me try fixing it", and the timer is halved.
//   3. "AH! Uhh try pulling that small lever on the left!"
//   4. While the person hesitates, a looping idle animation plays, and now and then one of the
//      idle lines ("ahem! Timer, lever!", "You ever use a Bop It?").
//   5. As soon as the lever starts to move (its hall sensor loses the magnet), the electromagnet
//      lets go, so the lever falls off. After a short delay: the next scene, "aughhh".

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct BigProblemConfig
{
  double line_gap_sec = 0.5;       // pause between the lines
  double nudge_min_sec = 2.5;      // an idle line comes this long after the last line ended...
  double nudge_max_sec = 3.5;      // ...or up to this long
  double release_delay_sec = 0.3;  // lever pulled -> the next scene starts this much later
  std::string next_scene = "aughhh";
};

class BigProblemScene : public Scene
{
public:
  BigProblemScene(Machine & machine, const BigProblemConfig & config);

  void enter() override;
  void on_hall(int id, bool sees_magnet) override;

private:
  void start_idle();      // the looping animation, then an idle line after a pause
  void schedule_nudge();
  void play_nudge();

  BigProblemConfig cfg_;
  Steps steps_;
  bool seated_ = false;    // the lever was seen in place (only then can it be pulled)
  bool pulled_ = false;    // the lever came off: the scene is ending
  int nudge_timer_ = -1;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
