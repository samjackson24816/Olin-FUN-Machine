#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include "fun_hardware/clip_library.hpp"

namespace fs = std::filesystem;
using fun_hardware::ClipLibrary;

namespace
{
// A folder with small files in it, removed again at the end of each test.
class ClipLibraryTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    const auto * test = ::testing::UnitTest::GetInstance()->current_test_info();
    dir_ = fs::temp_directory_path() / (std::string("clip_library_test_") + test->name());
    fs::create_directories(dir_);
    for (const char * name : {"a_1.mp4", "a_2.mp4", "a_3.mp4", "solo.mp3", "plain.wav"}) {
      std::ofstream(dir_ / name).put('x');
    }
  }
  void TearDown() override {fs::remove_all(dir_);}

  fs::path dir_;
};
}  // namespace

TEST_F(ClipLibraryTest, SingleFileIsRelativeToMediaDir)
{
  ClipLibrary lib(dir_.string(), {{"solo", {"solo.mp3"}}}, {".mp4"});
  const auto file = lib.find("solo");
  ASSERT_TRUE(file.found()) << file.error;
  EXPECT_EQ(file.path, (dir_ / "solo.mp3").string());
}

TEST_F(ClipLibraryTest, TakesAreAllUsedAndNeverRepeatBackToBack)
{
  ClipLibrary lib(dir_.string(), {{"a", {"a_1.mp4", "a_2.mp4", "a_3.mp4"}}}, {".mp4"}, 1234);
  std::set<std::string> seen;
  std::string previous;
  for (int i = 0; i < 200; i++) {
    const auto file = lib.find("a");
    ASSERT_TRUE(file.found()) << file.error;
    EXPECT_NE(file.path, previous);
    previous = file.path;
    seen.insert(file.path);
  }
  EXPECT_EQ(seen.size(), 3u);
}

TEST_F(ClipLibraryTest, TwoTakesAlternate)
{
  ClipLibrary lib(dir_.string(), {{"a", {"a_1.mp4", "a_2.mp4"}}}, {".mp4"});
  const auto first = lib.find("a").path;
  const auto second = lib.find("a").path;
  EXPECT_NE(first, second);
  EXPECT_EQ(lib.find("a").path, first);
}

TEST_F(ClipLibraryTest, OneTakeRepeats)
{
  ClipLibrary lib(dir_.string(), {{"solo", {"solo.mp3"}}}, {".mp4"});
  EXPECT_EQ(lib.find("solo").path, lib.find("solo").path);
}

TEST_F(ClipLibraryTest, MissingTakeIsAnError)
{
  ClipLibrary lib(dir_.string(), {{"a", {"nope.mp4"}}}, {".mp4"});
  const auto file = lib.find("a");
  EXPECT_FALSE(file.found());
  EXPECT_NE(file.error.find("file not found"), std::string::npos);
}

TEST_F(ClipLibraryTest, UnlistedClipFallsBackToExtensions)
{
  ClipLibrary lib(dir_.string(), {}, {".mp4", ".mp3", ".wav"});
  const auto file = lib.find("plain");
  ASSERT_TRUE(file.found()) << file.error;
  EXPECT_EQ(file.path, (dir_ / "plain.wav").string());
  EXPECT_FALSE(lib.find("nothing").found());
  EXPECT_FALSE(lib.find("../plain").found());
}
