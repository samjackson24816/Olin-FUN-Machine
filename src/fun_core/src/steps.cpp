#include "fun_core/steps.hpp"

#include <utility>

namespace fun_core
{

void Steps::run(std::vector<Step> steps, std::function<void()> done)
{
  steps_ = std::move(steps);
  done_ = std::move(done);
  running_ = true;
  advance(++run_, 0);
}

void Steps::cancel()
{
  ++run_;
  running_ = false;
}

void Steps::advance(int run, size_t index)
{
  if (run != run_) {
    return;  // canceled or replaced
  }
  if (index >= steps_.size()) {
    running_ = false;
    if (done_) {
      auto done = done_;  // done may call run() and replace done_
      done();
    }
    return;
  }
  Step step = steps_[index];  // a step may call run() and replace steps_
  step(m_, [this, run, index] {advance(run, index + 1);});
}

Steps::Step play(const std::string & clip_id)
{
  return [clip_id](Machine & m, Steps::Next next) {m.play(clip_id, next);};
}

Steps::Step wait(double seconds)
{
  return [seconds](Machine & m, Steps::Next next) {m.after(seconds, next);};
}

Steps::Step call(std::function<void()> fn)
{
  return [fn](Machine &, Steps::Next next) {
           fn();
           next();
         };
}

}  // namespace fun_core
