// Unit tests for the ship/shore switch (Machine::ship_shore_input): SHIP loops the high tone,
// SHORE the low one, OFF stops it, a new position swaps it at once, and scene changes leave it
// alone.
// Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/machine.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{
namespace
{

// Records sound loops only.
class FakeHardware : public Hardware
{
public:
  double now_sec() override {return time;}
  rclcpp::Logger logger() override {return rclcpp::get_logger("test");}
  void play_clip(const std::string &, bool, std::function<void()>) override {}
  void stop_clip() override {}
  void sound_loop(const std::string & clip_id, float volume) override
  {
    sent.push_back(clip_id + (volume >= 1.0f ? " full" : volume > 0.0f ? " on" : " off"));
  }
  void sound_effect(const std::string &) override {}
  void button_led(int, int, int, int) override {}
  void lamp(int, int, int) override {}
  void strip(int, int, int, StripMode, int) override {}
  void strip_range(int, int, int, int, int) override {}
  void matrix_text(const std::string &, int, int, int, MatrixLayout) override {}
  void matrix_countdown(double, int, int, int) override {}
  void matrix_bars(bool, bool, int, int, int) override {}
  void matrix_pixels(const PixelGrid &) override {}
  void matrix_off() override {}
  void magnet(MagnetPower) override {}
  void motor(int, int, int) override {}
  void actuator(int, int, int) override {}
  void solenoid(int) override {}
  void request_snapshot() override {}
  void presence_detection(bool) override {}
  void screen_text(const std::string &) override {}

  double time = 0.0;
  std::vector<std::string> sent;
};

// A scene with its own loop, to check the tone and the scene's loops leave each other alone.
class LoopingScene : public Scene
{
public:
  explicit LoopingScene(Machine & machine)
  : Scene(machine) {}
  void enter() override {m_.sound_loop("scene_loop", 0.5f);}
  void exit() override {m_.sound_loop("scene_loop", 0.0f);}
};

class ShipShore : public ::testing::Test
{
protected:
  ShipShore()
  : machine(hw, MachineConfig{}, 1)
  {
    machine.add_scene("a", [](Machine & m) {return std::make_unique<LoopingScene>(m);});
    machine.add_scene("b", [](Machine & m) {return std::make_unique<LoopingScene>(m);});
  }

  void go(const std::string & scene)
  {
    machine.go_to(scene);
    machine.tick();
  }

  void run_to(double t)
  {
    while (hw.time < t - 1e-9) {
      hw.time += 0.02;
      machine.tick();
    }
  }

  // What was sent since the last call.
  std::vector<std::string> sent()
  {
    std::vector<std::string> out;
    out.swap(hw.sent);
    return out;
  }

  using V = std::vector<std::string>;
  FakeHardware hw;
  Machine machine;
};

TEST_F(ShipShore, ShipLoopsTheHighToneAtFullVolume)
{
  go("a");
  sent();
  machine.ship_shore_input(ship_shore::SHIP);
  EXPECT_EQ(sent(), (V{"ship_tone full"}));
  EXPECT_EQ(machine.ship_shore(), ship_shore::SHIP);
}

TEST_F(ShipShore, ShoreLoopsTheLowTone)
{
  machine.ship_shore_input(ship_shore::SHORE);  // works before any scene, too
  EXPECT_EQ(sent(), (V{"shore_tone full"}));
}

TEST_F(ShipShore, OffStopsTheTone)
{
  machine.ship_shore_input(ship_shore::SHIP);
  sent();
  machine.ship_shore_input(ship_shore::OFF);
  EXPECT_EQ(sent(), (V{"ship_tone off"}));
  run_to(10.0);
  EXPECT_EQ(sent(), V{});  // nothing more while off
}

TEST_F(ShipShore, ShipToShoreSwapsAtOnce)
{
  machine.ship_shore_input(ship_shore::SHIP);
  sent();
  machine.ship_shore_input(ship_shore::SHORE);
  EXPECT_EQ(sent(), (V{"ship_tone off", "shore_tone full"}));
  machine.ship_shore_input(ship_shore::SHIP);
  EXPECT_EQ(sent(), (V{"shore_tone off", "ship_tone full"}));
}

TEST_F(ShipShore, RepeatsAndUnknownValues)
{
  machine.ship_shore_input(ship_shore::SHIP);
  sent();
  machine.ship_shore_input(ship_shore::SHIP);  // a snapshot repeats the position
  EXPECT_EQ(sent(), V{});
  machine.ship_shore_input(7);  // unknown = OFF
  EXPECT_EQ(sent(), (V{"ship_tone off"}));
}

TEST_F(ShipShore, SurvivesSceneChangesAndIsSentAgain)
{
  go("a");
  machine.ship_shore_input(ship_shore::SHIP);
  sent();
  go("b");
  go("a");
  for (const std::string & s : sent()) {
    EXPECT_EQ(s.rfind("ship_tone", 0), std::string::npos) << s;  // scene changes leave it alone
  }
  // Sent again every 2 s while on, in case the sound player (re)started.
  run_to(5.0);
  const V again = sent();
  EXPECT_EQ(std::count(again.begin(), again.end(), "ship_tone full"), 2);
  EXPECT_EQ(std::count(again.begin(), again.end(), "ship_tone off"), 0);
}

}  // namespace
}  // namespace fun_core
