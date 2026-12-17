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

// T/H distance table (ETC2 spec).
const int kThDistances[8] = {3, 6, 11, 16, 23, 32, 41, 64};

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

// out.colors[t] for t = x*4 + y. Semantics per the ETC2 spec: T and H modes
// are selected by the sign-extension overflow of the first/second base byte;
// planar by the third. All 2^64 layouts decode to defined colors in T/H/
// planar, so false is only reported for the legacy ETC1 differential overflow.
struct RefBlock {
  int colors[16][3];
  int mode;  // 0=individual, 1=differential, 2=T, 3=H, 4=planar
};

int refSignext3(int v) { return v >= 4 ? v - 8 : v; }
int refExt6(int v) { return (v << 2) | ((v & 48) >> 4); }
int refExt7(int v) { return (v << 1) | ((v & 64) >> 6); }
bool refOverflow(int byte) { const int s = (byte >> 3) + refSignext3(byte & 7); return s < 0 || s > 31; }

bool refDecode(const u8* q, RefBlock& out) {
  const std::uint32_t indexWord = (static_cast<std::uint32_t>(q[4]) << 24) |
                                  (static_cast<std::uint32_t>(q[5]) << 16) |
                                  (static_cast<std::uint32_t>(q[6]) << 8) | q[7];
  const int diff = static_cast<int>((q[3] >> 1) & 1U);
  if (diff) {
    // ETC2 extended mode selection (diff bit 1). T: R overflows; H: G
    // overflows; planar: B overflows; otherwise a defined differential block.
    int g1 = (q[1] >> 4) & 15, b1 = (q[1] & 15);
    if (refOverflow(q[0])) {
      out.mode = 2;
      // T mode. C1 red is scattered by the R-overflow bit; C2 uses the same
      // four-bit fields as the H-mode layout.
      const int c1[3] = {static_cast<int>(((q[0] & 0x18) >> 1) | (q[0] & 3)), g1, b1};
      const int c2[3] = {(q[2] >> 4) & 15, q[2] & 15, (q[3] >> 4) & 15};
      const int dIdx = static_cast<int>(((q[3] & 12) >> 1) | (q[3] & 1));
      const int d = kThDistances[dIdx];
      const int e1[3] = {refExtend4(c1[0]), refExtend4(c1[1]), refExtend4(c1[2])};
      const int e2[3] = {refExtend4(c2[0]), refExtend4(c2[1]), refExtend4(c2[2])};
      int palette[4][3];
      for (int c = 0; c < 3; ++c) {
        palette[0][c] = e1[c];
        palette[1][c] = refClamp(e2[c] + d);
        palette[2][c] = e2[c];
        palette[3][c] = refClamp(e2[c] - d);
      }
      for (int t = 0; t < 16; ++t) {
        const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
        for (int c = 0; c < 3; ++c) out.colors[t][c] = palette[k][c];
      }
      return true;
    }
    const int gsum = (q[1] >> 3) + refSignext3(q[1] & 7);
    if (gsum < 0 || gsum > 31) {
      out.mode = 3;
      // H mode.
      const int c1[3] = {static_cast<int>((q[0] & 0x78) >> 3),
                         static_cast<int>(((q[0] & 7) << 1) | ((q[1] >> 4) & 1)),
                         static_cast<int>((q[1] & 8) | ((q[1] & 3) << 1) | ((q[2] >> 7) & 1))};
      const int c2[3] = {(q[2] >> 3) & 15, static_cast<int>(((q[2] & 7) << 1) | ((q[3] >> 7) & 1)),
                         (q[3] >> 3) & 15};
      // The distance LSB is implied by the color order (C1 >= C2 -> 1).
      std::uint32_t v1 = 0, v2 = 0;
      for (int c = 0; c < 3; ++c) {
        v1 = (v1 << 8) | static_cast<std::uint32_t>(refExtend4(c1[c]));
        v2 = (v2 << 8) | static_cast<std::uint32_t>(refExtend4(c2[c]));
      }
      const int implied = v1 >= v2 ? 1 : 0;
      const int dIdx = static_cast<int>((q[3] & 4) | ((q[3] & 1) << 1) | implied);
      const int d = kThDistances[dIdx];
      const int e1[3] = {refExtend4(c1[0]), refExtend4(c1[1]), refExtend4(c1[2])};
      const int e2[3] = {refExtend4(c2[0]), refExtend4(c2[1]), refExtend4(c2[2])};
      int palette[4][3];
      for (int c = 0; c < 3; ++c) {
        palette[0][c] = refClamp(e1[c] + d);
        palette[1][c] = refClamp(e1[c] - d);
        palette[2][c] = refClamp(e2[c] + d);
        palette[3][c] = refClamp(e2[c] - d);
      }
      for (int t = 0; t < 16; ++t) {
        const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
        for (int c = 0; c < 3; ++c) out.colors[t][c] = palette[k][c];
      }
      return true;
    }
    const int bsum = (q[2] >> 3) + refSignext3(q[2] & 7);
    if (bsum < 0 || bsum > 31) {
      out.mode = 4;
      // Planar mode.
      const int ro = (q[0] & 126) >> 1;
      const int go = static_cast<int>(((q[0] & 1) << 6) | ((q[1] & 126) >> 1));
      const int bo = static_cast<int>(((q[1] & 1) << 5) | (q[2] & 0x18) | ((q[2] & 3) << 1) |
                                      ((q[3] >> 7) & 1));
      const int rh = static_cast<int>(((q[3] & 0x7C) >> 1) | (q[3] & 1));
      const int gh = (q[4] & 0xFE) >> 1;
      const int bh = static_cast<int>(((q[4] & 1) << 5) | ((q[5] & 0xF8) >> 3));
      const int rv = static_cast<int>(((q[5] & 7) << 3) | ((q[6] >> 5) & 7));
      const int gv = static_cast<int>(((q[6] & 31) << 2) | ((q[7] >> 6) & 3));
      const int bv = q[7] & 63;
      const int RO = refExt6(ro), GO = refExt7(go), BO = refExt6(bo);
      const int RH = refExt6(rh), GH = refExt7(gh), BH = refExt6(bh);
      const int RV = refExt6(rv), GV = refExt7(gv), BV = refExt6(bv);
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const int t = x * 4 + y;
          const int pred[3] = {(x * (RH - RO) + y * (RV - RO) + 4 * RO + 2) >> 2,
                               (x * (GH - GO) + y * (GV - GO) + 4 * GO + 2) >> 2,
                               (x * (BH - BO) + y * (BV - BO) + 4 * BO + 2) >> 2};
          for (int c = 0; c < 3; ++c) out.colors[t][c] = refClamp(pred[c]);
        }
      }
      return true;
    }
  }
  // Defined ETC1 individual (diff 0) or differential (diff 1) mode.
  out.mode = diff;
  const int flip = static_cast<int>((q[3]) & 1U);
  const int cw1 = static_cast<int>((q[3] >> 5) & 7U);
  const int cw2 = static_cast<int>((q[3] >> 2) & 7U);
  int base1[3], base2[3];
  if (diff == 1) {
    const int v1[3] = {(q[0] >> 3) & 31, (q[1] >> 3) & 31, (q[2] >> 3) & 31};
    const int raw[3] = {q[0] & 7, q[1] & 7, q[2] & 7};
    for (int c = 0; c < 3; ++c) {
      const int d = refSignext3(raw[c]);  // 3-bit two's complement
      const int v2 = v1[c] + d;
      if (v2 < 0 || v2 > 31) return false;  // under/overflow: undefined per spec
      base1[c] = refExtend5(v1[c]);
      base2[c] = refExtend5(v2);  // extension happens after the addition
    }
  } else {
    base1[0] = refExtend4((q[0] >> 4) & 15);
    base1[1] = refExtend4((q[1] >> 4) & 15);
    base1[2] = refExtend4((q[2] >> 4) & 15);
    base2[0] = refExtend4(q[0] & 15);
    base2[1] = refExtend4(q[1] & 15);
    base2[2] = refExtend4(q[2] & 15);
  }
  for (int t = 0; t < 16; ++t) {
    const int msb = static_cast<int>((indexWord >> (16 + t)) & 1U);
    const int lsb = static_cast<int>((indexWord >> t) & 1U);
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

// ---------------------------------------------------------------------------
// ETC2 extended modes (T, H, planar). Hand-built blocks are validated against
// values computed directly from the spec bit layout; the encoder tests then
// verify it picks and correctly packs these modes on matching content.
// ---------------------------------------------------------------------------

KIMIA_TEST(etc2_t_mode_layout_roundtrip) {
  // C1 = (11,9,3) -> (187,153,51); C2 = (4,4,5) -> (68,68,85); distance index
  // 6 -> 41. Palette: 0=C1, 1=C2+41, 2=C2, 3=C2-41. R signature AB=2 CD=3
  // (sum 5 >= 4): bits 7..5 set, bit 2 clear.
  const u8 q[8] = {0xF3, 0x93, 0x44, 0x5E, 0x00, 0x06, 0x00, 0x05};
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(q, decoded));
  KIMIA_REQUIRE((decoded.mode) == (2));
  // index word 0x00060005: letter a=1, b=2, c=3, rest 0.
  const int expected[4][3] = {{109, 109, 126}, {68, 68, 85}, {27, 27, 44}, {187, 153, 51}};
  KIMIA_REQUIRE((decoded.colors[0][0]) == (expected[0][0]));
  KIMIA_REQUIRE((decoded.colors[0][1]) == (expected[0][1]));
  KIMIA_REQUIRE((decoded.colors[0][2]) == (expected[0][2]));
  for (int c = 0; c < 3; ++c) {
    KIMIA_REQUIRE((decoded.colors[1][c]) == (expected[1][c]));
    KIMIA_REQUIRE((decoded.colors[2][c]) == (expected[2][c]));
    for (int t = 3; t < 16; ++t) KIMIA_REQUIRE((decoded.colors[t][c]) == (expected[3][c]));
  }
}

