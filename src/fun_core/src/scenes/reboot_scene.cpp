#include "fun_core/scenes/reboot_scene.hpp"

#include "rclcpp/logging.hpp"

namespace fun_core
{

RebootScene::RebootScene(Machine & machine, const RebootConfig & config)
: Scene(machine), cfg_(config)
{
}

void RebootScene::enter()
{
  m_.stop_clip();
  m_.button_leds_off();
  for (int i = 0; i < lamp::COUNT; i++) {
    m_.lamp(i, 0);
  }
  m_.strip(0, 0, 0);
  m_.countdown_clear();
  show_levers();
  const int w = cfg_.spare_level;
  m_.button_led(btn::SPARE, w, w, w);
  RCLCPP_INFO(
    m_.logger(), "Reboot: waiting. Press the spare button to start the show (\"%s\")",
    cfg_.next_scene.c_str());
}

void RebootScene::on_button(int id, bool pressed)
{
  if (id != btn::SPARE || done_) {
    return;
  }
  if (pressed) {
    spare_down_ = true;  // a press that began before this scene does not count
    return;
  }
  if (!spare_down_) {
    return;
  }
  done_ = true;
  RCLCPP_INFO(m_.logger(), "Reboot: spare button pressed, starting the show");
  m_.button_led(btn::SPARE, 0, 0, 0);
  m_.matrix_off();
  m_.go_to(cfg_.next_scene);  // an unknown scene stops the show (Machine logs it)
}

void RebootScene::on_hall(int /*id*/, bool /*sees_magnet*/)
{
  if (!done_) {
    show_levers();
  }
}

void RebootScene::show_levers()
{
  // Unknown (no reading yet) counts as not in place.
  m_.matrix_bars(
    m_.hall(hall::DROP_LEVER).value_or(false), m_.hall(hall::PUNCH_LEVER).value_or(false));
}

}  // namespace fun_core
