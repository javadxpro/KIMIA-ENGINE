#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

#include <vector>

namespace kimia {

// Opt-in CPU-side texture upload preparation: picks the best compressed
// texture format a GPU backend supports (capability query + per-backend
// fallback) and produces the exact bytes to hand the driver. This module
// NEVER talks to a GPU: `queryTextureCaps` derives device support from
// API/version facts the platform layer reports (see GpuDeviceFacts), and
// `prepareTextureUpload` runs the existing CPU encoders (BC1/ETC2/BC7/ASTC)
// or an uncompressed RGBA8 copy. It is not integrated into the renderer or
// the asset pipeline; nothing here uploads to VRAM. All quality estimates are
// CPU decode estimates, not GPU sampling results.
//
// Capability rules per backend are derived from published API contracts and
// are intentionally conservative where the contract is a runtime query (see
// the report for the exact rule table and its limits):
//   Vulkan   — textureCompressionETC2 / textureCompressionASTC_LDR /
//              textureCompressionBC feature bits as reported. The BC family
//              is all-or-nothing (BC1..BC7 + BC6H) in Vulkan.
//   GLES3    — ETC2/EAC is mandatory in OpenGL ES 3.0; ASTC via
//              GL_KHR_texture_compression_astc_ldr; BC1 via
//              GL_EXT_texture_compression_s3tc; BC7 does not exist on ES.
//   OpenGL4  — BC1 via S3TC (extension or core), BC7 via BPTC / core 4.2,
//              ETC2 via ES3 compatibility / core 4.3, ASTC via the KHR
//              extension; all reported by the caller.
//   D3D11    — BC1 at feature level 10.0+, BC7 at 11.0+ (BC6H/BC7 require
//              FL11.0 hardware); ETC2 and ASTC do not exist in D3D11.
//   Metal    — the API answers per device (supportsTextureFormat), so the
//              caller passes Metal's answers through the flags unchanged.
//   Software — every format (the engine has CPU encoders/decoders).
enum class GpuBackend {
  Software,
  OpenGlEs3,
  OpenGl4,
  Vulkan,
  D3D11,
  Metal,
};

// Payload formats this module can prepare. Etc2Rgb is the engine's five-mode
// ETC2 RGB8 encoder; Etc2Rgba describes the device capability (EAC) but the
// engine has no RGBA ETC2 encoder, so the planner never selects it.
enum class UploadFormat {
  Rgba8Unorm,
  Bc1Rgb,
  Bc7Rgba,
  Etc2Rgb,
  Etc2Rgba,
  AstcLdr4x4,
};

// What the platform layer learned from the live device/adapter. The booleans
// mirror the API's own capability answers (Vulkan feature bits, GL
// extensions, Metal supportsTextureFormat) — this module never invents
// support the caller did not report.
struct GpuDeviceFacts {
  int apiMajor = 0;  // GL/GLES/Vulkan major version (0 = unknown)
  int apiMinor = 0;
  // D3D feature level in the D3D convention (0x9100 = 9.1, 0xA000 = 10.0,
  // 0xB000 = 11.0, 0xC000 = 12.0); 0 = unknown.
  int d3dFeatureLevel = 0;
  bool etc2Feature = false;    // Vulkan textureCompressionETC2 / GL ES3-compat
  bool astcLdrFeature = false; // Vulkan textureCompressionASTC_LDR / KHR ext
  bool bcFeature = false;      // Vulkan textureCompressionBC / GL S3TC
  bool bc7Feature = false;     // GL BPTC / core 4.2; Metal BC7 answer
  int maxTextureSize = 2048;
};

// Device support for upload formats, derived by queryTextureCaps.
struct GpuTextureCaps {
  bool rgba8 = true;
  bool bc1 = false;
  bool bc7 = false;
  bool etc2Rgb = false;
  bool etc2Rgba = false;
  bool astcLdr4x4 = false;
  int maxTextureSize = 2048;
};

// Pure table logic over the reported facts; never touches a device.
GpuTextureCaps queryTextureCaps(GpuBackend backend, const GpuDeviceFacts& facts);

// Whether the device supports preparing `format` (the rules of
// queryTextureCaps in one predicate).
bool uploadFormatSupported(const GpuTextureCaps& caps, UploadFormat format);

// The quality-first fallback chain starting at `preferred`: the applicable
// quality order (opaque: AstcLdr4x4 -> Etc2Rgb -> Bc7Rgba -> Bc1Rgb ->
// Rgba8Unorm; alpha: AstcLdr4x4 -> Bc7Rgba -> Rgba8Unorm) sliced from the
// preferred entry to the end. Exposed so pipeline integrations (TextureCook)
// share ONE definition with prepareTextureUpload. `preferred` must be a
// member of the applicable chain (InvalidInput cases listed on UploadOptions
// must be weeded out first); count is 0 for those.
struct UploadChain {
  UploadFormat formats[5];
  int count = 0;
};
UploadChain uploadFallbackChain(bool needsAlpha, UploadFormat preferred);

struct UploadOptions {
  // The texture carries meaningful alpha (any texel below 255). BC1 RGB is
  // excluded from the chain when set; use imageHasTransparency() to decide.
  // A source that HAS transparency with needsAlpha=false is rejected up front
  // (InvalidInput) rather than silently dropping the alpha channel.
  bool needsAlpha = false;
  // Prepend per-level mips (the level count is floor(log2(max(w, h))) + 1).
  // Compressed formats use their own chain encoder's filtering; the RGBA8
  // fallback uses the same byte-wise exact-ratio box average the ETC2 chain
  // documents. Mip filtering is therefore per-format and CPU-side.
  bool generateMips = false;
  // Start of the fallback chain. The chain continues through formats of
  // decreasing quality and always ends at the uncompressed RGBA8 copy.
  // Bc1Rgb + needsAlpha and Etc2Rgba (no RGBA ETC2 encoder exists) are
  // rejected up front (InvalidInput).
  UploadFormat preferred = UploadFormat::AstcLdr4x4;
  // When true, a format whose CPU-estimated quality exceeds the limits below
  // is skipped and the chain falls through (RGBA8 always passes). When false
  // (default) quality is measured and reported but never blocks.
  bool enforceQualityGate = false;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
  // Budget for the produced payload across all levels.
  usize maxOutputBytes = 64U * 1024U * 1024U;
};

struct UploadMipLevel {
  i32 width = 0;
  i32 height = 0;
  usize offset = 0;  // into UploadPlan::bytes
  usize size = 0;
};

struct UploadPlan {
  UploadFormat format = UploadFormat::Rgba8Unorm;   // final choice
  UploadFormat requested = UploadFormat::AstcLdr4x4;  // first chain entry
  // Null when the first chain entry was used; otherwise a static string
  // naming why the earlier entries were skipped ("unsupported by caps",
  // "quality gate", "budget exceeded", "cannot carry alpha").
  const char* fallbackReason = nullptr;
  std::vector<u8> bytes;  // level 0 first, then each mip level
  std::vector<UploadMipLevel> levels;  // levels[0] is the base
  // CPU-decoded quality of the final format against the source (level 0);
  // 0 / 0 for the lossless RGBA8 copy.
  f64 meanSquaredError = 0.0;
  u8 maximumChannelError = 0U;
};

enum class UploadStatus {
  Success,
  InvalidInput,
  BudgetExceeded,
};

// Builds the complete upload payload for one texture. Transactional: on any
// failure `out` is unchanged. `out` is only replaced on Success. The source
// image is never modified. Input: 3 or 4 channels, 8-bit, 1..8192 per
// dimension (the format encoders' own limits), dimensions must fit
// caps.maxTextureSize. Supported-but-unencodable cases (Etc2Rgba) are simply
// never selected.
UploadStatus prepareTextureUpload(const Image& source, const GpuTextureCaps& caps,
                                  const UploadOptions& options, UploadPlan& out);

// True when any texel's alpha is below 255 (3-channel images are opaque).
bool imageHasTransparency(const Image& image);

// Diagnostic names for logs/tests ("rgba8", "bc1-rgb", "bc7-rgba",
// "etc2-rgb", "etc2-rgba", "astc-ldr-4x4").
const char* uploadFormatName(UploadFormat format);
const char* gpuBackendName(GpuBackend backend);

}  // namespace kimia
