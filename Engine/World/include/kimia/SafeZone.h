#pragma once

#include <kimia/GameProfile.h>

namespace kimia {
// Fixed-centre circle, independent of a renderer or a particular game. Time is
// measured from the start of the round. Invalid inputs return zero.
f64 safeZoneRadius(const SafeZoneSpec& spec, f64 elapsed);
// Outside duration during [from,to], assuming horizontal distance is fixed
// during this interval. A point exactly on the boundary is safe.
f64 safeZoneOutsideSeconds(const SafeZoneSpec& spec, f64 distance, f64 from, f64 to);
}  // namespace kimia
