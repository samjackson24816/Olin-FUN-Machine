#include "fun_core/scenes/armed_button_scene.hpp"

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * READ_MANUAL = "ab_read_manual";    // "hmmm 'To reset the something something green button...'"
const char * OH_THERE = "ab_oh_there";          // looks around: "There! Oh ok I see what's going on here"
const char * BLUE_HINT = "ab_blue_hint";        // "The blue button you have should move the hand"
const char * IDLE = "ab_idle";                  // loops while waiting for a press
const char * HERE_WE_GO = "ab_here_we_go";      // "ah here we go"            (press 1, while moving)
const char * WHAT_HAPPENED = "ab_what_happened";  // "What happened? ... again"  (press 1, after)
const char * AGAIN = "ab_back_on_track";        // "Back on track smooth- AGAIN?" (press 2, while moving)
const char * YOU_KNOW = "ab_you_know";          // "you know what to do"       (press 2, after)
const char * MOVING_LESS = "ab_moving_less";    // "...moving less now... mash that button" (press 3, after)
const char * VICTORY = "sfx_victory";           // victory jingle
const char * REREAD = "ab_reread_manual";       // "...press the green button inside... tsk tsk"
const char * BUTTON_SFX = "ab_button_sfx";      // button noise, on every blue press (sound effect)

constexpr int BLUE_R = 0;
constexpr int BLUE_G = 0;
constexpr int BLUE_B = 255;

// The strip LEDs at the top corner by the green button (found on the real machine: LED 0 is at
// the bottom of the button side), lit green as he says "Oh, there it is!" so people look there.
constexpr int GREEN_FIRST_LED = 36;
constexpr int GREEN_LAST_LED = 46;
// When he says "Oh!" in ab_oh_there (oh_there_LEFT.mp4, the only take: silent until 2.7 s, then
// "Oh, there it is!"). Change this if that clip changes.
constexpr double OH_THERE_SPOTTED_SEC = 2.9;
}  // namespace

