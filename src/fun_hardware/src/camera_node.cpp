// camera_node: who is near the machine, seen by the USB camera. The brain reads /presence.
//
// Topics (published)
//   /presence            (fun_interfaces/Presence)      the steady level, only when it changes
//   /camera/closeness    (std_msgs/Float32)             nearest person's closeness 0..1, after
//                                                       each detection (for setting thresholds)
//   /camera/debug_image  (sensor_msgs/CompressedImage)  small JPEG with the boxes, only while
//                                                       something subscribes (the dashboard)
// Topics (subscribed)
//   /camera/detect       (std_msgs/Bool, transient local)  from the brain: true while the scene
//                                                       uses presence (Intro, Press the Button)
//
// Detection is costly (most of a core on the Pi), so it runs only while /camera/detect is true,
// or until the first message comes (no brain: detecting, e.g. for calibrating). While it is off
// the camera stays open but its frames are not decoded, so detection is back within a frame of
// being turned on (opening the camera again takes seconds). Turning it off forgets the level:
// /presence goes to NOBODY (if it was anything else) and says nothing more until detection is
// on again and someone is seen. By hand: ros2 topic pub -1 --qos-durability transient_local
// /camera/detect std_msgs/msg/Bool "{data: false}"
//
// A thread reads the camera all the time and keeps only the newest frame: OpenCV queues frames,
// so reading only when a detection starts would give frames seconds old. A timer runs YOLOX-Nano
// (a person detector already trained on the COCO pictures, models/yolox_nano.onnx) on the newest
// frame, and presence_logic.hpp turns the boxes into a level. Frames stay in memory: nothing is
// written to disk.
//
// If the camera cannot be opened or stops sending frames, the node tries again every 2 s and
// publishes nothing meanwhile, so the brain keeps the last level.
//
// Parameters (the ones marked * can be changed while running, with `ros2 param set`):
//   device          (string, the HD USB Camera's /dev/v4l/by-id path)  a video file also works,
//                                                                      for testing
//   width, height   (int, 640, 480)  asked of the camera (MJPEG)
//   rotate          (int, 0)         0, 90, 180 or 270: degrees clockwise that turn the picture
//                                    upright, if the camera is mounted turned
//   model           (string, "")     ONNX file; "" = models/yolox_nano.onnx of this package
//   detect_hz       (double, 5.0)    detections per second, at most
//   threads         (int, 2)         CPU threads for the detector (the Pi also plays the video)
// * min_score, roi_left, roi_right, edge_px            see ViewConfig in presence_logic.hpp
// * nearby, at_machine, hysteresis, enter_sec, leave_sec   see PresenceConfig
// * debug_image_hz  (double, 2.0)    debug pictures per second while subscribed; 0 = none

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ament_index_cpp/get_package_share_path.hpp"
#include "fun_hardware/presence_logic.hpp"
#include "fun_interfaces/msg/presence.hpp"
#include "opencv2/core.hpp"
#include "opencv2/core/utils/logger.hpp"
#include "opencv2/dnn.hpp"
#include "opencv2/imgcodecs.hpp"
#include "opencv2/imgproc.hpp"
#include "opencv2/videoio.hpp"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include "std_msgs/msg/bool.hpp"
#include "std_msgs/msg/float32.hpp"

using fun_interfaces::msg::Presence;
using sensor_msgs::msg::CompressedImage;
using std::string;
using std::vector;
using std::chrono::milliseconds;
using std::this_thread::sleep_for;
using std_msgs::msg::Bool;
using std_msgs::msg::Float32;
using Seconds = std::chrono::duration<double>;
using namespace std::chrono_literals;

