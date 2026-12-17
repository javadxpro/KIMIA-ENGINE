#include <kimia/Etc2.h>
#include <kimia_test.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {
using kimia::Etc2Image;
using kimia::Etc2Options;
using kimia::Etc2Quality;
using kimia::Etc2Status;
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

// ---------------------------------------------------------------------------
// Independent reference decoder, written directly from the Khronos
// OES_compressed_ETC1_RGB8_texture spec (Tables 3.17.1a-c, 3.17.2, 3.17.3 and
// Figures 3.9.1-3.9.3). Deliberately a different code path from the engine's
// internal decode: explicit spec-order tables and explicit (msb, lsb)
// mapping. Also flags differential blocks whose 5-bit sums under/overflow
// (behavior undefined per spec) — the encoder must never emit one.
// Pixel letters a..p map column-major: t = x*4 + y.
// ---------------------------------------------------------------------------

// Table 3.17.2 in spec column order (-b, -a, +a, +b).
const int kSpecTables[8][4] = {
    {-8, -2, 2, 8},        {-17, -5, 5, 17},      {-29, -9, 9, 29},    {-42, -13, 13, 42},
    {-60, -18, 18, 60},    {-80, -24, 24, 80},    {-106, -33, 33, 106}, {-183, -47, 47, 183}};

// Table 3.17.3: pixel index (msb, lsb) selects the table entry.
int refModifier(int table, int msb, int lsb) {
  if (msb == 0 && lsb == 0) return kSpecTables[table][2];  // +a (small positive)
  if (msb == 0 && lsb == 1) return kSpecTables[table][3];  // +b (large positive)
  if (msb == 1 && lsb == 0) return kSpecTables[table][1];  // -a (small negative)
  return kSpecTables[table][0];                            // -b (large negative)
}

int refExtend4(int v) { return v * 17; }
int refExtend5(int v) { return (v << 3) | (v >> 2); }
int refClamp(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

// out.colors[t] for t = x*4 + y. Returns false on undefined (overflowing)
// blocks.
struct RefBlock {
  int colors[16][3];
};

bool refDecode(const u8* q, RefBlock& out) {
  std::uint64_t word = 0;
  for (int i = 0; i < 8; ++i) word = (word << 8) | static_cast<std::uint64_t>(q[i]);
  const int diff = static_cast<int>((word >> 33) & 1U);
  const int flip = static_cast<int>((word >> 32) & 1U);
  const int cw1 = static_cast<int>((word >> 37) & 7U);
  const int cw2 = static_cast<int>((word >> 34) & 7U);
  int base1[3], base2[3];
  if (diff == 1) {
    const int v1[3] = {static_cast<int>((word >> 59) & 31U), static_cast<int>((word >> 51) & 31U),
                       static_cast<int>((word >> 43) & 31U)};
    const int raw[3] = {static_cast<int>((word >> 56) & 7U), static_cast<int>((word >> 48) & 7U),
                        static_cast<int>((word >> 40) & 7U)};
    for (int c = 0; c < 3; ++c) {
      const int d = raw[c] >= 4 ? raw[c] - 8 : raw[c];  // 3-bit two's complement
      const int v2 = v1[c] + d;
      if (v2 < 0 || v2 > 31) return false;  // under/overflow: undefined per spec
      base1[c] = refExtend5(v1[c]);
      base2[c] = refExtend5(v2);  // extension happens after the addition
    }
  } else {
    base1[0] = refExtend4(static_cast<int>((word >> 60) & 15U));
    base1[1] = refExtend4(static_cast<int>((word >> 52) & 15U));
    base1[2] = refExtend4(static_cast<int>((word >> 44) & 15U));
    base2[0] = refExtend4(static_cast<int>((word >> 56) & 15U));
    base2[1] = refExtend4(static_cast<int>((word >> 48) & 15U));
    base2[2] = refExtend4(static_cast<int>((word >> 40) & 15U));
  }
  for (int t = 0; t < 16; ++t) {
    const int msb = static_cast<int>((word >> (16 + t)) & 1U);
    const int lsb = static_cast<int>((word >> t) & 1U);
    // Figure 3.9.2/3.9.3: flip=0 splits left/right (2x4), flip=1 top/bottom.
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    const int* base = first ? base1 : base2;
    const int table = first ? cw1 : cw2;
    const int m = refModifier(table, msb, lsb);
    for (int c = 0; c < 3; ++c) out.colors[t][c] = refClamp(base[c] + m);
  }
  return true;
}

RefBlock refDecodeOrZero(const u8* q) {
  RefBlock out{};
  if (!refDecode(q, out)) out = RefBlock{};
  return out;
}

bool allBlocksValid(const Etc2Image& output) {
  for (usize b = 0; b < output.blocks.size(); b += 8U) {
    RefBlock decoded{};
    if (!refDecode(&output.blocks[b], decoded)) return false;
  }
  return true;
}

// Recompute quality from the reference decode over logical texels only.
void checkQualityMatches(const Image& source, const Etc2Image& output, const Etc2Quality& quality) {
  const usize width = static_cast<usize>(source.width), height = static_cast<usize>(source.height);
  const usize channels = static_cast<usize>(source.channels);
  const usize blocksX = (width + 3U) / 4U;
  kimia::u64 squared = 0U;
  int maximum = 0;
  for (usize by = 0; by < (height + 3U) / 4U; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      const auto decoded = refDecodeOrZero(&output.blocks[(by * blocksX + bx) * 8U]);
      for (usize y = 0; y < 4U; ++y) {
        for (usize x = 0; x < 4U; ++x) {
          const usize px = bx * 4U + x, py = by * 4U + y;
          if (px >= width || py >= height) continue;
          const u8* pixel = &source.pixels[(py * width + px) * channels];
          const usize t = x * 4U + y;
          for (usize c = 0; c < 3U; ++c) {
            const int delta = decoded.colors[t][c] - static_cast<int>(pixel[c]);
            squared += static_cast<kimia::u64>(delta * delta);
            if (std::abs(delta) > maximum) maximum = std::abs(delta);
          }
        }
      }
    }
  }
  const double mse = static_cast<double>(squared) / static_cast<double>(width * height * 3U);
  KIMIA_REQUIRE(std::abs(quality.meanSquaredError - mse) < 1e-10);
  KIMIA_REQUIRE(quality.maximumChannelError == maximum);
}

