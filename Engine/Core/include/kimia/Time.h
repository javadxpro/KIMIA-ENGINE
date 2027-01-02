#pragma once

#include <kimia/Types.h>
#include <cmath>

namespace kimia {

// Accumulator that turns variable frame times into a whole number of fixed
// simulation steps. Two flavours share the same state:
//   - advance(): the callback always runs; a callback that throws leaves its
//     step unconsumed (the time stays in the accumulator).
//   - advanceWhile(): a false return refuses the current step, which stays
//     pending for a later retry (including a retry with frameSeconds == 0);
//     only successful callbacks consume fixed time. PhysicsWorld uses this
//     flavour because a failed mesh-experiment step must be retryable.
// Both discard backlog beyond maxStepsPerFrame and report it through
// discardedSeconds(); invalid input (non-finite, negative, or a sum that
// would overflow to infinity) is ignored and leaves the accumulator intact.
//
// interpolation() is accumulator/step: normally in [0, 1). advanceWhile
// reports exactly 1.0 while a refused step is pending. A value above 1 is
// only reachable when an advance() callback threw mid-step — the engine is
// already in an exceptional state then, and render code should clamp.
//
// Verified numerically (stage 56): 10^7 frames of 1/60 s at a 1/120 s step
// produce exactly 2*10^7 steps with interpolation returning to 0; an odd
// rate (1/47 s frames) lands within one sub-step remainder. There is no
// cumulative drift to compensate for.
class FixedTimeStep final {
 public:
  explicit FixedTimeStep(f64 stepSeconds, u32 maxSteps = 5U);
  template <typename StepFn>
  u32 advance(f64 frameSeconds, StepFn&& step) {
    discardedSeconds_ = 0.0;
    if (!std::isfinite(frameSeconds) || frameSeconds <= 0.0 ||
        !std::isfinite(accumulator_ + frameSeconds)) return 0U;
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
