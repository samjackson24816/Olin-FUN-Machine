#pragma once
// FROM THE SCRIPT (A Big Problem)
//   1. "Now I don't mean to alarm you but the button may have started a self destruct sequence".
//   2. "Uh let me try fixing it". Then, while an idle "fixing" animation plays over a fast
//      clock ticking, the timer speeds up and drops to 5:00 in about 2.5 seconds.
//   3. "AH! Uhh try pulling that small lever on the left!"
//   4. While the person hesitates, a looping idle animation plays, and now and then one of the
//      idle lines ("ahem! Timer, lever!", "You ever use a Bop It?").
//   5. Only once he has said "try pulling that small lever" does the lever count. The magnet
//      runs at FULL from the start of the scene, so a pull cannot take it off.
//   6. The lever is no longer detected (its hall sensor loses it; already gone counts too):
//      magnet_off_delay_sec (2 s) for the person to let go, then the magnet is cut (OFF), the
//      lever falls, and the fall-off sound (sfx_arm_fall) plays. After release_delay_sec: the
//      next scene, "aughhh".
//   7. Machine::lever_off carries the rest on into "aughhh": once the fall-off sound is over
//      (arm_fall_sec), the electric sparks loop; reattach_watch_after_sec (1.5 s) later it starts
//      looking for the lever to be put back. Put back: sparks off, magnet FULL for the rest of
//      that scene, the reattached sound (sfx_lever_reattached, no file yet), and that scene's
//      on_lever_back().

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
  double magnet_off_delay_sec = 2.0;  // lever not detected -> the magnet is cut this much later
  double arm_fall_sec = 1.41;      // how long sfx_arm_fall plays (arm_fall.wav is 1.41 s): the
                                   // sparks start this long after the cut
  double reattach_watch_after_sec = 1.5;  // sparks start -> look for the lever this much later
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
  void lever_gone(const char * why);  // step 6

  BigProblemConfig cfg_;
  Steps steps_;
  bool watching_ = false;  // he has said to pull the lever: the lever counts
  bool pulled_ = false;    // the lever is gone: the scene is ending
  int nudge_timer_ = -1;
  int drop_timer_ = -1;
  bool ticking_ = false;      // the fast ticking loop is on
  double drop_start_ = 0.0;   // when the drop started (Machine::now())
  double drop_from_ = 0.0;    // time left on the countdown when it started
  Steps::Next drop_done_;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
