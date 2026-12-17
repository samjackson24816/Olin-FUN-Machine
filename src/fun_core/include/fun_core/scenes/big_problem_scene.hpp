#pragma once
// FROM THE SCRIPT (A Big Problem)
//   1. "Now I don't mean to alarm you but the button may have started a self destruct sequence".
//   2. "Uh let me try fixing it". Then, while an idle "fixing" animation plays over a fast
//      clock ticking, the timer speeds up and drops to 5:00 in about 2.5 seconds.
//   3. "AH! Uhh try pulling that small lever on the left!"
//   4. While the person hesitates, a looping idle animation plays, and now and then one of the
//      idle lines ("ahem! Timer, lever!", "You ever use a Bop It?").
//   5. When the lever starts to move (its hall sensor loses the magnet), the electromagnet lets
//      go magnet_off_delay_sec later, so the lever falls off. After a short delay: the next
//      scene, "aughhh".
//
// The lever counts as coming off any time from the start of the scene (during the lines, the
// timer drop or the idle), and also if the sensor already reads it away when the scene starts.
// Each of these takes step 5. At that moment the arm-fall sound plays once (a sound effect), and
// electric sparks start looping (Machine::lever_off_loop) until the lever is back in place,
// which is usually in "aughhh". If the lever goes back during the wait for the magnet, the
// sparks stop, and both sounds start again when the magnet lets go and it falls.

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
  double magnet_off_delay_sec = 2.5;  // lever pulled -> the magnet lets go this much later
  double release_delay_sec = 0.3;  // magnet off -> the next scene starts this much later
  double drop_sec = 2.5;           // how long the timer takes to drop...
  double drop_to_sec = 300.0;      // ...to this (5:00). Already at or below it: no drop
  double drop_frame_sec = 0.05;    // the matrix is updated this often during the drop
  std::string next_scene = "aughhh";
};

class BigProblemScene : public Scene
{
public:
  BigProblemScene(Machine & machine, const BigProblemConfig & config);

  void enter() override;
  void on_hall(int id, bool sees_magnet) override;
  void exit() override;

private:
  Steps::Step drop_timer();  // the timer drops to drop_to_sec (fixing clip, ticking)
  void drop_frame();
  void stop_drop();           // timer and ticking off
  void start_idle();      // the looping animation, then an idle line after a pause
  void schedule_nudge();
  void play_nudge();
  void lever_off(const char * why);  // step 5: fall sound, sparks, magnet off later, next scene

  BigProblemConfig cfg_;
  Steps steps_;
  bool pulled_ = false;    // the lever came off (or is being pulled): the scene is ending
  int nudge_timer_ = -1;
  int drop_timer_ = -1;
  bool ticking_ = false;      // the fast ticking loop is on
  double drop_start_ = 0.0;   // when the drop started (Machine::now())
  double drop_from_ = 0.0;    // time left on the countdown when it started
  Steps::Next drop_done_;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
