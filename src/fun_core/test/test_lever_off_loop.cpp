// Unit tests for the small lever (hall::DROP_LEVER) in A Big Problem and AUGHHH:
//   magnet at rest in every scene, FULL in A Big Problem; the lever only counts once he has said
//   to pull it; not detected -> 2 s -> magnet OFF and the fall-off sound; the sparks loop once
//   that sound is over; 1.5 s later it watches for the lever; put back -> sparks off, magnet
//   FULL for the rest of the scene, the reattached sound, "thanks".
// Also: Startup's power-on sound with its first video.
// Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <algorithm>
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

const std::string SPARKS_ON = "bp_electric_sparks on";
const std::string SPARKS_OFF = "bp_electric_sparks off";
const std::string ARM_FALL = "sfx_arm_fall";
const std::string REATTACHED = "sfx_lever_reattached";

// Default timing (BigProblemConfig): magnet cut 2.0 s after the lever is no longer detected, the
// next scene 0.3 s after the cut, sparks 1.41 s after the cut, watching 1.5 s after that.
const double CUT = 2.0;
const double SPARKS = CUT + 1.41;
const double WATCH = SPARKS + 1.5;

// Records clips, sound loops, sound effects and magnet levels, in order. Clips only end when
// the test calls end_clip().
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
  void matrix_pixels(const PixelGrid &) override {}
  void matrix_off() override {}
  void magnet(MagnetPower power) override
  {
    sent.push_back(
      power == MagnetPower::OFF ? "magnet off" :
      power == MagnetPower::REST ? "magnet rest" : "magnet full");
  }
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

class Lever : public ::testing::Test
{
protected:
  Lever()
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
    while (hw.time < t - 1e-9) {
      hw.time += 0.02;
      machine.tick();
    }
  }

  // The clip playing ends by itself.
  void end_clip()
  {
    auto ended = std::move(hw.clip_ended);
    hw.clip_ended = nullptr;
    ASSERT_TRUE(ended);
    ended();
    machine.tick();
  }

  // A Big Problem, through its lines, until he has said to pull the lever. Returns that time.
  double to_pull_the_lever()
  {
    go("big_problem");
    end_clip();  // "Now I don't mean to alarm you"
    run_to(hw.time + 0.6);
    end_clip();  // "Uh let me try fixing it" (no countdown running: no drop)
    run_to(hw.time + 0.6);
    end_clip();  // "Try pulling that small lever on the left"
    return hw.time;
  }

  bool sent(const std::string & what) const
  {
    return std::find(hw.sent.begin(), hw.sent.end(), what) != hw.sent.end();
  }

  // The magnet commands only.
  std::vector<std::string> magnet() const
  {
    std::vector<std::string> out;
    for (const auto & s : hw.sent) {
      if (s.rfind("magnet ", 0) == 0) {
        out.push_back(s);
      }
    }
    return out;
  }

  FakeHardware hw;
  Machine machine;
};

TEST_F(Lever, TheWholeSequence)
{
  machine.hall_input(hall::DROP_LEVER, true);
  to_pull_the_lever();
  EXPECT_EQ(magnet(), (std::vector<std::string>{"magnet full"}));  // from the start of the scene

  hw.sent.clear();
  const double t0 = hw.time;
  machine.hall_input(hall::DROP_LEVER, false);  // no longer detected
  run_to(t0 + CUT - 0.1);  // hands off the lever
  EXPECT_TRUE(hw.sent.empty());

  run_to(t0 + CUT + 0.02);  // the cut
  EXPECT_EQ(hw.sent, (std::vector<std::string>{"magnet off", ARM_FALL}));

  run_to(t0 + CUT + 0.4);
  EXPECT_EQ(machine.scene_name(), "aughhh");
  EXPECT_FALSE(sent(SPARKS_ON));  // the fall-off sound is still playing
  run_to(t0 + SPARKS + 0.04);
  EXPECT_TRUE(sent(SPARKS_ON));
  EXPECT_EQ(magnet(), (std::vector<std::string>{"magnet off"}));  // AUGHHH keeps it off

  machine.hall_input(hall::DROP_LEVER, true);   // put back too soon: ignored for now...
  machine.hall_input(hall::DROP_LEVER, false);  // ...and taken off again
  run_to(t0 + WATCH + 0.1);  // watching, the lever is away
  EXPECT_FALSE(sent(SPARKS_OFF));

  hw.sent.clear();
  machine.hall_input(hall::DROP_LEVER, true);  // put back
  EXPECT_EQ(hw.sent,
    (std::vector<std::string>{SPARKS_OFF, "magnet full", REATTACHED, "play ah_thanks"}));

  hw.sent.clear();
  end_clip();  // "thanks" ends: the next scene (not written here) puts the magnet back to rest
  machine.tick();
  EXPECT_EQ(magnet(), (std::vector<std::string>{"magnet rest"}));
}

