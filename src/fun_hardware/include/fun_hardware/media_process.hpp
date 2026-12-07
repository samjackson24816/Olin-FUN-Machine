// MediaProcess: one mpv child process.
//
// The clip player starts one per sound loop, plus two long-lived ones (see MpvSession). Because
// every playback belongs to its own process, the exit of an old (replaced) loop can never be
// mistaken for the end of the one that is playing now.
//
// All methods are meant to be called from one thread (the node's executor).

#pragma once

#include <sys/types.h>

#include <chrono>
#include <deque>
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
  // set_volume() and send_line() then talk to mpv there.
  // Returns nullptr and fills `error` if the program could not be started.
  static std::unique_ptr<MediaProcess> start(
    const std::vector<std::string> & command, const std::string & ipc_socket, std::string & error);

  // Stops the process now (SIGKILL) and waits for it.
  ~MediaProcess();

  MediaProcess(const MediaProcess &) = delete;
  MediaProcess & operator=(const MediaProcess &) = delete;

  // Call regularly. Returns the exit once the process has ended (and every call after).
  // Also escalates a stop() to SIGKILL if the process ignores SIGTERM, connects to the IPC
  // socket once mpv has created it, and sends what is waiting to be sent.
  std::optional<Exit> poll();

  // Asks the process to quit (SIGTERM). Keep calling poll() until it returns an exit.
  void stop();

  // Sets mpv's volume (0..100) through the IPC socket, without restarting playback.
  void set_volume(double percent);

  // Queues one JSON command line for mpv ("{\"command\":[...]}", no newline). It is sent as
  // soon as the socket is connected.
  void send_line(const std::string & line);

  // Keep every line mpv writes (replies and events) for next_line(). Off by default, so a
  // process nobody listens to does not pile them up.
  void enable_events() {events_enabled_ = true;}

  // The next line mpv wrote (without the newline). False when there is none.
  bool next_line(std::string & line);

  pid_t pid() const {return pid_;}

private:
  MediaProcess(pid_t pid, std::string ipc_socket);
  void pump_ipc();
  bool connect_ipc();  // true when connected (or already was)
  void read_ipc();
  void flush_ipc();
  void close_ipc();

  pid_t pid_;
  std::optional<Exit> exit_;
  bool stopping_ = false;
  std::chrono::steady_clock::time_point stop_time_;

  std::string ipc_socket_;
  int ipc_fd_ = -1;
  std::optional<double> wanted_volume_;
  std::optional<double> sent_volume_;
  std::string out_buf_;  // bytes waiting to be sent to mpv
  bool mid_line_ = false;  // the last send stopped in the middle of a line
  std::string rx_;       // the start of a line mpv has not finished writing
  std::deque<std::string> inbox_;
  bool events_enabled_ = false;
};

}  // namespace fun_hardware
