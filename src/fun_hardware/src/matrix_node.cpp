// matrix_node: drives the 16x32 HUB75 LED matrix from the Pi.
//
// Topic   /matrix/command  (fun_interfaces/MatrixCommand)   what to show: off, text, countdown,
//                                                             bars at the edges, or any pixels
//                                                             (a picture or a looping animation)
//
// Text wider than the panel is shown by the command's layout: it scrolls (LAYOUT_SCROLL, the
// default), is wrapped and shrunk to fit all at once (LAYOUT_FIT), or shows only its end, for
// typing (LAYOUT_TAIL). See MatrixCommand.msg. The countdown ticks by itself: the brain sends the time
// it ends once, and this node redraws it every frame. To halve the timer or to show it again
// after "REJECTED", the brain sends a new MODE_COUNTDOWN with the end time it wants.
// When the countdown reaches zero it keeps going into negative time ("-0:01", ...).
//
// Parameters:
//   use_sim           (bool, true)        true: print the panel in the log instead of lighting it
//   rows, cols        (int, 16, 32)       panel size in pixels
//   hardware_mapping  (string, "regular") how the panel is wired to the Pi's GPIO pins. Names
//                                          from the rpi-rgb-led-matrix library: "regular"
//                                          (wired straight to the GPIO header), "adafruit-hat",
//                                          "adafruit-hat-pwm", ... Our panel is wired straight to the
//                                          header, so "regular"
//   gpio_slowdown     (int, 2)            a Pi 4 usually needs 2..4; raise it if the panel flickers
//                                          or shows garbage
//   brightness        (int, 100)          percent, 1..100
//   rgb_sequence      (string, "RGB")     change (e.g. "RBG") if the panel mixes up colours
//   no_hardware_pulse (bool, false)       true only if the panel misbehaves with sound running
//   limit_refresh_hz  (int, 0)            cap on full-panel refreshes per second (0 = as fast as
//                                          possible). Each row's lit time is fixed, so a refresh
//                                          that runs slower makes the panel dimmer. Video playback
//                                          slows the refresh (it competes for the memory bus) and
//                                          the panel flickers. With a cap below the slowest
//                                          refresh, every refresh takes the same time: no flicker,
//                                          but the panel is dimmer by about cap / uncapped rate.
//                                          Find the uncapped rate with show_refresh
//   show_refresh      (bool, false)       print the refresh rate (Hz) to the terminal, to tune
//                                          limit_refresh_hz
//   pwm_bits          (int, 11)           colour depth per channel, 1..11. Fewer bits = faster
//                                          refresh; our colours are mostly full on or off
//   default_color     (int[3], [255,0,0]) used when a command leaves r g b at 0 0 0
//   scroll_period     (double, 5.0)       seconds for one full pass of scrolling text, whatever
//                                          its length (longer text moves faster). 0 = use
//                                          scroll_speed instead
//   scroll_speed      (double, 20.0)      pixels per second, only when scroll_period is 0
//   fps               (int, 30)           frames drawn per second
//   sim_print_sec     (double, 1.0)       simulation: print the panel at most this often (0 = never)
//
// On the Pi the hardware needs root, like button_led_node.

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "fun_hardware/matrix_render.hpp"
#include "fun_hardware/parent_watch_ros.hpp"
#include "fun_interfaces/msg/matrix_command.hpp"
#include "rclcpp/rclcpp.hpp"

// HAVE_RGB_MATRIX is set by CMakeLists.txt when the rpi-rgb-led-matrix library is built.
#ifdef HAVE_RGB_MATRIX
#include "led-matrix.h"
#endif

using fun_hardware::Frame;
using fun_hardware::Rgb;
using fun_interfaces::msg::MatrixCommand;
using namespace std::chrono_literals;

