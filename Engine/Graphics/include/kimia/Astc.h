#pragma once

#include <kimia/Image.h>

#include <vector>

namespace kimia {

// Opt-in ASTC (Adaptive Scalable Texture Compression) LDR 4x4 blocks (8.0
// bpp), one mip level, no container. Logical dimensions are not padded;
// texels outside the image in partial edge blocks are edge-replicated while
// encoding (they are never sampled). Colors are treated as encoded byte
// values; no transfer-function, HDR or premultiplied-alpha support.
//
// Decoder: all block modes, all weight ISE ranges, 1-4 partitions (hash
// partitioning), dual-plane, all LDR color endpoint modes (0, 1, 4, 5, 6,
// 8, 9, 10, 12, 13) and void-extent blocks. HDR endpoint modes (2, 3, 7,
// 11, 14, 15) are NOT implemented: such blocks decode to the documented
// error color. Illegal/reserved encodings decode to opaque black.
//
// Encoder (LDR only): constant blocks become exact void-extent blocks; other
// blocks use the best of a small candidate set (single partition, direct RGB
// / RGBA endpoint modes, a few weight grids and weight ranges) scored by
// decoding the candidate's own bytes. Multi-partition and dual-plane are
// decoded but never emitted.
struct AstcImage {
  i32 width = 0;
  i32 height = 0;
  std::vector<u8> blocks;  // 16 bytes per 4x4 block
};

struct AstcQuality {
  // Mean squared error over decoded bytes of logical texels and the maximum
  // single-channel absolute error. Estimates use the CPU reference decode,
  // not GPU sampling.
  f64 meanSquaredError = 0.0;
  u8 maximumChannelError = 0U;
};

struct AstcOptions {
  usize maxOutputBytes = 64U * 1024U * 1024U;
  f64 maxMeanSquaredError = 16.0;
  u8 maxChannelError = 16U;
};

enum class AstcStatus {
  Success = 0,
  InvalidInput = 1,
  NotOpaque = 2,        // RGB encode of an RGBA image with non-opaque alpha
  NoEncodableMode = 3,
  BudgetExceeded = 4,
  QualityRejected = 5,
};

// Decodes one 16-byte ASTC block to 16 RGBA pixels (row-major, t = y*4+x).
// Exposed for tests and tools; the encoder uses the same path for scoring.
void decodeAstcBlock(const u8 block[16], u8 outRgba[64]);

// Encodes the RGB channels of an image whose alpha channel (if present) must
// be fully opaque. On Success `out` is replaced and `quality` reports the
// measured error of the emitted bytes. The call is transactional: on any
// non-Success status, `out` and `quality` are left unchanged except that
// QualityRejected replaces `quality` with the measured (failing) values.
AstcStatus encodeAstcRgb(const Image& source, const AstcOptions& options, AstcImage& out,
                         AstcQuality& quality);

// Encodes RGBA (4-channel input required).
AstcStatus encodeAstcRgba(const Image& source, const AstcOptions& options, AstcImage& out,
                          AstcQuality& quality);

// Full mip chain (box downsampling, CPU, gamma-unaware), smallest level 1x1.
// The quality gate applies to every level: the first failing level decides
// and its statistics are reported. Transactional like the single-level APIs.
AstcStatus encodeAstcRgbMipChain(const Image& source, const AstcOptions& options,
                                 std::vector<AstcImage>& levels, AstcQuality& quality);
AstcStatus encodeAstcRgbaMipChain(const Image& source, const AstcOptions& options,
                                  std::vector<AstcImage>& levels, AstcQuality& quality);

}  // namespace kimia
