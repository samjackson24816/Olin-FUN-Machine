#include "fun_hardware/clip_library.hpp"

#include <filesystem>
#include <random>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace fun_hardware
{

ClipLibrary::ClipLibrary(
  std::string media_dir, std::map<std::string, std::vector<std::string>> files,
  std::vector<std::string> extensions, unsigned seed)
: media_dir_(std::move(media_dir)),
  files_(std::move(files)),
  extensions_(std::move(extensions)),
  rng_(seed)
{
}

ClipFile ClipLibrary::find(const std::string & clip_id)
{
  std::error_code ec;
  const auto mapped = files_.find(clip_id);
  if (mapped != files_.end() && !mapped->second.empty()) {
    const auto & takes = mapped->second;
    size_t pick = 0;
    if (takes.size() > 1) {
      // Pick among the other takes, so the same line never plays twice in a row.
      const auto last = last_take_.find(clip_id);
      if (last == last_take_.end()) {
        pick = std::uniform_int_distribution<size_t>(0, takes.size() - 1)(rng_);
      } else {
        pick = std::uniform_int_distribution<size_t>(0, takes.size() - 2)(rng_);
        if (pick >= last->second) {
          pick++;
        }
      }
      last_take_[clip_id] = pick;
    }
    fs::path path = takes[pick];
    if (path.is_relative() && !media_dir_.empty()) {
      path = fs::path(media_dir_) / path;
    }
    if (fs::is_regular_file(path, ec)) {
      return {path.string(), ""};
    }
    return {"", "file not found: " + path.string()};
  }

  if (clip_id.empty() || clip_id.find('/') != std::string::npos ||
    clip_id.find("..") != std::string::npos)
  {
    return {"", "invalid clip ID"};
  }
  if (media_dir_.empty()) {
    return {"", "not in the clips map, and media_dir is not set"};
  }
  std::string tried;
  for (const auto & ext : extensions_) {
    const fs::path path = fs::path(media_dir_) / (clip_id + ext);
    if (fs::is_regular_file(path, ec)) {
      return {path.string(), ""};
    }
    tried += (tried.empty() ? "" : ", ") + path.string();
  }
  return {"", "not in the clips map, and no file found (tried " + tried + ")"};
}

std::vector<std::string> ClipLibrary::all_files() const
{
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto & [id, takes] : files_) {
    for (const auto & take : takes) {
      fs::path path = take;
      if (path.is_relative() && !media_dir_.empty()) {
        path = fs::path(media_dir_) / path;
      }
      if (fs::is_regular_file(path, ec)) {
        out.push_back(path.string());
      }
    }
  }
  return out;
}

}  // namespace fun_hardware
