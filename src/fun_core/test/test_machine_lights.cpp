// Unit tests for the scene-start rule: the LED strip, the lamps, the LED matrix and the screen
// text go off when a scene starts, except what its enter() sets or keeps.
// Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/machine.hpp"
#include "fun_core/scenes/lil_jokes_scene.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{
namespace
{

// Records the light and matrix commands the Machine sends, in order, and the screen text on its
// own (so the light tests need not list it). Clips never end.
class FakeHardware : public Hardware
{
public:
  double now_sec() override {return time;}
  rclcpp::Logger logger() override {return rclcpp::get_logger("test");}
  void play_clip(const std::string &, bool, std::function<void()>) override {}
  void stop_clip() override {}
  void sound_loop(const std::string &, float) override {}
  void sound_effect(const std::string &) override {}
  void button_led(int, int, int, int) override {}
  void lamp(int id, int value, int) override
  {
    sent.push_back("lamp " + std::to_string(id) + " " + std::to_string(value));
  }
  void strip(int r, int g, int b, StripMode, int) override
  {
    sent.push_back(
      "strip " + std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b));
  }
  void strip_range(int first, int count, int r, int g, int b) override
  {
    sent.push_back(
      "strip_range " + std::to_string(first) + " " + std::to_string(count) + " " +
      std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b));
  }
  void matrix_text(const std::string & text, int, int, int, MatrixLayout) override
  {
    sent.push_back("matrix " + text);
  }
  void matrix_countdown(double, int, int, int) override {sent.push_back("matrix countdown");}
  void matrix_bars(bool, bool, int, int, int) override {sent.push_back("matrix bars");}
  void matrix_pixels(const PixelGrid &) override {sent.push_back("matrix pixels");}
  void matrix_off() override {sent.push_back("matrix off");}
  void screen_text(const std::string & text) override {screen.push_back(text);}
  void magnet(MagnetPower) override {}
  void motor(int, int, int) override {}
  void actuator(int, int, int) override {}
  void solenoid(int) override {}
  void request_snapshot() override {}
  void presence_detection(bool) override {}

  double time = 0.0;
  std::vector<std::string> sent;
  std::vector<std::string> screen;  // every screen_text() call, in order
};

// A scene whose enter() is whatever the test wants.
class TestScene : public Scene
{
public:
  TestScene(Machine & machine, std::function<void(Machine &)> on_enter)
  : Scene(machine), on_enter_(std::move(on_enter)) {}
  void enter() override
  {
    if (on_enter_) {
      on_enter_(m_);
    }
  }

private:
  std::function<void(Machine &)> on_enter_;
};

const std::vector<std::string> ALL_OFF = {"strip 0 0 0", "lamp 0 0", "lamp 1 0", "matrix off"};

class MachineLights : public ::testing::Test
{
protected:
  MachineLights()
  : machine(hw, MachineConfig{}, 1)
  {
    add("quiet", nullptr);
    machine.add_scene("lil_jokes", [](Machine & m) {
        return std::make_unique<LilJokesScene>(m, LilJokesConfig{});
      });
  }

  void add(const std::string & name, std::function<void(Machine &)> on_enter)
  {
    machine.add_scene(name, [on_enter](Machine & m) {
        return std::make_unique<TestScene>(m, on_enter);
      });
  }

  // Go to `scene` and return what was sent while it started.
  std::vector<std::string> go(const std::string & scene)
  {
    hw.sent.clear();
    machine.go_to(scene);
    machine.tick();
    return hw.sent;
  }

  FakeHardware hw;
  Machine machine;
};

TEST_F(MachineLights, ASceneThatSetsNothingStartsDark)
{
  add("lit", [](Machine & m) {
      m.strip(255, 0, 0);
      m.lamp(lamp::BIG_RED, 200);
      m.matrix_text("HI");
    });
  go("lit");
  EXPECT_EQ(go("quiet"), ALL_OFF);
}

TEST_F(MachineLights, WhatEnterSetsIsNotSwitchedOffFirst)
{
  add("strip_only", [](Machine & m) {m.strip(0, 255, 0);});
  // Only the strip's own command: no "strip 0 0 0" before or after it (no flicker)
  EXPECT_EQ(go("strip_only"),
    (std::vector<std::string>{"strip 0 255 0", "lamp 0 0", "lamp 1 0", "matrix off"}));

  add("lamp_and_matrix", [](Machine & m) {
      m.lamp(lamp::START, 255, 2000);
      m.matrix_off();
    });
  EXPECT_EQ(go("lamp_and_matrix"),
    (std::vector<std::string>{"lamp 1 255", "matrix off", "strip 0 0 0", "lamp 0 0"}));
}

TEST_F(MachineLights, KeptLightsAreLeftAlone)
{
  add("keeps", [](Machine & m) {
      m.keep_strip();
      m.keep_lamp(lamp::BIG_RED);
      m.keep_matrix();
    });
  EXPECT_EQ(go("keeps"), (std::vector<std::string>{"lamp 1 0"}));
}

