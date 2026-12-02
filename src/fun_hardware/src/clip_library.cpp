#include "fun_hardware/clip_library.hpp"

#include <filesystem>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace fun_hardware
{

ClipLibrary::ClipLibrary(
  std::string media_dir, std::map<std::string, std::string> files,
  std::vector<std::string> extensions)
: media_dir_(std::move(media_dir)), files_(std::move(files)), extensions_(std::move(extensions))
{
}

ClipFile ClipLibrary::find(const std::string & clip_id) const
{
  std::error_code ec;
  const auto mapped = files_.find(clip_id);
  if (mapped != files_.end()) {
    fs::path path = mapped->second;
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

}  // namespace fun_hardware
