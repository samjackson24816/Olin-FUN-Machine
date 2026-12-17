#include "fun_core/scenes/reconciliation_scene.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

#include "fun_core/matrix_art.hpp"
#include "fun_core/number_words.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * START_SOUND = "rc_start_sound";  // robotic "start"
const char * INTRO = "rc_intro";  // "Ah, you're right. Let's start over. What's your favorite number?"
const char * IDLE = "rc_idle";  // silent idle acting, loops
const char * OPENER = "rc_opener";  // "No way! My favorite number is also..."
const char * STILL_TYPING = "rc_still_typing";  // "Are you still typing? No, no, it's fine. Start over."
const char * HINT = "rc_hint_keypad";  // "Keypad."
const char * HINT_TYPE_IT = "rc_hint_type_it";  // "Keypad. Type it in the keypad."
const char * HINT_LOUD = "rc_hint_loud";  // a loud "Keypad."
const char * NOT_SUBTLE = "rc_not_subtle";  // "That one wasn't subtle. Yeah, sorry about that."
const char * SAD_MUSIC = "rc_sad_music";  // loops while the start button blinks
const char * MUSIC = "rc_music";  // loops from "What's your favorite number?" on, under his lines
const std::string WORD_PREFIX = "rc_";  // a number word's clip: rc_ + the word from read_number()

// The hint cycle: each step is one or more lines played back to back.
const std::vector<std::vector<const char *>> HINT_CYCLE = {
  {HINT},
  {HINT_TYPE_IT},
  {HINT},
  {HINT_LOUD, NOT_SUBTLE},
  {HINT},
};

bool is_key(char c)
{
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

std::string joined(const std::vector<std::string> & words)
{
  std::string text;
  for (const auto & word : words) {
    text += (text.empty() ? "" : " ") + word;
  }
  return text;
}
}  // namespace

ReconciliationScene::ReconciliationScene(Machine & machine, const ReconciliationConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
  cfg_.max_chars = std::max(1, cfg_.max_chars);
}

void ReconciliationScene::enter()
{
  // The sad idle animation from Sliders keeps playing until the start button is pressed, and
  // so do its "STATUS" on the matrix and the strip colour that goes with it.
  m_.keep_matrix();
  m_.keep_strip();
  state_ = State::WAIT_START;
  blink(true);
  m_.music(SAD_MUSIC);
}

void ReconciliationScene::blink(bool on)
{
  m_.lamp(lamp::START, on ? cfg_.lamp_level : 0);
  if (cfg_.lamp_period_ms <= 0) {
    return;  // steady
  }
  // Blinked from here (steady LAMP on, LAMP off), not with LAMPPULSE, which breathes smoothly.
  blink_timer_ = m_.after(cfg_.lamp_period_ms / 2000.0, [this, on] {blink(!on);});
}

void ReconciliationScene::on_button(int id, bool pressed)
{
  if (id != btn::START || !pressed || state_ != State::WAIT_START) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "Reconciliation: start button pressed");
  m_.cancel(blink_timer_);
  m_.music_stop(cfg_.sad_music_stop_sec);  // the start sound cuts it off
  m_.lamp(lamp::START, 0);
  waiting_shown_ = false;  // the matrix still has the last scene's text
  m_.strip(0, 255, 0);  // green as soon as the start button is pressed
  state_ = State::INTRO;
  entry_.clear();  // the matrix keeps "STATUS :(" until the intro line starts (or a key)
  steps_.run({
      play(START_SOUND),
      call([this] {
        if (entry_.empty()) {
          m_.matrix_off();  // "STATUS :(" goes away (keys typed already stay up)
        }
        chase();  // he asks for the number: the white chase until he answers
      }),
      play(INTRO),
    }, [this] {intro_done();});
}

void ReconciliationScene::intro_done()
{
  idle();
  m_.music(MUSIC);  // he has asked for the number; ducks under his lines from here on
  if (entry_.empty()) {
    wait_for_number();
    return;
  }
  // Keys were typed during the intro: the timers start now that it is over.
  if (static_cast<int>(entry_.size()) >= cfg_.max_chars) {
    answer();
    return;
  }
  state_ = State::ENTERING;
  restart_timers();
}

void ReconciliationScene::wait_for_number()
{
  state_ = State::WAITING;
  entry_.clear();
  show_entry();
  m_.cancel(hint_timer_);
  hint_timer_ = m_.after(cfg_.hint_after_sec, [this] {play_hint();});
}