KIMIA_TEST(etc2_h_mode_layout_and_implied_bit) {
  // C1 = (15,0,0) -> (255,0,0); C2 = (0,0,15) -> (0,0,255). The distance LSB
  // is implied: C1 >= C2 -> 1, so index bits (0,1,1) -> 3 -> distance 16.
  const u8 q[8] = {0x78, 0x04, 0x00, 0x7B, 0x00, 0x0C, 0x00, 0x0A};
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(q, decoded));
  KIMIA_REQUIRE((decoded.mode) == (3));
  // letters a=0, b=1, c=2, d=3.
  KIMIA_REQUIRE((decoded.colors[0][0]) == (255));
  KIMIA_REQUIRE((decoded.colors[0][1]) == (16));
  KIMIA_REQUIRE((decoded.colors[0][2]) == (16));
  KIMIA_REQUIRE((decoded.colors[1][0]) == (239));
  KIMIA_REQUIRE((decoded.colors[1][1]) == (0));
  KIMIA_REQUIRE((decoded.colors[2][2]) == (255));
  KIMIA_REQUIRE((decoded.colors[3][2]) == (239));
  KIMIA_REQUIRE((decoded.colors[4][0]) == (255));
  // Same stored distance bits with C1 < C2: the implied bit flips to 0, so
  // the index becomes 2 -> distance 11.
  const u8 swapped[8] = {0x00, 0xEB, 0xF8, 0x03, 0x00, 0x00, 0x00, 0x00};
  RefBlock decoded2{};
  KIMIA_REQUIRE(refDecode(swapped, decoded2));
  KIMIA_REQUIRE((decoded2.mode) == (3));
  KIMIA_REQUIRE((decoded2.colors[0][0]) == (11));
  KIMIA_REQUIRE((decoded2.colors[0][1]) == (11));
  KIMIA_REQUIRE((decoded2.colors[0][2]) == (255));
}