namespace
{

// Where the frames go: the log in simulation, the panel on the Pi.
class Backend
{
public:
  virtual ~Backend() = default;
  // Called every frame. `new_command` is true for the first frame after a new command.
  virtual void show(const Frame & frame, bool new_command) = 0;
};

// Simulation: prints the panel as text, '#' = lit, '.' = off. To keep the log readable it
// prints only when the picture changed, and at most every `print_sec` (except right after a
// new command).
class SimBackend : public Backend
{
public:
  SimBackend(rclcpp::Logger logger, double print_sec, int cols, int rows)
  : logger_(logger), print_sec_(print_sec), last_printed_(cols, rows) {}

  void show(const Frame & frame, bool new_command) override
  {
    if (print_sec_ <= 0 || frame == last_printed_) {
      return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!new_command && now - last_print_ < std::chrono::duration<double>(print_sec_)) {
      return;
    }
    last_printed_ = frame;
    last_print_ = now;

    std::string text;
    Rgb color;
    bool lit_any = false;
    for (int y = 0; y < frame.height(); y++) {
      text += "\n  ";
      for (int x = 0; x < frame.width(); x++) {
        const Rgb px = frame.get(x, y);
        const bool lit = !(px == Rgb{});
        if (lit && !lit_any) {
          color = px;
          lit_any = true;
        }
        text += lit ? '#' : '.';
      }
    }
    if (!lit_any) {
      RCLCPP_INFO(logger_, "LED matrix: blank");
      return;
    }
    RCLCPP_INFO(logger_, "LED matrix, colour (%d,%d,%d):%s", color.r, color.g, color.b,
      text.c_str());
  }

private:
  rclcpp::Logger logger_;
  double print_sec_;
  Frame last_printed_;
  std::chrono::steady_clock::time_point last_print_{};
};

// Settings for the real panel. See the parameter list at the top of this file.
struct PanelSettings
{
  int rows = 16;
  int cols = 32;
  std::string hardware_mapping = "regular";
  int gpio_slowdown = 2;
  int brightness = 100;
  std::string rgb_sequence = "RGB";
  bool no_hardware_pulse = false;
  int limit_refresh_hz = 0;
  bool show_refresh = false;
  int pwm_bits = 11;
};

#ifdef HAVE_RGB_MATRIX

// The real panel, through the rpi-rgb-led-matrix library. The library refreshes the panel
// from its own thread; show() hands it a finished picture (double buffering, so no tearing).
class RgbMatrixBackend : public Backend
{
public:
  explicit RgbMatrixBackend(const PanelSettings & s)
  : settings_(s)  // a copy: the library keeps pointers to these strings
  {
    rgb_matrix::RGBMatrix::Options options;
    options.hardware_mapping = settings_.hardware_mapping.c_str();
    options.rows = settings_.rows;
    options.cols = settings_.cols;
    options.chain_length = 1;
    options.parallel = 1;
    options.brightness = settings_.brightness;
    options.led_rgb_sequence = settings_.rgb_sequence.c_str();
    options.disable_hardware_pulsing = settings_.no_hardware_pulse;
    options.limit_refresh_rate_hz = settings_.limit_refresh_hz;
    options.pwm_bits = settings_.pwm_bits;
    options.show_refresh_rate = settings_.show_refresh;

    std::string error;
    if (!options.Validate(&error)) {
      throw std::runtime_error("LED matrix settings are not valid: " + error);
    }

    rgb_matrix::RuntimeOptions runtime;
    runtime.gpio_slowdown = settings_.gpio_slowdown;
    runtime.daemon = 0;           // stay in the foreground; the library starts its thread
    runtime.drop_privileges = 0;  // stay root: dropping to 'daemon' would break ROS here

    matrix_.reset(rgb_matrix::RGBMatrix::CreateFromOptions(options, runtime));
    if (!matrix_) {
      throw std::runtime_error(
        "Could not start the LED matrix (the node must run as root; see the messages above)");
    }
    canvas_ = matrix_->CreateFrameCanvas();
  }

  ~RgbMatrixBackend() override
  {
    // Leave the panel dark when the node stops.
    if (matrix_) {
      matrix_->Clear();
    }
  }

