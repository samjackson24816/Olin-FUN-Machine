#include "fun_core/scenes/sliders_chord_scene.hpp"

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
const char * NO_LOOP[] = {"sliders_no_low", "sliders_no_mid", "sliders_no_high"};
const char * YES_LOOP[] = {"sliders_yes_low", "sliders_yes_mid", "sliders_yes_high"};
const char * DING = "sfx_ding";
const char * CANCELLED_LINE = "sliders_cancelled";      // "Self Destruct Sequence Cancelled"
const char * RETURN_LINE = "sliders_character_returns"; // "I think I figured out how to disab- oh..."
const char * SAD_IDLE = "sliders_sad_idle";             // sad idle animation, loops
const char * POINTER = "Sliders";                      // screen text once the sliders are live

const double SEND_INTERVAL_SEC = 0.05;  // send loop volumes at most 20 times per second
const float SEND_STEP = 0.01f;          // and only when one changes at least this much
// A loop sent volume 0 is stopped, and would restart out of sync with the others. So while
// the scene runs a silent voice gets this instead: mpv volume 0.1%, a gain of 1e-9.
const float SILENT = 0.001f;
const double INAUDIBLE = 1e-4;          // a gain under this (-80 dB) is sent as SILENT
const double TOUCH_MOVE = 4;            // a move of less than this is a repeated value, not a touch
const double FAST_TAU = 0.07;           // volume smoothing while playing (seconds)
const double SLOW_TAU = 0.25;           // ... for a voice joining in, the chorus and the fade out
const double JOIN_SEC = 0.9;            // a voice joins in slowly for this long after its first touch
const double MAX_TICK_SEC = 0.1;        // smoothing never jumps further than this in one tick
}  // namespace

SlidersChordScene::SlidersChordScene(Machine & machine, const SlidersChordConfig & config)
: Scene(machine),
  cfg_(config),
  transition_(chord::parse_transition(config.transition)),
  steps_(machine),
  target_(slider::COUNT, 0),
  seen_(slider::COUNT, -1),
  touched_at_(slider::COUNT, -1.0),
  active_until_(slider::COUNT, -1.0),
  no_(slider::COUNT, 0.0),
  yes_(slider::COUNT, 0.0),
  sent_no_(slider::COUNT, -1.0f),
  sent_yes_(slider::COUNT, -1.0f)
{
}

void SlidersChordScene::enter()
{
  m_.request_snapshot();  // fresh positions while the intro line plays
  m_.play(BACKGROUND, nullptr, true);  // stays up until the sad idle animation takes over
  m_.play(INTRO_LINE, [this] {start_game();});
}

void SlidersChordScene::exit()
{
  stop_loops();
}

void SlidersChordScene::on_slider(int id, int value)
{
  if (state_ == State::WAIT_POSITIONS) {
    start_game();
    return;
  }
  if (state_ != State::PLAYING || id < 0 || id >= slider::COUNT) {
    return;
  }
  // A snapshot repeats the value the Teensy already sent: that is not a touch.
  const bool moved = seen_[id] < 0 || std::abs(value - seen_[id]) >= TOUCH_MOVE;
  seen_[id] = value;
  if (!moved) {
    return;
  }
  const double now = m_.now();
  if (touched_at_[id] < 0.0) {
    touched_at_[id] = now;
    RCLCPP_INFO(m_.logger(), "Sliders chord: slider %d joins in", id);
  }
  last_move_ = now;
  active_until_[id] = now + cfg_.active_sec;
}

void SlidersChordScene::start_game()
{
  for (int i = 0; i < slider::COUNT; i++) {
    if (m_.slider(i) < 0) {
      if (state_ != State::WAIT_POSITIONS) {
        RCLCPP_WARN(m_.logger(), "Sliders chord: waiting for every slider's position...");
        m_.request_snapshot();
      }
      state_ = State::WAIT_POSITIONS;
      return;
    }
  }
  for (int i = 0; i < slider::COUNT; i++) {
    seen_[i] = m_.slider(i);
    target_[i] = pick_target(seen_[i], cfg_.min_target_distance, cfg_.edge_margin, m_.rng());
    RCLCPP_INFO(m_.logger(), "Sliders chord: slider %d is at %d, target %d", i, seen_[i],
        target_[i]);
  }
  state_ = State::PLAYING;
  last_tick_ = m_.now();
  if (cfg_.pointer_delay_sec >= 0.0) {
    pointer_timer_ = m_.after(cfg_.pointer_delay_sec, [this] {m_.screen_text(POINTER);});
  }
  if (cfg_.widen_after_sec > 0.0) {  // a Machine timer: a scene change cancels it
    m_.after(cfg_.widen_after_sec, [this] {
        if (state_ != State::PLAYING) {
          return;
        }
        widened_ = true;
        RCLCPP_INFO(m_.logger(),
          "Sliders chord: %.0f s without a solve, target windows now %.1fx as wide",
          cfg_.widen_after_sec, cfg_.widen_scale);
      });
  }
  send_volumes(m_.now(), true);  // all six loops start in the same tick, so they stay in sync
}

