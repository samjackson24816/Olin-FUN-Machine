#include "fun_core/scenes/strip_scenes.hpp"

namespace fun_core
{

namespace
{
constexpr int YES_BUTTON = 0;
constexpr int NO_BUTTON = 1;
constexpr int BIG_RED_BUTTON = 4;
constexpr double STARTUP_CHASE_SEC = 3.0;
}  // namespace

void PressTheButtonScene::enter()
{
  m_.strip(0, 0, 0);
}

void PressTheButtonScene::on_button(int id, bool pressed)
{
  if (id == BIG_RED_BUTTON && pressed) {
    m_.go_to("startup_sequence");
  }
}

void StartupSequenceScene::enter()
{
  // The Teensy advances the two-on, two-off marquee between frames.
  m_.strip(255, 160, 40, StripMode::CHASE);
  chase_until_ = m_.now_sec() + STARTUP_CHASE_SEC;
}

void StartupSequenceScene::tick()
{
  if (m_.now_sec() >= chase_until_) {
    m_.strip(255, 255, 255);
    m_.go_to("a_big_problem");
  }
}

void DollarEaterScene::on_button(int id, bool pressed)
{
  if (!pressed || accepted_) {
    return;
  }
  if (id == YES_BUTTON) {
    accepted_ = true;
    m_.strip(0, 255, 0);
  } else if (id == NO_BUTTON) {
    m_.go_to("armed_button");
  }
}

}  // namespace fun_core
