#pragma once
// FROM THE SCRIPT (Lil' Jokes): still a work in progress there. For now, built from the clips in
// clipped_footage/lil_jokes:
//   1. Voice line + video: "We made strides... bonus content" (he walks off screen).
//   2. The empty static background stays on screen for a pause.
//   3. He comes back on: "no more content".
//   4. The screen goes black and the spare button lights up white.
//   5. The spare button is pressed: its light goes off and the show starts over ("press_button",
//      the start of the show until the Intro scene is written).
//
// The spare button is also the brain's arrival button (parameter arrival_button), so the press
// that ends this scene also counts as "the person arrived" for the next one.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"
#include "fun_core/steps.hpp"

namespace fun_core
{

struct LilJokesConfig
{
  double away_sec = 3.0;  // how long the empty background shows before he comes back
  std::string next_scene = "press_button";  // the start of the show ("intro" once it is written)
};

class LilJokesScene : public Scene
{
public:
  LilJokesScene(Machine & machine, const LilJokesConfig & config);

  void enter() override;
  void on_button(int id, bool pressed) override;

private:
  void wait_for_spare();

  LilJokesConfig cfg_;
  Steps steps_;
  bool waiting_for_spare_ = false;
  bool done_ = false;
};

}  // namespace fun_core
