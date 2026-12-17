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
    result.pixels.insert(result.pixels.end(), {r, g, b});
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
