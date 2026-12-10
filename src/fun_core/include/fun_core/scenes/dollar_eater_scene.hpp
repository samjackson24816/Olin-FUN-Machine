#pragma once
// FROM THE SCRIPT (Dollar Eater)
//   1. "Hey do you have a dollar?" Then the YES and NO buttons light up. While waiting, the idle
//      animation loops and now and then an idle line plays. Pressing a button during an idle line interrupts it.
//   2. NO: "No? WEAK", then the next scene. (A button pressed while the question is still
//      playing counts too.)
//   3. YES: "Oh we're saved" / "Thank goodness", then "ok can you put one crisp US dollar into
//      the money slot". A looping idle animation plays, and now and then "I also take fives...".
//   4. Once the slot line is over, the dollar switch closing (a bill is going in) counts. Before
//      that it is ignored, so a stray reading cannot start it early. A switch already closed when
//      the line ends counts too. Then: the dollar eater motor pulls it in,
//      processing noises play and the machine lights run a loading animation.
//   5. After a few seconds: a rejected noise, the lights turn red, "REJECTED" on the LED matrix.
//      The bill stays inside (the motor is not reversed).
//   6. The lights go back to normal and "huh shame" plays. "REJECTED" stays on the matrix for
//      reject_hold_sec more, then the countdown comes back. Then the next scene.
//
// To calibrate on the machine: motor_speed (sign = direction that pulls the bill in) and motor_ms.

#include <cstddef>
#include <cstdint>
#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct DollarEaterConfig
{
  double line_gap_sec = 0.5;     // pause between the lines
  double nudge_min_sec = 2.5;    // an idle line comes this long after the last line ended...
  double nudge_max_sec = 3.5;    // ...or up to this long

  int motor_speed = 200;         // -255..255. TO CALIBRATE: the sign that pulls the bill in
  int motor_ms = 3000;           // how long the motor runs (the firmware caps it at 10000)
  double bill_timeout_sec = 90.0; // YES but no bill by now (counted from the end of the slot line):
                                 // "huh shame" and on. 0 = wait forever
  double eat_sec = 4.0;          // from the bill going in to the rejection
  double reject_sec = 3.0;       // how long the red lights and "REJECTED" stay before "huh shame"
  double reject_hold_sec = 5.0;  // how long "REJECTED" stays on the matrix after "huh shame" starts
                                 // (then the countdown comes back). 0 = it goes when the clip starts

  int load_r = 0;                // the loading animation on the machine's lights
  int load_g = 160;
  int load_b = 255;
  int lights_r = 180;            // the machine's lights once it is over (as after the Startup)
  int lights_g = 180;
  int lights_b = 180;

  std::string next_scene = "armed_button";  // the launch file sets it to "sliders" for now
};

class DollarEaterScene : public Scene
{
public:
  DollarEaterScene(Machine & machine, const DollarEaterConfig & config);

  void enter() override;
  void exit() override;
  void on_button(int id, bool pressed) override;

private:
  enum class State {ASKING, WAIT_ANSWER, WAIT_BILL, EATING, DONE};
  void no_bill();                // nobody put a bill in: "huh shame" and on

  void ask_done();               // the question is over: the buttons light up, idle lines start
  void schedule_nudge();
  void play_nudge();
  void answer_no();
  void answer_yes();
  void start_bill_idle();        // looping animation while waiting (for the answer or the bill)
  void eat_bill();
  void reject();
  void finish();
  void show_countdown();         // "REJECTED" goes, the countdown comes back (once)
  void next();

  DollarEaterConfig cfg_;
  Steps steps_;
  State state_ = State::ASKING;
  int nudge_timer_ = -1;
  int bill_timer_ = -1;
  size_t last_nudge_ = SIZE_MAX;  // none yet
  bool bill_ready_ = false;      // the slot line is over: the dollar switch counts now
  bool rejected_shown_ = false;  // "REJECTED" is on the matrix, the countdown is not back yet
  int hold_timer_ = -1;
};

}  // namespace fun_core
