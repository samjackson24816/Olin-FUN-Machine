cmake_minimum_required(VERSION 3.20)
project(fun_core)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(fun_interfaces REQUIRED)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Brain: runs the scenes of docs/Script.md
add_executable(brain
  src/brain.cpp
  src/machine.cpp
  src/steps.cpp
  src/scenes/armed_button_scene.cpp
  src/scenes/aughhh_scene.cpp
  src/scenes/big_problem_scene.cpp
  src/scenes/dollar_eater_scene.cpp
  src/scenes/intro_scene.cpp
  src/scenes/lil_jokes_scene.cpp
  src/scenes/loop_scene.cpp
  src/scenes/press_button_scene.cpp
  src/scenes/punch_scene.cpp
  src/scenes/reboot_scene.cpp
  src/scenes/sliders_chord_scene.cpp
  src/scenes/sliders_scene.cpp
  src/scenes/startup_scene.cpp
  src/number_words.cpp
  src/pixel_art.cpp
  src/matrix_art.cpp
  src/scenes/reconciliation_scene.cpp
)
target_include_directories(brain PRIVATE include)
target_link_libraries(brain PRIVATE
  rclcpp::rclcpp
  rclcpp_action::rclcpp_action
  std_msgs::std_msgs
  ${fun_interfaces_TARGETS}
)
install(TARGETS brain DESTINATION lib/${PROJECT_NAME})


if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  # the following line skips the linter which checks for copyrights
  # comment the line when a copyright and license is added to all source files
  set(ament_cmake_copyright_FOUND TRUE)
  # the following line skips cpplint (only works in a git repo)
  # comment the line when this package is in a git repo and when
  # a copyright and license is added to all source files
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()

  # Unit tests for the scene logic (no ROS needed)
  find_package(ament_cmake_gtest REQUIRED)
  ament_add_gtest(test_scene_logic test/test_scene_logic.cpp)
  target_include_directories(test_scene_logic PRIVATE include)
  ament_add_gtest(test_number_words test/test_number_words.cpp src/number_words.cpp)
  target_include_directories(test_number_words PRIVATE include)
  ament_add_gtest(test_sliders_chord_logic test/test_sliders_chord_logic.cpp)
  target_include_directories(test_sliders_chord_logic PRIVATE include)
  # Camera detection on/off and presence across scene changes (Machine with real scenes)
  ament_add_gtest(test_machine_presence test/test_machine_presence.cpp
    src/machine.cpp src/steps.cpp src/scenes/intro_scene.cpp src/scenes/press_button_scene.cpp
    src/pixel_art.cpp)
  target_include_directories(test_machine_presence PRIVATE include)
  target_link_libraries(test_machine_presence rclcpp::rclcpp)
  # Strip, lamps and matrix at the start of each scene
  ament_add_gtest(test_machine_lights test/test_machine_lights.cpp
    src/machine.cpp src/steps.cpp src/scenes/lil_jokes_scene.cpp src/pixel_art.cpp)
  target_include_directories(test_machine_lights PRIVATE include)
  target_link_libraries(test_machine_lights rclcpp::rclcpp)
  # The small lever: magnet levels, the drop, the sparks and the reattach (A Big Problem, AUGHHH)
  ament_add_gtest(test_lever_off_loop test/test_lever_off_loop.cpp
    src/machine.cpp src/steps.cpp src/scenes/big_problem_scene.cpp src/scenes/aughhh_scene.cpp
    src/scenes/startup_scene.cpp src/pixel_art.cpp)
  target_include_directories(test_lever_off_loop PRIVATE include)
  target_link_libraries(test_lever_off_loop rclcpp::rclcpp)
  # Background music: fades, ducking under lines, scene changes; Reconciliation's two loops;
  # the general music from Startup through The Punch
  ament_add_gtest(test_music test/test_music.cpp
    src/machine.cpp src/steps.cpp src/scenes/reconciliation_scene.cpp src/number_words.cpp
    src/pixel_art.cpp src/matrix_art.cpp src/scenes/startup_scene.cpp
    src/scenes/big_problem_scene.cpp src/scenes/aughhh_scene.cpp
    src/scenes/dollar_eater_scene.cpp src/scenes/armed_button_scene.cpp
    src/scenes/punch_scene.cpp src/scenes/sliders_chord_scene.cpp)
  target_include_directories(test_music PRIVATE include)
  target_link_libraries(test_music rclcpp::rclcpp)
  # The ship/shore switch tone: global, across scene changes
  ament_add_gtest(test_ship_shore test/test_ship_shore.cpp
    src/machine.cpp src/steps.cpp src/pixel_art.cpp)
  target_include_directories(test_ship_shore PRIVATE include)
  target_link_libraries(test_ship_shore rclcpp::rclcpp)
  ament_add_gtest(test_pixel_art test/test_pixel_art.cpp src/pixel_art.cpp src/matrix_art.cpp)
  target_include_directories(test_pixel_art PRIVATE include)

endif()

ament_package()
