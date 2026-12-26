#pragma once

#include <kimia/ColorPipeline.h>
#include <kimia/Image.h>
#include <kimia/Mat4.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace kimia {

// --- The cine finishing pass (pure math first, rasteriser second) -----------
//
// The twelve-item track (procedural breakup, wet asphalt, height fog,
// screen-space AO, emissive bloom, per-object motion blur) lives here as
// small testable functions so the software rasteriser, its tests and any
// future backend share ONE definition of each effect. Everything is
// deterministic (integer hash, no sin() cross-platform wobble) and every
// effect is OFF unless the scene asks for it.

// Smoothstep between two edges, clamped — the one easing every mask below
// shares (named, not `smoothstep`, to stay clear of shader-ism).
inline f64 cineSmoothstep(f64 edge0, f64 edge1, f64 x) {
  const f64 t = std::min(1.0, std::max(0.0, (x - edge0) / (edge1 - edge0)));
  return t * t * (3.0 - 2.0 * t);
}

// Deterministic 2D hash -> [0, 1). Integer arithmetic only, so the CPU
// value noise is bit-stable across machines and compilers.
inline f64 cineHash2(i32 x, i32 y) {
  u32 h = static_cast<u32>(x) * 374761393U + static_cast<u32>(y) * 668265263U;
  h = (h ^ (h >> 13U)) * 1274126177U;
  h ^= h >> 16U;
  return static_cast<f64>(h & 0xFFFFFFU) / 16777216.0;
}

