#include "fun_core/scenes/startup_scene.hpp"

namespace fun_core
{

namespace
{
const char * POWER_ON = "sfx_power_on";      // power-on sound, as the first video appears
const char * ALARM = "startup_alarm";    // loud alarm, loops until the thank-you line replaces it
// "Oh hooray! You actually did it?!" (two takes)
const char * THANKS = "startup_thanks";
// Background music from the first video through The Punch, at a constant low level
const char * MUSIC = "general_music";
}  // namespace

StartupScene::StartupScene(Machine & machine, const StartupConfig & config)
: Scene(machine), cfg_(config)
{
}

void StartupScene::enter()
{
  m_.lamp(lamp::BIG_RED, 0);  // the button's light goes off
  m_.button_leds_off();
  m_.play(ALARM, nullptr, true);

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
  // The first video on the screen: the power-on sound on top of it (it does not replace it)
  m_.sound_effect(POWER_ON);
  // The general music fades in with it: low and never ducked, so it sits under everything.
  m_.music(MUSIC, false, static_cast<float>(cfg_.music_volume));
}

}  // namespace fun_core
