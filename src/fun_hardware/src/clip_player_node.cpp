// clip_player: plays voice lines, videos and sound effects for the brain.
//
// Two backends, same action and topic, so the brain does not care which one runs:
//   use_sim:=true  (default)  logs what it would play; every clip lasts `sim_clip_sec` seconds.
//   use_sim:=false            plays files with mpv.
//
// Real playback uses two long-lived mpv processes (MpvSession), started with the node:
//   screen  one fullscreen window for videos (with their sound) and pictures
//   voice   no window, for sounds (.m4a, .wav)
//   sfx     no window, for /audio/sfx sound effects (on top of the clip)
// A clip is loaded into the one that fits it, so a new clip takes ~0.1 s to appear and the
// picture never jumps in size or shows the desktop. The screen is black when nothing plays.
// Before the first clip the screen is "primed": mpv sets up its video output once at startup
// instead of during the first clip. The voice and sfx players open their audio output at
// startup and never close it (see start_voice). Sound loops are their own mpv each (see below).
//
// Action  /play_clip   (fun_interfaces/action/PlayClip)  one clip at a time
//   - A new goal while one is playing: the old one ends (STATUS_CANCELED), the new one plays.
//   - Cancel: stop now (STATUS_CANCELED).
//   - loop == true: repeat until canceled or replaced.
//   - A picture (.png, .jpg) is a backdrop: it stays on screen until another picture or an idle
//     animation (a looping video) replaces it, or it is canceled. A video plays over it, and
//     when the video ends (or a sound interrupts it) the picture comes back.
//   - No file for the clip, or mpv fails: STATUS_FAILED.
// Topic   /audio/loop  (fun_interfaces/SoundLoop)  looping sounds with a live volume,
//   played on top of the clip (e.g. the Sliders scene's "noooo" / "yeesss" drones).
//   Every loop is its own mpv process. A volume change goes to that mpv through its IPC
//   socket, so the loop keeps its position. Volume 0 stops the loop.
// Topic   /audio/sfx   (fun_interfaces/SoundEffect)  one-shot sound effects on top of the clip
//   (e.g. the Armed Button's button noise). One at a time: a new one cuts off the one playing.
// Topic   /screen/text (fun_interfaces/ScreenText, transient local)  caption-style text on the
//   screen, e.g. the "Sliders" pointer. Drawn by the screen mpv as an osd-overlay (not a
//   subtitle), so it stays on top through every clip, picture and black screen until the next
//   message; "" removes it. If the screen mpv starts again, the text comes back with it.
//
// Clip ID -> file (example: config/clips.yaml):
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
//   mpv_args         (string[], default [])     extra mpv options for every mpv,
//                                               e.g. ["--audio-device=pulse/<sink name>"]
//   clip_args        (string[], default ["--fs", "--panscan=1.0"])  extra mpv options for the screen window only
//   clip_fps         (int, default 0)           the screen shows this many video frames per second
//                                               (mpv drops the rest, for a stop-motion look). 0 = the file's own rate
//                                               (the clips are 10 fps files already, so no filter)
//   loop_args        (string[], default [])     extra mpv options for /audio/loop only
//   ipc_dir          (string, default "/tmp")   where the mpv IPC sockets go
//   sound_start_timeout_sec (double, default 0.5)  a sound (or sound effect) that has not started
//                                               by then is loaded again, once; if it still does
//                                               not start, its goal fails (STATUS_FAILED). 0 = off.
//                                               Sounds start in 0.03-0.15 s on the Pi.
//   video_start_timeout_sec (double, default 1.5)  the same for videos and pictures, which start
//                                               in 0.2-0.5 s (the first one ~0.65 s). 0 = off
//   log_mpv_events   (bool, default false)      log every line the voice, screen and effect mpv
//                                               write (to find out why a clip did not play)

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fun_hardware/backdrop.hpp"
#include "fun_hardware/clip_library.hpp"
#include "fun_hardware/media_process.hpp"
#include "fun_hardware/mpv_session.hpp"
#include "fun_interfaces/action/play_clip.hpp"
#include "fun_interfaces/msg/screen_text.hpp"
#include "fun_interfaces/msg/sound_effect.hpp"
#include "fun_interfaces/msg/sound_loop.hpp"
#include "rclcpp/rclcpp.hpp"
#include "rclcpp_action/rclcpp_action.hpp"

