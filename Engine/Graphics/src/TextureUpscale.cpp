#include "kimia/TextureUpscale.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace kimia {
namespace {

constexpr f64 kPi = 3.14159265358979323846;
// The separable intermediate is f64; refuse configurations whose horizontal
// pass buffer would exceed this (512 MiB covers every legal output size up to
// roughly 8K RGBA).
constexpr usize kMaxIntermediateBytes = 512ull * 1024ull * 1024ull;

u8 clampToByte(f64 value) {
  return static_cast<u8>(std::lround(std::clamp(value, 0.0, 255.0)));
}

i32 kernelRadius(UpscaleFilter filter) {
  switch (filter) {
    case UpscaleFilter::Nearest: return 1;
    case UpscaleFilter::Bilinear: return 1;
    case UpscaleFilter::CatmullRom: return 2;
    case UpscaleFilter::Lanczos3: return 3;
  }
  return 1;
}

// K(j - u); the exact expressions the header documents (mirrored verbatim by
// the Python crosscheck reference).
f64 kernelWeight(UpscaleFilter filter, f64 d) {
  const f64 t = std::fabs(d);
  switch (filter) {
    case UpscaleFilter::Nearest:
      return d == 0.0 ? 1.0 : 0.0;
    case UpscaleFilter::Bilinear:
      return t < 1.0 ? 1.0 - t : 0.0;
    case UpscaleFilter::CatmullRom:
      if (t < 1.0) return (t * t) * (1.5 * t - 2.5) + 1.0;
      if (t < 2.0) return ((-0.5 * t + 2.5) * t - 4.0) * t + 2.0;
      return 0.0;
    case UpscaleFilter::Lanczos3: {
      if (t >= 3.0) return 0.0;
      f64 s1 = 1.0;
      if (d != 0.0) {
        const f64 pix = kPi * d;
        s1 = std::sin(pix) / pix;
      }
      const f64 q = d / 3.0;
      f64 s2 = 1.0;
      if (q != 0.0) {
        const f64 piq = kPi * q;
        s2 = std::sin(piq) / piq;
      }
      return s1 * s2;
    }
  }
  return 0.0;
}

// One axis of the filter: returns the interpolated value of `count` channels
// for the output coordinate `outCoord` of `outCount` mapped onto `inCount`
// source positions. `getTap(index, channel)` supplies filter-space samples.
template <typename TapFn>
bool filterAxis(UpscaleFilter filter, i32 inCount, i32 outCount, i32 outCoord,
                i32 channels, TapFn getTap, f64* out, std::string& error) {
  const f64 u = std::clamp((static_cast<f64>(outCoord) + 0.5) *
                                   static_cast<f64>(inCount) /
                                   static_cast<f64>(outCount) -
                               0.5,
                           0.0, static_cast<f64>(inCount - 1));
  if (filter == UpscaleFilter::Nearest) {
    const i32 j = std::clamp(static_cast<i32>(std::floor(u + 0.5)), 0, inCount - 1);
    for (i32 c = 0; c < channels; ++c) out[c] = getTap(j, c);
    return true;
  }
  const i32 radius = kernelRadius(filter);
  const i32 first = static_cast<i32>(std::floor(u)) - radius;
  const i32 last = static_cast<i32>(std::floor(u)) + radius;
  f64 sumW = 0.0;
  f64 sumV[4] = {0.0, 0.0, 0.0, 0.0};
  for (i32 j = first; j <= last; ++j) {
    const f64 weight = kernelWeight(filter, static_cast<f64>(j) - u);
    if (weight == 0.0) continue;
    sumW += weight;
    const i32 clamped = std::clamp(j, 0, inCount - 1);
    for (i32 c = 0; c < channels; ++c) sumV[c] += weight * getTap(clamped, c);
  }
  if (!(sumW > 0.0)) {
    error = "kernel weights vanished";
    return false;
  }
  for (i32 c = 0; c < channels; ++c) out[c] = sumV[c] / sumW;
  return true;
}

}  // namespace