  void show(const Frame & frame, bool /*new_command*/) override
  {
    for (int y = 0; y < frame.height(); y++) {
      for (int x = 0; x < frame.width(); x++) {
        const Rgb px = frame.get(x, y);
        canvas_->SetPixel(x, y, px.r, px.g, px.b);
      }
    }
    // Shows the new picture at the next refresh and gives back the old buffer to draw into.
    canvas_ = matrix_->SwapOnVSync(canvas_);
  }

private:
  PanelSettings settings_;
  std::unique_ptr<rgb_matrix::RGBMatrix> matrix_;
  rgb_matrix::FrameCanvas * canvas_ = nullptr;  // owned by matrix_
};

#endif

}  // namespace

// The ROS node. Its name is "matrix", so its topic is /matrix/command.
class MatrixNode : public rclcpp::Node
{
public:
  MatrixNode()
  : Node("matrix"), frame_(1, 1)
  {
    const bool use_sim = declare_parameter<bool>("use_sim", true);

    PanelSettings panel;
    panel.rows = declare_parameter<int>("rows", panel.rows);
    panel.cols = declare_parameter<int>("cols", panel.cols);
    panel.hardware_mapping = declare_parameter<std::string>("hardware_mapping", panel.hardware_mapping);
    panel.gpio_slowdown = declare_parameter<int>("gpio_slowdown", panel.gpio_slowdown);
    panel.brightness = std::clamp(
      static_cast<int>(declare_parameter<int>("brightness", panel.brightness)), 1, 100);
    panel.rgb_sequence = declare_parameter<std::string>("rgb_sequence", panel.rgb_sequence);
    panel.no_hardware_pulse = declare_parameter<bool>("no_hardware_pulse", panel.no_hardware_pulse);
    panel.limit_refresh_hz = std::max(0,
      static_cast<int>(declare_parameter<int>("limit_refresh_hz", panel.limit_refresh_hz)));
    panel.show_refresh = declare_parameter<bool>("show_refresh", panel.show_refresh);
    panel.pwm_bits = std::clamp(
      static_cast<int>(declare_parameter<int>("pwm_bits", panel.pwm_bits)), 1, 11);

    const auto color = declare_parameter<std::vector<int64_t>>("default_color", {255, 0, 0});
    if (color.size() == 3) {
      default_color_ = Rgb{to_byte(color[0]), to_byte(color[1]), to_byte(color[2])};
    } else {
      RCLCPP_WARN(get_logger(), "default_color needs 3 numbers; using red");
    }
    scroll_period_ = declare_parameter<double>("scroll_period", 5.0);
    scroll_speed_ = declare_parameter<double>("scroll_speed", 20.0);
    const int fps = std::clamp(static_cast<int>(declare_parameter<int>("fps", 30)), 1, 120);
    const double sim_print_sec = declare_parameter<double>("sim_print_sec", 1.0);

    frame_ = Frame(panel.cols, panel.rows);

    if (use_sim) {
      backend_ = std::make_unique<SimBackend>(get_logger(), sim_print_sec, panel.cols, panel.rows);
    } else {
#ifdef HAVE_RGB_MATRIX
      // An older copy left running by a show that is gone would fight us for the panel.
      fun_hardware::stop_orphaned_instances(get_logger());
      backend_ = std::make_unique<RgbMatrixBackend>(panel);
      RCLCPP_INFO(get_logger(), "LED matrix %dx%d, wiring \"%s\", refresh cap %d Hz, %d PWM bits",
        panel.cols, panel.rows, panel.hardware_mapping.c_str(), panel.limit_refresh_hz,
        panel.pwm_bits);
#else
      throw std::runtime_error(
        "Built without the rpi-rgb-led-matrix library, so there is no hardware backend. "
        "Build on the Pi, or use use_sim:=true.");
#endif
    }

    sub_ = create_subscription<MatrixCommand>(
      "~/command", 10, [this](const MatrixCommand & cmd) {on_command(cmd);});

    timer_ = create_wall_timer(
      std::chrono::microseconds(1000000 / fps), [this]() {draw();});

    // We run as root through sudo, so the show cannot stop us: stop by ourselves once it is gone.
    launcher_timer_ = fun_hardware::watch_launcher(*this);
  }

private:
  static uint8_t to_byte(int64_t v)
  {
    return static_cast<uint8_t>(std::clamp<int64_t>(v, 0, 255));
  }

