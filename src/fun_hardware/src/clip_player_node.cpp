// clip_player: plays voice lines, videos and sound effects for the brain.
//
// Two backends, same action and topic, so the brain does not care which one runs:
//   use_sim:=true  (default)  logs what it would play; every clip lasts `sim_clip_sec` seconds.
//   use_sim:=false            plays files with mpv: MP3 through the speakers, MP4 fullscreen
//                             with its sound (mpv keeps picture and sound in sync).
//
// Action  /play_clip   (fun_interfaces/action/PlayClip)  one clip at a time
//   - A new goal while one is playing: the old one ends (STATUS_CANCELED), the new one plays.
//   - Cancel: stop now (STATUS_CANCELED).
//   - loop == true: repeat until canceled or replaced.
//   - No file for the clip, or mpv fails: STATUS_FAILED.
//   Every clip gets its own mpv process and only the current clip's process can end the
//   current goal, so a replaced clip that exits late never ends the clip that replaced it.
// Topic   /audio/loop  (fun_interfaces/SoundLoop)  looping sounds with a live volume,
//   played on top of the clip (e.g. the Sliders scene's "noooo" / "yeesss" drones).
//   Every loop is its own mpv process. A volume change goes to that mpv through its IPC
//   socket, so the loop keeps its position. Volume 0 stops the loop.
//
// Clip ID -> file (example: config/clips_test.yaml):
//   1. Parameter clips.<clip_id>: a path, absolute or relative to media_dir. A list of paths
//      means several takes: one is picked at random each time (never the same twice in a row).
//   2. Otherwise <media_dir>/<clip_id><ext>, for the first ext in clip_extensions that exists.
//
// Parameters:
//   use_sim          (bool, default true)       true = only log, false = play with mpv
//   sim_clip_sec     (double, default 2.0)      how long each simulated clip "plays"
//   media_dir        (string, default "")       folder with the media files (use an absolute path)
//   clips.<clip_id>  (string or string[])       file(s) for one clip ID, see above
//   clip_extensions  (string[], default [".mp4", ".mp3", ".wav"])
//   mpv_path         (string, default "mpv")
//   mpv_args         (string[], default [])     extra mpv options for clips and loops,
//                                               e.g. ["--audio-device=alsa/plughw:CARD=Audio,DEV=0"]
//                                               (our USB adapter; card names, not numbers)
//   clip_args        (string[], default ["--fs"])  extra mpv options for /play_clip only
//   loop_args        (string[], default [])     extra mpv options for /audio/loop only
//   ipc_dir          (string, default "/tmp")   where the loops' mpv IPC sockets go

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fun_hardware/clip_library.hpp"
#include "fun_hardware/media_process.hpp"
#include "fun_interfaces/action/play_clip.hpp"
#include "fun_interfaces/msg/sound_loop.hpp"
#include "rclcpp/rclcpp.hpp"
#include "rclcpp_action/rclcpp_action.hpp"

using namespace std::chrono_literals;
using fun_hardware::ClipLibrary;
using fun_hardware::MediaProcess;
using fun_interfaces::action::PlayClip;
using fun_interfaces::msg::SoundLoop;
using GoalHandle = rclcpp_action::ServerGoalHandle<PlayClip>;
using Strings = std::vector<std::string>;

