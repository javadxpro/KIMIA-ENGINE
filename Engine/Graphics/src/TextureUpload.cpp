#include <kimia/TextureUpload.h>

#include <kimia/Astc.h>
#include <kimia/Bc1.h>
#include <kimia/Bc7.h>
#include <kimia/Etc2.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kimia {

namespace {

constexpr f64 kMeasureOnlyMse = 1e9;
constexpr u8 kMeasureOnlyChannel = 255U;

// Quality-first fallback chain (documented in the header): ASTC 4x4 (8bpp,
// most flexible), BC7 (8bpp), ETC2 RGB (4bpp, five modes), BC1 (4bpp),
// uncompressed. The alpha chain drops ETC2 RGB (the engine's ETC2 encoder is
// RGB-only) and BC1 (one-bit alpha semantics).
const UploadFormat kOpaqueChain[5] = {
    UploadFormat::AstcLdr4x4, UploadFormat::Etc2Rgb, UploadFormat::Bc7Rgba,
    UploadFormat::Bc1Rgb, UploadFormat::Rgba8Unorm,
};
const UploadFormat kAlphaChain[3] = {
    UploadFormat::AstcLdr4x4,
    UploadFormat::Bc7Rgba,
    UploadFormat::Rgba8Unorm,
};

Image boxDownsampleExact(const Image& source) {
  // Byte-wise box average over the exact [x*w/dw, (x+1)*w/dw) footprint (the
  // rule the ETC2 mip chain documents), per-channel rounding.
  const usize width = static_cast<usize>(source.width);
  const usize height = static_cast<usize>(source.height);
  const usize channels = static_cast<usize>(source.channels);
  const usize targetWidth = std::max<usize>(1, width / 2U);
  const usize targetHeight = std::max<usize>(1, height / 2U);
  Image next;
  next.width = static_cast<i32>(targetWidth);
  next.height = static_cast<i32>(targetHeight);
  next.channels = source.channels;
  next.pixels.assign(targetWidth * targetHeight * channels, 0U);
  for (usize y = 0; y < targetHeight; ++y) {
    const usize y0 = y * height / targetHeight;
    const usize y1 = std::max(y0 + 1U, (y + 1U) * height / targetHeight);
    for (usize x = 0; x < targetWidth; ++x) {
      const usize x0 = x * width / targetWidth;
      const usize x1 = std::max(x0 + 1U, (x + 1U) * width / targetWidth);
      for (usize c = 0; c < channels; ++c) {
        u32 sum = 0U;
        usize count = 0U;
        for (usize sy = y0; sy < std::min(height, y1); ++sy) {
          for (usize sx = x0; sx < std::min(width, x1); ++sx) {
            sum += source.pixels[(sy * width + sx) * channels + c];
            ++count;
          }
        }
        next.pixels[(y * targetWidth + x) * channels + c] =
            static_cast<u8>((sum + count / 2U) / count);
      }
    }
  }
  return next;
}

// Copies the encoder-produced blocks into the flattened payload.
template <typename Level>
void appendLevels(const std::vector<Level>& levels, std::vector<u8>& bytes,
                  std::vector<UploadMipLevel>& out) {
  for (const Level& level : levels) {
    UploadMipLevel entry;
    entry.width = level.width;
    entry.height = level.height;
    entry.offset = bytes.size();
    entry.size = level.blocks.size();
    bytes.insert(bytes.end(), level.blocks.begin(), level.blocks.end());
    out.push_back(entry);
  }
}

struct EncodeOutcome {
  bool produced = false;
  bool skip = false;          // try the next chain entry
  const char* skipReason = nullptr;
  bool fail = false;          // abort the whole call (InvalidInput)
  bool budget = false;        // final BudgetExceeded if nothing else fits
  UploadPlan plan;
};

EncodeOutcome encodeCandidate(UploadFormat format, const Image& source, const UploadOptions& options,
                              bool needsAlpha) {
  EncodeOutcome outcome;
  const bool mips = options.generateMips;
  switch (format) {
    case UploadFormat::AstcLdr4x4: {
      AstcOptions opts;
      opts.maxOutputBytes = options.maxOutputBytes;
      opts.maxMeanSquaredError =
          options.enforceQualityGate ? options.maxMeanSquaredError : kMeasureOnlyMse;
      opts.maxChannelError = options.enforceQualityGate ? options.maxChannelError : kMeasureOnlyChannel;
      if (mips) {
        std::vector<AstcImage> levels;
        AstcQuality quality;
        const AstcStatus status =
            needsAlpha ? encodeAstcRgbaMipChain(source, opts, levels, quality)
                       : encodeAstcRgbMipChain(source, opts, levels, quality);
        if (status == AstcStatus::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == AstcStatus::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != AstcStatus::Success) {
          outcome.fail = true;
          return outcome;
        }
        appendLevels(levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      } else {
        AstcImage encoded;
        AstcQuality quality;
        const AstcStatus status = needsAlpha ? encodeAstcRgba(source, opts, encoded, quality)
                                             : encodeAstcRgb(source, opts, encoded, quality);
        if (status == AstcStatus::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == AstcStatus::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != AstcStatus::Success) {
          outcome.fail = true;
          return outcome;
        }
        std::vector<AstcImage> levels;
        levels.push_back(std::move(encoded));
        appendLevels(levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      }
      outcome.produced = true;
      return outcome;
    }
    case UploadFormat::Etc2Rgb: {
      Etc2Options opts;
      opts.maxOutputBytes = options.maxOutputBytes;
      opts.maxMeanSquaredError =
          options.enforceQualityGate ? options.maxMeanSquaredError : kMeasureOnlyMse;
      opts.maxChannelError = options.enforceQualityGate ? options.maxChannelError : kMeasureOnlyChannel;
      if (mips) {
        Etc2MipChain chain;
        Etc2Quality quality;
        const Etc2Status status = encodeEtc2RgbMipChain(source, opts, chain, quality);
        if (status == Etc2Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Etc2Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Etc2Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        appendLevels(chain.levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      } else {
        Etc2Image encoded;
        Etc2Quality quality;
        const Etc2Status status = encodeEtc2Rgb(source, opts, encoded, quality);
        if (status == Etc2Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Etc2Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Etc2Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        std::vector<Etc2Image> levels;
        levels.push_back(std::move(encoded));
        appendLevels(levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      }
      outcome.produced = true;
      return outcome;
    }
    case UploadFormat::Bc7Rgba: {
      Bc7Options opts;
      opts.maxOutputBytes = options.maxOutputBytes;
      opts.maxMeanSquaredError =
          options.enforceQualityGate ? options.maxMeanSquaredError : kMeasureOnlyMse;
      opts.maxChannelError = options.enforceQualityGate ? options.maxChannelError : kMeasureOnlyChannel;
      if (mips) {
        Bc7MipChain chain;
        Bc7Quality quality;
        const Bc7Status status = needsAlpha ? encodeBc7RgbaMipChain(source, opts, chain, quality)
                                            : encodeBc7RgbMipChain(source, opts, chain, quality);
        if (status == Bc7Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Bc7Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Bc7Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        appendLevels(chain.levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      } else {
        Bc7Image encoded;
        Bc7Quality quality;
        const Bc7Status status = needsAlpha ? encodeBc7Rgba(source, opts, encoded, quality)
                                            : encodeBc7Rgb(source, opts, encoded, quality);
        if (status == Bc7Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Bc7Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Bc7Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        std::vector<Bc7Image> levels;
        levels.push_back(std::move(encoded));
        appendLevels(levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      }
      outcome.produced = true;
      return outcome;
    }
    case UploadFormat::Bc1Rgb: {
      Bc1Options opts;
      opts.maxOutputBytes = options.maxOutputBytes;
      opts.maxMeanSquaredError =
          options.enforceQualityGate ? options.maxMeanSquaredError : kMeasureOnlyMse;
      opts.maxChannelError = options.enforceQualityGate ? options.maxChannelError : kMeasureOnlyChannel;
      if (mips) {
        Bc1MipChain chain;
        Bc1Quality quality;
        const Bc1Status status = encodeBc1MipChain(source, opts, chain, quality);
        if (status == Bc1Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Bc1Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Bc1Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        appendLevels(chain.levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      } else {
        Bc1Image encoded;
        Bc1Quality quality;
        const Bc1Status status = encodeBc1Opaque(source, opts, encoded, quality);
        if (status == Bc1Status::QualityRejected) {
          outcome.skip = true;
          outcome.skipReason = "quality gate";
          return outcome;
        }
        if (status == Bc1Status::BudgetExceeded) {
          outcome.skip = true;
          outcome.skipReason = "budget exceeded";
          return outcome;
        }
        if (status != Bc1Status::Success) {
          outcome.fail = true;
          return outcome;
        }
        std::vector<Bc1Image> levels;
        levels.push_back(std::move(encoded));
        appendLevels(levels, outcome.plan.bytes, outcome.plan.levels);
        outcome.plan.meanSquaredError = quality.meanSquaredError;
        outcome.plan.maximumChannelError = quality.maximumChannelError;
      }
      outcome.produced = true;
      return outcome;
    }
    case UploadFormat::Rgba8Unorm: {
      Image level = source;
      for (;;) {
        UploadMipLevel entry;
        entry.width = level.width;
        entry.height = level.height;
        entry.offset = outcome.plan.bytes.size();
        entry.size = level.pixels.size();
        outcome.plan.bytes.insert(outcome.plan.bytes.end(), level.pixels.begin(), level.pixels.end());
        outcome.plan.levels.push_back(entry);
        if (!mips || (level.width <= 1 && level.height <= 1)) break;
        level = boxDownsampleExact(level);
      }
      outcome.plan.meanSquaredError = 0.0;
      outcome.plan.maximumChannelError = 0U;
      outcome.produced = true;
      return outcome;
    }
    case UploadFormat::Etc2Rgba:
      break;  // no encoder; never selectable
  }
  outcome.fail = true;
  return outcome;
}

}  // namespace

bool uploadFormatSupported(const GpuTextureCaps& caps, UploadFormat format) {
  switch (format) {
    case UploadFormat::Rgba8Unorm: return caps.rgba8;
    case UploadFormat::Bc1Rgb: return caps.bc1;
    case UploadFormat::Bc7Rgba: return caps.bc7;
    case UploadFormat::Etc2Rgb: return caps.etc2Rgb;
    case UploadFormat::Etc2Rgba: return caps.etc2Rgba;
    case UploadFormat::AstcLdr4x4: return caps.astcLdr4x4;
  }
  return false;
}

UploadChain uploadFallbackChain(bool needsAlpha, UploadFormat preferred) {
  UploadChain chain;
  const UploadFormat* base = needsAlpha ? kAlphaChain : kOpaqueChain;
  const int baseCount = needsAlpha ? 3 : 5;
  int start = -1;
  for (int i = 0; i < baseCount; ++i) {
    if (base[i] == preferred) start = i;
  }
  if (start < 0) return chain;  // count 0: preferred not in this chain
  for (int i = start; i < baseCount; ++i) {
    chain.formats[chain.count] = base[i];
    ++chain.count;
  }
  return chain;
}

GpuTextureCaps queryTextureCaps(GpuBackend backend, const GpuDeviceFacts& facts) {
  GpuTextureCaps caps;
  caps.maxTextureSize = facts.maxTextureSize;
  switch (backend) {
    case GpuBackend::Software:
      caps.bc1 = caps.bc7 = caps.etc2Rgb = caps.etc2Rgba = caps.astcLdr4x4 = true;
      break;
    case GpuBackend::Vulkan:
      // Feature bits are the API's own answers; the BC family is
      // all-or-nothing (BC1..BC7 + BC6H) under textureCompressionBC.
      caps.etc2Rgb = caps.etc2Rgba = facts.etc2Feature;
      caps.astcLdr4x4 = facts.astcLdrFeature;
      caps.bc1 = facts.bcFeature;
      caps.bc7 = facts.bcFeature;
      break;
    case GpuBackend::OpenGlEs3:
      // ETC2/EAC is mandatory in OpenGL ES 3.0; BC7 does not exist on ES.
      caps.etc2Rgb = caps.etc2Rgba = facts.apiMajor >= 3;
      caps.astcLdr4x4 = facts.astcLdrFeature;
      caps.bc1 = facts.bcFeature;
      caps.bc7 = false;
      break;
    case GpuBackend::OpenGl4:
      caps.bc1 = facts.bcFeature;
      caps.bc7 = facts.bc7Feature;
      caps.etc2Rgb = caps.etc2Rgba = facts.etc2Feature;
      caps.astcLdr4x4 = facts.astcLdrFeature;
      break;
    case GpuBackend::D3D11:
      // Conservative: BC1 at FL10.0+, BC7 at FL11.0+ (BC6H/BC7 need FL11.0
      // hardware). ETC2 and ASTC do not exist in D3D11.
      caps.bc1 = facts.d3dFeatureLevel >= 0xA000;
      caps.bc7 = facts.d3dFeatureLevel >= 0xB000;
      caps.etc2Rgb = caps.etc2Rgba = false;
      caps.astcLdr4x4 = false;
      break;
    case GpuBackend::Metal:
      // Metal answers per device (supportsTextureFormat): pass through.
      caps.bc1 = facts.bcFeature;
      caps.bc7 = facts.bc7Feature;
      caps.etc2Rgb = caps.etc2Rgba = facts.etc2Feature;
      caps.astcLdr4x4 = facts.astcLdrFeature;
      break;
  }
  return caps;
}

bool imageHasTransparency(const Image& image) {
  if (image.channels != 4) return false;
  const usize pixels = static_cast<usize>(image.width) * static_cast<usize>(image.height);
  for (usize i = 0; i < pixels; ++i) {
    if (image.pixels[i * 4U + 3U] != 255U) return true;
  }
  return false;
}

const char* uploadFormatName(UploadFormat format) {
  switch (format) {
    case UploadFormat::Rgba8Unorm: return "rgba8";
    case UploadFormat::Bc1Rgb: return "bc1-rgb";
    case UploadFormat::Bc7Rgba: return "bc7-rgba";
    case UploadFormat::Etc2Rgb: return "etc2-rgb";
    case UploadFormat::Etc2Rgba: return "etc2-rgba";
    case UploadFormat::AstcLdr4x4: return "astc-ldr-4x4";
  }
  return "?";
}

const char* gpuBackendName(GpuBackend backend) {
  switch (backend) {
    case GpuBackend::Software: return "software";
    case GpuBackend::OpenGlEs3: return "gles3";
    case GpuBackend::OpenGl4: return "gl4";
    case GpuBackend::Vulkan: return "vulkan";
    case GpuBackend::D3D11: return "d3d11";
    case GpuBackend::Metal: return "metal";
  }
  return "?";
}

UploadStatus prepareTextureUpload(const Image& source, const GpuTextureCaps& caps,
                                  const UploadOptions& options, UploadPlan& out) {
  // Input validation (transactional: `out` stays untouched until Success).
  if (source.width <= 0 || source.height <= 0 || source.width > 8192 || source.height > 8192)
    return UploadStatus::InvalidInput;
  if (source.channels != 3 && source.channels != 4) return UploadStatus::InvalidInput;
  const usize pixels = static_cast<usize>(source.width) * static_cast<usize>(source.height);
  const usize channels = static_cast<usize>(source.channels);
  if (source.pixels.size() != pixels * channels) return UploadStatus::InvalidInput;
  if (source.width > caps.maxTextureSize || source.height > caps.maxTextureSize)
    return UploadStatus::InvalidInput;
  if (options.maxOutputBytes == 0U) return UploadStatus::BudgetExceeded;
  if (imageHasTransparency(source) && !options.needsAlpha) return UploadStatus::InvalidInput;
  if (options.needsAlpha && options.preferred == UploadFormat::Bc1Rgb)
    return UploadStatus::InvalidInput;
  if (options.preferred == UploadFormat::Etc2Rgba) return UploadStatus::InvalidInput;

  // Build the chain: the applicable quality order, starting at `preferred`.
  const UploadChain chain = uploadFallbackChain(options.needsAlpha, options.preferred);
  if (chain.count == 0) return UploadStatus::InvalidInput;  // preferred not in chain

  const char* firstSkipReason = nullptr;
  for (int i = 0; i < chain.count; ++i) {
    const UploadFormat format = chain.formats[i];
    if (!uploadFormatSupported(caps, format)) {
      if (firstSkipReason == nullptr) firstSkipReason = "unsupported by caps";
      continue;
    }
    EncodeOutcome outcome = encodeCandidate(format, source, options, options.needsAlpha);
    if (outcome.fail) return UploadStatus::InvalidInput;
    if (outcome.skip) {
      if (firstSkipReason == nullptr) firstSkipReason = outcome.skipReason;
      continue;
    }
    if (outcome.produced) {
      UploadPlan plan = std::move(outcome.plan);
      if (plan.bytes.size() > options.maxOutputBytes) {
        if (firstSkipReason == nullptr) firstSkipReason = "budget exceeded";
        continue;
      }
      plan.format = format;
      plan.requested = options.preferred;
      plan.fallbackReason = i == 0 ? nullptr : firstSkipReason;
      out = std::move(plan);
      return UploadStatus::Success;
    }
  }
  // The RGBA8 terminal always exists in the chain; reaching here means it was
  // skipped by the budget as well.
  return UploadStatus::BudgetExceeded;
}

}  // namespace kimia
