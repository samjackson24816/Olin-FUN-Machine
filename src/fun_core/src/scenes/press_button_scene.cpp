#include "fun_core/scenes/press_button_scene.hpp"

#include <random>
#include <vector>

#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * HELP_POWER = "pb_help_power";         // "Hey can you help power me on?"
const char * PRESS_RED = "pb_press_red";           // "Press the big red glowing button"
const char * DO_NOT_PRESS = "pb_do_not_press";     // "It may say something like do not press..."
const char * DONT_LEAVE = "pb_dont_leave";         // "No wait don't back away"
const std::vector<const char *> NUDGES = {
  "pb_nudge_just_click",    // "Just click it"
  "pb_nudge_right_there",   // "c'mon its right there"
  "pb_nudge_click_click",   // "clickity click click"
  "pb_nudge_calling_name",  // "big red button... calling your name"
  "pb_nudge_cant_miss",     // "big button, can't miss it"
};
}  // namespace

PressButtonScene::PressButtonScene(Machine & machine, const PressButtonConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void PressButtonScene::enter()
{
  // Mostly off: only the big red button is lit.
  m_.countdown_clear();
  m_.matrix_off();
  m_.strip(0, 0, 0);
  m_.button_leds_off();
  m_.lamp(lamp::BIG_RED, cfg_.lamp_level, cfg_.lamp_period_ms);
  was_at_machine_ = m_.presence() == presence::AT_MACHINE;
  start_opening();
}

void PressButtonScene::start_opening()
{
  steps_.run({
    play(HELP_POWER),
    wait(cfg_.line_gap_sec),
    play(PRESS_RED),
    wait(cfg_.line_gap_sec),
    play(DO_NOT_PRESS),
  }, [this] {schedule_nudge();});
}

void PressButtonScene::on_button(int id, bool pressed)
{
  if (id != btn::BIG_RED || !pressed || pressed_) {
    return;
  }
  pressed_ = true;
  RCLCPP_INFO(m_.logger(), "Press the Button: the big red button was pressed");
  steps_.cancel();
  if (m_.has_scene(cfg_.next_scene)) {
    m_.go_to(cfg_.next_scene);
  } else {
    RCLCPP_WARN(
      m_.logger(), "Scene \"%s\" is not written yet. The show stops here.",
      cfg_.next_scene.c_str());
  }
}

void PressButtonScene::on_presence(int level)
{
  const bool at_machine = level == presence::AT_MACHINE;
  if (was_at_machine_ && !at_machine && !pressed_) {
    RCLCPP_INFO(m_.logger(), "Press the Button: the person walked away");
    steps_.cancel();
    m_.cancel(nudge_timer_);
    m_.play(DONT_LEAVE, [this] {start_opening();});  // then the opening lines start over
  }
  was_at_machine_ = at_machine;
}

void PressButtonScene::schedule_nudge()
{
  m_.cancel(nudge_timer_);
  std::uniform_real_distribution<double> pause(cfg_.nudge_min_sec, cfg_.nudge_max_sec);
  nudge_timer_ = m_.after(pause(m_.rng()), [this] {play_nudge();});
}

void PressButtonScene::play_nudge()
{
  // A random nudge, never the same one twice in a row.
  std::uniform_int_distribution<int> pick(0, static_cast<int>(NUDGES.size()) - 1);
  int index = pick(m_.rng());
  if (index == last_nudge_) {
    index = (index + 1) % static_cast<int>(NUDGES.size());
  }
  last_nudge_ = index;
  m_.play(NUDGES[index], [this] {schedule_nudge();});
}

}  // namespace fun_core
