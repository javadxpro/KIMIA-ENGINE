#include "kimia/FrameGeneration.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace kimia {
namespace {

u8 clampToByte(f64 value) {
  return static_cast<u8>(std::lround(std::clamp(value, 0.0, 255.0)));
}

f64 lumaOf(f64 r, f64 g, f64 b) {
  return (77.0 * r + 151.0 * g + 28.0 * b) / 256.0;
}

// Bilinear sample with the sample coordinate clamped to the frame first and
// floor/lerp afterwards — the same pattern enlargeImageBilinear uses.
f64 sampleBilinear(const Image& image, f64 px, f64 py, i32 channel) {
  const f64 sx = std::clamp(px, 0.0, static_cast<f64>(image.width - 1));
  const f64 sy = std::clamp(py, 0.0, static_cast<f64>(image.height - 1));
  const i32 x0 = static_cast<i32>(sx);
  const i32 y0 = static_cast<i32>(sy);
  const i32 x1 = std::min(x0 + 1, image.width - 1);
  const i32 y1 = std::min(y0 + 1, image.height - 1);
  const f64 fx = sx - static_cast<f64>(x0);
  const f64 fy = sy - static_cast<f64>(y0);
  const u8* p00 = image.at(x0, y0);
  const u8* p10 = image.at(x1, y0);
  const u8* p01 = image.at(x0, y1);
  const u8* p11 = image.at(x1, y1);
  const f64 a = static_cast<f64>(p00[channel]) * (1.0 - fx) +
                static_cast<f64>(p10[channel]) * fx;
  const f64 b = static_cast<f64>(p01[channel]) * (1.0 - fx) +
                static_cast<f64>(p11[channel]) * fx;
  return a * (1.0 - fy) + b * fy;
}

f64 lumaAt(const Image& image, i32 x, i32 y) {
  const u8* p = image.at(x, y);
  return lumaOf(static_cast<f64>(p[0]), static_cast<f64>(p[1]),
                static_cast<f64>(p[2]));
}

}  // namespace

