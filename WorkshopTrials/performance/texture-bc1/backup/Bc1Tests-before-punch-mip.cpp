#include <kimia/Bc1.h>
#include <kimia_test.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace {
using kimia::Bc1Image;
using kimia::Bc1Options;
using kimia::Bc1Quality;
using kimia::Bc1Status;
using kimia::Image;
using kimia::u8;
using kimia::usize;

Image image(int width, int height, int channels, u8 r, u8 g, u8 b, u8 a = 255U) {
  Image result;
  result.width = width;
  result.height = height;
  result.channels = channels;
  for (int i = 0; i < width * height; ++i) {
    // push_back instead of insert({r,g,b}): GCC 12's optimizer emits a bogus
    // -Wstringop-overflow on inlined initializer_list inserts for some sizes.
    result.pixels.push_back(r);
    result.pixels.push_back(g);
    result.pixels.push_back(b);
    if (channels == 4) result.pixels.push_back(a);
  }
  return result;
}

// Independent test reader of opaque BC1 blocks, including packed selectors.
std::vector<u8> decode(const Bc1Image& bc) {
  const usize width = static_cast<usize>(bc.width), height = static_cast<usize>(bc.height);
  const usize blocksX = (width + 3U) / 4U;
  std::vector<u8> result(width * height * 3U);
  for (usize y = 0; y < height; ++y) for (usize x = 0; x < width; ++x) {
    const usize base = ((y / 4U) * blocksX + x / 4U) * 8U;
    const unsigned int e0 = static_cast<unsigned int>(bc.blocks[base]) | (static_cast<unsigned int>(bc.blocks[base + 1U]) << 8U);
    const unsigned int e1 = static_cast<unsigned int>(bc.blocks[base + 2U]) | (static_cast<unsigned int>(bc.blocks[base + 3U]) << 8U);
    KIMIA_REQUIRE(e0 > e1);
    const auto unpack = [](unsigned int c) {
      return std::array<int, 3>{{static_cast<int>(((c >> 11U) & 31U) * 255U + 15U) / 31,
                                 static_cast<int>(((c >> 5U) & 63U) * 255U + 31U) / 63,
                                 static_cast<int>((c & 31U) * 255U + 15U) / 31}};
    };
    const auto a = unpack(e0), b = unpack(e1);
    const usize index = (y % 4U) * 4U + x % 4U;
    const auto bits = static_cast<unsigned int>(bc.blocks[base + 4U + index / 4U]);
    const unsigned int select = (bits >> static_cast<unsigned int>((index % 4U) * 2U)) & 3U;
    for (usize c = 0; c < 3U; ++c) {
      const int v = select == 0U ? a[c] : select == 1U ? b[c] :
                    select == 2U ? (2 * a[c] + b[c] + 1) / 3 : (a[c] + 2 * b[c] + 1) / 3;
      result[(y * width + x) * 3U + c] = static_cast<u8>(v);
    }
  }
  return result;
}

void checkQuality(const Image& source, const Bc1Image& output, const Bc1Quality& quality) {
  const auto decoded = decode(output);
  kimia::u64 squared = 0U;
  int maximum = 0;
  for (usize i = 0; i < decoded.size() / 3U; ++i) for (usize c = 0; c < 3U; ++c) {
    const int delta = static_cast<int>(decoded[i * 3U + c]) -
                      static_cast<int>(source.pixels[i * static_cast<usize>(source.channels) + c]);
    squared += static_cast<kimia::u64>(delta * delta);
    maximum = std::max(maximum, std::abs(delta));
  }
  KIMIA_REQUIRE(std::abs(quality.meanSquaredError - static_cast<double>(squared) / static_cast<double>(decoded.size())) < 1e-10);
  KIMIA_REQUIRE(quality.maximumChannelError == maximum);
}
}

KIMIA_TEST(bc1_known_red_green_block_and_selector_order) {
  auto source = image(4, 4, 3, 255, 0, 0);
  for (int y = 0; y < 4; ++y) for (int x = 1; x < 4; x += 2) {
    u8* p = source.at(x, y); p[0] = 0; p[1] = 255;
  }
  Bc1Image encoded;
  Bc1Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, encoded, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(encoded.blocks == std::vector<u8>({0x00, 0xf8, 0xe0, 0x07, 0x44, 0x44, 0x44, 0x44}));
  KIMIA_REQUIRE(decode(encoded) == source.pixels);
  KIMIA_REQUIRE(quality.meanSquaredError == 0.0 && quality.maximumChannelError == 0U);
}

