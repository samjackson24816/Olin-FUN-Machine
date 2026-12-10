// ClipLibrary: finds the media file for a clip ID.
//
//   1. An explicit entry (from the `clips.<clip_id>` parameters): a path that is either
//      absolute or relative to media_dir. An entry may be a list of paths (several takes of
//      the same line): each find() picks one at random, never the one picked last time
//      (unless the list has only one file).
//   2. Otherwise <media_dir>/<clip_id><ext> for the first extension that exists,
//      so a new voice line can be added just by dropping in a file named after its ID.

#pragma once

#include <map>
#include <random>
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
    std::string media_dir, std::map<std::string, std::vector<std::string>> files,
    std::vector<std::string> extensions, unsigned seed = std::random_device{}());

  ClipFile find(const std::string & clip_id);

  size_t mapped_count() const {return files_.size();}

  // Every file the clips map names (all takes), as full paths. Only files that exist.
  std::vector<std::string> all_files() const;

private:
  std::string media_dir_;
  std::map<std::string, std::vector<std::string>> files_;
  std::vector<std::string> extensions_;
  std::map<std::string, size_t> last_take_;  // clip ID -> index picked last time
  std::mt19937 rng_;
};

}  // namespace fun_hardware