class ClipPlayerNode : public rclcpp::Node
{
public:
  ClipPlayerNode()
  : Node("clip_player")
  {
    use_sim_ = declare_parameter<bool>("use_sim", true);
    sim_clip_sec_ = declare_parameter<double>("sim_clip_sec", 2.0);
    const auto media_dir = declare_parameter<std::string>("media_dir", "");
    const auto extensions =
      declare_parameter<Strings>("clip_extensions", Strings{".mp4", ".mp3", ".wav"});
    mpv_path_ = declare_parameter<std::string>("mpv_path", "mpv");
    mpv_args_ = declare_parameter<Strings>("mpv_args", Strings{});
    clip_args_ = declare_parameter<Strings>("clip_args", Strings{"--fs"});
    loop_args_ = declare_parameter<Strings>("loop_args", Strings{});
    ipc_dir_ = declare_parameter<std::string>("ipc_dir", "/tmp");

    // clips.<clip_id> parameters come from the YAML file / launch file. Their names are not
    // known in advance, so read them from the overrides and declare each one we find.
    std::map<std::string, std::vector<std::string>> files;
    const std::string prefix = "clips.";
    for (const auto & [name, value] : get_node_parameters_interface()->get_parameter_overrides()) {
      if (name.rfind(prefix, 0) != 0) {
        continue;
      }
      const auto type = value.get_type();
      if (type == rclcpp::ParameterType::PARAMETER_STRING) {
        files[name.substr(prefix.size())] = {declare_parameter<std::string>(name, "")};
      } else if (type == rclcpp::ParameterType::PARAMETER_STRING_ARRAY) {
        files[name.substr(prefix.size())] = declare_parameter<Strings>(name, Strings{});
      } else {
        RCLCPP_WARN(
          get_logger(), "Ignoring %s: it must be a file path or a list of file paths", name.c_str());
      }
    }
    library_ = ClipLibrary(media_dir, files, extensions);

    server_ = rclcpp_action::create_server<PlayClip>(
      this, "/play_clip",
      [](const rclcpp_action::GoalUUID &, std::shared_ptr<const PlayClip::Goal>) {
        return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
      },
      [](const std::shared_ptr<GoalHandle>) {
        return rclcpp_action::CancelResponse::ACCEPT;
      },
      [this](const std::shared_ptr<GoalHandle> goal) {start(goal);});

    loop_sub_ = create_subscription<SoundLoop>(
      "/audio/loop", 10, [this](const SoundLoop & msg) {set_loop(msg);});

    timer_ = create_wall_timer(50ms, [this] {update();});
    if (use_sim_) {
      RCLCPP_INFO(get_logger(), "SIM mode: clips are only logged, each lasts %.1f s", sim_clip_sec_);
    } else {
      RCLCPP_INFO(
        get_logger(), "mpv mode: %zu mapped clips, media_dir '%s'", library_.mapped_count(),
        media_dir.c_str());
    }
  }

  ~ClipPlayerNode() override
  {
    // Ask every mpv to quit together, then wait; ~MediaProcess kills any that are left.
    if (current_ && current_->process) {
      current_->process->stop();
    }
    for (auto & [id, loop] : loops_) {
      if (loop.process) {
        loop.process->stop();
      }
    }
    const auto deadline = std::chrono::steady_clock::now() + 500ms;
    auto all_done = [this] {
        bool done = !current_ || !current_->process || current_->process->poll();
        for (auto & [id, loop] : loops_) {
          done = (!loop.process || loop.process->poll()) && done;
        }
        for (auto & process : stopping_) {
          done = process->poll() && done;
        }
        return done;
      };
    while (!all_done() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(10ms);
    }
  }

private:
  struct Clip
  {
    std::shared_ptr<GoalHandle> goal;
    std::string id;
    bool loop = false;
    rclcpp::Time started;
    double last_feedback_sec = 0.0;
    std::unique_ptr<MediaProcess> process;  // mpv mode only
    bool failed = false;                    // could not start: report from update()
  };

  struct Loop
  {
    std::unique_ptr<MediaProcess> process;  // mpv mode only
    float logged_volume = 0.0f;
  };

  const char * tag() const {return use_sim_ ? "[SIM]" : "[mpv]";}

  void start(const std::shared_ptr<GoalHandle> goal)
  {
    if (current_ && current_->goal->is_active()) {
      RCLCPP_INFO(get_logger(), "%s interrupted: %s", tag(), current_->id.c_str());
      current_->goal->abort(result(PlayClip::Result::STATUS_CANCELED));
    }
    retire_current();

    Clip clip;
    clip.goal = goal;
    clip.id = goal->get_goal()->clip_id;
    clip.loop = goal->get_goal()->loop;
    clip.started = now();
    const char * looping = clip.loop ? " (loop)" : "";

    if (use_sim_) {
      RCLCPP_INFO(get_logger(), "[SIM] playing: %s%s", clip.id.c_str(), looping);
    } else {
      const auto file = library_.find(clip.id);
      std::string error = file.error;
      if (file.found()) {
        clip.process = MediaProcess::start(clip_command(file.path, clip.loop), "", error);
      }
      if (clip.process) {
        RCLCPP_INFO(
          get_logger(), "[mpv] playing: %s%s (%s)", clip.id.c_str(), looping, file.path.c_str());
      } else {
        RCLCPP_ERROR(get_logger(), "[mpv] cannot play %s: %s", clip.id.c_str(), error.c_str());
        clip.failed = true;  // finish it from update(), not from inside the accept callback
      }
    }
    current_ = std::move(clip);
  }