TEST_F(Lever, PutBackBeforeTheWatchCountsWhenItBegins)
{
  machine.hall_input(hall::DROP_LEVER, true);
  const double t0 = to_pull_the_lever();
  machine.hall_input(hall::DROP_LEVER, false);
  run_to(t0 + SPARKS + 0.04);
  EXPECT_TRUE(sent(SPARKS_ON));

  hw.sent.clear();
  machine.hall_input(hall::DROP_LEVER, true);  // put back 0.5 s into the sparks
  run_to(t0 + SPARKS + 1.0);
  EXPECT_TRUE(hw.sent.empty());  // not watching yet
  run_to(t0 + WATCH + 0.04);     // the watch begins and it is still there
  EXPECT_EQ(hw.sent,
    (std::vector<std::string>{SPARKS_OFF, "magnet full", REATTACHED, "play ah_thanks"}));
}

TEST_F(Lever, IgnoredUntilHeSaysToPullIt)
{
  machine.hall_input(hall::DROP_LEVER, true);
  go("big_problem");
  machine.hall_input(hall::DROP_LEVER, false);  // pulled during the first line
  run_to(5.0);
  EXPECT_FALSE(sent("magnet off"));
  EXPECT_FALSE(sent(ARM_FALL));

  // Still away once he has said it: that counts as no longer detected
  end_clip();
  run_to(hw.time + 0.6);
  end_clip();
  run_to(hw.time + 0.6);
  end_clip();
  const double t0 = hw.time;
  run_to(t0 + CUT - 0.1);
  EXPECT_FALSE(sent("magnet off"));
  run_to(t0 + CUT + 0.02);
  EXPECT_TRUE(sent("magnet off"));
  EXPECT_TRUE(sent(ARM_FALL));
}

TEST_F(Lever, UnknownLeverDoesNotCount)
{
  to_pull_the_lever();  // no hall reading at all
  run_to(hw.time + 10.0);
  EXPECT_FALSE(sent("magnet off"));
  EXPECT_EQ(machine.scene_name(), "big_problem");
}

TEST_F(Lever, EveryOtherSceneRestsTheMagnet)
{
  go("quiet");
  go("big_problem");
  go("quiet");
  EXPECT_EQ(magnet(), (std::vector<std::string>{"magnet rest", "magnet full", "magnet rest"}));
}

TEST_F(Lever, ASceneThatDoesNotKeepItStopsTheSparks)
{
  machine.hall_input(hall::DROP_LEVER, true);
  const double t0 = to_pull_the_lever();
  machine.hall_input(hall::DROP_LEVER, false);
  run_to(t0 + SPARKS + 0.04);
  EXPECT_TRUE(sent(SPARKS_ON));

  hw.sent.clear();
  go("quiet");  // e.g. a restart, a skip, or AUGHHH giving up on the lever
  EXPECT_EQ(hw.sent, (std::vector<std::string>{"magnet rest", SPARKS_OFF}));
  machine.hall_input(hall::DROP_LEVER, true);  // nothing more happens
  run_to(t0 + WATCH + 1.0);
  EXPECT_EQ(hw.sent.size(), 2u);
}

TEST_F(Lever, LeavingBeforeTheSparksMeansNoSparks)
{
  machine.hall_input(hall::DROP_LEVER, true);
  const double t0 = to_pull_the_lever();
  machine.hall_input(hall::DROP_LEVER, false);
  run_to(t0 + CUT + 0.4);  // in AUGHHH, the fall-off sound still playing
  go("quiet");
  run_to(t0 + WATCH + 1.0);
  EXPECT_FALSE(sent(SPARKS_ON));
}

// Not the lever, but the same kind of sound: Startup starts the alarm and the countdown at once,
// and plays power-on (a sound effect) as the first video, the thank-you line, starts. The general
// music starts with it too (its fade-in: test_music).
TEST_F(Lever, StartupPlaysPowerOnWithTheFirstVideo)
{
  go("startup");
  EXPECT_EQ(hw.sent, (std::vector<std::string>{"play startup_alarm", "magnet rest"}));
  EXPECT_TRUE(machine.countdown_running());
  hw.sent.clear();
  run_to(6.1);  // alarm_sec
  ASSERT_GE(hw.sent.size(), 3u);
  EXPECT_EQ(
    std::vector<std::string>(hw.sent.begin(), hw.sent.begin() + 3),
    (std::vector<std::string>{"play startup_thanks", "sfx_power_on", "general_music on"}));
}

}  // namespace
}  // namespace fun_core
