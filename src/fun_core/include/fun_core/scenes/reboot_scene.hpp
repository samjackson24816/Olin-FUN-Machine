#pragma once
// Reboot: the landing pad. The brain always starts here (after a Pi boot, a hold-to-restart or a
// crash), and the machine can sit here quietly for as long as needed.
//   1. Everything goes quiet and dark: no clip, no sound, lights, matrix and strip off. The
//      magnet is left as it is (it holds the drop lever).
//   2. Only the spare button glows (dim white), to show the machine is ready.
//      The LED matrix shows a white bar at its left edge while the drop lever (Lever 2, left)
//      is in place, and one at its right edge while the punch lever (Lever 1, right) is in
//      place, as their hall sensors see them. It helps whoever resets the machine.
//   3. The spare button is pressed and let go: its light and the matrix go off and the show starts
//      (next_scene, which is the brain's start_scene parameter).
// It goes on the release, not the press, so holding spare for the restart (brain parameter
// restart_hold_sec) does not start the show first.

#include <string>

#include "fun_core/machine.hpp"
#include "fun_core/scene.hpp"

namespace fun_core
{

struct RebootConfig
{
  int spare_level = 40;               // the spare button's white glow, 0..255 (0 = off)
  std::string next_scene = "intro";   // set from the brain's start_scene parameter
};

class RebootScene : public Scene
{
public:
  RebootScene(Machine & machine, const RebootConfig & config);

  void enter() override;
  void on_button(int id, bool pressed) override;
  void on_hall(int id, bool sees_magnet) override;

private:
  void show_levers();  // the bars on the matrix, from the hall sensors

  RebootConfig cfg_;
  bool spare_down_ = false;  // the spare button was pressed during this scene
  bool done_ = false;
};

}  // namespace fun_core