KIMIA_TEST(bc1_black_white_and_rgb565_constant_blocks) {
  for (const auto c : {std::array<u8, 3>{0U, 0U, 0U}, std::array<u8, 3>{255U, 255U, 255U},
                       std::array<u8, 3>{8U, 28U, 206U}}) {
    const auto source = image(4, 4, 4, c[0], c[1], c[2]);
    Bc1Image encoded;
    Bc1Quality quality;
    KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, encoded, quality) == Bc1Status::Success);
    KIMIA_REQUIRE(encoded.width == 4 && encoded.height == 4 && encoded.blocks.size() == 8U);
    checkQuality(source, encoded, quality);
  }
}

KIMIA_TEST(bc1_edge_blocks_and_quality_statistics) {
  auto source = image(5, 3, 3, 0, 0, 0);
  for (int y = 0; y < 3; ++y) for (int x = 0; x < 5; ++x) {
    u8* p = source.at(x, y);
    p[0] = static_cast<u8>(x * 31 + y * 4);
    p[1] = static_cast<u8>(y * 60);
    p[2] = static_cast<u8>(x * 9);
  }
  Bc1Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255;
  Bc1Image output;
  Bc1Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, options, output, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(output.width == 5 && output.height == 3 && output.blocks.size() == 16U);
  checkQuality(source, output, quality);
}

KIMIA_TEST(bc1_rejects_transparency_and_bad_input_transactionally) {
  Bc1Image output;
  output.width = 99;
  output.blocks = {1U, 2U};
  Bc1Quality quality{123.0, 88U};
  auto source = image(4, 4, 4, 10, 20, 30);
  source.pixels[3] = 254U;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, output, quality) == Bc1Status::NotOpaque);
  KIMIA_REQUIRE(output.width == 99 && output.blocks == std::vector<u8>({1U, 2U}) && quality.meanSquaredError == 123.0);
  source.pixels.pop_back();
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, output, quality) == Bc1Status::InvalidInput);
  source = image(4, 4, 3, 10, 20, 30);
  Bc1Options bad;
  bad.maxMeanSquaredError = std::numeric_limits<double>::quiet_NaN();
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, bad, output, quality) == Bc1Status::InvalidInput);
  bad.maxMeanSquaredError = -1.0;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, bad, output, quality) == Bc1Status::InvalidInput);
  source.width = 8193;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, output, quality) == Bc1Status::InvalidInput);
  KIMIA_REQUIRE(output.width == 99 && output.blocks == std::vector<u8>({1U, 2U}) && quality.maximumChannelError == 88U);
}

KIMIA_TEST(bc1_rejects_budget_and_quality_without_changing_output) {
  auto source = image(4, 4, 3, 30, 50, 80);
  Bc1Image output;
  output.width = 99;
  output.blocks = {1U, 2U};
  Bc1Quality quality{123.0, 88U};
  Bc1Options options;
  options.maxOutputBytes = 7U;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, options, output, quality) == Bc1Status::BudgetExceeded);
  KIMIA_REQUIRE(output.width == 99 && quality.meanSquaredError == 123.0);
  options.maxOutputBytes = 8U;
  options.maxMeanSquaredError = 0.0;
  options.maxChannelError = 0U;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, options, output, quality) == Bc1Status::QualityRejected);
  KIMIA_REQUIRE(output.width == 99 && output.blocks == std::vector<u8>({1U, 2U}));
  KIMIA_REQUIRE(quality.meanSquaredError > 0.0 && quality.maximumChannelError > 0U);
}

KIMIA_TEST(bc1_randomized_layout_error_and_determinism) {
  unsigned int seed = 0x123abcU;
  for (int height = 1; height <= 9; ++height) for (int width = 1; width <= 13; ++width) {
    auto source = image(width, height, 3, 0, 0, 0);
    for (auto& value : source.pixels) { seed = 1664525U * seed + 1013904223U; value = static_cast<u8>(seed >> 24U); }
    Bc1Options options;
    options.maxMeanSquaredError = 65025.0;
    options.maxChannelError = 255U;
    Bc1Image output, second;
    Bc1Quality quality, other;
    KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, options, output, quality) == Bc1Status::Success);
    KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, options, second, other) == Bc1Status::Success);
    KIMIA_REQUIRE(output.blocks == second.blocks && quality.meanSquaredError == other.meanSquaredError);
    KIMIA_REQUIRE(output.blocks.size() == static_cast<usize>((width + 3) / 4) * static_cast<usize>((height + 3) / 4) * 8U);
    checkQuality(source, output, quality);
  }
}

