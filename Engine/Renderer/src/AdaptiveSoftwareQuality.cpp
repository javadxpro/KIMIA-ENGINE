#include <kimia/AdaptiveSoftwareQuality.h>

#include <cmath>
#include <limits>

namespace kimia {
namespace {
bool eligibleForSsaa(i32 width, i32 height, usize budget) {
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;
  const usize w = static_cast<usize>(width), h = static_cast<usize>(height);
  constexpr usize bytesPerPixel = 4U * (3U + sizeof(f64)) + 3U;
  const usize max = std::numeric_limits<usize>::max();
  return w <= max / h && w * h <= max / bytesPerPixel && w * h * bytesPerPixel <= budget;
}
}

AdaptiveSoftwareQuality::AdaptiveSoftwareQuality(f64 targetFrameMilliseconds)
    : targetMilliseconds_(targetFrameMilliseconds) {}

void AdaptiveSoftwareQuality::reset() {
  width_ = 0;
  height_ = 0;
  budget_ = 0U;
  initialized_ = false;
  eligible_ = false;
  mode_ = SoftwareAAMode::Native;
  fastFrames_ = slowFrames_ = cooldown_ = stableFrames_ = 0U;
  nextCooldown_ = 120U;
}

SoftwareAAMode AdaptiveSoftwareQuality::requestForFrame(i32 width, i32 height, usize pixelBufferBudget) {
  if (!initialized_ || width_ != width || height_ != height || budget_ != pixelBufferBudget) {
    reset();
    initialized_ = true;
    width_ = width;
    height_ = height;
    budget_ = pixelBufferBudget;
  }
  eligible_ = std::isfinite(targetMilliseconds_) && targetMilliseconds_ > 0.0 && targetMilliseconds_ <= 1000.0 &&
              eligibleForSsaa(width, height, pixelBufferBudget);
  if (!eligible_) {
    mode_ = SoftwareAAMode::Native;
    fastFrames_ = slowFrames_ = cooldown_ = stableFrames_ = 0U;
    nextCooldown_ = 120U;
  }
  return mode_;
}

void AdaptiveSoftwareQuality::observe(f64 renderMilliseconds, bool rendered, const SoftwareQualityStatus& status) {
  if (!initialized_ || !eligible_) return;
  if (!std::isfinite(renderMilliseconds) || renderMilliseconds < 0.0 || !rendered || status.usedFallback ||
      status.requested != mode_ || status.active != mode_) {
    mode_ = SoftwareAAMode::Native;
    fastFrames_ = slowFrames_ = stableFrames_ = 0U;
    cooldown_ = nextCooldown_;
    if (nextCooldown_ < 1920U) nextCooldown_ *= 2U;
    return;
  }
  if (mode_ == SoftwareAAMode::Native) {
    slowFrames_ = 0U;
    if (cooldown_ > 0U) {
      --cooldown_;
      fastFrames_ = 0U;
    } else if (renderMilliseconds < targetMilliseconds_ * 0.125) {
      if (++fastFrames_ >= 120U) {
        mode_ = SoftwareAAMode::Supersample2x;
        fastFrames_ = 0U;
      }
    } else {
      fastFrames_ = 0U;
    }
  } else {
    fastFrames_ = 0U;
    if (renderMilliseconds > targetMilliseconds_ * 0.8) {
      stableFrames_ = 0U;
      if (++slowFrames_ >= 3U || renderMilliseconds > targetMilliseconds_ * 2.0) {
        mode_ = SoftwareAAMode::Native;
        slowFrames_ = 0U;
        cooldown_ = nextCooldown_;
        if (nextCooldown_ < 1920U) nextCooldown_ *= 2U;
      }
    } else {
      slowFrames_ = 0U;
      if (stableFrames_ < 600U) ++stableFrames_;
      if (stableFrames_ == 600U) nextCooldown_ = 120U;
    }
  }
}

}  // namespace kimia
