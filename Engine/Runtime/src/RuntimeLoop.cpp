#include <kimia/RuntimeLoop.h>

#include <kimia/Profiler.h>

#include <cmath>
#include <limits>
#include <stdexcept>

namespace kimia {

RuntimeLoop::RuntimeLoop(const RuntimeLoopOptions& options)
    : fixedStep_(1.0 / options.simulationHz),
      maxFrameSeconds_(options.maxFrameSeconds),
      clock_(fixedStep_, options.maxStepsPerFrame) {
  if (!(options.simulationHz > 0.0) || !std::isfinite(options.simulationHz) ||
      options.maxStepsPerFrame == 0U || !(options.maxFrameSeconds > 0.0) ||
      !std::isfinite(options.maxFrameSeconds)) {
    throw std::invalid_argument("invalid runtime loop options");
  }
}

u32 RuntimeLoop::tick(f64 hostSeconds, const std::function<void(f64)>& update) {
  if (paused_ || update == nullptr || !(hostSeconds > 0.0) || !std::isfinite(hostSeconds)) return 0U;
  if (hostSeconds > maxFrameSeconds_) {
    hostSeconds = maxFrameSeconds_;
    ++stats_.clampedFrames;
  }
  // One profile sample per tick: the wall time this engine spends in fixed
  // simulation steps. Apps that never read Profiler::instance().samples()
  // simply let the bounded ring roll over (stage 56).
  ScopedProfile tickProfile("runtime.tick");
  const u32 steps = clock_.advance(hostSeconds, [this, &update](f64 step) {
    update(step);
    ++stats_.simulationSteps;
  });
  // Count whole simulation steps discarded at the per-frame cap. Time
  // removed by maxFrameSeconds is tracked separately as a clamped frame.
  if (clock_.discardedSeconds() > 0.0) {
    const f64 dropped = std::floor(clock_.discardedSeconds() / fixedStep_);
    const u64 remaining = std::numeric_limits<u64>::max() - stats_.droppedSteps;
    if (dropped >= static_cast<f64>(remaining)) stats_.droppedSteps = std::numeric_limits<u64>::max();
    else stats_.droppedSteps += static_cast<u64>(dropped);
  }
  return steps;
}

void RuntimeLoop::reset() {
  clock_.reset();
  stats_ = RuntimeLoopStats{};
}

}  // namespace kimia
