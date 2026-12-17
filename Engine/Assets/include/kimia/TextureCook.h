#pragma once

#include <kimia/Image.h>
#include <kimia/QualityEnhance.h>
#include <kimia/TextureUpload.h>
#include <kimia/TextureUpscale.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {
namespace assets {

// Opt-in cooked-texture path for the asset pipeline. STRICTLY additive: the
// existing loadImage / loadMeshAsset / AssetManager behaviour is untouched —
// nothing here is called by them and the renderer is not connected. A caller
// that wants cooked GPU-ready textures asks for them explicitly:
//
//   cookTexture / cookTextureFile   — image -> size policy (maxDimension
//   BoxExact cap, then minDimension TextureUpscale floor) -> optional CAS
//   sharpen -> mip chain (ImagePipeline) -> per-level encode (the texture
//   encoders) -> one CookedTexture payload,
//   with the SAME capability query and quality-first fallback chain as
//   TextureUpload (shared definitions: uploadFallbackChain /
//   uploadFormatSupported). Mip filtering is the unified pipeline filter for
//   every format (the unification the encoder chains do not provide).
//
//   saveCookedTexture / loadCookedTexture — a small deterministic container
//   ("KTC1", explicit little-endian) so cooked textures can live in an asset
//   cache. The loader is strict: malformed files are rejected, never guessed.
//
// Everything runs on the CPU; no GPU/driver/VRAM is involved. Quality
// statistics are CPU decode estimates. The `usage` field steers the
// pipeline: Color textures can be sRGB-correct (linear-light mip averaging,
// IEC 61966-2-1) and premultiplied-alpha filtered; NormalMap textures go
// through the linear vector path (srgb/premultiplyAlpha are colour-space
// options and are ignored for them — reconstructNormalZ applies instead).

enum class TextureUsage {
  Color,
  NormalMap,
};

struct TextureCookOptions {
  TextureUsage usage = TextureUsage::Color;
  // Color usage: average/filter colour in linear light (sRGB transfer).
  // Ignored for NormalMap usage.
  bool srgb = true;
  // Color usage: filter RGBA premultiplied by alpha. Ignored for NormalMap.
  bool premultiplyAlpha = false;
  // NormalMap usage: rebuild Z from X/Y (positive hemisphere) after
  // filtering. Ignored for Color usage.
  bool reconstructNormalZ = true;
  bool generateMips = true;
  // Optional longest-side cap applied before mips (0 = keep). Downscale uses
  // the mip-grade BoxExact filter with aspect ratio preserved.
  i32 maxDimension = 0;
  // Optional longest-side floor (0 = keep), applied after the maxDimension
  // cap: sources whose longest side is below minDimension are UPSCALED to it
  // (aspect-preserving, TextureUpscale kernels) before sharpening and mips.
  // With both set, minDimension <= maxDimension is required. The source's
  // usage drives the upscale colour conventions exactly like the mip chain:
  // Color uses `srgb`/`premultiplyAlpha`, NormalMap is linear (those options
  // are ignored for it).
  i32 minDimension = 0;
  // Kernel for the optional upscale (TextureUpscale semantics).
  UpscaleFilter upscaleFilter = UpscaleFilter::CatmullRom;
  // Optional CAS sharpening (QualityEnhance) of the base level after the
  // size policy and before mip generation. 0 = off. Ignored for NormalMap
  // usage; out of 0..1 is an error, not a silent clamp.
  f32 sharpen = 0.0f;
  // Meaningful alpha (any texel below 255) must be declared, exactly like
  // UploadOptions: a transparent source with needsAlpha=false is an error
  // (alpha is never dropped silently), and BC1 RGB is then out of the chain.
  bool needsAlpha = false;
  UploadFormat preferred = UploadFormat::AstcLdr4x4;
  bool enforceQualityGate = false;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
  usize maxOutputBytes = 64U * 1024U * 1024U;
};

// The cooked payload: an UploadPlan (format, concatenated level data, level
// layout, level-0 quality statistics) plus the source channel count (needed
// to interpret the uncompressed RGBA8 format).
struct CookedTexture {
  UploadPlan plan;
  i32 channels = 0;
};

// Cooks one image. Transactional: `out` is only replaced on success; on
// failure `error` explains why and `out` is unchanged. The source image is
// never modified.
bool cookTexture(const Image& source, const TextureCookOptions& options,
                 const GpuTextureCaps& caps, CookedTexture& out, std::string& error);

// loadImage + cookTexture in one call (the asset-pipeline entry point).
bool cookTextureFile(const std::string& path, const TextureCookOptions& options,
                     const GpuTextureCaps& caps, CookedTexture& out, std::string& error);

// KTC1 container (all little-endian):
//   "KTC1" | u32 version=1 | u32 width, height, channels | u32 format |
//   u32 levelCount | f64 mse | u8 maxErr | 3 reserved bytes |
//   levelCount * { u32 width, height, offset, size } | payload bytes
// Level offsets are contiguous from the payload start. The loader validates
// every field (magic, version, ranges, contiguity, payload size) and rejects
// anything malformed.
bool saveCookedTexture(const std::string& path, const CookedTexture& texture, std::string& error);
bool loadCookedTexture(const std::string& path, CookedTexture& out, std::string& error);

}  // namespace assets
}  // namespace kimia
