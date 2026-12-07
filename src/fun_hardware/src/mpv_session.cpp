#include "fun_hardware/mpv_session.hpp"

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
    find_int(line, "playlist_entry_id", out.entry_id);
    return out;
  }
  if (find_string(line, "error", text)) {
    out.kind = MpvLine::Kind::REPLY;
    out.ok = text == "success";
    find_int(line, "request_id", out.request_id);
    find_int(line, "playlist_entry_id", out.entry_id);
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

MpvSession::MpvSession(std::unique_ptr<MediaProcess> process, bool hold_last_frame)
: process_(std::move(process)), hold_last_frame_(hold_last_frame)
{
}

std::unique_ptr<MpvSession> MpvSession::start(
  const std::vector<std::string> & command, const std::string & socket, bool hold_last_frame,
  std::string & error)
{
  auto process = MediaProcess::start(command, socket, error);
  if (!process) {
    return nullptr;
  }
  process->enable_events();
  if (hold_last_frame) {
    // Tells us when a file has played to its last frame (mpv then keeps that frame on screen).
    process->send_line(R"({"command":["observe_property",3,"eof-reached"]})");
  }
  return std::unique_ptr<MpvSession>(new MpvSession(std::move(process), hold_last_frame));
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
  process_->send_line(R"({"command":["set_property","pause",false]})");
  process_->send_line(
    std::string(R"({"command":["set_property","loop-file",)") + (loop ? "\"inf\"" : "\"no\"") +
    "]}");
  send_load(token, path);
  return token;
}

void MpvSession::stop()
{
  priming_token_ = -1;
  process_->send_line(R"({"command":["stop"]})");
}

void MpvSession::prime(const std::string & path)
{
  const int token = ++next_token_;
  priming_token_ = token;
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
    const MpvLine line = parse_mpv_line(raw);

    if (line.kind == MpvLine::Kind::REPLY && line.request_id >= 0) {
      const int token = static_cast<int>(line.request_id);
      if (!line.ok) {
        if (token == priming_token_) {
          priming_token_ = -1;
        } else {
          events.push_back({Event::Type::ENDED, token, "error"});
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
      if (current_token_ >= 0 && playing_reported_ != current_token_) {
        playing_reported_ = current_token_;
        if (current_token_ == priming_token_) {
          // Warmed up: drop the file again and leave the player ready for real clips.
          priming_token_ = -1;
          process_->send_line(R"({"command":["stop"]})");
          process_->send_line(R"({"command":["set_property","pause",false]})");
        } else {
          // mpv's keep-open pauses it at the end of a file, and now and then it keeps that pause
          // after the next file loads (about half the time, right after a clip has ended). Play.
          process_->send_line(R"({"command":["set_property","pause",false]})");
          events.push_back({Event::Type::PLAYING, current_token_, ""});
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
      // knows. Only a natural end or a failure is news.
      if (token == priming_token_) {
        priming_token_ = -1;
      } else if (!hold_last_frame_ && line.reason == "eof") {
        events.push_back({Event::Type::ENDED, token, "eof"});
      } else if (line.reason == "error") {
        events.push_back({Event::Type::ENDED, token, "error"});
      }
    } else if (line.event == "property-change" && line.name == "eof-reached" && line.data_true) {
      if (current_token_ >= 0 && current_token_ != priming_token_) {
        events.push_back({Event::Type::ENDED, current_token_, "eof"});
      }
    }
  }
  return events;
}

}  // namespace fun_hardware
