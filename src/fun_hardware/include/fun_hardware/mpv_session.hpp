// MpvSession: one long-lived mpv that clips are loaded into.
//
// Starting an mpv per clip costs about 1.3 s on the Pi (a new window that first appears small
// and windowed before it goes fullscreen). One mpv that stays open takes a new file in about
// 0.1 s, and the picture never jumps in size. The session keeps its window open and shows
// black (not the desktop) when nothing is loaded.
//
//   load(path, loop)  replaces whatever is playing; returns a token that names this load
//   stop()            stops playback (the window stays)
//   prime(path)       loads a file paused, once, so mpv sets up its video output before the first
//                     real clip (the first load takes ~0.65 s, every later one ~0.1 s)
//   rest_on(silence)  sound-only sessions: keep mpv's audio output open for good (see below)
//   overlay(id, ass)  text drawn on top of whatever is shown (mpv's osd-overlay)
//   poll()            call often; returns what happened since the last call, by token
//   set_start_timeout(sec)  start watchdog (see below)
//
// Every session runs mpv with --keep-open=yes: a file that ends stays loaded until the next
// one replaces it, so mpv never goes idle between clips. An idle mpv closes its audio output,
// and opening it again costs ~0.15 s on the Pi at the start of the next clip.
//
// Never at the end of a file (sound sessions with rest_on()): mpv sitting at the end of a file
// with --keep-open-pause=no, not paused, spins its audio thread at 20-100% of a core (seen on
// the Pi: the voice and effects players each took up to a full core while idle, and the sound
// went choppy). Pausing there is no cure: a pause at the end of a very short file sometimes
// hangs mpv 0.40 for good. So the rest silence is endless, and once a sound has been heard to
// its end (End::SOUND_PLAYED) the session loads that silence again, unless a newer load came
// first. mpv is then always playing something, and its audio output stays open.
//
// Start watchdog: now and then mpv takes a file and never starts playing it (seen once on the
// Pi: a sound that never played, with no error). With set_start_timeout(sec), a load that has
// not started (playback-restart) after `sec` is loaded again, once (Event RELOADED); if that
// does not start within `sec` either, the session stops it and reports ENDED "no-start".
//
// mpv's protocol: https://mpv.io/manual/stable/#json-ipc

#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fun_hardware/media_process.hpp"

namespace fun_hardware
{

// One line from mpv, reduced to what the session needs.
struct MpvLine
{
  enum class Kind { OTHER, EVENT, REPLY };
  Kind kind = Kind::OTHER;
  std::string event;     // EVENT: "start-file", "playback-restart", "end-file", "property-change"
  std::string reason;    // end-file: "eof", "stop", "error", ...
  std::string name;      // property-change: the property
  bool data_true = false;  // property-change: the new value is true
  bool has_number = false;  // "data" is a number (a property-change, or a get_property reply)
  double number = 0.0;      // that number
  long entry_id = -1;    // playlist_entry_id of an event, or of a loadfile reply
  long request_id = -1;  // REPLY: the request_id we sent
  bool ok = false;       // REPLY: "error" is "success"
};

MpvLine parse_mpv_line(const std::string & line);

// `text` as a JSON string with its quotes ("a \"b\"" -> "\"a \\\"b\\\"\"").
std::string json_quote(const std::string & text);

// `text` for an ASS event, shown as typed: { } and \ are not read as ASS codes, and a newline
// character starts a new line.
std::string ass_escape(const std::string & text);

// The IPC line that sets overlay `id` to these ASS events (one per line, override tags allowed),
// drawn on a canvas `res_y` high (its width follows the window's shape). "" removes it.
std::string osd_overlay_line(int id, const std::string & ass_events, int res_y);

class MpvSession
{
public:
  struct Event
  {
    // RELOADED: the load did not start in time and was loaded again (see set_start_timeout)
    enum class Type { PLAYING, ENDED, RELOADED };
    Type type;
    int token;
    std::string reason;  // ENDED: "eof" (played to the end), "error" or "no-start"
  };

