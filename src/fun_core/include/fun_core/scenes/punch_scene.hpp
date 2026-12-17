#pragma once
// FROM THE SCRIPT (The Punch)
//   1. "My gut is saying the big lever on the right is our ticket out of this mess". Then the
//      lever counts as released: from now on a pull counts.
//   2. While waiting for the lever, he rambles: "I mean if I were trying to make an emergency
//      shut off I'd probably make it a big lever...", alternating with the idle animation
//      (looping) for a few seconds between rambles.
//   3. The lever is pulled (its hall sensor, Lever 1, stops seeing the magnet): the rambling
//      is cut off (idle animation for hah_delay_sec before "HAH!") and, punch_delay_sec after the pull, the punch actuator runs forward
//      (release_speed) for release_ms. "HAH! Did it get you? Really?", the yes/no buttons light up for
//      buttons_sec, then "Actually doesn't really matter", then the next scene.
//   4. If the lever is not pulled within give_up_sec (counted from the start of the scene),
//      the show goes on with step 3 anyway (logged). 0 = wait forever.
//
// A pull only counts once the lever is released. If the lever already reads pulled at that
// moment, it counts straight away.
//
// The punch actuator goes back (back_speed for back_ms) only once the lever is back in place
// after a pull (its hall sensor sees the magnet again). The next scene only starts once the
// lever is back in place and the retract is over (a scene change stops the actuators). Until
// then, after the last line, the idle animation loops; it waits as long as it takes.
//
// To calibrate on the machine: punch_delay_sec, release_speed, release_ms, back_speed, back_ms.

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct PunchConfig
{
  double punch_delay_sec = 0.3;   // after the lever is pulled, wait this long, then...
  int release_speed = 255;        // ...the punch actuator goes forward (extend), 1..255...
  int release_ms = 1200;          // ...for this long
  int back_speed = 255;           // backward once the lever is back in place, 1..255...
  int back_ms = 1300;             // ...for this long
  double idle_min_sec = 4.0;      // idle animation between rambles, this long...
  double idle_max_sec = 7.0;      // ...up to this long
  double hah_delay_sec = 1.0;     // after the pull, the idle animation this long before "HAH!"
  double buttons_sec = 1.0;       // the yes/no buttons stay lit this long after "HAH!"
  double give_up_sec = 90.0;      // no lever pull by then: go on anyway. 0 = wait forever
  std::string next_scene = "sliders_chord";
};

class PunchScene : public Scene
{
public:
  PunchScene(Machine & machine, const PunchConfig & config);

  void enter() override;
  void exit() override;
  void on_hall(int id, bool sees_magnet) override;

private:
  void release();      // the lever counts as released: start waiting for a pull
  void idle();         // the idle animation loops, then the next ramble
  void ramble();
  void pulled();       // the lever was pulled (or the wait gave up)
  void retract();      // the lever is back in place: the punch actuator goes back
  void maybe_leave();  // the next scene, once the last line and the retract are over

  PunchConfig cfg_;
  Steps steps_;
  bool waiting_ = false;  // the lever is released: a pull counts
  bool done_ = false;     // the pull happened: the scene is ending
  bool lever_out_ = false;   // the lever was pulled and is not back in place yet
  bool retracting_ = false;  // the punch actuator is going back
  int punch_timer_ = -1;     // punch_delay_sec after the pull: the punch goes forward
  bool lines_done_ = false;  // the last line is over
  bool waiting_for_lever_ = false;  // the lines are over, the lever is still out
  int ramble_timer_ = -1;
  size_t last_ramble_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
