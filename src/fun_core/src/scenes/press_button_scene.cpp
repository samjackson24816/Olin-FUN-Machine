#include "fun_core/scenes/press_button_scene.hpp"

#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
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
  m_.strip(255, 0, 0);  // red, like the button (Startup's alarm flashing carries it on)
  steps_.cancel();
  m_.go_to(cfg_.next_scene);  // an unknown scene stops the show (Machine logs it)
}

void PressButtonScene::on_presence(int level)
{
  const bool at_machine = level == presence::AT_MACHINE;
  if (!pressed_) {
    if (was_at_machine_ && !at_machine && !leaving_) {
      RCLCPP_INFO(m_.logger(), "Press the Button: the person walked away");
      leaving_ = true;
      steps_.cancel();
      m_.cancel(nudge_timer_);
      m_.play(DONT_LEAVE, [this] {after_dont_leave();});
    } else if (at_machine && leaving_ && leave_timer_ >= 0) {
      // Back during the wait after "don't back away" (during the line, after_dont_leave sees it)
      RCLCPP_INFO(m_.logger(), "Press the Button: the person came back");
      m_.cancel(leave_timer_);
      leave_timer_ = -1;
      leaving_ = false;
      start_opening();
    }
  }
  was_at_machine_ = at_machine;
}

void PressButtonScene::after_dont_leave()
{
  if (m_.presence() == presence::AT_MACHINE) {
    leaving_ = false;
    start_opening();
    return;
  }
  leave_timer_ = m_.after(cfg_.leave_timeout_sec, [this] {
      leave_timer_ = -1;
      RCLCPP_INFO(
        m_.logger(), "Press the Button: the person is gone, back to %s", cfg_.leave_scene.c_str());
      m_.go_to(cfg_.leave_scene);
    });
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
  last_nudge_ = pick_other(NUDGES.size(), last_nudge_, m_.rng());
  m_.play(NUDGES[last_nudge_], [this] {schedule_nudge();});
}

}  // namespace fun_core
