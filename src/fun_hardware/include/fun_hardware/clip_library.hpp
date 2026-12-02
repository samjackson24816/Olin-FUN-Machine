// ClipLibrary: finds the media file for a clip ID.
//
//   1. An explicit entry (from the `clips.<clip_id>` parameters): a path that is either
//      absolute or relative to media_dir.
//   2. Otherwise <media_dir>/<clip_id><ext> for the first extension that exists,
//      so a new voice line can be added just by dropping in a file named after its ID.

#pragma once

#include <map>
#include <string>
#include <vector>

namespace fun_hardware
{

struct ClipFile
{
  std::string path;   // set when found
  std::string error;  // set when not found
  bool found() const {return error.empty();}
};

class ClipLibrary
{
public:
  ClipLibrary() = default;
  ClipLibrary(
    std::string media_dir, std::map<std::string, std::string> files,
    std::vector<std::string> extensions);

  ClipFile find(const std::string & clip_id) const;

  size_t mapped_count() const {return files_.size();}

private:
  std::string media_dir_;
  std::map<std::string, std::string> files_;
  std::vector<std::string> extensions_;
};

}  // namespace fun_hardware
