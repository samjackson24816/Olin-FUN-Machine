#include "fun_hardware/mpv_session.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <utility>

namespace fun_hardware
{

namespace
{
// The text after `"key":` up to a quote, for a string value. False when the key is missing.
bool find_string(const std::string & line, const std::string & key, std::string & out)
{
  const std::string needle = "\"" + key + "\":\"";
  const auto at = line.find(needle);
  if (at == std::string::npos) {
    return false;
  }
  out.clear();
  for (size_t i = at + needle.size(); i < line.size() && line[i] != '"'; i++) {
    if (line[i] == '\\' && i + 1 < line.size()) {
      i++;
    }
    out += line[i];
  }
  return true;
}

// The integer after `"key":`. False when the key is missing or not followed by a number.
bool find_int(const std::string & line, const std::string & key, long & out)
{
  const std::string needle = "\"" + key + "\":";
  const auto at = line.find(needle);
  if (at == std::string::npos) {
    return false;
  }
  const char * begin = line.c_str() + at + needle.size();
  char * end = nullptr;
  const long value = std::strtol(begin, &end, 10);
  if (end == begin) {
    return false;
  }
  out = value;
  return true;
}

// The number after `"key":`. False when the key is missing or not followed by a number.
bool find_double(const std::string & line, const std::string & key, double & out)
{
  const std::string needle = "\"" + key + "\":";
  const auto at = line.find(needle);
  if (at == std::string::npos) {
    return false;
  }
  const char * begin = line.c_str() + at + needle.size();
  char * end = nullptr;
  const double value = std::strtod(begin, &end);
  if (end == begin) {
    return false;
  }
  out = value;
  return true;
}
}  // namespace

MpvLine parse_mpv_line(const std::string & line)
{
  MpvLine out;
  std::string text;
  if (find_string(line, "event", text)) {
    out.kind = MpvLine::Kind::EVENT;
    out.event = text;
    if (find_string(line, "reason", text)) {
      out.reason = text;
    }
    if (find_string(line, "name", text)) {
      out.name = text;
    }
    out.data_true = line.find("\"data\":true") != std::string::npos;
    out.has_number = find_double(line, "data", out.number);
    find_int(line, "playlist_entry_id", out.entry_id);
    return out;
  }
  if (find_string(line, "error", text)) {
    out.kind = MpvLine::Kind::REPLY;
    out.ok = text == "success";
    find_int(line, "request_id", out.request_id);
    find_int(line, "playlist_entry_id", out.entry_id);
    out.has_number = find_double(line, "data", out.number);
  }
  return out;
}

std::string json_quote(const std::string & text)
{
  std::string out = "\"";
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          out += ' ';
        } else {
          out += c;
        }
    }
  }
  return out + "\"";
}

std::string ass_escape(const std::string & text)
{
  std::string out;
  for (const char c : text) {
    switch (c) {
      // A zero-width no-break space after a backslash, so "\N" or "\b1" stay as typed
      case '\\': out += "\\\xEF\xBB\xBF"; break;
      case '{': out += "\\{"; break;
      case '}': out += "\\}"; break;
      case '\n': out += "\\N"; break;
      case '\r': break;
      default: out += c;
    }
  }
  return out;
}

std::string osd_overlay_line(int id, const std::string & ass_events, int res_y)
{
  const std::string head = R"({"command":{"name":"osd-overlay","id":)" + std::to_string(id);
  if (ass_events.empty()) {
    return head + R"(,"format":"none","data":""}})";
  }
  return head + R"(,"format":"ass-events","data":)" + json_quote(ass_events) +
         R"(,"res_x":0,"res_y":)" + std::to_string(res_y) + "}}";
}

MpvSession::MpvSession(std::unique_ptr<MediaProcess> process, End end)
: process_(std::move(process)), end_(end)
{
}