bool upscaleTexture(const Image& input, i32 width, i32 height,
                    const TextureUpscaleOptions& options, usize maxOutputBytes,
                    Image& out, std::string& error) {
  const usize limit = std::numeric_limits<usize>::max();
  usize inputBytes = 0;
  usize outputBytes = 0;
  const bool dimsOk = input.width > 0 && input.height > 0 && width > 0 &&
                      height > 0 && input.width <= 8192 && input.height <= 8192 &&
                      width <= 8192 && height <= 8192 &&
                      (input.channels == 3 || input.channels == 4);
  const usize w = static_cast<usize>(std::max(width, 0));
  const usize h = static_cast<usize>(std::max(height, 0));
  const usize sw = static_cast<usize>(std::max(input.width, 0));
  const usize sh = static_cast<usize>(std::max(input.height, 0));
  const usize c = static_cast<usize>(std::max(input.channels, 0));
  const bool noOverflow = dimsOk && sw <= limit / sh && sw * sh <= limit / c &&
                          w <= limit / h && w * h <= limit / c;
  if (!dimsOk || !noOverflow) {
    error = "invalid RGB/RGBA input or output dimensions (1..8192)";
    return false;
  }
  inputBytes = sw * sh * c;
  outputBytes = w * h * c;
  if (input.pixels.size() != inputBytes) {
    error = "input must be exactly width*height*channels bytes";
    return false;
  }
  if (width < input.width || height < input.height) {
    error = "downscaling requested; use resizeImage or buildMipChain";
    return false;
  }
  if (outputBytes > maxOutputBytes || outputBytes > input.pixels.max_size()) {
    error = "output exceeds byte budget";
    return false;
  }
  const usize intermediateBytes = w * sh * c * sizeof(f64);
  const usize denominator = sh * c * sizeof(f64);
  if (denominator == 0 || w > kMaxIntermediateBytes / denominator ||
      intermediateBytes > kMaxIntermediateBytes) {
    error = "intermediate buffer would exceed 512 MiB";
    return false;
  }

  const bool srgb = options.colorSpace == ImageColorSpace::Srgb;
  const bool premultiplied = options.premultiplyAlpha && input.channels == 4;
  const i32 channels = input.channels;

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
  std::vector<f64> intermediate;
  try {
    intermediate.resize(w * sh * static_cast<usize>(channels));
  } catch (const std::bad_alloc&) {
    error = "intermediate allocation failed";
    return false;
  }

  // Tap conversion into filter space (0..255 scale, optionally premultiplied
  // and sRGB-decoded), matching the mip pipeline conventions.
  auto tapValue = [&](const u8* px, i32 channel) -> f64 {
    if (channel == 3) return static_cast<f64>(px[3]);
    f64 value =
        srgb ? srgbByteToLinear(px[channel]) * 255.0
             : static_cast<f64>(px[channel]);
    if (premultiplied) value = value * static_cast<f64>(px[3]) / 255.0;
    return value;
  };

  // Pass 1: horizontal (source rows x destination columns).
  for (i32 y = 0; y < input.height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      f64 pixel[4] = {0.0, 0.0, 0.0, 0.0};
      const bool ok = filterAxis(
          options.filter, input.width, width, x, channels,
          [&](i32 j, i32 ch) { return tapValue(input.at(j, y), ch); }, pixel,
          error);
      if (!ok) return false;
      f64* dst = &intermediate[(static_cast<usize>(y) * w +
                                static_cast<usize>(x)) *
                               static_cast<usize>(channels)];
      for (i32 ch = 0; ch < channels; ++ch) dst[ch] = pixel[ch];
    }
  }

  // Pass 2: vertical (destination rows), then convert out of filter space.
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      f64 pixel[4] = {0.0, 0.0, 0.0, 0.0};
      const bool ok = filterAxis(
          options.filter, input.height, height, y, channels,
          [&](i32 j, i32 ch) {
            return intermediate[(static_cast<usize>(j) * w +
                                 static_cast<usize>(x)) *
                                    static_cast<usize>(channels) +
                                static_cast<usize>(ch)];
          },
          pixel, error);
      if (!ok) return false;
      f64 alpha = 255.0;
      if (channels == 4) alpha = std::clamp(pixel[3], 0.0, 255.0);
      u8* dst = result.at(x, y);
      for (i32 ch = 0; ch < 3; ++ch) {
        f64 color = pixel[ch];
        if (premultiplied) color = alpha > 0.0 ? color * 255.0 / alpha : 0.0;
        dst[ch] = srgb ? linearToSrgbByte(color / 255.0) : clampToByte(color);
      }
      if (channels == 4) dst[3] = clampToByte(alpha);
    }
  }

  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
