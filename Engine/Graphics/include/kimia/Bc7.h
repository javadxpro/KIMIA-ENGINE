#pragma once

#include <kimia/Image.h>

#include <vector>

namespace kimia {

// Raw BC7 (BPTC) RGBA blocks (16 bytes per 4x4 block, little-endian bit
// layout as in the Direct3D 11 BC7 format reference), one mip level, no
// container. Logical dimensions are not padded; texels outside the image in
// partial edge blocks are edge-replicated while encoding (they are never
// sampled). Graphics APIs and devices impose their own dimension/capability/
// format restrictions.
//
// The encoder emits a heuristic subset of the eight BC7 modes: mode 1 (two
// RGB subsets, 3-bit indices), mode 4 (one subset, 5-bit RGB + 6-bit alpha,
// dual 2/3-bit indices, rotation, index selection), mode 5 (one subset, 7-bit
// RGB + 8-bit alpha, dual 2-bit indices, rotation) and mode 6 (one subset,
// RGBA 7-bit + p-bits, 4-bit indices) — the best of these candidates per
// block by squared error. Modes 0, 2, 3 and 7 are valid BC7 but never
// emitted. BC6H, sRGB conversion and any container format are NOT
// implemented. Colors are treated as encoded byte values; no
// transfer-function or HDR support is provided.
struct Bc7Image {
  i32 width = 0;
  i32 height = 0;
  std::vector<u8> blocks;
};

struct Bc7Quality {
  // Mean squared error over the decoded bytes of logical texels across the
  // reported channels (RGB for encodeBc7Rgb, RGBA for encodeBc7Rgba) and the
  // maximum single-channel absolute error. Estimates use the CPU reference
  // decode, not GPU sampling.
  f64 meanSquaredError = 0.0;
  u8 maximumChannelError = 0U;
};

struct Bc7Options {
  usize maxOutputBytes = 64U * 1024U * 1024U;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
};

enum class Bc7Status {
  Success,
  InvalidInput,
  NotOpaque,
  BudgetExceeded,
  QualityRejected,
  AllocationFailure,
};

// Accepts RGB and RGBA 8-bit input with exact byte count and opaque alpha
// (RGBA input must be fully opaque, else NotOpaque), max 8192 per dimension.
// Quality statistics cover the RGB channels. Rejects a texture when the
// CPU-estimated quality exceeds either configured limit. This is not a
// perceptual guarantee, nor a guarantee of exact GPU decoding, filtering or
// mip behavior. On Success output and quality are replaced; on
// QualityRejected only quality is replaced. On all other failures neither
// output nor quality changes. The original image is not changed. Successful
// encoding is not proof that any renderer or GPU supports BC7. The mode
// search is heuristic (least-squares ramps with iterative index refinement;
// partition search for mode 1) — not an exhaustive optimum.
Bc7Status encodeBc7Rgb(const Image& image, const Bc7Options& options, Bc7Image& out,
                       Bc7Quality& quality);

// Accepts RGBA 8-bit input with exact byte count (alpha may be any value),
// max 8192 per dimension. Quality statistics cover all four RGBA channels.
// Same gate and transactional rules as encodeBc7Rgb.
Bc7Status encodeBc7Rgba(const Image& image, const Bc7Options& options, Bc7Image& out,
                        Bc7Quality& quality);

// BC7 mip chain: levels[0] is the base size, each next level is a byte-wise
// box average over the exact [x*w/dw, (x+1)*w/dw) footprint of the previous
// level (per-channel rounding, no gamma/premultiply awareness), halving down
// to 1x1 without dropping texels on odd sizes. Every level is encoded
// independently with the same options and must pass the quality gate or the
// whole call is QualityRejected. Level count is
// floor(log2(max(width, height))) + 1. Filtering differs from GPU-generated
// mips, so visual results can diverge from driver/tool mip chains.
struct Bc7MipChain {
  i32 width = 0;
  i32 height = 0;
  std::vector<Bc7Image> levels;
};

// Same input validation and transactional rules as encodeBc7Rgb (mip quality
// statistics cover RGB). On Success quality reports the base level and out is
// replaced. On QualityRejected only quality is replaced, with the statistics
// of the first level (base first) that exceeded the limits. Other failures
// leave both unchanged.
Bc7Status encodeBc7RgbMipChain(const Image& image, const Bc7Options& options, Bc7MipChain& out,
                               Bc7Quality& quality);

// Same as encodeBc7RgbMipChain but for RGBA input; quality statistics cover
// RGBA at every level.
Bc7Status encodeBc7RgbaMipChain(const Image& image, const Bc7Options& options, Bc7MipChain& out,
                                Bc7Quality& quality);

}  // namespace kimia
