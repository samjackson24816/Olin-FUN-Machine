// teensy_node: connects ROS to the Teensy 4.1.
//
// The node has no logic of its own: it only translates between ROS and the serial lines.
//
// REAL OR SIMULATED, PER COMPONENT
// Every input and output is a "component" (btn_3, hall_1, slider_0, key, ship_shore, lamp_0,
// strip, magnet, motor_0, act_1, solenoid). Each one is either REAL or SIMULATED:
//   real      inputs come from the Teensy, outputs go to the Teensy.
//   simulated inputs come only from /teensy/sim_line (e.g. "HALL 1 0"), the Teensy's own
//             readings of that component are ignored. Outputs are only logged ("[SIM] would send").
// With use_sim:=true everything is simulated. With use_sim:=false everything is real, except the
// components in the parameter sim_components (e.g. "hall_1,btn_5").
// Change it while running:  ros2 topic pub --once /teensy/source std_msgs/msg/String "{data: 'hall_1 sim'}"
// ("all sim" and "all real" work too). /teensy/sources lists the simulated ones once per second.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "fun_hardware/serial_port.hpp"
#include "fun_interfaces/msg/analog_reading.hpp"
#include "fun_interfaces/msg/button_event.hpp"
#include "fun_interfaces/msg/key_event.hpp"
#include "fun_interfaces/msg/lamp_command.hpp"
#include "fun_interfaces/msg/run_done.hpp"
#include "fun_interfaces/msg/ship_shore.hpp"
#include "fun_interfaces/msg/strip_command.hpp"
#include "fun_interfaces/msg/timed_run.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/empty.hpp"
#include "std_msgs/msg/string.hpp"
#include "std_msgs/msg/u_int32.hpp"
#include "std_msgs/msg/u_int8.hpp"

using namespace std::chrono_literals;
using fun_interfaces::msg::AnalogReading;
using fun_interfaces::msg::ButtonEvent;
using fun_interfaces::msg::KeyEvent;
using fun_interfaces::msg::LampCommand;
using fun_interfaces::msg::RunDone;
using fun_interfaces::msg::ShipShore;
using fun_interfaces::msg::StripCommand;
using fun_interfaces::msg::TimedRun;

