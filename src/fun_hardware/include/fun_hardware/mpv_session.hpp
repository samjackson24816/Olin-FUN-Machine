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
//   poll()            call often; returns what happened since the last call, by token
//
// mpv's protocol: https://mpv.io/manual/stable/#json-ipc

#pragma once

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
  long entry_id = -1;    // playlist_entry_id of an event, or of a loadfile reply
  long request_id = -1;  // REPLY: the request_id we sent
  bool ok = false;       // REPLY: "error" is "success"
};

MpvLine parse_mpv_line(const std::string & line);

// `text` as a JSON string with its quotes ("a \"b\"" -> "\"a \\\"b\\\"\"").
std::string json_quote(const std::string & text);

class MpvSession
{
public:
  struct Event
  {
    enum class Type { PLAYING, ENDED };
    Type type;
    int token;
    std::string reason;  // ENDED: "eof" (played to the end) or "error"
  };

  // hold_last_frame: at the end of a file keep its last picture on screen (mpv --keep-open=yes)
  // and report the end when mpv says it reached it. Without it mpv drops to its idle screen
  // and the end is the end-file event.
  static std::unique_ptr<MpvSession> start(
    const std::vector<std::string> & command, const std::string & socket, bool hold_last_frame,
    std::string & error);

  int load(const std::string & path, bool loop);
  void stop();
  void prime(const std::string & path);
  // Show only this many video frames per second (mpv drops the rest). 0 = every frame. Stills
  // (pictures) are left alone: the fps filter would leave them black.
  void set_video_fps(int fps) {video_fps_ = fps;}

  std::vector<Event> poll();

  bool alive() const {return !exited_;}
  const std::string & exit_info() const {return exit_info_;}

private:
  MpvSession(std::unique_ptr<MediaProcess> process, bool hold_last_frame);
  void send_load(int token, const std::string & path);
  void apply_fps(const std::string & path);

  std::unique_ptr<MediaProcess> process_;
  bool hold_last_frame_;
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