// Value noise with smooth (Hermite) interpolation between lattice hashes.
inline f64 valueNoise2(f64 x, f64 y) {
  const i32 xi = static_cast<i32>(std::floor(x));
  const i32 yi = static_cast<i32>(std::floor(y));
  const f64 xf = x - static_cast<f64>(xi);
  const f64 yf = y - static_cast<f64>(yi);
  const f64 u = xf * xf * (3.0 - 2.0 * xf);
  const f64 v = yf * yf * (3.0 - 2.0 * yf);
  const f64 a = cineHash2(xi, yi);
  const f64 b = cineHash2(xi + 1, yi);
  const f64 c = cineHash2(xi, yi + 1);
  const f64 d = cineHash2(xi + 1, yi + 1);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

// Fractal Brownian motion over valueNoise2, normalised to ~[0, 1].
inline f64 fbm2(f64 x, f64 y, i32 octaves) {
  f64 sum = 0.0;
  f64 amp = 0.5;
  f64 norm = 0.0;
  for (i32 i = 0; i < octaves; ++i) {
    sum += amp * valueNoise2(x, y);
    norm += amp;
    x = x * 2.03 + 11.3;
    y = y * 2.03 + 7.9;
    amp *= 0.5;
  }
  return norm > 0.0 ? sum / norm : 0.5;
}

// Item 1: procedural breakup multiplier for a flat colour. Two scales in
// WORLD space (large soft blotches + fine grain), projected onto the
// dominant plane of the normal, so it cannot tile and cannot swim when
// the texture repeats. Returns a multiplier around 1.0.
inline f64 proceduralDetailFactor(const Vec3& worldPos, const Vec3& normal) {
  const f64 ax = std::abs(normal.x);
  const f64 ay = std::abs(normal.y);
  const f64 az = std::abs(normal.z);
  f64 px = worldPos.x;
  f64 py = worldPos.z;
  if (ax >= ay && ax >= az) {
    px = worldPos.z;
    py = worldPos.y;
  } else if (az >= ax && az >= ay) {
    px = worldPos.x;
    py = worldPos.y;
  }
  const f64 big = fbm2(px * 0.22 + 13.7, py * 0.22 + 7.3, 3);
  const f64 fine = valueNoise2(px * 5.0 + 3.1, py * 5.0 + 9.4);
  const f64 factor = 1.0 + (big - 0.5) * 0.6 + (fine - 0.5) * 0.28;
  return std::min(1.45, std::max(0.6, factor));
}

// Item 3: wet-asphalt state at a world point. One low-frequency mask
// drives dry (authored base, ~0.85 for asphalt) -> wet (0.2) -> puddle
// (0.04, near-mirror); `puddle` (already scaled by wetness) also darkens
// the albedo, because a water film kills the diffuse return.
struct WetSurface {
  f64 roughness = 0.85;
  f64 puddle = 0.0;
};

inline WetSurface wetSurfaceAt(f64 worldX, f64 worldZ, f64 baseRoughness, f64 wetness) {
  const f64 n = fbm2(worldX * 0.09 + 31.0, worldZ * 0.09 + 17.0, 3);
  const f64 wet = cineSmoothstep(0.40, 0.56, n);
  const f64 puddle = cineSmoothstep(0.58, 0.74, n);
  f64 rough = baseRoughness * (1.0 - wet) + 0.20 * wet;
  rough = rough * (1.0 - puddle) + 0.10 * puddle;
  WetSurface out;
  out.roughness = std::min(1.0, std::max(0.05, baseRoughness * (1.0 - wetness) + rough * wetness));
  out.puddle = puddle * wetness;
  return out;
}

// Item 9: height-fog transmittance. The effective density falls off with
// the average height of the ray's endpoints, so the murk hugs the ground
// and thin air stays clear. heightScale <= 0 is the legacy exp2 fog.
inline f64 heightFogFactor(f64 distance, f64 averageHeight, f64 density, f64 heightScale) {
  if (density <= 0.0 || distance <= 0.0) return 1.0;
  f64 effective = density;
  if (heightScale > 0.0) {
    effective *= std::exp(-std::max(averageHeight, 0.0) / heightScale);
  }
  const f64 k = effective * distance;
  return std::exp(-k * k);
}

// Forward-scatter glow of sunlit fog: looking INTO the sun, the murk
// brightens. viewDir points camera -> fragment, toSun fragment -> sun.
inline f64 sunForwardScatter(const Vec3& viewDir, const Vec3& toSun, f64 power = 3.0) {
  const f64 d = std::max(0.0, dot(viewDir, toSun));
  return std::pow(d, power);
}

// Item 2: tilt a shading normal by tangent-space gradients. Shared by
// the height-gradient path (gradients from the albedo) and the normal
// texture path (gradients = tangent XY of the sampled normal).
inline Vec3 perturbNormal(const Vec3& normal, const Vec3& tangent, const Vec3& bitangent, f64 gradX,
                          f64 gradY) {
  const Vec3 tilted = normal + tangent * gradX + bitangent * gradY;
  const f64 lenSq = tilted.lengthSquared();
  if (lenSq < 1e-18) return normal;
  return tilted * (1.0 / std::sqrt(lenSq));
}

// --- Post passes on the finished (display-encoded) frame --------------------
// These run after tone mapping, on the byte image the rasteriser already
// produced, guided by the auxiliary buffers (depth / velocity / HDR
// excess). They are deliberately small and allocation-light: the live
// capture is 800x450 on a phone-class CPU.

inline void sampleImageBilinear(const Image& image, f64 px, f64 py, f64& r, f64& g, f64& b) {
  r = g = b = 0.0;
  if (image.width <= 0 || image.height <= 0 || image.channels < 3) return;
  const f64 x = std::min(std::max(px, 0.0), static_cast<f64>(image.width - 1));
  const f64 y = std::min(std::max(py, 0.0), static_cast<f64>(image.height - 1));
  const i32 x0 = static_cast<i32>(std::floor(x));
  const i32 y0 = static_cast<i32>(std::floor(y));
  const i32 x1 = std::min(x0 + 1, image.width - 1);
  const i32 y1 = std::min(y0 + 1, image.height - 1);
  const f64 fx = x - static_cast<f64>(x0);
  const f64 fy = y - static_cast<f64>(y0);
  const auto texel = [&](i32 tx, i32 ty, i32 c) {
    return static_cast<f64>(image.pixels[(static_cast<usize>(ty) * static_cast<usize>(image.width) +
                                           static_cast<usize>(tx)) *
                                              static_cast<usize>(image.channels) +
                                              static_cast<usize>(c)]) /
           255.0;
  };
  const auto mix2 = [&](i32 c) {
    return (texel(x0, y0, c) * (1.0 - fx) + texel(x1, y0, c) * fx) * (1.0 - fy) +
           (texel(x0, y1, c) * (1.0 - fx) + texel(x1, y1, c) * fx) * fy;
  };
  r = mix2(0);
  g = mix2(1);
  b = mix2(2);
}

// Item 11: bloom from the HDR excess buffer only — a merely bright white
// wall (linear <= 1) contributes nothing; a flame or lamp driven past
// white does. Quarter-resolution box downsample, two separable blur
// passes, bilinear upsample, additive in display space.
inline void applyBloom(Image& image, const std::vector<Vec3>& excess, f64 strength) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0 || strength <= 0.0) return;
  if (excess.size() != static_cast<usize>(w) * static_cast<usize>(h)) return;
  const i32 sw = std::max(1, w / 4);
  const i32 sh = std::max(1, h / 4);
  std::vector<Vec3> small(static_cast<usize>(sw) * static_cast<usize>(sh), Vec3{0.0, 0.0, 0.0});
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      const Vec3& e = excess[static_cast<usize>(y) * static_cast<usize>(w) + static_cast<usize>(x)];
      if (e.x <= 0.0 && e.y <= 0.0 && e.z <= 0.0) continue;
      Vec3& dst = small[(static_cast<usize>(y / 4)) * static_cast<usize>(sw) + static_cast<usize>(x / 4)];
      dst.x += e.x;
      dst.y += e.y;
      dst.z += e.z;
    }
  }
  // Normalise by the 4x4 footprint (edges have fewer contributors; the
  // overestimate there is invisible next to the halo itself).
  for (Vec3& v : small) {
    v.x /= 16.0;
    v.y /= 16.0;
    v.z /= 16.0;
  }
  // Two separable [1 4 6 4 1]/16 blur passes.
  const f64 kernel[5] = {1.0 / 16.0, 4.0 / 16.0, 6.0 / 16.0, 4.0 / 16.0, 1.0 / 16.0};
  std::vector<Vec3> tmp(small.size());
  for (int pass = 0; pass < 2; ++pass) {
    for (i32 y = 0; y < sh; ++y) {
      for (i32 x = 0; x < sw; ++x) {
        Vec3 acc{0.0, 0.0, 0.0};
        for (i32 k = -2; k <= 2; ++k) {
          const i32 sx = (pass == 0) ? std::min(sw - 1, std::max(0, x + k)) : x;
          const i32 sy = (pass == 0) ? y : std::min(sh - 1, std::max(0, y + k));
          const Vec3& s = small[static_cast<usize>(sy) * static_cast<usize>(sw) + static_cast<usize>(sx)];
          const f64 kw = kernel[k + 2];
          acc.x += s.x * kw;
          acc.y += s.y * kw;
          acc.z += s.z * kw;
        }
        (pass == 0 ? tmp : small)[static_cast<usize>(y) * static_cast<usize>(sw) + static_cast<usize>(x)] = acc;
      }
    }
    if (pass == 0) small.swap(tmp);
  }
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      f64 r = 0.0, g = 0.0, b = 0.0;
      const f64 sx = static_cast<f64>(x) / 4.0;
      const f64 sy = static_cast<f64>(y) / 4.0;
      const i32 x0 = std::min(static_cast<i32>(std::floor(sx)), sw - 1);
      const i32 y0 = std::min(static_cast<i32>(std::floor(sy)), sh - 1);
      const i32 x1 = std::min(x0 + 1, sw - 1);
      const i32 y1 = std::min(y0 + 1, sh - 1);
      const f64 fx = std::min(1.0, std::max(0.0, sx - static_cast<f64>(x0)));
      const f64 fy = std::min(1.0, std::max(0.0, sy - static_cast<f64>(y0)));
      const auto at = [&](i32 tx, i32 ty) {
        return small[static_cast<usize>(ty) * static_cast<usize>(sw) + static_cast<usize>(tx)];
      };
      const Vec3 a = at(x0, y0) * (1.0 - fx) + at(x1, y0) * fx;
      const Vec3 c = at(x0, y1) * (1.0 - fx) + at(x1, y1) * fx;
      const Vec3 e = a * (1.0 - fy) + c * fy;
      r = strength * 0.55 * acesToneMap(e.x);
      g = strength * 0.55 * acesToneMap(e.y);
      b = strength * 0.55 * acesToneMap(e.z);
      u8* pixel = image.at(x, y);
      pixel[0] = static_cast<u8>(std::min(255.0, static_cast<f64>(pixel[0]) + r * 255.0));
      pixel[1] = static_cast<u8>(std::min(255.0, static_cast<f64>(pixel[1]) + g * 255.0));
      pixel[2] = static_cast<u8>(std::min(255.0, static_cast<f64>(pixel[2]) + b * 255.0));
    }
  }
}

