#pragma once
// Scene: one section of docs/Script.md. The Machine runs exactly one scene at a time.
//
// Rules every scene can rely on (Machine enforces them):
//  - Callbacks (clip ended, timers, inputs) never run inside another Machine call; they run
//    from Machine::tick() or straight from an input. A scene never sees two at once.
//  - After go_to(), the scene gets no more inputs, clip callbacks or timers, even before the
//    switch happens on the next tick.
//  - When a scene ends, the motor and both actuators are stopped. The clip playing is left as
//    it is, so a scene can hand it on.
//  - When a scene starts, the magnet goes to its resting level (MagnetPower::REST) unless
//    enter() sets it or keeps it (Machine::keep_magnet()).
//  - When a scene starts, the LED strip, each lamp, the LED matrix and the screen text go off,
//    except the ones enter() sets itself (so there is no off-then-on flicker) or keeps on
//    purpose with Machine::keep_strip(), keep_lamp(), keep_matrix() or keep_screen_text()
//    (a hand-over from the last scene).
//    While the countdown runs, the matrix shows it instead of going off. Anything set later
//    (a step, a timer, an input) simply replaces the off state. Button LEDs are not touched.
//  - In every scene but "punch", the punch actuator keeps pulling back (punch_hold_speed in
//    MachineConfig); its limit switch stops it once it is in.
//  - The camera looks for people only while the scene uses presence (uses_presence()). Going
//    to a scene that does not sets Machine::presence() back to NOBODY, so the next scene that
//    uses it starts from NOBODY until the camera sees someone again (about 1 s).

#include <string>

namespace fun_core
{

class Machine;

class Scene
{
public:
  explicit Scene(Machine & machine)
  : m_(machine) {}
  virtual ~Scene() = default;

  virtual void enter() = 0;  // the scene starts
  virtual void exit() {}     // the scene ends (before the next one enters)
  virtual void tick() {}     // 50 times per second

  // True = this scene reads presence (on_presence, Machine::presence()). The camera's person
  // detector only runs during such scenes; it is costly on the Pi.
  virtual bool uses_presence() const {return false;}

  // Inputs. Machine also keeps the latest value of each (Machine::button(), ...).
  virtual void on_button(int /*id*/, bool /*pressed*/) {}
  virtual void on_slider(int /*id*/, int /*value*/) {}
  virtual void on_hall(int /*id*/, bool /*sees_magnet*/) {}
  virtual void on_key(char /*key*/, bool /*pressed*/) {}  // '0'..'9', 'a'..'f'
  virtual void on_presence(int /*level*/) {}              // fun_core::presence::*
  // A timed run ended by itself: kind "MOTOR", "ACT" or "SOLENOID". Not sent when a run is
  // stopped or replaced.
  virtual void on_run_done(const std::string & /*kind*/, int /*id*/) {}
  // The dropped lever was put back (see Machine::lever_off). The Machine has already stopped
  // the sparks, set the magnet to FULL and played the reattached sound.
  virtual void on_lever_back() {}

protected:
  Machine & m_;
};

}  // namespace fun_core
