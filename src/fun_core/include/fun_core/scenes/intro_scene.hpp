#pragma once
// FROM THE SCRIPT (Intro)
//   1. Nobody nearby: all the lights off except the big red button, dimly lit. Now and then an
//      idle line: "Hello?", a hum, a pop, a whistle.
//   2. Someone nearby: call out to them ("Hey you there!", "Person... thing... detected
//      movement", "Help me"). The big red button pulses brighter and the lights come on faintly.
//   3. The person comes up to the machine: next scene is "press_button".
//   4. The big red button is pressed at any level (even if the camera sees nobody): skip
//      "press_button" and go straight to press_scene ("startup").
//
// The levels come from /presence (camera_node, or the brain's arrival button without the camera).
// Someone who is already AT_MACHINE when the scene starts (e.g. back from "press_button") goes
// straight on to "press_button". After a scene that does not use presence, the camera starts
// over from NOBODY, so someone still there after the last show counts as arriving about 1 s in.
// A line that is playing when the level changes is not cut off, except that a call-out replaces
// an idle line at once.

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"

namespace fun_core
{

struct IntroConfig
{
  int idle_lamp_level = 40;         // big red button with nobody nearby: steady and dim (0..255)
  int nearby_lamp_level = 180;      // someone nearby: the top of each pulse
  int nearby_lamp_period_ms = 2000;
  int nearby_lights = 20;           // strip brightness (white) with someone nearby; 0 = off
  double idle_min_sec = 8.0;        // pause between idle lines...
  double idle_max_sec = 15.0;       // ...up to this long
  double call_min_sec = 3.0;        // pause between call-outs...
  double call_max_sec = 5.0;        // ...up to this long
  std::string next_scene = "press_button";
  std::string press_scene = "startup";  // the big red button was pressed
};

class IntroScene : public Scene
{
public:
  IntroScene(Machine & machine, const IntroConfig & config);

  void enter() override;
  bool uses_presence() const override {return true;}
  void on_button(int id, bool pressed) override;
  void on_presence(int level) override;

private:
  void show_level();     // lights for the level now
  void schedule_next();  // the next line after a pause that depends on the level
  void play_next();

  IntroConfig cfg_;
  int level_ = 0;
  bool leaving_ = false;  // go_to() was called
  int line_timer_ = -1;
  size_t last_idle_ = SIZE_MAX;  // none yet
  size_t last_call_ = SIZE_MAX;
};

}  // namespace fun_core