std::unique_ptr<MpvSession> MpvSession::start(
  const std::vector<std::string> & command, const std::string & socket, End end,
  std::string & error)
{
  auto process = MediaProcess::start(command, socket, error);
  if (!process) {
    return nullptr;
  }
  process->enable_events();
  // Tells us when a file has reached its end (with --keep-open mpv then keeps it loaded).
  process->send_line(R"({"command":["observe_property",3,"eof-reached"]})");
  return std::unique_ptr<MpvSession>(new MpvSession(std::move(process), end));
}

// request_id of a get_property time-remaining: this + the token. Below it, a request_id is the
// token of a loadfile.
static constexpr long TIME_REMAINING_REQUEST = 1000000000;
// SOUND_PLAYED: a time-remaining up to this is trusted (mpv and PipeWire hold ~0.35 s).
static constexpr double DRAIN_TRUST_SEC = 0.6;
// ... above it, ask again this often ...
static constexpr double DRAIN_REQUERY_SEC = 0.1;
// ... and report the end no later than the first answer plus this, whatever mpv says.
static constexpr double DRAIN_SLACK_SEC = 1.0;

static std::chrono::steady_clock::duration seconds(double s)
{
  return std::chrono::duration_cast<std::chrono::steady_clock::duration>(
    std::chrono::duration<double>(s));
}

