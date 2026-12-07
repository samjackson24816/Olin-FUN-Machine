#include "fun_core/scenes/big_problem_scene.hpp"

#include <random>
#include <vector>

#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * ALARM_YOU = "bp_alarm_you";      // "Now I don't mean to alarm you but..."
const char * FIXING = "bp_fixing";            // "Uh let me try fixing it"
const char * TRY_LEVER = "bp_try_lever";      // "AH! Uhh try pulling that small lever on the left!"
const char * IDLE = "bp_idle";                // looping animation while the person hesitates
const std::vector<const char *> NUDGES = {
  "bp_nudge_ahem",  // "ahem! Timer, lever!"
  "bp_nudge_bop",   // "You ever use a Bop It?"
};
}  // namespace

BigProblemScene::BigProblemScene(Machine & machine, const BigProblemConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void BigProblemScene::enter()
{
  m_.magnet(true);  // holds the lever on
  seated_ = m_.hall(hall::DROP_LEVER).value_or(false);

  steps_.run({
    play(ALARM_YOU),
    wait(cfg_.line_gap_sec),
    play(FIXING),
    call([this] {m_.countdown_halve();}),  // the timer is halved, then straight on
    wait(cfg_.line_gap_sec),
    play(TRY_LEVER),
  }, [this] {start_idle();});
}

void BigProblemScene::on_hall(int id, bool sees_magnet)
{
  if (id != hall::DROP_LEVER) {
    return;
  }
  if (sees_magnet) {
    seated_ = true;
    return;
  }
  if (!seated_ || pulled_) {
    return;
  }
  pulled_ = true;
  RCLCPP_INFO(m_.logger(), "A Big Problem: the lever is being pulled, magnet off");
  steps_.cancel();
  m_.cancel(nudge_timer_);
  m_.magnet(false);  // the lever falls off
  m_.after(cfg_.release_delay_sec, [this] {next();});
}

void BigProblemScene::start_idle()
{
  m_.play(IDLE, nullptr, true);
  schedule_nudge();
}

void BigProblemScene::schedule_nudge()
{
  m_.cancel(nudge_timer_);
  std::uniform_real_distribution<double> pause(cfg_.nudge_min_sec, cfg_.nudge_max_sec);
  nudge_timer_ = m_.after(pause(m_.rng()), [this] {play_nudge();});
}

void BigProblemScene::play_nudge()
{
  // A random idle line, never the same one twice in a row. Then the animation comes back.
  std::uniform_int_distribution<int> pick(0, static_cast<int>(NUDGES.size()) - 1);
  int index = pick(m_.rng());
  if (index == last_nudge_) {
    index = (index + 1) % static_cast<int>(NUDGES.size());
  }
  last_nudge_ = index;
  m_.play(NUDGES[index], [this] {start_idle();});
}

void BigProblemScene::next()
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