void write64(std::uint64_t word, u8* q) {
  for (int i = 0; i < 8; ++i) q[i] = static_cast<u8>((word >> (56 - 8 * i)) & 255U);
}

std::vector<u8> blockFromWord(std::uint64_t word) {
  std::vector<u8> q(8U, 0U);
  write64(word, q.data());
  return q;
}
}  // namespace

KIMIA_TEST(etc2_reference_decoder_spec_examples) {
  // (a) Individual mode, spec example: R1=14, G1=3, B1=8 extend to
  // (238, 51, 136). R2=G2=B2=0. cw1=2 (offsets +/-9, +/-29), cw2=0, all
  // indices 00 -> +a. flip=0: letters t<8 use base1.
  std::uint64_t word = 0;
  word |= (14ULL << 60) | (0ULL << 56);           // R1, R2
  word |= (3ULL << 52) | (0ULL << 48);            // G1, G2
  word |= (8ULL << 44) | (0ULL << 40);            // B1, B2
  word |= (2ULL << 37) | (0ULL << 34);            // cw1, cw2
  word |= 0ULL << 33;                             // diffbit = 0
  word |= 0ULL << 32;                             // flipbit = 0
  const auto q = blockFromWord(word);
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(q.data(), decoded));
  for (int t = 0; t < 16; ++t) {
    if (t < 8) {
      KIMIA_REQUIRE(decoded.colors[t][0] == 247 && decoded.colors[t][1] == 60 && decoded.colors[t][2] == 145);
    } else {
      KIMIA_REQUIRE(decoded.colors[t][0] == 2 && decoded.colors[t][1] == 2 && decoded.colors[t][2] == 2);
    }
  }

  // (b) Differential mode, spec example: R1'=28 (->231), dR=-4 (->24 ->198);
  // G1'=4 (->33), dG=2 (->6 ->49); B1'=3 (->24), dB=0 (->24). All indices 00,
  // cw1=cw2=0 -> +2.
  word = 0;
  word |= (28ULL << 59) | (4ULL << 56);           // R1', dR2 = 100b = -4
  word |= (4ULL << 51) | (2ULL << 48);            // G1', dG2 = 2
  word |= (3ULL << 43) | (0ULL << 40);            // B1', dB2 = 0
  word |= (0ULL << 37) | (0ULL << 34);
  word |= 1ULL << 33;                             // diffbit = 1
  word |= 0ULL << 32;                             // flipbit = 0
  const auto qd = blockFromWord(word);
  KIMIA_REQUIRE(refDecode(qd.data(), decoded));
  for (int t = 0; t < 16; ++t) {
    if (t < 8) {
      KIMIA_REQUIRE(decoded.colors[t][0] == 233 && decoded.colors[t][1] == 35 && decoded.colors[t][2] == 26);
    } else {
      KIMIA_REQUIRE(decoded.colors[t][0] == 200 && decoded.colors[t][1] == 51 && decoded.colors[t][2] == 26);
    }
  }

  // (c) Spec modifier mapping example: table 2 with pixel index 01b (msb=0,
  // lsb=1) selects +29. Letter d (t=3) carries that index; all others 00 (+9).
  word = 0;
  word |= (10ULL << 60) | (10ULL << 56);          // both bases (170, 170, 170)
  word |= (10ULL << 52) | (10ULL << 48);
  word |= (10ULL << 44) | (10ULL << 40);
  word |= (2ULL << 37) | (2ULL << 34);            // both tables = 2
  word |= 0ULL << 33;
  word |= 0ULL << 32;
  word |= 0ULL << (16 + 3);                       // msb of letter d = 0
  word |= 1ULL << 3;                              // lsb of letter d = 1
  const auto qm = blockFromWord(word);
  KIMIA_REQUIRE(refDecode(qm.data(), decoded));
  for (int t = 0; t < 16; ++t) {
    const int expected = t == 3 ? 170 + 29 : 170 + 9;
    KIMIA_REQUIRE(decoded.colors[t][0] == expected);
  }
}