  // When a file counts as played to its end (ENDED "eof"). mpv must run with --keep-open=yes.
  enum class End
  {
    // When mpv reaches the end (eof-reached). A video's last picture stays on screen.
    LAST_FRAME,
    // When the speaker has played the last of the sound. mpv reaches the end of a sound file
    // once it has handed all of it to PipeWire, ~0.35 s before it is heard (mpv's and
    // PipeWire's buffers), and loading the next file then throws that sound away. So at
    // eof-reached the session asks mpv how much is still to be heard (time-remaining, which
    // counts the output latency) and reports the end when that has played.
    SOUND_PLAYED,
  };

  static std::unique_ptr<MpvSession> start(
    const std::vector<std::string> & command, const std::string & socket, End end,
    std::string & error);

  int load(const std::string & path, bool loop);
  void stop();
  void prime(const std::string & path);
  // Load `silence` (an endless silent source, e.g. av://lavfi:anullsrc with no duration) now,
  // which opens mpv's audio output before the first clip, again in place of every stop() (a
  // stopped mpv goes idle and closes its output), and after every sound has been heard to its
  // end (see "Never at the end of a file"). Nothing is reported about these loads.
  void rest_on(const std::string & silence);
  // Show only this many video frames per second (mpv drops the rest). 0 = every frame. Stills
  // (pictures) are left alone: the fps filter would leave them black.
  void set_video_fps(int fps) {video_fps_ = fps;}
  // A load that has not started after this many seconds is loaded again, once (see the top).
  // 0 = off. The warm-up and silence loads are not watched.
  void set_start_timeout(double sec) {start_timeout_sec_ = sec;}
  // Every line mpv writes goes here too, before it is handled (for debugging).
  void set_line_logger(std::function<void(const std::string &)> logger)
  {
    line_logger_ = std::move(logger);
  }
  // Text on top of the picture (osd-overlay, ASS events on a 720-high canvas). It is not a
  // subtitle: it stays up through every load and stop until it is replaced or removed (""), and
  // --osd-level does not hide it. mpv draws it again only when it changes, so it costs nothing
  // while it stays the same.
  void overlay(int id, const std::string & ass_events);

  std::vector<Event> poll();

  bool alive() const {return !exited_;}
  const std::string & exit_info() const {return exit_info_;}

private:
  MpvSession(std::unique_ptr<MediaProcess> process, End end);
  void send_load(int token, const std::string & path);
  void apply_fps(const std::string & path);
  void load_silence();

  std::unique_ptr<MediaProcess> process_;
  End end_;
  std::string silence_;   // rest_on(): loaded in place of stop()
  int silence_token_ = -1;  // the last silence load (nothing is reported about it)
  int draining_token_ = -1;  // SOUND_PLAYED: reached its end, the rest is still being heard
  std::chrono::steady_clock::time_point heard_at_;  // ... until then (once mpv has said)
  bool heard_at_known_ = false;
  // mpv now and then says eof-reached right after a sound starts; time-remaining then shows
  // most of it still to play. The session asks again (requery_at_) until it drops, and reports
  // the end by drain_deadline_ at the latest (see poll()).
  std::chrono::steady_clock::time_point requery_at_;
  bool requery_pending_ = false;
  std::chrono::steady_clock::time_point drain_deadline_;
  bool drain_deadline_known_ = false;
  void reset_drain();
  void rest_after(int token);
  void ask_time_remaining();
  void watch_start(int token, const std::string & path, bool loop);
  void check_start(std::vector<Event> & events);
  double start_timeout_sec_ = 0.0;
  int watched_token_ = -1;     // the load waiting for its playback-restart (-1 = none)
  std::string watched_path_;
  bool watched_loop_ = false;
  bool watched_reloaded_ = false;
  std::chrono::steady_clock::time_point watched_since_;
  std::function<void(const std::string &)> line_logger_;
  int video_fps_ = 0;
  int applied_fps_ = -1;  // the frame rate last given to mpv (-1 = not yet)
  int next_token_ = 0;
  std::map<long, int> entry_token_;  // mpv's playlist entry -> our token
  long unresolved_start_ = -1;       // an entry that started before its reply told us its token
  int current_token_ = -1;           // the load that is on screen / playing now
  int playing_reported_ = -1;
  int priming_token_ = -1;
  bool exited_ = false;
  std::string exit_info_;
};

}  // namespace fun_hardware
