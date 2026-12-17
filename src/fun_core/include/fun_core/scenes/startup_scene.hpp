#pragma once
// FROM THE SCRIPT (Startup Sequence)
//   1. The big red button was pressed: its light goes off. A loud alarm plays, every light in
//      the machine flashes, a few marbles are released (solenoid).
//   2. The LED matrix turns on with a bright red countdown of 10 minutes. If it
//      reaches 0 it keeps counting into negative time, and the show goes to "fail" if that
//      scene exists (the Machine does that).
//   3. After a few seconds the alarm and the flashing stop; the machine's lights stay on (the
//      button's light does not).
//   4. A "thank you" voice line and video plays, then the next scene ("big_problem"). As it
//      starts (the first video on the screen), a power-on sound plays on top of it.
// Music: the general music ("general_music") fades in with that first video, not under the
// alarm. It plays at a constant low level (music_volume, no ducking) so everything else is
// heard over it, and carries on (keep_music) through A Big Problem, AUGHHH, Dollar Eater,
// Armed Button and The Punch; Sliders chord does not keep it, so it fades out there.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"

namespace fun_core
{

struct StartupConfig
{
  double alarm_sec = 6.0;          // how long the alarm and the flashing last
  double flash_period_sec = 0.3;   // the lights switch on <-> off this often
  int marble_pulses = 3;           // solenoid pulses that release the marbles
  int marble_pulse_ms = 150;       // one pulse (the firmware caps a pulse at 500 ms)
  double marble_gap_sec = 0.5;     // between the starts of two pulses (longer than a pulse)
  double countdown_sec = 600.0;    // the countdown (10 minutes)
  int lights_r = 180;              // the machine's lights once the alarm is over
  int lights_g = 180;
  int lights_b = 180;
  // The general music's level: times music.volume, mpv's cubic volume (10^(-dB / 60)).
  // The file is at -30 LUFS like the other loops; 0.825 = -5 dB, so about -35 LUFS.
  double music_volume = 0.825;
  std::string next_scene = "big_problem";
};

class StartupScene : public Scene
{
public:
  StartupScene(Machine & machine, const StartupConfig & config);

  void enter() override;

private:
  void flash();          // switch the lights, then again after flash_period_sec
  void end_alarm();      // alarm and flashing stop, lights on, thank-you line

  StartupConfig cfg_;
  bool flashing_ = false;
  bool flash_on_ = false;
};

}  // namespace fun_core
