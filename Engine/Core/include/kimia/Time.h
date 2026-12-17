#pragma once

#include <kimia/Types.h>
#include <cmath>

namespace kimia {

class FixedTimeStep final {
 public:
  explicit FixedTimeStep(f64 stepSeconds, u32 maxSteps = 5U);
  template <typename StepFn>
  u32 advance(f64 frameSeconds, StepFn&& step) {
    discardedSeconds_ = 0.0;
    if (!std::isfinite(frameSeconds) || frameSeconds <= 0.0) return 0U;
    accumulator_ += frameSeconds;
    u32 count = 0U;
    while (accumulator_ >= stepSeconds_ && count < maxSteps_) {
      step(stepSeconds_);
      accumulator_ -= stepSeconds_;
      ++count;
    }
    if (count == maxSteps_ && accumulator_ >= stepSeconds_) {
      discardedSeconds_ = accumulator_;
      accumulator_ = 0.0;
    }
    return count;
  }
  // Like advance, but a false callback refuses the current step. It remains
  // pending for retry and is not counted; callers may retry with frameSeconds
  // zero. Successful callbacks alone consume fixed time. On recovery the usual
  // max-step cap can still discard backlog, reported by discardedSeconds().
  template <typename StepFn>
  u32 advanceWhile(f64 frameSeconds, StepFn&& step) {
    discardedSeconds_ = 0.0;
    if (!std::isfinite(frameSeconds) || frameSeconds < 0.0 ||
        !std::isfinite(accumulator_ + frameSeconds)) return 0U;
    accumulator_ += frameSeconds;
    u32 count = 0U;
    while (accumulator_ >= stepSeconds_ && count < maxSteps_) {
      if (!step(stepSeconds_)) return count;
      accumulator_ -= stepSeconds_;
      ++count;
    }
    if (count == maxSteps_ && accumulator_ >= stepSeconds_) {
      discardedSeconds_ = accumulator_;
      accumulator_ = 0.0;
    }
    return count;
  }
  f64 interpolation() const;
  f64 discardedSeconds() const { return discardedSeconds_; }
  void reset() { accumulator_ = 0.0; discardedSeconds_ = 0.0; }

 private:
  f64 stepSeconds_;
  f64 accumulator_ = 0.0;
  f64 discardedSeconds_ = 0.0;
  u32 maxSteps_;
};

}  // namespace kimia
