#include <kimia/TextureCook.h>

#include <kimia/AssetPipeline.h>
#include <kimia/ImagePipeline.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

namespace kimia {
namespace assets {

namespace {

constexpr u32 kContainerVersion = 1U;
constexpr usize kContainerHeaderBytes = 40U;
constexpr usize kContainerLevelBytes = 16U;
constexpr int kMaxLevels = 32;

bool shapeOk(const Image& image) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192)
    return false;
  if (image.channels != 3 && image.channels != 4) return false;
  return image.pixels.size() == static_cast<usize>(image.width) *
                                    static_cast<usize>(image.height) *
                                    static_cast<usize>(image.channels);
}

usize levelBytes(UploadFormat format, i32 width, i32 height, i32 channels) {
  const usize blocks = static_cast<usize>((width + 3) / 4) *
                       static_cast<usize>((height + 3) / 4);
  switch (format) {
    case UploadFormat::Rgba8Unorm:
      return static_cast<usize>(width) * static_cast<usize>(height) *
             static_cast<usize>(channels);
    case UploadFormat::Bc1Rgb: return blocks * 8U;    // 8 bytes / 16 texels
    case UploadFormat::Bc7Rgba: return blocks * 16U;  // 16 bytes / 16 texels
    case UploadFormat::Etc2Rgb: return blocks * 8U;   // 8 bytes / 16 texels
    case UploadFormat::Etc2Rgba: return blocks * 16U; // EAC RGBA: 16 bytes / 16 texels
    case UploadFormat::AstcLdr4x4: return blocks * 16U;  // 16 bytes / 16 texels
  }
  return 0U;
}

void putU32(std::vector<u8>& bytes, u32 value) {
  bytes.push_back(static_cast<u8>(value & 0xFFU));
  bytes.push_back(static_cast<u8>((value >> 8) & 0xFFU));
  bytes.push_back(static_cast<u8>((value >> 16) & 0xFFU));
  bytes.push_back(static_cast<u8>((value >> 24) & 0xFFU));
}

u32 getU32(const u8* bytes) {
  return static_cast<u32>(bytes[0]) | (static_cast<u32>(bytes[1]) << 8) |
         (static_cast<u32>(bytes[2]) << 16) | (static_cast<u32>(bytes[3]) << 24);
}

void putU64(std::vector<u8>& bytes, u64 value) {
  for (int shift = 0; shift < 64; shift += 8)
    bytes.push_back(static_cast<u8>((value >> shift) & 0xFFU));
}

u64 getU64(const u8* bytes) {
  u64 value = 0U;
  for (int shift = 0; shift < 64; shift += 8)
    value |= static_cast<u64>(bytes[shift / 8]) << shift;
  return value;
}

}  // namespace