KIMIA_TEST(etc2_planar_layout_and_formula) {
  // Codewords ro=10, go=25, bo=15, rh=25, gh=75, bh=50, rv=20, gv=50, bv=30.
  // Extended values come from bit replication, so the expected colors are
  // computed from the raw codewords through the reference extension.
  const u8 q[8] = {0x94, 0x32, 0xEB, 0xB3, 0x97, 0x92, 0x8C, 0x9E};
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(q, decoded));
  KIMIA_REQUIRE((decoded.mode) == (4));
  KIMIA_REQUIRE(refExt6(10) == 40);   // replication pinned
  KIMIA_REQUIRE(refExt7(75) == 151);
  const int RO = refExt6(10), GO = refExt7(25), BO = refExt6(15);
  const int RH = refExt6(25), GH = refExt7(75), BH = refExt6(50);
  const int RV = refExt6(20), GV = refExt7(50), BV = refExt6(30);
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const int expected[3] = {
          (x * (RH - RO) + y * (RV - RO) + 4 * RO + 2) >> 2,
          (x * (GH - GO) + y * (GV - GO) + 4 * GO + 2) >> 2,
          (x * (BH - BO) + y * (BV - BO) + 4 * BO + 2) >> 2};
      for (int c = 0; c < 3; ++c) {
        KIMIA_REQUIRE((decoded.colors[x * 4 + y][c]) == (expected[c]));
      }
    }
  }
}