bool generateFrame(const Image& frameA, const Image& frameB,
                   const FrameGenOptions& options, usize maxOutputBytes,
                   Image& out, std::string& error) {
  auto fail = [&error](const char* message) {
    error = message;
    return false;
  };
  const bool dimsOk = frameA.width > 0 && frameA.height > 0 &&
                      frameA.width <= 8192 && frameA.height <= 8192 &&
                      (frameA.channels == 3 || frameA.channels == 4);
  const usize limit = std::numeric_limits<usize>::max();
  const usize sw = static_cast<usize>(std::max(frameA.width, 0));
  const usize sh = static_cast<usize>(std::max(frameA.height, 0));
  const usize c = static_cast<usize>(std::max(frameA.channels, 0));
  if (!dimsOk || sw > limit / sh || sw * sh > limit / c) {
    return fail("frames must be RGB/RGBA with dimensions 1..8192");
  }
  if (frameB.width != frameA.width || frameB.height != frameA.height ||
      frameB.channels != frameA.channels) {
    return fail("frames must share dimensions and channels");
  }
  const usize bytes = sw * sh * c;
  if (frameA.pixels.size() != bytes || frameB.pixels.size() != bytes) {
    return fail("frames must be exactly width*height*channels bytes");
  }
  const f32 position = options.position;
  if (!(position >= 0.0f && position <= 1.0f)) {
    return fail("position must be in 0..1");
  }
  if (options.blockSize < 4 || options.blockSize > 32) {
    return fail("blockSize must be in 4..32");
  }
  if (options.searchRadius < 0 || options.searchRadius > 64) {
    return fail("searchRadius must be in 0..64");
  }
  if (maxOutputBytes < bytes || bytes > frameA.pixels.max_size()) {
    return fail("output exceeds byte budget");
  }

  Image result;
  result.width = frameA.width;
  result.height = frameA.height;
  result.channels = frameA.channels;
  try {
    result.pixels.resize(bytes);
  } catch (const std::bad_alloc&) {
    error = "output allocation failed";
    return false;
  } catch (const std::length_error&) {
    error = "output allocation is too large";
    return false;
  }

  const f64 t = static_cast<f64>(position);
  const i32 width = frameA.width;
  const i32 height = frameA.height;
  const i32 channels = frameA.channels;

  // Exact endpoints: t=0 is frame A, t=1 is frame B.
  if (position == 0.0f) {
    result.pixels = frameA.pixels;
    out = std::move(result);
    error.clear();
    return true;
  }
  if (position == 1.0f) {
    result.pixels = frameB.pixels;
    out = std::move(result);
    error.clear();
    return true;
  }

  // Luma planes for motion estimation and the consistency check.
  std::vector<f64> lumaA(static_cast<usize>(width) * static_cast<usize>(height));
  std::vector<f64> lumaB(lumaA.size());
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      const usize index =
          static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x);
      lumaA[index] = lumaAt(frameA, x, y);
      lumaB[index] = lumaAt(frameB, x, y);
    }
  }

  // Motion field: one (dx, dy) per block.
  const i32 block = options.blockSize;
  const i32 blocksX = (width + block - 1) / block;
  const i32 blocksY = (height + block - 1) / block;
  std::vector<i32> motionX;
  std::vector<i32> motionY;
  if (options.mode == FrameGenOptions::Mode::MotionCompensated) {
    motionX.assign(static_cast<usize>(blocksX) * static_cast<usize>(blocksY), 0);
    motionY.assign(motionX.size(), 0);
    const i32 radius = options.searchRadius;
    for (i32 by = 0; by < blocksY; ++by) {
      const i32 y0 = by * block;
      const i32 y1 = std::min(y0 + block, height);
      for (i32 bx = 0; bx < blocksX; ++bx) {
        const i32 x0 = bx * block;
        const i32 x1 = std::min(x0 + block, width);
        f64 bestSad = 0.0;
        i32 bestDx = 0, bestDy = 0;
        bool haveBest = false;
        for (i32 dy = -radius; dy <= radius; ++dy) {
          for (i32 dx = -radius; dx <= radius; ++dx) {
            f64 sad = 0.0;
            for (i32 y = y0; y < y1; ++y) {
              const i32 sy = std::clamp(y + dy, 0, height - 1);
              for (i32 x = x0; x < x1; ++x) {
                const i32 sx = std::clamp(x + dx, 0, width - 1);
                const usize aIndex =
                    static_cast<usize>(y) * static_cast<usize>(width) +
                    static_cast<usize>(x);
                const usize bIndex =
                    static_cast<usize>(sy) * static_cast<usize>(width) +
                    static_cast<usize>(sx);
                sad += std::fabs(lumaA[aIndex] - lumaB[bIndex]);
              }
            }
            const i32 magnitude = std::abs(dx) + std::abs(dy);
            const bool better =
                !haveBest || sad < bestSad ||
                (sad == bestSad &&
                 (magnitude < std::abs(bestDx) + std::abs(bestDy) ||
                  (magnitude == std::abs(bestDx) + std::abs(bestDy) &&
                   (dy < bestDy || (dy == bestDy && dx < bestDx)))));
            if (better) {
              haveBest = true;
              bestSad = sad;
              bestDx = dx;
              bestDy = dy;
            }
          }
        }
        const usize blockIndex =
            static_cast<usize>(by) * static_cast<usize>(blocksX) +
            static_cast<usize>(bx);
        motionX[blockIndex] = bestDx;
        motionY[blockIndex] = bestDy;
      }
    }
  }

  // Warp + blend.
  const f64 threshold = static_cast<f64>(options.occlusionThreshold);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      f64 dx = 0.0, dy = 0.0;
      if (!motionX.empty()) {
        const usize blockIndex =
            static_cast<usize>(y / block) * static_cast<usize>(blocksX) +
            static_cast<usize>(x / block);
        dx = static_cast<f64>(motionX[blockIndex]);
        dy = static_cast<f64>(motionY[blockIndex]);
      }
      const f64 ax = static_cast<f64>(x) - t * dx;
      const f64 ay = static_cast<f64>(y) - t * dy;
      const f64 bx = static_cast<f64>(x) + (1.0 - t) * dx;
      const f64 by = static_cast<f64>(y) + (1.0 - t) * dy;
      f64 sa[3], sb[3];
      for (i32 channel = 0; channel < 3; ++channel) {
        sa[channel] = sampleBilinear(frameA, ax, ay, channel);
        sb[channel] = sampleBilinear(frameB, bx, by, channel);
      }
      const bool fallback =
          std::fabs(lumaOf(sa[0], sa[1], sa[2]) - lumaOf(sb[0], sb[1], sb[2])) >
          threshold;
      u8* dst = result.at(x, y);
      if (fallback) {
        const u8* pa = frameA.at(x, y);
        const u8* pb = frameB.at(x, y);
        for (i32 channel = 0; channel < channels; ++channel) {
          dst[channel] = clampToByte(static_cast<f64>(pa[channel]) * (1.0 - t) +
                                     static_cast<f64>(pb[channel]) * t);
        }
      } else {
        for (i32 channel = 0; channel < 3; ++channel) {
          dst[channel] = clampToByte(sa[channel] * (1.0 - t) + sb[channel] * t);
        }
        if (channels == 4) {
          const f64 a4 = sampleBilinear(frameA, ax, ay, 3);
          const f64 b4 = sampleBilinear(frameB, bx, by, 3);
          dst[3] = clampToByte(a4 * (1.0 - t) + b4 * t);
        }
      }
    }
  }

  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
