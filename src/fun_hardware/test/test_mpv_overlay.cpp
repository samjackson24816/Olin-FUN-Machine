// Unit tests for the screen text's mpv command (osd-overlay) and ASS escaping.
// Run: colcon test --packages-select fun_hardware

#include <gtest/gtest.h>

#include <string>

#include "fun_hardware/mpv_session.hpp"

namespace
{

using fun_hardware::ass_escape;
using fun_hardware::osd_overlay_line;

TEST(AssEscape, PlainTextIsUnchanged)
{
  EXPECT_EQ(ass_escape("Sliders"), "Sliders");
  EXPECT_EQ(ass_escape("Señor 3:00!"), "Señor 3:00!");
}

TEST(AssEscape, AssCodesShowAsTyped)
{
  EXPECT_EQ(ass_escape("{\\b1}"), "\\{\\\xEF\xBB\xBF" "b1\\}");
  EXPECT_EQ(ass_escape("a\\Nb"), "a\\\xEF\xBB\xBF" "Nb");
}

TEST(AssEscape, NewlineStartsANewLine)
{
  EXPECT_EQ(ass_escape("one\ntwo\r\n"), "one\\Ntwo\\N");
}

TEST(OsdOverlayLine, ShowsAssEvents)
{
  EXPECT_EQ(
    osd_overlay_line(1, "{\\an2}Say \"hi\"", 720),
    R"({"command":{"name":"osd-overlay","id":1,"format":"ass-events",)"
    R"("data":"{\\an2}Say \"hi\"","res_x":0,"res_y":720}})");
}

TEST(OsdOverlayLine, EmptyRemovesIt)
{
  EXPECT_EQ(
    osd_overlay_line(1, "", 720),
    R"({"command":{"name":"osd-overlay","id":1,"format":"none","data":""}})");
}

}  // namespace
