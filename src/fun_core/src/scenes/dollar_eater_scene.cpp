#include "fun_core/scenes/dollar_eater_scene.hpp"

#include <random>
#include <vector>

#include "fun_core/scene_logic.hpp"
#include "rclcpp/logging.hpp"

namespace fun_core
{

namespace
{
// Clip IDs (several takes of one ID live in config/clips.yaml)
const char * ASK = "de_ask";                    // "Hey do you have a dollar?"
const char * NO_WEAK = "de_no_weak";            // "No? WEAK"
const char * YES_SAVED = "de_yes_saved";        // "Oh, we're saved."
const char * PUT_IN_SLOT = "de_put_in_slot";    // "ok can you put one crisp US dollar into the money slot"
const char * BILL_IDLE = "de_idle";             // looping animation while waiting for the bill
// machine processing noises (loops). No sound file yet: see eat_bill.
// const char * PROCESSING = "sfx_processing";
const char * REJECTED = "sfx_rejected";         // rejected noise
const char * SHAME = "de_shame";                // "huh shame"
// While the answer is pending. ("i feel like you're a little obligated" has no footage yet.)
const std::vector<const char *> ANSWER_NUDGES = {
  "de_nudge_broke_lever",  // "I mean you were the one who broke my lever"
};
// While the bill is pending.
const std::vector<const char *> BILL_NUDGES = {
  "de_nudge_fives_tens",   // "I also take fives... tens... hundreds"
};
}  // namespace

DollarEaterScene::DollarEaterScene(Machine & machine, const DollarEaterConfig & config)
: Scene(machine), cfg_(config), steps_(machine)
{
}

void DollarEaterScene::enter()
{
  m_.keep_music();  // the general music from Startup plays on, through The Punch
  m_.keep_strip();  // the machine's lights stay on from the Startup
  steps_.run({play(ASK)}, [this] {ask_done();});
}

void DollarEaterScene::exit()
{
  m_.button_led(btn::YES, 0, 0, 0);
  m_.button_led(btn::NO, 0, 0, 0);
}

void DollarEaterScene::ask_done()
{
  state_ = State::WAIT_ANSWER;
  m_.button_led(btn::YES, 0, 255, 0);
  m_.button_led(btn::NO, 255, 0, 0);
  start_bill_idle();  // the animation fills the silence while the answer is pending
}

void DollarEaterScene::on_button(int id, bool pressed)
{
  if (!pressed) {
    return;
  }
  if (state_ == State::ASKING || state_ == State::WAIT_ANSWER) {
    if (id == btn::NO) {
      answer_no();
    } else if (id == btn::YES) {
      answer_yes();
    }
  } else if (state_ == State::WAIT_BILL && bill_ready_ && id == btn::DOLLAR_SWITCH) {
    eat_bill();
  }
}

void DollarEaterScene::answer_no()
{
  RCLCPP_INFO(m_.logger(), "Dollar Eater: no dollar");
  m_.strip(255, 0, 0);  // red, like the No button
  state_ = State::DONE;
  steps_.cancel();  // the question may still be playing
  m_.cancel(nudge_timer_);
  m_.button_led(btn::YES, 0, 0, 0);
  m_.button_led(btn::NO, 0, 0, 0);
  m_.play(NO_WEAK, [this] {next();});  // interrupts an idle line
}

void DollarEaterScene::answer_yes()
{
  RCLCPP_INFO(m_.logger(), "Dollar Eater: yes, a dollar");
  m_.strip(0, 255, 0);  // green, like the Yes button
  state_ = State::WAIT_BILL;  // the dollar switch only counts once the slot line is over
  m_.cancel(nudge_timer_);
  m_.button_led(btn::YES, 0, 0, 0);
  m_.button_led(btn::NO, 0, 0, 0);
  steps_.run({
    play(YES_SAVED),
    wait(cfg_.line_gap_sec),
    play(PUT_IN_SLOT),
  }, [this] {start_bill_idle();});
  // Playing YES_SAVED replaces the idle line that was interrupted by the button.
}

void DollarEaterScene::start_bill_idle()
{
  if (state_ != State::WAIT_ANSWER && state_ != State::WAIT_BILL) {
    return;
  }
  if (state_ == State::WAIT_BILL && !bill_ready_) {
    // The slot line just ended. From here on the dollar switch counts, and a bill that is
    // already in the slot counts too.
    bill_ready_ = true;
    if (cfg_.bill_timeout_sec > 0.0) {
      bill_timer_ = m_.after(cfg_.bill_timeout_sec, [this] {no_bill();});
    }
    if (m_.button(btn::DOLLAR_SWITCH).value_or(false)) {
      eat_bill();
      return;
    }
  }
  m_.play(BILL_IDLE, nullptr, true);
  schedule_nudge();
}

void DollarEaterScene::schedule_nudge()
{
  m_.cancel(nudge_timer_);
  std::uniform_real_distribution<double> pause(cfg_.nudge_min_sec, cfg_.nudge_max_sec);
  nudge_timer_ = m_.after(pause(m_.rng()), [this] {play_nudge();});
}

void DollarEaterScene::play_nudge()
{
  // A random idle line, never the same one twice in a row.
  const bool bill = state_ == State::WAIT_BILL;
  const auto & lines = bill ? BILL_NUDGES : ANSWER_NUDGES;
  last_nudge_ = pick_other(lines.size(), last_nudge_, m_.rng());
  m_.play(lines[last_nudge_], [this] {start_bill_idle();});  // then the animation comes back
}

void DollarEaterScene::eat_bill()
{
  RCLCPP_INFO(m_.logger(), "Dollar Eater: a bill is going in");
  state_ = State::EATING;
  steps_.cancel();
  m_.cancel(nudge_timer_);
  m_.cancel(bill_timer_);
  m_.motor(motor::DOLLAR, cfg_.motor_speed, cfg_.motor_ms);
  // No sound file yet: re-enable when sfx_processing is in config/clips.yaml (and drop the
  // stop_clip, which only stands in for it: it stops the idle animation or a nudge line).
  // m_.play(PROCESSING, nullptr, true);
  m_.stop_clip();
  m_.strip(cfg_.load_r, cfg_.load_g, cfg_.load_b, StripMode::CHASE);  // loading animation
  m_.after(cfg_.eat_sec, [this] {reject();});
}

void DollarEaterScene::no_bill()
{
  if (state_ != State::WAIT_BILL) {
    return;
  }
  RCLCPP_INFO(m_.logger(), "Dollar Eater: no bill came, moving on");
  m_.cancel(nudge_timer_);
  finish();
}

void DollarEaterScene::reject()
{
  m_.play(REJECTED);  // replaces the processing noises
  m_.strip(255, 0, 0);
  m_.matrix_text("REJECTED", 255, 0, 0);
  rejected_shown_ = true;
  m_.after(cfg_.reject_sec, [this] {finish();});
}

void DollarEaterScene::finish()
{
  state_ = State::DONE;
  m_.strip(cfg_.lights_r, cfg_.lights_g, cfg_.lights_b);
  m_.play(SHAME, [this] {next();});
  if (rejected_shown_ && cfg_.reject_hold_sec > 0.0) {
    hold_timer_ = m_.after(cfg_.reject_hold_sec, [this] {show_countdown();});  // "REJECTED" stays a bit
  } else {
    show_countdown();
  }
}

void DollarEaterScene::show_countdown()
{
  m_.cancel(hold_timer_);
  if (rejected_shown_ || state_ == State::DONE) {
    rejected_shown_ = false;
    if (m_.countdown_running()) {
      m_.countdown_show();
    } else {
      m_.matrix_off();  // no countdown (e.g. the show started at this scene): just clear "REJECTED"
    }
  }
}

void DollarEaterScene::next()
{
  if (rejected_shown_) {
    show_countdown();  // "huh shame" ended before the hold did: timers end with the scene
  }
  m_.go_to(cfg_.next_scene);  // an unknown scene stops the show (Machine logs it)
}

}  // namespace fun_core
