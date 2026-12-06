#pragma once
// STEPS: this is kind of like the FRC action system
//
//   steps_.run({
//     play("armed_book_read"),                               // waits until the clip ends
//     wait(0.5),
//     call([this] {m_.button_led(btn::BLUE, 0, 0, 255);}),  // runs straight away
//     play("armed_blue_hint"),
//   }, [this] {waiting_for_blue_ = true;});                  // optional: when all are done
//
// run() replaces a sequence in progress; cancel() stops it. Neither stops the clip that is
// playing. If something else replaces a clip the sequence is waiting for, the sequence stops
// there (cancel() it if you start another clip on purpose).

#include <functional>
#include <string>
#include <vector>

#include "fun_core/machine.hpp"

namespace fun_core
{

class Steps
{
public:
  using Next = std::function<void()>;
  using Step = std::function<void(Machine &, Next)>;

  explicit Steps(Machine & machine)
  : m_(machine) {}

  void run(std::vector<Step> steps, std::function<void()> done = nullptr);
  void cancel();
  bool running() const {return running_;}

private:
  void advance(int run, size_t index);

  Machine & m_;
  std::vector<Step> steps_;
  std::function<void()> done_;
  int run_ = 0;
  bool running_ = false;
};

Steps::Step play(const std::string & clip_id);   // play a clip and wait for it to end
Steps::Step wait(double seconds);
Steps::Step call(std::function<void()> fn);      // do something and go on at once

}  // namespace fun_core