namespace fun_hardware
{
namespace
{

const char * DEFAULT_DEVICE =
  "/dev/v4l/by-id/usb-HD_USB_Camera_HD_USB_Camera_2020040501-video-index0";
constexpr int INPUT_SIZE = 416;  // YOLOX-Nano's input is 416 x 416
constexpr int OUTPUT_ROW = 85;
constexpr float DECODE_MIN_SCORE = 0.25f;  // weaker boxes are dropped; min_score decides the rest
constexpr float NMS_IOU = 0.5f;
constexpr double STALE_SEC = 1.0;  // a newest frame older than this means the camera stalled
constexpr int READ_FAILURES_TO_REOPEN = 20;  // failed reads in a row (50 ms apart)
constexpr auto RETRY = 2s;

// Float defaults as parameters: 0.4 rather than 0.4000000059604645
double tidy(float value)
{
  return std::round(value * 1000.0) / 1000.0;
}

double steady_now()
{
  return Seconds(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const char * level_name(int level)
{
  switch (level) {
    case presence_level::NEARBY: return "NEARBY";
    case presence_level::AT_MACHINE: return "AT_MACHINE";
    default: return "NOBODY";
  }
}

// Reads the camera in its own thread and keeps only the newest frame.
class Camera
{
public:
  Camera(string device, int width, int height, rclcpp::Logger logger)
  : device_(std::move(device)), width_(width), height_(height), logger_(logger),
    thread_([this] {run();})
  {
  }

  ~Camera()
  {
    running_ = false;
    thread_.join();
  }

  // false = only take frames off the camera without decoding them (nearly free), so the
  // camera keeps streaming and `latest` is fresh again within a frame of turning it back on.
  void set_decoding(bool on) {decoding_ = on;}

  // The newest frame and when it arrived (steady clock seconds). False before the first one.
  bool latest(cv::Mat & frame, double & stamp)
  {
    std::scoped_lock lock(mutex_);
    frame = frame_;  // shares the pixels: the reader never writes into a frame again
    stamp = stamp_;
    return !frame.empty();
  }

private:
  void run()
  {
    const bool is_device = device_.rfind("/dev/", 0) == 0;
    bool warned = false;
    bool logged_open = false;  // a file reopens at each loop: say "open" once, and after errors
    while (running_) {
      cv::VideoCapture cap;
      if (is_device) {
        cap.open(device_, cv::CAP_V4L2);
      } else {
        cap.open(device_);
      }
      if (!cap.isOpened()) {
        if (!warned) {
          RCLCPP_ERROR(logger_, "Camera: cannot open %s, trying every 2 s", device_.c_str());
          warned = true;
          logged_open = false;
        }
        sleep_while_running(RETRY);
        continue;
      }
      if (is_device) {
        cap.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
        cap.set(cv::CAP_PROP_FRAME_WIDTH, width_);
        cap.set(cv::CAP_PROP_FRAME_HEIGHT, height_);
        cap.set(cv::CAP_PROP_FPS, 30);
      }
      if (!logged_open) {
        RCLCPP_INFO(
          logger_, "Camera: %s open, %dx%d", device_.c_str(),
          static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)),
          static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT)));
        logged_open = true;
      }
      warned = false;
      // A file is played at its own frame rate, like a camera would send it
      const double file_fps = is_device ? 0 : cap.get(cv::CAP_PROP_FPS);
      const auto file_frame_time = milliseconds(
        file_fps > 0 ? static_cast<int>(1000 / file_fps) : 33);

      int failures = 0;
      while (running_ && failures < READ_FAILURES_TO_REOPEN) {
        if (!decoding_) {
          // grab() takes the frame off the camera; retrieve() (in read()) would decode it
          if (!cap.grab()) {
            failures++;
            sleep_for(50ms);
            continue;
          }
          failures = 0;
          if (!is_device) {
            sleep_for(file_frame_time);
          }
          continue;
        }
        cv::Mat frame;  // a new one each time: the last one may still be in use
        if (!cap.read(frame) || frame.empty()) {
          failures++;
          sleep_for(50ms);
          continue;
        }
        failures = 0;
        {
          std::scoped_lock lock(mutex_);
          frame_ = frame;
          stamp_ = steady_now();
        }
        if (!is_device) {
          sleep_for(file_frame_time);
        }
      }
      if (running_ && is_device) {
        RCLCPP_ERROR(logger_, "Camera: no frames from %s, opening it again", device_.c_str());
        logged_open = false;
      }
    }
  }

