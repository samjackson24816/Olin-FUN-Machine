#pragma once
// FROM THE SCRIPT (AUGHHH)
//   1. "AUGHHH Put it back! Put it back! Put it back!" The electromagnet stays off (A Big Problem
//      cut it), so it cannot grab the lever back while it falls.
//   2. While the person hesitates, a looping pain animation plays, and now and then one of the
//      lines "Ah why'd you do that?!" / "put it back on".
//   3. The lever goes back on: "whew, thanks", then the next scene ("dollar_eater").
//   4. If the lever is not back after 30 or 40 seconds (random): "Forget about the lever", then
//      the next scene. The magnet stays off.
//
// The lever drop from A Big Problem carries on here (Machine::lever_off): the electric sparks
// loop after the fall-off sound, and 1.5 s later the Machine starts watching for the lever.
// When it is back, the Machine stops the sparks, sets the magnet to FULL for the rest of this
// scene, plays the reattached sound, and calls on_lever_back() (step 3). Leaving without the
// lever stops the sparks too; the next scene puts the magnet back to rest.
//
// Started on its own (no lever drop going on), the lever seen away and then back counts as put
// back: magnet FULL and step 3, without the sounds.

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
  void on_lever_back() override;

private:
  void start_idle();      // the looping animation, then an idle line after a pause
  void schedule_nudge();
  void play_nudge();
  void finish(const char * line);  // one last line, then the next scene

  AughhhConfig cfg_;
  Steps steps_;
  bool lever_away_ = false;  // the lever was seen away (only used when started on its own)
  bool finished_ = false;    // the last line is playing: the scene is ending
  int nudge_timer_ = -1;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
