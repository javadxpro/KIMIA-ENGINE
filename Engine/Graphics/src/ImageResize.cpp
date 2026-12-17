#include <kimia/ImageResize.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace kimia {
namespace {

bool byteCount(i32 width, i32 height, i32 channels, usize& count) {
  if (width <= 0 || height <= 0 || (channels != 3 && channels != 4)) return false;
  const usize w = static_cast<usize>(width);
  const usize h = static_cast<usize>(height);
  const usize c = static_cast<usize>(channels);
  const usize limit = std::numeric_limits<usize>::max();
  if (w > limit / h || w * h > limit / c) return false;
  count = w * h * c;
  return true;
}

}  // namespace

bool enlargeImageBilinear(const Image& input, i32 width, i32 height, usize maxOutputBytes,
                          Image& out, std::string& error) {
  usize inputBytes = 0;
  usize outputBytes = 0;
  if (!byteCount(input.width, input.height, input.channels, inputBytes) || input.pixels.size() != inputBytes) {
    error = "invalid RGB/RGBA input image";
    return false;
  }
  if (width < input.width || height < input.height || !byteCount(width, height, input.channels, outputBytes)) {
    error = "invalid output size or downscaling requested";
    return false;
  }
  if (outputBytes > maxOutputBytes || outputBytes > input.pixels.max_size()) {
    error = "output exceeds byte budget";
    return false;
  }
  Image result;
  result.width = width;
  result.height = height;
  result.channels = input.channels;
  try {
    result.pixels.resize(outputBytes);
  } catch (const std::bad_alloc&) {
    error = "output allocation failed";
    return false;
  } catch (const std::length_error&) {
    error = "output allocation is too large";
    return false;
  }
  for (i32 y = 0; y < height; ++y) {
    const f64 sy = std::clamp((static_cast<f64>(y) + 0.5) * static_cast<f64>(input.height) /
                                  static_cast<f64>(height) - 0.5,
                              0.0, static_cast<f64>(input.height - 1));
    const i32 y0 = static_cast<i32>(sy);
    const i32 y1 = std::min(y0 + 1, input.height - 1);
    const f64 fy = sy - static_cast<f64>(y0);
    for (i32 x = 0; x < width; ++x) {
      const f64 sx = std::clamp((static_cast<f64>(x) + 0.5) * static_cast<f64>(input.width) /
                                    static_cast<f64>(width) - 0.5,
                                0.0, static_cast<f64>(input.width - 1));
      const i32 x0 = static_cast<i32>(sx);
      const i32 x1 = std::min(x0 + 1, input.width - 1);
      const f64 fx = sx - static_cast<f64>(x0);
      const u8* p00 = input.at(x0, y0);
      const u8* p10 = input.at(x1, y0);
      const u8* p01 = input.at(x0, y1);
      const u8* p11 = input.at(x1, y1);
      u8* dst = result.at(x, y);
      for (i32 c = 0; c < input.channels; ++c) {
        const f64 a = static_cast<f64>(p00[c]) * (1.0 - fx) + static_cast<f64>(p10[c]) * fx;
        const f64 b = static_cast<f64>(p01[c]) * (1.0 - fx) + static_cast<f64>(p11[c]) * fx;
        dst[c] = static_cast<u8>(std::lround(a * (1.0 - fy) + b * fy));
      }
    }
  }
  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
