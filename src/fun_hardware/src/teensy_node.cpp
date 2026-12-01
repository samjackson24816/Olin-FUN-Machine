// teensy_node: connects ROS to the Teensy 4.1.


// UPDATING THIS FILE: 

// The node has no logic of its own: it only translates between ROS and the serial lines.

#include <chrono>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "fun_hardware/serial_port.hpp"
#include "fun_interfaces/msg/analog_reading.hpp"
#include "fun_interfaces/msg/button_event.hpp"
#include "fun_interfaces/msg/key_event.hpp"
#include "fun_interfaces/msg/lamp_command.hpp"
#include "fun_interfaces/msg/led_command.hpp"
#include "fun_interfaces/msg/run_done.hpp"
#include "fun_interfaces/msg/strip_command.hpp"
#include "fun_interfaces/msg/timed_run.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/bool.hpp"
#include "std_msgs/msg/empty.hpp"
#include "std_msgs/msg/string.hpp"
#include "std_msgs/msg/u_int32.hpp"

using namespace std::chrono_literals;
using fun_interfaces::msg::AnalogReading;
using fun_interfaces::msg::ButtonEvent;
using fun_interfaces::msg::KeyEvent;
using fun_interfaces::msg::LampCommand;
using fun_interfaces::msg::LedCommand;
using fun_interfaces::msg::RunDone;
using fun_interfaces::msg::StripCommand;
using fun_interfaces::msg::TimedRun;

