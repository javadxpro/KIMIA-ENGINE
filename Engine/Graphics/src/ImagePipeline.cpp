#include <kimia/ImagePipeline.h>

#include <kimia/Astc.h>
#include <kimia/Bc1.h>
#include <kimia/Bc7.h>
#include <kimia/Etc2.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <stdexcept>

namespace kimia {

// ---------------------------------------------------------------------------
// IEC 61966-2-1 sRGB transfer functions (piecewise, exact thresholds).
// ---------------------------------------------------------------------------

f64 srgbByteToLinear(u8 value) {
  constexpr f64 kEncodedThreshold = 0.04045;
  const f64 c = static_cast<f64>(value) / 255.0;
  return c <= kEncodedThreshold ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

u8 linearToSrgbByte(f64 linear) {
  constexpr f64 kLinearThreshold = 0.0031308;
  const f64 clamped = std::clamp(linear, 0.0, 1.0);
  const f64 c = clamped <= kLinearThreshold ? clamped * 12.92
                                            : 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
  return static_cast<u8>(std::lround(std::clamp(c * 255.0, 0.0, 255.0)));
}

namespace {

bool shapeOk(const Image& image) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192)
    return false;
  if (image.channels != 3 && image.channels != 4) return false;
  return image.pixels.size() == static_cast<usize>(image.width) *
                                    static_cast<usize>(image.height) *
                                    static_cast<usize>(image.channels);
}

u8 clampToByte(f64 value) {
  return static_cast<u8>(std::lround(std::clamp(value, 0.0, 255.0)));
}

// ---------------------------------------------------------------------------
// Per-axis filter taps.
// ---------------------------------------------------------------------------

// Enlarging/equal axes use the two-tap pixel-centre bilinear with clamped
// position — the exact formulas and pair order of enlargeImageBilinear — so a
// pure enlargement is bit-exact with it. Reducing axes use a pixel-centre tent
// (triangle) of radius source/target with edge-replicated (clamped) indices
// and normalized weights. Tap order is the generate order and is never
// merged, so floating accumulation order is stable across runs.
struct AxisTaps {
  std::vector<i32> index;
  std::vector<f64> weight;
  // Tap range of each output coordinate: coordinate x uses
  // [begin[x], end[x]) in index/weight.
  std::vector<usize> begin;
  std::vector<usize> end;
};

AxisTaps makeAxisTaps(i32 source, i32 target) {
  AxisTaps taps;
  const f64 sw = static_cast<f64>(source);
  const f64 dw = static_cast<f64>(target);
  taps.begin.reserve(static_cast<usize>(target));
  taps.end.reserve(static_cast<usize>(target));
  if (dw >= sw) {
    for (i32 x = 0; x < target; ++x) {
      const f64 sx = std::clamp((static_cast<f64>(x) + 0.5) * sw / dw - 0.5, 0.0, sw - 1.0);
      const i32 x0 = static_cast<i32>(sx);
      const i32 x1 = std::min(x0 + 1, source - 1);
      const f64 fx = sx - static_cast<f64>(x0);
      taps.begin.push_back(taps.index.size());
      taps.index.push_back(x0);
      taps.weight.push_back(1.0 - fx);
      taps.index.push_back(x1);
      taps.weight.push_back(fx);
      taps.end.push_back(taps.index.size());
    }
    return taps;
  }
  const f64 radius = sw / dw;
  for (i32 x = 0; x < target; ++x) {
    const f64 sx = (static_cast<f64>(x) + 0.5) * sw / dw - 0.5;
    const i32 first = std::max(0, static_cast<i32>(std::ceil(sx - radius)));
    const i32 last = std::min(source - 1, static_cast<i32>(std::floor(sx + radius)));
    taps.begin.push_back(taps.index.size());
    f64 sum = 0.0;
    for (i32 i = first; i <= last; ++i) {
      const f64 w = std::max(0.0, 1.0 - std::abs(static_cast<f64>(i) - sx) / radius);
      if (w > 0.0) {
        taps.index.push_back(i);
        taps.weight.push_back(w);
        sum += w;
      }
    }
    if (taps.index.size() == taps.begin.back() || sum <= 0.0) {  // degenerate: nearest texel
      taps.index.push_back(std::clamp(static_cast<i32>(std::lround(sx)), 0, source - 1));
      taps.weight.push_back(1.0);
      taps.end.push_back(taps.index.size());
      continue;
    }
    for (usize i = taps.begin.back(); i < taps.weight.size(); ++i) taps.weight[i] /= sum;
    taps.end.push_back(taps.index.size());
  }
  return taps;
}

// Exact-ratio box footprint (the rule the ETC2/BC7 mip chains document),
// generalized to any shrink ratio: cell (x, y) averages [x0, x1) x [y0, y1)
// with x0 = x*sw/dw ... x1 = (x+1)*sw/dw — no source texel is ever dropped.
struct BoxFootprint {
  std::vector<i32> x0, x1, y0, y1;
  std::vector<u32> count;
};

BoxFootprint makeBoxFootprint(i32 sourceWidth, i32 sourceHeight, i32 targetWidth,
                              i32 targetHeight) {
  BoxFootprint fp;
  const usize cells = static_cast<usize>(targetWidth) * static_cast<usize>(targetHeight);
  fp.x0.resize(cells);
  fp.x1.resize(cells);
  fp.y0.resize(cells);
  fp.y1.resize(cells);
  fp.count.resize(cells);
  for (i32 y = 0; y < targetHeight; ++y) {
    for (i32 x = 0; x < targetWidth; ++x) {
      const usize cell = static_cast<usize>(y) * static_cast<usize>(targetWidth) +
                         static_cast<usize>(x);
      fp.x0[cell] = x * sourceWidth / targetWidth;
      fp.x1[cell] = (x + 1) * sourceWidth / targetWidth;
      fp.y0[cell] = y * sourceHeight / targetHeight;
      fp.y1[cell] = (y + 1) * sourceHeight / targetHeight;
      fp.count[cell] = static_cast<u32>((fp.x1[cell] - fp.x0[cell]) * (fp.y1[cell] - fp.y0[cell]));
    }
  }
  return fp;
}

// Byte-wise integer box: (sum + count/2)/count per channel — bit-exact with
// the Etc2/Bc7 chain downsample for the default options.
bool boxFilterInteger(const Image& input, const BoxFootprint& fp, i32 width, i32 height,
                      usize maxOutputBytes, Image& out, std::string& error) {
  const usize channels = static_cast<usize>(input.channels);
  const usize outputBytes = static_cast<usize>(width) * static_cast<usize>(height) * channels;
  if (outputBytes > maxOutputBytes) {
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
  const usize sourceWidth = static_cast<usize>(input.width);
  for (usize cell = 0; cell < fp.count.size(); ++cell) {
    u8* dst = result.at(static_cast<i32>(cell % static_cast<usize>(width)),
                        static_cast<i32>(cell / static_cast<usize>(width)));
    for (usize c = 0; c < channels; ++c) {
      u32 sum = 0U;
      for (i32 sy = fp.y0[cell]; sy < fp.y1[cell]; ++sy) {
        const u8* row = input.pixels.data() +
                        (static_cast<usize>(sy) * sourceWidth + static_cast<usize>(fp.x0[cell])) *
                            channels + c;
        for (i32 sx = fp.x0[cell]; sx < fp.x1[cell]; ++sx) {
          sum += *row;
          row += channels;
        }
      }
      dst[c] = static_cast<u8>((sum + fp.count[cell] / 2U) / fp.count[cell]);
    }
  }
  out = std::move(result);
  return true;
}

// Box with the sRGB / premultiplied-alpha handling: colour channels are
// converted (and premultiplied) before averaging and converted back after;
// alpha is linear and averaged raw. Units: color is kept in 0..255 scale
// (sRGB values converted to linear light scaled by 255); premultiplied color
// is stored times (alpha/255).
bool boxFilterTransformed(const Image& input, const BoxFootprint& fp, i32 width, i32 height,
                          const ResizeOptions& options, usize maxOutputBytes, Image& out,
                          std::string& error) {
  const usize channels = static_cast<usize>(input.channels);
  const usize outputBytes = static_cast<usize>(width) * static_cast<usize>(height) * channels;
  if (outputBytes > maxOutputBytes) {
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
  const bool srgb = options.colorSpace == ImageColorSpace::Srgb;
  const bool premultiplied = options.premultiplyAlpha && channels == 4U;
  const usize sourceWidth = static_cast<usize>(input.width);
  for (usize cell = 0; cell < fp.count.size(); ++cell) {
    u8* dst = result.at(static_cast<i32>(cell % static_cast<usize>(width)),
                        static_cast<i32>(cell / static_cast<usize>(width)));
    f64 acc[4] = {0.0, 0.0, 0.0, 0.0};
    for (i32 sy = fp.y0[cell]; sy < fp.y1[cell]; ++sy) {
      for (i32 sx = fp.x0[cell]; sx < fp.x1[cell]; ++sx) {
        const u8* pixel = input.pixels.data() +
                          (static_cast<usize>(sy) * sourceWidth + static_cast<usize>(sx)) * channels;
        const f64 alpha = channels == 4U ? static_cast<f64>(pixel[3]) : 255.0;
        for (usize c = 0; c < 3U; ++c) {
          f64 value = srgb ? srgbByteToLinear(pixel[c]) * 255.0 : static_cast<f64>(pixel[c]);
          if (premultiplied) value = value * alpha / 255.0;
          acc[c] += value;
        }
        if (channels == 4U) acc[3] += alpha;
      }
    }
    const f64 count = static_cast<f64>(fp.count[cell]);
    if (premultiplied) {
      const f64 alpha = std::clamp(acc[3] / count, 0.0, 255.0);
      dst[3] = clampToByte(alpha);
      for (usize c = 0; c < 3U; ++c) {
        f64 color = alpha > 0.0 ? (acc[c] / count) * 255.0 / alpha : 0.0;
        if (srgb) {
          dst[c] = linearToSrgbByte(color / 255.0);
        } else {
          dst[c] = clampToByte(color);
        }
      }
    } else {
      for (usize c = 0; c < 3U; ++c) {
        const f64 mean = acc[c] / count;
        dst[c] = srgb ? linearToSrgbByte(mean / 255.0) : clampToByte(mean);
      }
      if (channels == 4U) dst[3] = clampToByte(acc[3] / count);
    }
  }
  out = std::move(result);
  return true;
}

// Separable triangle/bilinear resize (see makeAxisTaps). The accumulation is
// x-combine per y tap, then y-combine, then one lround — the same expression
// order as enlargeImageBilinear, so the pure-enlarge case is bit-exact.
bool resizeWithTaps(const Image& input, i32 width, i32 height, const AxisTaps& xAxis,
                    const AxisTaps& yAxis, const ResizeOptions& options, usize maxOutputBytes,
                    Image& out, std::string& error) {
  const usize channels = static_cast<usize>(input.channels);
  const usize outputBytes = static_cast<usize>(width) * static_cast<usize>(height) * channels;
  if (outputBytes > maxOutputBytes) {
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
  const bool srgb = options.colorSpace == ImageColorSpace::Srgb;
  const bool premultiplied = options.premultiplyAlpha && channels == 4U;
  usize maxYTaps = 0U;
  for (i32 y = 0; y < height; ++y)
    maxYTaps = std::max(maxYTaps, yAxis.end[static_cast<usize>(y)] -
                                      yAxis.begin[static_cast<usize>(y)]);
  std::vector<f64> rowAcc(maxYTaps * channels, 0.0);
  for (i32 y = 0; y < height; ++y) {
    const usize yFirst = yAxis.begin[static_cast<usize>(y)];
    const usize yLast = yAxis.end[static_cast<usize>(y)];
    const usize yTaps = yLast - yFirst;
    for (i32 x = 0; x < width; ++x) {
      const usize xFirst = xAxis.begin[static_cast<usize>(x)];
      const usize xLast = xAxis.end[static_cast<usize>(x)];
      std::fill(rowAcc.begin(), rowAcc.begin() + static_cast<std::ptrdiff_t>(yTaps * channels),
                0.0);
      for (usize iy = yFirst; iy < yLast; ++iy) {
        const u8* srcRow = input.pixels.data() +
                           static_cast<usize>(yAxis.index[iy]) *
                               static_cast<usize>(input.width) * channels;
        f64* row = rowAcc.data() + (iy - yFirst) * channels;
        for (usize ix = xFirst; ix < xLast; ++ix) {
          const u8* pixel = srcRow + static_cast<usize>(xAxis.index[ix]) * channels;
          const f64 w = xAxis.weight[ix];
          const f64 alpha = channels == 4U ? static_cast<f64>(pixel[3]) : 255.0;
          for (usize c = 0; c < 3U; ++c) {
            f64 value = srgb ? srgbByteToLinear(pixel[c]) * 255.0 : static_cast<f64>(pixel[c]);
            if (premultiplied) value = value * alpha / 255.0;
            row[c] += w * value;
          }
          if (channels == 4U) row[3] += w * alpha;
        }
      }
      f64 finalAcc[4] = {0.0, 0.0, 0.0, 0.0};
      for (usize c = 0; c < channels; ++c) {
        f64 value = 0.0;
        for (usize iy = yFirst; iy < yLast; ++iy)
          value += yAxis.weight[iy] * rowAcc[(iy - yFirst) * channels + c];
        finalAcc[c] = value;
      }
      u8* dst = result.at(x, y);
      if (premultiplied) {
        const f64 alpha = std::clamp(finalAcc[3], 0.0, 255.0);
        dst[3] = clampToByte(alpha);
        for (usize c = 0; c < 3U; ++c) {
          f64 color = alpha > 0.0 ? finalAcc[c] * 255.0 / alpha : 0.0;
          dst[c] = srgb ? linearToSrgbByte(color / 255.0) : clampToByte(color);
        }
      } else {
        for (usize c = 0; c < 3U; ++c) {
          dst[c] = srgb ? linearToSrgbByte(finalAcc[c] / 255.0) : clampToByte(finalAcc[c]);
        }
        if (channels == 4U) dst[3] = clampToByte(finalAcc[3]);
      }
    }
  }
  out = std::move(result);
  return true;
}

// Normal-map downsample: decode RGB as unit-vector components (v/127.5 - 1),
// exact-ratio box average, renormalize (optionally reconstruct Z), encode
// back. Alpha (if any) is coverage: averaged with the byte box.
bool downsampleNormal(const Image& input, const BoxFootprint& fp, i32 width, i32 height,
                      const MipChainOptions& options, usize maxOutputBytes, Image& out,
                      std::string& error) {
  const usize channels = static_cast<usize>(input.channels);
  const usize outputBytes = static_cast<usize>(width) * static_cast<usize>(height) * channels;
  if (outputBytes > maxOutputBytes) {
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
  const usize sourceWidth = static_cast<usize>(input.width);
  for (usize cell = 0; cell < fp.count.size(); ++cell) {
    u8* dst = result.at(static_cast<i32>(cell % static_cast<usize>(width)),
                        static_cast<i32>(cell / static_cast<usize>(width)));
    f64 vector[3] = {0.0, 0.0, 0.0};
    u32 alphaSum = 0U;
    for (i32 sy = fp.y0[cell]; sy < fp.y1[cell]; ++sy) {
      for (i32 sx = fp.x0[cell]; sx < fp.x1[cell]; ++sx) {
        const u8* pixel = input.pixels.data() +
                          (static_cast<usize>(sy) * sourceWidth + static_cast<usize>(sx)) * channels;
        for (usize c = 0; c < 3U; ++c)
          vector[c] += static_cast<f64>(pixel[c]) / 127.5 - 1.0;
        if (channels == 4U) alphaSum += pixel[3];
      }
    }
    const f64 count = static_cast<f64>(fp.count[cell]);
    for (usize c = 0; c < 3U; ++c) vector[c] /= count;
    if (options.reconstructNormalZ) {
      const f64 xy = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1]);
      if (xy > 1.0) {
        vector[0] /= xy;
        vector[1] /= xy;
        vector[2] = 0.0;
      } else {
        vector[2] = std::sqrt(std::max(0.0, 1.0 - xy * xy));
      }
    }
    const f64 length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] +
                                 vector[2] * vector[2]);
    if (length > 1e-12) {
      for (usize c = 0; c < 3U; ++c) vector[c] /= length;
    } else {
      vector[0] = 0.0;
      vector[1] = 0.0;
      vector[2] = 1.0;
    }
    for (usize c = 0; c < 3U; ++c)
      dst[c] = clampToByte((vector[c] * 0.5 + 0.5) * 255.0);
    if (channels == 4U)
      dst[3] = static_cast<u8>((alphaSum + fp.count[cell] / 2U) / fp.count[cell]);
  }
  out = std::move(result);
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// resizeImage
// ---------------------------------------------------------------------------

bool resizeImage(const Image& input, i32 width, i32 height, ResizeFilter filter,
                 const ResizeOptions& options, usize maxOutputBytes, Image& out,
                 std::string& error) {
  if (!shapeOk(input)) {
    error = "invalid RGB/RGBA input image";
    return false;
  }
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
    error = "invalid output size";
    return false;
  }
  if (options.premultiplyAlpha && input.channels != 4) {
    error = "premultiplyAlpha requires an RGBA input";
    return false;
  }
  Image result;
  bool ok = false;
  if (filter == ResizeFilter::BoxExact) {
    if (width > input.width || height > input.height) {
      error = "BoxExact cannot enlarge (use Triangle)";
      return false;
    }
    const BoxFootprint fp = makeBoxFootprint(input.width, input.height, width, height);
    if (options.colorSpace == ImageColorSpace::Linear && !options.premultiplyAlpha) {
      ok = boxFilterInteger(input, fp, width, height, maxOutputBytes, result, error);
    } else {
      ok = boxFilterTransformed(input, fp, width, height, options, maxOutputBytes, result, error);
    }
  } else {
    const AxisTaps xAxis = makeAxisTaps(input.width, width);
    const AxisTaps yAxis = makeAxisTaps(input.height, height);
    ok = resizeWithTaps(input, width, height, xAxis, yAxis, options, maxOutputBytes, result, error);
  }
  if (!ok) return false;  // `out` untouched
  out = std::move(result);
  return true;
}

// ---------------------------------------------------------------------------
// buildMipChain
// ---------------------------------------------------------------------------

bool buildMipChain(const Image& base, const MipChainOptions& options, usize maxOutputBytes,
                   std::vector<Image>& out, std::string& error) {
  if (!shapeOk(base)) {
    error = "invalid RGB/RGBA base image";
    return false;
  }
  if (options.premultiplyAlpha && base.channels != 4) {
    error = "premultiplyAlpha requires an RGBA base image";
    return false;
  }
  if (options.content == ImageContentKind::NormalMap &&
      (options.premultiplyAlpha || options.colorSpace == ImageColorSpace::Srgb)) {
    error = "normal maps are linear vector data: premultiplyAlpha/Srgb do not apply";
    return false;
  }
  std::vector<Image> chain;
  usize totalBytes = 0U;
  try {
    chain.push_back(base);
    totalBytes += base.pixels.size();
    if (totalBytes > maxOutputBytes) {
      error = "chain exceeds byte budget";
      return false;
    }
    Image level = base;
    while (level.width > 1 || level.height > 1) {
      const i32 nextWidth = std::max(1, level.width / 2);
      const i32 nextHeight = std::max(1, level.height / 2);
      const BoxFootprint fp = makeBoxFootprint(level.width, level.height, nextWidth, nextHeight);
      Image next;
      bool ok = false;
      if (options.content == ImageContentKind::NormalMap) {
        ok = downsampleNormal(level, fp, nextWidth, nextHeight, options, maxOutputBytes, next,
                              error);
      } else if (options.colorSpace == ImageColorSpace::Linear && !options.premultiplyAlpha) {
        ok = boxFilterInteger(level, fp, nextWidth, nextHeight, maxOutputBytes, next, error);
      } else {
        ResizeOptions resizeOptions;
        resizeOptions.colorSpace = options.colorSpace;
        resizeOptions.premultiplyAlpha = options.premultiplyAlpha;
        ok = boxFilterTransformed(level, fp, nextWidth, nextHeight, resizeOptions, maxOutputBytes,
                                  next, error);
      }
      if (!ok) return false;
      totalBytes += next.pixels.size();
      if (totalBytes > maxOutputBytes) {
        error = "chain exceeds byte budget";
        return false;
      }
      chain.push_back(std::move(next));
      level = chain.back();
    }
  } catch (const std::bad_alloc&) {
    error = "chain allocation failed";
    return false;
  } catch (const std::length_error&) {
    error = "chain allocation is too large";
    return false;
  }
  out = std::move(chain);
  return true;
}

// ---------------------------------------------------------------------------
// encodeTextureLevels
// ---------------------------------------------------------------------------

namespace {

template <typename Status>
PipelineEncodeStatus mapStatus(Status status) {
  if (status == Status::Success) return PipelineEncodeStatus::Success;
  if (status == Status::BudgetExceeded) return PipelineEncodeStatus::BudgetExceeded;
  if (status == Status::QualityRejected) return PipelineEncodeStatus::QualityRejected;
  return PipelineEncodeStatus::InvalidInput;  // InvalidInput / NotOpaque / NoEncodableMode
}

// Bc1/Bc7/Etc2 also report AllocationFailure (AstcStatus has no such value).
inline PipelineEncodeStatus mapStatus(Bc1Status status) {
  return status == Bc1Status::AllocationFailure ? PipelineEncodeStatus::AllocationFailure
                                                : mapStatus<Bc1Status>(status);
}
inline PipelineEncodeStatus mapStatus(Bc7Status status) {
  return status == Bc7Status::AllocationFailure ? PipelineEncodeStatus::AllocationFailure
                                                : mapStatus<Bc7Status>(status);
}
inline PipelineEncodeStatus mapStatus(Etc2Status status) {
  return status == Etc2Status::AllocationFailure ? PipelineEncodeStatus::AllocationFailure
                                                 : mapStatus<Etc2Status>(status);
}

}  // namespace

PipelineEncodeStatus encodeTextureLevels(const std::vector<Image>& levels, UploadFormat format,
                                         const LevelEncodeOptions& options, UploadPlan& out) {
  // Validation (transactional: `out` is only replaced on Success).
  if (levels.empty()) return PipelineEncodeStatus::InvalidInput;
  if (format == UploadFormat::Etc2Rgba) return PipelineEncodeStatus::InvalidInput;
  if (options.needsAlpha && (format == UploadFormat::Bc1Rgb || format == UploadFormat::Etc2Rgb))
    return PipelineEncodeStatus::InvalidInput;
  for (const Image& level : levels) {
    if (!shapeOk(level)) return PipelineEncodeStatus::InvalidInput;
    if (!options.needsAlpha && imageHasTransparency(level))
      return PipelineEncodeStatus::InvalidInput;
  }

  UploadPlan plan;
  usize totalBytes = 0U;
  for (usize i = 0; i < levels.size(); ++i) {
    const Image& level = levels[i];
    UploadMipLevel entry;
    entry.width = level.width;
    entry.height = level.height;
    entry.offset = plan.bytes.size();
    switch (format) {
      case UploadFormat::Rgba8Unorm: {
        entry.size = level.pixels.size();
        plan.bytes.insert(plan.bytes.end(), level.pixels.begin(), level.pixels.end());
        if (i == 0) {
          plan.meanSquaredError = 0.0;
          plan.maximumChannelError = 0U;
        }
        break;
      }
      case UploadFormat::Bc1Rgb: {
        Bc1Options encodeOptions;
        encodeOptions.maxOutputBytes = options.maxOutputBytes;
        encodeOptions.maxMeanSquaredError = options.maxMeanSquaredError;
        encodeOptions.maxChannelError = options.maxChannelError;
        Bc1Image encoded;
        Bc1Quality quality;
        const Bc1Status status = encodeBc1Opaque(level, encodeOptions, encoded, quality);
        if (status != Bc1Status::Success) return mapStatus(status);
        entry.size = encoded.blocks.size();
        plan.bytes.insert(plan.bytes.end(), encoded.blocks.begin(), encoded.blocks.end());
        if (i == 0) {
          plan.meanSquaredError = quality.meanSquaredError;
          plan.maximumChannelError = quality.maximumChannelError;
        }
        break;
      }
      case UploadFormat::Bc7Rgba: {
        Bc7Options encodeOptions;
        encodeOptions.maxOutputBytes = options.maxOutputBytes;
        encodeOptions.maxMeanSquaredError = options.maxMeanSquaredError;
        encodeOptions.maxChannelError = options.maxChannelError;
        Bc7Image encoded;
        Bc7Quality quality;
        const Bc7Status status = options.needsAlpha ? encodeBc7Rgba(level, encodeOptions, encoded, quality)
                                                    : encodeBc7Rgb(level, encodeOptions, encoded, quality);
        if (status != Bc7Status::Success) return mapStatus(status);
        entry.size = encoded.blocks.size();
        plan.bytes.insert(plan.bytes.end(), encoded.blocks.begin(), encoded.blocks.end());
        if (i == 0) {
          plan.meanSquaredError = quality.meanSquaredError;
          plan.maximumChannelError = quality.maximumChannelError;
        }
        break;
      }
      case UploadFormat::Etc2Rgb: {
        Etc2Options encodeOptions;
        encodeOptions.maxOutputBytes = options.maxOutputBytes;
        encodeOptions.maxMeanSquaredError = options.maxMeanSquaredError;
        encodeOptions.maxChannelError = options.maxChannelError;
        Etc2Image encoded;
        Etc2Quality quality;
        const Etc2Status status = encodeEtc2Rgb(level, encodeOptions, encoded, quality);
        if (status != Etc2Status::Success) return mapStatus(status);
        entry.size = encoded.blocks.size();
        plan.bytes.insert(plan.bytes.end(), encoded.blocks.begin(), encoded.blocks.end());
        if (i == 0) {
          plan.meanSquaredError = quality.meanSquaredError;
          plan.maximumChannelError = quality.maximumChannelError;
        }
        break;
      }
      case UploadFormat::AstcLdr4x4: {
        AstcOptions encodeOptions;
        encodeOptions.maxOutputBytes = options.maxOutputBytes;
        encodeOptions.maxMeanSquaredError = options.maxMeanSquaredError;
        encodeOptions.maxChannelError = options.maxChannelError;
        AstcImage encoded;
        AstcQuality quality;
        const AstcStatus status = options.needsAlpha
                                      ? encodeAstcRgba(level, encodeOptions, encoded, quality)
                                      : encodeAstcRgb(level, encodeOptions, encoded, quality);
        if (status != AstcStatus::Success) return mapStatus(status);
        entry.size = encoded.blocks.size();
        plan.bytes.insert(plan.bytes.end(), encoded.blocks.begin(), encoded.blocks.end());
        if (i == 0) {
          plan.meanSquaredError = quality.meanSquaredError;
          plan.maximumChannelError = quality.maximumChannelError;
        }
        break;
      }
      case UploadFormat::Etc2Rgba:
        return PipelineEncodeStatus::InvalidInput;
    }
    totalBytes += entry.size;
    if (totalBytes > options.maxOutputBytes) return PipelineEncodeStatus::BudgetExceeded;
    plan.levels.push_back(entry);
  }
  plan.format = format;
  plan.requested = format;
  plan.fallbackReason = nullptr;
  out = std::move(plan);
  return PipelineEncodeStatus::Success;
}

}  // namespace kimia