  void sleep_while_running(milliseconds time)
  {
    for (auto slept = 0ms; running_ && slept < time; slept += 100ms) {
      sleep_for(100ms);
    }
  }

  const string device_;
  const int width_;
  const int height_;
  rclcpp::Logger logger_;
  std::atomic<bool> running_{true};
  std::atomic<bool> decoding_{true};
  std::mutex mutex_;
  cv::Mat frame_;
  double stamp_ = 0;
  std::thread thread_;  // last: starts after everything above is set up
};

// YOLOX-Nano through OpenCV's dnn module.
class Detector
{
public:
  explicit Detector(const string & model)
  : net_(cv::dnn::readNet(model))
  {
  }

  vector<PersonBox> people(const cv::Mat & frame)
  {
    // Scale the frame into the top-left corner of a gray 416 x 416 square, as YOLOX was trained.
    const float scale = std::min(
      static_cast<float>(INPUT_SIZE) / frame.cols, static_cast<float>(INPUT_SIZE) / frame.rows);
    cv::Mat input(INPUT_SIZE, INPUT_SIZE, CV_8UC3, cv::Scalar(114, 114, 114));
    cv::Mat resized;
    cv::resize(
      frame, resized,
      cv::Size(static_cast<int>(frame.cols * scale), static_cast<int>(frame.rows * scale)));
    resized.copyTo(input(cv::Rect(0, 0, resized.cols, resized.rows)));

    net_.setInput(cv::dnn::blobFromImage(input, 1.0, cv::Size(), cv::Scalar(), false, false));
    const cv::Mat out = net_.forward();  // 1 x 3549 x 85
    if (out.dims != 3 || out.size[2] != OUTPUT_ROW || out.type() != CV_32F) {
      throw std::runtime_error("the model's output is not YOLOX's (1 x N x 85 floats)");
    }
    const LetterboxInfo letterbox{INPUT_SIZE, scale, frame.cols, frame.rows};
    return nms(
      decode_yolox(out.ptr<float>(), out.size[1], letterbox, DECODE_MIN_SCORE),
      NMS_IOU);
  }

private:
  cv::dnn::Net net_;
};

}  // namespace

class CameraNode : public rclcpp::Node
{
public:
  CameraNode()
  : Node("camera")
  {
    const auto device = declare_parameter<string>("device", DEFAULT_DEVICE);
    const int width = declare_parameter<int>("width", 640);
    const int height = declare_parameter<int>("height", 480);
    rotate_ = declare_parameter<int>("rotate", 0);
    auto model = declare_parameter<string>("model", "");
    double detect_hz = declare_parameter<double>("detect_hz", 5.0);
    const int threads = declare_parameter<int>("threads", 2);

    const ViewConfig view;
    declare_parameter<double>("min_score", tidy(view.min_score));
    declare_parameter<double>("roi_left", tidy(view.roi_left));
    declare_parameter<double>("roi_right", tidy(view.roi_right));
    declare_parameter<int>("edge_px", view.edge_px);
    const PresenceConfig presence;
    declare_parameter<double>("nearby", tidy(presence.nearby));
    declare_parameter<double>("at_machine", tidy(presence.at_machine));
    declare_parameter<double>("hysteresis", tidy(presence.hysteresis));
    declare_parameter<double>("enter_sec", presence.enter_sec);
    declare_parameter<double>("leave_sec", presence.leave_sec);
    declare_parameter<double>("debug_image_hz", 2.0);

    if (rotate_ != 0 && rotate_ != 90 && rotate_ != 180 && rotate_ != 270) {
      RCLCPP_WARN(get_logger(), "rotate must be 0, 90, 180 or 270, not %d: using 0", rotate_);
      rotate_ = 0;
    }
    if (detect_hz <= 0) {
      detect_hz = 5.0;
    }
    if (model.empty()) {
      model = (ament_index_cpp::get_package_share_path("fun_hardware") / "models" /
        "yolox_nano.onnx").string();
    }
    cv::setNumThreads(std::max(1, threads));
    // OpenCV's own warnings would repeat at every retry while the camera is missing
    cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    try {
      detector_ = std::make_unique<Detector>(model);
    } catch (const cv::Exception & e) {
      RCLCPP_FATAL(get_logger(), "Cannot load the person detector %s: %s", model.c_str(), e.what());
      throw;
    }

    filter_ = std::make_unique<PresenceFilter>(presence_config());
    presence_pub_ = create_publisher<Presence>("/presence", 10);
    closeness_pub_ = create_publisher<Float32>("/camera/closeness", 10);
    debug_pub_ = create_publisher<CompressedImage>("/camera/debug_image", 1);
    camera_ = std::make_unique<Camera>(device, width, height, get_logger());
    // Transient local, like the brain's publisher: the current state arrives even if the brain
    // sent it before this node started
    detect_sub_ = create_subscription<Bool>(
      "/camera/detect", rclcpp::QoS(1).reliable().transient_local(),
      [this](const Bool & msg) {set_detecting(msg.data);});
    timer_ = create_wall_timer(
      Seconds(1.0 / detect_hz), [this] {detect();});

    RCLCPP_INFO(
      get_logger(), "Camera: detecting people up to %.1f times a second (%d threads), model %s",
      detect_hz, std::max(1, threads), model.c_str());
  }

private:
  float param(const char * name) {return static_cast<float>(get_parameter(name).as_double());}

