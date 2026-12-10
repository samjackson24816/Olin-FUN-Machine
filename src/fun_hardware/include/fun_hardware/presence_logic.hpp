// Presence from the camera: who is near the machine, from a person detector's output.
// No ROS and no OpenCV, so the unit test can use it directly (test/test_presence_logic.cpp).
//
//   1. decode_yolox(): the YOLOX-Nano network output -> person boxes in frame pixels.
//   2. nms(): drop boxes that cover the same person.
//   3. nearest_closeness(): how close the nearest person in the middle of the view is.
//      Closeness is how much of the frame the person's box fills (0..1), not meters:
//      one ordinary camera cannot measure distance, so the thresholds are set on site.
//   4. PresenceFilter: closeness over time -> a steady level (NOBODY / NEARBY / AT_MACHINE).
//      A level is entered after enter_sec and left only after leave_sec without it, so a
//      missed detection (someone bends over the keypad) does not count as walking away.

#pragma once

#include <vector>

namespace fun_hardware
{

// Same values as fun_interfaces/msg/Presence
namespace presence_level
{
constexpr int NOBODY = 0;
constexpr int NEARBY = 1;
constexpr int AT_MACHINE = 2;
}

struct PersonBox
{
  float x1 = 0;  // left, frame pixels
  float y1 = 0;  // top
  float x2 = 0;  // right
  float y2 = 0;  // bottom
  float score = 0;  // 0..1
};

// The network input: the frame scaled by `scale` (keeping its shape) into the top-left corner
// of an input_size x input_size square.
struct LetterboxInfo
{
  int input_size = 416;
  float scale = 1;  // network pixels per frame pixel
  int frame_width = 0;
  int frame_height = 0;
};

// YOLOX output: one row of 85 floats per grid cell (strides 8, 16, 32): centre x, centre y,
// log width, log height, objectness, 80 COCO class scores (class 0 = person).
// Returns the person boxes with objectness * person score >= min_score.
std::vector<PersonBox> decode_yolox(
  const float * rows, int row_count, const LetterboxInfo & letterbox, float min_score);

// Keeps the best box of each group that overlaps more than iou_limit (intersection over union).
std::vector<PersonBox> nms(std::vector<PersonBox> boxes, float iou_limit);

// 0..1, bigger = closer: the larger of the box's width and height as a fraction of the frame.
// A box that reaches both the top and the bottom of the frame (within edge_px) is 1: the person
// fills the view.
float closeness(const PersonBox & box, int frame_width, int frame_height, int edge_px);

struct ViewConfig
{
  float min_score = 0.4f;  // weaker boxes are ignored
  float roi_left = 0.1f;  // box centre must be in this part of the frame width (0..1): the
  float roi_right = 0.9f;  // wide-angle edges are distorted, and people there are passing by
  int edge_px = 4;
};

// True if the box counts: strong enough, and its centre is inside the region.
bool in_view(const PersonBox & box, int frame_width, const ViewConfig & view);

// Closeness of the nearest person that is in view (see in_view); 0 if there is none.
float nearest_closeness(
  const std::vector<PersonBox> & boxes, int frame_width, int frame_height, const ViewConfig & view);

struct PresenceConfig
{
  float nearby = 0.25f;  // closeness at which someone counts as nearby
  float at_machine = 0.6f;  // closeness at which someone counts as at the machine
  float hysteresis = 0.05f;  // a level, once entered, is kept down to its threshold minus this
  double enter_sec = 0.5;  // closeness must stay at a level this long to enter it
  double leave_sec = 3.0;  // and be below it this long to leave it
};

class PresenceFilter
{
public:
  explicit PresenceFilter(const PresenceConfig & config);

  // One detection result: the nearest closeness (0 = nobody) at time `now` (seconds).
  // Returns the steady level.
  int update(float closeness, double now);

  int level() const {return level_;}

  // New thresholds and times (e.g. from `ros2 param set`); the level and its history stay.
  void set_config(const PresenceConfig & config) {cfg_ = config;}

private:
  PresenceConfig cfg_;
  int level_ = presence_level::NOBODY;
  double since_[3] = {-1, -1, -1};  // per level: start of the current run at or above it
  double last_seen_[3] = {-1e9, -1e9, -1e9};  // per level: last time at or above it
};

}  // namespace fun_hardware
