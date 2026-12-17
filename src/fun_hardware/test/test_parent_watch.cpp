// Tests for parent_watch.hpp with real processes: a fake launcher, a fake "sudo" (a process
// named sudo) and a node under it, as on the Pi. This test process makes itself a subreaper,
// like `systemd --user`, so orphans are reparented to it and it can reap them.

#include <gtest/gtest.h>

#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "fun_hardware/parent_watch.hpp"

namespace pw = fun_hardware::parent_watch;
using namespace std::chrono_literals;

namespace
{

const pid_t kTestPid = getpid();

// This test process plays systemd --user: a process whose launcher is this one is an orphan.
bool test_is_reaper(const pw::ProcStat & s)
{
  return s.pid == kTestPid || pw::default_is_reaper(s);
}

struct Tree
{
  pid_t launcher = 0;
  pid_t sudo = 0;
  pid_t node = 0;
};

// launcher ("fakelaunch") -> "sudo" -> node running `node_body` (which must not return).
// "sudo" waits for the node and exits with its exit code, like sudo does.
Tree spawn_tree(const std::function<void()> & node_body)
{
  int fds[2];
  if (pipe(fds) != 0) {
    return {};
  }
  Tree t;
  t.launcher = fork();
  if (t.launcher == 0) {
    prctl(PR_SET_NAME, "fakelaunch");
    const pid_t sudo = fork();
    if (sudo == 0) {
      prctl(PR_SET_NAME, "sudo");
      const pid_t node = fork();
      if (node == 0) {
        close(fds[0]);
        close(fds[1]);
        prctl(PR_SET_NAME, "fakenode");
        node_body();
        _exit(99);
      }
      const pid_t pids[2] = {getpid(), node};
      (void)!write(fds[1], pids, sizeof(pids));
      int status = 0;
      waitpid(node, &status, 0);
      _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
    }
    for (;;) {
      pause();
    }
  }
  close(fds[1]);
  pid_t pids[2] = {0, 0};
  if (read(fds[0], pids, sizeof(pids)) == static_cast<ssize_t>(sizeof(pids))) {
    t.sudo = pids[0];
    t.node = pids[1];
  }
  close(fds[0]);
  return t;
}

// waitpid with a time limit. Returns the exit code (128+signal if killed), or -1 on timeout.
int wait_exit(pid_t pid, std::chrono::milliseconds limit)
{
  const auto until = std::chrono::steady_clock::now() + limit;
  while (std::chrono::steady_clock::now() < until) {
    int status = 0;
    const pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) {
      return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
    if (r < 0) {
      return -2;  // not our child (yet)
    }
    std::this_thread::sleep_for(20ms);
  }
  return -1;
}

// waitpid that also waits for a process to become our child (after it is reparented to us).
int wait_reparented_exit(pid_t pid, std::chrono::milliseconds limit)
{
  const auto until = std::chrono::steady_clock::now() + limit;
  while (std::chrono::steady_clock::now() < until) {
    const int r = wait_exit(pid, 50ms);
    if (r != -1 && r != -2) {
      return r;
    }
  }
  return -1;
}

bool running(pid_t pid)
{
  const auto s = pw::read_stat(pid);
  return s && !pw::is_dead(*s);
}

void kill_tree(const Tree & t)
{
  for (pid_t p : {t.node, t.sudo, t.launcher}) {
    if (p > 0) {
      kill(p, SIGKILL);
    }
  }
  for (pid_t p : {t.launcher, t.sudo, t.node}) {
    wait_reparented_exit(p, 500ms);
  }
}

// The node: what watch_launcher does, without ROS. Exits 42 once the show is gone.
void watching_node()
{
  const auto w = pw::LauncherWatch::start(test_is_reaper);
  if (!w || w->launcher().comm != "fakelaunch" || w->parent().comm != "sudo") {
    _exit(2);
  }
  const auto until = std::chrono::steady_clock::now() + 20s;
  while (std::chrono::steady_clock::now() < until) {
    if (!w->why_gone().empty()) {
      _exit(42);
    }
    std::this_thread::sleep_for(50ms);
  }
  _exit(3);
}

// A node that is just `sleep`, so its binary differs from this test's.
void sleeping_node()
{
  execl("/bin/sleep", "sleep", "60", static_cast<char *>(nullptr));
  _exit(98);
}

// Waits until `pid` has exec'd (its exe is no longer this test binary) and returns its exe.
std::string exe_after_exec(pid_t pid)
{
  const std::string self = pw::self_exe();
  for (int i = 0; i < 100; i++) {
    const std::string exe = pw::exe_of(pid);
    if (!exe.empty() && exe != self) {
      return exe;
    }
    std::this_thread::sleep_for(20ms);
  }
  return "";
}

bool contains(const std::vector<pw::ProcStat> & v, pid_t pid)
{
  return std::any_of(v.begin(), v.end(), [pid](const pw::ProcStat & s) {return s.pid == pid;});
}

class ParentWatch : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    ASSERT_EQ(prctl(PR_SET_CHILD_SUBREAPER, 1), 0);
  }
};

}  // namespace