// Item 10: directional motion blur along each pixel's screen velocity
// (pixels/frame). Taps whose depth disagrees with the centre pixel are
// rejected, so a sharp tracked car does not smear the road behind it
// and the road does not drag the car.
inline void applyMotionBlur(Image& image, const std::vector<f64>& depth,
                            const std::vector<Vec2>& velocityPx, i32 taps = 8) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0) return;
  const usize count = static_cast<usize>(w) * static_cast<usize>(h);
  if (depth.size() != count || velocityPx.size() != count) return;
  const Image src = image;
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      const usize index = static_cast<usize>(y) * static_cast<usize>(w) + static_cast<usize>(x);
      const Vec2 v = velocityPx[index];
      const f64 len = std::sqrt(v.x * v.x + v.y * v.y);
      if (len < 0.6 || len > 48.0) continue;  // still, or a camera cut
      const f64 centreDepth = depth[index];
      f64 r = 0.0, g = 0.0, b = 0.0;
      f64 weight = 0.0;
      const i32 steps = std::max(2, taps);
      for (i32 s = 0; s < steps; ++s) {
        const f64 t = steps > 1 ? static_cast<f64>(s) / static_cast<f64>(steps - 1) - 0.5 : 0.0;
        const f64 sx = static_cast<f64>(x) + v.x * t;
        const f64 sy = static_cast<f64>(y) + v.y * t;
        const i32 ix = static_cast<i32>(std::lround(std::min(std::max(sx, 0.0), static_cast<f64>(w - 1))));
        const i32 iy = static_cast<i32>(std::lround(std::min(std::max(sy, 0.0), static_cast<f64>(h - 1))));
        const f64 tapDepth = depth[static_cast<usize>(iy) * static_cast<usize>(w) + static_cast<usize>(ix)];
        if (std::abs(tapDepth - centreDepth) > 0.02 + 0.06 * centreDepth) continue;
        f64 tr = 0.0, tg = 0.0, bb = 0.0;
        sampleImageBilinear(src, sx, sy, tr, tg, bb);
        r += tr;
        g += tg;
        b += bb;
        weight += 1.0;
      }
      if (weight <= 0.0) continue;
      u8* pixel = image.at(x, y);
      pixel[0] = static_cast<u8>(std::lround(std::min(1.0, r / weight) * 255.0));
      pixel[1] = static_cast<u8>(std::lround(std::min(1.0, g / weight) * 255.0));
      pixel[2] = static_cast<u8>(std::lround(std::min(1.0, b / weight) * 255.0));
    }
  }
}