bool cookTexture(const Image& source, const TextureCookOptions& options,
                 const GpuTextureCaps& caps, CookedTexture& out, std::string& error) {
  // Validation (transactional: `out` stays untouched until success).
  if (!shapeOk(source)) {
    error = "invalid RGB/RGBA source image";
    return false;
  }
  if (imageHasTransparency(source) && !options.needsAlpha) {
    error = "source has transparency but needsAlpha is not set";
    return false;
  }
  if (options.needsAlpha && options.preferred == UploadFormat::Bc1Rgb) {
    error = "Bc1Rgb cannot carry alpha";
    return false;
  }
  if (options.preferred == UploadFormat::Etc2Rgba) {
    error = "Etc2Rgba has no encoder";
    return false;
  }
  if (options.premultiplyAlpha && options.usage == TextureUsage::Color &&
      source.channels != 4) {
    error = "premultiplyAlpha requires an RGBA source";
    return false;
  }
  if (options.maxOutputBytes == 0U) {
    error = "output budget is zero";
    return false;
  }
  if (options.minDimension < 0 || options.minDimension > 8192) {
    error = "minDimension must be in 0..8192";
    return false;
  }
  if (options.minDimension > 0 && options.maxDimension > 0 &&
      options.minDimension > options.maxDimension) {
    error = "minDimension must not exceed maxDimension";
    return false;
  }
  if (!(options.sharpen >= 0.0f && options.sharpen <= 1.0f)) {
    error = "sharpen must be in 0..1";
    return false;
  }

  // Optional longest-side cap (aspect-preserving BoxExact downscale).
  Image base = source;
  if (options.maxDimension > 0 && std::max(source.width, source.height) > options.maxDimension) {
    const f64 scale = static_cast<f64>(options.maxDimension) /
                      static_cast<f64>(std::max(source.width, source.height));
    const i32 targetWidth = std::max(1, static_cast<i32>(std::lround(source.width * scale)));
    const i32 targetHeight = std::max(1, static_cast<i32>(std::lround(source.height * scale)));
    Image scaled;
    if (!resizeImage(source, targetWidth, targetHeight, ResizeFilter::BoxExact, ResizeOptions(),
                     options.maxOutputBytes, scaled, error)) {
      return false;
    }
    base = std::move(scaled);
  }

  // Optional longest-side floor (aspect-preserving TextureUpscale).
  if (options.minDimension > 0 &&
      std::max(base.width, base.height) < options.minDimension) {
    const f64 scale = static_cast<f64>(options.minDimension) /
                      static_cast<f64>(std::max(base.width, base.height));
    const i32 targetWidth = std::max(1, static_cast<i32>(std::lround(base.width * scale)));
    const i32 targetHeight = std::max(1, static_cast<i32>(std::lround(base.height * scale)));
    TextureUpscaleOptions upscale;
    upscale.filter = options.upscaleFilter;
    if (options.usage == TextureUsage::NormalMap) {
      upscale.colorSpace = ImageColorSpace::Linear;
      upscale.premultiplyAlpha = false;
    } else {
      upscale.colorSpace = options.srgb ? ImageColorSpace::Srgb : ImageColorSpace::Linear;
      upscale.premultiplyAlpha = options.premultiplyAlpha;
    }
    Image grown;
    if (!upscaleTexture(base, targetWidth, targetHeight, upscale,
                        options.maxOutputBytes, grown, error)) {
      return false;
    }
    base = std::move(grown);
  }

  // Optional CAS sharpening of the base level (Color usage only; the header
  // documents it as ignored for NormalMap usage).
  if (options.sharpen > 0.0f && options.usage == TextureUsage::Color) {
    QualityEnhanceOptions sharpenOptions;
    sharpenOptions.sharpness = options.sharpen;
    Image sharpened;
    if (enhanceQuality(base, sharpenOptions, options.maxOutputBytes, sharpened,
                       error) != QualityEnhanceStatus::Success) {
      return false;
    }
    base = std::move(sharpened);
  }

  // Mip chain with the usage-driven filtering (the unified pipeline filter).
  std::vector<Image> levels;
  if (options.generateMips) {
    MipChainOptions mipOptions;
    if (options.usage == TextureUsage::NormalMap) {
      // Normal maps are linear vector data: the colour-space options do not
      // apply to them (the header documents them as ignored here).
      mipOptions.content = ImageContentKind::NormalMap;
      mipOptions.reconstructNormalZ = options.reconstructNormalZ;
    } else {
      mipOptions.content = ImageContentKind::Color;
      mipOptions.colorSpace = options.srgb ? ImageColorSpace::Srgb : ImageColorSpace::Linear;
      mipOptions.premultiplyAlpha = options.premultiplyAlpha;
    }
    if (!buildMipChain(base, mipOptions, options.maxOutputBytes, levels, error)) return false;
  } else {
    levels.push_back(base);
  }

  // Quality-first fallback chain — shared definition with TextureUpload.
  const UploadChain chain = uploadFallbackChain(options.needsAlpha, options.preferred);
  if (chain.count == 0) {
    error = "preferred format is not in the fallback chain";
    return false;
  }
  LevelEncodeOptions encodeOptions;
  encodeOptions.needsAlpha = options.needsAlpha;
  encodeOptions.maxOutputBytes = options.maxOutputBytes;
  encodeOptions.maxMeanSquaredError =
      options.enforceQualityGate ? options.maxMeanSquaredError : 1e9;
  encodeOptions.maxChannelError = options.enforceQualityGate ? options.maxChannelError : 255U;

  const char* firstSkipReason = nullptr;
  for (int i = 0; i < chain.count; ++i) {
    const UploadFormat format = chain.formats[i];
    if (!uploadFormatSupported(caps, format)) {
      if (firstSkipReason == nullptr) firstSkipReason = "unsupported by caps";
      continue;
    }
    UploadPlan plan;
    const PipelineEncodeStatus status = encodeTextureLevels(levels, format, encodeOptions, plan);
    switch (status) {
      case PipelineEncodeStatus::Success: {
        CookedTexture cooked;
        cooked.plan = std::move(plan);
        cooked.plan.requested = options.preferred;
        cooked.plan.fallbackReason = i == 0 ? nullptr : firstSkipReason;
        cooked.channels = source.channels;
        out = std::move(cooked);
        return true;
      }
      case PipelineEncodeStatus::QualityRejected:
        if (firstSkipReason == nullptr) firstSkipReason = "quality gate";
        break;
      case PipelineEncodeStatus::BudgetExceeded:
        if (firstSkipReason == nullptr) firstSkipReason = "budget exceeded";
        break;
      case PipelineEncodeStatus::AllocationFailure:
        error = "allocation failed while encoding";
        return false;
      case PipelineEncodeStatus::InvalidInput:
        error = "encoder rejected the prepared levels";
        return false;
    }
  }
  error = "no fallback format fits the budget";
  return false;
}

