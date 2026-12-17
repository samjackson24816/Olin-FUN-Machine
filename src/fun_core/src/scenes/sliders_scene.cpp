#include "fun_core/scenes/sliders_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs
const char * BACKGROUND = "sliders_background";         // picture behind the whole scene
const char * INTRO_LINE = "sliders_intro";              // "You know you haven't really been..."
const char * DRONE_NO = "sliders_nooo";                 // looping droning "noooo"
const char * DRONE_YES = "sliders_yesss";               // looping droning "yeeessss"
const char * DING = "sfx_ding";
const char * CANCELLED_LINE = "sliders_cancelled";      // "Self Destruct Sequence Cancelled"
const char * RETURN_LINE = "sliders_character_returns"; // "I think I figured out how to disab- oh..."
const char * SAD_IDLE = "sliders_sad_idle";             // sad idle animation, loops
const char * POINTER = "Sliders";                      // screen text once the sliders are live

const double VOLUME_INTERVAL_SEC = 0.05;  // send drone volumes at most 20 times per second
const float VOLUME_STEP = 0.01f;          // and only when they change at least this much
}  // namespace

SlidersScene::SlidersScene(Machine & machine, const SlidersConfig & config)
: Scene(machine),
  cfg_(config),
  steps_(machine),
  start_(slider::COUNT, 0),
  target_(slider::COUNT, 0)
{
}

void SlidersScene::enter()
{
  m_.request_snapshot();  // fresh positions while the intro line plays
  m_.play(BACKGROUND, nullptr, true);  // stays up until the sad idle animation takes over
  m_.play(INTRO_LINE, [this] {start_game();});
}

void SlidersScene::on_slider(int /*id*/, int /*value*/)
{
  if (state_ == State::WAIT_POSITIONS) {
    start_game();
  }
}

void SlidersScene::start_game()
{
  for (int i = 0; i < slider::COUNT; i++) {
    if (m_.slider(i) < 0) {
      if (state_ != State::WAIT_POSITIONS) {
        RCLCPP_WARN(m_.logger(), "Sliders: waiting for every slider's position...");
        m_.request_snapshot();
      }
      state_ = State::WAIT_POSITIONS;
      return;
    }
  }
  for (int i = 0; i < slider::COUNT; i++) {
    start_[i] = m_.slider(i);
    target_[i] = pick_target(start_[i], cfg_.min_target_distance, cfg_.edge_margin, m_.rng());
    RCLCPP_INFO(m_.logger(), "Sliders: slider %d is at %d, target %d", i, start_[i], target_[i]);
  }
  fade_start_ = m_.now();  // the drone fades in right away, no need to move a slider first
  state_ = State::PLAYING;
  if (cfg_.pointer_delay_sec >= 0.0) {
    pointer_timer_ = m_.after(cfg_.pointer_delay_sec, [this] {m_.screen_text(POINTER);});
  }
}

void SlidersScene::tick()
{
  if (state_ != State::PLAYING) {
    return;
  }

  update_drones();

  if (all_on_target()) {
    if (on_target_since_ < 0.0) {
      on_target_since_ = m_.now();
    } else if (m_.now() - on_target_since_ >= cfg_.hold_sec) {
      finish();
    }
  } else {
    on_target_since_ = -1.0;
  }
}

void SlidersScene::update_drones()
{
  if (m_.now() - last_volume_time_ < VOLUME_INTERVAL_SEC) {
    return;
  }

  // Overall progress = average closeness of the sliders to their targets.
  double progress = 0.0;
  for (int i = 0; i < slider::COUNT; i++) {
    progress += closeness(m_.slider(i), start_[i], target_[i]);
  }
  progress /= slider::COUNT;

  const double fade_in = std::clamp((m_.now() - fade_start_) / cfg_.fade_in_sec, 0.0, 1.0);
  const auto [no, yes] = crossfade(progress);
  const float no_volume = static_cast<float>(no * fade_in);
  const float yes_volume = static_cast<float>(yes * fade_in);

  if (std::fabs(no_volume - sent_no_) < VOLUME_STEP && std::fabs(yes_volume - sent_yes_) < VOLUME_STEP) {
    return;
  }
  m_.sound_loop(DRONE_NO, no_volume);
  m_.sound_loop(DRONE_YES, yes_volume);
  sent_no_ = no_volume;
  sent_yes_ = yes_volume;
  last_volume_time_ = m_.now();
}

bool SlidersScene::all_on_target() const
{
  for (int i = 0; i < slider::COUNT; i++) {
    if (std::abs(m_.slider(i) - target_[i]) > cfg_.target_margin) {
      return false;
    }
  }
  return true;
}

void SlidersScene::finish()
{
  state_ = State::FINISHED;
  RCLCPP_INFO(m_.logger(), "Sliders: all sliders on target, self destruct cancelled");
  m_.cancel(pointer_timer_);  // solved before the pointer came up: it never does
  m_.screen_text_clear();
  m_.countdown_stop();
  m_.sound_loop(DRONE_NO, 0.0f);
  m_.sound_loop(DRONE_YES, 0.0f);
  m_.strip(0, 255, 0);
  m_.matrix_text("STATUS GOOD", 0, 255, 0);  // green

  if (cfg_.short_ending) {
    steps_.run({play(DING), play(CANCELLED_LINE)}, [this] {m_.go_to(cfg_.next_scene);});
    return;
  }
  steps_.run({
    play(DING),
    play(CANCELLED_LINE),
    play(RETURN_LINE),
  }, [this] {
      m_.matrix_text("STATUS :(", 0, 0, 255);  // blue
      m_.strip(0, 0, 255);  // blue, like the status
      m_.play(SAD_IDLE, nullptr, true);  // keeps looping into the next scene
      m_.go_to(cfg_.next_scene);
    });
}

}  // namespace fun_core