// Item 4: screen-space ambient occlusion. World positions are rebuilt
// from the NDC depth through the inverse view-projection; eight fixed
// hemisphere taps around the depth-gradient normal test whether nearby
// geometry crowds the point (corners, wheel arches, contact shadows).
inline void applySsao(Image& image, const std::vector<f64>& ndcDepth, const Mat4& viewProj,
                      const Mat4& invViewProj, const Vec3& cameraPosition, f64 strength, f64 radius) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 2 || h <= 2 || strength <= 0.0 || radius <= 0.0) return;
  if (ndcDepth.size() != static_cast<usize>(w) * static_cast<usize>(h)) return;

  const auto unproject = [&](i32 x, i32 y, f64* out) {
    const f64 ndcX = (static_cast<f64>(x) + 0.5) / static_cast<f64>(w) * 2.0 - 1.0;
    const f64 ndcY = 1.0 - (static_cast<f64>(y) + 0.5) / static_cast<f64>(h) * 2.0;
    const f64 d = ndcDepth[static_cast<usize>(y) * static_cast<usize>(w) + static_cast<usize>(x)];
    const Vec4 clip{ndcX, ndcY, d * 2.0 - 1.0, 1.0};
    const Vec4 world4 = invViewProj * clip;
    if (std::abs(world4.w) < 1e-12) return false;
    out[0] = world4.x / world4.w;
    out[1] = world4.y / world4.w;
    out[2] = world4.z / world4.w;
    return true;
  };

  // Fixed hemisphere samples (tangent space, +Z out of the surface),
  // jittered per-pixel by the hash so banding does not lock to the grid.
  static constexpr f64 kSamples[8][3] = {{0.6, 0.2, 0.8}, {-0.5, 0.4, 0.75}, {0.2, -0.7, 0.7},
                                         {-0.3, -0.6, 0.74}, {0.9, -0.1, 0.43}, {-0.8, -0.2, 0.56},
                                         {0.1, 0.9, 0.42},  {-0.1, 0.3, 0.94}};

  for (i32 y = 1; y < h - 1; ++y) {
    for (i32 x = 1; x < w - 1; ++x) {
      const usize index = static_cast<usize>(y) * static_cast<usize>(w) + static_cast<usize>(x);
      const f64 centreDepth = ndcDepth[index];
      if (centreDepth >= 0.999) continue;  // sky: nothing to occlude
      f64 pw[3] = {0.0, 0.0, 0.0};
      if (!unproject(x, y, pw)) continue;
      const Vec3 p{pw[0], pw[1], pw[2]};
      f64 pr[3] = {0.0, 0.0, 0.0};
      f64 pd[3] = {0.0, 0.0, 0.0};
      if (!unproject(x + 1, y, pr) || !unproject(x, y + 1, pd)) continue;
      Vec3 normal = cross(Vec3{pr[0] - pw[0], pr[1] - pw[1], pr[2] - pw[2]},
                          Vec3{pd[0] - pw[0], pd[1] - pw[1], pd[2] - pw[2]});
      if (normal.lengthSquared() < 1e-18) continue;
      normal = normal.normalized();
      // The (right x down) gradient can face either way depending on
      // the surface; the hemisphere must open toward the camera side.
      if (dot(normal, cameraPosition - p) < 0.0) normal = normal * -1.0;
      const Vec3 tangent = std::abs(normal.y) < 0.9 ? cross(normal, Vec3{0.0, 1.0, 0.0}).normalized()
                                                    : cross(normal, Vec3{1.0, 0.0, 0.0}).normalized();
      const Vec3 bitangent = cross(normal, tangent);
      const f64 jitter = 0.75 + 0.25 * cineHash2(x, y);
      i32 occluded = 0;
      for (const auto& s : kSamples) {
        const Vec3 sample = p + (tangent * s[0] + bitangent * s[1] + normal * s[2]) * (radius * jitter);
        const Vec4 clip = viewProj * Vec4{sample.x, sample.y, sample.z, 1.0};
        if (std::abs(clip.w) < 1e-12) continue;
        const f64 stepX = (clip.x / clip.w * 0.5 + 0.5) * static_cast<f64>(w);
        const f64 stepY = (1.0 - (clip.y / clip.w * 0.5 + 0.5)) * static_cast<f64>(h);
        const f64 tapNdcDepth = clip.z / clip.w * 0.5 + 0.5;
        const i32 tx = static_cast<i32>(std::floor(stepX));
        const i32 ty = static_cast<i32>(std::floor(stepY));
        if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
        const f64 storedDepth = ndcDepth[static_cast<usize>(ty) * static_cast<usize>(w) + static_cast<usize>(tx)];
        if (storedDepth >= 0.999) continue;  // sample looks at sky: unoccluded
        // Occluded when real geometry at that pixel sits in FRONT of the
        // sample point (smaller NDC depth = closer) by more than a bias.
        if (storedDepth < tapNdcDepth - 0.0015) ++occluded;
      }
      const f64 ao = static_cast<f64>(occluded) / 8.0;
      if (ao <= 0.0) continue;
      const f64 factor = std::max(0.0, 1.0 - strength * ao * ao);
      u8* pixel = image.at(x, y);
      pixel[0] = static_cast<u8>(std::lround(static_cast<f64>(pixel[0]) * factor));
      pixel[1] = static_cast<u8>(std::lround(static_cast<f64>(pixel[1]) * factor));
      pixel[2] = static_cast<u8>(std::lround(static_cast<f64>(pixel[2]) * factor));
    }
  }
}


