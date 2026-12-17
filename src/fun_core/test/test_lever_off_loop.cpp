// Unit tests for the lever-off loop (the electric sparks): A Big Problem starts it when the small
// lever comes off, at any time from the start of the scene; it carries on into AUGHHH and stops
// when the lever is back, or when a scene that does not keep it starts. The arm-fall sound plays
// with it. Also: Startup's power-on sound before the alarm.
// Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/machine.hpp"
#include "fun_core/scenes/aughhh_scene.hpp"
#include "fun_core/scenes/big_problem_scene.hpp"
#include "fun_core/scenes/startup_scene.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{
namespace
{

const char * SPARKS = "bp_electric_sparks";
const char * ARM_FALL = "sfx_arm_fall";

// Records clips, sound loops, sound effects and magnet commands, in order. Clips only end when
// the test calls clip_ended.
class FakeHardware : public Hardware
{
public:
  double now_sec() override {return time;}
  rclcpp::Logger logger() override {return rclcpp::get_logger("test");}
  void play_clip(const std::string & clip_id, bool, std::function<void()> ended) override
  {
    sent.push_back("play " + clip_id);
    clip_ended = std::move(ended);
  }
  void stop_clip() override {}
  void sound_loop(const std::string & clip_id, float volume) override
  {
    sent.push_back(clip_id + (volume > 0.0f ? " on" : " off"));
  }
  void sound_effect(const std::string & clip_id) override {sent.push_back(clip_id);}
  void button_led(int, int, int, int) override {}
  void lamp(int, int, int) override {}
  void strip(int, int, int, StripMode, int) override {}
  void strip_range(int, int, int, int, int) override {}
  void matrix_text(const std::string &, int, int, int, MatrixLayout) override {}
  void matrix_countdown(double, int, int, int) override {}
  void matrix_bars(bool, bool, int, int, int) override {}
  void matrix_off() override {}
  void magnet(bool on) override {sent.push_back(on ? "magnet on" : "magnet off");}
  void motor(int, int, int) override {}
  void actuator(int, int, int) override {}
  void solenoid(int) override {}
  void request_snapshot() override {}
  void presence_detection(bool) override {}
  void screen_text(const std::string &) override {}

  double time = 0.0;
  std::vector<std::string> sent;
  std::function<void()> clip_ended;  // the last clip's
};

class QuietScene : public Scene
{
public:
  explicit QuietScene(Machine & machine)
  : Scene(machine) {}
  void enter() override {}
};

class LeverOffLoop : public ::testing::Test
{
protected:
  LeverOffLoop()
  : machine(hw, MachineConfig{}, 1)
  {
    machine.add_scene("big_problem", [](Machine & m) {
        return std::make_unique<BigProblemScene>(m, BigProblemConfig{});
      });
    machine.add_scene("aughhh", [](Machine & m) {
        return std::make_unique<AughhhScene>(m, AughhhConfig{});
      });
    machine.add_scene("startup", [](Machine & m) {
        return std::make_unique<StartupScene>(m, StartupConfig{});
      });
    machine.add_scene("quiet", [](Machine & m) {return std::make_unique<QuietScene>(m);});
  }

  void go(const std::string & scene)
  {
    machine.go_to(scene);
    machine.tick();
  }

  // Move the clock to `t`, one 20 ms tick at a time.
  void run_to(double t)
  {
    while (hw.time < t) {
      hw.time += 0.02;
      machine.tick();
    }
  }

  // The sound loop commands only.
  std::vector<std::string> loops() const
  {
    std::vector<std::string> out;
    for (const auto & s : hw.sent) {
      if (s.rfind(SPARKS, 0) == 0) {
        out.push_back(s);
      }
    }
    return out;
  }