TEST_F(MachineLights, LightsSetLaterReplaceTheOffState)
{
  add("later", [](Machine & m) {m.after(1.0, [&m] {m.strip(1, 2, 3);});});
  EXPECT_EQ(go("later"), ALL_OFF);
  hw.sent.clear();
  hw.time = 1.0;
  machine.tick();
  EXPECT_EQ(hw.sent, (std::vector<std::string>{"strip 1 2 3"}));
}

TEST_F(MachineLights, TheCountdownCarriesOnAcrossScenes)
{
  add("starts_countdown", [](Machine & m) {m.countdown_start(600.0);});
  go("starts_countdown");
  hw.time = 10.0;
  // The matrix shows the countdown again instead of going off
  EXPECT_EQ(go("quiet"),
    (std::vector<std::string>{"strip 0 0 0", "lamp 0 0", "lamp 1 0", "matrix countdown"}));
  EXPECT_NEAR(machine.countdown_remaining(), 590.0, 1e-9);

  // A scene that puts something else on the matrix wins
  add("text", [](Machine & m) {m.matrix_text("END");});
  EXPECT_EQ(go("text"),
    (std::vector<std::string>{"matrix END", "strip 0 0 0", "lamp 0 0", "lamp 1 0"}));

  // Once stopped, the matrix goes off as usual
  machine.countdown_stop();
  EXPECT_EQ(go("quiet"), ALL_OFF);
}

TEST_F(MachineLights, StripRangeSetsTheStrip)
{
  // first..last inclusive becomes first + count; it counts as setting the strip (no "off")
  add("range", [](Machine & m) {m.strip_range(36, 46, 0, 255, 0);});
  EXPECT_EQ(go("range"),
    (std::vector<std::string>{"strip_range 36 11 0 255 0", "lamp 0 0", "lamp 1 0", "matrix off"}));

  // A backwards or negative range is ignored, so the strip goes off as usual
  add("bad_range", [](Machine & m) {
      m.strip_range(10, 9, 0, 255, 0);
      m.strip_range(-1, 5, 0, 255, 0);
    });
  EXPECT_EQ(go("bad_range"), ALL_OFF);
}

TEST_F(MachineLights, UnknownSceneStartsDark)
{
  add("lit", [](Machine & m) {m.strip(255, 0, 0);});
  go("lit");
  EXPECT_EQ(go("not_written"), ALL_OFF);
}

TEST_F(MachineLights, LilJokesHasAWhiteStripAndABlankMatrix)
{
  add("lit", [](Machine & m) {
      m.strip(0, 0, 255);
      m.matrix_text("STATUS :(");
      m.lamp(lamp::START, 255);
    });
  go("lit");
  EXPECT_EQ(go("lil_jokes"),
    (std::vector<std::string>{"strip 255 255 255", "lamp 0 0", "lamp 1 0", "matrix off"}));
}

TEST_F(MachineLights, ScreenTextIsClearedWhenTheSceneChanges)
{
  // The very first scene clears it: an earlier brain may have left text up
  go("quiet");
  EXPECT_EQ(hw.screen, (std::vector<std::string>{""}));

  // Text shown later in a scene (a timer) is cleared by the next scene
  add("pointer", [](Machine & m) {m.after(5.0, [&m] {m.screen_text("Sliders");});});
  hw.screen.clear();
  go("pointer");
  EXPECT_TRUE(hw.screen.empty());  // nothing up, so nothing to clear
  hw.time = 5.0;
  machine.tick();
  EXPECT_EQ(hw.screen, (std::vector<std::string>{"Sliders"}));
  hw.screen.clear();
  go("quiet");
  EXPECT_EQ(hw.screen, (std::vector<std::string>{""}));

  // A scene leaving before its timer fires never shows it
  hw.screen.clear();
  hw.time = 10.0;
  go("pointer");
  go("quiet");
  hw.time = 20.0;
  machine.tick();
  EXPECT_TRUE(hw.screen.empty());
}

TEST_F(MachineLights, ScreenTextSetOrKeptInEnterStays)
{
  add("says_hi", [](Machine & m) {m.screen_text("Hi");});
  go("says_hi");
  // No clear before or after it (no flicker), and a repeat is not sent again
  add("says_hi_again", [](Machine & m) {m.screen_text("Hi");});
  hw.screen.clear();
  go("says_hi_again");
  EXPECT_TRUE(hw.screen.empty());

  add("keeps", [](Machine & m) {m.keep_screen_text();});
  go("keeps");
  EXPECT_TRUE(hw.screen.empty());

  go("quiet");
  EXPECT_EQ(hw.screen, (std::vector<std::string>{""}));
}

}  // namespace
}  // namespace fun_core
