// Tests for MpvSession's start watchdog, with a fake mpv (test/fake_mpv.py) that takes the
// first N loads and never starts them.

#include <gtest/gtest.h>

#include <unistd.h>

#include <chrono>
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