// --- Advanced finishing (the Brazil pass) -----------------------------------
// Everything below is display-space work on the encoded frame, gated by
// the caller (the cine preset). Each function is a no-op at strength 0.

// Wind sway (advanced doc 5.10): a world-space vertex offset for flags,
// palm crowns and cloth — bases hold still, crowns travel, and a slow
// gust term keeps neighbouring crowns out of phase. `strength` is
// metres at the crown (world y ~3+). Mirrored in the GL vertex shader.
inline Vec3 windOffsetAt(const Vec3& worldPos, f64 timeSeconds, f64 strength) {
  if (strength <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 h = std::min(1.0, std::max(0.0, worldPos.y * 0.34));
  const f64 gust =
      0.65 + 0.35 * std::sin(timeSeconds * 0.9 + worldPos.x * 0.11 + worldPos.z * 0.07);
  const f64 sway = std::sin(timeSeconds * 1.9 + worldPos.x * 0.8 + worldPos.z * 0.6) * 0.055 *
                   strength * h * gust;
  const f64 lift = std::sin(timeSeconds * 2.7 + worldPos.x * 1.3) * 0.02 * strength * h;
  return Vec3{sway, lift, sway * 0.6};
}

namespace {
inline f64 cineClamp01(f64 v) { return std::min(1.0, std::max(0.0, v)); }
}  // namespace

// Brazil grade (doc 10.3): saturation around luma plus a warm tint that
// lives in the shadows — golden-hour street colour without clipping the
// highlights ACES already rolled off.
inline void applyColorGrade(Image& image, f64 saturation = 1.11, f64 warmth = 0.042) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0 || image.channels < 3) return;
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      u8* px = image.at(x, y);
      f64 r = static_cast<f64>(px[0]) / 255.0;
      f64 g = static_cast<f64>(px[1]) / 255.0;
      f64 b = static_cast<f64>(px[2]) / 255.0;
      const f64 luma = 0.299 * r + 0.587 * g + 0.114 * b;
      r = cineClamp01(luma + (r - luma) * saturation);
      g = cineClamp01(luma + (g - luma) * saturation);
      b = cineClamp01(luma + (b - luma) * saturation);
      const f64 wf = warmth * (1.0 - luma);
      r = cineClamp01(r * (1.0 + wf));
      g = cineClamp01(g * (1.0 + wf * 0.25));
      b = cineClamp01(b * (1.0 - wf * 0.75));
      px[0] = static_cast<u8>(std::lround(r * 255.0));
      px[1] = static_cast<u8>(std::lround(g * 255.0));
      px[2] = static_cast<u8>(std::lround(b * 255.0));
    }
  }
}

