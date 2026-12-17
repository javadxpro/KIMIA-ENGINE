#include "kimia/QualityEnhance.h"

#include <algorithm>
#include <cmath>

namespace kimia {
namespace {

f64 clamp01(f64 value) {
  return value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
}

f64 sample(const Image& image, i32 x, i32 y, i32 channel) {
  // Clamp-to-edge (the border rule this module documents).
  const i32 cx = std::max(0, std::min(x, image.width - 1));
  const i32 cy = std::max(0, std::min(y, image.height - 1));
  return static_cast<f64>(image.at(cx, cy)[channel]) / 255.0;
}

}  // namespace

f64 qualityEnhancePeak(f32 sharpness) {
  // FidelityFX CAS CasSetup: peak = -rcp(lerp(8, 5, saturate(sharpness))).
  if (!(sharpness >= 0.0f && sharpness <= 1.0f)) return 0.0;
  const f64 s = static_cast<f64>(sharpness);
  return -1.0 / (8.0 - 3.0 * s);
}

QualityEnhanceStatus enhanceQuality(const Image& input,
                                    const QualityEnhanceOptions& options,
                                    usize maxOutputBytes, Image& out,
                                    std::string& error) {
  auto fail = [&error](QualityEnhanceStatus status, const char* message) {
    error = message;
    return status;
  };
  if (input.isEmpty() || input.width > 8192 || input.height > 8192) {
    return fail(QualityEnhanceStatus::InvalidInput,
                "input must be non-empty with dimensions 1..8192");
  }
  if (input.channels != 3 && input.channels != 4) {
    return fail(QualityEnhanceStatus::InvalidInput,
                "input must be RGB (3) or RGBA (4) 8-bit");
  }
  const usize expected = static_cast<usize>(input.width) *
                         static_cast<usize>(input.height) *
                         static_cast<usize>(input.channels);
  if (input.pixels.size() != expected) {
    return fail(QualityEnhanceStatus::InvalidInput,
                "pixel buffer must be exactly width*height*channels bytes");
  }
  if (!(options.sharpness >= 0.0f && options.sharpness <= 1.0f)) {
    return fail(QualityEnhanceStatus::InvalidInput,
                "sharpness must be in 0..1");
  }
  if (maxOutputBytes < expected) {
    return fail(QualityEnhanceStatus::BudgetExceeded,
                "output budget too small for width*height*channels bytes");
  }

  Image result;
  result.width = input.width;
  result.height = input.height;
  result.channels = input.channels;
  result.pixels.resize(expected);

  const f64 peak = qualityEnhancePeak(options.sharpness);
  const i32 width = input.width;
  const i32 height = input.height;
  const i32 channels = input.channels;

  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      f64 cross[12];  // b, d, f, h packed per channel (see header diagram)
      f64 center[3];
      for (i32 channel = 0; channel < 3; ++channel) {
        cross[0 * 3 + channel] = sample(input, x, y - 1, channel);      // b
        cross[1 * 3 + channel] = sample(input, x - 1, y, channel);      // d
        cross[2 * 3 + channel] = sample(input, x + 1, y, channel);      // f
        cross[3 * 3 + channel] = sample(input, x, y + 1, channel);      // h
        center[channel] = sample(input, x, y, channel);                 // e
      }
      f64 amp[3];
      for (i32 channel = 0; channel < 3; ++channel) {
        f64 mn = center[channel];
        f64 mx = center[channel];
        for (i32 k = 0; k < 4; ++k) {
          mn = std::min(mn, cross[k * 3 + channel]);
          mx = std::max(mx, cross[k * 3 + channel]);
        }
        // Guard the degenerate all-zero window (the limit of the formula is 0).
        amp[channel] =
            mx == 0.0 ? 0.0
                      : std::sqrt(clamp01(std::min(mn, 1.0 - mx) / mx));
      }
      // Default FidelityFX CAS variant: one shared weight from green.
      const f64 weight = amp[1] * peak;
      const f64 denominator = 1.0 + 4.0 * weight;
      u8* dst = result.at(x, y);
      for (i32 channel = 0; channel < 3; ++channel) {
        f64 sum = 0.0;
        for (i32 k = 0; k < 4; ++k) sum += cross[k * 3 + channel];
        const f64 value = clamp01((sum * weight + center[channel]) / denominator);
        dst[channel] = static_cast<u8>(std::floor(value * 255.0 + 0.5));
      }
      if (channels == 4) {
        dst[3] = input.at(x, y)[3];
      }
    }
  }

  out = std::move(result);
  error.clear();
  return QualityEnhanceStatus::Success;
}

}  // namespace kimia
