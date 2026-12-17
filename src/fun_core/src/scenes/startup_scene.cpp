#include "fun_core/scenes/startup_scene.hpp"

namespace fun_core
{

namespace
{
const char * POWER_ON = "startup_power_on";  // power-on sound, right before the alarm
const char * ALARM = "startup_alarm";    // loud alarm, loops until the thank-you line replaces it
// "Oh hooray! You actually did it?!" (two takes)
const char * THANKS = "startup_thanks";
}  // namespace

StartupScene::StartupScene(Machine & machine, const StartupConfig & config)
: Scene(machine), cfg_(config)
{
}

void StartupScene::enter()
{
  m_.lamp(lamp::BIG_RED, 0);  // the button's light goes off
  m_.button_leds_off();
  // The power-on sound, then the alarm. If the sound hangs, the alarm starts anyway.
  m_.play(POWER_ON, [this] {start_alarm();});
  m_.after(cfg_.power_on_max_sec, [this] {start_alarm();});
}

void StartupScene::start_alarm()
{
  if (alarm_started_) {
    return;
  }
  alarm_started_ = true;
  m_.play(ALARM, nullptr, true);  // replaces the power-on sound if it is still going

  flashing_ = true;
  flash();

  for (int i = 0; i < cfg_.marble_pulses; i++) {
    m_.after(i * cfg_.marble_gap_sec, [this] {m_.solenoid(cfg_.marble_pulse_ms);});
  }

  m_.countdown_clear();
  m_.countdown_start(cfg_.countdown_sec);  // also puts it on the LED matrix

  m_.after(cfg_.alarm_sec, [this] {end_alarm();});
}

void StartupScene::flash()
{
  if (!flashing_) {
    return;
  }
  flash_on_ = !flash_on_;
  m_.strip(flash_on_ ? 255 : 0, 0, 0);
  m_.after(cfg_.flash_period_sec, [this] {flash();});
}

void StartupScene::end_alarm()
{
  flashing_ = false;
  m_.strip(cfg_.lights_r, cfg_.lights_g, cfg_.lights_b);
  m_.play(THANKS, [this] {m_.go_to(cfg_.next_scene);});  // replaces the alarm
}

}  // namespace fun_core
