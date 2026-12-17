#include <kimia/SafeZone.h>

#include <algorithm>
#include <cmath>

namespace kimia {
f64 safeZoneRadius(const SafeZoneSpec& spec,f64 elapsed) {
  if (!spec.enabled || !validSafeZone(spec) || !std::isfinite(elapsed) || elapsed<0.0) return 0.0;
  const f64 progress=std::clamp((elapsed-spec.waitSeconds)/spec.shrinkSeconds,0.0,1.0);
  return spec.startRadius+(spec.endRadius-spec.startRadius)*progress;
}
f64 safeZoneOutsideSeconds(const SafeZoneSpec& spec,f64 distance,f64 from,f64 to) {
  if (!spec.enabled || !validSafeZone(spec) || !std::isfinite(distance) || distance<0.0 ||
      !std::isfinite(from) || !std::isfinite(to) || from<0.0 || to<=from) return 0.0;
  if (distance>spec.startRadius) return to-from;
  if (distance<=spec.endRadius) return 0.0;
  const f64 crossing=spec.waitSeconds+spec.shrinkSeconds*
      (spec.startRadius-distance)/(spec.startRadius-spec.endRadius);
  return std::max(0.0,to-std::max(from,crossing));
}
}  // namespace kimia
