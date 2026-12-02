#include "fun_hardware/media_process.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/prctl.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <thread>

namespace fun_hardware
{

namespace
{
constexpr auto KILL_AFTER = std::chrono::milliseconds(1000);  // SIGTERM ignored this long -> SIGKILL

void set_cloexec(int fd)
{
  fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC);
}

MediaProcess::Exit describe(int status)
{
  if (WIFEXITED(status)) {
    const int code = WEXITSTATUS(status);
    return {code == 0, "exit code " + std::to_string(code)};
  }
  if (WIFSIGNALED(status)) {
    return {false, "signal " + std::to_string(WTERMSIG(status))};
  }
  return {false, "unknown status " + std::to_string(status)};
}
}  // namespace

std::string format_volume(double percent)
{
  const long hundredths = std::lround(std::clamp(percent, 0.0, 100.0) * 100.0);
  const long frac = hundredths % 100;
  return std::to_string(hundredths / 100) + (frac < 10 ? ".0" : ".") + std::to_string(frac);
}

std::unique_ptr<MediaProcess> MediaProcess::start(
  const std::vector<std::string> & command, const std::string & ipc_socket, std::string & error)
{
  if (command.empty()) {
    error = "empty command";
    return nullptr;
  }
  // Build everything before fork(): the child may only make async-signal-safe calls.
  std::vector<char *> argv;
  for (const auto & arg : command) {
    argv.push_back(const_cast<char *>(arg.c_str()));
  }
  argv.push_back(nullptr);
  if (!ipc_socket.empty()) {
    unlink(ipc_socket.c_str());  // left over from a crashed run
  }

  // The child writes errno here if exec fails. On success exec closes it (CLOEXEC).
  int exec_pipe[2];
  if (pipe(exec_pipe) != 0) {
    error = std::string("pipe: ") + std::strerror(errno);
    return nullptr;
  }
  set_cloexec(exec_pipe[0]);
  set_cloexec(exec_pipe[1]);

  const pid_t pid = fork();
  if (pid < 0) {
    error = std::string("fork: ") + std::strerror(errno);
    close(exec_pipe[0]);
    close(exec_pipe[1]);
    return nullptr;
  }
  if (pid == 0) {
    // Child. Own process group, so stop() also reaches anything mpv starts, and Ctrl+C
    // in the terminal goes to the node only (the node then stops us).
    setpgid(0, 0);
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGKILL);  // never outlive the node, even if it crashes
#endif
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    const int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
    }
    execvp(argv[0], argv.data());
    const int err = errno;
    (void)!write(exec_pipe[1], &err, sizeof(err));
    _exit(127);
  }

  setpgid(pid, pid);  // also from the parent, so the group exists before any kill()
  close(exec_pipe[1]);
  int child_errno = 0;
  ssize_t n;
  do {
    n = read(exec_pipe[0], &child_errno, sizeof(child_errno));
  } while (n < 0 && errno == EINTR);
  close(exec_pipe[0]);
  if (n == sizeof(child_errno)) {
    waitpid(pid, nullptr, 0);
    error = "cannot run '" + command[0] + "': " + std::strerror(child_errno);
    return nullptr;
  }
  return std::unique_ptr<MediaProcess>(new MediaProcess(pid, ipc_socket));
}

MediaProcess::MediaProcess(pid_t pid, std::string ipc_socket)
: pid_(pid), ipc_socket_(std::move(ipc_socket))
{
}

MediaProcess::~MediaProcess()
{
  if (!exit_) {
    kill(-pid_, SIGKILL);
    while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {
    }
  }
  close_ipc();
}

std::optional<MediaProcess::Exit> MediaProcess::poll()
{
  if (exit_) {
    return exit_;
  }
  int status = 0;
  const pid_t r = waitpid(pid_, &status, WNOHANG);
  if (r == pid_ || (r < 0 && errno == ECHILD)) {
    exit_ = r == pid_ ? describe(status) : Exit{false, "lost"};
    close_ipc();
    return exit_;
  }
  if (stopping_ && std::chrono::steady_clock::now() - stop_time_ > KILL_AFTER) {
    kill(-pid_, SIGKILL);
  }
  send_volume();
  return std::nullopt;
}

void MediaProcess::stop()
{
  if (exit_ || stopping_) {
    return;
  }
  // Not reaped yet, so pid_ (and its process group) still belong to our child.
  kill(-pid_, SIGTERM);
  stopping_ = true;
  stop_time_ = std::chrono::steady_clock::now();
}

void MediaProcess::set_volume(double percent)
{
  wanted_volume_ = percent;
  send_volume();
}

void MediaProcess::send_volume()
{
  if (ipc_socket_.empty() || exit_ || stopping_ || !wanted_volume_ || wanted_volume_ == sent_volume_) {
    return;
  }
  if (ipc_fd_ < 0) {
    // mpv creates the socket a moment after it starts; until then this just fails and
    // poll() tries again on the next tick.
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (ipc_socket_.size() >= sizeof(addr.sun_path)) {
      return;
    }
    std::memcpy(addr.sun_path, ipc_socket_.c_str(), ipc_socket_.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
      return;
    }
    set_cloexec(fd);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
      close(fd);
      return;
    }
    ipc_fd_ = fd;
  }

  // mpv answers every command; read and drop the answers so its buffer never fills.
  char discard[512];
  while (recv(ipc_fd_, discard, sizeof(discard), 0) > 0) {
  }

  const std::string line =
    R"({"command":["set_property","volume",)" + format_volume(*wanted_volume_) + "]}\n";
#ifdef MSG_NOSIGNAL
  const int flags = MSG_NOSIGNAL;  // a closed socket must not kill the node with SIGPIPE
#else
  const int flags = 0;
#endif
  const ssize_t sent = send(ipc_fd_, line.data(), line.size(), flags);
  if (sent == static_cast<ssize_t>(line.size())) {
    sent_volume_ = wanted_volume_;
  } else if (!(sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
    close_ipc();  // reconnect and resend next time
  }
}

void MediaProcess::close_ipc()
{
  if (ipc_fd_ >= 0) {
    close(ipc_fd_);
    ipc_fd_ = -1;
  }
  if (!ipc_socket_.empty() && exit_) {
    unlink(ipc_socket_.c_str());
  }
}

}  // namespace fun_hardware