  ViewConfig view_config()
  {
    ViewConfig view;
    view.min_score = param("min_score");
    view.roi_left = param("roi_left");
    view.roi_right = param("roi_right");
    view.edge_px = static_cast<int>(get_parameter("edge_px").as_int());
    return view;
  }

  PresenceConfig presence_config()
  {
    PresenceConfig presence;
    presence.nearby = param("nearby");
    presence.at_machine = param("at_machine");
    presence.hysteresis = param("hysteresis");
    presence.enter_sec = get_parameter("enter_sec").as_double();
    presence.leave_sec = get_parameter("leave_sec").as_double();
    return presence;
  }

  void set_detecting(bool on)
  {
    if (on == detecting_) {
      return;
    }
    detecting_ = on;
    camera_->set_decoding(on);
    if (on) {
      RCLCPP_INFO(get_logger(), "Camera: detection on (the scene uses presence)");
      return;
    }
    // Start over next time: no level or hold time carries over to the next scene that uses it
    const int was = published_level_;
    filter_ = std::make_unique<PresenceFilter>(presence_config());
    published_level_ = presence_level::NOBODY;
    if (was != presence_level::NOBODY) {
      Presence msg;
      msg.stamp = this->now();
      msg.level = presence_level::NOBODY;
      presence_pub_->publish(msg);
    }
    RCLCPP_INFO(
      get_logger(), "Camera: detection off (the scene does not use presence)%s",
      was != presence_level::NOBODY ? ", presence NOBODY" : "");
  }

  void detect()
  {
    if (!detecting_) {
      return;
    }
    cv::Mat frame;
    double stamp = 0;
    if (!camera_->latest(frame, stamp) || stamp == last_stamp_) {
      return;  // no frame yet, or no new one since the last detection
    }
    const double now = steady_now();
    if (now - stamp > STALE_SEC) {
      return;  // the camera stalled (it logs that itself): keep the last level
    }
    last_stamp_ = stamp;

    cv::Mat upright;
    if (rotate_ == 0) {
      upright = frame;
    } else {
      const int code = rotate_ == 90 ? cv::ROTATE_90_CLOCKWISE :
        rotate_ == 180 ? cv::ROTATE_180 : cv::ROTATE_90_COUNTERCLOCKWISE;
      cv::rotate(frame, upright, code);  // into a new image: `frame` is shared with the reader
    }

    const double started = steady_now();
    vector<PersonBox> boxes;
    try {
      boxes = detector_->people(upright);
    } catch (const std::exception & e) {
      RCLCPP_ERROR_THROTTLE(get_logger(), *get_clock(), 10000, "Detection failed: %s", e.what());
      return;
    }
    note_detection_time(steady_now() - started);

    const ViewConfig view = view_config();
    filter_->set_config(presence_config());
    const float closeness =
      nearest_closeness(boxes, upright.cols, upright.rows, view);
    const int level = filter_->update(closeness, now);

    Float32 closeness_msg;
    closeness_msg.data = closeness;
    closeness_pub_->publish(closeness_msg);

    if (level != published_level_) {
      Presence msg;
      msg.stamp = this->now();
      msg.level = static_cast<uint8_t>(level);
      presence_pub_->publish(msg);
      RCLCPP_INFO(
        get_logger(), "Presence: %s -> %s (closeness %.2f)", level_name(published_level_),
        level_name(level), closeness);
      published_level_ = level;
    }

    publish_debug_image(upright, boxes, view, closeness, level, now);
  }