KIMIA_TEST(etc2_constant_block_bounds_and_determinism) {
  // Exact extend_4to8 grid color from the spec example.
  auto source = image(4, 4, 4, 238, 51, 136);
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(output.blocks.size() == 8U);
  KIMIA_REQUIRE(allBlocksValid(output));
  const auto decoded = refDecodeOrZero(output.blocks.data());
  for (int t = 0; t < 16; ++t) {
    for (int c = 0; c < 3; ++c) {
      const int expected = c == 0 ? 238 : (c == 1 ? 51 : 136);
      KIMIA_REQUIRE(std::abs(decoded.colors[t][c] - expected) <= 2);  // local search bound: +/-2 table
    }
  }
  checkQualityMatches(source, output, quality);
  // Determinism: identical bytes on a second encode.
  Etc2Image again;
  Etc2Quality againQuality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, again, againQuality) == Etc2Status::Success);
  KIMIA_REQUIRE(again.blocks == output.blocks);
  // Off-grid constant color keeps a small residual and reports it exactly
  // (100 = 102 - 2 via table 0's -a entry: zero error).
  auto offGrid = image(4, 4, 3, 100, 100, 100);
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(offGrid, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(offGrid, output, quality);
  KIMIA_REQUIRE(quality.maximumChannelError <= 2U);
  // A harder off-grid triple: local search is not exhaustive, so only a loose
  // bound is guaranteed (the exact measured error is in quality).
  auto mixed = image(4, 4, 3, 100, 63, 7);
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(mixed, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(mixed, output, quality);
  KIMIA_REQUIRE(quality.maximumChannelError <= 8U);
}

KIMIA_TEST(etc2_quality_matches_reference_decode) {
  Image source = image(9, 7, 4, 0, 0, 0);
  for (int y = 0; y < 7; ++y) {
    for (int x = 0; x < 9; ++x) {
      u8* p = source.at(x, y);
      p[0] = static_cast<u8>((x * 41 + y * 17 + 3) % 256);
      p[1] = static_cast<u8>((x * 11 + y * 59 + 7) % 256);
      p[2] = static_cast<u8>((x * 97 + y * 23 + 1) % 256);
    }
  }
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(output.blocks.size() == 3U * 2U * 8U);  // ceil(9/4) x ceil(7/4) blocks
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(source, output, quality);
  // 3-channel input takes the same path.
  Image rgb = image(9, 7, 3, 0, 0, 0);
  for (int y = 0; y < 7; ++y) {
    for (int x = 0; x < 9; ++x) {
      u8* p = rgb.at(x, y);
      p[0] = static_cast<u8>((x * 41 + y * 17 + 3) % 256);
      p[1] = static_cast<u8>((x * 11 + y * 59 + 7) % 256);
      p[2] = static_cast<u8>((x * 97 + y * 23 + 1) % 256);
    }
  }
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(rgb, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(rgb, output, quality);
}

KIMIA_TEST(etc2_split_blocks_use_both_subblocks) {
  // Vertical split inside one 4x4 block (flip=0 divides left/right 2x4).
  Image source = image(4, 4, 3, 250, 30, 30);
  for (int y = 0; y < 4; ++y) {
    for (int x = 2; x < 4; ++x) {
      u8* p = source.at(x, y);
      p[0] = 30U;
      p[1] = 220U;
      p[2] = 60U;
    }
  }
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  const auto decoded = refDecodeOrZero(output.blocks.data());
  for (int t = 0; t < 16; ++t) {
    const int x = t / 4;
    const int er = x < 2 ? 250 : 30, eg = x < 2 ? 30 : 220, eb = x < 2 ? 30 : 60;
    KIMIA_REQUIRE(std::abs(decoded.colors[t][0] - er) <= 4);
    KIMIA_REQUIRE(std::abs(decoded.colors[t][1] - eg) <= 4);
    KIMIA_REQUIRE(std::abs(decoded.colors[t][2] - eb) <= 4);
  }
  checkQualityMatches(source, output, quality);

  // Horizontal split inside one 4x4 block (flip=1 divides top/bottom 4x2).
  Image horizontal = image(4, 4, 3, 250, 30, 30);
  for (int y = 2; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      u8* p = horizontal.at(x, y);
      p[0] = 30U;
      p[1] = 220U;
      p[2] = 60U;
    }
  }
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(horizontal, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  const auto decodedH = refDecodeOrZero(output.blocks.data());
  for (int t = 0; t < 16; ++t) {
    const int y = t % 4;
    const int er = y < 2 ? 250 : 30, eg = y < 2 ? 30 : 220, eb = y < 2 ? 30 : 60;
    KIMIA_REQUIRE(std::abs(decodedH.colors[t][0] - er) <= 4);
    KIMIA_REQUIRE(std::abs(decodedH.colors[t][1] - eg) <= 4);
    KIMIA_REQUIRE(std::abs(decodedH.colors[t][2] - eb) <= 4);
  }
  checkQualityMatches(horizontal, output, quality);
}

KIMIA_TEST(etc2_edge_replication_partial_blocks) {
  auto source = image(5, 3, 3, 90, 140, 200);
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(output.blocks.size() == 16U);  // ceil(5/4) x ceil(3/4) = 2 x 1 blocks
  KIMIA_REQUIRE(allBlocksValid(output));
  const auto decoded = refDecodeOrZero(output.blocks.data());
  for (int t = 0; t < 16; ++t) {
    const int x = t / 4, y = t % 4;
    if (x < 5 && y < 3) {
      KIMIA_REQUIRE(std::abs(decoded.colors[t][0] - 90) <= 4);
      KIMIA_REQUIRE(std::abs(decoded.colors[t][1] - 140) <= 4);
      KIMIA_REQUIRE(std::abs(decoded.colors[t][2] - 200) <= 4);
    }
  }
  checkQualityMatches(source, output, quality);
}

KIMIA_TEST(etc2_never_emits_undefined_blocks) {
  // Extremes on both subblocks make naive differential fits overflow; the
  // encoder must clamp instead of emitting spec-undefined blocks.
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  for (int pattern = 0; pattern < 3; ++pattern) {
    Image source = image(8, 8, 3, 0, 0, 0);
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        u8* p = source.at(x, y);
        bool extreme;
        if (pattern == 0) extreme = ((x / 2) + (y / 2)) % 2 == 0;
        else if (pattern == 1) extreme = (x + y) % 2 == 0;
        else extreme = x < 4;
        if (extreme) {
          p[0] = 255U;
          p[1] = 255U;
          p[2] = 255U;
        }
      }
    }
    Etc2Image output;
    Etc2Quality quality;
    KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
    KIMIA_REQUIRE(allBlocksValid(output));
    checkQualityMatches(source, output, quality);
  }
}

