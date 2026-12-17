#pragma once
// FROM THE SCRIPT (Reconciliation) and docs/Keypad scene favorite number — behavior spec.md.pdf
//   1. The green start button blinks (hard on/off). When it is pressed: its light goes off, a robotic
//      "start" sound, then "Ah, you're right. Let's start over. What's your favorite number?"
//   2. The person types a number on the keypad (0-9, a-f). Keys typed during that line count.
//   3. He answers 2 s after the last key, or at once on the 16th: "No way! My favorite number
//      is also..." and then the number, one short word clip after another (choppy on purpose).
//      How a number is read: read_number() in number_words.hpp. 0 and 64 have their own lines.
//   4. Waiting with nothing typed: every 3 s a hint ("Keypad."), in a fixed cycle of five.
//      Typing for 10 s: "Are you still typing? No, no, it's fine. Start over." (keeps the entry).
//   5. After the answer, 0.9 s on the idle loop, then the next scene ("lil_jokes"). If that
//      scene is missing, the entry clears and he waits for a new number, as in the spec's demo.
//
// The LED matrix shows a waiting animation (keypad_waiting() in matrix_art.hpp: a snake around a
// keypad, and a "?") while the entry is empty, from when the idle clip starts after the intro
// line (before that it keeps "STATUS :("), then the keys as typed.
// The silent idle loop is on screen whenever no line is playing.
//
// Music (Machine::music): the sad loop while the start button blinks, cut off (a 0.08 s fade)
// by the press; the reconciliation loop from the end of "What's your favorite number?" to the
// end of the scene, ducked under his lines (held down through the number words).
//
// The LED strip goes green when the start button is pressed. From the start of "What's your
// favorite number?" until he answers, it runs a slow white chase instead; it goes back to green
// for the answer.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct ReconciliationConfig
{
  int lamp_level = 255;  // start button brightness while it is on (0..255)
  int lamp_period_ms = 2000;  // one blink, on then off (half each); 0 = steady
  double answer_after_sec = 2.0;  // he answers this long after the last key
  int max_chars = 16;  // the key that fills the entry is answered at once
  double hint_after_sec = 3.0;  // a hint after this long with nothing typed
  double still_typing_after_sec = 10.0;  // "Are you still typing?" this long after the first key
  double after_answer_sec = 0.9;  // on the idle loop after the answer, before going on
  double sad_music_stop_sec = 0.08;  // the sad music's fade-out when the start button is pressed
  int chase_step_ms = 250;  // the white strip chase while he asks and waits (Teensy default 100)
  std::string next_scene = "lil_jokes";
};

class ReconciliationScene : public Scene
{
public:
  ReconciliationScene(Machine & machine, const ReconciliationConfig & config);

  void enter() override;
  void on_button(int id, bool pressed) override;
  void on_key(char key, bool pressed) override;

private:
  enum class State
  {
    WAIT_START,  // the start button is lit
    INTRO,  // start sound and "What's your favorite number?"; keys are kept
    WAITING,  // nothing typed yet; hints now and then
    ENTERING,  // typing; he answers 2 s after the last key
    HINT,  // a hint line; keys are ignored
    STILL_TYPING,  // "Are you still typing?"; keys are kept
    ANSWERING,  // he says the number; keys are ignored
    DONE,  // going to the next scene
  };

  void intro_done();
  void wait_for_number();  // empty entry and the hint timer; the idle loop is already on
  void add_key(char key);  // to the entry (up to max_chars) and the matrix
  void restart_timers();  // the answer timer and the still-typing timer
  void cancel_timers();
  void play_hint();
  void still_typing();
  void answer();
  void answered();
  void show_entry();
  void idle();  // the idle loop on screen
  void blink(bool on);  // the start button lamp on or off, and the timer for the next toggle
  void chase();  // the white strip chase while asking for the number

  ReconciliationConfig cfg_;
  Steps steps_;
  State state_ = State::WAIT_START;
  std::string entry_;
  bool waiting_shown_ = false;  // the waiting animation is on the matrix now
  int hint_step_ = 0;  // next step of the hint cycle
  int hint_timer_ = -1;
  int answer_timer_ = -1;
  int still_typing_timer_ = -1;
  int blink_timer_ = -1;
};

}  // namespace fun_core
