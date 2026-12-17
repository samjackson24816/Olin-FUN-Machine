#include "fun_core/pixel_art.hpp"

#include <algorithm>

namespace fun_core
{

int PixelGrid::frames() const
{
  const size_t frame_bytes = static_cast<size_t>(std::max(width, 0)) * std::max(height, 0) * 3;
  return frame_bytes == 0 ? 0 : static_cast<int>(rgb.size() / frame_bytes);
}

PixelGrid pixel_grid(
  const std::vector<std::vector<std::string>> & frames, const Palette & palette,
  double frame_sec)
{
  PixelGrid grid;
  grid.frame_sec = frame_sec;
  for (const auto & rows : frames) {
    grid.height = std::max(grid.height, static_cast<int>(rows.size()));
    for (const auto & row : rows) {
      grid.width = std::max(grid.width, static_cast<int>(row.size()));
    }
  }
  if (grid.width == 0 || grid.height == 0) {
    return grid;
  }
  grid.rgb.reserve(frames.size() * grid.width * grid.height * 3);
  for (const auto & rows : frames) {
    for (int y = 0; y < grid.height; y++) {
      for (int x = 0; x < grid.width; x++) {
        Color c;
        if (y < static_cast<int>(rows.size()) && x < static_cast<int>(rows[y].size())) {
          const auto it = palette.find(rows[y][x]);
          if (it != palette.end()) {
            c = it->second;
          }
        }
        grid.rgb.insert(grid.rgb.end(), {c.r, c.g, c.b});
      }
    }
  }
  return grid;
}

}  // namespace fun_core