KIMIA_TEST(etc2_mip_chain_structure_base_and_gate) {
  Image source = image(8, 8, 4, 0, 0, 0);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      u8* p = source.at(x, y);
      if (x < 4 && y < 4) {
        p[0] = 255U;
      } else if (x >= 4 && y < 4) {
        p[1] = 255U;
      } else if (x < 4) {
        p[0] = p[1] = p[2] = 255U;
      }
    }
  }
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  kimia::Etc2MipChain chain;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2RgbMipChain(source, options, chain, quality) == Etc2Status::Success);
  KIMIA_REQUIRE(chain.width == 8 && chain.height == 8 && chain.levels.size() == 4U);
  const int dims[4] = {8, 4, 2, 1};
  for (int i = 0; i < 4; ++i) {
    KIMIA_REQUIRE(chain.levels[static_cast<usize>(i)].width == dims[i]);
    KIMIA_REQUIRE(chain.levels[static_cast<usize>(i)].height == dims[i]);
  }
  KIMIA_REQUIRE(chain.levels[0].blocks.size() == 32U);
  KIMIA_REQUIRE(chain.levels[1].blocks.size() == 8U);
  KIMIA_REQUIRE(chain.levels[2].blocks.size() == 8U);
  KIMIA_REQUIRE(chain.levels[3].blocks.size() == 8U);
  for (const auto& level : chain.levels) KIMIA_REQUIRE(allBlocksValid(level));
  // Base level equals the single-level encode exactly.
  Etc2Image single;
  Etc2Quality singleQuality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, single, singleQuality) == Etc2Status::Success);
  KIMIA_REQUIRE(chain.levels[0].blocks == single.blocks);
  KIMIA_REQUIRE(quality.meanSquaredError == singleQuality.meanSquaredError &&
                quality.maximumChannelError == singleQuality.maximumChannelError);
  // Determinism of the whole chain.
  kimia::Etc2MipChain again;
  KIMIA_REQUIRE(kimia::encodeEtc2RgbMipChain(source, options, again, quality) == Etc2Status::Success);
  for (usize i = 0; i < chain.levels.size(); ++i) {
    KIMIA_REQUIRE(again.levels[i].blocks == chain.levels[i].blocks);
  }
  // Tight gate: the base level passes, level 1 (all four colors in one block)
  // fails -> QualityRejected with the failing level's statistics.
  Etc2Options tight;
  tight.maxMeanSquaredError = 1.0;
  tight.maxChannelError = 255U;
  kimia::Etc2MipChain sentinel;
  sentinel.width = 77;
  Etc2Quality measured;
  measured.meanSquaredError = -1.0;
  KIMIA_REQUIRE(kimia::encodeEtc2RgbMipChain(source, tight, sentinel, measured) ==
                Etc2Status::QualityRejected);
  KIMIA_REQUIRE(sentinel.width == 77 && sentinel.levels.empty());
  KIMIA_REQUIRE(measured.meanSquaredError > 1.0);
}