// --- mip chain, punch-through alpha, and DDS container ---

namespace {
using kimia::Bc1MipChain;
using kimia::u32;

// Independent reader for both BC1 modes: color0 > color1 is opaque 4-color,
// color0 <= color1 is punch-through with selector 3 transparent. Returns RGBA.
std::vector<u8> decodeRgba(const Bc1Image& bc) {
  const usize width = static_cast<usize>(bc.width), height = static_cast<usize>(bc.height);
  const usize blocksX = (width + 3U) / 4U;
  std::vector<u8> result(width * height * 4U);
  for (usize y = 0; y < height; ++y) for (usize x = 0; x < width; ++x) {
    const usize base = ((y / 4U) * blocksX + x / 4U) * 8U;
    const unsigned int e0 = static_cast<unsigned int>(bc.blocks[base]) | (static_cast<unsigned int>(bc.blocks[base + 1U]) << 8U);
    const unsigned int e1 = static_cast<unsigned int>(bc.blocks[base + 2U]) | (static_cast<unsigned int>(bc.blocks[base + 3U]) << 8U);
    const auto unpack = [](unsigned int c) {
      return std::array<int, 3>{{static_cast<int>(((c >> 11U) & 31U) * 255U + 15U) / 31,
                                 static_cast<int>(((c >> 5U) & 63U) * 255U + 31U) / 63,
                                 static_cast<int>((c & 31U) * 255U + 15U) / 31}};
    };
    const auto a = unpack(e0), b = unpack(e1);
    const bool punchThrough = e0 <= e1;
    const usize index = (y % 4U) * 4U + x % 4U;
    const auto bits = static_cast<unsigned int>(bc.blocks[base + 4U + index / 4U]);
    const auto select = static_cast<unsigned int>((bits >> ((index % 4U) * 2U)) & 3U);
    u8* out = &result[(y * width + x) * 4U];
    if (punchThrough && select == 3U) {
      out[0] = out[1] = out[2] = 0U; out[3] = 0U;
      continue;
    }
    for (usize c = 0; c < 3U; ++c) {
      int v;
      if (select == 0U) v = a[c];
      else if (select == 1U) v = b[c];
      else if (punchThrough) v = (a[c] + b[c]) / 2;
      else v = select == 2U ? (2 * a[c] + b[c] + 1) / 3 : (a[c] + 2 * b[c] + 1) / 3;
      out[c] = static_cast<u8>(v);
    }
    out[3] = 255U;
  }
  return result;
}

u32 read32(const std::vector<u8>& bytes, usize offset) {
  return static_cast<u32>(bytes[offset]) | (static_cast<u32>(bytes[offset + 1U]) << 8U) |
         (static_cast<u32>(bytes[offset + 2U]) << 16U) | (static_cast<u32>(bytes[offset + 3U]) << 24U);
}

bool samePixels(const Image& a, const Image& b) {
  return a.width == b.width && a.height == b.height && a.channels == b.channels && a.pixels == b.pixels;
}

Image checkerAlpha() {
  Image source = image(4, 4, 4, 0, 0, 0);
  for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
    u8* p = source.at(x, y);
    p[0] = static_cast<u8>(x * 60 + 3);
    p[1] = static_cast<u8>(y * 60 + 7);
    p[2] = 30U;
    p[3] = ((x + y) % 2 == 0) ? 0U : 255U;
  }
  return source;
}
}

