#include "fun_core/scenes/punch_scene.hpp"

#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * GUT = "pu_lever_on_right";     // "My gut is saying the big lever on the right..."
const char * IDLE = "pu_idle";              // loops while waiting for the lever
const char * HAH = "pu_did_it_get_you";     // "HAH! Did it get you? Really?"
const char * DOESNT_MATTER = "pu_doesnt_matter";  // "Actually doesn't really matter"
const std::vector<const char *> RAMBLES = {
  "pu_ramble_short",  // "I mean if I were trying to make an emergency shut off..."
  "pu_ramble_long",   // the same, longer: "...One big pull of the lever"
};
}  // namespace

PunchScene::PunchScene(Machine & machine, const PunchConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void PunchScene::enter()
{
  m_.keep_music();  // the general music from Startup plays on, through The Punch
  steps_.run({play(GUT)}, [this] {release();});
  if (cfg_.give_up_sec > 0.0) {
    m_.after(cfg_.give_up_sec, [this] {
        if (!done_) {
          RCLCPP_WARN(m_.logger(), "The Punch: no lever pull after %.0f s, going on", cfg_.give_up_sec);
          pulled();
        }
      });
  }
}

void PunchScene::exit()
{
  m_.button_led(btn::YES, 0, 0, 0);
  m_.button_led(btn::NO, 0, 0, 0);
}

void PunchScene::release()
{
  RCLCPP_INFO(m_.logger(), "The Punch: the lever is released, waiting for a pull");
  waiting_ = true;
  if (m_.hall(hall::PUNCH_LEVER) == false) {
    RCLCPP_INFO(m_.logger(), "The Punch: the lever is already pulled");
    lever_out_ = true;
    pulled();
    return;
  }
  ramble();  // he starts rambling straight away
}

void PunchScene::idle()
{
  m_.play(IDLE, nullptr, true);
  std::uniform_real_distribution<double> pause(cfg_.idle_min_sec, cfg_.idle_max_sec);
  m_.cancel(ramble_timer_);
  ramble_timer_ = m_.after(pause(m_.rng()), [this] {ramble();});
}

void PunchScene::ramble()
{
  last_ramble_ = pick_other(RAMBLES.size(), last_ramble_, m_.rng());
  m_.play(RAMBLES[last_ramble_], [this] {idle();});
}

void PunchScene::on_hall(int id, bool sees_magnet)
{
  if (id != hall::PUNCH_LEVER) {
    return;
  }
  if (sees_magnet) {
    if (lever_out_) {
      lever_out_ = false;
      retract();
    }
    return;
  }
  if (!waiting_ || done_) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "The Punch: lever pulled");
  lever_out_ = true;
  pulled();
}

void PunchScene::retract()
{
  RCLCPP_INFO(m_.logger(), "The Punch: the lever is back in place, the punch goes back");
  m_.cancel(punch_timer_);  // back before the punch even started: it does not go out
  m_.actuator(actuator::PUNCH, -cfg_.back_speed, cfg_.back_ms);
  retracting_ = true;
  m_.after(cfg_.back_ms / 1000.0, [this] {
      retracting_ = false;
      maybe_leave();
    });
}

void PunchScene::maybe_leave()
{
  if (!lines_done_ || retracting_) {
    return;
  }
  if (lever_out_) {
    // The lever must be back in place (and the punch back in) before the next scene.
    if (!waiting_for_lever_) {
      waiting_for_lever_ = true;
      RCLCPP_INFO(m_.logger(), "The Punch: waiting for the lever to be put back");
      m_.play(IDLE, nullptr, true);
    }
    return;
  }
  m_.go_to(cfg_.next_scene);
}

void PunchScene::pulled()
{
  if (lever_out_) {
    punch_timer_ = m_.after(cfg_.punch_delay_sec, [this] {
        RCLCPP_INFO(m_.logger(), "The Punch: punch!");
        m_.actuator(actuator::PUNCH, cfg_.release_speed, cfg_.release_ms);
      });
  }
  done_ = true;
  waiting_ = false;
  m_.cancel(ramble_timer_);
  steps_.cancel();
  // Cuts off the rambling (play replaces the clip playing): he goes quiet for hah_delay_sec, then
  // "HAH!".
  m_.play(IDLE, nullptr, true);
  steps_.run({
    wait(cfg_.hah_delay_sec),
    play(HAH),
    call([this] {
      m_.button_led(btn::YES, 0, 255, 0);
      m_.button_led(btn::NO, 255, 0, 0);
    }),
    wait(cfg_.buttons_sec),
    call([this] {
      m_.button_led(btn::YES, 0, 0, 0);
      m_.button_led(btn::NO, 0, 0, 0);
    }),
    play(DOESNT_MATTER),
  }, [this] {
      lines_done_ = true;
      maybe_leave();
    });
}

}  // namespace fun_core