  // Logs the average detection time once, after the first 50.
  void note_detection_time(double sec)
  {
    if (timed_ < 0) {
      return;
    }
    detection_sec_ += sec;
    if (++timed_ == 50) {
      RCLCPP_INFO(get_logger(), "Camera: a detection takes %.0f ms", detection_sec_ / 50 * 1000);
      timed_ = -1;
    }
  }

  void publish_debug_image(
    const cv::Mat & frame, const vector<PersonBox> & boxes, const ViewConfig & view,
    float closeness, int level, double now)
  {
    const double hz = get_parameter("debug_image_hz").as_double();
    if (hz <= 0 || debug_pub_->get_subscription_count() == 0 || now - last_debug_ < 1.0 / hz) {
      return;
    }
    last_debug_ = now;

    cv::Mat img = frame.clone();
    const cv::Scalar yellow(0, 220, 255), green(0, 255, 0), gray(160, 160, 160);
    for (const float roi : {view.roi_left, view.roi_right}) {
      const int x = static_cast<int>(roi * img.cols);
      cv::line(img, cv::Point(x, 0), cv::Point(x, img.rows), yellow, 1);
    }
    for (const auto & box : boxes) {
      const bool counts = in_view(box, img.cols, view);
      const cv::Point top_left(static_cast<int>(box.x1), static_cast<int>(box.y1));
      cv::rectangle(
        img, top_left, cv::Point(static_cast<int>(box.x2), static_cast<int>(box.y2)),
        counts ? green : gray, 2);
      cv::putText(
        img, cv::format("%.2f", box.score), top_left + cv::Point(3, 18),
        cv::FONT_HERSHEY_SIMPLEX, 0.6, counts ? green : gray, 2);
    }
    cv::putText(
      img, cv::format("%s  closeness %.2f", level_name(level), closeness), cv::Point(8, 28),
      cv::FONT_HERSHEY_SIMPLEX, 0.8, yellow, 2);
    cv::resize(img, img, cv::Size(img.cols / 2, img.rows / 2), 0, 0, cv::INTER_AREA);

    CompressedImage msg;
    msg.header.stamp = this->now();
    msg.header.frame_id = "camera";
    msg.format = "jpeg";
    cv::imencode(".jpg", img, msg.data, {cv::IMWRITE_JPEG_QUALITY, 70});
    debug_pub_->publish(msg);
  }

  int rotate_ = 0;
  std::unique_ptr<Detector> detector_;
  std::unique_ptr<PresenceFilter> filter_;
  std::unique_ptr<Camera> camera_;
  rclcpp::Publisher<Presence>::SharedPtr presence_pub_;
  rclcpp::Publisher<Float32>::SharedPtr closeness_pub_;
  rclcpp::Publisher<CompressedImage>::SharedPtr debug_pub_;
  rclcpp::Subscription<Bool>::SharedPtr detect_sub_;
  rclcpp::TimerBase::SharedPtr timer_;
  bool detecting_ = true;  // until the brain says otherwise
  double last_stamp_ = -1;
  double last_debug_ = -1e9;
  int published_level_ = presence_level::NOBODY;  // the brain starts at NOBODY too
  double detection_sec_ = 0;
  int timed_ = 0;  // detections timed so far; -1 = done
};

}  // namespace fun_hardware

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<fun_hardware::CameraNode>());
  rclcpp::shutdown();
  return 0;
}