KIMIA_TEST(bc1_mip_chain_structure_and_base_level) {
  const auto source = image(10, 6, 3, 12, 34, 56);
  const Image original = source;
  Bc1MipChain chain;
  Bc1Quality quality{123.0, 88U};
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, {}, chain, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(samePixels(source, original));
  KIMIA_REQUIRE(chain.width == 10 && chain.height == 6);
  KIMIA_REQUIRE(chain.levels.size() == 4U);  // 10x6, 5x3, 2x1, 1x1
  KIMIA_REQUIRE(chain.levels[0].width == 10 && chain.levels[0].height == 6 && chain.levels[0].blocks.size() == 48U);
  KIMIA_REQUIRE(chain.levels[1].width == 5 && chain.levels[1].height == 3 && chain.levels[1].blocks.size() == 16U);
  KIMIA_REQUIRE(chain.levels[2].width == 2 && chain.levels[2].height == 1 && chain.levels[2].blocks.size() == 8U);
  KIMIA_REQUIRE(chain.levels[3].width == 1 && chain.levels[3].height == 1 && chain.levels[3].blocks.size() == 8U);
  Bc1Image direct;
  Bc1Quality directQuality;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, direct, directQuality) == Bc1Status::Success);
  KIMIA_REQUIRE(chain.levels[0].blocks == direct.blocks);
  KIMIA_REQUIRE(quality.meanSquaredError == directQuality.meanSquaredError &&
                quality.maximumChannelError == directQuality.maximumChannelError);
}

KIMIA_TEST(bc1_mip_chain_box_filter_and_edge_clamp) {
  // 2x2 with three whites and one (253,253,253): the box average is exactly
  // white ((255*3 + 253 + 2) / 4 = 255), so the 1x1 level must decode white.
  auto source = image(2, 2, 3, 255, 255, 255);
  source.at(1, 1)[0] = source.at(1, 1)[1] = source.at(1, 1)[2] = 253U;
  Bc1MipChain chain;
  Bc1Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, {}, chain, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(chain.levels.size() == 2U);
  const auto levelOne = decode(chain.levels[1]);
  KIMIA_REQUIRE(levelOne == std::vector<u8>({255U, 255U, 255U}));

  // 3x1: all three source texels must feed the 1x1 average ((0+0+255+1)/3 =
  // 85), so the level must equal an independent encode of (85,85,85).
  auto row = image(3, 1, 3, 0, 0, 0);
  row.at(2, 0)[0] = row.at(2, 0)[1] = row.at(2, 0)[2] = 255U;
  Bc1MipChain rowChain;
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(row, {}, rowChain, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(rowChain.levels.size() == 2U);
  KIMIA_REQUIRE(rowChain.levels[1].width == 1 && rowChain.levels[1].height == 1);
  Bc1Image expectedAverage;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(image(1, 1, 3, 85, 85, 85), {}, expectedAverage, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(rowChain.levels[1].blocks == expectedAverage.blocks);

  Bc1MipChain single;
  const auto one = image(1, 1, 3, 9, 9, 9);
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(one, {}, single, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(single.levels.size() == 1U);
}

KIMIA_TEST(bc1_mip_chain_gate_checks_every_level) {
  // Base level encodes exactly (black/white endpoints), but the 1x1 box
  // average (64,64,64) is not palette-representable, so a zero gate must pass
  // the base and reject at the second level.
  auto source = image(2, 2, 3, 0, 0, 0);
  source.at(1, 1)[0] = source.at(1, 1)[1] = source.at(1, 1)[2] = 255U;
  Bc1Options gate;
  gate.maxMeanSquaredError = 0.0;
  gate.maxChannelError = 0U;
  Bc1Image direct;
  Bc1Quality directQuality;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, gate, direct, directQuality) == Bc1Status::Success);
  KIMIA_REQUIRE(directQuality.meanSquaredError == 0.0 && directQuality.maximumChannelError == 0U);
  Bc1MipChain chain;
  chain.width = 99;
  Bc1Quality quality{123.0, 88U};
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, gate, chain, quality) == Bc1Status::QualityRejected);
  KIMIA_REQUIRE(chain.width == 99 && chain.levels.empty());
  KIMIA_REQUIRE(quality.meanSquaredError > 0.0 && quality.maximumChannelError > 0U);
  Bc1Options generous;
  generous.maxMeanSquaredError = 65025.0;
  generous.maxChannelError = 255U;
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, generous, chain, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(chain.levels.size() == 2U && quality.meanSquaredError == 0.0);
}

