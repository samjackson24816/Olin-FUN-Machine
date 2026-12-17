#pragma once
// FROM THE SCRIPT (Armed Button)
//   0. "hmmm 'To reset the something something green button...'", then "There! Oh ok I see
//      what's going on here", then "The blue button you have should move the hand". The blue
//      button lights up and the idle animation loops.
//   A blue press only counts while the blue LED is on (never during a line).
//   1. Press: LED off, the hand moves forward for run1_ms while "ah here we go" plays, stopping
//      just before the line ends. Once the line is over: "What happened? ... Try pressing the
//      button again", the LED comes back.
//   2. Same, with "Back on track smooth- AGAIN!", but the hand stops right as he says "AGAIN!"
//      (run2_ms into the clip). Once the line is over: "you know what to do".
//   3. The hand moves for run3_ms (no line while it moves), then "it's definitely moving less
//      now... mash that button".
//   4. Mashing: each press turns the LED off (on again at release) and moves the hand a short
//      random burst. chaos_after_sec after the first mash press the bursts also go backwards
//      (backward_chance of them). finish_after_sec after the first mash press the mashing ends,
//      pressing or not. If the hand presses the green button while mashing, it skips to 5.
//   5. LED off for good, the hand moves forward until the green button is pressed, then
//      stops and goes straight back all the way in. Victory jingle, a few marbles,
//      "...Reading comprehension tsk tsk". The next scene comes once that line is over and
//      the hand is back in (a scene change stops the actuators).
//      It waits for the green button as long as it takes (green_timeout_sec = 0). With a
//      timeout, it goes on without the green button after that long (logged).
//
// Every blue press in the scene (any stage, LED on or not) plays a random button noise
// (ab_button_sfx) as a sound effect, on top of the line playing. Never the same take twice in
// a row, and a new press cuts off the noise still playing. Once the green button is pressed
// (stage 5's end), blue presses make no noise.
//
// To calibrate on the machine: hand_speed, run1_ms, run2_ms, run3_ms, mash_min_ms, mash_max_ms.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct ArmedButtonConfig
{
  int hand_speed = 113;          // 1..255, forward (extend). The mash bursts use it too
  int run1_ms = 2840;            // press 1: ~0.2 s before "ah here we go" ends (3.04 s clip)
  int run2_ms = 2200;            // press 2: "AGAIN!" starts 2.2 s into back_on_track_AGAIN.mp4
  int run3_ms = 500;             // press 3 (no line): how long the hand moves
  int mash_min_ms = 80;          // each mash press moves the hand this long...
  int mash_max_ms = 200;         // ...up to this long
  double chaos_after_sec = 4.0;  // from the first mash press: the bursts go both ways
  double finish_after_sec = 12.0; // from the first mash press: the mashing is over
  double backward_chance = 0.3;  // after the chaos starts: the share of bursts that go back
  int finish_max_ms = 10000;     // the last run, until the green button (firmware cap 10000)
  double green_timeout_sec = 0.0; // no green press by then: go on anyway. 0 = wait forever
  int retract_speed = 255;       // after the green button: back in, at this speed...
  int retract_ms = 10000;        // ...for this long (its soft stop makes a long run safe)

  int marble_pulses = 3;         // marbles released after the green button
  int marble_pulse_ms = 120;
  double marble_gap_sec = 0.6;

  std::string next_scene = "punch";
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
  void start_run();       // presses 1..3: the hand moves (with a line on presses 1, 2)
  void after_run();       // the run is over: "what happened?" and so on
  void mash(bool pressed);
  void finish();          // move until the green button
  void green_reached();
  void end_part_done();   // the last line or the retract is over

  ArmedButtonConfig cfg_;
  Steps steps_;
  State state_ = State::INTRO;
  int presses_ = 0;           // blue presses counted in stages 1..3
  bool led_on_ = false;       // a blue press counts only while this is true
  bool chaos_ = false;        // the mash bursts go both ways
  int chaos_timer_ = -1;      // chaos_after_sec from the first mash press
  int mash_timer_ = -1;       // finish_after_sec from the first mash press
  int finish_timer_ = -1;     // green_timeout_sec ran out with no green press
  int end_parts_left_ = 0;    // the last line and the retract still going
};

}  // namespace fun_core
