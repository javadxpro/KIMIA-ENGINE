#pragma once

#include <kimia/MathUtils.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>
#include <kimia/WorldTuning.h>

#include <cmath>
#include <string>

namespace kimia {

// --- One sun, one weather (stage 24, unified) ---
//
// The hour and the rain in a world's profile decide how bright that world is.
// That statement has to be true in ONE place, or the game and the offline
// renderer start telling different stories about the same world: the HUD says
// "NIGHT" while the renderer still has the sun up, a downpour dims the pitch
// by 40% on screen and 35% in a still, and a night still is lit slightly
// differently from the night the player just walked through.
//
// So the model lives here once: the sun's arc, when that arc counts as night,
// how much rain dims it, how bright the floodlights keep a night pitch, and
// the clock text the HUD prints. WorldEditor answers its own questions
// (night/sunHeight/daylight/skyHudText) from these functions, and the ray
// tracer lights its renders with the same ones. A future feature — a moving
// sun, a season, a second weather — changes this header and both consumers
// move together.
//
// The arc is a plain cosine: the sun is at its highest at 12:00 and at its
// lowest at 00:00, crossing the horizon at sunrise and sunset. Those two
// crossings are the SAME hours the gameplay night is defined by
// (kWorldSunrise/kWorldSunset), which is what keeps "is it night?" and "is the
// sun up?" the same question.

// Rain takes this share of the sunlight at full downpour (1.0). One number for
// the pitch, the HUD and the renderer.
inline constexpr f64 kSkyRainDim = 0.6;

// Strength of the sun at clear noon, and the brightness of a clear midday sky.
// These are the ray tracer's light units; the editor's 0..1 daylight is the
// same curve divided by kSkySunPeak, so the two can never drift apart.
inline constexpr f64 kSkySunPeak = 2.2;
inline constexpr f64 kSkyPeak = 0.6;

// How high the sun sits: -1 (deep night) .. +1 (clear noon).
inline f64 sunHeightAt(f64 hour) {
  return -std::cos(hour / 24.0 * 2.0 * kPi);
}

// Night is decided by the CLOCK, not by the sign of a cosine: at exactly
// kWorldSunset the floating-point cosine is a few 1e-16 above zero, and a
// boundary that flips with the last bit of a double is not a boundary. The
// arc crosses the horizon at these hours, so both agree everywhere but the
// instant itself, which the clock owns.
inline bool isNightAt(f64 hour) { return hour < kWorldSunrise || hour >= kWorldSunset; }

// How much sun reaches the ground, 0 at night (and exactly 0 — not 4e-16).
inline f64 sunLiftAt(f64 hour) {
  if (isNightAt(hour)) return 0.0;
  const f64 height = sunHeightAt(hour);
  return height > 0.0 ? height : 0.0;
}

// 0 (pitch dark) .. 1 (full noon sun), floored by the floodlights, dimmed by
// rain. This is what the editor's HUD and daylight gate read.
inline f64 daylightAt(f64 hour, f64 rain) {
  const f64 lit = sunLiftAt(hour) * (1.0 - kSkyRainDim * rain);
  return lit < kWorldNightLight ? kWorldNightLight : lit;
}

// The sun's strength as a light, in render units.
inline f64 sunIntensityAt(f64 hour, f64 rain) {
  return kSkySunPeak * sunLiftAt(hour) * (1.0 - kSkyRainDim * rain);
}

// The sun's COLOR as well as its strength: high noon is plain white, but a
// low sun burns gold — the warm light the street games live in. The tint
// deepens as the sun drops toward the horizon; the strength itself is still
// sunIntensityAt's, so a dimmed sun is never also a dimmed story.
inline Vec3 sunColorAt(f64 hour, f64 rain) {
  const f64 share = sunIntensityAt(hour, rain) / kSkySunPeak;
  f64 warmth = 1.0 - sunHeightAt(hour);  // 0 at noon (white) .. 1 at the horizon
  if (warmth < 0.0) warmth = 0.0;
  if (warmth > 1.0) warmth = 1.0;
  return Vec3{share, share * (1.0 - 0.18 * warmth), share * (1.0 - 0.45 * warmth)};
}

// The sky's brightness: the floodlit floor at night, the cloudy day sky by
// day. Rain flattens the day sky; at night the floodlights are what there is.
inline f64 skyIntensityAt(f64 hour, f64 rain) {
  const f64 day = kSkyPeak * (1.0 - kSkyRainDim * rain);
  return kWorldNightLight + (day - kWorldNightLight) * sunLiftAt(hour);
}

// The direction the sunlight TRAVELS, so it points down when the sun is up.
// Unit length at every hour: the renderer normalises its shading by it.
inline Vec3 sunDirectionAt(f64 hour) {
  const f64 dayAngle = hour / 24.0 * 2.0 * kPi;
  const f64 height = -std::cos(dayAngle);  // -1 midnight ... +1 midday
  const f64 across = std::sin(dayAngle);   // east in the morning, west by evening
  Vec3 direction{across * 0.6, -height, -0.35};
  const f64 length = direction.length();
  if (length > 1e-9) direction = direction * (1.0 / length);
  return direction;
}

// "HH:MM" for the HUD. Minutes round to the nearest one and carry into the
// hour (23:59:57 is 00:00, not "23:60"), and a 24-hour profile wraps to 00:00
// instead of printing "24:00".
inline std::string clockTextAt(f64 hour) {
  f64 wrapped = std::fmod(hour, 24.0);
  if (wrapped < 0.0) wrapped += 24.0;
  // A NaN or an infinity is not a time; show midnight rather than let the cast
  // below be undefined behaviour.
  if (!(wrapped >= 0.0 && wrapped < 24.0)) wrapped = 0.0;
  i32 minutes = static_cast<i32>(wrapped * 60.0 + 0.5);
  if (minutes >= 1440) minutes -= 1440;
  const i32 hours = minutes / 60;
  const i32 mins = minutes % 60;
  std::string text;
  text += static_cast<char>('0' + hours / 10);
  text += static_cast<char>('0' + hours % 10);
  text += ':';
  text += static_cast<char>('0' + mins / 10);
  text += static_cast<char>('0' + mins % 10);
  return text;
}

}  // namespace kimia
