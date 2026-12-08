#include "fun_core/scenes/loop_scene.hpp"

#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
const char * START_SCENE = "press_button";  // the start of the show (big red button)
}  // namespace

LoopScene::LoopScene(Machine & machine)
: Scene(machine)
{
}

void LoopScene::enter()
{
  m_.matrix_text("END");  // red
  RCLCPP_INFO(m_.logger(), "Loop: press the spare button to start over");
}

void LoopScene::on_button(int id, bool pressed)
{
  if (id != btn::SPARE || !pressed || pressed_) {
    return;
  }
  pressed_ = true;
  RCLCPP_INFO(m_.logger(), "Loop: spare button pressed, back to the start");
  m_.go_to(START_SCENE);
}

}  // namespace fun_core
