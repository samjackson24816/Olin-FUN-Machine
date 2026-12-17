cmake_minimum_required(VERSION 3.20)
project(fun_hardware)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(fun_interfaces REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(ament_index_cpp REQUIRED)

# Teensy: bridge between ROS and the Teensy 4.1 (all of its inputs and outputs)
add_executable(teensy_node
  src/teensy_node.cpp
  src/serial_port.cpp
)
target_include_directories(teensy_node PRIVATE include)
target_link_libraries(teensy_node PRIVATE
  rclcpp::rclcpp
  ${std_msgs_TARGETS}
  ${fun_interfaces_TARGETS}
)
install(TARGETS teensy_node DESTINATION lib/${PROJECT_NAME})

# Button LEDs: the four button NeoPixels, driven from Pi GPIO21.

# The neopixel driver requires us to run this with sudo
# That happens only on a Raspberry Pi (Linux arm). Elsewhere, such as on the Mac, the node is
# simulation only and nothing is downloaded. Override with -DFUN_BUTTON_LED_HW=ON or OFF.


if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm)")
  set(_led_hw_default ON)
else()
  set(_led_hw_default OFF)
endif()
option(FUN_BUTTON_LED_HW "Build button_led_node with the rpi_ws281x hardware backend" ${_led_hw_default})

