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
// conversion, mip generation, normal-map or alpha support is provided.
//
// Rejects a texture when CPU-estimated quality exceeds either configured
// limit. This is not a perceptual guarantee, nor a guarantee of exact GPU
// decoding, filtering, edge, or mip behavior. On Success output and quality
// are replaced; on QualityRejected only quality is replaced. On all other
// failures neither output nor quality changes. Original image is not changed.
// Successful encoding is not proof that any renderer or GPU supports BC1.
Bc1Status encodeBc1Opaque(const Image& image, const Bc1Options& options, Bc1Image& out, Bc1Quality& quality);

}  // namespace kimia