class TeensyNode : public rclcpp::Node
{
public:
  TeensyNode()
  : Node("teensy")
  {
    // All the publishers and subscriptions are created here
    // this where we define our interactions with ROS
    // TODO: Update constructor with v3

    // declare_parameter<type>("name", default); makes a setting that can be overwritten

    use_sim_ = declare_parameter<bool>("use_sim", true);
    port_ = declare_parameter<std::string>("port", "/dev/ttyACM0");
    const int num_buttons = declare_parameter<int>("num_buttons", 8);
    const int num_sliders = declare_parameter<int>("num_sliders", 3);
    const int num_leds = declare_parameter<int>("num_leds", 4);
    const int num_halls = declare_parameter<int>("num_halls", 2);
    const int num_lamps = declare_parameter<int>("num_lamps", 2);
    const int num_actuators = declare_parameter<int>("num_actuators", 2);

    // One publisher per input, named by its ID.
    // these variables are defined at the bottom

    for (int i = 0; i < num_buttons; i++) {
      btn_pubs_.push_back(create_publisher<ButtonEvent>("~/btn_" + std::to_string(i), 10));
    }

    for (int i = 0; i < num_sliders; i++) {
      slider_pubs_.push_back(create_publisher<AnalogReading>("~/slider_" + std::to_string(i), 10));
    }

    for (int i = 0; i < num_halls; i++) {
      hall_pubs_.push_back(create_publisher<ButtonEvent>("~/hall_" + std::to_string(i), 10));
    }

    // All keys share one topic, and so do all finished runs. Deeper queues so none get dropped.
    key_pub_ = create_publisher<KeyEvent>("~/key", 50);
    done_pub_ = create_publisher<RunDone>("~/done", 10);

    // One subscription per button LED.
    for (int i = 0; i < num_leds; i++) {
      led_subs_.push_back(create_subscription<LedCommand>(
        "~/led_" + std::to_string(i), 10, [this, i](const LedCommand & cmd) {
          const std::string name = "LED " + std::to_string(i);
          set_state(name, name + " " + rgb(cmd.r, cmd.g, cmd.b));
        }));
    }

    // One subscription per lamp.
    for (int i = 0; i < num_lamps; i++) {
      lamp_subs_.push_back(create_subscription<LampCommand>(
        "~/lamp_" + std::to_string(i), 10, [this, i](const LampCommand & cmd) {
          set_lamp(i, cmd);
        }));
    }

    // LED strip
    strip_sub_ = create_subscription<StripCommand>(
      "~/strip", 10, [this](const StripCommand & cmd) {
        const std::string mode = (cmd.mode == StripCommand::MODE_CHASE) ? "CHASE " : "";
        set_state("STRIP", "STRIP " + mode + rgb(cmd.r, cmd.g, cmd.b));
      });

    // Lever electromagnet: true = on. Saved state, so it is resent after a reconnect.
    magnet_sub_ = create_subscription<std_msgs::msg::Bool>(
      "~/magnet", 10, [this](const std_msgs::msg::Bool & cmd) {
        set_state("MAGNET", cmd.data ? "MAGNET 1" : "MAGNET 0");
      });

    // One-time actions: sent right away and never saved, so a reconnect cannot repeat them.
    motor_sub_ = create_subscription<TimedRun>(
      "~/motor_0", 10, [this](const TimedRun & cmd) {send(timed_run("MOTOR", 0, cmd));});

    for (int i = 0; i < num_actuators; i++) {
      act_subs_.push_back(create_subscription<TimedRun>(
        "~/act_" + std::to_string(i), 10, [this, i](const TimedRun & cmd) {
          send(timed_run("ACT", i, cmd));
        }));
    }

    solenoid_sub_ = create_subscription<std_msgs::msg::UInt32>(
      "~/solenoid", 10, [this](const std_msgs::msg::UInt32 & cmd) {
        send("SOLENOID " + std::to_string(cmd.data));
      });

    snapshot_sub_ = create_subscription<std_msgs::msg::Empty>(
      "~/snapshot", 10, [this](const std_msgs::msg::Empty &) {send("SNAPSHOT");});

    stop_sub_ = create_subscription<std_msgs::msg::Empty>(
      "~/stop", 10, [this](const std_msgs::msg::Empty &) {stop();});

    if (use_sim_) {
      // Simulation: a ROS topic stands in for the Teensy's messages.
      sim_line_sub_ = create_subscription<std_msgs::msg::String>(
        "~/sim_line", 10, [this](const std_msgs::msg::String & msg) {handle_line(msg.data);});
      RCLCPP_INFO(
        get_logger(), "SIM mode: fake Teensy lines on %s/sim_line, e.g. \"SLIDER 0 900\"",
        get_fully_qualified_name());
    } else {
      // Hardware: check the serial port for new lines 100 times per second.
      poll_timer_ = create_wall_timer(10ms, [this] {poll_serial();});
      RCLCPP_INFO(get_logger(), "HARDWARE mode: Teensy on %s", port_.c_str());
    }
  }

private:
  static std::string rgb(int r, int g, int b)
  {
    return std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b);
  }

  static std::string timed_run(const std::string & command, int id, const TimedRun & run)
  {
    return command + " " + std::to_string(id) + " " + std::to_string(run.speed) + " " +
           std::to_string(run.duration_ms);
  }

  // Steady and pulsing share one saved entry per lamp, so only the newest is resent.
  void set_lamp(int id, const LampCommand & cmd)
  {
    const std::string name = "LAMP " + std::to_string(id);
    if (cmd.period_ms == 0) {
      set_state(name, name + " " + std::to_string(cmd.value));
    } else if (cmd.period_ms >= 100 && cmd.period_ms <= 60000) {
      set_state(
        name, "LAMPPULSE " + std::to_string(id) + " " + std::to_string(cmd.value) + " " +
        std::to_string(cmd.period_ms));
    } else {
      RCLCPP_WARN(
        get_logger(), "Lamp %d: period_ms must be 0 or 100..60000, got %d. Ignored.",
        id, static_cast<int>(cmd.period_ms));
    }
  }

  // Turn everything off, and make "off" the saved setting of every output.
  // Without this, the next reconnect would restore the old settings. Outputs this node
  // never set get an "off" entry too: the Teensy may still have them on.
  void stop()
  {
    send("STOP");
    for (size_t i = 0; i < led_subs_.size(); i++) {
      const std::string name = "LED " + std::to_string(i);
      state_[name] = name + " 0 0 0";
    }
    for (size_t i = 0; i < lamp_subs_.size(); i++) {
      const std::string name = "LAMP " + std::to_string(i);
      state_[name] = name + " 0";
    }
    state_["STRIP"] = "STRIP 0 0 0";
    state_["MAGNET"] = "MAGNET 0";
  }

  // Remember the latest command for an output and send it.
  // The Teensy forgets everything when it restarts, so these are resent after READY.
  void set_state(const std::string & output, const std::string & line)
  {
    state_[output] = line;
    send(line);
  }

  // Send every remembered output state again, then ask for every input.
  void resync()
  {
    for (const auto & [output, line] : state_) {
      send(line);
    }
    send("SNAPSHOT");
  }

  // Read new lines from the Teensy, or (re)connect if it is not connected.
  void poll_serial()
  {
    if (serial_.is_open()) {
      for (const std::string & line : serial_.read_lines()) {
        handle_line(line);
      }
      if (!serial_.is_open()) {
        RCLCPP_ERROR(get_logger(), "Teensy disconnected");
      }
      return;
    }

    // Not connected: try again once per second.
    const auto now = std::chrono::steady_clock::now();
    if (now - last_connect_try_ < 1s) {
      return;
    }
    last_connect_try_ = now;

    if (serial_.open(port_)) {
      // Unlike an Arduino Uno, a Teensy does not restart when the port opens,
      // so it may have sent READY long ago: resync right away.
      RCLCPP_INFO(get_logger(), "Connected to %s", port_.c_str());
      resync();
    } else {
      RCLCPP_WARN_THROTTLE(
        get_logger(), *get_clock(), 5000, "Waiting for Teensy on %s ...", port_.c_str());
    }
  }

  // Handle one line from the Teensy (or from /teensy/sim_line).
  void handle_line(const std::string & line)
  {
    std::istringstream in(line);
    std::string kind;
    in >> kind;

    // KEY and DONE have different fields from the other lines, so they are read separately.
    if (kind == "KEY") {
      handle_key(in, line);
      return;
    }
    if (kind == "DONE") {
      handle_done(in, line);
      return;
    }

    int id = -1;
    int value = -1;
    in >> id >> value;

    if (kind == "BTN" && valid(id, btn_pubs_.size()) && (value == 0 || value == 1)) {
      ButtonEvent event;
      event.stamp = now();
      event.pressed = (value == 1);
      btn_pubs_[id]->publish(event);
      RCLCPP_INFO(get_logger(), "Button %d %s", id, event.pressed ? "PRESSED" : "released");
    } else if (kind == "SLIDER" && valid(id, slider_pubs_.size()) && value >= 0 && value <= 1023) {
      slider_pubs_[id]->publish(reading(value));
      RCLCPP_DEBUG(get_logger(), "Slider %d = %d", id, value);
    } else if (kind == "HALL" && valid(id, hall_pubs_.size()) && (value == 0 || value == 1)) {
      ButtonEvent event;
      event.stamp = now();
      event.pressed = (value == 1);  // true = the sensor sees its magnet
      hall_pubs_[id]->publish(event);
      RCLCPP_INFO(get_logger(), "Hall %d %s", id, event.pressed ? "magnet DETECTED" : "clear");
    } else if (kind == "READY") {
      RCLCPP_INFO(get_logger(), "Teensy: %s (protocol version %d)", line.c_str(), id);
      if (id != PROTOCOL_VERSION) {
        RCLCPP_ERROR(
          get_logger(), "This node speaks protocol version %d. Update the Teensy or this node.",
          PROTOCOL_VERSION);
      }
      resync();
    } else if (kind == "ERR") {
      RCLCPP_WARN(get_logger(), "Teensy: %s", line.c_str());
    } else if (kind == "PONG" || kind == "OK") {
      RCLCPP_INFO(get_logger(), "Teensy: %s", line.c_str());
    } else {
      warn_unknown(line);
    }
  }

  // "KEY <key> <v>"
  void handle_key(std::istringstream & in, const std::string & line)
  {
    std::string key;
    int value = -1;
    in >> key >> value;
    if (key.size() != 1 || std::string("0123456789*#").find(key) == std::string::npos ||
      (value != 0 && value != 1))
    {
      warn_unknown(line);
      return;
    }
    KeyEvent event;
    event.stamp = now();
    event.key = key;
    event.pressed = (value == 1);
    key_pub_->publish(event);
    RCLCPP_INFO(get_logger(), "Key %s %s", key.c_str(), event.pressed ? "PRESSED" : "released");
  }

  // "DONE <kind> <id>"
  void handle_done(std::istringstream & in, const std::string & line)
  {
    std::string what;
    int id = -1;
    in >> what >> id;
    const bool ok = (what == "ACT" && valid(id, act_subs_.size())) ||
      ((what == "MOTOR" || what == "SOLENOID") && id == 0);
    if (!ok) {
      warn_unknown(line);
      return;
    }
    RunDone done;
    done.stamp = now();
    done.kind = what;
    done.id = static_cast<uint8_t>(id);
    done_pub_->publish(done);
    RCLCPP_INFO(get_logger(), "Done: %s %d", what.c_str(), id);
  }

  void warn_unknown(const std::string & line)
  {
    RCLCPP_WARN(get_logger(), "Teensy sent a line this node does not understand: %s", line.c_str());
  }

  static bool valid(int id, size_t count)
  {
    return id >= 0 && static_cast<size_t>(id) < count;
  }

  AnalogReading reading(int value)
  {
    AnalogReading msg;
    msg.stamp = now();
    msg.value = static_cast<uint16_t>(value);
    return msg;
  }

  // Send one command line to the Teensy (in SIM mode: only log it).
  void send(const std::string & line)
  {
    if (use_sim_) {
      RCLCPP_INFO(get_logger(), "[SIM] would send to Teensy: %s", line.c_str());
    } else if (!serial_.write_line(line)) {
      // Saved settings are resent when the Teensy connects. One-time actions are dropped.
      RCLCPP_WARN(get_logger(), "Teensy not connected, could not send: %s", line.c_str());
    }
  }

  
  // Object varables (can be used by all functions)
  static constexpr int PROTOCOL_VERSION = 3;

  bool use_sim_;
  std::string port_;
  fun_hardware::SerialPort serial_;
  std::chrono::steady_clock::time_point last_connect_try_{};
  std::map<std::string, std::string> state_;  // output name -> last command line

  std::vector<rclcpp::Publisher<ButtonEvent>::SharedPtr> btn_pubs_;
  std::vector<rclcpp::Publisher<AnalogReading>::SharedPtr> slider_pubs_;
  std::vector<rclcpp::Publisher<ButtonEvent>::SharedPtr> hall_pubs_;
  rclcpp::Publisher<KeyEvent>::SharedPtr key_pub_;
  rclcpp::Publisher<RunDone>::SharedPtr done_pub_;
  std::vector<rclcpp::Subscription<LedCommand>::SharedPtr> led_subs_;
  std::vector<rclcpp::Subscription<LampCommand>::SharedPtr> lamp_subs_;
  rclcpp::Subscription<StripCommand>::SharedPtr strip_sub_;
  rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr magnet_sub_;
  rclcpp::Subscription<TimedRun>::SharedPtr motor_sub_;
  std::vector<rclcpp::Subscription<TimedRun>::SharedPtr> act_subs_;
  rclcpp::Subscription<std_msgs::msg::UInt32>::SharedPtr solenoid_sub_;
  rclcpp::Subscription<std_msgs::msg::Empty>::SharedPtr stop_sub_;
  rclcpp::Subscription<std_msgs::msg::Empty>::SharedPtr snapshot_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr sim_line_sub_;
  rclcpp::TimerBase::SharedPtr poll_timer_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<TeensyNode>());
  rclcpp::shutdown();
  return 0;
}
