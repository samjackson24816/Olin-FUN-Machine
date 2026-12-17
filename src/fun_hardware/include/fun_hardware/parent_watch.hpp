// parent_watch: lets a node that runs as root (through sudo) notice that the show which started
// it is gone, and clean up older copies of itself that were left behind.
//
// Why: matrix_node and button_led_node need /dev/mem, so they start as
//   launcher (ros2 launch, or run_pi.sh's shell; user pi)
//     -> sudo -n -E (root)
//       -> the node (root)
// The launcher and systemd's user manager run as pi and may not signal a root process. When
// the show stops and sudo is killed, the node is left running, reparented to `systemd --user`
// (or init), still driving the hardware.
//
// So each node:
//   - at startup, finds its launcher (the first ancestor that is not sudo) and remembers its pid
//     and start time, so a reused pid cannot fool it (LauncherWatch);
//   - checks about once a second that its parent and its launcher are still there, and shuts
//     down cleanly when they are not;
//   - before taking the hardware, stops older instances of the same binary whose launcher is
//     gone (find_orphans / stop_orphans). An instance whose launcher is alive is never touched.
//
// Linux only (reads /proc). No ROS here, so the unit test can use it directly; the ROS glue is
// in parent_watch_ros.hpp.

#pragma once

#include <dirent.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fun_hardware::parent_watch
{

// The parts of /proc/<pid>/stat we use.
struct ProcStat
{
  pid_t pid = 0;
  std::string comm;              // process name, at most 15 characters ("sudo", "systemd", ...)
  char state = '?';              // 'R', 'S', 'Z' (zombie), ...
  pid_t ppid = 0;
  unsigned long long start = 0;  // start time in clock ticks after boot; with pid, identifies it
};

// Parses the text of /proc/<pid>/stat. The name is in parentheses and may itself contain
// spaces or ')', so everything is read after the last ')'.
inline std::optional<ProcStat> parse_stat(pid_t pid, const std::string & text)
{
  const auto open = text.find('(');
  const auto close = text.rfind(')');
  if (open == std::string::npos || close == std::string::npos || close < open) {
    return std::nullopt;
  }
  ProcStat s;
  s.pid = pid;
  s.comm = text.substr(open + 1, close - open - 1);
  std::istringstream rest(text.substr(close + 1));
  std::vector<std::string> fields{std::istream_iterator<std::string>(rest),
    std::istream_iterator<std::string>()};
  // fields[0] is field 3 of stat(5) (state), fields[1] field 4 (ppid), fields[19] field 22
  // (starttime).
  if (fields.size() < 20 || fields[0].empty()) {
    return std::nullopt;
  }
  try {
    s.state = fields[0][0];
    s.ppid = static_cast<pid_t>(std::stol(fields[1]));
    s.start = std::stoull(fields[19]);
  } catch (...) {
    return std::nullopt;
  }
  return s;
}

// Reads /proc/<pid>/stat. Empty if the process does not exist.
inline std::optional<ProcStat> read_stat(pid_t pid)
{
  std::ifstream file("/proc/" + std::to_string(pid) + "/stat");
  std::string text;
  if (!file || !std::getline(file, text)) {
    return std::nullopt;
  }
  return parse_stat(pid, text);
}

// A dead process that has not been reaped yet is still listed, as a zombie.
inline bool is_dead(const ProcStat & s)
{
  return s.state == 'Z' || s.state == 'X' || s.state == 'x';
}

// A process at a moment: pid plus start time, so a later process with the same pid is not
// mistaken for it.
struct ProcId
{
  pid_t pid = 0;
  unsigned long long start = 0;
  std::string comm;

  // The same process is still running (not gone, not a zombie, pid not reused).
  bool alive() const
  {
    const auto s = read_stat(pid);
    return s && s->start == start && !is_dead(*s);
  }
};

// Programs that only pass the node through (sudo, also its monitor process with use_pty).
inline bool is_wrapper(const ProcStat & s)
{
  return s.comm == "sudo";
}

// Where orphans end up: init, or a subreaper such as `systemd --user`. A process whose
// launcher is one of these was not started by a running show.
using ReaperTest = std::function<bool(const ProcStat &)>;
inline bool default_is_reaper(const ProcStat & s)
{
  return s.pid <= 1 || s.comm == "systemd";
}

// The launcher of a process whose parent is `ppid`: the first ancestor that is not sudo.
// Empty if the chain is broken (a process vanished while it was read).
inline std::optional<ProcStat> find_launcher_from(pid_t ppid)
{
  pid_t p = ppid;
  for (int depth = 0; depth < 16; depth++) {
    if (p <= 0) {
      return std::nullopt;
    }
    const auto s = read_stat(p);
    if (!s) {
      return std::nullopt;
    }
    if (!is_wrapper(*s)) {
      return s;
    }
    p = s->ppid;
  }
  return std::nullopt;
}

// Watches the process that started this one. Made once at startup.
class LauncherWatch
{
public:
  // Empty if there is no launcher to watch (started directly by init or a subreaper).
  static std::optional<LauncherWatch> start(const ReaperTest & is_reaper = default_is_reaper)
  {
    const auto parent = read_stat(getppid());
    if (!parent) {
      return std::nullopt;
    }
    const auto launcher = find_launcher_from(parent->pid);
    if (!launcher || is_reaper(*launcher)) {
      return std::nullopt;
    }
    LauncherWatch w;
    w.parent_ = ProcId{parent->pid, parent->start, parent->comm};
    w.launcher_ = ProcId{launcher->pid, launcher->start, launcher->comm};
    return w;
  }

  // Empty while all is well; otherwise why this process should stop.
  std::string why_gone() const
  {
    if (getppid() != parent_.pid || !parent_.alive()) {
      return "parent " + parent_.comm + " (pid " + std::to_string(parent_.pid) + ") is gone";
    }
    if (!launcher_.alive()) {
      return "launcher " + launcher_.comm + " (pid " + std::to_string(launcher_.pid) +
             ") is gone";
    }
    return "";
  }

  const ProcId & parent() const {return parent_;}
  const ProcId & launcher() const {return launcher_;}

private:
  ProcId parent_;
  ProcId launcher_;
};

// /proc/<pid>/exe, without the " (deleted)" the kernel adds once the file was replaced (as a
// rebuild does), so an old instance still matches the new binary's path. Empty if unreadable.
inline std::string strip_deleted(std::string path)
{
  const std::string suffix = " (deleted)";
  if (path.size() > suffix.size() &&
    path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0)
  {
    path.erase(path.size() - suffix.size());
  }
  return path;
}

inline std::string exe_of(pid_t pid)
{
  const std::string link = "/proc/" + std::to_string(pid) + "/exe";
  char buf[4096];
  const ssize_t n = readlink(link.c_str(), buf, sizeof(buf) - 1);
  if (n <= 0) {
    return "";
  }
  return strip_deleted(std::string(buf, static_cast<size_t>(n)));
}

inline std::string self_exe()
{
  return exe_of(getpid());
}

// Other running instances of `exe` (not `self`) whose launcher is gone: their parent chain,
// past sudo, ends at init or a subreaper. Zombies are skipped: they hold nothing.
inline std::vector<ProcStat> find_orphans(
  const std::string & exe, pid_t self, const ReaperTest & is_reaper = default_is_reaper)
{
  std::vector<ProcStat> orphans;
  if (exe.empty()) {
    return orphans;
  }
  DIR * dir = opendir("/proc");
  if (!dir) {
    return orphans;
  }
  while (const dirent * entry = readdir(dir)) {
    char * end = nullptr;
    const long pid = std::strtol(entry->d_name, &end, 10);
    if (pid <= 0 || *end != '\0' || pid == self) {
      continue;
    }
    if (exe_of(static_cast<pid_t>(pid)) != exe) {
      continue;
    }
    const auto s = read_stat(static_cast<pid_t>(pid));
    if (!s || is_dead(*s)) {
      continue;
    }
    const auto launcher = find_launcher_from(s->ppid);
    if (!launcher) {
      continue;  // could not read its parents: leave it alone
    }
    if (is_reaper(*launcher) || is_dead(*launcher)) {
      orphans.push_back(*s);
    }
  }
  closedir(dir);
  return orphans;
}

// Stops each orphan: SIGTERM first (so it clears the hardware on its way out), then SIGKILL if
// it is still there after `grace`. Calls `log` once per orphan. Returns how many were stopped.
inline int stop_orphans(
  const std::vector<ProcStat> & orphans, const std::function<void(const std::string &)> & log,
  std::chrono::milliseconds grace = std::chrono::milliseconds(3000))
{
  using clock = std::chrono::steady_clock;
  const auto gone = [](const ProcId & id) {return !id.alive();};
  const auto wait_gone = [&](const ProcId & id, std::chrono::milliseconds limit) {
      const auto until = clock::now() + limit;
      while (!gone(id) && clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      return gone(id);
    };

  int stopped = 0;
  for (const auto & o : orphans) {
    const ProcId id{o.pid, o.start, o.comm};
    if (gone(id)) {
      continue;
    }
    const std::string what = "orphaned " + o.comm + " (pid " + std::to_string(o.pid) +
      ", parent " + std::to_string(o.ppid) + ")";
    if (kill(o.pid, SIGTERM) != 0) {
      log("Could not stop " + what + ": " + std::string(strerror(errno)));
      continue;
    }
    if (wait_gone(id, grace)) {
      log("Stopped " + what + " with SIGTERM");
      stopped++;
      continue;
    }
    // Still the same process (checked just above), so the pid has not been reused.
    kill(o.pid, SIGKILL);
    if (wait_gone(id, std::chrono::milliseconds(1000))) {
      log("Killed " + what + " with SIGKILL (it ignored SIGTERM)");
      stopped++;
    } else {
      log("Could not stop " + what + ": still running after SIGKILL");
    }
  }
  return stopped;
}

}  // namespace fun_hardware::parent_watch