KIMIA_TEST(bc1_mip_chain_rejects_budget_and_bad_input) {
  const auto source = image(8, 8, 3, 40, 50, 60);
  Bc1MipChain chain;
  chain.width = 99;
  Bc1Quality quality{123.0, 88U};
  Bc1Options options;
  options.maxOutputBytes = 55U;  // 32 + 8 + 8 + 8 = 56 bytes needed
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, options, chain, quality) == Bc1Status::BudgetExceeded);
  KIMIA_REQUIRE(chain.width == 99 && quality.meanSquaredError == 123.0);
  options.maxOutputBytes = 56U;
  options.maxMeanSquaredError = std::numeric_limits<double>::quiet_NaN();
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, options, chain, quality) == Bc1Status::InvalidInput);
  options.maxMeanSquaredError = 16.0;
  auto transparent = image(4, 4, 4, 1, 2, 3);
  transparent.pixels[7] = 0U;
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(transparent, options, chain, quality) == Bc1Status::NotOpaque);
  KIMIA_REQUIRE(chain.width == 99 && quality.meanSquaredError == 123.0);
}

KIMIA_TEST(bc1_punch_through_modes_and_transparency) {
  const auto source = checkerAlpha();
  Bc1Image output;
  Bc1Quality quality;
  Bc1Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(source, options, 128U, output, quality) == Bc1Status::Success);
  const unsigned int e0 = static_cast<unsigned int>(output.blocks[0]) | (static_cast<unsigned int>(output.blocks[1]) << 8U);
  const unsigned int e1 = static_cast<unsigned int>(output.blocks[2]) | (static_cast<unsigned int>(output.blocks[3]) << 8U);
  KIMIA_REQUIRE(e0 <= e1);  // punch-through mode
  const auto decoded = decodeRgba(output);
  for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
    const u8* p = &decoded[static_cast<usize>(y * 4 + x) * 4U];
    KIMIA_REQUIRE(p[3] == source.at(x, y)[3]);  // hard 1-bit classification
  }

  auto clear = image(4, 4, 4, 200, 100, 50, 0U);
  Bc1Image empty;
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(clear, {}, 128U, empty, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(empty.blocks[0] == 0U && empty.blocks[1] == 0U && empty.blocks[2] == 0U && empty.blocks[3] == 0U);
  for (usize i = 4; i < 8U; ++i) KIMIA_REQUIRE(empty.blocks[i] == 255U);  // all selectors 3
}

KIMIA_TEST(bc1_punch_through_threshold_and_opaque_parity) {
  auto source = image(4, 4, 4, 10, 20, 30, 255U);
  source.at(0, 0)[3] = 0U;
  source.at(1, 0)[3] = 127U;
  source.at(2, 0)[3] = 128U;
  Bc1Image output;
  Bc1Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(source, {}, 128U, output, quality) == Bc1Status::Success);
  auto decoded = decodeRgba(output);
  KIMIA_REQUIRE(decoded[3] == 0U && decoded[7] == 0U && decoded[11] == 255U && decoded[15] == 255U);
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(source, {}, 255U, output, quality) == Bc1Status::Success);
  decoded = decodeRgba(output);
  KIMIA_REQUIRE(decoded[3] == 0U && decoded[7] == 0U && decoded[11] == 0U && decoded[15] == 255U);

  // threshold 0 makes everything opaque: identical to the opaque encoder.
  const auto opaque = image(6, 5, 3, 0, 0, 0);
  Image varied = opaque;
  unsigned int seed = 7U;
  for (auto& value : varied.pixels) { seed = 1664525U * seed + 1013904223U; value = static_cast<u8>(seed >> 24U); }
  Bc1Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Bc1Image viaPunch, viaOpaque;
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(varied, options, 0U, viaPunch, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(varied, options, viaOpaque, quality) == Bc1Status::Success);
  KIMIA_REQUIRE(viaPunch.blocks == viaOpaque.blocks);
}

