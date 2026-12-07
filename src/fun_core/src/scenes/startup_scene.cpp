#include "fun_core/scenes/startup_scene.hpp"

#include <random>

#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
const char * ALARM = "startup_alarm";    // loud alarm, loops until the thank-you line replaces it
// "Oh hooray!..." / "Thank you so much!" / "You really-- thanks a million!"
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
  m_.play(ALARM, nullptr, true);

  flashing_ = true;
  flash();

  for (int i = 0; i < cfg_.marble_pulses; i++) {
    m_.after(i * cfg_.marble_gap_sec, [this] {m_.solenoid(cfg_.marble_pulse_ms);});
  }

  std::bernoulli_distribution coin(0.5);
  const double seconds = coin(m_.rng()) ? cfg_.countdown_long_sec : cfg_.countdown_short_sec;
  m_.countdown_clear();
  m_.countdown_start(seconds);  // also puts it on the LED matrix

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
  m_.play(THANKS, [this] {next();});  // replaces the alarm
}

void StartupScene::next()
{
  if (m_.has_scene(cfg_.next_scene)) {
    m_.go_to(cfg_.next_scene);
  } else {
    RCLCPP_WARN(
      m_.logger(), "Scene \"%s\" is not written yet. The show stops here.",
      cfg_.next_scene.c_str());
  }
}

}  // namespace fun_core