KIMIA_TEST(etc2_rejects_invalid_inputs_transactionally) {
  Etc2Image sentinel;
  sentinel.width = 42;
  Etc2Quality quality;
  quality.meanSquaredError = -1.0;
  auto good = image(4, 4, 3, 10, 20, 30);
  auto nonOpaque = image(4, 4, 4, 10, 20, 30, 7U);
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(nonOpaque, {}, sentinel, quality) == Etc2Status::NotOpaque);
  KIMIA_REQUIRE(sentinel.width == 42 && quality.meanSquaredError == -1.0);
  Image badChannels;
  badChannels.width = 4;
  badChannels.height = 4;
  badChannels.channels = 2;
  badChannels.pixels.assign(32U, 7U);
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(badChannels, {}, sentinel, quality) == Etc2Status::InvalidInput);
  KIMIA_REQUIRE(sentinel.width == 42 && quality.meanSquaredError == -1.0);
  auto huge = image(8193, 1, 3, 1, 2, 3);
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(huge, {}, sentinel, quality) == Etc2Status::InvalidInput);
  Image wrongSize = good;
  wrongSize.pixels.pop_back();
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(wrongSize, {}, sentinel, quality) == Etc2Status::InvalidInput);
  KIMIA_REQUIRE(sentinel.width == 42 && quality.meanSquaredError == -1.0);
  Etc2Options badOptions;
  badOptions.maxMeanSquaredError = -1.0;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(good, badOptions, sentinel, quality) == Etc2Status::InvalidInput);
  KIMIA_REQUIRE(sentinel.width == 42 && quality.meanSquaredError == -1.0);
  Etc2Options budget;
  budget.maxMeanSquaredError = 65025.0;
  budget.maxChannelError = 255U;
  budget.maxOutputBytes = 7U;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(good, budget, sentinel, quality) == Etc2Status::BudgetExceeded);
  KIMIA_REQUIRE(sentinel.width == 42 && quality.meanSquaredError == -1.0);
  kimia::Etc2MipChain chainSentinel;
  chainSentinel.width = 55;
  KIMIA_REQUIRE(kimia::encodeEtc2RgbMipChain(nonOpaque, {}, chainSentinel, quality) ==
                Etc2Status::NotOpaque);
  KIMIA_REQUIRE(chainSentinel.width == 55 && quality.meanSquaredError == -1.0);
}
