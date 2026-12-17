#pragma once

#include <kimia/Image.h>

#include <vector>

namespace kimia {

// Raw BC1/DXT1 opaque blocks (8 bytes per 4x4 block, little-endian), one mip
// level, no container. Logical dimensions are not padded; edge texels outside
// the image are replicated while encoding the last block. Graphics APIs and
// devices impose their own dimension/capability/format restrictions.
struct Bc1Image {
  i32 width = 0;
  i32 height = 0;
  std::vector<u8> blocks;
};

struct Bc1Quality {
  // Mean squared error over RGB encoded bytes and the maximum single-channel
  // absolute error. Estimates use the CPU reference palette, not GPU sampling.
  f64 meanSquaredError = 0.0;
  u8 maximumChannelError = 0U;
};

struct Bc1Options {
  usize maxOutputBytes = 64U * 1024U * 1024U;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
};

enum class Bc1Status {
  Success,
  InvalidInput,
  NotOpaque,
  BudgetExceeded,
  QualityRejected,
  AllocationFailure,
};

// Independent opt-in CPU encoder, NOT integrated into GPU upload. Accepts RGB
// and RGBA 8-bit input with exact byte count and opaque alpha, max 8192 per
// dimension. Colors are treated as encoded byte values; no transfer-function
// conversion, normal-map or HDR support is provided.
//
// Rejects a texture when CPU-estimated quality exceeds either configured
// limit. This is not a perceptual guarantee, nor a guarantee of exact GPU
// decoding, filtering, edge, or mip behavior. On Success output and quality
// are replaced; on QualityRejected only quality is replaced. On all other
// failures neither output nor quality changes. Original image is not changed.
// Successful encoding is not proof that any renderer or GPU supports BC1.
Bc1Status encodeBc1Opaque(const Image& image, const Bc1Options& options, Bc1Image& out, Bc1Quality& quality);

// BC1 mip chain: levels[0] is the base size, each next level is a byte-wise
// box average over the exact [x*w/dw, (x+1)*w/dw) footprint of the previous
// level (per-channel rounding, no gamma/premultiply awareness), halving down
// to 1x1 without dropping texels on odd sizes. Every level is encoded
// independently with the same options and must pass the quality gate or the
// whole call is QualityRejected.
struct Bc1MipChain {
  i32 width = 0;
  i32 height = 0;
  std::vector<Bc1Image> levels;
};

// Same input validation as encodeBc1Opaque. On Success quality reports the
// base level and out is replaced. On QualityRejected only quality is
// replaced, with the statistics of the first level (base first) that exceeded
// the limits. Other failures leave both unchanged. Level count is
// floor(log2(max(width, height))) + 1. Filtering differs from GPU-generated
// mips, so visual results can diverge from driver/tool mip chains.
Bc1Status encodeBc1MipChain(const Image& image, const Bc1Options& options, Bc1MipChain& out,
                            Bc1Quality& quality);

// BC1 with 1-bit punch-through alpha (DXT1 color0 <= color1 mode). Any texel
// with alpha < alphaThreshold is transparent (selects the transparent palette
// entry); the rest are opaque and use the 3-color palette. A block containing
// at least one transparent texel is emitted in punch-through mode; an
// all-opaque block uses the regular opaque mode. RGB and RGBA 8-bit input,
// max 8192 per dimension. A 3-channel input encodes like encodeBc1Opaque.
//
// Quality statistics cover the RGB error of opaque texels only; alpha is a
// hard classification at the threshold, not an estimated alpha error. Same
// transactional and gate rules as encodeBc1Opaque; alphaThreshold is any u8
// (0 = everything opaque, 255 = only alpha 255 is opaque).
Bc1Status encodeBc1PunchThrough(const Image& image, const Bc1Options& options, u8 alphaThreshold,
                                Bc1Image& out, Bc1Quality& quality);

// Punch-through mip chain: same level count and per-level budget/gate rules as
// encodeBc1MipChain, but every level is encoded with encodeBc1PunchThrough
// semantics and alpha is re-thresholded at alphaThreshold on every level.
// Downsampling differs from the opaque chain: RGB is averaged with the source
// alpha as weight (premultiplied box) and the alpha channel is averaged
// linearly, both with per-channel half-up rounding over the exact
// [x*w/dw, (x+1)*w/dw) footprint. If a footprint's alpha weights sum to zero,
// its RGB falls back to the unweighted box. This is plain byte-space
// filtering: no gamma awareness, and results can diverge from driver/tool mip
// chains. Same transactional rules as encodeBc1MipChain (quality on Success
// reports the base level; on QualityRejected the first failing level).
Bc1Status encodeBc1PunchThroughMipChain(const Image& image, const Bc1Options& options,
                                        u8 alphaThreshold, Bc1MipChain& out, Bc1Quality& quality);

// Assembles a complete in-memory DDS file (128-byte header + concatenated
// DXT1 payload) for a single-level image or a full mip chain. Validates that
// level dimensions halve to 1x1 and that every block payload is the exact
// ceil(w/4)*ceil(h/4)*8 bytes. On Success bytes is replaced; on failure bytes
// is unchanged. Writing the bytes to a file is the caller's job. The header is
// the legacy FourCC DXT1 form (no DX10 extension); no GPU capability is
// implied or checked. Punch-through chains need no special container: the
// legacy DXT1 header cannot distinguish 1-bit-alpha from opaque textures (the
// DDPF_ALPHAPIXELS hint bit is always set here) and the opaque/punch-through
// mode is carried per block in the payload.
Bc1Status writeBc1Dds(const Bc1MipChain& chain, std::vector<u8>& bytes,
                      usize maxBytes = 64U * 1024U * 1024U);

}  // namespace kimia
