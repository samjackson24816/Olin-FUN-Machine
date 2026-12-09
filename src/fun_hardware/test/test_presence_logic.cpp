#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "fun_hardware/presence_logic.hpp"

using fun_hardware::LetterboxInfo;
using fun_hardware::PersonBox;
using fun_hardware::PresenceConfig;
using fun_hardware::PresenceFilter;
using fun_hardware::ViewConfig;
namespace level = fun_hardware::presence_level;

namespace
{
constexpr int ROWS = 52 * 52 + 26 * 26 + 13 * 13;  // 3549 cells for a 416 input
constexpr int ROW_SIZE = 85;

// An all-zero YOLOX output with helpers to put one detection into a grid cell.
struct FakeOutput
{
  std::vector<float> data = std::vector<float>(ROWS * ROW_SIZE, 0.0f);

  // stride_index 0, 1, 2 = strides 8, 16, 32
  float * cell(int stride_index, int gx, int gy)
  {
    const int sides[] = {52, 26, 13};
    int row = 0;
    for (int i = 0; i < stride_index; i++) {
      row += sides[i] * sides[i];
    }
    row += gy * sides[stride_index] + gx;
    return data.data() + row * ROW_SIZE;
  }
};

PersonBox box(float x1, float y1, float x2, float y2, float score = 0.9f)
{
  PersonBox b;
  b.x1 = x1;
  b.y1 = y1;
  b.x2 = x2;
  b.y2 = y2;
  b.score = score;
  return b;
}

// Feeds `closeness` every 0.1 s from `from` up to and including `to`; returns the last level.
int feed(PresenceFilter & filter, float closeness, double from, double to)
{
  int result = filter.level();
  for (int i = 0; from + i * 0.1 <= to + 1e-9; i++) {
    result = filter.update(closeness, from + i * 0.1);
  }
  return result;
}
}  // namespace

// --- decode_yolox ---

TEST(DecodeYolox, NothingInAnEmptyOutput)
{
  FakeOutput out;
  const LetterboxInfo lb{416, 0.65f, 640, 480};
  EXPECT_TRUE(fun_hardware::decode_yolox(out.data.data(), ROWS, lb, 0.35f).empty());
}

TEST(DecodeYolox, PersonInAStride8CellIsScaledBackToTheFrame)
{
  FakeOutput out;
  float * r = out.cell(0, 10, 20);
  r[0] = 0.5f;  // centre x = (0.5 + 10) * 8 = 84
  r[1] = 0.5f;  // centre y = (0.5 + 20) * 8 = 164
  r[2] = std::log(4.0f);  // width 4 * 8 = 32
  r[3] = std::log(8.0f);  // height 8 * 8 = 64
  r[4] = 0.9f;
  r[5] = 0.9f;
  const LetterboxInfo lb{416, 0.65f, 640, 480};
  const auto boxes = fun_hardware::decode_yolox(out.data.data(), ROWS, lb, 0.35f);
  ASSERT_EQ(boxes.size(), 1u);
  EXPECT_NEAR(boxes[0].x1, 68 / 0.65, 0.01);
  EXPECT_NEAR(boxes[0].y1, 132 / 0.65, 0.01);
  EXPECT_NEAR(boxes[0].x2, 100 / 0.65, 0.01);
  EXPECT_NEAR(boxes[0].y2, 196 / 0.65, 0.01);
  EXPECT_NEAR(boxes[0].score, 0.81, 1e-5);
}

TEST(DecodeYolox, Stride16CellsComeAfterTheStride8Cells)
{
  FakeOutput out;
  float * r = out.cell(1, 5, 3);  // centre (80, 48), 16 x 16
  r[4] = 1.0f;
  r[5] = 0.8f;
  const LetterboxInfo lb{416, 1.0f, 416, 416};
  const auto boxes = fun_hardware::decode_yolox(out.data.data(), ROWS, lb, 0.35f);
  ASSERT_EQ(boxes.size(), 1u);
  EXPECT_FLOAT_EQ(boxes[0].x1, 72);
  EXPECT_FLOAT_EQ(boxes[0].y1, 40);
  EXPECT_FLOAT_EQ(boxes[0].x2, 88);
  EXPECT_FLOAT_EQ(boxes[0].y2, 56);
}

