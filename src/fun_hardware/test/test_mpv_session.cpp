// Tests for MpvSession's start watchdog, with a fake mpv (test/fake_mpv.py) that takes the
// first N loads and never starts them, and for the rest silence a sound session goes back to
// once a sound has been heard (it never pauses, and never sits at the end of a file).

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
// With `remaining`, every sound is still heard for that long after its end (time-remaining).
std::unique_ptr<MpvSession> start_fake_eof(const std::string & log, double remaining = -1.0)
{
  static int count = 0;
  const std::string socket =
    "/tmp/fun_test_mpv_eof_" + std::to_string(getpid()) + "_" + std::to_string(count++) + ".sock";
  std::vector<std::string> command =
  {"python3", FAKE_MPV, "--eof", "--log=" + log, "--input-ipc-server=" + socket};
  if (remaining >= 0.0) {
    command.push_back("--remaining=" + std::to_string(remaining));
  }
  std::string error;
  auto session = MpvSession::start(command, socket, MpvSession::End::SOUND_PLAYED, error);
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

const char * const SILENCE = "av://lavfi:anullsrc";

bool loads(const std::string & line, const std::string & path)
{
  return line.find(R"("loadfile",")" + path + "\"") != std::string::npos;
}

int count_loads(const std::vector<std::string> & lines, const std::string & path)
{
  int n = 0;
  for (const auto & line : lines) {
    n += loads(line, path);
  }
  return n;
}

// A pause sent to mpv at the end of a very short file can hang it for good on the Pi, so a sound
// session never pauses: not at the end of a sound, not at the end of the silence, not ever.
TEST(MpvSessionPause, NeverPausesAtTheEnd)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_a";
  auto s = start_fake_eof(log);
  ASSERT_TRUE(s);
  s->rest_on(SILENCE);
  poll_for(*s, 300ms);
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 500ms);
  ASSERT_EQ(count(events, Event::Type::ENDED, token), 1);
  s->stop();
  poll_for(*s, 200ms);
  const auto lines = read_lines(log);
  ASSERT_FALSE(lines.empty());
  for (const auto & line : lines) {
    EXPECT_FALSE(is_pause(line, true)) << line;
  }
  unlink(log.c_str());
}

// Once a sound has been heard to its end, the session loads the rest silence, so mpv does not
// sit at the end of the file (its audio thread spins there). The silence is loaded once (its own
// end, which the real endless silence never reaches, loads nothing), and reports nothing.
TEST(MpvSessionRest, LoadsTheSilenceOnceASoundIsHeard)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_b";
  auto s = start_fake_eof(log);
  ASSERT_TRUE(s);
  s->set_start_timeout(0.2);
  s->rest_on(SILENCE);
  const auto rest_events = poll_for(*s, 300ms);
  EXPECT_TRUE(rest_events.empty());
  const int token = s->load("/x/a.wav", false);
  const auto events = poll_for(*s, 700ms);  // longer than the start timeout
  EXPECT_EQ(count(events, Event::Type::PLAYING, token), 1);
  EXPECT_EQ(count(events, Event::Type::ENDED, token), 1);
  // Only the sound's own events: none for the silence loads (their tokens come after it).
  for (const auto & e : events) {
    EXPECT_EQ(e.token, token);
  }
  const auto lines = read_lines(log);
  // rest_on, then once after the sound
  EXPECT_EQ(count_loads(lines, SILENCE), 2);
  ASSERT_FALSE(lines.empty());
  EXPECT_TRUE(loads(lines.back(), SILENCE)) << lines.back();
  unlink(log.c_str());
}

// The silence waits until the sound has been heard (its tail is not cut off), and a load that
// comes while the last sound is still being heard is not replaced by it.
TEST(MpvSessionRest, WaitsForTheTailAndKeepsANewerLoad)
{
  const std::string log = "/tmp/fun_test_mpv_log_" + std::to_string(getpid()) + "_c";
  auto s = start_fake_eof(log, 0.4);  // each sound is heard 0.4 s after mpv reaches its end
  ASSERT_TRUE(s);
  s->rest_on(SILENCE);
  poll_for(*s, 200ms);
  const int a = s->load("/x/a.wav", false);
  auto events = poll_for(*s, 200ms);  // a.wav has reached its end, and is still being heard
  EXPECT_EQ(count(events, Event::Type::ENDED, a), 0);
  EXPECT_EQ(count_loads(read_lines(log), SILENCE), 1);  // only rest_on's: the tail is not cut
  const int b = s->load("/x/b.wav", false);  // comes during a.wav's tail
  events = poll_for(*s, 800ms);
  EXPECT_EQ(count(events, Event::Type::ENDED, a), 0);  // replaced, so never heard to its end
  EXPECT_EQ(count(events, Event::Type::ENDED, b), 1);
  const auto lines = read_lines(log);
  int b_at = -1;
  for (size_t i = 0; i < lines.size(); i++) {
    if (loads(lines[i], "/x/b.wav")) {
      b_at = static_cast<int>(i);
    }
  }
  ASSERT_GE(b_at, 0);
  // rest_on's, then one after b.wav: none loaded over b.wav
  EXPECT_EQ(count_loads(lines, SILENCE), 2);
  EXPECT_EQ(
    count_loads(std::vector<std::string>(lines.begin() + b_at, lines.end()), SILENCE), 1);
  unlink(log.c_str());
}
