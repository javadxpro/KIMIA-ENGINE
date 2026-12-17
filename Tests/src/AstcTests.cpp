#include <kimia/Astc.h>

#include "kimia_test.h"

#include <array>
#include <cmath>
#include <cstring>
#include <vector>

using kimia::AstcImage;
using kimia::AstcOptions;
using kimia::AstcQuality;
using kimia::AstcStatus;
using kimia::Image;
using kimia::test::near;

#define CHECK(expr) KIMIA_REQUIRE(expr)
#define CHECK_EQ(a, b) KIMIA_REQUIRE((a) == (b))

namespace {

Image makeImage(int width, int height, int channels) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = static_cast<kimia::u8>(channels);
  image.pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height) *
                          static_cast<size_t>(channels),
                      0U);
  return image;
}

Image gradientImage(int width, int height, int channels) {
  // A pure 1D ramp along x (different slopes per channel): well within the
  // reach of the single-partition encoder, so quality gates stay meaningful.
  Image image = makeImage(width, height, channels);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      kimia::u8* pixel =
          &image.pixels[(static_cast<size_t>(y) * static_cast<size_t>(width) +
                         static_cast<size_t>(x)) *
                        static_cast<size_t>(channels)];
      pixel[0] = static_cast<kimia::u8>((x * 255) / std::max(1, width - 1));
      pixel[1] = static_cast<kimia::u8>((x * 128) / std::max(1, width - 1));
      pixel[2] = static_cast<kimia::u8>((x * 64) / std::max(1, width - 1));
      if (channels == 4) pixel[3] = static_cast<kimia::u8>((x * 255) / std::max(1, width - 1));
    }
  }
  return image;
}

bool blocksEqual(const AstcImage& a, const AstcImage& b) {
  return a.width == b.width && a.height == b.height && a.blocks == b.blocks;
}

double decodeMse(const Image& source, const AstcImage& decoded, int channelCount) {
  const size_t width = static_cast<size_t>(source.width);
  const size_t height = static_cast<size_t>(source.height);
  const size_t channels = static_cast<size_t>(source.channels);
  const size_t channelsOut = static_cast<size_t>(channelCount);
  const size_t blocksX = (width + 3U) / 4U;
  double squared = 0.0;
  for (size_t by = 0; by < (height + 3U) / 4U; ++by) {
    for (size_t bx = 0; bx < blocksX; ++bx) {
      kimia::u8 pixels[64];
      kimia::decodeAstcBlock(&decoded.blocks[(by * blocksX + bx) * 16U], pixels);
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const size_t px = bx * 4U + static_cast<size_t>(x);
          const size_t py = by * 4U + static_cast<size_t>(y);
          if (px >= width || py >= height) continue;
          const kimia::u8* pixel = &source.pixels[(py * width + px) * channels];
          for (size_t c = 0; c < channelsOut; ++c) {
            const size_t index =
                (static_cast<size_t>(y) * 4U + static_cast<size_t>(x)) * 4U + c;
            const double d = static_cast<int>(pixels[index]) - pixel[c];
            squared += d * d;
          }
        }
      }
    }
  }
  return squared / static_cast<double>(width * height * channelsOut);
}

void checkUniform(const kimia::u8* rgba, int t, int r, int g, int b, int a) {
  CHECK_EQ(static_cast<int>(rgba[t * 4 + 0]), r);
  CHECK_EQ(static_cast<int>(rgba[t * 4 + 1]), g);
  CHECK_EQ(static_cast<int>(rgba[t * 4 + 2]), b);
  CHECK_EQ(static_cast<int>(rgba[t * 4 + 3]), a);
}

// Manual blocks (bytes computed from the ASTC bit layout, independent of the
// engine's packer).
constexpr std::array<kimia::u8, 16> kVoidExtent = {0xFC, 0xFD, 0xFF, 0xFF, 0xFF, 0xFF,
                                                   0xFF, 0xFF, 0x0A, 0x0A, 0x14, 0x14,
                                                   0x1E, 0x1E, 0x28, 0x28};
constexpr std::array<kimia::u8, 16> kCem8ZeroWeights = {0x13, 0x02, 0x15, 0x90, 0x29, 0x2C,
                                                        0x3D, 0xC8, 0x00, 0x00, 0x00, 0x00,
                                                        0x00, 0x00, 0x00, 0x00};
constexpr std::array<kimia::u8, 16> kCem8BlueContract = {0x13, 0x02, 0x91, 0x15, 0x2C, 0x29,
                                                         0xC8, 0x3C, 0x00, 0x00, 0x00, 0x00,
                                                         0x00, 0x00, 0x00, 0x00};
constexpr std::array<kimia::u8, 16> kCem12ZeroWeights = {0x13, 0x82, 0x0B, 0x12, 0x0C, 0x14,
                                                         0x0E, 0x16, 0x10, 0x18, 0x00, 0x00,
                                                         0x00, 0x00, 0x00, 0x00};
