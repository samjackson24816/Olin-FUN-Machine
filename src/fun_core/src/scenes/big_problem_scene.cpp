#include "fun_core/scenes/big_problem_scene.hpp"

#include <algorithm>
#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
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
const char * IDLE_FIXING = "bp_idle_fixing";  // looping animation while the timer drops
const char * TICKING = "bp_fast_ticking";     // looping sound while the timer drops
const char * ARM_FALL = "sfx_arm_fall";       // the lever falls off (sound effect)
const char * SPARKS = "bp_electric_sparks";   // loops after that, until the lever is back
// TODO(sound): no file yet. Drop it in clipped_footage/a_big_problem/ and map this ID in
// config/clips.yaml (the commented line there). Until then clip_player logs that it is missing.
const char * REATTACHED = "sfx_lever_reattached";  // the lever is put back (sound effect)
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
  m_.keep_strip();  // the machine's lights stay on from the Startup
  m_.magnet(MagnetPower::FULL);  // so a pull cannot take the lever off

  steps_.run({
    play(ALARM_YOU),
    wait(cfg_.line_gap_sec),
    play(FIXING),
    drop_timer(),
    wait(cfg_.line_gap_sec),
    play(TRY_LEVER),
  }, [this] {
      // He has said to pull the lever: only now does the lever count
      watching_ = true;
      start_idle();
      if (!m_.hall(hall::DROP_LEVER).value_or(true)) {  // known to be away, not just unknown
        lever_gone("the lever is already off");
      }
    });
}

void BigProblemScene::on_hall(int id, bool sees_magnet)
{
  if (id != hall::DROP_LEVER || sees_magnet || !watching_ || pulled_) {
    return;
  }
  lever_gone("the lever is no longer detected");
}

void BigProblemScene::lever_gone(const char * why)
{
  pulled_ = true;
  m_.cancel(nudge_timer_);
  RCLCPP_INFO(m_.logger(), "A Big Problem: %s, magnet off in %.1f s (hands off)", why,
    cfg_.magnet_off_delay_sec);
  m_.after(cfg_.magnet_off_delay_sec, [this] {
      RCLCPP_INFO(m_.logger(), "A Big Problem: magnet off, the lever falls");
      m_.magnet(MagnetPower::OFF);
      m_.sound_effect(ARM_FALL);  // on top of the idle clip
      // Sparks once the fall-off sound is over (effects have no "ended" callback, so its
      // length), then watching for the lever to go back. The Machine carries this into AUGHHH.
      m_.lever_off({SPARKS, REATTACHED, cfg_.arm_fall_sec, cfg_.reattach_watch_after_sec});
      m_.after(cfg_.release_delay_sec, [this] {m_.go_to(cfg_.next_scene);});
    });
}

void BigProblemScene::exit()
{
  stop_drop();  // never leave the ticking running into the next scene
}

Steps::Step BigProblemScene::drop_timer()
{
  return [this](Machine &, Steps::Next next) {
      if (!m_.countdown_running() || m_.countdown_remaining() <= cfg_.drop_to_sec) {
        RCLCPP_INFO(m_.logger(), "A Big Problem: timer already at or below %.0f s, no drop",
          cfg_.drop_to_sec);
        next();
        return;
      }
      drop_from_ = m_.countdown_remaining();
      drop_start_ = m_.now();
      drop_done_ = next;
      RCLCPP_INFO(m_.logger(), "A Big Problem: timer dropping from %.0f s to %.0f s",
        drop_from_, cfg_.drop_to_sec);
      m_.play(IDLE_FIXING, nullptr, true);
      m_.sound_loop(TICKING, 1.0f);
      ticking_ = true;
      drop_frame();
    };
}

void BigProblemScene::drop_frame()
{
  // Eases in: slow at first, then faster and faster, landing on drop_to_sec at drop_sec.
  double t = std::clamp((m_.now() - drop_start_) / cfg_.drop_sec, 0.0, 1.0);
  m_.countdown_set(drop_from_ - (drop_from_ - cfg_.drop_to_sec) * t * t);
  if (t < 1.0) {
    drop_timer_ = m_.after(cfg_.drop_frame_sec, [this] {drop_frame();});
    return;
  }
  RCLCPP_INFO(m_.logger(), "A Big Problem: timer at %.0f s", m_.countdown_remaining());
  drop_timer_ = -1;
  stop_drop();
  auto next = std::move(drop_done_);
  drop_done_ = nullptr;
  next();  // the fixing animation stays up until the next line replaces it
}

void BigProblemScene::stop_drop()
{
  m_.cancel(drop_timer_);
  drop_timer_ = -1;
  if (ticking_) {
    m_.sound_loop(TICKING, 0.0f);
    ticking_ = false;
  }
}

void BigProblemScene::start_idle()
{
  m_.play(IDLE, nullptr, true);
  if (!pulled_) {  // no more idle lines once the lever is gone
    schedule_nudge();
  }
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
  last_nudge_ = pick_other(NUDGES.size(), last_nudge_, m_.rng());
  m_.play(NUDGES[last_nudge_], [this] {start_idle();});
}

}  // namespace fun_core
