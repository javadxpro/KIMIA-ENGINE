#pragma once

#include <kimia/SoftwareQuality.h>

namespace kimia {

// Opt-in adaptive policy for CPU software capture ONLY, not a device/GPU
// capability detector. Starts at Native; uses actual raster/resolve duration
// against the caller's frame budget. It cannot observe JPEG, other passes,
// thermal state, battery, GPU utilization or real frame presentation.
// It may probe SSAA after 120 very fast native captures, returns to Native
// after 3 slow SSAA captures, one capture over twice the budget, or any
// failure/fallback. Retry cooldown begins at 120 captures, doubles after
// repeated failures up to 1920, and resets after 600 stable SSAA captures.
// Dimension/budget changes reset history. Not thread-safe.
//
// Caller must invoke requestForFrame once before render and observe once for
// the same frame. Invalid budget, timing or inconsistent status fails safe to
// Native. SSAA is requested only if its known dimension and pixel-buffer
// budget constraints fit. The actual renderer still validates and may fail or
// fall back. Adaptive policy is never enabled implicitly.
class AdaptiveSoftwareQuality final {
 public:
  explicit AdaptiveSoftwareQuality(f64 targetFrameMilliseconds);
  void reset();
  SoftwareAAMode requestForFrame(i32 width, i32 height, usize pixelBufferBudget);
  void observe(f64 renderMilliseconds, bool rendered, const SoftwareQualityStatus& status);

 private:
  f64 targetMilliseconds_;
  i32 width_ = 0;
  i32 height_ = 0;
  usize budget_ = 0U;
  bool initialized_ = false;
  bool eligible_ = false;
  SoftwareAAMode mode_ = SoftwareAAMode::Native;
  unsigned int fastFrames_ = 0U;
  unsigned int slowFrames_ = 0U;
  unsigned int cooldown_ = 0U;
  unsigned int nextCooldown_ = 120U;
  unsigned int stableFrames_ = 0U;
};

}  // namespace kimia