// Vignetting (doc 8.5): the lens darkens toward the corners.
inline void applyVignette(Image& image, f64 strength = 0.18) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 1 || h <= 1 || strength <= 0.0 || image.channels < 3) return;
  for (i32 y = 0; y < h; ++y) {
    const f64 ny = (static_cast<f64>(y) / static_cast<f64>(h - 1) - 0.5) * 2.0;
    for (i32 x = 0; x < w; ++x) {
      const f64 nx = (static_cast<f64>(x) / static_cast<f64>(w - 1) - 0.5) * 2.0;
      const f64 d = std::sqrt(nx * nx + ny * ny);
      const f64 f = 1.0 - strength * cineSmoothstep(0.75, 1.50, d);
      if (f >= 0.999) continue;
      u8* px = image.at(x, y);
      px[0] = static_cast<u8>(std::lround(static_cast<f64>(px[0]) * f));
      px[1] = static_cast<u8>(std::lround(static_cast<f64>(px[1]) * f));
      px[2] = static_cast<u8>(std::lround(static_cast<f64>(px[2]) * f));
    }
  }
}

// Film grain (doc 8.6): deterministic hash grain per (pixel, seed) so a
// replay of the same frame grains identically.
inline void applyFilmGrain(Image& image, i32 seed, f64 amount = 0.018) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0 || amount <= 0.0 || image.channels < 3) return;
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      const f64 n = (cineHash2(x + seed * 7919, y - seed * 104729) - 0.5) * 2.0 * amount * 255.0;
      u8* px = image.at(x, y);
      px[0] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[0]) + n)));
      px[1] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[1]) + n)));
      px[2] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[2]) + n)));
    }
  }
}

// Dithering (doc 10.8): a 4x4 Bayer nudge of +/-1 LSB kills the banding
// that 8-bit gradients (sky, sand haze) love to show.
inline void applyDither(Image& image) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0 || image.channels < 3) return;
  static const f64 bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      const f64 n = (bayer[y & 3][x & 3] / 16.0 - 0.5);
      u8* px = image.at(x, y);
      px[0] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[0]) + n)));
      px[1] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[1]) + n)));
      px[2] = static_cast<u8>(std::min(255.0, std::max(0.0, static_cast<f64>(px[2]) + n)));
    }
  }
}