bool cookTextureFile(const std::string& path, const TextureCookOptions& options,
                     const GpuTextureCaps& caps, CookedTexture& out, std::string& error) {
  std::optional<Image> image = loadImage(path, error);
  if (!image.has_value()) return false;
  return cookTexture(*image, options, caps, out, error);
}

bool saveCookedTexture(const std::string& path, const CookedTexture& texture, std::string& error) {
  if (texture.plan.levels.empty() || texture.plan.format == UploadFormat::Etc2Rgba) {
    error = "nothing to save";
    return false;
  }
  if (texture.channels != 3 && texture.channels != 4) {
    error = "invalid channel count";
    return false;
  }
  // Every level's size must match the format's block layout (the loader
  // enforces the same rule).
  usize expectedOffset = 0U;
  for (const UploadMipLevel& level : texture.plan.levels) {
    if (level.width <= 0 || level.height <= 0 || level.offset != expectedOffset ||
        level.size != levelBytes(texture.plan.format, level.width, level.height,
                                texture.channels)) {
      error = "level layout is inconsistent";
      return false;
    }
    expectedOffset += level.size;
  }
  if (expectedOffset != texture.plan.bytes.size()) {
    error = "payload size is inconsistent";
    return false;
  }

  std::vector<u8> file;
  file.reserve(kContainerHeaderBytes +
               texture.plan.levels.size() * kContainerLevelBytes + texture.plan.bytes.size());
  file.push_back('K');
  file.push_back('T');
  file.push_back('C');
  file.push_back('1');
  putU32(file, kContainerVersion);
  putU32(file, static_cast<u32>(texture.plan.levels[0].width));
  putU32(file, static_cast<u32>(texture.plan.levels[0].height));
  putU32(file, static_cast<u32>(texture.channels));
  putU32(file, static_cast<u32>(texture.plan.format));
  putU32(file, static_cast<u32>(texture.plan.levels.size()));
  u64 mseBits = 0U;
  std::memcpy(&mseBits, &texture.plan.meanSquaredError, sizeof(mseBits));
  putU64(file, mseBits);
  file.push_back(texture.plan.maximumChannelError);
  file.push_back(0U);
  file.push_back(0U);
  file.push_back(0U);
  for (const UploadMipLevel& level : texture.plan.levels) {
    putU32(file, static_cast<u32>(level.width));
    putU32(file, static_cast<u32>(level.height));
    putU32(file, static_cast<u32>(level.offset));
    putU32(file, static_cast<u32>(level.size));
  }
  file.insert(file.end(), texture.plan.bytes.begin(), texture.plan.bytes.end());

  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  if (!stream) {
    error = "cannot open file for writing: " + path;
    return false;
  }
  stream.write(reinterpret_cast<const char*>(file.data()),
               static_cast<std::streamsize>(file.size()));
  if (!stream) {
    error = "write failed: " + path;
    return false;
  }
  return true;
}

