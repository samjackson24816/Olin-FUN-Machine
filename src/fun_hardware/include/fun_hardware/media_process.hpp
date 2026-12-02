// MediaProcess: one mpv child process that plays one file.
//
// The clip player starts one of these per clip and per sound loop. Because every
// playback is its own process, the exit of an old (replaced) clip can never be
// mistaken for the end of the clip that is playing now.
//
// All methods are meant to be called from one thread (the node's executor).

#pragma once

#include <sys/types.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fun_hardware
{

// "42.50" style text for an mpv volume (0..100), independent of the C++ locale.
std::string format_volume(double percent);

class MediaProcess
{
public:
  struct Exit
  {
    bool ok;          // exited by itself with code 0 (the file played to the end)
    std::string how;  // "exit code 2", "signal 15", ...
  };

  // Runs `command` (command[0] is looked up in PATH) in its own process group.
  // ipc_socket: if not empty, the path mpv was told to use for --input-ipc-server;
  // set_volume() then sends volume changes there.
  // Returns nullptr and fills `error` if the program could not be started.
  static std::unique_ptr<MediaProcess> start(
    const std::vector<std::string> & command, const std::string & ipc_socket, std::string & error);

  // Stops the process now (SIGKILL) and waits for it.
  ~MediaProcess();

  MediaProcess(const MediaProcess &) = delete;
  MediaProcess & operator=(const MediaProcess &) = delete;

  // Call regularly. Returns the exit once the process has ended (and every call after).
  // Also escalates a stop() to SIGKILL if the process ignores SIGTERM, and retries
  // any volume change that could not be sent yet.
  std::optional<Exit> poll();

  // Asks the process to quit (SIGTERM). Keep calling poll() until it returns an exit.
  void stop();

  // Sets mpv's volume (0..100) through the IPC socket, without restarting playback.
  void set_volume(double percent);

  pid_t pid() const {return pid_;}

private:
  MediaProcess(pid_t pid, std::string ipc_socket);
  void send_volume();
  void close_ipc();

  pid_t pid_;
  std::optional<Exit> exit_;
  bool stopping_ = false;
  std::chrono::steady_clock::time_point stop_time_;

  std::string ipc_socket_;
  int ipc_fd_ = -1;
  std::optional<double> wanted_volume_;
  std::optional<double> sent_volume_;
};

}  // namespace fun_hardware
