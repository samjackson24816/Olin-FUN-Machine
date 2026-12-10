// Backdrop: the rules for the picture that stays on screen behind videos and sounds.
//
// A picture clip (the Sliders background) is a backdrop. A video plays over it, and when the
// video ends, is canceled, or is replaced by a sound, the picture has to come back. A looping
// video (an idle animation) replaces it for good. This class only remembers which picture that
// is and says what the screen should do next; clip_player does the loading. No ROS or mpv here.

#pragma once

#include <string>
#include <utility>

namespace fun_hardware
{

class Backdrop
{
public:
  // What the screen should do now.
  struct Step
  {
    bool show_picture = false;  // load path() again
    bool blank_screen = false;  // stop the screen player (it shows black)
  };

  // The picture to bring back; empty when there is none.
  const std::string & path() const {return path_;}

  // A picture clip was requested. A failed one leaves no backdrop.
  Step picture_started(std::string path, bool ok)
  {
    path_ = ok ? std::move(path) : std::string();
    return {};
  }

  // A looping video (idle animation) took over the screen: the picture will not come back.
  Step idle_loop_started()
  {
    path_.clear();
    return {};
  }

  // A video ended on its own, was canceled, or a sound replaced it: the picture comes back.
  Step video_gone() const {return {!path_.empty(), false};}

  // The picture itself ended, failed, or was replaced. It will not come back.
  Step picture_gone()
  {
    path_.clear();
    return {};
  }

  // The brain canceled the picture. If no video is playing over it the screen goes black.
  Step picture_canceled(bool video_on_screen)
  {
    path_.clear();
    return {false, !video_on_screen};
  }

private:
  std::string path_;
};

}  // namespace fun_hardware