ArmedButtonScene::ArmedButtonScene(Machine & machine, const ArmedButtonConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void ArmedButtonScene::enter()
{
  m_.keep_music();  // the general music from Startup plays on, through The Punch
  // The strip stays off (Machine turns it off, as enter() doesn't set it) until he spots the
  // green button: then only the LEDs by it light green, as he says "Oh, there it is!". The first
  // blue press turns the whole strip blue.
  auto light_corner = [this] {m_.strip_range(GREEN_FIRST_LED, GREEN_LAST_LED, 0, 255, 0);};
  steps_.run({
    play(READ_MANUAL),
    call([this, light_corner] {m_.after(OH_THERE_SPOTTED_SEC, light_corner);}),
    play(OH_THERE),
    play(BLUE_HINT),
  }, [this] {wait_for_press();});
}

void ArmedButtonScene::exit()
{
  m_.button_led(btn::BLUE, 0, 0, 0);
}

void ArmedButtonScene::wait_for_press()
{
  state_ = presses_ < 3 ? State::WAIT_PRESS : State::MASHING;
  led_on_ = true;
  m_.button_led(btn::BLUE, BLUE_R, BLUE_G, BLUE_B);
  m_.play(IDLE, nullptr, true);
}

void ArmedButtonScene::on_button(int id, bool pressed)
{
  if (id == btn::GREEN) {
    // Mashing can bump the green button before the time is up: that ends it too.
    if (pressed && (state_ == State::MASHING || state_ == State::FINISHING)) {
      m_.strip(0, 255, 0);  // green, like the button
      green_reached();
    }
    return;
  }
  if (id != btn::BLUE) {
    return;
  }
  if (pressed && state_ != State::DONE) {
    // Every press until the green button, on top of the line; cuts off the last one.
    m_.sound_effect(BUTTON_SFX);
    m_.strip(BLUE_R, BLUE_G, BLUE_B);  // blue, like the button
  }
  if (state_ == State::MASHING) {
    mash(pressed);
  } else if (state_ == State::WAIT_PRESS && pressed && led_on_) {
    start_run();
  }
}

void ArmedButtonScene::start_run()
{
  presses_++;
  RCLCPP_INFO(m_.logger(), "Armed Button: blue press %d", presses_);
  state_ = State::MOVING;
  led_on_ = false;
  m_.button_led(btn::BLUE, 0, 0, 0);

  if (presses_ == 1) {
    // "Ah here we go": the Teensy stops the hand run1_ms in, just before the line ends.
    m_.actuator(actuator::HAND, cfg_.hand_speed, cfg_.run1_ms);
    m_.play(HERE_WE_GO, [this] {after_run();});
  } else if (presses_ == 2) {
    // "Back on track, smooth- AGAIN!": the Teensy stops the hand right as he says "AGAIN!"
    // (run2_ms into the clip), then the rest of the line plays out.
    m_.actuator(actuator::HAND, cfg_.hand_speed, cfg_.run2_ms);
    m_.play(AGAIN, [this] {after_run();});
  } else {
    // Press 3: no line, the idle animation keeps looping. The Teensy stops the hand by itself.
    m_.actuator(actuator::HAND, cfg_.hand_speed, cfg_.run3_ms);
    m_.after(cfg_.run3_ms / 1000.0, [this] {after_run();});
  }
}

void ArmedButtonScene::after_run()
{
  const char * line = presses_ == 1 ? WHAT_HAPPENED : presses_ == 2 ? YOU_KNOW : MOVING_LESS;
  m_.play(line, [this] {wait_for_press();});  // after press 3, wait_for_press() starts the mashing
}

void ArmedButtonScene::mash(bool pressed)
{
  // The LED is off only while the button is held down.
  m_.button_led(btn::BLUE, pressed ? 0 : BLUE_R, pressed ? 0 : BLUE_G, pressed ? 0 : BLUE_B);
  if (!pressed) {
    return;
  }
  if (presses_ == 3) {
    // The first mash press starts the clock. It runs out whether they keep mashing or not.
    presses_++;
    RCLCPP_INFO(m_.logger(), "Armed Button: mashing");
    chaos_timer_ = m_.after(cfg_.chaos_after_sec, [this] {chaos_ = true;});
    mash_timer_ = m_.after(cfg_.finish_after_sec, [this] {finish();});
  }
  const MashBurst burst = mash_burst(
    cfg_.mash_min_ms, cfg_.mash_max_ms, chaos_, cfg_.backward_chance, m_.rng());
  m_.actuator(actuator::HAND, burst.backward ? -cfg_.hand_speed : cfg_.hand_speed, burst.ms);
}

void ArmedButtonScene::finish()
{
  RCLCPP_INFO(m_.logger(), "Armed Button: mashing over, moving to the green button");
  state_ = State::FINISHING;
  led_on_ = false;
  m_.button_led(btn::BLUE, 0, 0, 0);
  if (m_.button(btn::GREEN).value_or(false)) {
    green_reached();  // already pressed
    return;
  }
  m_.actuator(actuator::HAND, cfg_.hand_speed, cfg_.finish_max_ms);
  if (cfg_.green_timeout_sec > 0.0) {
    finish_timer_ = m_.after(cfg_.green_timeout_sec, [this] {
          RCLCPP_WARN(m_.logger(), "Armed Button: the hand never pressed the green button, going on");
          green_reached();
        });
  }
}

void ArmedButtonScene::green_reached()
{
  if (state_ == State::MASHING) {
    RCLCPP_INFO(m_.logger(), "Armed Button: the hand hit the green button while mashing");
  }
  state_ = State::DONE;
  led_on_ = false;
  m_.button_led(btn::BLUE, 0, 0, 0);
  m_.cancel(chaos_timer_);
  m_.cancel(mash_timer_);
  m_.cancel(finish_timer_);
  RCLCPP_INFO(m_.logger(), "Armed Button: green button pressed, the hand goes back in");
  // Back in straight away. The next scene waits for this run too: a scene change stops it.
  m_.actuator(actuator::HAND, -cfg_.retract_speed, cfg_.retract_ms);
  end_parts_left_ = 2;
  m_.after(cfg_.retract_ms / 1000.0, [this] {end_part_done();});
  for (int i = 0; i < cfg_.marble_pulses; i++) {
    m_.after(i * cfg_.marble_gap_sec, [this] {m_.solenoid(cfg_.marble_pulse_ms);});
  }
  steps_.run({play(VICTORY), play(REREAD)}, [this] {end_part_done();});
}

void ArmedButtonScene::end_part_done()
{
  if (--end_parts_left_ == 0) {
    m_.go_to(cfg_.next_scene);
  }
}

}  // namespace fun_core
