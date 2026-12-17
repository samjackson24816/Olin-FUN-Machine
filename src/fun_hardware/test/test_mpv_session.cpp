// Tests for MpvSession's start watchdog, with a fake mpv (test/fake_mpv.py) that takes the
// first N loads and never starts them, and for the pause at the end of a sound.

#include <gtest/gtest.h>

#include <unistd.h>

#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "fun_hardware/mpv_session.hpp"

using fun_hardware::MpvSession;
using Event = MpvSession::Event;
using namespace std::chrono_literals;

namespace
{

std::unique_ptr<MpvSession> start_fake(int stall)
{
  static int count = 0;
  const std::string socket =
    "/tmp/fun_test_mpv_" + std::to_string(getpid()) + "_" + std::to_string(count++) + ".sock";
  std::string error;
  auto session = MpvSession::start(
    {"python3", FAKE_MPV, "--stall=" + std::to_string(stall), "--input-ipc-server=" + socket},
    socket, MpvSession::End::SOUND_PLAYED, error);
  EXPECT_TRUE(session) << error;
  if (session) {
    session->set_start_timeout(0.3);
  }
  return session;
}

// Polls for `time` and returns every event.
std::vector<Event> poll_for(MpvSession & session, std::chrono::milliseconds time)
{
  std::vector<Event> all;
  const auto end = std::chrono::steady_clock::now() + time;
  while (std::chrono::steady_clock::now() < end) {
    for (const auto & e : session.poll()) {
      all.push_back(e);
    }
    std::this_thread::sleep_for(5ms);
  }
  return all;
}

// A fake mpv whose every file ends at once (--eof), logging the commands it gets to `log`.
std::unique_ptr<MpvSession> start_fake_eof(const std::string & log)
{
  static int count = 0;
  const std::string socket =
    "/tmp/fun_test_mpv_eof_" + std::to_string(getpid()) + "_" + std::to_string(count++) + ".sock";
  std::string error;
  auto session = MpvSession::start(
    {"python3", FAKE_MPV, "--eof", "--log=" + log, "--input-ipc-server=" + socket},
    socket, MpvSession::End::SOUND_PLAYED, error);
  EXPECT_TRUE(session) << error;
  return session;
}

// The commands the fake mpv got, one per line.
std::vector<std::string> read_lines(const std::string & path)
{
  std::vector<std::string> lines;
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    lines.push_back(line);
  }
  return lines;
}

bool is_pause(const std::string & line, bool on)
{
  return line.find(std::string(R"("pause",)") + (on ? "true" : "false")) != std::string::npos;
}

int count(const std::vector<Event> & events, Event::Type type, int token)
{
  int n = 0;
  for (const auto & e : events) {
    n += e.type == type && e.token == token;
  }
  return n;
}

}  // namespace

TEST(MpvSessionStart, PlaysWithoutReload)
{
  auto s = start_fake(0);
  ASSERT_TRUE(s);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 1500ms);
  EXPECT_EQ(count(events, Event::Type::PLAYING, token), 1);
  EXPECT_EQ(count(events, Event::Type::RELOADED, token), 0);
  EXPECT_EQ(count(events, Event::Type::ENDED, token), 0);
}

TEST(MpvSessionStart, ReloadsAStalledLoadOnce)
{
  auto s = start_fake(1);
  ASSERT_TRUE(s);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 1500ms);
  EXPECT_EQ(count(events, Event::Type::RELOADED, token), 1);
  EXPECT_EQ(count(events, Event::Type::PLAYING, token), 1);
  EXPECT_EQ(count(events, Event::Type::ENDED, token), 0);
}

TEST(MpvSessionStart, GivesUpAfterTheReload)
{
  auto s = start_fake(2);
  ASSERT_TRUE(s);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 1500ms);
  EXPECT_EQ(count(events, Event::Type::RELOADED, token), 1);
  EXPECT_EQ(count(events, Event::Type::PLAYING, token), 0);
  ASSERT_EQ(count(events, Event::Type::ENDED, token), 1);
  for (const auto & e : events) {
    if (e.type == Event::Type::ENDED) {
      EXPECT_EQ(e.reason, "no-start");
    }
  }
}

