#pragma once
// FROM THE SCRIPT (The Punch)
//   1. "My gut is saying the big lever on the right is our ticket out of this mess". Then the
//      lever and the punching arm are released: the punch actuator runs release_speed for
//      release_ms (negative speed = backwards).
//   2. While waiting for the lever, he rambles: "I mean if I were trying to make an emergency
//      shut off I'd probably make it a big lever...", alternating with the idle animation
//      (looping) for a few seconds between rambles.
//   3. The lever is pulled (its hall sensor, Lever 1, stops seeing the magnet): the rambling
//      is cut off, "HAH! Did it get you? Really?", the yes/no buttons light up for
//      buttons_sec, then "Actually doesn't really matter", then the next scene.
//   4. If the lever is not pulled within give_up_sec (counted from the start of the scene),
//      the show goes on with step 3 anyway (logged). 0 = wait forever.
//
// A pull only counts once the lever is released. If the lever already reads pulled at that
// moment, it counts straight away.
//
// To calibrate on the machine: release_speed, release_ms.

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
  int release_speed = 255;        // punch actuator, -255..255; positive = forward (extend)
  int release_ms = 3000;          // how long it runs (firmware cap 10000)
  double idle_min_sec = 4.0;      // idle animation between rambles, this long...
  double idle_max_sec = 7.0;      // ...up to this long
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
  void release();      // free the lever and the punching arm, then start waiting
  void idle();         // the idle animation loops, then the next ramble
  void ramble();
  void pulled();       // the lever was pulled (or the wait gave up)

  PunchConfig cfg_;
  Steps steps_;
  bool waiting_ = false;  // the lever is released: a pull counts
  bool done_ = false;     // the pull happened: the scene is ending
  int ramble_timer_ = -1;
  size_t last_ramble_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