add_executable(button_led_node src/button_led_node.cpp)
target_include_directories(button_led_node PRIVATE include)
target_link_libraries(button_led_node PRIVATE
  rclcpp::rclcpp
  ${fun_interfaces_TARGETS}
)
if(FUN_BUTTON_LED_HW)
  include(FetchContent)
  FetchContent_Declare(rpi_ws281x
    GIT_REPOSITORY https://github.com/jgarff/rpi_ws281x.git
    GIT_TAG 22f2e35012704845d82e06d2fa2e10fbc810ecaa  # pinned commit
    EXCLUDE_FROM_ALL  # build it into the node only; do not install its files
  )
  set(BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(BUILD_TEST OFF CACHE BOOL "" FORCE)
  # The library's own CMakeLists is very old; this lets new CMake versions accept it.
  set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  FetchContent_MakeAvailable(rpi_ws281x)
  target_compile_definitions(button_led_node PRIVATE HAVE_WS281X)
  target_include_directories(button_led_node PRIVATE ${rpi_ws281x_SOURCE_DIR})
  target_link_libraries(button_led_node PRIVATE ws2811)
else()
  message(STATUS "button_led_node: simulation only (no rpi_ws281x)")
endif()
install(TARGETS button_led_node DESTINATION lib/${PROJECT_NAME})

# LED matrix: the 16x32 HUB75 panel on the Pi's GPIO pins.
# Like the button LEDs, the hardware library (rpi-rgb-led-matrix) is downloaded and built only
# on a Raspberry Pi; elsewhere the node is simulation only. Override with -DFUN_MATRIX_HW=ON or OFF.
option(FUN_MATRIX_HW "Build matrix_node with the rpi-rgb-led-matrix hardware backend" ${_led_hw_default})

# Font, text layout and countdown text. No ROS, so the unit test can use it directly.
add_library(matrix_render STATIC src/matrix_render.cpp)
target_include_directories(matrix_render PUBLIC include)

add_executable(matrix_node src/matrix_node.cpp)
target_link_libraries(matrix_node PRIVATE
  matrix_render
  rclcpp::rclcpp
  ${fun_interfaces_TARGETS}
)
if(FUN_MATRIX_HW)
  include(FetchContent)
  # Download only (SOURCE_SUBDIR points at a folder that does not exist): the library's own
  # CMakeLists also builds Python bindings, so its lib/ folder is compiled here instead,
  # with the same file list as its lib/Makefile.
  FetchContent_Declare(rgb_matrix
    GIT_REPOSITORY https://github.com/hzeller/rpi-rgb-led-matrix.git
    GIT_TAG a8dd6854580b7e2b18d0f697cec94415dd8824cd  # pinned commit
    SOURCE_SUBDIR do-not-build
  )
  FetchContent_MakeAvailable(rgb_matrix)
  set(_rgbm_lib ${rgb_matrix_SOURCE_DIR}/lib)
  add_library(rgbmatrix_static STATIC
    ${_rgbm_lib}/bdf-font.cc
    ${_rgbm_lib}/content-streamer.cc
    ${_rgbm_lib}/content-streamer-c.cc
    ${_rgbm_lib}/frame-sequence.cc
    ${_rgbm_lib}/frame-sequence-c.cc
    ${_rgbm_lib}/framebuffer.cc
    ${_rgbm_lib}/gpio.cc
    ${_rgbm_lib}/graphics.cc
    ${_rgbm_lib}/hardware-mapping.c
    ${_rgbm_lib}/led-matrix.cc
    ${_rgbm_lib}/led-matrix-c.cc
    ${_rgbm_lib}/multiplex-mappers.cc
    ${_rgbm_lib}/options-initialize.cc
    ${_rgbm_lib}/pixel-mapper.cc
    ${_rgbm_lib}/rp1/rp1_pio_backend.cc
    ${_rgbm_lib}/rp1/rp1_pio_support.c
    ${_rgbm_lib}/rp1/rp1_rio_backend.cc
    ${_rgbm_lib}/thread.cc
  )
  set_target_properties(rgbmatrix_static PROPERTIES CXX_STANDARD 17)
  target_compile_options(rgbmatrix_static PRIVATE -w)  # not our code: hide its warnings
  # SYSTEM: its headers' warnings do not show up when matrix_node includes them
  target_include_directories(rgbmatrix_static SYSTEM
    PUBLIC ${rgb_matrix_SOURCE_DIR}/include
    PRIVATE ${_rgbm_lib}/rp1/rp1_pio_vendor/piolib/include ${_rgbm_lib}/rp1/rp1_pio_vendor/include
  )
  find_package(Threads REQUIRED)
  target_link_libraries(rgbmatrix_static PUBLIC Threads::Threads rt m)
  target_compile_definitions(matrix_node PRIVATE HAVE_RGB_MATRIX)
  target_link_libraries(matrix_node PRIVATE rgbmatrix_static)
else()
  message(STATUS "matrix_node: simulation only (no rpi-rgb-led-matrix)")
endif()
install(TARGETS matrix_node DESTINATION lib/${PROJECT_NAME})

# Clip ID -> media file (with random takes). No ROS, so the unit test can use it directly.
add_library(clip_library STATIC src/clip_library.cpp)
target_include_directories(clip_library PUBLIC include)

# mpv processes and the long-lived mpv that clips are loaded into.
add_library(mpv_media STATIC src/media_process.cpp src/mpv_session.cpp)
target_include_directories(mpv_media PUBLIC include)

# Clip player: plays voice lines / videos / sounds (simulated, or real with mpv)
add_executable(clip_player_node
  src/clip_player_node.cpp
)
target_include_directories(clip_player_node PRIVATE include)
target_link_libraries(clip_player_node PRIVATE
  clip_library
  mpv_media
  rclcpp::rclcpp
  rclcpp_action::rclcpp_action
  ${fun_interfaces_TARGETS}
)
install(TARGETS clip_player_node DESTINATION lib/${PROJECT_NAME})

# Presence from the camera: detector output -> who is near the machine. No ROS, no OpenCV,
# so the unit test can use it directly.
add_library(presence_logic STATIC src/presence_logic.cpp)
target_include_directories(presence_logic PUBLIC include)

# Camera: runs the person detector (models/yolox_nano.onnx) on the USB camera's frames and
# publishes /presence. Needs OpenCV, which pixi installs; the Docker sim has none, so there the
# node is skipped and /presence comes from the dashboard.
find_package(OpenCV QUIET COMPONENTS core imgproc imgcodecs videoio dnn)
if(OpenCV_FOUND)
  add_executable(camera_node src/camera_node.cpp)
  target_include_directories(camera_node PRIVATE include ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(camera_node PRIVATE
    presence_logic
    ${OpenCV_LIBS}
    rclcpp::rclcpp
    ament_index_cpp::ament_index_cpp
    ${std_msgs_TARGETS}
    ${sensor_msgs_TARGETS}
    ${fun_interfaces_TARGETS}
  )
  install(TARGETS camera_node DESTINATION lib/${PROJECT_NAME})
else()
  message(STATUS "camera_node: not built (no OpenCV)")
endif()
install(DIRECTORY models DESTINATION share/${PROJECT_NAME})

# Clip lists (clips_*.yaml): installed so the launch file can find them
install(DIRECTORY config DESTINATION share/${PROJECT_NAME})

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

  # Unit tests for the matrix drawing (no ROS, no hardware)
  find_package(ament_cmake_gtest REQUIRED)
  ament_add_gtest(test_matrix_render test/test_matrix_render.cpp)
  target_link_libraries(test_matrix_render matrix_render)
  ament_add_gtest(test_clip_library test/test_clip_library.cpp)
  target_link_libraries(test_clip_library clip_library)
  ament_add_gtest(test_presence_logic test/test_presence_logic.cpp)
  target_link_libraries(test_presence_logic presence_logic)
  ament_add_gtest(test_mpv_overlay test/test_mpv_overlay.cpp)
  target_link_libraries(test_mpv_overlay mpv_media)
  # parent_watch.hpp (the root nodes stop when their show is gone): header only, Linux only
  ament_add_gtest(test_parent_watch test/test_parent_watch.cpp)
  target_include_directories(test_parent_watch PRIVATE include)
  # MpvSession's start watchdog, against a fake mpv (needs python3)
  ament_add_gtest(test_mpv_session test/test_mpv_session.cpp)
  target_link_libraries(test_mpv_session mpv_media)
  target_compile_definitions(test_mpv_session PRIVATE
    FAKE_MPV="${CMAKE_CURRENT_SOURCE_DIR}/test/fake_mpv.py")
endif()

ament_package()