class TeensyNode : public rclcpp::Node
{
public:
  TeensyNode()
  : Node("teensy")
  {
    // All the publishers and subscriptions are created here
    // this is where we define our interactions with ROS

    // declare_parameter<type>("name", default); makes a setting that can be overwritten

    use_sim_ = declare_parameter<bool>("use_sim", true);
    port_ = declare_parameter<std::string>("port", "/dev/ttyACM0");
    const int num_buttons = declare_parameter<int>("num_buttons", 8);
    const int num_sliders = declare_parameter<int>("num_sliders", 3);
    const int num_halls = declare_parameter<int>("num_halls", 2);
    const int num_lamps = declare_parameter<int>("num_lamps", 2);
    const int num_actuators = declare_parameter<int>("num_actuators", 2);
    const std::string sim_components = declare_parameter<std::string>("sim_components", "");

    // Every component that can be real or simulated.
    for (int i = 0; i < num_buttons; i++) {components_.insert("btn_" + std::to_string(i));}
    for (int i = 0; i < num_halls; i++) {components_.insert("hall_" + std::to_string(i));}
    for (int i = 0; i < num_sliders; i++) {components_.insert("slider_" + std::to_string(i));}
    for (int i = 0; i < num_lamps; i++) {components_.insert("lamp_" + std::to_string(i));}
    for (int i = 0; i < num_actuators; i++) {components_.insert("act_" + std::to_string(i));}
    for (const char * name : {"key", "ship_shore", "strip", "magnet", "motor_0", "solenoid"}) {
      components_.insert(name);
    }
    if (use_sim_) {
      sim_ = components_;
    } else {
      std::istringstream list(sim_components);
      std::string name;
      while (std::getline(list, name, ',')) {
        if (components_.count(name)) {
          sim_.insert(name);
        } else if (!name.empty()) {
          RCLCPP_WARN(get_logger(), "sim_components: unknown component \"%s\"", name.c_str());
        }
      }
    }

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
    // The ship/shore switch is a state, not an event: latched, so a brain that starts later
    // still gets the current position.
    ship_shore_pub_ = create_publisher<ShipShore>(
      "~/ship_shore", rclcpp::QoS(1).reliable().transient_local());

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
        if (cmd.count > 0 && cmd.mode == StripCommand::MODE_SOLID) {
          // Part of the strip: LEDs first..last get the colour, the rest go off.
          const int last = static_cast<int>(cmd.first) + static_cast<int>(cmd.count) - 1;
          set_state(
            "STRIP", "STRIPRANGE " + std::to_string(cmd.first) + " " + std::to_string(last) + " " +
            rgb(cmd.r, cmd.g, cmd.b));
          return;
        }
        const std::string mode = (cmd.mode == StripCommand::MODE_CHASE) ? "CHASE " : "";
        // A chase step of 0 is left out: the Teensy uses its default (and older firmware still works).
        const std::string step = (cmd.mode == StripCommand::MODE_CHASE && cmd.step_ms > 0) ?
          " " + std::to_string(std::clamp<int>(cmd.step_ms, 10, 10000)) : "";
        set_state("STRIP", "STRIP " + mode + rgb(cmd.r, cmd.g, cmd.b) + step);
      });

    // Lever electromagnet: hold level 0..255, 0 = off. Saved state, so it is resent after
    // a reconnect.
    magnet_sub_ = create_subscription<std_msgs::msg::UInt8>(
      "~/magnet", 10, [this](const std_msgs::msg::UInt8 & cmd) {
        set_state("MAGNET", "MAGNET " + std::to_string(cmd.data));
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

    // A ROS topic stands in for the Teensy's lines, for the simulated components.
    sim_line_sub_ = create_subscription<std_msgs::msg::String>(
      "~/sim_line", 10, [this](const std_msgs::msg::String & msg) {handle_line(msg.data, true);});
    source_sub_ = create_subscription<std_msgs::msg::String>(
      "~/source", 10, [this](const std_msgs::msg::String & msg) {set_source(msg.data);});
    sources_pub_ = create_publisher<std_msgs::msg::String>("~/sources", 10);
    sources_timer_ = create_wall_timer(1s, [this] {publish_sources();});
    RCLCPP_INFO(
      get_logger(), "Fake Teensy lines on %s/sim_line, e.g. \"SLIDER 0 900\". Simulated: %s",
      get_fully_qualified_name(), sim_list().c_str());

    if (!use_sim_) {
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
      // A Teensy does not restart when the port opens,
      // so it may have sent READY long ago: resync right away.
      RCLCPP_INFO(get_logger(), "Connected to %s", port_.c_str());
      resync();
    } else {
      RCLCPP_WARN_THROTTLE(
        get_logger(), *get_clock(), 5000, "Waiting for Teensy on %s ...", port_.c_str());
    }
  }

  // Handle one line from the Teensy (or from /teensy/sim_line).
  void handle_line(const std::string & line, bool from_sim = false)
  {
    std::istringstream in(line);
    std::string kind;
    in >> kind;

    // KEY and DONE have different fields from the other lines, so they are read separately.
    if (kind == "KEY") {
      handle_key(in, line, from_sim);
      return;
    }
    if (kind == "DONE") {
      handle_done(in, line, from_sim);
      return;
    }
    if (kind == "SHIPSHORE") {
      handle_ship_shore(in, line, from_sim);
      return;
    }

    int id = -1;
    int value = -1;
    in >> id >> value;

    const std::string component = kind == "BTN" ? "btn_" + std::to_string(id) :
      kind == "SLIDER" ? "slider_" + std::to_string(id) :
      kind == "HALL" ? "hall_" + std::to_string(id) : "";
    if (components_.count(component) && !accepted(component, from_sim)) {
      return;
    }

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
        // Not refused: every version since 6 works, a version 6 Teensy just never reports the
        // ship/shore switch (it reads as OFF) until it is flashed with the new firmware.
        RCLCPP_ERROR(
          get_logger(), "This node speaks protocol version %d. Update the Teensy or this node.%s",
          PROTOCOL_VERSION, id == 6 ? " Until then the ship/shore switch is not read." : "");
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
  void handle_key(std::istringstream & in, const std::string & line, bool from_sim)
  {
    std::string key;
    int value = -1;
    in >> key >> value;
    if (key.size() != 1 || std::string("0123456789abcdef").find(key) == std::string::npos ||
      (value != 0 && value != 1))
    {
      warn_unknown(line);
      return;
    }
    if (!accepted("key", from_sim)) {
      return;
    }
    KeyEvent event;
    event.stamp = now();
    event.key = key;
    event.pressed = (value == 1);
    key_pub_->publish(event);
    RCLCPP_INFO(get_logger(), "Key %s %s", key.c_str(), event.pressed ? "PRESSED" : "released");
  }

  // "SHIPSHORE OFF|SHIP|SHORE"
  void handle_ship_shore(std::istringstream & in, const std::string & line, bool from_sim)
  {
    std::string state;
    in >> state;
    std::transform(
      state.begin(), state.end(), state.begin(),
      [](unsigned char c) {return static_cast<char>(std::toupper(c));});
    ShipShore msg;
    if (state == "OFF") {
      msg.state = ShipShore::OFF;
    } else if (state == "SHIP") {
      msg.state = ShipShore::SHIP;
    } else if (state == "SHORE") {
      msg.state = ShipShore::SHORE;
    } else {
      warn_unknown(line);
      return;
    }
    if (!accepted("ship_shore", from_sim)) {
      return;
    }
    msg.stamp = now();
    ship_shore_pub_->publish(msg);
    RCLCPP_INFO(get_logger(), "Ship/shore switch: %s", state.c_str());
  }

  // "DONE <kind> <id>"
  void handle_done(std::istringstream & in, const std::string & line, bool from_sim)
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
    const std::string component =
      what == "ACT" ? "act_" + std::to_string(id) : what == "MOTOR" ? "motor_0" : "solenoid";
    if (!accepted(component, from_sim)) {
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

  // Which component a command line belongs to ("" = none: STOP, SNAPSHOT, ...).
  static std::string output_component(const std::string & line)
  {
    std::istringstream in(line);
    std::string kind;
    int id = 0;
    in >> kind >> id;
    if (kind == "LAMP" || kind == "LAMPPULSE") {return "lamp_" + std::to_string(id);}
    if (kind == "ACT") {return "act_" + std::to_string(id);}
    if (kind == "MOTOR") {return "motor_0";}
    if (kind == "STRIP" || kind == "STRIPRANGE") {return "strip";}
    if (kind == "MAGNET") {return "magnet";}
    if (kind == "SOLENOID") {return "solenoid";}
    return "";
  }

  std::string sim_list() const
  {
    std::string list;
    for (const std::string & name : sim_) {
      list += (list.empty() ? "" : ",") + name;
    }
    return list;
  }

  void publish_sources()
  {
    std_msgs::msg::String msg;
    msg.data = sim_list();
    sources_pub_->publish(msg);
  }

  // "hall_1 sim", "hall_1 real", "all sim", "all real".
  void set_source(const std::string & text)
  {
    std::istringstream in(text);
    std::string name, mode;
    in >> name >> mode;
    if ((mode != "sim" && mode != "real") || (name != "all" && !components_.count(name))) {
      RCLCPP_WARN(
        get_logger(), "source: expected \"<component> sim|real\", got \"%s\"", text.c_str());
      return;
    }
    const std::set<std::string> chosen = name == "all" ? components_ : std::set<std::string>{name};
    for (const std::string & component : chosen) {
      if (mode == "sim") {
        sim_.insert(component);
      } else {
        sim_.erase(component);
        // An output that goes back to the machine gets its saved setting again.
        for (const auto & [output, line] : state_) {
          if (output_component(line) == component) {
            send(line);
          }
        }
      }
    }
    RCLCPP_INFO(get_logger(), "%s is now %s", name.c_str(), mode == "sim" ? "SIMULATED" : "REAL");
    publish_sources();
  }

  // Inputs only: a line from the Teensy is dropped for a simulated component, and a line from
  // /teensy/sim_line is dropped for a real one.
  bool accepted(const std::string & component, bool from_sim)
  {
    if ((sim_.count(component) > 0) == from_sim) {
      return true;
    }
    RCLCPP_DEBUG(
      get_logger(), "Ignored %s line for %s component %s", from_sim ? "simulated" : "Teensy",
      from_sim ? "a real" : "a simulated", component.c_str());
    return false;
  }

  // Send one command line to the Teensy (for a simulated component: only log it).
  void send(const std::string & line)
  {
    const std::string component = output_component(line);
    const bool simulated = component.empty() ? use_sim_ : sim_.count(component) > 0;
    if (simulated) {
      RCLCPP_INFO(get_logger(), "[SIM] would send to Teensy: %s", line.c_str());
    } else if (!serial_.write_line(line)) {
      // Saved settings are resent when the Teensy connects. One-time actions are dropped.
      RCLCPP_WARN(get_logger(), "Teensy not connected, could not send: %s", line.c_str());
    }
  }

  // Member variables (can be used by all functions)
  static constexpr int PROTOCOL_VERSION = 7;

  bool use_sim_;
  std::set<std::string> components_;  // every component
  std::set<std::string> sim_;         // the simulated ones
  std::string port_;
  fun_hardware::SerialPort serial_;
  std::chrono::steady_clock::time_point last_connect_try_{};
  std::map<std::string, std::string> state_;  // output name -> last command line

  std::vector<rclcpp::Publisher<ButtonEvent>::SharedPtr> btn_pubs_;
  std::vector<rclcpp::Publisher<AnalogReading>::SharedPtr> slider_pubs_;
  std::vector<rclcpp::Publisher<ButtonEvent>::SharedPtr> hall_pubs_;
  rclcpp::Publisher<KeyEvent>::SharedPtr key_pub_;
  rclcpp::Publisher<RunDone>::SharedPtr done_pub_;
  rclcpp::Publisher<ShipShore>::SharedPtr ship_shore_pub_;
  std::vector<rclcpp::Subscription<LampCommand>::SharedPtr> lamp_subs_;
  rclcpp::Subscription<StripCommand>::SharedPtr strip_sub_;
  rclcpp::Subscription<std_msgs::msg::UInt8>::SharedPtr magnet_sub_;
  rclcpp::Subscription<TimedRun>::SharedPtr motor_sub_;
  std::vector<rclcpp::Subscription<TimedRun>::SharedPtr> act_subs_;
  rclcpp::Subscription<std_msgs::msg::UInt32>::SharedPtr solenoid_sub_;
  rclcpp::Subscription<std_msgs::msg::Empty>::SharedPtr stop_sub_;
  rclcpp::Subscription<std_msgs::msg::Empty>::SharedPtr snapshot_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr sim_line_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr source_sub_;
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr sources_pub_;
  rclcpp::TimerBase::SharedPtr sources_timer_;
  rclcpp::TimerBase::SharedPtr poll_timer_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<TeensyNode>());
  rclcpp::shutdown();
  return 0;
}
