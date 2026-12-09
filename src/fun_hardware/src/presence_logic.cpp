#include "fun_hardware/presence_logic.hpp"

#include <algorithm>
#include <cmath>

namespace fun_hardware
{

namespace
{
constexpr int ROW_SIZE = 85;  // 4 box values, objectness, 80 class scores
constexpr int OBJECTNESS = 4;
constexpr int PERSON = 5;  // class 0
constexpr int STRIDES[] = {8, 16, 32};

float iou(const PersonBox & a, const PersonBox & b)
{
  const float w = std::min(a.x2, b.x2) - std::max(a.x1, b.x1);
  const float h = std::min(a.y2, b.y2) - std::max(a.y1, b.y1);
  if (w <= 0 || h <= 0) {
    return 0;
  }
  const float both = w * h;
  const float area_a = (a.x2 - a.x1) * (a.y2 - a.y1);
  const float area_b = (b.x2 - b.x1) * (b.y2 - b.y1);
  return both / (area_a + area_b - both);
}
}  // namespace

std::vector<PersonBox> decode_yolox(
  const float * rows, int row_count, const LetterboxInfo & letterbox, float min_score)
{
  std::vector<PersonBox> boxes;
  if (letterbox.scale <= 0) {
    return boxes;
  }
  const float w = static_cast<float>(letterbox.frame_width);
  const float h = static_cast<float>(letterbox.frame_height);
  int row = 0;
  for (const int stride : STRIDES) {
    const int cells = letterbox.input_size / stride;  // per side
    for (int gy = 0; gy < cells; gy++) {
      for (int gx = 0; gx < cells; gx++, row++) {
        if (row >= row_count) {
          return boxes;
        }
        const float * r = rows + static_cast<size_t>(row) * ROW_SIZE;
        const float score = r[OBJECTNESS] * r[PERSON];
        if (score < min_score) {
          continue;
        }
        const float cx = (r[0] + gx) * stride;
        const float cy = (r[1] + gy) * stride;
        const float bw = std::exp(r[2]) * stride;
        const float bh = std::exp(r[3]) * stride;
        PersonBox box;
        box.x1 = std::clamp((cx - bw / 2) / letterbox.scale, 0.0f, w);
        box.y1 = std::clamp((cy - bh / 2) / letterbox.scale, 0.0f, h);
        box.x2 = std::clamp((cx + bw / 2) / letterbox.scale, 0.0f, w);
        box.y2 = std::clamp((cy + bh / 2) / letterbox.scale, 0.0f, h);
        box.score = score;
        boxes.push_back(box);
      }
    }
  }
  return boxes;
}

std::vector<PersonBox> nms(std::vector<PersonBox> boxes, float iou_limit)
{
  std::sort(
    boxes.begin(), boxes.end(),
    [](const PersonBox & a, const PersonBox & b) {return a.score > b.score;});
  std::vector<PersonBox> kept;
  for (const auto & box : boxes) {
    const bool covered = std::any_of(
      kept.begin(), kept.end(), [&](const PersonBox & k) {return iou(box, k) > iou_limit;});
    if (!covered) {
      kept.push_back(box);
    }
  }
  return kept;
}

float closeness(const PersonBox & box, int frame_width, int frame_height, int edge_px)
{
  if (frame_width <= 0 || frame_height <= 0) {
    return 0;
  }
  if (box.y1 <= edge_px && box.y2 >= frame_height - edge_px) {
    return 1;
  }
  const float w = (box.x2 - box.x1) / frame_width;
  const float h = (box.y2 - box.y1) / frame_height;
  return std::clamp(std::max(w, h), 0.0f, 1.0f);
}

bool in_view(const PersonBox & box, int frame_width, const ViewConfig & view)
{
  if (box.score < view.min_score || frame_width <= 0) {
    return false;
  }
  const float centre = (box.x1 + box.x2) / 2 / frame_width;
  return centre >= view.roi_left && centre <= view.roi_right;
}

float nearest_closeness(
  const std::vector<PersonBox> & boxes, int frame_width, int frame_height, const ViewConfig & view)
{
  float nearest = 0;
  for (const auto & box : boxes) {
    if (in_view(box, frame_width, view)) {
      nearest = std::max(nearest, closeness(box, frame_width, frame_height, view.edge_px));
    }
  }
  return nearest;
}

PresenceFilter::PresenceFilter(const PresenceConfig & config)
: cfg_(config)
{
}

int PresenceFilter::update(float closeness, double now)
{
  const float threshold[3] = {0, cfg_.nearby, cfg_.at_machine};
  for (int level = presence_level::NEARBY; level <= presence_level::AT_MACHINE; level++) {
    const float margin = level_ >= level ? cfg_.hysteresis : 0.0f;
    if (closeness >= threshold[level] - margin) {
      last_seen_[level] = now;
      if (since_[level] < 0) {
        since_[level] = now;
      }
    } else {
      since_[level] = -1;
    }
  }

  // The highest level that is held (already in it, seen within leave_sec) or entered
  // (seen without a break for enter_sec).
  int next = presence_level::NOBODY;
  for (int level = presence_level::AT_MACHINE; level >= presence_level::NEARBY; level--) {
    const bool held = level_ >= level && now - last_seen_[level] <= cfg_.leave_sec;
    const bool entered = since_[level] >= 0 && now - since_[level] >= cfg_.enter_sec;
    if (held || entered) {
      next = level;
      break;
    }
  }
  level_ = next;
  return level_;
}

}  // namespace fun_hardware