void ReconciliationScene::on_key(char key, bool pressed)
{
  key = static_cast<char>(std::tolower(static_cast<unsigned char>(key)));
  if (!pressed || !is_key(key)) {
    return;
  }
  switch (state_) {
    case State::INTRO:
    case State::STILL_TYPING:
      add_key(key);  // kept; the timers start again when the line ends
      break;
    case State::WAITING:
      m_.cancel(hint_timer_);  // any key cancels a pending hint
      state_ = State::ENTERING;
      add_key(key);
      if (state_ == State::ENTERING) {
        restart_timers();  // the still-typing timer starts at the first key
      }
      break;
    case State::ENTERING:
      add_key(key);
      if (state_ == State::ENTERING) {
        m_.cancel(answer_timer_);
        answer_timer_ = m_.after(cfg_.answer_after_sec, [this] {answer();});
      }
      break;
    default:
      break;  // waiting for the start button, or he is talking: ignored
  }
}

void ReconciliationScene::add_key(char key)
{
  if (static_cast<int>(entry_.size()) >= cfg_.max_chars) {
    return;
  }
  entry_ += key;
  show_entry();
  if (static_cast<int>(entry_.size()) >= cfg_.max_chars && state_ == State::ENTERING) {
    answer();  // the key that fills the entry is answered at once
  }
}

void ReconciliationScene::restart_timers()
{
  cancel_timers();
  answer_timer_ = m_.after(cfg_.answer_after_sec, [this] {answer();});
  still_typing_timer_ = m_.after(cfg_.still_typing_after_sec, [this] {still_typing();});
}

void ReconciliationScene::cancel_timers()
{
  m_.cancel(hint_timer_);
  m_.cancel(answer_timer_);
  m_.cancel(still_typing_timer_);
}

void ReconciliationScene::play_hint()
{
  state_ = State::HINT;
  std::vector<Steps::Step> lines;
  for (const char * clip : HINT_CYCLE[hint_step_]) {
    lines.push_back(play(clip));
  }
  hint_step_ = (hint_step_ + 1) % static_cast<int>(HINT_CYCLE.size());
  steps_.run(lines, [this] {
      idle();
      wait_for_number();
    });
}

void ReconciliationScene::still_typing()
{
  RCLCPP_INFO(
    m_.logger(), "Reconciliation: still typing after %.0f s", cfg_.still_typing_after_sec);
  cancel_timers();
  state_ = State::STILL_TYPING;
  m_.play(STILL_TYPING, [this] {
      // The entry is kept. Full now: answer. Otherwise both timers start again.
      idle();
      if (static_cast<int>(entry_.size()) >= cfg_.max_chars) {
        answer();
        return;
      }
      state_ = State::ENTERING;
      restart_timers();
    });
}

void ReconciliationScene::answer()
{
  cancel_timers();
  state_ = State::ANSWERING;
  m_.strip(0, 255, 0);  // the chase stops: back to the green from the start button
  const NumberReading reading = read_number(entry_);
  RCLCPP_INFO(
    m_.logger(), "Reconciliation: \"%s\" is read as: %s%s", entry_.c_str(),
    reading.opener ? "(opener) " : "", joined(reading.words).c_str());

  std::vector<Steps::Step> lines;
  if (reading.opener) {
    lines.push_back(play(OPENER));
  }
  for (const auto & word : reading.words) {
    lines.push_back(play(WORD_PREFIX + word));  // back to back, no idle in between
  }
  lines.push_back(call([this] {idle();}));
  lines.push_back(wait(cfg_.after_answer_sec));
  steps_.run(lines, [this] {answered();});
}

void ReconciliationScene::answered()
{
  if (m_.has_scene(cfg_.next_scene)) {
    state_ = State::DONE;
    m_.go_to(cfg_.next_scene);
    return;
  }
  RCLCPP_WARN(
    m_.logger(), "Scene \"%s\" is not written yet: waiting for another number.",
    cfg_.next_scene.c_str());
  chase();
  wait_for_number();
}

void ReconciliationScene::show_entry()
{
  if (entry_.empty()) {
    if (state_ == State::INTRO) {
      return;  // the waiting animation only once the idle clip is on screen
    }
    if (!waiting_shown_) {  // already looping (e.g. after a hint): don't restart it
      m_.matrix_pixels(keypad_waiting());  // a snake around a keypad, and a "?"
      waiting_shown_ = true;
    }
    return;
  }
  waiting_shown_ = false;
  std::string text = entry_;
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
      return static_cast<char>(std::toupper(c));
    });
  m_.matrix_text_typing(text);
}

void ReconciliationScene::idle()
{
  m_.play(IDLE, nullptr, true);
}

void ReconciliationScene::chase()
{
  m_.strip(255, 255, 255, StripMode::CHASE, cfg_.chase_step_ms);
}

}  // namespace fun_core
