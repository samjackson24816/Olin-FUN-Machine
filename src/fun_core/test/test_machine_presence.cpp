// Unit tests for when the Machine turns the camera's person detection on and off, and for the
// presence a scene sees when it starts. Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/machine.hpp"
#include "fun_core/scenes/intro_scene.hpp"
#include "fun_core/scenes/press_button_scene.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{
namespace
{

// Records what the Machine sends. Clips never end by themselves.
class FakeHardware : public Hardware
{
public:
  double now_sec() override {return time;}
  rclcpp::Logger logger() override {return rclcpp::get_logger("test");}
  void play_clip(const std::string & clip_id, bool, std::function<void()>) override
  {
    clips.push_back(clip_id);
  }
  void stop_clip() override {}
  void sound_loop(const std::string &, float) override {}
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
  void screen_text(const std::string &) override {}
  void magnet(MagnetPower) override {}
  void motor(int, int, int) override {}
  void actuator(int, int, int) override {}
  void solenoid(int) override {}
  void request_snapshot() override {}
  void presence_detection(bool on) override {detection.push_back(on);}

  double time = 0.0;
  std::vector<std::string> clips;
  std::vector<bool> detection;  // every call, in order
};

// A scene that does not use presence, like most of the show.
class QuietScene : public Scene
{
public:
  using Scene::Scene;
  void enter() override {}
};

class MachinePresence : public ::testing::Test
{
protected:
  MachinePresence()
  : machine(hw, MachineConfig{}, 1)
  {
    machine.add_scene("quiet", [](Machine & m) {return std::make_unique<QuietScene>(m);});
    machine.add_scene("intro", [](Machine & m) {
        return std::make_unique<IntroScene>(m, IntroConfig{});
      });
    machine.add_scene("press_button", [](Machine & m) {
        return std::make_unique<PressButtonScene>(m, PressButtonConfig{});
      });
  }

  void go(const std::string & scene)
  {
    machine.go_to(scene);
    machine.tick();
  }

  FakeHardware hw;
  Machine machine;
};

TEST_F(MachinePresence, OnOnlyInTheScenesThatUseIt)
{
  go("quiet");
  EXPECT_EQ(hw.detection, (std::vector<bool>{false}));
  go("intro");
  EXPECT_EQ(hw.detection, (std::vector<bool>{false, true}));
  go("press_button");  // still on: not sent again
  go("intro");
  EXPECT_EQ(hw.detection, (std::vector<bool>{false, true}));
  go("quiet");
  go("quiet");
  EXPECT_EQ(hw.detection, (std::vector<bool>{false, true, false}));
}

TEST_F(MachinePresence, UnknownSceneTurnsItOff)
{
  go("intro");
  go("not_written");
  EXPECT_EQ(hw.detection, (std::vector<bool>{true, false}));
}

TEST_F(MachinePresence, PresenceStaysBetweenScenesThatUseIt)
{
  go("intro");
  machine.presence_input(presence::AT_MACHINE);
  machine.tick();  // Intro goes on to press_button
  EXPECT_EQ(machine.scene_name(), "press_button");
  EXPECT_EQ(machine.presence(), presence::AT_MACHINE);

  // Press the Button knew the person was there, so leaving is noticed
  machine.presence_input(presence::NOBODY);
  ASSERT_FALSE(hw.clips.empty());
  EXPECT_EQ(hw.clips.back(), "pb_dont_leave");
}

TEST_F(MachinePresence, NoStalePresenceAfterASceneWithoutIt)
{
  go("intro");
  machine.presence_input(presence::AT_MACHINE);
  machine.tick();
  EXPECT_EQ(machine.scene_name(), "press_button");

  go("quiet");  // e.g. the rest of the show
  EXPECT_EQ(machine.presence(), presence::NOBODY);

  go("intro");  // waits for someone instead of going straight on to press_button
  machine.tick();
  EXPECT_EQ(machine.scene_name(), "intro");
}

TEST_F(MachinePresence, PresenceSetByHandBeforeTheSceneStillCounts)
{
  // The dashboard or the arrival button, while a scene without presence runs
  go("quiet");
  machine.presence_input(presence::AT_MACHINE);
  go("intro");
  machine.tick();
  EXPECT_EQ(machine.scene_name(), "press_button");
}

}  // namespace
}  // namespace fun_core
