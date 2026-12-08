// DEMO COPY of sliders_scene.cpp: ends after "Self Destruct Sequence Cancelled".
#include "fun_core/scenes/slider_demo_scene.hpp"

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

const double VOLUME_INTERVAL_SEC = 0.05;  // send drone volumes at most 20 times per second
const float VOLUME_STEP = 0.01f;          // and only when they change at least this much
}  // namespace

SliderDemoScene::SliderDemoScene(Machine & machine, const SlidersConfig & config)
: Scene(machine),
  cfg_(config),
  steps_(machine),
  start_(slider::COUNT, 0),
  target_(slider::COUNT, 0)
{
}

void SliderDemoScene::enter()
{
  m_.request_snapshot();  // fresh positions while the intro line plays
  m_.play(BACKGROUND, nullptr, true);  // stays up to the end of the demo
  m_.play(INTRO_LINE, [this] {start_game();});
}

void SliderDemoScene::on_slider(int /*id*/, int /*value*/)
{
  if (state_ == State::WAIT_POSITIONS) {
    start_game();
  }
}

void SliderDemoScene::start_game()
{
  for (int i = 0; i < slider::COUNT; i++) {
    if (m_.slider(i) < 0) {
      if (state_ != State::WAIT_POSITIONS) {
        RCLCPP_WARN(m_.logger(), "Slider demo: waiting for every slider's position...");
        m_.request_snapshot();
      }
      state_ = State::WAIT_POSITIONS;
      return;
    }
  }
  for (int i = 0; i < slider::COUNT; i++) {
    start_[i] = m_.slider(i);
    target_[i] = pick_target(start_[i], cfg_.min_target_distance, cfg_.edge_margin, m_.rng());
    RCLCPP_INFO(m_.logger(), "Slider demo: slider %d is at %d, target %d", i, start_[i], target_[i]);
  }
  state_ = State::PLAYING;
}

void SliderDemoScene::tick()
{
  if (state_ != State::PLAYING) {
    return;
  }

  if (!moved_) {
    for (int i = 0; i < slider::COUNT; i++) {
      if (std::abs(m_.slider(i) - start_[i]) > cfg_.move_threshold) {
        moved_ = true;
        fade_start_ = m_.now();
        RCLCPP_INFO(m_.logger(), "Slider demo: a slider moved, the drone fades in");
        break;
      }
    }
  }
  if (moved_) {
    update_drones();
  }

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

void SliderDemoScene::update_drones()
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

bool SliderDemoScene::all_on_target() const
{
  for (int i = 0; i < slider::COUNT; i++) {
    if (std::abs(m_.slider(i) - target_[i]) > cfg_.target_margin) {
      return false;
    }
  }
  return true;
}

void SliderDemoScene::finish()
{
  state_ = State::FINISHED;
  RCLCPP_INFO(m_.logger(), "Slider demo: all sliders on target, self destruct cancelled");
  m_.countdown_stop();
  m_.sound_loop(DRONE_NO, 0.0f);
  m_.sound_loop(DRONE_YES, 0.0f);
  m_.strip(0, 255, 0);
  m_.matrix_text("STATUS GOOD", 0, 255, 0);  // green

  steps_.run({
    play(DING),
    play(CANCELLED_LINE),
    call([this] {
      RCLCPP_INFO(m_.logger(), "Slider demo: done, on to the loop scene");
      m_.go_to("loop");
    }),
  });
}

}  // namespace fun_core