TEST(DecodeYolox, OtherClassesAreIgnored)
{
  FakeOutput out;
  float * r = out.cell(0, 1, 1);
  r[4] = 0.9f;
  r[5] = 0.1f;  // person
  r[6] = 0.95f;  // bicycle
  const LetterboxInfo lb{416, 1.0f, 416, 416};
  EXPECT_TRUE(fun_hardware::decode_yolox(out.data.data(), ROWS, lb, 0.35f).empty());
}

TEST(DecodeYolox, BoxesAreClampedToTheFrame)
{
  FakeOutput out;
  float * r = out.cell(2, 12, 0);  // last column: centre x = 12.5 * 32 = 400
  r[0] = 0.5f;
  r[2] = std::log(4.0f);  // 128 wide: 336..464
  r[3] = std::log(4.0f);  // 128 high: centre y 16, so -48..80
  r[4] = 1.0f;
  r[5] = 1.0f;
  const LetterboxInfo lb{416, 1.0f, 416, 416};
  const auto boxes = fun_hardware::decode_yolox(out.data.data(), ROWS, lb, 0.35f);
  ASSERT_EQ(boxes.size(), 1u);
  EXPECT_FLOAT_EQ(boxes[0].x2, 416);
  EXPECT_FLOAT_EQ(boxes[0].y1, 0);
}

TEST(DecodeYolox, StopsAtRowCount)
{
  FakeOutput out;
  float * r = out.cell(2, 0, 0);
  r[4] = 1.0f;
  r[5] = 1.0f;
  const LetterboxInfo lb{416, 1.0f, 416, 416};
  EXPECT_TRUE(fun_hardware::decode_yolox(out.data.data(), 100, lb, 0.35f).empty());
}

// --- nms ---

TEST(Nms, OverlappingBoxesKeepTheBest)
{
  const auto kept = fun_hardware::nms(
    {box(0, 0, 100, 200, 0.6f), box(5, 5, 105, 205, 0.9f), box(300, 0, 400, 200, 0.5f)}, 0.5f);
  ASSERT_EQ(kept.size(), 2u);
  EXPECT_FLOAT_EQ(kept[0].score, 0.9f);
  EXPECT_FLOAT_EQ(kept[1].score, 0.5f);
}

// --- closeness ---

TEST(Closeness, LargerOfWidthAndHeightFraction)
{
  EXPECT_FLOAT_EQ(fun_hardware::closeness(box(100, 100, 260, 340), 640, 480, 4), 0.5f);
  EXPECT_FLOAT_EQ(fun_hardware::closeness(box(0, 200, 480, 320), 640, 480, 4), 0.75f);
}

TEST(Closeness, FillingTheViewTopToBottomIsOne)
{
  EXPECT_FLOAT_EQ(fun_hardware::closeness(box(250, 2, 350, 478), 640, 480, 4), 1.0f);
  // Cut off at the bottom only (legs out of view): still the plain fraction
  EXPECT_FLOAT_EQ(fun_hardware::closeness(box(250, 120, 350, 480), 640, 480, 4), 0.75f);
}

TEST(Closeness, NoFrameIsZero)
{
  EXPECT_FLOAT_EQ(fun_hardware::closeness(box(0, 0, 10, 10), 0, 0, 4), 0.0f);
}

// --- nearest_closeness ---

TEST(NearestCloseness, NearestPersonInTheMiddleCounts)
{
  const ViewConfig view;
  const std::vector<PersonBox> boxes = {
    box(280, 240, 360, 336),  // middle, closeness 0.2
    box(200, 96, 440, 480),  // middle, closeness 0.8
    box(0, 0, 60, 470),  // centre x 0.05: at the edge, ignored
    box(250, 0, 390, 470, 0.2f),  // weak, ignored
  };
  EXPECT_FLOAT_EQ(fun_hardware::nearest_closeness(boxes, 640, 480, view), 0.8f);
}

TEST(InView, StrongBoxesInTheMiddleOnly)
{
  const ViewConfig view;  // min_score 0.4, middle 0.1..0.9
  EXPECT_TRUE(fun_hardware::in_view(box(280, 0, 360, 100, 0.5f), 640, view));
  EXPECT_FALSE(fun_hardware::in_view(box(280, 0, 360, 100, 0.3f), 640, view));
  EXPECT_FALSE(fun_hardware::in_view(box(600, 0, 640, 100, 0.9f), 640, view));
}