  // Finish, cancel or send feedback for the clip that is playing; look after the loops.
  void update()
  {
    reap_stopped();
    check_loops();
    if (!current_) {
      return;
    }
    Clip & clip = *current_;

    if (!clip.goal->is_active()) {
      retire_current();
      return;
    }
    if (clip.goal->is_canceling()) {
      RCLCPP_INFO(get_logger(), "%s stopped: %s", tag(), clip.id.c_str());
      clip.goal->canceled(result(PlayClip::Result::STATUS_CANCELED));
      retire_current();
      return;
    }
    if (clip.failed) {
      clip.goal->abort(result(PlayClip::Result::STATUS_FAILED));
      retire_current();
      return;
    }

    const double elapsed = (now() - clip.started).seconds();
    if (use_sim_) {
      if (!clip.loop && elapsed >= sim_clip_sec_) {
        RCLCPP_INFO(get_logger(), "[SIM] finished: %s", clip.id.c_str());
        clip.goal->succeed(result(PlayClip::Result::STATUS_COMPLETED));
        current_.reset();
        return;
      }
    } else if (const auto exit = clip.process->poll()) {
      if (exit->ok) {
        RCLCPP_INFO(get_logger(), "[mpv] finished: %s", clip.id.c_str());
        clip.goal->succeed(result(PlayClip::Result::STATUS_COMPLETED));
      } else {
        RCLCPP_ERROR(
          get_logger(), "[mpv] %s stopped by itself (%s)", clip.id.c_str(), exit->how.c_str());
        clip.goal->abort(result(PlayClip::Result::STATUS_FAILED));
      }
      current_.reset();
      return;
    }

    if (elapsed - clip.last_feedback_sec >= 0.5) {
      clip.last_feedback_sec = elapsed;
      auto feedback = std::make_shared<PlayClip::Feedback>();
      feedback->elapsed_sec = static_cast<float>(elapsed);
      clip.goal->publish_feedback(feedback);
    }
  }

  // Stop the current clip's mpv and forget the clip. Its goal must already be finished.
  void retire_current()
  {
    if (current_ && current_->process) {
      retire(std::move(current_->process));
    }
    current_.reset();
  }

  // Ask a process to quit. Its exit is only reaped, never reported to anyone.
  void retire(std::unique_ptr<MediaProcess> process)
  {
    process->stop();
    stopping_.push_back(std::move(process));
  }

  void reap_stopped()
  {
    std::erase_if(stopping_, [](const auto & process) {return process->poll().has_value();});
  }

  void set_loop(const SoundLoop & msg)
  {
    const float volume = std::isfinite(msg.volume) ? std::clamp(msg.volume, 0.0f, 1.0f) : 0.0f;
    auto playing = loops_.find(msg.clip_id);

    if (volume == 0.0f) {
      loop_retry_at_.erase(msg.clip_id);
      if (playing != loops_.end()) {
        RCLCPP_INFO(get_logger(), "%s loop stopped: %s", tag(), msg.clip_id.c_str());
        if (playing->second.process) {
          retire(std::move(playing->second.process));
        }
        loops_.erase(playing);
      }
      return;
    }

    if (playing != loops_.end()) {
      Loop & loop = playing->second;
      if (loop.process) {
        loop.process->set_volume(volume * 100.0);  // every change, so the end value is exact
      }
      // Volume changes come many times per second; only log steps of 0.1 or more.
      if (std::fabs(volume - loop.logged_volume) >= 0.1f) {
        RCLCPP_INFO(get_logger(), "%s loop %s volume %.2f", tag(), msg.clip_id.c_str(), volume);
        loop.logged_volume = volume;
      }
      return;
    }

    if (use_sim_) {
      RCLCPP_INFO(
        get_logger(), "[SIM] loop started: %s at volume %.2f", msg.clip_id.c_str(), volume);
      loops_[msg.clip_id] = Loop{nullptr, volume};
      return;
    }

    // A loop that failed waits before the next try: volume messages arrive many times
    // per second, and each one would otherwise start (and log) another mpv.
    const auto retry = loop_retry_at_.find(msg.clip_id);
    if (retry != loop_retry_at_.end() && now() < retry->second) {
      return;
    }
    const auto file = library_.find(msg.clip_id);
    std::string error = file.error;
    std::unique_ptr<MediaProcess> process;
    if (file.found()) {
      const std::string socket =
        ipc_dir_ + "/fun_loop_" + std::to_string(getpid()) + "_" + std::to_string(++loop_count_) +
        ".sock";
      process = MediaProcess::start(loop_command(file.path, volume * 100.0, socket), socket, error);
    }
    if (!process) {
      RCLCPP_ERROR(
        get_logger(), "[mpv] cannot loop %s: %s (next try in %.0f s)", msg.clip_id.c_str(),
        error.c_str(), LOOP_RETRY_SEC);
      loop_retry_at_[msg.clip_id] = now() + rclcpp::Duration::from_seconds(LOOP_RETRY_SEC);
      return;
    }
    RCLCPP_INFO(
      get_logger(), "[mpv] loop started: %s at volume %.2f (%s)", msg.clip_id.c_str(), volume,
      file.path.c_str());
    loops_[msg.clip_id] = Loop{std::move(process), volume};
  }

