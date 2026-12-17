#pragma once

#include <kimia/Image.h>
#include <kimia/TextureUpload.h>
#include <kimia/Types.h>

#include <string>
#include <vector>

namespace kimia {

// Opt-in CPU image pipeline for texture preparation. Fills the gap between a
// source Image and the texture encoders / upload preparation: real resizing
// (ImageResize only enlarges), a canonical mip chain with principled
// filtering, and a bridge that encodes externally prepared mip images into an
// UploadPlan payload (unifying mip filtering across the compressed formats,
// whose built-in chains use different filters). Not connected to the asset
// pipeline or the renderer; every step runs on the CPU and never touches a
// GPU. Quality numbers that later stages report come from CPU decode.
//
// Colour-space rule (IEC 61966-2-1): `ImageColorSpace::Linear` averages the
// stored byte values directly (byte-wise box — the rule the ETC2/BC7 chains
// document, kept as the default so output stays byte-compatible with them).
// `ImageColorSpace::Srgb` converts sRGB-encoded channels to linear light
// (piecewise transfer function), averages there and converts back — the
// correct filter for colour data. Alpha is linear by convention and is never
// run through the sRGB transfer function.
enum class ImageColorSpace {
  Linear,
  Srgb,
};

// What the image represents. Color: ordinary colour (optionally with
// meaningful alpha). NormalMap: RGB stores a unit normal as v*0.5+0.5;
// filtering averages the decoded vectors and renormalizes (optionally
// reconstructing Z from X/Y on the positive hemisphere).
enum class ImageContentKind {
  Color,
  NormalMap,
};

struct MipChainOptions {
  ImageColorSpace colorSpace = ImageColorSpace::Linear;
  // Filter RGBA colour premultiplied by alpha, then unpremultiply (avoids
  // dark/light fringes where alpha varies). Ignored for NormalMap content.
  bool premultiplyAlpha = false;
  ImageContentKind content = ImageContentKind::Color;
  // NormalMap only: replace Z with sqrt(max(0, 1 - X^2 - Y^2)) after filtering
  // (XY renormalized to at most unit length).
  bool reconstructNormalZ = false;
};

enum class ResizeFilter {
  // Exact-ratio box average over the [x*w/dw, (x+1)*w/dw) footprint (the
  // mip-grade antialiasing downscale). Downscale/equal-size only.
  BoxExact,
  // Pixel-centre triangle/tent filter (bilinear when enlarging — bit-exact
  // with enlargeImageBilinear — a proper tent kernel when reducing). Either
  // direction.
  Triangle,
};

struct ResizeOptions {
  ImageColorSpace colorSpace = ImageColorSpace::Linear;
  bool premultiplyAlpha = false;
};

// Resizes an RGB/RGBA 8-bit image. Aliasing (out == input) is supported; on
// any failure `out` is left unchanged and `error` explains why. Input must be
// exactly width*height*channels bytes; the output must fit maxOutputBytes.
// Dimensions must be 1..8192.
bool resizeImage(const Image& input, i32 width, i32 height, ResizeFilter filter,
                 const ResizeOptions& options, usize maxOutputBytes, Image& out,
                 std::string& error);

// Builds the canonical mip chain of `base`: level 0 is a copy of the (already
// processed) base, each next level halves with max(1, size/2) down to 1x1,
// filtered per `options` (halving is exact-ratio box; the options steer the
// colour space / alpha / normal handling). The chain length is
// floor(log2(max(width, height))) + 1 — the same convention the encoder
// chains use. The base image is never modified. On failure `out` is left
// unchanged.
bool buildMipChain(const Image& base, const MipChainOptions& options, usize maxOutputBytes,
                   std::vector<Image>& out, std::string& error);

struct LevelEncodeOptions {
  bool needsAlpha = false;
  usize maxOutputBytes = 64U * 1024U * 1024U;
  f64 maxMeanSquaredError = 1e9;
  u8 maxChannelError = 255U;
};

enum class PipelineEncodeStatus {
  Success,
  InvalidInput,
  BudgetExceeded,
  QualityRejected,
  AllocationFailure,
};

// Encodes an externally prepared mip chain (levels[0] = base) into one upload
// payload by running the single-level encoder of `format` per level and
// concatenating the blocks — so a chain from buildMipChain (or any other
// source) can use ONE consistent filter across every format. `plan` mirrors
// UploadPlan (quality statistics are level 0's, as TextureUpload documents).
// Transactional: `out` is only replaced on Success. Bc1Rgb/Etc2Rgb require
// opaque content; AstcLdr4x4 and Bc7Rgba take the RGBA encoders when
// needsAlpha is set and the RGB encoders otherwise.
PipelineEncodeStatus encodeTextureLevels(const std::vector<Image>& levels, UploadFormat format,
                                         const LevelEncodeOptions& options, UploadPlan& out);

// Shared with the encoder modules: the IEC 61966-2-1 sRGB transfer functions
// (0..255 byte <-> linear 0..1). Exposed for crosschecking against reference
// implementations and for callers that want to average in linear light.
f64 srgbByteToLinear(u8 value);
u8 linearToSrgbByte(f64 linear);

}  // namespace kimia
