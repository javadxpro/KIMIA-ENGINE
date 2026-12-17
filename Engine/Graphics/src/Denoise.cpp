#include "kimia/Denoise.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

namespace kimia {
namespace {

constexpr i32 kMaxDimension = 16384;

void boxBlur3(const std::vector<f64>& src, std::vector<f64>& dst, i32 width, i32 height) {
  // Neighborhood mean EXCLUDING the center pixel: an outlier contaminates
  // its own 3x3 mean otherwise and escapes the firefly test.
  dst.assign(src.size(), 0.0);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      const usize center = static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x);
      f64 sum = 0.0;
      i32 count = 0;
      for (i32 dy = -1; dy <= 1; ++dy) {
        for (i32 dx = -1; dx <= 1; ++dx) {
          if (dx == 0 && dy == 0) continue;
          const i32 sx = x + dx;
          const i32 sy = y + dy;
          if (sx < 0 || sy < 0 || sx >= width || sy >= height) continue;
          sum += src[static_cast<usize>(sy) * static_cast<usize>(width) + static_cast<usize>(sx)];
          ++count;
        }
      }
      dst[center] = count > 0 ? sum / static_cast<f64>(count) : src[center];
    }
  }
}

}  // namespace

bool denoise(const Image& in, Image& out, std::string& error, const DenoiseOptions& options) {
  error.clear();
  if (in.isEmpty() || in.channels != 3) {
    error = "denoise: input must be a non-empty RGB8 image";
    return false;
  }
  if (in.width > kMaxDimension || in.height > kMaxDimension) {
    error = "denoise: image too large";
    return false;
  }
  if (!(options.sigmaColor > 0.001 && options.sigmaColor <= 1.0)) {
    error = "denoise: sigmaColor out of range";
    return false;
  }
  if (options.iterations > 6U) {
    error = "denoise: too many iterations";
    return false;
  }
  if (!(options.fireflyRatio > 1.0 && options.fireflyRatio <= 100.0)) {
    error = "denoise: fireflyRatio out of range";
    return false;
  }

  const i32 width = in.width;
  const i32 height = in.height;
  const usize pixelCount = static_cast<usize>(width) * static_cast<usize>(height);

  // Working buffer in float RGB for stable accumulation.
  std::vector<f64> current(pixelCount * 3U);
  for (usize i = 0; i < pixelCount; ++i) {
    current[i * 3U + 0U] = static_cast<f64>(in.pixels[i * 3U + 0U]) / 255.0;
    current[i * 3U + 1U] = static_cast<f64>(in.pixels[i * 3U + 1U]) / 255.0;
    current[i * 3U + 2U] = static_cast<f64>(in.pixels[i * 3U + 2U]) / 255.0;
  }

  // ---- Pass 1: firefly suppression ----
  if (options.suppressFireflies) {
    std::vector<f64> lumaBuffer(pixelCount);
    for (usize i = 0; i < pixelCount; ++i) {
      lumaBuffer[i] = 0.2126 * current[i * 3U + 0U] + 0.7152 * current[i * 3U + 1U] +
                      0.0722 * current[i * 3U + 2U];
    }
    std::vector<f64> blurred;
    boxBlur3(lumaBuffer, blurred, width, height);
    for (usize i = 0; i < pixelCount; ++i) {
      const f64 localMean = std::max(blurred[i], 1e-4);
      const f64 ratio = lumaBuffer[i] / localMean;
      if (ratio > options.fireflyRatio) {
        // Pull the outlier down to 1.15x its neighborhood, keeping its hue.
        const f64 scale = (localMean * 1.15) / std::max(lumaBuffer[i], 1e-4);
        current[i * 3U + 0U] *= scale;
        current[i * 3U + 1U] *= scale;
        current[i * 3U + 2U] *= scale;
      }
    }
  }

  // ---- Pass 2: edge-aware a-trous wavelet filter ----
  // 5x5 tent kernel [1 4 6 4 1]/16 per axis, stride doubling per level,
  // weighted by exp(-(color distance)^2 / (2 sigmaColor^2)).
  const f64 twoSigmaSq = 2.0 * options.sigmaColor * options.sigmaColor;
  std::vector<f64> next(current.size(), 0.0);
  for (u32 iteration = 0; iteration < options.iterations; ++iteration) {
    const i32 stride = 1 << iteration;
    static const f64 kernel[3] = {0.375, 0.25, 0.0625};  // 6/16, 4/16, 1/16 (center..edge)
    for (i32 y = 0; y < height; ++y) {
      for (i32 x = 0; x < width; ++x) {
        const usize centerIndex =
            (static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x)) * 3U;
        const f64 cr = current[centerIndex + 0U];
        const f64 cg = current[centerIndex + 1U];
        const f64 cb = current[centerIndex + 2U];
        f64 sumR = 0.0, sumG = 0.0, sumB = 0.0, sumW = 0.0;
        for (i32 dy = -2; dy <= 2; ++dy) {
          for (i32 dx = -2; dx <= 2; ++dx) {
            const i32 sx = x + dx * stride;
            const i32 sy = y + dy * stride;
            if (sx < 0 || sy < 0 || sx >= width || sy >= height) continue;
            const usize sampleIndex =
                (static_cast<usize>(sy) * static_cast<usize>(width) + static_cast<usize>(sx)) * 3U;
            const f64 dr = current[sampleIndex + 0U] - cr;
            const f64 dg = current[sampleIndex + 1U] - cg;
            const f64 db = current[sampleIndex + 2U] - cb;
            const f64 colorDistSq = dr * dr + dg * dg + db * db;
            const f64 spatial = kernel[std::abs(dx)] * kernel[std::abs(dy)];
            const f64 weight = spatial * std::exp(-colorDistSq / twoSigmaSq);
            sumR += current[sampleIndex + 0U] * weight;
            sumG += current[sampleIndex + 1U] * weight;
            sumB += current[sampleIndex + 2U] * weight;
            sumW += weight;
          }
        }
        const f64 inv = 1.0 / std::max(sumW, 1e-9);
        next[centerIndex + 0U] = sumR * inv;
        next[centerIndex + 1U] = sumG * inv;
        next[centerIndex + 2U] = sumB * inv;
      }
    }
    current.swap(next);
  }

  Image result;
  result.width = in.width;
  result.height = in.height;
  result.channels = 3;
  result.pixels.resize(pixelCount * 3U);
  for (usize i = 0; i < pixelCount * 3U; ++i) {
    const f64 clamped = std::min(std::max(current[i], 0.0), 1.0);
    result.pixels[i] = static_cast<u8>(clamped * 255.0 + 0.5);
  }
  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
