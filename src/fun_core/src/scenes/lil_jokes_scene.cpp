#include "fun_core/scenes/lil_jokes_scene.hpp"

#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * LEAVES = "lj_bonus_content";  // "We made strides... bonus content" (walks off)
const char * BACKGROUND = "lj_background";  // the empty static background (a picture)
const char * COMES_BACK = "lj_no_more";     // walks back on: "no more content"
}  // namespace

LilJokesScene::LilJokesScene(Machine & machine, const LilJokesConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void LilJokesScene::enter()
{
  m_.strip(255, 255, 255);  // white; the matrix stays blank (off at the scene start)
  m_.button_leds_off();
  steps_.run({
    play(LEAVES),
    call([this] {m_.play(BACKGROUND, nullptr, true);}),  // stays up until he comes back
    wait(cfg_.away_sec),
    play(COMES_BACK),
  }, [this] {wait_for_spare();});
}

void LilJokesScene::wait_for_spare()
{
  waiting_for_spare_ = true;
  m_.stop_clip();  // every clip, the background picture too: the screen goes black
  m_.button_led(btn::SPARE, 255, 255, 255);
}

void LilJokesScene::on_button(int id, bool pressed)
{
  if (!pressed || id != btn::SPARE || !waiting_for_spare_ || done_) {
    return;
  }
  done_ = true;
  RCLCPP_INFO(m_.logger(), "Lil' Jokes: spare button pressed, starting over");
  m_.button_led(btn::SPARE, 0, 0, 0);
  m_.go_to(cfg_.next_scene);  // an unknown scene stops the show (Machine logs it)
}

}  // namespace fun_core