  void on_command(const MatrixCommand & cmd)
  {
    mode_ = cmd.mode;
    layout_ = cmd.layout;
    bar_left_ = cmd.bar_left;
    bar_right_ = cmd.bar_right;
    text_ = cmd.text;
    block_.reset();
    pixels_ = cmd.pixels;
    pixels_width_ = cmd.pixels_width;
    pixels_height_ = cmd.pixels_height;
    frame_sec_ = cmd.frame_sec;
    countdown_end_ = rclcpp::Time(cmd.countdown_end, get_clock()->get_clock_type());
    color_ = (cmd.r == 0 && cmd.g == 0 && cmd.b == 0) ? default_color_ : Rgb{cmd.r, cmd.g, cmd.b};
    shown_since_ = std::chrono::steady_clock::now();
    new_command_ = true;

    if (mode_ == MatrixCommand::MODE_TEXT) {
      if (layout_ != MatrixCommand::LAYOUT_SCROLL && layout_ != MatrixCommand::LAYOUT_FIT &&
        layout_ != MatrixCommand::LAYOUT_TAIL)
      {
        RCLCPP_WARN(get_logger(), "Unknown layout %d, scrolling instead", layout_);
        layout_ = MatrixCommand::LAYOUT_SCROLL;
      }
      if (layout_ == MatrixCommand::LAYOUT_FIT) {
        // Laid out once here, not every frame.
        block_ = fun_hardware::fit_text(text_, frame_.width(), frame_.height());
        if (!block_) {
          RCLCPP_WARN(get_logger(), "Text \"%s\" is too long to show at once: scrolling it",
            text_.c_str());
          layout_ = MatrixCommand::LAYOUT_SCROLL;
        }
      }
      if (layout_ != MatrixCommand::LAYOUT_FIT) {
        // One line only: a line break is just a space.
        std::replace(text_.begin(), text_.end(), '\n', ' ');
      }
      RCLCPP_INFO(get_logger(), "Text \"%s\" (%d,%d,%d)%s", text_.c_str(), color_.r, color_.g,
        color_.b, layout_note().c_str());
    } else if (mode_ == MatrixCommand::MODE_COUNTDOWN) {
      RCLCPP_INFO(get_logger(), "Countdown, %s left (%d,%d,%d)",
        fun_hardware::countdown_text(seconds_left()).c_str(), color_.r, color_.g, color_.b);
    } else if (mode_ == MatrixCommand::MODE_PIXELS) {
      const int frames = fun_hardware::pixel_frame_count(pixels_.size(), pixels_width_,
          pixels_height_);
      if (frames == 0) {
        RCLCPP_WARN(get_logger(), "Pixels: %zu bytes is not a whole number of %dx%d frames "
          "(3 bytes a pixel); turning the matrix off", pixels_.size(), pixels_width_,
          pixels_height_);
        mode_ = MatrixCommand::MODE_OFF;
      } else if (frames == 1) {
        RCLCPP_INFO(get_logger(), "Pixels: a %dx%d picture", pixels_width_, pixels_height_);
      } else {
        RCLCPP_INFO(get_logger(), "Pixels: a %dx%d animation, %d frames of %.2f s, looping",
          pixels_width_, pixels_height_, frames, frame_sec_);
      }
    } else if (mode_ == MatrixCommand::MODE_BARS) {
      RCLCPP_INFO(get_logger(), "Bars: left %s, right %s (%d,%d,%d)", bar_left_ ? "on" : "off",
        bar_right_ ? "on" : "off", color_.r, color_.g, color_.b);
    } else {
      if (mode_ != MatrixCommand::MODE_OFF) {
        RCLCPP_WARN(get_logger(), "Unknown mode %d, turning the matrix off", mode_);
        mode_ = MatrixCommand::MODE_OFF;
      }
      RCLCPP_INFO(get_logger(), "Off");
    }
  }