TEST(NearestCloseness, NobodyIsZero)
{
  EXPECT_FLOAT_EQ(fun_hardware::nearest_closeness({}, 640, 480, ViewConfig{}), 0.0f);
}

// --- PresenceFilter (defaults: nearby 0.25, at_machine 0.6, hysteresis 0.05, enter 0.5 s,
// leave 3 s) ---

TEST(PresenceFilter, StartsWithNobody)
{
  PresenceFilter f(PresenceConfig{});
  EXPECT_EQ(f.level(), level::NOBODY);
  EXPECT_EQ(f.update(0.0f, 0.0), level::NOBODY);
}

TEST(PresenceFilter, ABriefDetectionIsIgnored)
{
  PresenceFilter f(PresenceConfig{});
  EXPECT_EQ(feed(f, 0.7f, 0.0, 0.3), level::NOBODY);
  EXPECT_EQ(feed(f, 0.0f, 0.4, 2.0), level::NOBODY);
}

TEST(PresenceFilter, EntersAfterEnterSec)
{
  PresenceFilter f(PresenceConfig{});
  EXPECT_EQ(feed(f, 0.3f, 0.0, 0.4), level::NOBODY);
  EXPECT_EQ(feed(f, 0.3f, 0.5, 0.6), level::NEARBY);
}

TEST(PresenceFilter, CanGoStraightToAtMachine)
{
  PresenceFilter f(PresenceConfig{});
  EXPECT_EQ(feed(f, 0.8f, 0.0, 0.6), level::AT_MACHINE);
}

TEST(PresenceFilter, MissedDetectionsAtTheMachineDoNotCountAsLeaving)
{
  PresenceFilter f(PresenceConfig{});
  feed(f, 0.8f, 0.0, 1.0);
  EXPECT_EQ(feed(f, 0.0f, 1.1, 3.9), level::AT_MACHINE);  // 2.9 s without a detection
  EXPECT_EQ(feed(f, 0.8f, 4.0, 4.0), level::AT_MACHINE);
  EXPECT_EQ(feed(f, 0.0f, 4.1, 6.9), level::AT_MACHINE);
  EXPECT_EQ(feed(f, 0.0f, 7.1, 7.1), level::NOBODY);  // over 3 s since 4.0
}

TEST(PresenceFilter, WalkingAwayStepsDown)
{
  PresenceFilter f(PresenceConfig{});
  feed(f, 0.8f, 0.0, 2.0);
  EXPECT_EQ(feed(f, 0.3f, 2.1, 4.9), level::AT_MACHINE);  // last at the machine at 2.0
  EXPECT_EQ(feed(f, 0.3f, 5.1, 6.0), level::NEARBY);
  EXPECT_EQ(feed(f, 0.0f, 6.1, 8.9), level::NEARBY);  // last nearby at 6.0
  EXPECT_EQ(feed(f, 0.0f, 9.1, 9.1), level::NOBODY);
}

TEST(PresenceFilter, HysteresisKeepsALevelOnceEntered)
{
  PresenceFilter f(PresenceConfig{});
  EXPECT_EQ(feed(f, 0.57f, 0.0, 10.0), level::NEARBY);  // below 0.6: never at the machine
  feed(f, 0.65f, 10.1, 11.0);
  EXPECT_EQ(f.level(), level::AT_MACHINE);
  EXPECT_EQ(feed(f, 0.57f, 11.1, 30.0), level::AT_MACHINE);  // above 0.6 - 0.05: kept
  EXPECT_EQ(feed(f, 0.5f, 30.1, 33.2), level::NEARBY);  // below 0.55 for over 3 s
}

TEST(PresenceFilter, NewConfigKeepsTheLevel)
{
  PresenceFilter f(PresenceConfig{});
  feed(f, 0.5f, 0.0, 1.0);
  EXPECT_EQ(f.level(), level::NEARBY);
  PresenceConfig lower;
  lower.at_machine = 0.45f;
  f.set_config(lower);
  EXPECT_EQ(f.level(), level::NEARBY);
  EXPECT_EQ(feed(f, 0.5f, 1.1, 1.7), level::AT_MACHINE);  // 0.5 is now at the machine
}