constexpr std::array<kimia::u8, 16> kIllegalGrid = {0x1F, 0x03, 0x01, 0x00, 0x00, 0x00,
                                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                     0x00, 0x00, 0x00, 0x00};
// Dual-plane 3x10 grid, CEM 0 (regression pin, verified against the
// google/astc-codec decoder): exercises grid sizes above 16 points.
constexpr std::array<kimia::u8, 16> kDualPlaneLargeGrid = {0x39, 0x05, 0x88, 0x44, 0x74, 0xF2,
                                                           0x12, 0xF6, 0xF3, 0x3F, 0xF5, 0x15,
                                                           0xD5, 0x8C, 0x40, 0x76};

}  // namespace

KIMIA_TEST(astc_void_extent_decodes_exact_color) {
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kVoidExtent.data(), rgba);
  for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 10, 20, 30, 40);
}

KIMIA_TEST(astc_manual_cem8_zero_weights_decodes_endpoint0) {
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kCem8ZeroWeights.data(), rgba);
  for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 10, 20, 30, 255);
}

KIMIA_TEST(astc_manual_cem8_blue_contract_applies) {
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kCem8BlueContract.data(), rgba);
  // Fields (200,150,100) / (10,20,30): s1 < s0 -> swap + blue contract
  // on both endpoints; weight 0 selects e0 = (20, 25, 30).
  for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 20, 25, 30, 255);
}

KIMIA_TEST(astc_manual_cem12_alpha_decodes) {
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kCem12ZeroWeights.data(), rgba);
  for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 5, 6, 7, 8);
}

KIMIA_TEST(astc_illegal_block_decodes_opaque_black) {
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kIllegalGrid.data(), rgba);
  // 2x2 weight grid needs fewer than 24 weight bits: illegal encoding.
  for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 0, 0, 0, 255);
}

KIMIA_TEST(astc_dual_plane_large_grid_matches_reference) {
  // 3x10 weight grid (30 points, dual plane): values pinned from the
  // google/astc-codec LDR decoder. Covers grid sizes beyond 4x4 and the
  // dual-plane weight stream pairing.
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(kDualPlaneLargeGrid.data(), rgba);
  const int expected[16][4] = {
      {32, 32, 32, 255}, {32, 41, 32, 255}, {32, 41, 32, 255}, {32, 32, 32, 255},
      {39, 39, 39, 255}, {43, 34, 43, 255}, {45, 34, 45, 255}, {45, 39, 45, 255},
      {45, 32, 45, 255}, {36, 36, 36, 255}, {32, 41, 32, 255}, {32, 45, 32, 255},
      {45, 32, 45, 255}, {36, 32, 36, 255}, {34, 36, 34, 255}, {39, 45, 39, 255},
  };
  for (int t = 0; t < 16; ++t) {
    for (int c = 0; c < 4; ++c) CHECK_EQ(static_cast<int>(rgba[t * 4 + c]), expected[t][c]);
  }
}

KIMIA_TEST(astc_rejects_invalid_inputs_transactionally) {
  AstcOptions gate;
  gate.maxMeanSquaredError = 0.0;
  gate.maxChannelError = 0;
  AstcImage sink;
  AstcImage untouched;
  untouched.width = 3;
  untouched.blocks = {1U, 2U};
  sink = untouched;
  AstcQuality quality;
  Image zero = makeImage(0, 4, 3);
  CHECK(kimia::encodeAstcRgb(zero, AstcOptions{}, sink, quality) == AstcStatus::InvalidInput);
  Image wide = makeImage(4, 8200, 3);
  CHECK(kimia::encodeAstcRgb(wide, AstcOptions{}, sink, quality) == AstcStatus::InvalidInput);
  Image wrongChannels = makeImage(4, 4, 2);
  CHECK(kimia::encodeAstcRgb(wrongChannels, AstcOptions{}, sink, quality) ==
        AstcStatus::InvalidInput);
  Image rgbaForRgb = makeImage(4, 4, 4);
  rgbaForRgb.pixels[3] = 7U;
  CHECK(kimia::encodeAstcRgb(rgbaForRgb, AstcOptions{}, sink, quality) ==
        AstcStatus::NotOpaque);
  CHECK(kimia::encodeAstcRgba(makeImage(4, 4, 3), AstcOptions{}, sink, quality) ==
        AstcStatus::InvalidInput);
  Image wrongLength = makeImage(4, 4, 3);
  wrongLength.pixels.pop_back();
  CHECK(kimia::encodeAstcRgb(wrongLength, AstcOptions{}, sink, quality) ==
        AstcStatus::InvalidInput);
  AstcOptions negative;
  negative.maxMeanSquaredError = -1.0;
  CHECK(kimia::encodeAstcRgb(gradientImage(4, 4, 3), negative, sink, quality) ==
        AstcStatus::InvalidInput);
  CHECK(blocksEqual(sink, untouched));
}

