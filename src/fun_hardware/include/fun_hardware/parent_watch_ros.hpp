// ROS glue for parent_watch.hpp, shared by matrix_node and button_led_node (the nodes that run
// as root through sudo). See parent_watch.hpp for why.

#pragma once

#include <unistd.h>

#include <chrono>
#include <memory>
#include <string>

#include "fun_hardware/parent_watch.hpp"
#include "rclcpp/rclcpp.hpp"

namespace fun_hardware
{

// Stops older instances of this same program whose show is gone, so two of them do not fight
// over the hardware. Call before taking the hardware. Never touches an instance whose launcher
// is still running.
inline void stop_orphaned_instances(const rclcpp::Logger & logger)
{
  namespace pw = parent_watch;
  const auto orphans = pw::find_orphans(pw::self_exe(), getpid());
  pw::stop_orphans(orphans, [&logger](const std::string & line) {
      RCLCPP_WARN(logger, "%s", line.c_str());
    });
}

// Shuts ROS down (so spin returns and the node clears its hardware, as on Ctrl-C) once the
// process that launched this node is gone. Checked once a second. Keep the returned timer.
inline rclcpp::TimerBase::SharedPtr watch_launcher(rclcpp::Node & node)
{
  const auto watch = parent_watch::LauncherWatch::start();
  if (!watch) {
    RCLCPP_WARN(node.get_logger(), "No launcher to watch (started by init or systemd)");
    return nullptr;
  }
  RCLCPP_INFO(node.get_logger(), "Will stop when %s (pid %d) stops",
    watch->launcher().comm.c_str(), watch->launcher().pid);
  const auto logger = node.get_logger();
  return node.create_wall_timer(std::chrono::seconds(1),
    [w = *watch, logger, done = std::make_shared<bool>(false)]() {
      if (*done) {
        return;
      }
      const std::string why = w.why_gone();
      if (!why.empty()) {
        *done = true;
        RCLCPP_WARN(logger, "The show that started this node stopped (%s): shutting down",
          why.c_str());
        rclcpp::shutdown();
      }
    });
}

}  // namespace fun_hardware