KIMIA_TEST(etc2_uses_planar_on_gradients) {
  // Smooth RGB planes; each 4x4 block is exactly a linear ramp, so the planar
  // mode must be selected and stay close to the source.
  Image source = image(12, 12, 3, 0, 0, 0);
  for (int y = 0; y < 12; ++y) {
    for (int x = 0; x < 12; ++x) {
      u8* p = source.at(x, y);
      p[0] = static_cast<u8>(20 + 16 * x);
      p[1] = static_cast<u8>(30 + 12 * y);
      p[2] = 90U;
    }
  }
  Etc2Options options;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  checkQualityMatches(source, output, quality);
  KIMIA_REQUIRE((quality.maximumChannelError) <= (8U));
  // The center block must decode as planar through the reference decoder.
  const u8* block = &output.blocks[(1U * 3U + 1U) * 8U];  // 12px wide -> 3 blocks
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(block, decoded));
  KIMIA_REQUIRE((decoded.mode) == (4));
}

KIMIA_TEST(etc2_uses_t_or_h_on_two_tone_blocks) {
  // Two interleaved color clusters with per-cluster intensity spread: a T or
  // H palette fits, single-plane ETC1 cannot.
  Image source = image(8, 8, 3, 0, 0, 0);
  const int bright[4][3] = {{250, 30, 30}, {200, 25, 25}, {150, 20, 20}, {175, 22, 22}};
  const int deep[4][3] = {{30, 30, 250}, {25, 25, 200}, {20, 20, 150}, {22, 22, 175}};
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      u8* p = source.at(x, y);
      const int* c = ((x + y) % 2 == 0) ? bright[(x / 2 + y / 2) % 4] : deep[(x / 2 + y / 2) % 4];
      p[0] = static_cast<u8>(c[0]);
      p[1] = static_cast<u8>(c[1]);
      p[2] = static_cast<u8>(c[2]);
    }
  }
  Etc2Options options;
  options.maxMeanSquaredError = 65025.0;  // no gate: this test asserts modes
  options.maxChannelError = 255U;
  Etc2Image output;
  Etc2Quality quality;
  KIMIA_REQUIRE(kimia::encodeEtc2Rgb(source, options, output, quality) == Etc2Status::Success);
  checkQualityMatches(source, output, quality);
  KIMIA_REQUIRE((quality.maximumChannelError) <= (64U));
  bool sawExtended = false;
  for (usize by = 0; by < 2U; ++by) {
    for (usize bx = 0; bx < 2U; ++bx) {
      RefBlock decoded{};
      KIMIA_REQUIRE(refDecode(&output.blocks[(by * 2U + bx) * 8U], decoded));
      if (decoded.mode == 2 || decoded.mode == 3) sawExtended = true;
    }
  }
  KIMIA_REQUIRE(sawExtended);
}