KIMIA_TEST(astc_constant_block_is_void_extent_and_exact) {
  Image image = makeImage(6, 6, 4);
  for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
    image.pixels[i + 0] = 10U;
    image.pixels[i + 1] = 20U;
    image.pixels[i + 2] = 30U;
    image.pixels[i + 3] = 40U;
  }
  AstcOptions gate;
  gate.maxMeanSquaredError = 0.0;
  gate.maxChannelError = 0;
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgba(image, gate, out, quality) == AstcStatus::Success);
  CHECK(near(quality.meanSquaredError, 0.0));
  CHECK_EQ(static_cast<int>(quality.maximumChannelError), 0);
  const size_t blocks = ((6U + 3U) / 4U) * ((6U + 3U) / 4U);
  CHECK_EQ(out.blocks.size(), blocks * 16U);
  // 6x6 -> 2x2 blocks, all constant: every block must be a void extent and
  // decode back to the exact color.
  kimia::u8 rgba[64];
  for (size_t b = 0; b < blocks; ++b) {
    kimia::decodeAstcBlock(&out.blocks[b * 16U], rgba);
    for (int t = 0; t < 16; ++t) checkUniform(rgba, t, 10, 20, 30, 40);
  }
}

KIMIA_TEST(astc_rgb_lossy_quality_gate_and_bytes) {
  Image image = gradientImage(8, 8, 3);
  AstcOptions gate;
  gate.maxMeanSquaredError = 8.0;
  gate.maxChannelError = 16;
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::Success);
  CHECK_EQ(out.width, 8);
  CHECK_EQ(out.height, 8);
  CHECK_EQ(out.blocks.size(), 64U);
  CHECK(quality.meanSquaredError <= 8.0);
  CHECK(quality.maximumChannelError <= 16);
  // The reported quality must match an independent decode of the bytes.
  CHECK(near(decodeMse(image, out, 3), quality.meanSquaredError, 1e-9));
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(out.blocks.data(), rgba);
  for (int t = 0; t < 16; ++t) CHECK_EQ(static_cast<int>(rgba[t * 4 + 3]), 255);
}

KIMIA_TEST(astc_rgba_alpha_is_encoded) {
  Image image = gradientImage(8, 4, 4);
  AstcOptions gate;
  gate.maxMeanSquaredError = 8.0;
  gate.maxChannelError = 16;
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgba(image, gate, out, quality) == AstcStatus::Success);
  CHECK(quality.meanSquaredError <= 8.0);
  CHECK(near(decodeMse(image, out, 4), quality.meanSquaredError, 1e-9));
  // Alpha varies across the block columns; a decoder that drops alpha would
  // make the decode MSE disagree with the reported quality above. Also spot
  // check the alpha range of the first block.
  kimia::u8 rgba[64];
  kimia::decodeAstcBlock(out.blocks.data(), rgba);
  int alphaMin = 255, alphaMax = 0;
  for (int t = 0; t < 16; ++t) {
    alphaMin = std::min(alphaMin, static_cast<int>(rgba[t * 4 + 3]));
    alphaMax = std::max(alphaMax, static_cast<int>(rgba[t * 4 + 3]));
  }
  CHECK(alphaMax > alphaMin);
}

KIMIA_TEST(astc_quality_gate_rejects_transactionally) {
  // 8-wide steps (255/7) cannot be hit exactly, so a zero gate must reject.
  Image image = gradientImage(8, 8, 3);
  AstcOptions gate;
  gate.maxMeanSquaredError = 0.0;  // impossible for a lossy gradient
  gate.maxChannelError = 0;
  AstcImage out;
  AstcImage untouched;
  untouched.width = 3;
  untouched.blocks = {1U};
  out = untouched;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::QualityRejected);
  CHECK(blocksEqual(out, untouched));
  std::vector<AstcImage> levels;
  levels.push_back(untouched);
  CHECK(kimia::encodeAstcRgbMipChain(image, gate, levels, quality) ==
        AstcStatus::QualityRejected);
  CHECK_EQ(levels.size(), 1U);
  CHECK(blocksEqual(levels[0], untouched));
}

