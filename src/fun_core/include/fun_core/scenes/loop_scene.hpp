#pragma once
// Loop: ties the show together for now.
//   1. The LED matrix shows "END".
//   2. The spare button is pressed: back to the start, "press_button" (the big red button).

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"

namespace fun_core
{

class LoopScene : public Scene
{
public:
  explicit LoopScene(Machine & machine);

  void enter() override;
  void on_button(int id, bool pressed) override;

private:
  bool pressed_ = false;  // the spare button was pressed: the scene is ending
};

}  // namespace fun_core