bool loadCookedTexture(const std::string& path, CookedTexture& out, std::string& error) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    error = "cannot open file: " + path;
    return false;
  }
  const std::streamsize size = stream.tellg();
  if (size < static_cast<std::streamsize>(kContainerHeaderBytes + kContainerLevelBytes)) {
    error = "file too small";
    return false;
  }
  stream.seekg(0, std::ios::beg);
  std::vector<u8> file(static_cast<usize>(size));
  stream.read(reinterpret_cast<char*>(file.data()), size);
  if (!stream) {
    error = "read failed: " + path;
    return false;
  }

  // Strict parse: every field is validated; anything malformed is rejected.
  if (file[0] != 'K' || file[1] != 'T' || file[2] != 'C' || file[3] != '1') {
    error = "bad magic";
    return false;
  }
  const u32 version = getU32(file.data() + 4);
  if (version != kContainerVersion) {
    error = "unsupported version";
    return false;
  }
  const u32 width = getU32(file.data() + 8);
  const u32 height = getU32(file.data() + 12);
  const u32 channels = getU32(file.data() + 16);
  const u32 format = getU32(file.data() + 20);
  const u32 levelCount = getU32(file.data() + 24);
  if (width == 0U || height == 0U || width > 8192U || height > 8192U) {
    error = "bad dimensions";
    return false;
  }
  if (channels != 3U && channels != 4U) {
    error = "bad channel count";
    return false;
  }
  if (format > static_cast<u32>(UploadFormat::AstcLdr4x4)) {
    error = "bad format";
    return false;
  }
  if (levelCount == 0U || levelCount > static_cast<u32>(kMaxLevels)) {
    error = "bad level count";
    return false;
  }
  const usize tableBytes = kContainerHeaderBytes +
                           static_cast<usize>(levelCount) * kContainerLevelBytes;
  if (file.size() < tableBytes) {
    error = "truncated level table";
    return false;
  }
  u64 mseBits = getU64(file.data() + 28);
  CookedTexture cooked;
  std::memcpy(&cooked.plan.meanSquaredError, &mseBits, sizeof(mseBits));
  cooked.plan.maximumChannelError = file[36];
  cooked.channels = static_cast<i32>(channels);
  cooked.plan.format = static_cast<UploadFormat>(format);
  cooked.plan.requested = cooked.plan.format;
  cooked.plan.fallbackReason = nullptr;

  usize expectedOffset = 0U;
  for (u32 i = 0; i < levelCount; ++i) {
    const u8* entry = file.data() + kContainerHeaderBytes +
                      static_cast<usize>(i) * kContainerLevelBytes;
    UploadMipLevel level;
    level.width = static_cast<i32>(getU32(entry + 0));
    level.height = static_cast<i32>(getU32(entry + 4));
    level.offset = static_cast<usize>(getU32(entry + 8));
    level.size = static_cast<usize>(getU32(entry + 12));
    if (level.width <= 0 || level.height <= 0 || level.width > 8192 || level.height > 8192) {
      error = "bad level dimensions";
      return false;
    }
    if (level.offset != expectedOffset) {
      error = "non-contiguous level offsets";
      return false;
    }
    if (level.size != levelBytes(cooked.plan.format, level.width, level.height,
                                 static_cast<i32>(channels))) {
      error = "level size does not match the format layout";
      return false;
    }
    expectedOffset += level.size;
    cooked.plan.levels.push_back(level);
  }
  if (static_cast<i32>(width) != cooked.plan.levels[0].width ||
      static_cast<i32>(height) != cooked.plan.levels[0].height) {
    error = "base level does not match header dimensions";
    return false;
  }
  if (file.size() != tableBytes + expectedOffset) {
    error = "payload size mismatch";
    return false;
  }
  cooked.plan.bytes.assign(file.begin() + static_cast<std::ptrdiff_t>(tableBytes), file.end());
  out = std::move(cooked);
  return true;
}

}  // namespace assets
}  // namespace kimia