// True for a picture file (by its extension).
static bool is_picture(const std::string & path)
{
  const auto dot = path.rfind('.');
  if (dot == std::string::npos) {
    return false;
  }
  std::string ext = path.substr(dot + 1);
  for (char & c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp" || ext == "webp";
}

// The frame-rate filter goes on for videos and off for pictures, only when that changes.
void MpvSession::apply_fps(const std::string & path)
{
  const int want = is_picture(path) ? 0 : video_fps_;
  if (want == applied_fps_) {
    return;
  }
  applied_fps_ = want;
  const std::string filter = want > 0 ? "fps=" + std::to_string(want) : "";
  process_->send_line(
    R"({"command":["set_property","vf",)" + json_quote(filter) + "]}");
}

void MpvSession::send_load(int token, const std::string & path)
{
  apply_fps(path);
  // request_id is the token: mpv's reply to loadfile names the playlist entry it made.
  process_->send_line(
    R"({"command":["loadfile",)" + json_quote(path) + R"(,"replace"],"request_id":)" +
    std::to_string(token) + "}");
}

int MpvSession::load(const std::string & path, bool loop)
{
  const int token = ++next_token_;
  priming_token_ = -1;  // a real clip overrides the warm-up
  draining_token_ = -1;  // and the clip whose last sound was still playing is over
  process_->send_line(R"({"command":["set_property","pause",false]})");
  process_->send_line(
    std::string(R"({"command":["set_property","loop-file",)") + (loop ? "\"inf\"" : "\"no\"") +
    "]}");
  send_load(token, path);
  watch_start(token, path, loop);
  return token;
}

void MpvSession::watch_start(int token, const std::string & path, bool loop)
{
  watched_token_ = start_timeout_sec_ > 0.0 ? token : -1;
  watched_path_ = path;
  watched_loop_ = loop;
  watched_reloaded_ = false;
  watched_since_ = std::chrono::steady_clock::now();
}

// The start watchdog (see the header): reload a load that has not started, once, then give up.
void MpvSession::check_start(std::vector<Event> & events)
{
  if (watched_token_ < 0 ||
    std::chrono::steady_clock::now() - watched_since_ < seconds(start_timeout_sec_))
  {
    return;
  }
  const int token = watched_token_;
  if (!watched_reloaded_) {
    // Same token: the reply names the new playlist entry, so its events count for this load.
    draining_token_ = -1;
    reset_drain();
    if (end_ == End::LAST_FRAME) {
      // the screen's keep-open pause can stick (see playback-restart in poll())
      process_->send_line(R"({"command":["set_property","pause",false]})");
    }
    process_->send_line(
      std::string(R"({"command":["set_property","loop-file",)") +
      (watched_loop_ ? "\"inf\"" : "\"no\"") + "]}");
    send_load(token, watched_path_);
    watched_reloaded_ = true;
    watched_since_ = std::chrono::steady_clock::now();
    events.push_back({Event::Type::RELOADED, token, ""});
    return;
  }
  stop();  // so it cannot start late, after its clip was given up
  watched_token_ = -1;
  events.push_back({Event::Type::ENDED, token, "no-start"});
}

void MpvSession::stop()
{
  if (!silence_.empty()) {
    load_silence();  // keeps the audio output open; a stopped mpv would close it
    return;
  }
  priming_token_ = -1;
  draining_token_ = -1;
  watched_token_ = -1;
  process_->send_line(R"({"command":["stop"]})");
}

void MpvSession::overlay(int id, const std::string & ass_events)
{
  process_->send_line(osd_overlay_line(id, ass_events, 720));
}

void MpvSession::rest_on(const std::string & silence)
{
  silence_ = silence;
  load_silence();
}

void MpvSession::load_silence()
{
  silence_token_ = load(silence_, false);
  watched_token_ = -1;  // nothing is reported about the silence
}

void MpvSession::prime(const std::string & path)
{
  const int token = ++next_token_;
  priming_token_ = token;
  draining_token_ = -1;
  watched_token_ = -1;
  process_->send_line(R"({"command":["set_property","pause",true]})");
  process_->send_line(R"({"command":["set_property","loop-file","no"]})");
  send_load(token, path);
}

std::vector<MpvSession::Event> MpvSession::poll()
{
  std::vector<Event> events;
  if (const auto exit = process_->poll()) {
    if (!exited_) {
      exited_ = true;
      exit_info_ = exit->how;
    }
  }

  std::string raw;
  while (process_->next_line(raw)) {
    if (line_logger_) {
      line_logger_(raw);
    }
    const MpvLine line = parse_mpv_line(raw);

    if (line.kind == MpvLine::Kind::REPLY && line.request_id > TIME_REMAINING_REQUEST) {
      // time-remaining for a sound that reached its end
      if (line.request_id - TIME_REMAINING_REQUEST == draining_token_ && !heard_at_known_) {
        const auto now = std::chrono::steady_clock::now();
        const double rest = line.ok && line.has_number ? std::max(line.number, 0.0) : 0.0;
        if (!drain_deadline_known_) {
          // Whatever mpv says, the sound is over by then (see the stuck case below).
          drain_deadline_ = now + seconds(rest + DRAIN_SLACK_SEC);
          drain_deadline_known_ = true;
        }
        if (rest <= DRAIN_TRUST_SEC) {
          heard_at_ = now + seconds(rest);
          heard_at_known_ = true;
        } else if (now >= drain_deadline_) {
          heard_at_ = now;  // mpv never said it dropped: give up waiting
          heard_at_known_ = true;
        } else {
          // mpv's buffers hold ~0.35 s, so more than that left means mpv said eof-reached early.
          // On the Pi it sometimes does, right after a voice clip starts (seen with .m4a lines
          // after the player sat idle a while): time-remaining then stays at nearly the whole
          // clip until the sound has really played, and drops to ~0. Ask again until it does.
          requery_at_ = now + seconds(DRAIN_REQUERY_SEC);
          requery_pending_ = true;
        }
      }
      continue;
    }
    if (line.kind == MpvLine::Kind::REPLY && line.request_id >= 0) {
      const int token = static_cast<int>(line.request_id);
      if (!line.ok) {
        if (token == priming_token_) {
          priming_token_ = -1;
        } else if (token != silence_token_) {
          events.push_back({Event::Type::ENDED, token, "error"});
          if (token == watched_token_) {
            watched_token_ = -1;
          }
        }
      } else if (line.entry_id >= 0) {
        entry_token_[line.entry_id] = token;
        if (line.entry_id == unresolved_start_) {
          current_token_ = token;
          unresolved_start_ = -1;
        }
      }
      continue;
    }
    if (line.kind != MpvLine::Kind::EVENT) {
      continue;
    }

    if (line.event == "start-file") {
      const auto known = entry_token_.find(line.entry_id);
      if (known != entry_token_.end()) {
        current_token_ = known->second;
      } else {
        unresolved_start_ = line.entry_id;
      }
    } else if (line.event == "playback-restart") {
      if (current_token_ >= 0 && current_token_ == watched_token_) {
        watched_token_ = -1;  // it started
      }
      if (current_token_ >= 0 && playing_reported_ != current_token_) {
        playing_reported_ = current_token_;
        if (current_token_ == priming_token_) {
          // Warmed up: drop the file again and leave the player ready for real clips.
          priming_token_ = -1;
          process_->send_line(R"({"command":["stop"]})");
          process_->send_line(R"({"command":["set_property","pause",false]})");
        } else {
          if (end_ == End::LAST_FRAME) {
            // The screen's keep-open pauses it at the end of a file, and now and then it keeps
            // that pause after the next file loads (about half the time, right after a clip has
            // ended). Play. (The sound sessions never pause: --keep-open-pause=no.)
            process_->send_line(R"({"command":["set_property","pause",false]})");
          }
          if (current_token_ != silence_token_) {
            events.push_back({Event::Type::PLAYING, current_token_, ""});
          }
        }
      }
    } else if (line.event == "end-file") {
      const auto known = entry_token_.find(line.entry_id);
      if (known == entry_token_.end()) {
        continue;
      }
      const int token = known->second;
      entry_token_.erase(known);
      // "stop" is a load or stop() of ours replacing the file, so the clip layer already
      // knows. A natural end is eof-reached (below; with --keep-open there is no end-file for
      // it). Only a failure is news here.
      if (token == priming_token_) {
        priming_token_ = -1;
      } else if (line.reason == "error" && token != silence_token_) {
        events.push_back({Event::Type::ENDED, token, "error"});
        if (token == watched_token_) {
          watched_token_ = -1;
        }
      }
    } else if (line.event == "property-change" && line.name == "eof-reached" && line.data_true) {
      if (current_token_ >= 0 && current_token_ == silence_token_) {
        // The rest silence is endless (see rest_on()), so this should not happen; if it does,
        // there is nothing to report about it.
      } else if (current_token_ >= 0 && current_token_ != priming_token_) {
        if (end_ == End::LAST_FRAME) {
          events.push_back({Event::Type::ENDED, current_token_, "eof"});
        } else {
          // Ask how much of it is still on the way to the speaker (see End::SOUND_PLAYED).
          if (draining_token_ != current_token_) {
            draining_token_ = current_token_;
            reset_drain();
            ask_time_remaining();
          }
        }
      }
    }
  }
  check_start(events);
  const auto now = std::chrono::steady_clock::now();
  if (draining_token_ >= 0 && !heard_at_known_ && requery_pending_ && now >= requery_at_) {
    requery_pending_ = false;
    ask_time_remaining();
  }
  if (draining_token_ >= 0 && heard_at_known_ && now >= heard_at_) {
    const int heard = draining_token_;
    events.push_back({Event::Type::ENDED, heard, "eof"});
    draining_token_ = -1;
    reset_drain();
    rest_after(heard);  // all of it has been heard
  }
  return events;
}

void MpvSession::reset_drain()
{
  heard_at_known_ = false;
  drain_deadline_known_ = false;
  requery_pending_ = false;
}

// Once a sound has been heard to its end, the session loads the endless rest silence, so mpv
// never sits at the end of a file (see "Never at the end of a file" in the header). Only if that
// sound is still the last thing loaded: a newer load must not be replaced. Never a pause: a
// pause at the end of a very short file sometimes hangs mpv 0.40 for good on the Pi.
void MpvSession::rest_after(int token)
{
  if (silence_.empty() || token != next_token_ || token != current_token_) {
    return;
  }
  load_silence();
}

void MpvSession::ask_time_remaining()
{
  process_->send_line(
    R"({"command":["get_property","time-remaining"],"request_id":)" +
    std::to_string(TIME_REMAINING_REQUEST + draining_token_) + "}");
}

}  // namespace fun_hardware
