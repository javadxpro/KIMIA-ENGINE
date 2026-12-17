#include "kimia/EdgeSmooth.h"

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

f64 lumaOf(const u8* pixel) {
  return (77.0 * static_cast<f64>(pixel[0]) + 151.0 * static_cast<f64>(pixel[1]) +
          28.0 * static_cast<f64>(pixel[2])) /
         256.0;
}

}  // namespace

bool smoothEdges(const Image& input, const EdgeSmoothOptions& options,
                 usize maxOutputBytes, Image& out, std::string& error) {
  auto fail = [&error](const char* message) {
    error = message;
    return false;
  };
  const bool dimsOk = input.width > 0 && input.height > 0 &&
                      input.width <= 8192 && input.height <= 8192 &&
                      (input.channels == 3 || input.channels == 4);
  const usize limit = std::numeric_limits<usize>::max();
  const usize sw = static_cast<usize>(std::max(input.width, 0));
  const usize sh = static_cast<usize>(std::max(input.height, 0));
  const usize c = static_cast<usize>(std::max(input.channels, 0));
  if (!dimsOk || sw > limit / sh || sw * sh > limit / c) {
    return fail("input must be RGB/RGBA with dimensions 1..8192");
  }
  const usize bytes = sw * sh * c;
  if (input.pixels.size() != bytes) {
    return fail("input must be exactly width*height*channels bytes");
  }
  const f32 strength = options.strength;
  if (!(strength >= 0.0f && strength <= 1.0f)) {
    return fail("strength must be in 0..1");
  }
  if (maxOutputBytes < bytes || bytes > input.pixels.max_size()) {
    return fail("output exceeds byte budget");
  }

  Image result;
  result.width = input.width;
  result.height = input.height;
  result.channels = input.channels;
  try {
    result.pixels.resize(bytes);
  } catch (const std::bad_alloc&) {
    error = "output allocation failed";
    return false;
  } catch (const std::length_error&) {
    error = "output allocation is too large";
    return false;
  }

  const i32 width = input.width;
  const i32 height = input.height;
  const i32 channels = input.channels;
  const f64 w = static_cast<f64>(strength);
  const f64 threshold = static_cast<f64>(options.lumaThreshold);

  // Luma plane for edge detection.
  std::vector<f64> luma(static_cast<usize>(width) * static_cast<usize>(height));
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      luma[static_cast<usize>(y) * static_cast<usize>(width) +
           static_cast<usize>(x)] = lumaOf(input.at(x, y));
    }
  }
  auto lumaAt = [&](i32 x, i32 y) {
    return luma[static_cast<usize>(y) * static_cast<usize>(width) +
                static_cast<usize>(x)];
  };

  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      const i32 xw = std::min(x + 1, width - 1);
      const i32 xe = std::max(x - 1, 0);
      const i32 ys = std::min(y + 1, height - 1);
      const i32 yn = std::max(y - 1, 0);
      const f64 hx = lumaAt(xw, y) - lumaAt(xe, y);
      const f64 vy = lumaAt(x, ys) - lumaAt(x, yn);
      const f64 g = std::max(std::fabs(hx), std::fabs(vy));
      const u8* center = input.at(x, y);
      u8* dst = result.at(x, y);
      if (g <= threshold) {
        for (i32 channel = 0; channel < channels; ++channel) {
          dst[channel] = center[channel];
        }
        continue;
      }
      const bool horizontal = std::fabs(hx) >= std::fabs(vy);
      const i32 dx = horizontal ? 1 : 0;
      const i32 dy = horizontal ? 0 : 1;
      const u8* n1 = input.at(std::clamp(x - dx, 0, width - 1),
                              std::clamp(y - dy, 0, height - 1));
      const u8* n2 = input.at(std::clamp(x + dx, 0, width - 1),
                              std::clamp(y + dy, 0, height - 1));
      const f64 l1 = lumaOf(n1);
      const f64 l2 = lumaOf(n2);
      const u8* f = (l2 >= l1) ? n2 : n1;
      const u8* b = (l2 >= l1) ? n1 : n2;
      const f64 lmid = (l1 + l2) / 2.0;
      i32 corners = 0;
      for (i32 sy = -1; sy <= 1; sy += 2) {
        for (i32 sx = -1; sx <= 1; sx += 2) {
          const u8* corner = input.at(std::clamp(x + sx, 0, width - 1),
                                      std::clamp(y + sy, 0, height - 1));
          if (lumaOf(corner) > lmid) ++corners;
        }
      }
      const f64 coverage = static_cast<f64>(corners) / 4.0;
      for (i32 channel = 0; channel < channels; ++channel) {
        const f64 mixed = static_cast<f64>(b[channel]) * (1.0 - coverage) +
                          static_cast<f64>(f[channel]) * coverage;
        dst[channel] = clampToByte(static_cast<f64>(center[channel]) * (1.0 - w) +
                                   mixed * w);
      }
    }
  }

  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
