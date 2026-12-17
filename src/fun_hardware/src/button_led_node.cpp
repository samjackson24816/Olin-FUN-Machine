// button_led_node: drives the four button NeoPixels


#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "fun_hardware/parent_watch_ros.hpp"
#include "fun_interfaces/msg/led_command.hpp"
#include "rclcpp/rclcpp.hpp"

// HAVE_WS281X is set by CMakeLists.txt when the rpi_ws281x library is built (only on a Pi).
// Everything inside #ifdef HAVE_WS281X is left out on other computers.
#ifdef HAVE_WS281X
#include <ws2811.h>
#endif

using fun_interfaces::msg::LedCommand;

namespace
{

// One LED's colour, 0..255 per channel.
struct Color
{
  uint8_t r = 0, g = 0, b = 0;
};

// Where the colours go: a log in simulation, the real LEDs on the Pi.
// The node only calls show(), so it does not care which backend it has.
class Backend
{
public:
  virtual ~Backend() = default;
  // Show every LED's colour at once. colors[i] is LED i in chain order.
  virtual void show(const std::vector<Color> & colors) = 0;
};

// Simulation: prints the colours instead of lighting anything, e.g.
//   Button LEDs: (255,0,0) (0,0,0) (0,0,0) (0,0,0)
class SimBackend : public Backend
{
public:
  explicit SimBackend(rclcpp::Logger logger)
  : logger_(logger) {}

  void show(const std::vector<Color> & colors) override
  {
    std::string text;
    for (const auto & c : colors) {
      text += " (" + std::to_string(c.r) + "," + std::to_string(c.g) + "," +
        std::to_string(c.b) + ")";
    }
    RCLCPP_INFO(logger_, "Button LEDs:%s", text.c_str());
  }

private:
  rclcpp::Logger logger_;
};

#ifdef HAVE_WS281X

// Real LEDs through the rpi_ws281x library.
class Ws281xBackend : public Backend
{
public:
  Ws281xBackend(int gpio, int count, int brightness, bool rgb_order)
  {
    strip_.freq = WS2811_TARGET_FREQ;  // 800 kHz, the NeoPixel data rate
    strip_.dmanum = 10;                // DMA channel 10 is free on a Pi 4
    auto & channel = strip_.channel[0];
    channel.gpionum = gpio;
    channel.count = count;
    channel.invert = 0;  // 1 only if the level shifter inverts the signal
    channel.brightness = static_cast<uint8_t>(std::clamp(brightness, 0, 255));

    channel.strip_type = rgb_order ? WS2811_STRIP_RGB : WS2811_STRIP_GRB;

    strip_.channel[1].gpionum = 0;
    strip_.channel[1].count = 0;

    const ws2811_return_t result = ws2811_init(&strip_);
    if (result != WS2811_SUCCESS) {
      throw std::runtime_error(
        std::string("ws2811_init failed: ") + ws2811_get_return_t_str(result) +
        " (the node must run as root)");
    }
    initialized_ = true;
  }

  ~Ws281xBackend() override
  {
    if (!initialized_) {
      return;
    }
    // Leave the LEDs off when the node stops. Otherwise they keep their last colour.
    show(std::vector<Color>(strip_.channel[0].count));
    // Let the last frame finish sending, then release the hardware.
    ws2811_wait(&strip_);
    ws2811_fini(&strip_);
  }

  void show(const std::vector<Color> & colors) override
  {
    auto & channel = strip_.channel[0];
    const int n = std::min<int>(channel.count, static_cast<int>(colors.size()));
    // The library wants each colour packed as 0x00RRGGBB. It reorders it to GRB itself.
    for (int i = 0; i < n; i++) {
      channel.leds[i] = (static_cast<uint32_t>(colors[i].r) << 16) |
        (static_cast<uint32_t>(colors[i].g) << 8) | colors[i].b;
    }
    // Send the whole chain. NeoPixels can only be updated all together, never one alone.
    ws2811_render(&strip_);
  }

private:
  ws2811_t strip_{};  // the library's settings and LED buffer
  bool initialized_ = false;
};
#endif

}  // namespace

// The ROS node. Its name is "button_leds", so its topics are /button_leds/led_0 .. led_3.
class ButtonLedNode : public rclcpp::Node
{
public:
  ButtonLedNode()
  : Node("button_leds")
  {
    // Settings. Each can be changed from the launch file.
    const bool use_sim = declare_parameter<bool>("use_sim", true);
    const int num_leds = declare_parameter<int>("num_leds", 4);
    const int gpio = declare_parameter<int>("gpio", 21);

    // 0..255. Full brightness by default.
    const int brightness = declare_parameter<int>("brightness", 255);

    // "GRB" (most NeoPixels) or "RGB".
    const bool rgb_order = declare_parameter<std::string>("color_order", "GRB") == "RGB";

    // Every LED starts off.
    colors_.assign(std::max(num_leds, 0), Color{});

    if (use_sim) {
      backend_ = std::make_unique<SimBackend>(get_logger());
    } else {
#ifdef HAVE_WS281X
      // An older copy left running by a show that is gone would fight us for the LEDs.
      fun_hardware::stop_orphaned_instances(get_logger());
      // If this fails (usually: not root), the error stops the node with a clear message.
      backend_ = std::make_unique<Ws281xBackend>(gpio, num_leds, brightness, rgb_order);
      RCLCPP_INFO(get_logger(), "Button LEDs on GPIO%d, %d LEDs", gpio, num_leds);
#else
      // This build has no hardware backend (not built on a Pi). The (void) lines only
      // silence "unused variable" warnings.
      (void)gpio;
      (void)brightness;
      (void)rgb_order;
      throw std::runtime_error(
        "Built without the rpi_ws281x library, so there is no hardware backend. "
        "Build on the Pi, or use use_sim:=true.");
#endif
    }

    // One topic per LED, A message changes that LED's colour, then the whole chain is resent.
    for (int i = 0; i < num_leds; i++) {
      subs_.push_back(create_subscription<LedCommand>(
        "~/led_" + std::to_string(i), 10, [this, i](const LedCommand & cmd) {
          colors_[i] = Color{cmd.r, cmd.g, cmd.b};
          backend_->show(colors_);
        }));
    }

    // Start with everything off.
    backend_->show(colors_);

    // We run as root through sudo, so the show cannot stop us: stop by ourselves once it is gone.
    launcher_timer_ = fun_hardware::watch_launcher(*this);
  }

private:
  std::vector<Color> colors_; // latest colour of each LED, in chain order
  std::unique_ptr<Backend> backend_; // sim or real LEDs
  std::vector<rclcpp::Subscription<LedCommand>::SharedPtr> subs_; // kept alive here
  rclcpp::TimerBase::SharedPtr launcher_timer_; // checks that the show is still running
};




int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<ButtonLedNode>());
  rclcpp::shutdown();
  return 0;
}
