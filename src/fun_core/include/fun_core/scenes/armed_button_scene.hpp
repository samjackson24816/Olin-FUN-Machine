#pragma once
// FROM THE SCRIPT (Armed Button)
//   0. "hmmm 'To reset the something something green button...'", then "There! Oh ok I see
//      what's going on here", then "The blue button you have should move the hand". The blue
//      button lights up and the idle animation loops.
//   A blue press only counts while the blue LED is on (never during a line).
//   1. Press: LED off, the hand moves forward for run1_ms while "ah here we go" plays. Once
//      both are over: "What happened? ... Try pressing the button again", the LED comes back.
//   2. Same, for run2_ms, with "Back on track smooth- AGAIN?", then "you know what to do".
//   3. Same, for run3_ms (no line while it moves), then "it's definitely moving less now...
//      mash that button".
//   4. Mashing: each press turns the LED off (on again at release) and moves the hand a short
//      random burst. chaos_after_sec after the first mash press the bursts also go backwards
//      at random. finish_after_sec after the first mash press the mashing ends, pressing or not.
//   5. LED off for good, the hand moves forward until the green button is pressed, then
//      stops and goes straight back all the way in. Victory jingle, a few marbles,
//      "...Reading comprehension tsk tsk". The next scene comes once that line is over and
//      the hand is back in (a scene change stops the actuators).
//      It waits for the green button as long as it takes (green_timeout_sec = 0). With a
//      timeout, it goes on without the green button after that long (logged).
//
// TODO: the script asks for a button noise on each press. There is no sound file yet, and a
// clip would cut off the line playing (only one clip plays at a time).
//
// To calibrate on the machine: hand_speed, run1_ms..run3_ms, mash_min_ms, mash_max_ms.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct ArmedButtonConfig
{
  int hand_speed = 150;          // 1..255, forward (extend). The mash bursts use it too
  int run1_ms = 2000;            // how long the hand moves on press 1, 2 and 3
  int run2_ms = 1000;
  int run3_ms = 500;
  int mash_min_ms = 80;          // each mash press moves the hand this long...
  int mash_max_ms = 200;         // ...up to this long
  double chaos_after_sec = 4.0;  // from the first mash press: the bursts go both ways
  double finish_after_sec = 6.0; // from the first mash press: the mashing is over
  int finish_max_ms = 10000;     // the last run, until the green button (firmware cap 10000)
  double green_timeout_sec = 0.0; // no green press by then: go on anyway. 0 = wait forever
  int retract_speed = 255;       // after the green button: back in, at this speed...
  int retract_ms = 10000;        // ...for this long (its soft stop makes a long run safe)

  int marble_pulses = 3;         // marbles released after the green button
  int marble_pulse_ms = 120;
  double marble_gap_sec = 0.6;

  std::string next_scene = "punch";  // the launch file sets it to "sliders_chord" for now
};

class ArmedButtonScene : public Scene
{
public:
  ArmedButtonScene(Machine & machine, const ArmedButtonConfig & config);

  void enter() override;
  void exit() override;
  void on_button(int id, bool pressed) override;

private:
  enum class State {INTRO, WAIT_PRESS, MOVING, MASHING, FINISHING, DONE};

  void wait_for_press();  // the blue LED comes on, the idle animation loops
  void start_run();       // presses 1..3: the hand moves and a line plays
  void part_done();       // the hand's run or the line is over
  void after_run();       // both are over: "what happened?" and so on
  void mash(bool pressed);
  void finish();          // move until the green button
  void green_reached();
  void end_part_done();   // the last line or the retract is over

  ArmedButtonConfig cfg_;
  Steps steps_;
  State state_ = State::INTRO;
  int presses_ = 0;           // blue presses counted in stages 1..3
  int parts_left_ = 0;        // the run and the line still going in a stage
  bool led_on_ = false;       // a blue press counts only while this is true
  bool chaos_ = false;        // the mash bursts go both ways
  int finish_timer_ = -1;     // green_timeout_sec ran out with no green press
  int end_parts_left_ = 0;    // the last line and the retract still going
};

}  // namespace fun_core
