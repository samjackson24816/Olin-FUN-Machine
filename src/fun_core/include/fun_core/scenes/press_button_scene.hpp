#pragma once
// FROM THE SCRIPT (Press the Button)
//   1. The machine looks mostly off. The big red button pulses at full brightness.
//   2. It calls out: "Hey can you help power me on?", "Press the big red glowing button",
//      "It may say something like do not press... you can ignore that".
//   3. If the person hesitates, it now and then plays one of the nudges ("Just click it",
//      "c'mon its right there", "clickity click click", "big red button... calling your name").
//   4. If the person walks away: "No wait don't back away". If they are back at the machine when
//      that line ends, the opening lines start over. If not, it waits leave_timeout_sec more and
//      then goes back to leave_scene ("intro"), which calls out to anyone still nearby. Coming
//      back during that wait also starts the opening lines over.
//   5. The big red button is pressed: next scene is "startup".
//
// "Walks away" is a presence change from AT_MACHINE to anything lower. Until the camera works the
// brain's arrival button makes that change (see Brain, parameter arrival_button).

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct PressButtonConfig
{
  int lamp_level = 255;            // big red button brightness at the top of each pulse (0..255)
  int lamp_period_ms = 2000;       // one pulse, off -> on -> off
  double line_gap_sec = 0.5;       // pause between the opening lines
  double nudge_min_sec = 2.5;      // a nudge comes this long after the last line ended...
  double nudge_max_sec = 3.5;      // ...or up to this long
  double leave_timeout_sec = 3.0;  // after "don't back away": still gone this long -> leave_scene
  std::string next_scene = "startup";
  std::string leave_scene = "intro";
};

class PressButtonScene : public Scene
{
public:
  PressButtonScene(Machine & machine, const PressButtonConfig & config);

  void enter() override;
  bool uses_presence() const override {return true;}
  void on_button(int id, bool pressed) override;
  void on_presence(int level) override;

private:
  void start_opening();   // the three opening lines, then the nudges
  void schedule_nudge();  // a random nudge after a random pause, then the next one
  void play_nudge();
  void after_dont_leave();  // "don't back away" ended: start over, or wait and go to leave_scene

  PressButtonConfig cfg_;
  Steps steps_;
  bool was_at_machine_ = false;
  bool pressed_ = false;   // the big red button was pressed: the scene is ending
  bool leaving_ = false;   // the person walked away: "don't back away" or the wait after it
  int leave_timer_ = -1;
  int nudge_timer_ = -1;
  size_t last_nudge_ = SIZE_MAX;  // none yet
};

}  // namespace fun_core