  // A loop never ends by itself. If its mpv does, report it and allow a retry later.
  void check_loops()
  {
    for (auto it = loops_.begin(); it != loops_.end(); ) {
      const auto exit = it->second.process ? it->second.process->poll() : std::nullopt;
      if (!exit) {
        ++it;
        continue;
      }
      RCLCPP_ERROR(
        get_logger(), "[mpv] loop %s stopped by itself (%s)", it->first.c_str(), exit->how.c_str());
      loop_retry_at_[it->first] = now() + rclcpp::Duration::from_seconds(LOOP_RETRY_SEC);
      it = loops_.erase(it);
    }
  }

  // Options shared by every mpv: no user config (same behaviour on every machine),
  // no keyboard or on-screen controls, only errors in the log.
  Strings base_command() const
  {
    return {mpv_path_, "--no-config", "--input-terminal=no", "--no-input-default-bindings",
      "--msg-level=all=error", "--idle=no", "--keep-open=no", "--audio-display=no"};
  }

  Strings clip_command(const std::string & path, bool loop) const
  {
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--input-vo-keyboard=no", "--osd-level=0", "--script-opts=osc-visibility=never",
        "--cursor-autohide=always", "--force-window=no"});
    if (loop) {
      cmd.push_back("--loop-file=inf");
    }
    cmd.insert(cmd.end(), mpv_args_.begin(), mpv_args_.end());
    cmd.insert(cmd.end(), clip_args_.begin(), clip_args_.end());
    cmd.insert(cmd.end(), {"--", path});
    return cmd;
  }

  Strings loop_command(const std::string & path, double volume, const std::string & socket) const
  {
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--no-video", "--loop-file=inf", "--volume=" + fun_hardware::format_volume(volume),
        "--input-ipc-server=" + socket});
    cmd.insert(cmd.end(), mpv_args_.begin(), mpv_args_.end());
    cmd.insert(cmd.end(), loop_args_.begin(), loop_args_.end());
    cmd.insert(cmd.end(), {"--", path});
    return cmd;
  }

  static std::shared_ptr<PlayClip::Result> result(uint8_t status)
  {
    auto r = std::make_shared<PlayClip::Result>();
    r->status = status;
    return r;
  }

  static constexpr double LOOP_RETRY_SEC = 5.0;

  bool use_sim_;
  double sim_clip_sec_;
  std::string mpv_path_;
  Strings mpv_args_, clip_args_, loop_args_;
  std::string ipc_dir_;
  ClipLibrary library_;

  rclcpp_action::Server<PlayClip>::SharedPtr server_;
  std::optional<Clip> current_;
  std::map<std::string, Loop> loops_;
  std::map<std::string, rclcpp::Time> loop_retry_at_;  // failed loop -> earliest next try
  int loop_count_ = 0;
  std::vector<std::unique_ptr<MediaProcess>> stopping_;  // replaced or stopped, not yet exited
  rclcpp::Subscription<SoundLoop>::SharedPtr loop_sub_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<ClipPlayerNode>());
  rclcpp::shutdown();
  return 0;
}
