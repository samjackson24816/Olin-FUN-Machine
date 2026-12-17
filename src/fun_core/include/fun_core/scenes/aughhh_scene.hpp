#pragma once
// FROM THE SCRIPT (AUGHHH)
//   1. "AUGHHH Put it back! Put it back! Put it back!" The electromagnet stays off (A Big Problem
//      turned it off), so it cannot grab the lever back while it falls.
//   2. While the person hesitates, a looping pain animation plays, and now and then one of the
//      lines "Ah why'd you do that?!" / "put it back on".
//   3. The lever goes back on (its hall sensor sees it again): only now the electromagnet turns
//      on (the firmware grabs it at full power, then holds), "whew, thanks", then the next
//      scene ("dollar_eater").
//   4. If the lever is not back after 30 or 40 seconds (random): "Forget about the lever", then
//      the next scene. The magnet stays off unless the hall sensor sees the lever in place.
//
// The electric sparks from A Big Problem keep looping here until the lever is back (the Machine
// stops them then; see Machine::lever_off_loop). Leaving without the lever stops them too.
//
// The lever only counts as put back after it was seen away: the sensor may still see the magnet
// for a moment right after the lever let go in A Big Problem.

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct AughhhConfig
{
  double nudge_min_sec = 2.5;     // an idle line comes this long after the last line ended...
  double nudge_max_sec = 3.5;    // ...or up to this long
  double give_up_min_sec = 30.0;  // no lever by now (counted from the start of the scene)...
  double give_up_max_sec = 40.0;  // ...or by this: "Forget about the lever"
  std::string next_scene = "dollar_eater";
};

class AughhhScene : public Scene
{
public:
  AughhhScene(Machine & machine, const AughhhConfig & config);

  void enter() override;
  void on_hall(int id, bool sees_magnet) override;

private:
  void start_idle();      // the looping animation, then an idle line after a pause
  void schedule_nudge();
  void play_nudge();
  void magnet_on();      // once per scene, only with the lever in place
  void finish(const char * line);  // one last line, then the next scene

  AughhhConfig cfg_;
  Steps steps_;
  bool lever_away_ = false;  // the lever was seen away from the magnet
  bool finished_ = false;    // the last line is playing: the scene is ending
  bool magnet_on_ = false;   // the magnet was turned back on in this scene
  int nudge_timer_ = -1;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
