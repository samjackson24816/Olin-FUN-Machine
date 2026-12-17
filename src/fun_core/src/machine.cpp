#include "fun_core/machine.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "rclcpp/logging.hpp"

namespace fun_core
{

Machine::Machine(Hardware & hardware, MachineConfig config, unsigned seed)
: hw_(hardware),
  cfg_(std::move(config)),
  rng_(seed),
  buttons_(cfg_.num_buttons),
  halls_(cfg_.num_halls),
  sliders_(cfg_.num_sliders, -1),
  lamp_set_(cfg_.num_lamps, false)
{
}

Machine::~Machine() = default;

// BRAIN SIDE

void Machine::add_scene(const std::string & name, SceneFactory make)
{
  factories_[name] = std::move(make);
}

bool Machine::has_scene(const std::string & name) const
{
  return factories_.count(name) > 0;
}

void Machine::tick()
{
  if (!pending_scene_.empty()) {
    switch_scene();
  }
  lever_off_step();
  run_ready();

  // The countdown keeps running past 0 (it goes negative); this happens once per countdown.
  if (countdown_running() && !countdown_zero_reported_ && now() >= countdown_end_) {
    countdown_zero_reported_ = true;
    RCLCPP_WARN(logger(), "Countdown reached 0, now counting negative");
    if (has_scene(cfg_.fail_scene)) {
      go_to(cfg_.fail_scene);
    } else {
      RCLCPP_WARN(logger(), "No \"%s\" scene yet, so the show carries on", cfg_.fail_scene.c_str());
    }
  }

  if (!pending_scene_.empty()) {
    switch_scene();
  }
  if (scene_) {
    scene_->tick();
  }
  hold_punch_back();
  music_step();
  ship_shore_keep_playing();
}

void Machine::hold_punch_back()
{
  // A timed run lasts at most 10 s on the Teensy (MAX_RUN_MS), so it is sent again before it
  // ends. A new run replaces the old one without a gap.
  constexpr int RUN_MS = 10000;
  constexpr double RESEND_SEC = 9.0;
  if (cfg_.punch_hold_speed <= 0 || scene_name_.empty() || scene_name_ == cfg_.punch_scene ||
    !pending_scene_.empty() || now() < punch_hold_next_)
  {
    return;
  }
  hw_.actuator(actuator::PUNCH, -cfg_.punch_hold_speed, RUN_MS);
  punch_hold_next_ = now() + RESEND_SEC;
}

// The ship/shore tone does not belong to a scene: scene changes leave it alone.
void Machine::ship_shore_input(int state)
{
  if (state != ship_shore::SHIP && state != ship_shore::SHORE) {
    state = ship_shore::OFF;
  }
  if (state == ship_shore_) {
    return;
  }
  const std::string & old_clip = ship_shore_clip(ship_shore_);
  ship_shore_ = state;
  const std::string & new_clip = ship_shore_clip(state);
  RCLCPP_INFO(
    logger(), "Ship/shore switch: %s",
    state == ship_shore::SHIP ? "SHIP" : state == ship_shore::SHORE ? "SHORE" : "OFF");
  if (!old_clip.empty() && old_clip != new_clip) {
    hw_.sound_loop(old_clip, 0.0f);
  }
  ship_shore_next_ = now();
  ship_shore_keep_playing();
}

void Machine::ship_shore_keep_playing()
{
  // A repeat of the same volume does not restart the loop (SoundLoop.msg); it only starts it
  // again if the sound player lost it.
  constexpr double RESEND_SEC = 2.0;
  const std::string & clip = ship_shore_clip(ship_shore_);
  if (clip.empty() || now() < ship_shore_next_) {
    return;
  }
  hw_.sound_loop(clip, std::clamp(cfg_.ship_shore_volume, 0.0f, 1.0f));
  ship_shore_next_ = now() + RESEND_SEC;
}

const std::string & Machine::ship_shore_clip(int state) const
{
  static const std::string none;
  return state == ship_shore::SHIP ? cfg_.ship_tone_clip :
         state == ship_shore::SHORE ? cfg_.shore_tone_clip : none;
}

void Machine::switch_scene()
{
  std::string name;
  name.swap(pending_scene_);
  if (scene_) {
    scene_->exit();
  }
  generation_++;  // callbacks of the old scene are ignored from now on
  posted_.clear();
  timers_.clear();
  stop_motion();
  scene_.reset();
  pending_scene_.clear();  // exit() may not change scene

  scene_name_ = name;
  // From here on, what the new scene sets (or keeps)
  strip_set_ = matrix_set_ = screen_text_set_ = false;
  lamp_set_.assign(lamp_set_.size(), false);
  lever_off_kept_ = false;
  music_kept_ = false;
  magnet_set_ = false;
  auto it = factories_.find(name);
  if (it == factories_.end()) {
    RCLCPP_WARN(logger(), "Scene \"%s\" is not written yet. The show stops here.", name.c_str());
    presence_detection(false);
    lights_off_unless_set();
    magnet(MagnetPower::REST);
    lever_off_end();
    music_stop();
    return;
  }
  RCLCPP_INFO(logger(), "===== Scene: %s =====", name.c_str());
  scene_ = it->second(*this);
  presence_detection(scene_->uses_presence());
  scene_->enter();
  lights_off_unless_set();
  if (!magnet_set_) {
    magnet(MagnetPower::REST);
  }
  if (!lever_off_kept_) {
    lever_off_end();
  }
  if (!music_kept_) {
    music_stop();
  }
}

void Machine::lights_off_unless_set()
{
  if (!strip_set_) {
    hw_.strip(0, 0, 0, StripMode::SOLID, 0);
  }
  for (size_t i = 0; i < lamp_set_.size(); i++) {
    if (!lamp_set_[i]) {
      hw_.lamp(static_cast<int>(i), 0, 0);
    }
  }
  if (!matrix_set_) {
    if (countdown_running()) {
      countdown_show();  // the countdown carries on from scene to scene (same end time)
    } else {
      hw_.matrix_off();
    }
  }
  if (!screen_text_set_) {
    screen_text("");  // pointers belong to their scene; sends nothing if there is no text
  }
}

void Machine::presence_detection(bool on)
{
  if (detecting_ == on) {
    return;
  }
  detecting_ = on;
  if (!on) {
    // Whoever was there is not watched any more: the next scene that uses presence starts from
    // NOBODY, not from a level that may be minutes old. The camera starts over too.
    presence_ = presence::NOBODY;
  }
  hw_.presence_detection(on);
}

void Machine::run_ready()
{
  std::vector<std::function<void()>> ready;
  ready.swap(posted_);
  for (auto & callback : ready) {
    callback();
    if (!pending_scene_.empty()) {
      return;  // the rest belonged to the old scene
    }
  }

  // Due timers, earliest first. Timers added while this runs wait for the next tick.
  const double t = now();
  const int newest = next_timer_id_ - 1;
  while (pending_scene_.empty()) {
    auto due = timers_.end();
    for (auto it = timers_.begin(); it != timers_.end(); ++it) {
      if (it->first <= newest && it->second.due <= t &&
        (due == timers_.end() || it->second.due < due->second.due))
      {
        due = it;
      }
    }
    if (due == timers_.end()) {
      return;
    }
    auto fn = std::move(due->second.fn);
    timers_.erase(due);
    fn();
  }
}

void Machine::button_input(int id, bool pressed)
{
  if (id < 0 || id >= cfg_.num_buttons) {
    return;
  }
  buttons_[id] = pressed;
  if (accepting()) {
    scene_->on_button(id, pressed);
  }
}

void Machine::slider_input(int id, int value)
{
  if (id < 0 || id >= cfg_.num_sliders) {
    return;
  }
  sliders_[id] = value;
  if (accepting()) {
    scene_->on_slider(id, value);
  }
}

void Machine::hall_input(int id, bool sees_magnet)
{
  if (id < 0 || id >= cfg_.num_halls) {
    return;
  }
  halls_[id] = sees_magnet;
  if (id == hall::DROP_LEVER && sees_magnet && lever_off_phase_ == LeverOffPhase::WATCHING) {
    lever_back();
  }
  if (accepting()) {
    scene_->on_hall(id, sees_magnet);
  }
}

void Machine::key_input(char key, bool pressed)
{
  if (accepting()) {
    scene_->on_key(key, pressed);
  }
}

void Machine::presence_input(int level)
{
  presence_ = std::clamp(level, int{presence::NOBODY}, int{presence::AT_MACHINE});
  if (accepting()) {
    scene_->on_presence(presence_);
  }
}

void Machine::run_done_input(const std::string & kind, int id)
{
  if (accepting()) {
    scene_->on_run_done(kind, id);
  }
}

// ================= Scene side =================

void Machine::go_to(const std::string & scene)
{
  pending_scene_ = scene;
}

int Machine::after(double sec, std::function<void()> fn)
{
  const int id = next_timer_id_++;
  timers_[id] = Timer{now() + sec, std::move(fn)};
  return id;
}

void Machine::cancel(int timer_id)
{
  timers_.erase(timer_id);
}

void Machine::play(const std::string & clip_id, std::function<void()> on_done, bool loop)
{
  const int token = ++clip_token_;
  line_playing_ = !loop;
  RCLCPP_INFO(logger(), "Play clip: %s%s", clip_id.c_str(), loop ? " (loop)" : "");
  hw_.play_clip(clip_id, loop, [this, token, generation = generation_, on_done = std::move(on_done)] {
      if (token != clip_token_) {
        return;  // replaced or stopped
      }
      line_playing_ = false;
      if (generation != generation_ || !on_done) {
        return;
      }
      posted_.push_back(on_done);  // runs from tick(), never inside another call
    });
}

void Machine::stop_clip()
{
  ++clip_token_;
  line_playing_ = false;
  hw_.stop_clip();
}

void Machine::sound_loop(const std::string & clip_id, float volume)
{
  hw_.sound_loop(clip_id, std::clamp(volume, 0.0f, 1.0f));
}

void Machine::lever_off(const LeverOff & lever_off)
{
  lever_off_kept_ = true;  // the scene that starts it keeps it
  lever_off_ = lever_off;
  lever_off_phase_ = LeverOffPhase::FALLING;
  lever_off_next_ = now() + lever_off.sparks_after_sec;
  RCLCPP_INFO(logger(), "Lever off: %s in %.2f s", lever_off.sparks_clip.c_str(),
    lever_off.sparks_after_sec);
  // The steps run from tick(), never inside this call
}

void Machine::lever_off_step()
{
  if (lever_off_phase_ == LeverOffPhase::FALLING && now() >= lever_off_next_) {
    lever_off_phase_ = LeverOffPhase::SPARKS;
    lever_off_next_ = now() + lever_off_.watch_after_sec;
    RCLCPP_INFO(logger(), "Lever off: %s loops", lever_off_.sparks_clip.c_str());
    hw_.sound_loop(lever_off_.sparks_clip, 1.0f);
  }
  if (lever_off_phase_ == LeverOffPhase::SPARKS && now() >= lever_off_next_) {
    lever_off_phase_ = LeverOffPhase::WATCHING;
    RCLCPP_INFO(logger(), "Lever off: watching for the lever to be put back");
    if (hall(hall::DROP_LEVER).value_or(false)) {
      lever_back();  // it was put back before the watch began and is still there
    }
  }
}

void Machine::lever_back()
{
  RCLCPP_INFO(logger(), "Lever off: the lever is back");
  lever_off_end();
  magnet(MagnetPower::FULL);  // for the rest of this scene
  if (!lever_off_.reattached_clip.empty()) {
    hw_.sound_effect(lever_off_.reattached_clip);
  }
  if (accepting()) {
    scene_->on_lever_back();
  }
}

void Machine::lever_off_end()
{
  if (lever_off_phase_ == LeverOffPhase::SPARKS || lever_off_phase_ == LeverOffPhase::WATCHING) {
    hw_.sound_loop(lever_off_.sparks_clip, 0.0f);
  }
  lever_off_phase_ = LeverOffPhase::NONE;
}

namespace
{
// A music loop never gets volume 0 until it is meant to stop: 0 stops its mpv. This is as quiet
// as it gets while it is fading (mpv volume 0.1%, a gain of 1e-9), like SILENT in Sliders chord.
constexpr float MUSIC_SILENT = 0.001f;
// A fade sends at most this many volume changes (each one goes to mpv over its IPC socket).
constexpr int MUSIC_FADE_STEPS = 16;
}  // namespace

void Machine::music(const std::string & clip_id, bool duck, float volume)
{
  music_kept_ = true;
  bool playing = false;
  for (auto & track : music_) {
    if (track.clip != clip_id) {
      if (!track.stopping) {
        RCLCPP_INFO(logger(), "Music: %s fades out", track.clip.c_str());
        track.stopping = true;
        music_fade(track, MUSIC_SILENT, cfg_.music_fade_out_sec);
      }
      continue;
    }
    playing = true;
    track.duck = duck;
    track.volume = volume;
    if (track.stopping) {  // fading out: it comes back (music_step sets the level)
      RCLCPP_INFO(logger(), "Music: %s again", clip_id.c_str());
      track.stopping = false;
      track.fading_in = true;
      track.to = -1.0f;  // so music_step sets its level
    }
  }
  if (playing) {
    return;
  }
  RCLCPP_INFO(logger(), "Music: %s fades in", clip_id.c_str());
  MusicTrack track;
  track.clip = clip_id;
  track.duck = duck;
  track.volume = volume;
  track.from = track.to = MUSIC_SILENT;
  track.start = now();
  track.sent = MUSIC_SILENT;
  track.sent_at = now();
  hw_.sound_loop(clip_id, MUSIC_SILENT);  // starts its mpv, silent; music_step fades it in
  music_.push_back(track);
}

void Machine::music_stop(double fade_sec)
{
  for (auto it = music_.begin(); it != music_.end(); ) {
    if (fade_sec <= 0.0) {
      RCLCPP_INFO(logger(), "Music: %s stops", it->clip.c_str());
      hw_.sound_loop(it->clip, 0.0f);
      it = music_.erase(it);
      continue;
    }
    if (!it->stopping) {
      RCLCPP_INFO(logger(), "Music: %s fades out", it->clip.c_str());
      it->stopping = true;
      music_fade(*it, MUSIC_SILENT, fade_sec);
    }
    ++it;
  }
}

bool Machine::music_playing() const
{
  return std::any_of(music_.begin(), music_.end(), [](const auto & t) {return !t.stopping;});
}

float Machine::music_level(const MusicTrack & track, double t)
{
  if (track.sec <= 0.0 || t >= track.start + track.sec) {
    return track.to;
  }
  const double f = std::clamp((t - track.start) / track.sec, 0.0, 1.0);
  return static_cast<float>(track.from + (track.to - track.from) * f);
}

void Machine::music_fade(MusicTrack & track, float to, double sec)
{
  const double t = now();
  track.from = music_level(track, t);
  track.to = to;
  track.start = t;
  track.sec = sec;
}

void Machine::music_step()
{
  if (music_.empty()) {
    return;
  }
  const double t = now();
  // A line playing ducks the music; it stays down for a moment after the line, so the next
  // line of a sequence (posted on the next tick) finds it still down.
  if (line_playing_) {
    duck_until_ = t + cfg_.music_duck_hold_sec;
  }
  const bool ducked = line_playing_ || t < duck_until_;
  // mpv's volume is cubic (gain = volume^3): -X dB is a volume factor of 10^(-X / 60).
  const float duck_factor = static_cast<float>(std::pow(10.0, -cfg_.music_duck_db / 60.0));

  for (auto it = music_.begin(); it != music_.end(); ) {
    MusicTrack & track = *it;
    if (!track.stopping) {
      const float full = std::clamp(cfg_.music_volume * track.volume, MUSIC_SILENT, 1.0f);
      const float want =
        track.duck && ducked ? std::max(MUSIC_SILENT, full * duck_factor) : full;
      if (track.fading_in || want != track.to) {
        const bool down = want < music_level(track, t);
        music_fade(track, want,
          track.fading_in ? cfg_.music_fade_in_sec :
          down ? cfg_.music_duck_sec : cfg_.music_unduck_sec);
        track.fading_in = false;
      }
    }
    const bool done = t >= track.start + track.sec;
    if (track.stopping && done) {
      hw_.sound_loop(track.clip, 0.0f);  // stops its mpv
      it = music_.erase(it);
      continue;
    }
    const float level = std::max(MUSIC_SILENT, music_level(track, t));
    if (level != track.sent &&
      (done || t - track.sent_at >= track.sec / MUSIC_FADE_STEPS - 1e-9))
    {
      hw_.sound_loop(track.clip, level);
      track.sent = level;
      track.sent_at = t;
    }
    ++it;
  }
}

void Machine::sound_effect(const std::string & clip_id)
{
  hw_.sound_effect(clip_id);
}

void Machine::button_led(int button, int r, int g, int b)
{
  for (size_t i = 0; i < cfg_.button_leds.size(); i++) {
    if (cfg_.button_leds[i] == button) {
      hw_.button_led(static_cast<int>(i), r, g, b);
      return;
    }
  }
  RCLCPP_WARN(logger(), "Button %d has no LED (see the button_leds parameter)", button);
}

void Machine::button_leds_off()
{
  for (size_t i = 0; i < cfg_.button_leds.size(); i++) {
    hw_.button_led(static_cast<int>(i), 0, 0, 0);
  }
}

void Machine::lamp(int id, int value, int period_ms)
{
  keep_lamp(id);
  hw_.lamp(id, value, period_ms);
}

void Machine::keep_lamp(int id)
{
  if (id >= 0 && id < static_cast<int>(lamp_set_.size())) {
    lamp_set_[id] = true;
  }
}

void Machine::strip(int r, int g, int b, StripMode mode, int chase_step_ms)
{
  strip_set_ = true;
  hw_.strip(r, g, b, mode, chase_step_ms);
}

void Machine::strip_range(int first, int last, int r, int g, int b)
{
  if (first < 0 || last < first) {
    RCLCPP_WARN(logger(), "strip_range(%d, %d): not a range of LEDs. Ignored.", first, last);
    return;
  }
  strip_set_ = true;
  hw_.strip_range(first, last - first + 1, r, g, b);
}

void Machine::matrix_text(const std::string & text, int r, int g, int b)
{
  matrix_set_ = true;
  RCLCPP_INFO(logger(), "LED matrix: %s", text.c_str());
  hw_.matrix_text(text, r, g, b, MatrixLayout::SCROLL);
}

void Machine::matrix_text_fit(const std::string & text, int r, int g, int b)
{
  matrix_set_ = true;
  RCLCPP_INFO(logger(), "LED matrix (fit): %s", text.c_str());
  hw_.matrix_text(text, r, g, b, MatrixLayout::FIT);
}

void Machine::matrix_text_typing(const std::string & text, int r, int g, int b)
{
  matrix_set_ = true;
  RCLCPP_INFO(logger(), "LED matrix (typing): %s", text.c_str());
  hw_.matrix_text(text, r, g, b, MatrixLayout::TAIL);
}

void Machine::matrix_bars(bool left, bool right, int r, int g, int b)
{
  matrix_set_ = true;
  RCLCPP_INFO(logger(), "LED matrix bars: left %s, right %s", left ? "on" : "off",
    right ? "on" : "off");
  hw_.matrix_bars(left, right, r, g, b);
}

void Machine::matrix_pixels(const PixelGrid & grid)
{
  matrix_set_ = true;
  RCLCPP_INFO(logger(), "LED matrix pixels: %dx%d, %d frame(s)", grid.width, grid.height,
    grid.frames());
  hw_.matrix_pixels(grid);
}

void Machine::matrix_off()
{
  matrix_set_ = true;
  hw_.matrix_off();
}

void Machine::screen_text(const std::string & text)
{
  screen_text_set_ = true;
  if (screen_text_ == text) {
    return;
  }
  screen_text_ = text;
  if (text.empty()) {
    RCLCPP_INFO(logger(), "Screen text cleared");
  } else {
    RCLCPP_INFO(logger(), "Screen text: %s", text.c_str());
  }
  hw_.screen_text(text);
}

void Machine::countdown_start(double seconds)
{
  countdown_end_ = now() + std::max(0.0, seconds);
  countdown_zero_reported_ = false;
  RCLCPP_INFO(logger(), "Countdown: %.0f s", seconds);
  countdown_show();
}

void Machine::countdown_halve()
{
  if (!countdown_running()) {
    RCLCPP_WARN(logger(), "countdown_halve: no countdown running");
    return;
  }
  if (countdown_remaining() > 0.0) {  // past 0 there is nothing left to halve
    countdown_end_ = now() + countdown_remaining() / 2.0;
  }
  RCLCPP_INFO(logger(), "Countdown halved: %.0f s left", countdown_remaining());
  countdown_show();
}

void Machine::countdown_set(double seconds)
{
  if (!countdown_running()) {
    RCLCPP_WARN(logger(), "countdown_set: no countdown running");
    return;
  }
  countdown_end_ = now() + seconds;
  countdown_show();
}

void Machine::countdown_show()
{
  if (!countdown_running()) {
    RCLCPP_WARN(logger(), "countdown_show: no countdown running");
    return;
  }
  matrix_set_ = true;
  hw_.matrix_countdown(countdown_remaining(), 0, 0, 0);
}

void Machine::countdown_stop()
{
  if (countdown_running()) {
    countdown_frozen_ = countdown_remaining();
    countdown_end_ = -1.0;
    RCLCPP_INFO(logger(), "Countdown stopped with %.0f s left", countdown_frozen_);
  }
}

void Machine::countdown_clear()
{
  countdown_end_ = -1.0;
  countdown_frozen_ = 0.0;
  countdown_zero_reported_ = false;
}

double Machine::countdown_remaining()
{
  if (countdown_running()) {
    return countdown_end_ - now();  // negative once it has passed 0
  }
  return countdown_frozen_;
}

void Machine::magnet(MagnetPower power)
{
  magnet_set_ = true;
  if (magnet_ == power) {
    return;
  }
  magnet_ = power;
  RCLCPP_INFO(logger(), "Magnet %s",
    power == MagnetPower::OFF ? "off" : power == MagnetPower::REST ? "at rest" : "full");
  hw_.magnet(power);
}

void Machine::motor(int id, int speed, int ms)
{
  hw_.motor(id, speed, ms);
}

void Machine::actuator(int id, int speed, int ms)
{
  hw_.actuator(id, speed, ms);
}

void Machine::solenoid(int ms)
{
  hw_.solenoid(ms);
}

void Machine::stop_motion()
{
  punch_hold_next_ = 0.0;  // the pull-back starts again on the next tick (outside punch_scene)
  for (int i = 0; i < cfg_.num_motors; i++) {
    hw_.motor(i, 0, 0);
  }
  for (int i = 0; i < cfg_.num_actuators; i++) {
    hw_.actuator(i, 0, 0);
  }
}

std::optional<bool> Machine::button(int id) const
{
  return (id >= 0 && id < cfg_.num_buttons) ? buttons_[id] : std::nullopt;
}

std::optional<bool> Machine::hall(int id) const
{
  return (id >= 0 && id < cfg_.num_halls) ? halls_[id] : std::nullopt;
}

int Machine::slider(int id) const
{
  return (id >= 0 && id < cfg_.num_sliders) ? sliders_[id] : -1;
}

void Machine::request_snapshot()
{
  hw_.request_snapshot();
}

}  // namespace fun_core