void SlidersChordScene::tick()
{
  if (state_ != State::PLAYING && state_ != State::FINISHED) {
    return;
  }
  const double now = m_.now();
  update_voices(now);
  send_volumes(now, false);
}

void SlidersChordScene::update_voices(double now)
{
  const double dt = std::clamp(now - last_tick_, 0.0, MAX_TICK_SEC);
  last_tick_ = now;

  if (state_ == State::FINISHED) {  // fade everything out under the ending
    for (int i = 0; i < slider::COUNT; i++) {
      no_[i] = chord::approach(no_[i], 0.0, dt, SLOW_TAU);
      yes_[i] = chord::approach(yes_[i], 0.0, dt, SLOW_TAU);
    }
    return;
  }

  double yes[slider::COUNT];
  bool active[slider::COUNT];
  bool solved = true;
  bool any_active = false;
  for (int i = 0; i < slider::COUNT; i++) {
    const double distance = std::abs(m_.slider(i) - target_[i]) / 1023.0;
    const double tolerance = chord::window_tolerance(
      i, cfg_.tolerance, cfg_.high_tolerance_scale, widened_, cfg_.widen_scale);
    yes[i] = chord::yes_amount(distance, tolerance, cfg_.yes_zone, transition_);
    solved = solved && distance <= tolerance;
    active[i] = active_until_[i] > now;
    any_active = any_active || active[i];
  }

  // The chorus waits until nothing has moved for the delay, so the last slider's own "yes" is heard first.
  if (!solved) {
    solved_since_ = -1.0;
  } else if (solved_since_ < 0.0) {
    solved_since_ = now;
  }
  const bool chorus = solved && now - std::max(last_move_, solved_since_) >= cfg_.chorus_delay_sec;
  if (chorus && chorus_since_ < 0.0) {
    chorus_since_ = now;
    RCLCPP_INFO(m_.logger(), "Sliders chord: all on target, chorus");
  } else if (!chorus) {
    chorus_since_ = -1.0;
  }

  for (int i = 0; i < slider::COUNT; i++) {
    double x = yes[i];
    double level = chord::focus_level(any_active, active[i], cfg_.focus_others);
    if (chorus) {
      x = 1.0;
      level = chord::LEVEL_ALL;
    } else if (cfg_.join_on_touch && touched_at_[i] < 0.0) {
      level = 0.0;
    }
    const bool joining = touched_at_[i] >= 0.0 && now - touched_at_[i] < JOIN_SEC;
    const double tau = (chorus || joining) ? SLOW_TAU : FAST_TAU;
    const auto target = chord::voice_gains(x, level);
    no_[i] = chord::approach(no_[i], target.no, dt, tau);
    yes_[i] = chord::approach(yes_[i], target.yes, dt, tau);
  }

  if (chorus && now - chorus_since_ >= cfg_.chorus_sec) {
    finish();
  }
}

void SlidersChordScene::send_volumes(double now, bool force)
{
  if (!force && now - last_send_ < SEND_INTERVAL_SEC) {
    return;
  }
  last_send_ = now;
  const double volume = std::clamp(cfg_.volume, 0.0, 1.0);
  bool audible = false;
  for (int i = 0; i < slider::COUNT; i++) {
    const auto to_mpv = [volume](double gain) {
        return gain * volume < INAUDIBLE ? SILENT :
               std::max(SILENT, static_cast<float>(chord::mpv_volume(gain * volume)));
      };
    const float no = to_mpv(no_[i]);
    const float yes = to_mpv(yes_[i]);
    if (force || std::fabs(no - sent_no_[i]) >= SEND_STEP ||
      (no == SILENT && sent_no_[i] != SILENT))
    {
      m_.sound_loop(NO_LOOP[i], no);
      sent_no_[i] = no;
    }
    if (force || std::fabs(yes - sent_yes_[i]) >= SEND_STEP ||
      (yes == SILENT && sent_yes_[i] != SILENT))
    {
      m_.sound_loop(YES_LOOP[i], yes);
      sent_yes_[i] = yes;
    }
    audible = audible || no > SILENT || yes > SILENT;
  }
  loops_on_ = true;
  if (state_ == State::FINISHED && !audible) {
    stop_loops();  // faded out: free the six mpv processes
  }
}

void SlidersChordScene::stop_loops()
{
  if (!loops_on_) {
    return;
  }
  for (int i = 0; i < slider::COUNT; i++) {
    m_.sound_loop(NO_LOOP[i], 0.0f);
    m_.sound_loop(YES_LOOP[i], 0.0f);
  }
  loops_on_ = false;
  if (state_ == State::FINISHED) {
    state_ = State::DONE;  // nothing left to tick
  }
}

void SlidersChordScene::finish()
{
  state_ = State::FINISHED;
  RCLCPP_INFO(m_.logger(), "Sliders chord: solved, self destruct cancelled");
  m_.cancel(pointer_timer_);  // solved before the pointer came up: it never does
  m_.screen_text_clear();
  m_.countdown_stop();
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
