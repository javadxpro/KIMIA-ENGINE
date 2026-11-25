#pragma once

#include <kimia/Vec.h>
#include <algorithm>
#include <cmath>

namespace kimia::worldinternal {

// The ball travels from start to end at constant speed over `seconds`, while
// the rival continues at its current horizontal velocity. The true ball and
// player can accelerate, bounce or change course, so this is a short-horizon
// warning, not a prediction of actual interception.
inline f64 movingPassGap(const Vec3& start, const Vec3& end, const Vec3& rival,
                         const Vec3& rivalVelocity, f64 seconds) {
  const f64 dx = end.x - start.x - rivalVelocity.x * seconds;
  const f64 dz = end.z - start.z - rivalVelocity.z * seconds;
  const f64 ox = start.x - rival.x;
  const f64 oz = start.z - rival.z;
  const f64 denominator = dx * dx + dz * dz;
  const f64 t = denominator > 1e-12 ? std::clamp(-(ox * dx + oz * dz) / denominator, 0.0, 1.0) : 0.0;
  return std::hypot(ox + t * dx, oz + t * dz);
}

}  // namespace kimia::worldinternal
