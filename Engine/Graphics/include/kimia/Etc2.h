#pragma once

#include <kimia/Image.h>

#include <vector>

namespace kimia {

// Raw ETC2 RGB8 blocks (8 bytes per 4x4 block, q0..q7 byte order of the
// Khronos OES_compressed_ETC1_RGB8_texture / OES_texture_compression_ETC2
// specs), one mip level, no container. Logical dimensions are not padded;
// texels outside the image in partial edge blocks are edge-replicated while
// encoding (per the ETC spec they are never sampled). Graphics APIs and
// devices impose their own dimension/capability/format restrictions.
//
// The encoder emits all five ETC2 RGB8 modes: individual, differential,
// T, H and planar (the best of the five per block by squared error). EAC
// alpha, punch-through alpha, sRGB variants and any container format are NOT
// implemented. Colors are treated as encoded byte values; no
// transfer-function, normal-map or HDR support is provided.
struct Etc2Image {
  i32 width = 0;
  i32 height = 0;
  std::vector<u8> blocks;
};

struct Etc2Quality {
  // Mean squared error over RGB decoded bytes of logical texels and the
  // maximum single-channel absolute error. Estimates use the CPU reference
  // decode, not GPU sampling.
  f64 meanSquaredError = 0.0;
  u8 maximumChannelError = 0U;
};

struct Etc2Options {
  usize maxOutputBytes = 64U * 1024U * 1024U;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
};

enum class Etc2Status {
  Success,
  InvalidInput,
  NotOpaque,
  BudgetExceeded,
  QualityRejected,
  AllocationFailure,
};

// Accepts RGB and RGBA 8-bit input with exact byte count and opaque alpha,
// max 8192 per dimension. Rejects a texture when CPU-estimated quality
// exceeds either configured limit. This is not a perceptual guarantee, nor a
// guarantee of exact GPU decoding, filtering, or mip behavior. On Success
// output and quality are replaced; on QualityRejected only quality is
// replaced. On all other failures neither output nor quality changes. The
// original image is not changed. Successful encoding is not proof that any
// renderer or GPU supports ETC2. Differential blocks never overflow (overflow
// patterns select T/H/planar per the ETC2 spec). The mode search is heuristic
// (least-squares planar; iterative cluster fit for T/H; Lloyd-style local
// search for individual/differential) — not an exhaustive optimum.
Etc2Status encodeEtc2Rgb(const Image& image, const Etc2Options& options, Etc2Image& out,
                         Etc2Quality& quality);

// ETC2 RGB mip chain: levels[0] is the base size, each next level is a
// byte-wise box average over the exact [x*w/dw, (x+1)*w/dw) footprint of the
// previous level (per-channel rounding, no gamma/premultiply awareness),
// halving down to 1x1 without dropping texels on odd sizes. Every level is
// encoded independently with the same options and must pass the quality gate
// or the whole call is QualityRejected. Level count is
// floor(log2(max(width, height))) + 1. Filtering differs from GPU-generated
// mips, so visual results can diverge from driver/tool mip chains.
struct Etc2MipChain {
  i32 width = 0;
  i32 height = 0;
  std::vector<Etc2Image> levels;
};

// Same input validation and transactional rules as encodeEtc2Rgb. On Success
// quality reports the base level and out is replaced. On QualityRejected only
// quality is replaced, with the statistics of the first level (base first)
// that exceeded the limits. Other failures leave both unchanged.
Etc2Status encodeEtc2RgbMipChain(const Image& image, const Etc2Options& options, Etc2MipChain& out,
                                 Etc2Quality& quality);

}  // namespace kimia