TEST(MpvSessionStart, NoReloadOnceReplaced)
{
  auto s = start_fake(1);
  ASSERT_TRUE(s);
  const int stalled = s->load("/x/a.wav", false);
  poll_for(*s, 100ms);
  const int next = s->load("/x/b.wav", false);  // replaces it before the timeout
  const auto events = poll_for(*s, 1500ms);
  EXPECT_EQ(count(events, Event::Type::RELOADED, stalled), 0);
  EXPECT_EQ(count(events, Event::Type::ENDED, stalled), 0);
  EXPECT_EQ(count(events, Event::Type::PLAYING, next), 1);
}

TEST(MpvSessionStart, NoReloadAfterStop)
{
  auto s = start_fake(1);
  ASSERT_TRUE(s);
  const int token = s->load("/x/a.wav", false);
  poll_for(*s, 100ms);
  s->stop();
  const auto events = poll_for(*s, 1000ms);
  EXPECT_EQ(count(events, Event::Type::RELOADED, token), 0);
  EXPECT_EQ(count(events, Event::Type::ENDED, token), 0);
}

TEST(MpvSessionStart, OffByDefault)
{
  auto s = start_fake(1);
  ASSERT_TRUE(s);
  s->set_start_timeout(0.0);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 1000ms);
  EXPECT_EQ(count(events, Event::Type::RELOADED, token), 0);
  EXPECT_EQ(count(events, Event::Type::ENDED, token), 0);
}

// mpv at the end of a sound, not paused, spins its audio thread (see the header): the session
// pauses it once the sound has been heard, and the next load unpauses.
TEST(MpvSessionPause, PausesAfterASoundEnds)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_a";
  auto s = start_fake_eof(log);
  ASSERT_TRUE(s);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 500ms);
  ASSERT_EQ(count(events, Event::Type::ENDED, token), 1);
  auto lines = read_lines(log);
  ASSERT_FALSE(lines.empty());
  EXPECT_TRUE(is_pause(lines.back(), true)) << lines.back();

  s->load("/x/b.wav", false);
  poll_for(*s, 200ms);
  lines = read_lines(log);
  bool unpaused_before_load = false;  // after the last pause, before b's loadfile
  for (const auto & line : lines) {
    if (line.find("/x/b.wav") != std::string::npos) {
      break;
    }
    if (is_pause(line, true)) {
      unpaused_before_load = false;
    } else if (is_pause(line, false)) {
      unpaused_before_load = true;
    }
  }
  EXPECT_TRUE(unpaused_before_load);
  unlink(log.c_str());
}

TEST(MpvSessionPause, PausesWhenTheSilenceEnds)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_b";
  auto s = start_fake_eof(log);
  ASSERT_TRUE(s);
  s->rest_on("av://lavfi:anullsrc");
  const auto events = poll_for(*s, 300ms);
  EXPECT_TRUE(events.empty());  // nothing is reported about the silence
  const auto lines = read_lines(log);
  ASSERT_FALSE(lines.empty());
  EXPECT_TRUE(is_pause(lines.back(), true)) << lines.back();
  unlink(log.c_str());
}

// A sound that ends after a newer load was sent must not pause: the pause would land on the
// new file.
TEST(MpvSessionPause, NoPauseOnceReplaced)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_c";
  auto s = start_fake_eof(log);
  ASSERT_TRUE(s);
  s->load("/x/a.wav", false);
  const int next = s->load("/x/b.wav", false);  // before any of a's events are read
  const auto events = poll_for(*s, 500ms);
  EXPECT_EQ(count(events, Event::Type::ENDED, next), 1);
  // The only pause is the one after b was heard: the last command.
  const auto lines = read_lines(log);
  int pauses = 0;
  for (const auto & line : lines) {
    pauses += is_pause(line, true);
  }
  EXPECT_EQ(pauses, 1);
  ASSERT_FALSE(lines.empty());
  EXPECT_TRUE(is_pause(lines.back(), true)) << lines.back();
  unlink(log.c_str());
}
