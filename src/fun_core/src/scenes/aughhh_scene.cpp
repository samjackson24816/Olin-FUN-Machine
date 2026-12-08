#include "fun_core/scenes/aughhh_scene.hpp"

#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * PUT_BACK = "ah_put_it_back";        // "AUGHHH Put it back! Put it back! Put it back!"
const char * IDLE = "ah_idle";                    // looping pain animation while the person hesitates
const char * THANKS = "ah_thanks";                // "whew, thanks"
const char * FORGET = "ah_forget";                // "Forget about the lever"
const std::vector<const char *> NUDGES = {
  "ah_nudge_why",          // "Ah why'd you do that?!"
  "ah_nudge_put_back_on",  // "put it back on"
};
}  // namespace

AughhhScene::AughhhScene(Machine & machine, const AughhhConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void AughhhScene::enter()
{
  // Not right away: the lever needs time to fall clear, or the magnet grabs it back.
  magnet_on_ = false;
  m_.after(cfg_.magnet_delay_sec, [this] {magnet_on();});
  lever_away_ = !m_.hall(hall::DROP_LEVER).value_or(true);

  steps_.run({play(PUT_BACK)}, [this] {start_idle();});

  std::uniform_real_distribution<double> patience(cfg_.give_up_min_sec, cfg_.give_up_max_sec);
  m_.after(patience(m_.rng()), [this] {
      if (!finished_) {
        RCLCPP_INFO(m_.logger(), "AUGHHH: no lever, giving up on it");
        finish(FORGET);
      }
    });
}

void AughhhScene::on_hall(int id, bool sees_magnet)
{
  if (id != hall::DROP_LEVER) {
    return;
  }
  if (!sees_magnet) {
    lever_away_ = true;
    return;
  }
  if (!lever_away_ || finished_) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "AUGHHH: the lever is back on");
  finish(THANKS);
}

void AughhhScene::start_idle()
{
  m_.play(IDLE, nullptr, true);
  schedule_nudge();
}

void AughhhScene::schedule_nudge()
{
  m_.cancel(nudge_timer_);
  std::uniform_real_distribution<double> pause(cfg_.nudge_min_sec, cfg_.nudge_max_sec);
  nudge_timer_ = m_.after(pause(m_.rng()), [this] {play_nudge();});
}

void AughhhScene::play_nudge()
{
  // A random idle line, never the same one twice in a row. Then the animation comes back.
  last_nudge_ = pick_other(NUDGES.size(), had_nudge_ ? last_nudge_ : NUDGES.size(), m_.rng());
  had_nudge_ = true;
  m_.play(NUDGES[last_nudge_], [this] {start_idle();});
}

void AughhhScene::magnet_on()
{
  if (!magnet_on_) {
    magnet_on_ = true;
    m_.magnet(true);  // back on, so the lever can grab it
  }
}

void AughhhScene::finish(const char * line)
{
  magnet_on();  // timers end with the scene, so make sure it is on before leaving
  finished_ = true;
  steps_.cancel();
  m_.cancel(nudge_timer_);
  m_.play(line, [this] {next();});  // replaces whatever is playing
}

void AughhhScene::next()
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