KIMIA_TEST(astc_mip_chain_structure_base_and_gate) {
  Image image = gradientImage(16, 8, 3);
  AstcOptions gate;
  gate.maxMeanSquaredError = 8.0;
  gate.maxChannelError = 16;
  std::vector<AstcImage> levels;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgbMipChain(image, gate, levels, quality) == AstcStatus::Success);
  CHECK_EQ(levels.size(), 5U);
  CHECK_EQ(levels[0].width, 16);
  CHECK_EQ(levels[0].height, 8);
  CHECK_EQ(levels[0].blocks.size(), 4U * 2U * 16U);
  CHECK_EQ(levels[1].width, 8);
  CHECK_EQ(levels[1].height, 4);
  CHECK_EQ(levels[1].blocks.size(), 2U * 1U * 16U);
  CHECK_EQ(levels[2].width, 4);
  CHECK_EQ(levels[2].height, 2);
  CHECK_EQ(levels[3].width, 2);
  CHECK_EQ(levels[3].height, 1);
  CHECK_EQ(levels[4].width, 1);
  CHECK_EQ(levels[4].height, 1);
  for (const AstcImage& level : levels) CHECK_EQ(level.blocks.size() % 16U, 0U);
  CHECK(quality.meanSquaredError <= 8.0);
  CHECK(quality.maximumChannelError <= 16);
  CHECK(near(decodeMse(image, levels[0], 3), quality.meanSquaredError, 1e-9));
}

KIMIA_TEST(astc_budget_and_partial_blocks) {
  Image image = gradientImage(8, 8, 3);
  AstcOptions gate;
  gate.maxMeanSquaredError = 8.0;
  gate.maxChannelError = 16;
  gate.maxOutputBytes = 63U;
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::BudgetExceeded);
  gate.maxOutputBytes = 64U;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::Success);
  // 5x3 needs 2x1 blocks = 32 bytes, with edge replication into the partial
  // right/bottom block.
  Image partial = gradientImage(5, 3, 3);
  AstcImage partialOut;
  CHECK(kimia::encodeAstcRgb(partial, gate, partialOut, quality) == AstcStatus::Success);
  CHECK_EQ(partialOut.blocks.size(), 32U);
  CHECK(near(decodeMse(partial, partialOut, 3), quality.meanSquaredError, 1e-9));
  std::vector<AstcImage> levels;
  gate.maxOutputBytes = 8U;
  CHECK(kimia::encodeAstcRgbMipChain(image, gate, levels, quality) ==
        AstcStatus::BudgetExceeded);
}

KIMIA_TEST(astc_encoding_is_deterministic) {
  Image image = gradientImage(7, 5, 3);
  AstcOptions gate;  // generous gate: this test pins byte determinism only
  AstcImage a, b;
  AstcQuality qa, qb;
  CHECK(kimia::encodeAstcRgb(image, gate, a, qa) == AstcStatus::Success);
  CHECK(kimia::encodeAstcRgb(image, gate, b, qb) == AstcStatus::Success);
  CHECK(blocksEqual(a, b));
  CHECK(near(qa.meanSquaredError, qb.meanSquaredError));
}

KIMIA_TEST(astc_two_dimensional_content_reports_honest_quality) {
  // A small 2D gradient is hard for a single-partition 1D ramp: the encoder
  // must still succeed under a generous gate and report the true error (this
  // documents the known limitation rather than hiding it).
  Image image = makeImage(8, 8, 3);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      kimia::u8* pixel = &image.pixels[(static_cast<size_t>(y) * 8U + static_cast<size_t>(x)) * 3U];
      pixel[0] = static_cast<kimia::u8>((x * 255) / 7);
      pixel[1] = static_cast<kimia::u8>((y * 255) / 7);
      pixel[2] = static_cast<kimia::u8>(((x + y) * 255) / 14);
    }
  }
  AstcOptions gate;
  gate.maxMeanSquaredError = 1e9;
  gate.maxChannelError = 255;
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::Success);
  CHECK(quality.meanSquaredError > 16.0);  // honest: the gate would reject it
  CHECK(near(decodeMse(image, out, 3), quality.meanSquaredError, 1e-9));
  AstcOptions strict;
  strict.maxMeanSquaredError = 16.0;
  strict.maxChannelError = 16;
  AstcImage rejected;
  AstcImage untouched;
  untouched.width = 3;
  untouched.blocks = {1U};
  rejected = untouched;
  CHECK(kimia::encodeAstcRgb(image, strict, rejected, quality) == AstcStatus::QualityRejected);
  CHECK(blocksEqual(rejected, untouched));
}

KIMIA_TEST(astc_max_image_size_within_budget) {
  AstcOptions gate;
  gate.maxMeanSquaredError = 16.0;
  gate.maxChannelError = 16;
  gate.maxOutputBytes = 16ULL * 1024ULL * 1024ULL;
  Image image = gradientImage(64, 64, 3);
  AstcImage out;
  AstcQuality quality;
  CHECK(kimia::encodeAstcRgb(image, gate, out, quality) == AstcStatus::Success);
  CHECK_EQ(out.blocks.size(), 16U * 16U * 16U);
  CHECK(quality.meanSquaredError <= 16.0);
  CHECK(quality.maximumChannelError <= 16);
}
