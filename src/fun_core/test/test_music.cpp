// Unit tests for the background music (Machine::music) and its use in Reconciliation:
//   fade in, duck under lines (held down through lines played back to back), fade back up,
//   fade out at a scene change unless kept, cut at once with music_stop(0), never more than a
//   few volume messages per fade; the sad music stops when the start button is pressed (and the
//   start sound still plays), the reconciliation loop starts after "What's your favorite
//   number?" and stays down through the whole number readback; the general music starts with
//   Startup's first video (not under the alarm), plays low and never ducks, carries on without a
//   restart through A Big Problem, AUGHHH, Dollar Eater, Armed Button and The Punch, and fades
//   out at Sliders chord.
// Run: colcon test --packages-select fun_core

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/machine.hpp"
#include "fun_core/scenes/armed_button_scene.hpp"
#include "fun_core/scenes/aughhh_scene.hpp"
#include "fun_core/scenes/big_problem_scene.hpp"
#include "fun_core/scenes/dollar_eater_scene.hpp"
#include "fun_core/scenes/punch_scene.hpp"
#include "fun_core/scenes/reconciliation_scene.hpp"
#include "fun_core/scenes/sliders_chord_scene.hpp"
#include "fun_core/scenes/startup_scene.hpp"
#include "rclcpp/logger.hpp"

namespace fun_core
{
namespace
{

// Records clips and every loop volume. Clips only end when the test calls end_clip().
class FakeHardware : public Hardware
{
public:
  struct Volume
  {
    double time;
    std::string clip;
    float volume;
  };