// Chromatic aberration (doc 7.7): the red and blue channels drift apart
// toward the corners, the way a real lens smears the spectrum.
inline void applyChromaticAberration(Image& image, f64 maxShiftPx = 0.9) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 1 || h <= 1 || maxShiftPx <= 0.0 || image.channels < 3) return;
  const std::vector<u8> src = image.pixels;
  const i32 ch = image.channels;
  const auto sample = [&](i32 x, i32 y, i32 c) -> f64 {
    x = std::min(w - 1, std::max(0, x));
    y = std::min(h - 1, std::max(0, y));
    return static_cast<f64>(src[(static_cast<usize>(y) * static_cast<usize>(w) +
                                  static_cast<usize>(x)) *
                                     static_cast<usize>(ch) +
                                 static_cast<usize>(c)]);
  };
  for (i32 y = 0; y < h; ++y) {
    const f64 ny = (static_cast<f64>(y) / static_cast<f64>(h - 1) - 0.5) * 2.0;
    for (i32 x = 0; x < w; ++x) {
      const f64 nx = (static_cast<f64>(x) / static_cast<f64>(w - 1) - 0.5) * 2.0;
      const f64 shift = maxShiftPx * 0.5 * (nx * nx + ny * ny);
      if (shift < 0.05) continue;
      const i32 dx = static_cast<i32>(std::lround(nx * shift));
      const i32 dy = static_cast<i32>(std::lround(ny * shift));
      if (dx == 0 && dy == 0) continue;
      u8* px = image.at(x, y);
      px[0] = static_cast<u8>(sample(x + dx, y + dy, 0));
      px[2] = static_cast<u8>(sample(x - dx, y - dy, 2));
    }
  }
}

// Lens flare (doc 7.4): a warm sun glow at the projected sun position
// plus a faint cool ghost mirrored through the frame centre. `sunNdc`
// is the sun's position in normalised device coordinates (y up); a sun
// well outside the frame adds nothing.
inline void applyLensFlare(Image& image, const Vec2& sunNdc, f64 strength = 0.16) {
  const i32 w = image.width;
  const i32 h = image.height;
  if (w <= 0 || h <= 0 || strength <= 0.0 || image.channels < 3) return;
  if (sunNdc.x < -1.05 || sunNdc.x > 1.05 || sunNdc.y < -1.05 || sunNdc.y > 1.05) return;
  const f64 sunX = (sunNdc.x * 0.5 + 0.5) * static_cast<f64>(w);
  const f64 sunY = (0.5 - sunNdc.y * 0.5) * static_cast<f64>(h);
  const f64 ghostX = static_cast<f64>(w) - sunX;
  const f64 ghostY = static_cast<f64>(h) - sunY;
  const f64 sigma = std::min(static_cast<f64>(w), static_cast<f64>(h)) * 0.13;
  const f64 inv = 1.0 / (2.0 * sigma * sigma);
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = 0; x < w; ++x) {
      const f64 dSun = static_cast<f64>(x - sunX) * static_cast<f64>(x - sunX) +
                       static_cast<f64>(y - sunY) * static_cast<f64>(y - sunY);
      f64 glow = strength * std::exp(-dSun * inv);
      const f64 dGhost = static_cast<f64>(x - ghostX) * static_cast<f64>(x - ghostX) +
                         static_cast<f64>(y - ghostY) * static_cast<f64>(y - ghostY);
      const f64 ghost = strength * 0.30 * std::exp(-dGhost * inv * 6.0);
      if (glow + ghost < 0.004) continue;
      u8* px = image.at(x, y);
      px[0] = static_cast<u8>(std::min(255.0, static_cast<f64>(px[0]) + (glow * 1.0 + ghost * 0.55) * 255.0));
      px[1] = static_cast<u8>(std::min(255.0, static_cast<f64>(px[1]) + (glow * 0.80 + ghost * 0.72) * 255.0));
      px[2] = static_cast<u8>(std::min(255.0, static_cast<f64>(px[2]) + (glow * 0.52 + ghost * 1.0) * 255.0));
    }
  }
}

}  // namespace kimia
