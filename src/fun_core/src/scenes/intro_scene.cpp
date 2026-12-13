#include "fun_core/scenes/intro_scene.hpp"

#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const std::vector<const char *> IDLE_LINES = {
  "intro_idle_hello",    // "Hello?"
  "intro_idle_hum",      // "ta ta ta", "tsk hmm hm hmm"
  "intro_idle_pop",
  "intro_idle_whistle",
};
const std::vector<const char *> CALL_OUTS = {
  "intro_call_hey_you",  // "Hey you there!"
  "intro_call_detected", // "Person... thing... detected movement"
  "intro_call_help_me",  // "Help me"
};

const char * level_name(int level)
{
  switch (level) {
    case presence::NOBODY: return "nobody";
    case presence::NEARBY: return "nearby";
    default: return "at the machine";
  }
}
}  // namespace

IntroScene::IntroScene(Machine & machine, const IntroConfig & config)
: Scene(machine), cfg_(config)
{
}

void IntroScene::enter()
{
  // The machine looks off.
  m_.stop_clip();
  m_.countdown_clear();
  m_.matrix_off();
  m_.button_leds_off();
  m_.lamp(lamp::START, 0);

  level_ = m_.presence();
  if (level_ == presence::AT_MACHINE) {
    RCLCPP_INFO(m_.logger(), "Intro: someone is already at the machine");
    leaving_ = true;
    m_.go_to(cfg_.next_scene);
    return;
  }
  show_level();
  if (level_ == presence::NEARBY) {
    play_next();  // call out at once
  } else {
    schedule_next();
  }
}

void IntroScene::on_button(int id, bool pressed)
{
  if (leaving_ || id != btn::BIG_RED || !pressed) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "Intro: the big red button was pressed");
  leaving_ = true;
  m_.cancel(line_timer_);
  m_.go_to(cfg_.press_scene);  // an unknown scene stops the show (Machine logs it)
}

void IntroScene::on_presence(int level)
{
  if (leaving_ || level == level_) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "Intro: %s -> %s", level_name(level_), level_name(level));
  const int before = level_;
  level_ = level;

  if (level_ == presence::AT_MACHINE) {
    leaving_ = true;
    m_.cancel(line_timer_);
    m_.go_to(cfg_.next_scene);
    return;
  }

  show_level();
  if (level_ == presence::NEARBY && before == presence::NOBODY) {
    play_next();  // a call-out at once, even over an idle line
  } else if (!m_.line_playing()) {
    schedule_next();  // the pause for the new level; a playing line schedules when it ends
  } else {
    m_.cancel(line_timer_);
  }
}

void IntroScene::show_level()
{
  if (level_ == presence::NEARBY) {
    m_.lamp(lamp::BIG_RED, cfg_.nearby_lamp_level, cfg_.nearby_lamp_period_ms);
    m_.strip(cfg_.nearby_lights, cfg_.nearby_lights, cfg_.nearby_lights);
  } else {
    m_.lamp(lamp::BIG_RED, cfg_.idle_lamp_level);
    m_.strip(0, 0, 0);
  }
}

void IntroScene::schedule_next()
{
  m_.cancel(line_timer_);
  const bool nearby = level_ == presence::NEARBY;
  std::uniform_real_distribution<double> pause(
    nearby ? cfg_.call_min_sec : cfg_.idle_min_sec,
    nearby ? cfg_.call_max_sec : cfg_.idle_max_sec);
  line_timer_ = m_.after(pause(m_.rng()), [this] {play_next();});
}

void IntroScene::play_next()
{
  m_.cancel(line_timer_);
  // A random line for the level, never the same one twice in a row.
  if (level_ == presence::NEARBY) {
    last_call_ = pick_other(CALL_OUTS.size(), last_call_, m_.rng());
    m_.play(CALL_OUTS[last_call_], [this] {schedule_next();});
  } else {
    last_idle_ = pick_other(IDLE_LINES.size(), last_idle_, m_.rng());
    m_.play(IDLE_LINES[last_idle_], [this] {schedule_next();});
  }
}

}  // namespace fun_core
