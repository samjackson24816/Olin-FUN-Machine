#pragma once
// Data definitions for hardware that the machine interacts with

#include <functional>
#include <string>

#include "fun_core/pixel_art.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{

enum class StripMode {SOLID, CHASE};

// What the LED matrix does with text wider than the panel (MatrixCommand.msg has the details).
//   SCROLL: scrolls it.  FIT: wraps and shrinks it to show it all at once.
//   TAIL:   for typing; shows the end, so each new character pushes the others along.
enum class MatrixLayout {SCROLL, FIT, TAIL};

// Electromagnet power (it holds the small lever, hall::DROP_LEVER).
//   OFF:  no power, the lever falls off.
//   REST: the resting level (brain parameter magnet_hold_level, 102 = 40%): what every scene
//         uses unless it sets another.
//   FULL: 100%, so a pull cannot take the lever off.
// The firmware still grabs at full power for a moment when the lever arrives, and while it is
// missing (docs/pi-teensy-protocol.md, Holding the lever).
enum class MagnetPower {OFF, REST, FULL};

class Hardware
{
public:
  virtual ~Hardware() = default;

  virtual double now_sec() = 0;
  virtual rclcpp::Logger logger() = 0;

  // Start a clip, replacing the one playing now. Call `ended` once when this clip stops for
  // any reason: finished, failed, canceled, replaced, or the player is missing.
  // It may be called from inside play_clip().
  virtual void play_clip(const std::string & clip_id, bool loop, std::function<void()> ended) = 0;
  virtual void stop_clip() = 0;
  virtual void sound_loop(const std::string & clip_id, float volume) = 0;
  virtual void sound_effect(const std::string & clip_id) = 0;  // cuts off the previous one

  virtual void button_led(int led, int r, int g, int b) = 0;  // LED index on button_led_node
  virtual void lamp(int id, int value, int period_ms) = 0;
  // chase_step_ms: CHASE only, ms per step; 0 = the Teensy default
  virtual void strip(int r, int g, int b, StripMode mode, int chase_step_ms) = 0;
  // LEDs first..first+count-1 to one colour, every other LED off (count > 0).
  virtual void strip_range(int first, int count, int r, int g, int b) = 0;

  // r g b = 0 0 0: matrix_node's default colour.
  virtual void matrix_text(const std::string & text, int r, int g, int b, MatrixLayout layout) = 0;
  virtual void matrix_countdown(double seconds_left, int r, int g, int b) = 0;
  virtual void matrix_bars(bool left, bool right, int r, int g, int b) = 0;  // full-height edge bars
  virtual void matrix_pixels(const PixelGrid & grid) = 0;  // a picture, or frames that loop
  virtual void matrix_off() = 0;

  // Caption-style text on the HDMI screen, on top of the clips. "" = none.
  virtual void screen_text(const std::string & text) = 0;

  virtual void magnet(MagnetPower power) = 0;
  virtual void motor(int id, int speed, int ms) = 0;     // speed -255..255, ms capped at 10000
  virtual void actuator(int id, int speed, int ms) = 0;  // same
  virtual void solenoid(int ms) = 0;                     // capped at 500

  virtual void request_snapshot() = 0;  // Teensy reports every button, hall and slider once

  // Run the camera's person detector (true) or pause it (false). Machine calls it when the
  // scene changes, only when the answer changes (Scene::uses_presence).
  virtual void presence_detection(bool on) = 0;
};

}  // namespace fun_core
