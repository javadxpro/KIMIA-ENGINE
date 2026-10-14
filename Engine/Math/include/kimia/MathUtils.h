#pragma once

#include <kimia/Types.h>

#include <algorithm>
#include <cmath>

namespace kimia {

inline constexpr f64 kPi = 3.14159265358979323846;
inline constexpr f64 kHalfPi = kPi * 0.5;
inline constexpr f64 kTwoPi = kPi * 2.0;

inline constexpr f64 radians(f64 degrees) { return degrees * kPi / 180.0; }
inline constexpr f64 degrees(f64 radiansValue) { return radiansValue * 180.0 / kPi; }

inline constexpr f64 clamp(f64 value, f64 lo, f64 hi) {
  return value < lo ? lo : (value > hi ? hi : value);
}

inline constexpr f64 clamp01(f64 value) { return clamp(value, 0.0, 1.0); }

inline constexpr f64 lerp(f64 a, f64 b, f64 t) { return a + (b - a) * t; }

// A unit-range colour channel as the byte an 8-bit image stores (rounded,
// clamped — no gamma; the caller applies the transfer curve it wants).
inline u8 unitToByte(f64 value) { return static_cast<u8>(std::lround(clamp01(value) * 255.0)); }

inline constexpr bool approxEqual(f64 a, f64 b, f64 epsilon = 1e-9) {
  const f64 diff = a - b;
  return diff >= -epsilon && diff <= epsilon;
}

}  // namespace kimia