  FakeHardware hw;
  Machine machine;
};

TEST_F(LeverOffLoop, PulledDuringTheLinesSparksUntilBackInAughhh)
{
  machine.hall_input(hall::DROP_LEVER, true);
  go("big_problem");
  run_to(1.0);  // still on the first line
  hw.sent.clear();

  machine.hall_input(hall::DROP_LEVER, false);  // comes off before anyone asked
  EXPECT_EQ(hw.sent, (std::vector<std::string>{ARM_FALL, std::string(SPARKS) + " on"}));
  EXPECT_TRUE(machine.lever_off_loop_playing());

  run_to(1.0 + 2.5 + 0.1);  // magnet_off_delay_sec
  EXPECT_EQ(hw.sent.back(), "magnet off");  // no second fall sound: it already fell
  run_to(1.0 + 2.5 + 0.3 + 0.1);  // release_delay_sec
  EXPECT_EQ(machine.scene_name(), "aughhh");
  EXPECT_TRUE(machine.lever_off_loop_playing());  // kept across the scene change
  EXPECT_EQ(loops(), (std::vector<std::string>{std::string(SPARKS) + " on"}));

  machine.hall_input(hall::DROP_LEVER, true);  // put back
  EXPECT_FALSE(machine.lever_off_loop_playing());
  EXPECT_EQ(loops(),
    (std::vector<std::string>{std::string(SPARKS) + " on", std::string(SPARKS) + " off"}));
}

TEST_F(LeverOffLoop, AlreadyOffAtTheStartCounts)
{
  machine.hall_input(hall::DROP_LEVER, false);
  go("big_problem");
  EXPECT_EQ(loops(), (std::vector<std::string>{std::string(SPARKS) + " on"}));
  run_to(3.0);
  EXPECT_EQ(machine.scene_name(), "aughhh");
}

TEST_F(LeverOffLoop, UnknownLeverAtTheStartDoesNotCount)
{
  go("big_problem");  // no hall reading yet
  run_to(5.0);
  EXPECT_TRUE(loops().empty());
  EXPECT_EQ(machine.scene_name(), "big_problem");
}

TEST_F(LeverOffLoop, BackDuringTheWaitStopsThenTheFallStartsItAgain)
{
  machine.hall_input(hall::DROP_LEVER, true);
  go("big_problem");
  machine.hall_input(hall::DROP_LEVER, false);  // pulled
  machine.hall_input(hall::DROP_LEVER, true);   // let go: springs back onto the magnet
  EXPECT_FALSE(machine.lever_off_loop_playing());
  hw.sent.clear();
  run_to(2.6);  // magnet off: it falls now
  EXPECT_EQ(hw.sent,
    (std::vector<std::string>{"magnet off", ARM_FALL, std::string(SPARKS) + " on"}));
  EXPECT_TRUE(machine.lever_off_loop_playing());
  // The sensor still reading it for a moment does not stop it; only away, then back.
  machine.hall_input(hall::DROP_LEVER, true);
  EXPECT_TRUE(machine.lever_off_loop_playing());
  machine.hall_input(hall::DROP_LEVER, false);
  machine.hall_input(hall::DROP_LEVER, true);
  EXPECT_FALSE(machine.lever_off_loop_playing());
}

TEST_F(LeverOffLoop, ASceneThatDoesNotKeepItStopsIt)
{
  machine.hall_input(hall::DROP_LEVER, true);
  go("big_problem");
  machine.hall_input(hall::DROP_LEVER, false);
  go("quiet");  // e.g. a restart, a skip, or AUGHHH giving up on the lever
  EXPECT_FALSE(machine.lever_off_loop_playing());
  EXPECT_EQ(loops(),
    (std::vector<std::string>{std::string(SPARKS) + " on", std::string(SPARKS) + " off"}));
  machine.hall_input(hall::DROP_LEVER, true);  // nothing more to stop
  EXPECT_EQ(loops().size(), 2u);
}

// Not the lever, but the same kind of sound: Startup plays power-on before the alarm.
TEST_F(LeverOffLoop, StartupPlaysPowerOnThenTheAlarm)
{
  go("startup");
  EXPECT_EQ(hw.sent, (std::vector<std::string>{"play startup_power_on"}));
  EXPECT_FALSE(machine.countdown_running());
  hw.sent.clear();
  hw.clip_ended();  // the power-on sound ends
  run_to(0.1);
  EXPECT_EQ(hw.sent.front(), "play startup_alarm");
  EXPECT_TRUE(machine.countdown_running());
  hw.sent.clear();
  run_to(3.5);  // the fallback timer does not start it a second time
  for (const auto & s : hw.sent) {
    EXPECT_NE(s, "play startup_alarm");
  }
}

TEST_F(LeverOffLoop, StartupAlarmStartsEvenIfPowerOnHangs)
{
  go("startup");
  run_to(2.9);
  EXPECT_FALSE(machine.countdown_running());
  run_to(3.1);  // power_on_max_sec
  EXPECT_TRUE(machine.countdown_running());
}

}  // namespace
}  // namespace fun_core