KIMIA_TEST(bc1_punch_through_quality_counts_opaque_texels_only) {
  auto source = checkerAlpha();
  Bc1Image output;
  Bc1Quality quality;
  Bc1Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  KIMIA_REQUIRE(kimia::encodeBc1PunchThrough(source, options, 128U, output, quality) == Bc1Status::Success);
  const auto decoded = decodeRgba(output);
  kimia::u64 squared = 0U;
  int maximum = 0;
  usize opaqueCount = 0U;
  for (usize i = 0; i < decoded.size() / 4U; ++i) {
    if (source.pixels[i * 4U + 3U] < 128U) { KIMIA_REQUIRE(decoded[i * 4U + 3U] == 0U); continue; }
    ++opaqueCount;
    for (usize c = 0; c < 3U; ++c) {
      const int delta = static_cast<int>(decoded[i * 4U + c]) - static_cast<int>(source.pixels[i * 4U + c]);
      squared += static_cast<kimia::u64>(delta * delta);
      maximum = std::max(maximum, std::abs(delta));
    }
  }
  KIMIA_REQUIRE(opaqueCount == 8U);
  KIMIA_REQUIRE(std::abs(quality.meanSquaredError - static_cast<double>(squared) / static_cast<double>(opaqueCount * 3U)) < 1e-10);
  KIMIA_REQUIRE(quality.maximumChannelError == maximum);
}

KIMIA_TEST(bc1_dds_header_and_payload_round_trip) {
  const auto source = image(10, 6, 3, 12, 34, 56);
  Bc1MipChain chain;
  Bc1Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc1MipChain(source, {}, chain, quality) == Bc1Status::Success);
  std::vector<u8> bytes{1U, 2U};
  KIMIA_REQUIRE(kimia::writeBc1Dds(chain, bytes) == Bc1Status::Success);
  KIMIA_REQUIRE(bytes.size() == 128U + 48U + 16U + 8U + 8U);
  KIMIA_REQUIRE(bytes[0] == 'D' && bytes[1] == 'D' && bytes[2] == 'S' && bytes[3] == ' ');
  KIMIA_REQUIRE(read32(bytes, 4U) == 124U);
  KIMIA_REQUIRE(read32(bytes, 8U) == 0xA1007U);  // + MIPMAPCOUNT over the single-level flags
  KIMIA_REQUIRE(read32(bytes, 12U) == 6U && read32(bytes, 16U) == 10U);
  KIMIA_REQUIRE(read32(bytes, 20U) == 48U && read32(bytes, 28U) == 4U);
  KIMIA_REQUIRE(read32(bytes, 76U) == 32U && read32(bytes, 80U) == 4U && read32(bytes, 84U) == 0x31545844U);
  KIMIA_REQUIRE(read32(bytes, 108U) == 0x401008U);  // TEXTURE | COMPLEX | MIPMAP
  usize offset = 128U;
  for (const auto& level : chain.levels) {
    for (usize i = 0; i < level.blocks.size(); ++i) KIMIA_REQUIRE(bytes[offset + i] == level.blocks[i]);
    offset += level.blocks.size();
  }

  Bc1Image single;
  Bc1Quality singleQuality;
  KIMIA_REQUIRE(kimia::encodeBc1Opaque(source, {}, single, singleQuality) == Bc1Status::Success);
  Bc1MipChain oneLevel;
  oneLevel.width = single.width;
  oneLevel.height = single.height;
  oneLevel.levels.push_back(single);
  KIMIA_REQUIRE(kimia::writeBc1Dds(oneLevel, bytes) == Bc1Status::Success);
  KIMIA_REQUIRE(bytes.size() == 128U + 48U);
  KIMIA_REQUIRE(read32(bytes, 8U) == 0x81007U && read32(bytes, 28U) == 1U && read32(bytes, 108U) == 0x1000U);

  std::vector<u8> sentinel{9U, 8U};
  Bc1MipChain broken = oneLevel;
  broken.levels[0].blocks.push_back(0U);
  KIMIA_REQUIRE(kimia::writeBc1Dds(broken, sentinel) == Bc1Status::InvalidInput);
  broken = chain;
  broken.levels[2].width = 3;
  KIMIA_REQUIRE(kimia::writeBc1Dds(broken, sentinel) == Bc1Status::InvalidInput);
  broken = chain;
  broken.levels.resize(2U);  // must continue down to 1x1
  KIMIA_REQUIRE(kimia::writeBc1Dds(broken, sentinel) == Bc1Status::InvalidInput);
  broken = oneLevel;
  broken.width = 0;
  KIMIA_REQUIRE(kimia::writeBc1Dds(broken, sentinel) == Bc1Status::InvalidInput);
  KIMIA_REQUIRE(kimia::writeBc1Dds(oneLevel, sentinel, 140U) == Bc1Status::BudgetExceeded);
  KIMIA_REQUIRE(sentinel == std::vector<u8>({9U, 8U}));
}