  double now_sec() override {return time;}
  rclcpp::Logger logger() override {return rclcpp::get_logger("test");}
  void play_clip(const std::string & clip_id, bool, std::function<void()> ended) override
  {
    clips.push_back(clip_id);
    clip_ended = std::move(ended);
  }
  void stop_clip() override {}
  void sound_loop(const std::string & clip_id, float volume) override
  {
    volumes.push_back({time, clip_id, volume});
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
  std::vector<std::string> clips;
  std::vector<Volume> volumes;
  std::function<void()> clip_ended;  // the last clip's
};

// Plays music in enter() (or keeps it), and lines when asked.
class MusicScene : public Scene
{
public:
  MusicScene(Machine & machine, std::string clip, bool keep)
  : Scene(machine), clip_(std::move(clip)), keep_(keep) {}
  void enter() override
  {
    if (keep_) {
      m_.keep_music();
    } else if (!clip_.empty()) {
      m_.music(clip_);
    }
  }

private:
  std::string clip_;
  bool keep_;
};

const std::string A = "music_a";
const std::string B = "music_b";
const float LOW = static_cast<float>(std::pow(10.0, -10.0 / 60.0));  // -10 dB, mpv's cubic volume

class Music : public ::testing::Test
{
protected:
  Music()
  : machine(hw, MachineConfig{}, 1)
  {
    machine.add_scene("a", [](Machine & m) {return std::make_unique<MusicScene>(m, A, false);});
    machine.add_scene("b", [](Machine & m) {return std::make_unique<MusicScene>(m, B, false);});
    machine.add_scene("keep", [](Machine & m) {return std::make_unique<MusicScene>(m, "", true);});
    machine.add_scene("quiet", [](Machine & m) {
        return std::make_unique<MusicScene>(m, "", false);
      });
    machine.add_scene("reconciliation", [](Machine & m) {
        return std::make_unique<ReconciliationScene>(m, ReconciliationConfig{});
      });
    machine.add_scene("lil_jokes", [](Machine & m) {
        return std::make_unique<MusicScene>(m, "", false);
      });
    machine.add_scene("startup", [](Machine & m) {
        return std::make_unique<StartupScene>(m, StartupConfig{});
      });
    machine.add_scene("big_problem", [](Machine & m) {
        return std::make_unique<BigProblemScene>(m, BigProblemConfig{});
      });
    machine.add_scene("aughhh", [](Machine & m) {
        return std::make_unique<AughhhScene>(m, AughhhConfig{});
      });
    machine.add_scene("dollar_eater", [](Machine & m) {
        return std::make_unique<DollarEaterScene>(m, DollarEaterConfig{});
      });
    machine.add_scene("armed_button", [](Machine & m) {
        return std::make_unique<ArmedButtonScene>(m, ArmedButtonConfig{});
      });
    machine.add_scene("punch", [](Machine & m) {
        return std::make_unique<PunchScene>(m, PunchConfig{});
      });
    machine.add_scene("sliders_chord", [](Machine & m) {
        return std::make_unique<SlidersChordScene>(m, SlidersChordConfig{});
      });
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

  // The clip playing ends by itself; its on_done runs on the next tick.
  void end_clip()
  {
    auto ended = std::move(hw.clip_ended);
    hw.clip_ended = nullptr;
    ASSERT_TRUE(ended);
    ended();
    hw.time += 0.02;
    machine.tick();
  }

  // The last volume sent for `clip` (-1 = none).
  float last(const std::string & clip) const
  {
    for (auto it = hw.volumes.rbegin(); it != hw.volumes.rend(); ++it) {
      if (it->clip == clip) {
        return it->volume;
      }
    }
    return -1.0f;
  }

  // The volumes sent for `clip` from time `from` on.
  std::vector<float> since(const std::string & clip, double from) const
  {
    std::vector<float> out;
    for (const auto & v : hw.volumes) {
      if (v.clip == clip && v.time >= from - 1e-9) {
        out.push_back(v.volume);
      }
    }
    return out;
  }

  FakeHardware hw;
  Machine machine;
};

TEST_F(Music, FadesInWithAFewMessages)
{
  go("a");
  ASSERT_FALSE(hw.volumes.empty());
  EXPECT_GT(hw.volumes.front().volume, 0.0f);  // starts silent, never 0 (that stops it)
  EXPECT_LT(hw.volumes.front().volume, 0.01f);
  run_to(0.5);
  EXPECT_GT(last(A), 0.3f);
  EXPECT_LT(last(A), 0.7f);
  run_to(1.2);
  EXPECT_FLOAT_EQ(last(A), 1.0f);
  EXPECT_LE(hw.volumes.size(), 20u);  // not a message every tick
  for (size_t i = 1; i < hw.volumes.size(); i++) {
    EXPECT_GE(hw.volumes[i].volume, hw.volumes[i - 1].volume);  // only up
  }
}

TEST_F(Music, DucksUnderALineAndComesBack)
{
  go("a");
  run_to(1.5);
  machine.play("line");
  run_to(1.7);  // 0.15 s fade down
  EXPECT_NEAR(last(A), LOW, 1e-4);
  run_to(3.0);  // still talking
  EXPECT_NEAR(last(A), LOW, 1e-4);
  end_clip();
  const double ended = hw.time;
  run_to(ended + 0.45);  // held down a moment after the line
  EXPECT_NEAR(last(A), LOW, 1e-4);
  run_to(ended + 0.5 + 0.35);  // then 0.3 s back up
  EXPECT_FLOAT_EQ(last(A), 1.0f);
  // A loop on screen (the idle clip) is not a line
  machine.play("idle", nullptr, true);
  run_to(hw.time + 1.0);
  EXPECT_FLOAT_EQ(last(A), 1.0f);
}

TEST_F(Music, HeldDownThroughLinesBackToBack)
{
  go("a");
  run_to(1.5);
  machine.play("word_1");
  run_to(2.0);
  const double down = hw.time;
  for (int i = 2; i <= 8; i++) {
    end_clip();
    run_to(hw.time + 0.1);  // a slow start for the next word (Steps starts it a tick later)
    machine.play("word_" + std::to_string(i));
    run_to(hw.time + 0.3);
  }
  for (float v : since(A, down)) {
    EXPECT_NEAR(v, LOW, 1e-4);  // never pumps back up between the words
  }
}

TEST_F(Music, FadesOutAtASceneChange)
{
  go("a");
  run_to(1.5);
  go("quiet");
  const double t = hw.time;
  EXPECT_FALSE(machine.music_playing());
  run_to(t + 0.3);
  EXPECT_GT(last(A), 0.0f);  // still fading
  run_to(t + 0.5);
  EXPECT_EQ(last(A), 0.0f);  // stopped
  const auto sent = hw.volumes.size();
  run_to(t + 2.0);
  EXPECT_EQ(hw.volumes.size(), sent);  // nothing more
}

TEST_F(Music, KeptIntoTheNextScene)
{
  go("a");
  run_to(1.5);
  go("keep");
  run_to(3.0);
  EXPECT_TRUE(machine.music_playing());
  EXPECT_FLOAT_EQ(last(A), 1.0f);
}

TEST_F(Music, AnotherClipCrossfades)
{
  go("a");
  run_to(1.5);
  go("b");
  run_to(3.0);
  EXPECT_EQ(last(A), 0.0f);
  EXPECT_FLOAT_EQ(last(B), 1.0f);
}

TEST_F(Music, StopNowCutsAtOnce)
{
  go("a");
  run_to(1.5);
  machine.music_stop(0.0);  // the restart
  EXPECT_EQ(last(A), 0.0f);
}

// RECONCILIATION

class Reconciliation : public Music
{
protected:
  // Enter, press the start button and finish the start sound and the intro line.
  void to_the_question()
  {
    go("reconciliation");
    run_to(2.0);
    machine.button_input(btn::START, true);
    end_clip();  // the start sound
    end_clip();  // "What's your favorite number?"
  }
};

TEST_F(Reconciliation, SadMusicUntilTheStartButton)
{
  go("reconciliation");
  run_to(2.0);
  EXPECT_FLOAT_EQ(last("rc_sad_music"), 1.0f);
  EXPECT_EQ(last("rc_music"), -1.0f);

  hw.clips.clear();
  const double press = hw.time;
  machine.button_input(btn::START, true);
  EXPECT_EQ(hw.clips, (std::vector<std::string>{"rc_start_sound"}));  // at once, not held up
  run_to(press + 0.12);
  EXPECT_EQ(last("rc_sad_music"), 0.0f);  // gone within 0.1 s
  EXPECT_EQ(last("rc_music"), -1.0f);  // not before he asks
}

TEST_F(Reconciliation, MusicFromTheQuestionDuckedThroughTheReadback)
{
  to_the_question();
  run_to(hw.time + 1.5);
  EXPECT_FLOAT_EQ(last("rc_music"), 1.0f);

  for (char key : std::string("12345")) {
    machine.key_input(key, true);
  }
  run_to(hw.time + 2.1);  // he answers 2 s after the last key
  ASSERT_FALSE(hw.clip_ended == nullptr);
  run_to(hw.time + 0.3);
  const double down = hw.time;
  // "No way!" and then twelve thousand three hundred forty five, word by word
  int lines = 0;
  while (hw.clips.back() != "rc_idle" && lines < 20) {
    run_to(hw.time + 0.4);
    end_clip();
    lines++;
  }
  EXPECT_GE(lines, 6);
  for (float v : since("rc_music", down)) {
    EXPECT_NEAR(v, LOW, 1e-4);  // down the whole time, no pumping between words
  }
  EXPECT_TRUE(machine.music_playing());

  run_to(hw.time + 2.0);  // on to lil_jokes: it fades out
  EXPECT_EQ(machine.scene_name(), "lil_jokes");
  EXPECT_EQ(last("rc_music"), 0.0f);
}

// --- The general music: Startup's first video through The Punch ---

const std::string GENERAL = "general_music";
const float GENERAL_LEVEL = static_cast<float>(StartupConfig{}.music_volume);

TEST_F(Music, GeneralMusicStartsWithTheFirstVideoNotUnderTheAlarm)
{
  go("startup");
  run_to(StartupConfig{}.alarm_sec - 0.1);
  EXPECT_FLOAT_EQ(last(GENERAL), -1.0f);  // nothing under the alarm
  run_to(StartupConfig{}.alarm_sec + 0.1);
  EXPECT_EQ(hw.clips.back(), "startup_thanks");
  ASSERT_GT(last(GENERAL), 0.0f);  // its mpv has started
  EXPECT_TRUE(machine.music_playing());
  run_to(hw.time + 2.0);
  EXPECT_FLOAT_EQ(last(GENERAL), GENERAL_LEVEL);  // faded in to its low level
}

TEST_F(Music, GeneralMusicIsNeverDucked)
{
  go("startup");
  run_to(StartupConfig{}.alarm_sec + 2.0);  // the thank-you line is still playing
  ASSERT_TRUE(machine.line_playing());
  EXPECT_FLOAT_EQ(last(GENERAL), GENERAL_LEVEL);
  machine.play("startup_thanks");  // another line: still no change
  const double t = hw.time;
  run_to(t + 1.0);
  EXPECT_TRUE(since(GENERAL, t).empty());
}

TEST_F(Music, GeneralMusicCarriesOnThroughThePunchThenFadesAtSlidersChord)
{
  go("startup");
  run_to(StartupConfig{}.alarm_sec + 2.0);
  const double t = hw.time;
  for (const char * scene : {"big_problem", "aughhh", "dollar_eater", "armed_button", "punch"}) {
    go(scene);
    run_to(hw.time + 1.0);
    EXPECT_EQ(machine.scene_name(), scene);
    EXPECT_TRUE(machine.music_playing()) << scene;
  }
  // Not one volume message since: no restart, no fade at any scene boundary
  EXPECT_TRUE(since(GENERAL, t).empty());
  EXPECT_FLOAT_EQ(last(GENERAL), GENERAL_LEVEL);

  go("sliders_chord");
  EXPECT_FALSE(machine.music_playing());
  run_to(hw.time + 1.0);
  EXPECT_FLOAT_EQ(last(GENERAL), 0.0f);  // faded out, its mpv stopped
}

TEST_F(Music, GeneralMusicStopsOnASkipElsewhere)
{
  go("startup");
  run_to(StartupConfig{}.alarm_sec + 2.0);
  go("big_problem");
  go("lil_jokes");  // e.g. a restart, or fail: any scene that does not keep it
  run_to(hw.time + 1.0);
  EXPECT_FLOAT_EQ(last(GENERAL), 0.0f);
}

}  // namespace
}  // namespace fun_core