using namespace std::chrono_literals;
using fun_hardware::Backdrop;
using fun_hardware::ClipLibrary;
using fun_hardware::MediaProcess;
using fun_hardware::MpvSession;
using fun_interfaces::action::PlayClip;
using fun_interfaces::msg::ScreenText;
using fun_interfaces::msg::SoundEffect;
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
    clip_args_ = declare_parameter<Strings>("clip_args", Strings{"--fs", "--panscan=1.0"});
    loop_args_ = declare_parameter<Strings>("loop_args", Strings{});
    clip_fps_ = declare_parameter<int>("clip_fps", 0);
    ipc_dir_ = declare_parameter<std::string>("ipc_dir", "/tmp");
    sound_start_timeout_sec_ = declare_parameter<double>("sound_start_timeout_sec", 0.5);
    video_start_timeout_sec_ = declare_parameter<double>("video_start_timeout_sec", 1.5);
    log_mpv_events_ = declare_parameter<bool>("log_mpv_events", false);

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
    sfx_sub_ = create_subscription<SoundEffect>(
      "/audio/sfx", 10, [this](const SoundEffect & msg) {play_sfx(msg.clip_id);});
    // Latched, like the brain's publisher: the current text arrives even if we start later
    screen_text_sub_ = create_subscription<ScreenText>(
      "/screen/text", rclcpp::QoS(1).reliable().transient_local(),
      [this](const ScreenText & msg) {set_screen_text(msg.text);});

    timer_ = create_wall_timer(20ms, [this] {update();});
    if (use_sim_) {
      RCLCPP_INFO(get_logger(), "SIM mode: clips are only logged, each lasts %.1f s", sim_clip_sec_);
    } else {
      RCLCPP_INFO(
        get_logger(), "mpv mode: %zu mapped clips, media_dir '%s'", library_.mapped_count(),
        media_dir.c_str());
      start_screen();
      start_voice();
      start_sfx();
      warm_up();
    }
  }

  ~ClipPlayerNode() override
  {
    // Ask every loop's mpv to quit together, then wait; ~MediaProcess kills any that are left.
    // The two sessions are killed when they are destroyed.
    for (auto & [id, loop] : loops_) {
      if (loop.process) {
        loop.process->stop();
      }
    }
    const auto deadline = std::chrono::steady_clock::now() + 500ms;
    auto all_done = [this] {
        bool done = true;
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
  enum class Kind { VIDEO, IMAGE, AUDIO };
  enum class Channel { SCREEN, VOICE };

  // What a file shows, from its extension: a picture stays up, audio has no window.
  static Kind kind_of(const std::string & path)
  {
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(
      ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {return std::tolower(c);});
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".webp") {
      return Kind::IMAGE;
    }
    if (ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac" || ext == ".m4a") {
      return Kind::AUDIO;
    }
    return Kind::VIDEO;
  }

  struct Clip
  {
    Kind kind = Kind::VIDEO;
    Channel channel = Channel::SCREEN;
    int token = -1;     // names this clip's load in its MpvSession (mpv mode)
    std::string path;
    std::shared_ptr<GoalHandle> goal;
    std::string id;
    bool loop = false;
    rclcpp::Time started;
    double last_feedback_sec = 0.0;
    bool failed = false;   // could not start: report from update()
    bool ended = false;    // mpv says it finished (or failed): report from update()
    uint8_t end_status = PlayClip::Result::STATUS_COMPLETED;
    bool reported_up = false;
  };

  struct Loop
  {
    std::unique_ptr<MediaProcess> process;  // mpv mode only
    float logged_volume = 0.0f;
  };

  const char * tag() const {return use_sim_ ? "[SIM]" : "[mpv]";}

  // ---------------------------------------------------------------- the two sessions

  std::string socket_path(const char * which) const
  {
    return ipc_dir_ + "/fun_" + std::to_string(getpid()) + "_" + which + ".sock";
  }

  void start_screen()
  {
    const std::string socket = socket_path("screen");
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--idle=yes", "--force-window=yes", "--keep-open=yes", "--input-vo-keyboard=no",
        "--osd-level=0", "--script-opts=osc-visibility=never", "--cursor-autohide=always",
        "--image-display-duration=inf", "--input-ipc-server=" + socket});
    cmd.insert(cmd.end(), mpv_args_.begin(), mpv_args_.end());
    cmd.insert(cmd.end(), clip_args_.begin(), clip_args_.end());
    std::string error;
    screen_ = MpvSession::start(cmd, socket, MpvSession::End::LAST_FRAME, error);
    if (screen_) {
      screen_->set_video_fps(clip_fps_);  // videos only; pictures stay as they are
      watch(*screen_, "screen", video_start_timeout_sec_);
      if (!screen_text_.empty()) {
        screen_->overlay(SCREEN_TEXT_OVERLAY, screen_text_ass(screen_text_));  // a restarted mpv
      }
    }
    if (!screen_) {
      RCLCPP_ERROR(get_logger(), "[mpv] cannot start the screen player: %s", error.c_str());
    }
  }

  // The voice mpv never closes its audio output. An mpv that goes idle (after a clip ends, or
  // on stop) closes it, and opening it again (PipeWire through pipewire-pulse) costs ~0.15 s at
  // the start of the next line. So:
  //   --keep-open=yes        a clip that ends stays loaded, so mpv never idles between clips
  //   --keep-open-pause=no   ... and does not pause there either (it would cut off the last
  //                          ~0.35 s still in the buffers)
  //   rest_on(SILENCE)       opens the output at startup, and is loaded in place of a stop and
  //                          once each clip has been heard to its end, so mpv never sits at
  //                          the end of a file (its audio thread spins there; see "Never at the
  //                          end of a file" in mpv_session.hpp)
  // mpv keeps the output for the next file only while the sample rate and channels stay the
  // same, so every voice file must be 48 kHz stereo (.m4a AAC or 16-bit .wav).
  // No --audio-stream-silence: with the output kept open it only delays the next clip
  // (measured on the Pi: 60-140 ms later, most loads). The USB adapter stays awake through
  // scripts/wireplumber/51-usb-audio-no-suspend.conf.
  void start_voice()
  {
    const std::string socket = socket_path("voice");
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--idle=yes", "--no-video", "--force-window=no", "--keep-open=yes",
        "--keep-open-pause=no", "--input-ipc-server=" + socket});
    cmd.insert(cmd.end(), mpv_args_.begin(), mpv_args_.end());
    std::string error;
    voice_ = MpvSession::start(cmd, socket, MpvSession::End::SOUND_PLAYED, error);
    if (!voice_) {
      RCLCPP_ERROR(get_logger(), "[mpv] cannot start the sound player: %s", error.c_str());
      return;
    }
    watch(*voice_, "voice", sound_start_timeout_sec_);
    voice_->rest_on(SILENCE);
  }

  // Sound effects get their own mpv, so they never stop the clip. Loading a new one into it
  // replaces the one playing, which is the cut-off we want.
  // Like the voice mpv (see start_voice), the effects mpv never closes its audio output:
  // keep-open so it never idles, keep-open-pause=no so it does not pause at the end of an
  // effect, and the warm-up (rest_on) opens the output at startup, so the first press is as
  // fast as the rest. All effect files must be 48 kHz stereo 16-bit WAV, with no silence
  // before the sound.
  void start_sfx()
  {
    const std::string socket = socket_path("sfx");
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--idle=yes", "--no-video", "--force-window=no", "--keep-open=yes",
        "--keep-open-pause=no", "--input-ipc-server=" + socket});
    cmd.insert(cmd.end(), mpv_args_.begin(), mpv_args_.end());
    std::string error;
    sfx_ = MpvSession::start(cmd, socket, MpvSession::End::SOUND_PLAYED, error);
    if (!sfx_) {
      RCLCPP_ERROR(get_logger(), "[mpv] cannot start the sound effect player: %s", error.c_str());
      return;
    }
    watch(*sfx_, "sfx", sound_start_timeout_sec_);
    sfx_->rest_on(SILENCE);
  }

  // The start watchdog (see MpvSession::set_start_timeout) and, if asked, mpv's own lines.
  void watch(MpvSession & session, const char * name, double start_timeout_sec)
  {
    session.set_start_timeout(start_timeout_sec);
    if (log_mpv_events_) {
      session.set_line_logger(
        [this, name](const std::string & line) {
          RCLCPP_INFO(get_logger(), "[mpv %s] %s", name, line.c_str());
        });
    }
  }

  // The session for a channel, started again if it is not running.
  MpvSession * session(Channel channel)
  {
    auto & s = channel == Channel::SCREEN ? screen_ : voice_;
    if (!s) {
      if (channel == Channel::SCREEN) {
        start_screen();
      } else {
        start_voice();
      }
    }
    return s.get();
  }

  // Preload: ask the OS to read every clip into memory, and make the screen mpv set up its
  // video output once, now, so the first real clip is as fast as the rest.
  void warm_up()
  {
    std::string video;
    for (const auto & path : library_.all_files()) {
#ifdef __linux__
      const int fd = open(path.c_str(), O_RDONLY);
      if (fd >= 0) {
        posix_fadvise(fd, 0, 0, POSIX_FADV_WILLNEED);
        close(fd);
      }
#endif
      if (video.empty() && kind_of(path) == Kind::VIDEO) {
        video = path;
      }
    }
    if (screen_ && !video.empty()) {
      screen_->prime(video);
    }
    // The voice and sound effect players open their audio output when they start (rest_on).
  }

  // ---------------------------------------------------------------- starting clips

  void start(const std::shared_ptr<GoalHandle> goal)
  {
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
      if (!file.found()) {
        RCLCPP_ERROR(get_logger(), "[mpv] cannot play %s: %s", clip.id.c_str(), file.error.c_str());
        // A clip that cannot play changes nothing: what is playing goes on (a missing sound used
        // to stop the screen, as if it were a video). Fail it from update(), not from inside the
        // accept callback.
        unplayable_.push_back(goal);
        return;
      }
      clip.kind = kind_of(file.path);
      clip.channel = clip.kind == Kind::AUDIO ? Channel::VOICE : Channel::SCREEN;
      clip.path = file.path;
      if (MpvSession * s = session(clip.channel)) {
        clip.token = s->load(file.path, clip.loop);
        RCLCPP_INFO(
          get_logger(), "[mpv] playing: %s%s (%s)", clip.id.c_str(), looping, file.path.c_str());
      } else {
        RCLCPP_ERROR(get_logger(), "[mpv] cannot play %s: no player", clip.id.c_str());
        clip.failed = true;
      }
    }

    // The new clip is already loading. Now the old ones end.
    bool screen_stopped = false;
    if (clip.kind == Kind::IMAGE) {
      // A picture replaces everything: the clip playing and any older picture.
      end_old(current_, clip, screen_stopped);
      end_old(backdrop_, clip, screen_stopped);
      backdrop_rules_.picture_started(clip.path, !clip.failed);
      backdrop_ = std::move(clip);
    } else {
      end_old(current_, clip, screen_stopped);
      if (clip.kind == Kind::VIDEO && clip.loop) {
        end_old(backdrop_, clip, screen_stopped);  // an idle animation takes over the screen
        backdrop_rules_.idle_loop_started();
      }
      current_ = std::move(clip);
      if (screen_stopped) {
        apply(backdrop_rules_.video_gone());  // a sound replaced a video: the picture comes back
      }
    }
  }

  // The goal in `slot` ends because `next` took over. `next` was loaded already: if it is on
  // the same session it has replaced the old file by itself, otherwise the old one is stopped.
  void end_old(std::optional<Clip> & slot, const Clip & next, bool & screen_stopped)
  {
    if (!slot) {
      return;
    }
    if (slot->goal->is_active()) {
      RCLCPP_INFO(get_logger(), "%s interrupted: %s", tag(), slot->id.c_str());
      slot->goal->abort(result(PlayClip::Result::STATUS_CANCELED));
    }
    if (!use_sim_ && !slot->failed && !slot->ended) {
      const bool replaced_by_load = next.token >= 0 && next.channel == slot->channel;
      if (!replaced_by_load) {
        if (slot->channel == Channel::SCREEN) {
          if (screen_) {
            screen_->stop();
          }
          screen_stopped = true;
        } else if (voice_) {
          voice_->stop();
        }
      }
    }
    slot.reset();
  }

  // Do what the backdrop rules say: bring the picture back, or blank the screen.
  void apply(const Backdrop::Step & step)
  {
    if (use_sim_ || !screen_) {
      return;
    }
    if (step.show_picture && backdrop_) {
      backdrop_->token = screen_->load(backdrop_rules_.path(), false);
      backdrop_->reported_up = false;
    }
    if (step.blank_screen) {
      screen_->stop();
    }
  }

  // ---------------------------------------------------------------- the 20 ms tick

  void update()
  {
    for (const auto & goal : unplayable_) {
      if (goal->is_active()) {
        goal->abort(result(PlayClip::Result::STATUS_FAILED));
      }
    }
    unplayable_.clear();
    reap_stopped();
    check_loops();
    pump_sessions();
    pump_sfx();
    update_slot(current_);
    update_slot(backdrop_);
  }

  void pump_sessions()
  {
    for (const Channel channel : {Channel::SCREEN, Channel::VOICE}) {
      auto & s = channel == Channel::SCREEN ? screen_ : voice_;
      if (!s) {
        continue;
      }
      for (const auto & event : s->poll()) {
        on_event(channel, event);
      }
      if (!s->alive()) {
        RCLCPP_ERROR(
          get_logger(), "[mpv] the %s player stopped (%s); it starts again with the next clip",
          channel == Channel::SCREEN ? "screen" : "sound", s->exit_info().c_str());
        for (auto * slot : {&current_, &backdrop_}) {
          if (*slot && (*slot)->channel == channel) {
            (*slot)->ended = true;
            (*slot)->end_status = PlayClip::Result::STATUS_FAILED;
          }
        }
        s.reset();
      }
    }
  }

  void on_event(Channel channel, const MpvSession::Event & event)
  {
    for (auto * slot : {&current_, &backdrop_}) {
      if (!*slot || (*slot)->channel != channel || (*slot)->token != event.token) {
        continue;
      }
      Clip & clip = **slot;
      if (event.type == MpvSession::Event::Type::RELOADED) {
        RCLCPP_WARN(
          get_logger(), "[mpv] %s did not start in %.1f s, reloading", clip.id.c_str(),
          channel == Channel::SCREEN ? video_start_timeout_sec_ : sound_start_timeout_sec_);
      } else if (event.type == MpvSession::Event::Type::PLAYING) {
        if (!clip.reported_up) {
          clip.reported_up = true;
          RCLCPP_INFO(
            get_logger(), "[mpv] on screen / audible: %s (%.2f s after the request)",
            clip.id.c_str(), (now() - clip.started).seconds());
        }
      } else {
        clip.ended = true;
        if (event.reason == "eof") {
          clip.end_status = PlayClip::Result::STATUS_COMPLETED;
        } else {
          clip.end_status = PlayClip::Result::STATUS_FAILED;
          RCLCPP_ERROR(get_logger(), "[mpv] %s failed (%s)", clip.id.c_str(), event.reason.c_str());
        }
      }
      return;
    }
  }

  // Finish, cancel or send feedback for the clip in `slot`.
  void update_slot(std::optional<Clip> & slot)
  {
    if (!slot) {
      return;
    }
    Clip & clip = *slot;

    if (!clip.goal->is_active()) {
      slot.reset();
      return;
    }
    if (clip.goal->is_canceling()) {
      RCLCPP_INFO(get_logger(), "%s stopped: %s", tag(), clip.id.c_str());
      clip.goal->canceled(result(PlayClip::Result::STATUS_CANCELED));
      stop_for_cancel(slot);
      slot.reset();
      return;
    }
    if (clip.failed) {
      clip.goal->abort(result(PlayClip::Result::STATUS_FAILED));
      if (&slot == &backdrop_) {
        backdrop_rules_.picture_gone();
      }
      slot.reset();
      return;
    }
    if (clip.ended) {
      if (clip.end_status == PlayClip::Result::STATUS_COMPLETED) {
        RCLCPP_INFO(get_logger(), "[mpv] finished: %s", clip.id.c_str());
        clip.goal->succeed(result(PlayClip::Result::STATUS_COMPLETED));
      } else {
        clip.goal->abort(result(PlayClip::Result::STATUS_FAILED));
      }
      const bool video_ended = &slot == &current_ && clip.channel == Channel::SCREEN;
      if (&slot == &backdrop_) {
        backdrop_rules_.picture_gone();
      }
      slot.reset();
      if (video_ended) {
        apply(backdrop_rules_.video_gone());
      }
      return;
    }

    const double elapsed = (now() - clip.started).seconds();
    if (use_sim_ && !clip.loop && elapsed >= sim_clip_sec_) {
      RCLCPP_INFO(get_logger(), "[SIM] finished: %s", clip.id.c_str());
      clip.goal->succeed(result(PlayClip::Result::STATUS_COMPLETED));
      slot.reset();
      return;
    }
    if (elapsed - clip.last_feedback_sec >= 0.5) {
      clip.last_feedback_sec = elapsed;
      auto feedback = std::make_shared<PlayClip::Feedback>();
      feedback->elapsed_sec = static_cast<float>(elapsed);
      clip.goal->publish_feedback(feedback);
    }
  }

  // The brain canceled the clip in `slot` (a stop). Its goal is done; stop what it was playing.
  void stop_for_cancel(std::optional<Clip> & slot)
  {
    if (use_sim_) {
      return;
    }
    const Clip & clip = *slot;
    if (clip.channel == Channel::VOICE) {
      if (voice_) {
        voice_->stop();
      }
      return;
    }
    if (&slot == &current_) {
      if (screen_) {
        screen_->stop();
      }
      apply(backdrop_rules_.video_gone());  // the picture under the video comes back
    } else {
      // Nothing playing over the picture: the screen goes black.
      apply(backdrop_rules_.picture_canceled(current_ && current_->channel == Channel::SCREEN));
    }
  }

  // ---------------------------------------------------------------- screen text

  // Caption style: white, a thick black outline and a soft shadow, bottom centre. Sizes are on
  // the overlay's 720-high canvas (fs 56 = letters about 1/13 of the screen height).
  static std::string screen_text_ass(const std::string & text)
  {
    return R"({\an2\fs56\bord3.5\shad1.5\1c&HFFFFFF&\3c&H000000&\4c&H000000&\4a&H60&})" +
           fun_hardware::ass_escape(text);
  }

  void set_screen_text(const std::string & text)
  {
    if (text == screen_text_) {
      return;
    }
    screen_text_ = text;
    if (text.empty()) {
      RCLCPP_INFO(get_logger(), "%s screen text cleared", tag());
    } else {
      RCLCPP_INFO(get_logger(), "%s screen text: %s", tag(), text.c_str());
    }
    if (use_sim_) {
      return;
    }
    // The screen mpv draws it. If it is not running, start_screen() shows it when it starts.
    if (MpvSession * s = session(Channel::SCREEN)) {
      s->overlay(SCREEN_TEXT_OVERLAY, text.empty() ? "" : screen_text_ass(text));
    }
  }

  // ---------------------------------------------------------------- sound effects

  void play_sfx(const std::string & clip_id)
  {
    if (use_sim_) {
      RCLCPP_INFO(get_logger(), "[SIM] sound effect: %s", clip_id.c_str());
      return;
    }
    const auto file = library_.find(clip_id);
    if (!file.found()) {
      RCLCPP_ERROR(
        get_logger(), "[mpv] cannot play sound effect %s: %s", clip_id.c_str(), file.error.c_str());
      return;
    }
    if (!sfx_) {
      start_sfx();
    }
    if (!sfx_) {
      return;
    }
    sfx_->load(file.path, false);  // cuts off the one playing, if any
    RCLCPP_INFO(get_logger(), "[mpv] sound effect: %s (%s)", clip_id.c_str(), file.path.c_str());
  }

  // Nobody waits for a sound effect to end: only notice if its mpv died.
  void pump_sfx()
  {
    if (!sfx_) {
      return;
    }
    for (const auto & event : sfx_->poll()) {
      if (event.type == MpvSession::Event::Type::RELOADED) {
        RCLCPP_WARN(
          get_logger(), "[mpv] a sound effect did not start in %.1f s, reloading",
          sound_start_timeout_sec_);
      } else if (event.type == MpvSession::Event::Type::ENDED && event.reason != "eof") {
        RCLCPP_ERROR(get_logger(), "[mpv] a sound effect failed (%s)", event.reason.c_str());
      }
    }
    if (!sfx_->alive()) {
      RCLCPP_ERROR(
        get_logger(), "[mpv] the sound effect player stopped (%s); it starts again with the next one",
        sfx_->exit_info().c_str());
      sfx_.reset();
    }
  }

  // ---------------------------------------------------------------- sound loops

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
      "--msg-level=all=error", "--audio-display=no"};
  }

  Strings loop_command(const std::string & path, double volume, const std::string & socket) const
  {
    Strings cmd = base_command();
    cmd.insert(
      cmd.end(), {"--idle=no", "--keep-open=no", "--no-video", "--loop-file=inf",
        "--volume=" + fun_hardware::format_volume(volume), "--input-ipc-server=" + socket});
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
  static constexpr int SCREEN_TEXT_OVERLAY = 1;  // osd-overlay id of the screen text
  // Endless silence (no duration) in the format of the voice and effect files (48 kHz stereo;
  // mpv converts between AAC's float and WAV's 16-bit without reopening its output). Loading it
  // opens the audio output, and the sound players rest on it between clips; see start_voice.
  static constexpr const char * SILENCE =
    "av://lavfi:anullsrc=r=48000:cl=stereo,aformat=sample_fmts=s16";

  bool use_sim_;
  double sim_clip_sec_;
  std::string mpv_path_;
  Strings mpv_args_, clip_args_, loop_args_;
  int clip_fps_ = 0;
  std::string ipc_dir_;
  double sound_start_timeout_sec_ = 0.5;
  double video_start_timeout_sec_ = 1.5;
  bool log_mpv_events_ = false;
  ClipLibrary library_;

  rclcpp_action::Server<PlayClip>::SharedPtr server_;
  std::unique_ptr<MpvSession> screen_;   // videos and pictures (mpv mode)
  std::unique_ptr<MpvSession> voice_;    // sounds (mpv mode)
  std::unique_ptr<MpvSession> sfx_;      // sound effects on top (mpv mode)
  std::optional<Clip> current_;   // the video or sound playing now
  std::optional<Clip> backdrop_;  // the picture under it, if any
  std::vector<std::shared_ptr<GoalHandle>> unplayable_;  // no file: fail from update()
  Backdrop backdrop_rules_;       // which picture to show again when the video on top ends
  std::map<std::string, Loop> loops_;
  std::map<std::string, rclcpp::Time> loop_retry_at_;  // failed loop -> earliest next try
  int loop_count_ = 0;
  std::vector<std::unique_ptr<MediaProcess>> stopping_;  // stopped loops, not yet exited
  std::string screen_text_;  // shown on the screen now ("" = none)
  rclcpp::Subscription<SoundLoop>::SharedPtr loop_sub_;
  rclcpp::Subscription<SoundEffect>::SharedPtr sfx_sub_;
  rclcpp::Subscription<ScreenText>::SharedPtr screen_text_sub_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<ClipPlayerNode>());
  rclcpp::shutdown();
  return 0;
}