  // How the current text is laid out, for the log.
  std::string layout_note() const
  {
    if (layout_ == MatrixCommand::LAYOUT_FIT && block_) {
      const char * size = block_->font == fun_hardware::Font::LARGE ?
        (block_->scale_y > 1 ? "large" : "medium") :
        (block_->scale_y > 1 ? "small, tall" : "small");
      return ", fitted: " + std::to_string(block_->lines.size()) + " line(s), " + size + " font";
    }
    if (layout_ == MatrixCommand::LAYOUT_TAIL) {
      const std::string tail = fun_hardware::text_tail(text_, frame_.width());
      return tail.size() < text_.size() ? ", showing the end \"" + tail + "\"" : "";
    }
    return fun_hardware::text_width(text_) > frame_.width() ? ", scrolling" : "";
  }

  // Scroll speed in pixels per second. With scroll_period set, one pass (the text enters at
  // the right edge and leaves at the left) takes scroll_period seconds.
  double speed_for(const std::string & text) const
  {
    if (scroll_period_ <= 0) {
      return scroll_speed_;
    }
    return (fun_hardware::text_width(text) + frame_.width()) / scroll_period_;
  }

  double seconds_left()
  {
    return (countdown_end_ - now()).seconds();
  }

  // Draws the current picture and hands it to the backend. Runs fps times per second.
  void draw()
  {
    const double elapsed = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - shown_since_).count();

    if (mode_ == MatrixCommand::MODE_TEXT) {
      if (layout_ == MatrixCommand::LAYOUT_FIT && block_) {
        fun_hardware::render_block(frame_, *block_, color_);
      } else if (layout_ == MatrixCommand::LAYOUT_TAIL) {
        fun_hardware::render_tail(frame_, text_, color_);
      } else {
        fun_hardware::render_text(frame_, text_, color_, elapsed, speed_for(text_));
      }
    } else if (mode_ == MatrixCommand::MODE_COUNTDOWN) {
      const std::string text = fun_hardware::countdown_text(seconds_left());
      fun_hardware::render_text(frame_, text, color_, elapsed, speed_for(text));
    } else if (mode_ == MatrixCommand::MODE_PIXELS) {
      const int frames = fun_hardware::pixel_frame_count(pixels_.size(), pixels_width_,
          pixels_height_);
      fun_hardware::render_pixels(frame_, pixels_, pixels_width_, pixels_height_,
        fun_hardware::pixel_frame_at(elapsed, frame_sec_, frames));
    } else if (mode_ == MatrixCommand::MODE_BARS) {
      fun_hardware::render_bars(frame_, bar_left_, bar_right_, color_);
    } else {
      frame_.clear();
    }
    backend_->show(frame_, new_command_);
    new_command_ = false;
  }

  std::unique_ptr<Backend> backend_;
  Frame frame_;
  Rgb default_color_{255, 0, 0};
  double scroll_period_ = 5.0;
  double scroll_speed_ = 20.0;

  // The current command.
  uint8_t mode_ = MatrixCommand::MODE_OFF;
  uint8_t layout_ = MatrixCommand::LAYOUT_SCROLL;
  std::string text_;
  bool bar_left_ = false;
  bool bar_right_ = false;
  std::optional<fun_hardware::TextBlock> block_;  // LAYOUT_FIT: the text laid out
  std::vector<uint8_t> pixels_;  // MODE_PIXELS: the frames, r g b per pixel
  int pixels_width_ = 0;
  int pixels_height_ = 0;
  double frame_sec_ = 0.0;
  rclcpp::Time countdown_end_;
  Rgb color_;
  std::chrono::steady_clock::time_point shown_since_ = std::chrono::steady_clock::now();
  bool new_command_ = false;

  rclcpp::Subscription<MatrixCommand>::SharedPtr sub_;
  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::TimerBase::SharedPtr launcher_timer_;  // checks that the show is still running
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<MatrixNode>());
  rclcpp::shutdown();
  return 0;
}