TEST(ParentWatchParse, NameWithSpacesAndParens)
{
  const std::string text =
    "123 (a) b (c) S 45 1 1 0 -1 4194560 0 0 0 0 0 0 0 0 20 0 1 0 98765 0 0";
  const auto s = pw::parse_stat(123, text);
  ASSERT_TRUE(s);
  EXPECT_EQ(s->comm, "a) b (c");
  EXPECT_EQ(s->state, 'S');
  EXPECT_EQ(s->ppid, 45);
  EXPECT_EQ(s->start, 98765u);
  EXPECT_FALSE(pw::parse_stat(1, "garbage"));
}

TEST(ParentWatchParse, StripsDeleted)
{
  EXPECT_EQ(pw::strip_deleted("/x/matrix_node (deleted)"), "/x/matrix_node");
  EXPECT_EQ(pw::strip_deleted("/x/matrix_node"), "/x/matrix_node");
}

TEST(ParentWatchParse, PidReuseIsNotAlive)
{
  const auto self = pw::read_stat(getpid());
  ASSERT_TRUE(self);
  EXPECT_TRUE((pw::ProcId{self->pid, self->start, ""}.alive()));
  EXPECT_FALSE((pw::ProcId{self->pid, self->start + 1, ""}.alive()));
}

TEST_F(ParentWatch, NodeStopsWhenLauncherDies)
{
  const Tree t = spawn_tree(watching_node);
  ASSERT_GT(t.node, 0);
  std::this_thread::sleep_for(300ms);
  ASSERT_TRUE(running(t.node)) << "node gave up early";

  kill(t.launcher, SIGKILL);
  EXPECT_EQ(wait_exit(t.launcher, 1s), 128 + SIGKILL);
  // "sudo" is reparented to us and exits with the node's code once the node stops.
  EXPECT_EQ(wait_reparented_exit(t.sudo, 3s), 42);
  EXPECT_FALSE(running(t.node));
  kill_tree(t);
}

TEST_F(ParentWatch, NodeStopsWhenSudoDies)
{
  const Tree t = spawn_tree(watching_node);
  ASSERT_GT(t.node, 0);
  std::this_thread::sleep_for(300ms);

  kill(t.sudo, SIGKILL);
  // The node is reparented to us (its launcher is still alive) and stops by itself.
  EXPECT_EQ(wait_reparented_exit(t.node, 3s), 42);
  kill_tree(t);
}

TEST_F(ParentWatch, NodeKeepsRunningWhileShowRuns)
{
  const Tree t = spawn_tree(watching_node);
  ASSERT_GT(t.node, 0);
  std::this_thread::sleep_for(2500ms);
  EXPECT_TRUE(running(t.node));
  kill_tree(t);
}

TEST_F(ParentWatch, FindsAndStopsOnlyOrphans)
{
  // Orphan 1: its launcher died, its sudo is still there.
  const Tree a = spawn_tree(sleeping_node);
  // Orphan 2: its sudo died, so it hangs directly off the reaper.
  const Tree b = spawn_tree(sleeping_node);
  // Live: its show is still running. Must not be touched.
  const Tree c = spawn_tree(sleeping_node);
  ASSERT_GT(a.node, 0);
  ASSERT_GT(b.node, 0);
  ASSERT_GT(c.node, 0);
  const std::string exe = exe_after_exec(a.node);
  ASSERT_FALSE(exe.empty());
  ASSERT_EQ(exe_after_exec(b.node), exe);
  ASSERT_EQ(exe_after_exec(c.node), exe);

  // Before anything died: no orphans among ours.
  auto found = pw::find_orphans(exe, getpid(), test_is_reaper);
  EXPECT_FALSE(contains(found, a.node));
  EXPECT_FALSE(contains(found, b.node));
  EXPECT_FALSE(contains(found, c.node));

  kill(a.launcher, SIGKILL);
  wait_exit(a.launcher, 1s);
  kill(b.sudo, SIGKILL);
  std::this_thread::sleep_for(200ms);  // let the kernel reparent them

  found = pw::find_orphans(exe, getpid(), test_is_reaper);
  EXPECT_TRUE(contains(found, a.node));
  EXPECT_TRUE(contains(found, b.node));
  EXPECT_FALSE(contains(found, c.node));
  // The caller itself is never listed.
  EXPECT_FALSE(contains(pw::find_orphans(exe, a.node, test_is_reaper), a.node));

  // Stop only ours (the container may have other `sleep`s).
  std::vector<pw::ProcStat> ours;
  for (const auto & s : found) {
    if (s.pid == a.node || s.pid == b.node) {
      ours.push_back(s);
    }
  }
  std::vector<std::string> log;
  // b.node is our child after reparenting: reap it in the background so it does not stay a
  // zombie (stop_orphans counts a zombie as gone anyway).
  std::thread reaper([&]() {wait_reparented_exit(b.node, 5s);});
  const int stopped = pw::stop_orphans(ours, [&](const std::string & l) {log.push_back(l);});
  reaper.join();
  EXPECT_EQ(stopped, 2);
  ASSERT_EQ(log.size(), 2u);
  for (const auto & line : log) {
    EXPECT_NE(line.find("with SIGTERM"), std::string::npos) << line;
  }
  EXPECT_FALSE(running(a.node));
  EXPECT_FALSE(running(b.node));
  EXPECT_TRUE(running(c.node));

  kill_tree(a);
  kill_tree(b);
  kill_tree(c);
}
