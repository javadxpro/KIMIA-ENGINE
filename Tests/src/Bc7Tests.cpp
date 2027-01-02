#include <kimia/Bc7.h>
#include <kimia_test.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
using kimia::Bc7Image;
using kimia::Bc7MipChain;
using kimia::Bc7Options;
using kimia::Bc7Quality;
using kimia::Bc7Status;
using kimia::Image;
using kimia::u8;
using kimia::usize;

Image image(int width, int height, int channels, u8 r, u8 g, u8 b, u8 a = 255U) {
  Image result;
  result.width = width;
  result.height = height;
  result.channels = channels;
  for (int i = 0; i < width * height; ++i) {
    result.pixels.push_back(r);
    result.pixels.push_back(g);
    result.pixels.push_back(b);
    if (channels == 4) result.pixels.push_back(a);
  }
  return result;
}

// ---------------------------------------------------------------------------
// Independent reference decoder, written directly from the Direct3D 11 BC7
// format reference semantics (validated against the bcdec reference decoder
// during development). Deliberately a different code path from the engine's
// internal decode. Texel order t = y * 4 + x.
// ---------------------------------------------------------------------------

const int kRefWeights2[4] = {0, 21, 43, 64};
const int kRefWeights3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
const int kRefWeights4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
const int kRefColorBits[8] = {4, 6, 5, 7, 5, 7, 7, 5};
const int kRefAlphaBits[8] = {0, 0, 0, 0, 6, 8, 7, 5};

const int* refWeights(int bits) {
  if (bits == 2) return kRefWeights2;
  return bits == 3 ? kRefWeights3 : kRefWeights4;
}

int refExpand(int value, int bits) {
  const int x = value << (8 - bits);
  return x | (x >> bits);
}

int refLerp(int a, int b, int w) { return (a * (64 - w) + b * w + 32) >> 6; }

struct RefBlock {
  int colors[16][4];
  int mode = -1;
};

// Partition tables (subset id + 0x80 on fix-up texels), row-major.
// Generated from bcdec.h partition tables (iOrange/bcdec, MIT/Unlicense).
// Values: subset id (0..2) with 0x80 flag on the subset fix-up (anchor)
// texel, in row-major order t = y*4 + x.
const u8 kRefPart2[64][16] = {
    {128,0,1,1,0,0,1,1,0,0,1,1,0,0,1,129},
    {128,0,0,1,0,0,0,1,0,0,0,1,0,0,0,129},
    {128,1,1,1,0,1,1,1,0,1,1,1,0,1,1,129},
    {128,0,0,1,0,0,1,1,0,0,1,1,0,1,1,129},
    {128,0,0,0,0,0,0,1,0,0,0,1,0,0,1,129},
    {128,0,1,1,0,1,1,1,0,1,1,1,1,1,1,129},
    {128,0,0,1,0,0,1,1,0,1,1,1,1,1,1,129},
    {128,0,0,0,0,0,0,1,0,0,1,1,0,1,1,129},
    {128,0,0,0,0,0,0,0,0,0,0,1,0,0,1,129},
    {128,0,1,1,0,1,1,1,1,1,1,1,1,1,1,129},
    {128,0,0,0,0,0,0,1,0,1,1,1,1,1,1,129},
    {128,0,0,0,0,0,0,0,0,0,0,1,0,1,1,129},
    {128,0,0,1,0,1,1,1,1,1,1,1,1,1,1,129},
    {128,0,0,0,0,0,0,0,1,1,1,1,1,1,1,129},
    {128,0,0,0,1,1,1,1,1,1,1,1,1,1,1,129},
    {128,0,0,0,0,0,0,0,0,0,0,0,1,1,1,129},
    {128,0,0,0,1,0,0,0,1,1,1,0,1,1,1,129},
    {128,1,129,1,0,0,0,1,0,0,0,0,0,0,0,0},
    {128,0,0,0,0,0,0,0,129,0,0,0,1,1,1,0},
    {128,1,129,1,0,0,1,1,0,0,0,1,0,0,0,0},
    {128,0,129,1,0,0,0,1,0,0,0,0,0,0,0,0},
    {128,0,0,0,1,0,0,0,129,1,0,0,1,1,1,0},
    {128,0,0,0,0,0,0,0,129,0,0,0,1,1,0,0},
    {128,1,1,1,0,0,1,1,0,0,1,1,0,0,0,129},
    {128,0,129,1,0,0,0,1,0,0,0,1,0,0,0,0},
    {128,0,0,0,1,0,0,0,129,0,0,0,1,1,0,0},
    {128,1,129,0,0,1,1,0,0,1,1,0,0,1,1,0},
    {128,0,129,1,0,1,1,0,0,1,1,0,1,1,0,0},
    {128,0,0,1,0,1,1,1,129,1,1,0,1,0,0,0},
    {128,0,0,0,1,1,1,1,129,1,1,1,0,0,0,0},
    {128,1,129,1,0,0,0,1,1,0,0,0,1,1,1,0},
    {128,0,129,1,1,0,0,1,1,0,0,1,1,1,0,0},
    {128,1,0,1,0,1,0,1,0,1,0,1,0,1,0,129},
    {128,0,0,0,1,1,1,1,0,0,0,0,1,1,1,129},
    {128,1,0,1,1,0,129,0,0,1,0,1,1,0,1,0},
    {128,0,1,1,0,0,1,1,129,1,0,0,1,1,0,0},
    {128,0,129,1,1,1,0,0,0,0,1,1,1,1,0,0},
    {128,1,0,1,0,1,0,1,129,0,1,0,1,0,1,0},
    {128,1,1,0,1,0,0,1,0,1,1,0,1,0,0,129},
    {128,1,0,1,1,0,1,0,1,0,1,0,0,1,0,129},
    {128,1,129,1,0,0,1,1,1,1,0,0,1,1,1,0},
    {128,0,0,1,0,0,1,1,129,1,0,0,1,0,0,0},
    {128,0,129,1,0,0,1,0,0,1,0,0,1,1,0,0},
    {128,0,129,1,1,0,1,1,1,1,0,1,1,1,0,0},
    {128,1,129,0,1,0,0,1,1,0,0,1,0,1,1,0},
    {128,0,1,1,1,1,0,0,1,1,0,0,0,0,1,129},
    {128,1,1,0,0,1,1,0,1,0,0,1,1,0,0,129},
    {128,0,0,0,0,1,129,0,0,1,1,0,0,0,0,0},
    {128,1,0,0,1,1,129,0,0,1,0,0,0,0,0,0},
    {128,0,129,0,0,1,1,1,0,0,1,0,0,0,0,0},
    {128,0,0,0,0,0,129,0,0,1,1,1,0,0,1,0},
    {128,0,0,0,0,1,0,0,129,1,1,0,0,1,0,0},
    {128,1,1,0,1,1,0,0,1,0,0,1,0,0,1,129},
    {128,0,1,1,0,1,1,0,1,1,0,0,1,0,0,129},
    {128,1,129,0,0,0,1,1,1,0,0,1,1,1,0,0},
    {128,0,129,1,1,0,0,1,1,1,0,0,0,1,1,0},
    {128,1,1,0,1,1,0,0,1,1,0,0,1,0,0,129},
    {128,1,1,0,0,0,1,1,0,0,1,1,1,0,0,129},
    {128,1,1,1,1,1,1,0,1,0,0,0,0,0,0,129},
    {128,0,0,1,1,0,0,0,1,1,1,0,0,1,1,129},
    {128,0,0,0,1,1,1,1,0,0,1,1,0,0,1,129},
    {128,0,129,1,0,0,1,1,1,1,1,1,0,0,0,0},
    {128,0,129,0,0,0,1,0,1,1,1,0,1,1,1,0},
    {128,1,0,0,0,1,0,0,0,1,1,1,0,1,1,129},
};

const u8 kRefPart3[64][16] = {
    {128,0,1,129,0,0,1,1,0,2,2,1,2,2,2,130},
    {128,0,0,129,0,0,1,1,130,2,1,1,2,2,2,1},
    {128,0,0,0,2,0,0,1,130,2,1,1,2,2,1,129},
    {128,2,2,130,0,0,2,2,0,0,1,1,0,1,1,129},
    {128,0,0,0,0,0,0,0,129,1,2,2,1,1,2,130},
    {128,0,1,129,0,0,1,1,0,0,2,2,0,0,2,130},
    {128,0,2,130,0,0,2,2,1,1,1,1,1,1,1,129},
    {128,0,1,1,0,0,1,1,130,2,1,1,2,2,1,129},
    {128,0,0,0,0,0,0,0,129,1,1,1,2,2,2,130},
    {128,0,0,0,1,1,1,1,129,1,1,1,2,2,2,130},
    {128,0,0,0,1,1,129,1,2,2,2,2,2,2,2,130},
    {128,0,1,2,0,0,129,2,0,0,1,2,0,0,1,130},
    {128,1,1,2,0,1,129,2,0,1,1,2,0,1,1,130},
    {128,1,2,2,0,129,2,2,0,1,2,2,0,1,2,130},
    {128,0,1,129,0,1,1,2,1,1,2,2,1,2,2,130},
    {128,0,1,129,2,0,0,1,130,2,0,0,2,2,2,0},
    {128,0,0,129,0,0,1,1,0,1,1,2,1,1,2,130},
    {128,1,1,129,0,0,1,1,130,0,0,1,2,2,0,0},
    {128,0,0,0,1,1,2,2,129,1,2,2,1,1,2,130},
    {128,0,2,130,0,0,2,2,0,0,2,2,1,1,1,129},
    {128,1,1,129,0,1,1,1,0,2,2,2,0,2,2,130},
    {128,0,0,129,0,0,0,1,130,2,2,1,2,2,2,1},
    {128,0,0,0,0,0,129,1,0,1,2,2,0,1,2,130},
    {128,0,0,0,1,1,0,0,130,2,129,0,2,2,1,0},
    {128,1,2,130,0,129,2,2,0,0,1,1,0,0,0,0},
    {128,0,1,2,0,0,1,2,129,1,2,2,2,2,2,130},
    {128,1,1,0,1,2,130,1,129,2,2,1,0,1,1,0},
    {128,0,0,0,0,1,129,0,1,2,130,1,1,2,2,1},
    {128,0,2,2,1,1,0,2,129,1,0,2,0,0,2,130},
    {128,1,1,0,0,129,1,0,2,0,0,2,2,2,2,130},
    {128,0,1,1,0,1,2,2,0,1,130,2,0,0,1,129},
    {128,0,0,0,2,0,0,0,130,2,1,1,2,2,2,129},
    {128,0,0,0,0,0,0,2,129,1,2,2,1,2,2,130},
    {128,2,2,130,0,0,2,2,0,0,1,2,0,0,1,129},
    {128,0,1,129,0,0,1,2,0,0,2,2,0,2,2,130},
    {128,1,2,0,0,129,2,0,0,1,130,0,0,1,2,0},
    {128,0,0,0,1,1,129,1,2,2,130,2,0,0,0,0},
    {128,1,2,0,1,2,0,1,130,0,129,2,0,1,2,0},
    {128,1,2,0,2,0,1,2,129,130,0,1,0,1,2,0},
    {128,0,1,1,2,2,0,0,1,1,130,2,0,0,1,129},
    {128,0,1,1,1,1,130,2,2,2,0,0,0,0,1,129},
    {128,1,0,129,0,1,0,1,2,2,2,2,2,2,2,130},
    {128,0,0,0,0,0,0,0,130,1,2,1,2,1,2,129},
    {128,0,2,2,1,129,2,2,0,0,2,2,1,1,2,130},
    {128,0,2,130,0,0,1,1,0,0,2,2,0,0,1,129},
    {128,2,2,0,1,2,130,1,0,2,2,0,1,2,2,129},
    {128,1,0,1,2,2,130,2,2,2,2,2,0,1,0,129},
    {128,0,0,0,2,1,2,1,130,1,2,1,2,1,2,129},
    {128,1,0,129,0,1,0,1,0,1,0,1,2,2,2,130},
    {128,2,2,130,0,1,1,1,0,2,2,2,0,1,1,129},
    {128,0,0,2,1,129,1,2,0,0,0,2,1,1,1,130},
    {128,0,0,0,2,129,1,2,2,1,1,2,2,1,1,130},
    {128,2,2,2,0,129,1,1,0,1,1,1,0,2,2,130},
    {128,0,0,2,1,1,1,2,129,1,1,2,0,0,0,130},
    {128,1,1,0,0,129,1,0,0,1,1,0,2,2,2,130},
    {128,0,0,0,0,0,0,0,2,1,129,2,2,1,1,130},
    {128,1,1,0,0,129,1,0,2,2,2,2,2,2,2,130},
    {128,0,2,2,0,0,1,1,0,0,129,1,0,0,2,130},
    {128,0,2,2,1,1,2,2,129,1,2,2,0,0,2,130},
    {128,0,0,0,0,0,0,0,0,0,0,0,2,129,1,130},
    {128,0,0,130,0,0,0,1,0,0,0,2,0,0,0,129},
    {128,2,2,2,1,2,2,2,0,2,2,2,129,2,2,130},
    {128,1,0,129,2,2,2,2,2,2,2,2,2,2,2,130},
    {128,1,1,129,2,0,1,1,130,2,0,1,2,2,2,0},
};

int refPartition(int numPartitions, int partition, int t) {
  if (numPartitions == 1) return t == 0 ? 128 : 0;
  const unsigned char* table = numPartitions == 3 ? &kRefPart3[0][0] : &kRefPart2[0][0];
  return table[partition * 16 + t];
}

struct RefReader {
  const u8* bytes;
  int pos = 0;
  unsigned int get(int bits) {
    unsigned int v = 0U;
    for (int i = 0; i < bits; ++i) {
      v |= ((static_cast<unsigned int>(bytes[pos / 8]) >> (pos % 8)) & 1U) << i;
      ++pos;
    }
    return v;
  }
};

bool refDecode(const u8* q, RefBlock& out) {
  RefReader reader{q};
  int mode = 0;
  while (mode < 8 && reader.get(1) == 0U) ++mode;
  if (mode >= 8) {
    for (int t = 0; t < 16; ++t)
      for (int c = 0; c < 4; ++c) out.colors[t][c] = 0;
    out.mode = 8;
    return true;
  }
  out.mode = mode;
  const int numPartitions =
      (mode == 0 || mode == 2) ? 3 : ((mode == 1 || mode == 3 || mode == 7) ? 2 : 1);
  int partition = 0;
  if (numPartitions > 1) partition = static_cast<int>(reader.get(mode == 0 ? 4 : 6));
  int rotation = 0, selection = 0;
  if (mode == 4 || mode == 5) {
    rotation = static_cast<int>(reader.get(2));
    if (mode == 4) selection = static_cast<int>(reader.get(1));
  }
  const int endpoints = numPartitions * 2;
  const int colorBits = kRefColorBits[mode], alphaBits = kRefAlphaBits[mode];
  int ep[6][4] = {{0}};
  for (int c = 0; c < 3; ++c)
    for (int e = 0; e < endpoints; ++e) ep[e][c] = static_cast<int>(reader.get(colorBits));
  for (int e = 0; e < endpoints; ++e)
    ep[e][3] = alphaBits > 0 ? static_cast<int>(reader.get(alphaBits)) : 0;
  const bool hasP = mode == 0 || mode == 1 || mode == 3 || mode == 6 || mode == 7;
  if (hasP) {
    for (int e = 0; e < endpoints; ++e)
      for (int c = 0; c < 4; ++c) ep[e][c] <<= 1;
    if (mode == 1) {
      const int p0 = static_cast<int>(reader.get(1));
      const int p1 = static_cast<int>(reader.get(1));
      for (int c = 0; c < 3; ++c) {
        ep[0][c] |= p0;
        ep[1][c] |= p0;
        ep[2][c] |= p1;
        ep[3][c] |= p1;
      }
    } else {
      for (int e = 0; e < endpoints; ++e) {
        const int p = static_cast<int>(reader.get(1));
        for (int c = 0; c < 4; ++c) ep[e][c] |= p;
      }
    }
  }
  for (int e = 0; e < endpoints; ++e) {
    for (int c = 0; c < 3; ++c) ep[e][c] = refExpand(ep[e][c], colorBits + (hasP ? 1 : 0));
    ep[e][3] = alphaBits > 0 ? refExpand(ep[e][3], alphaBits + (hasP ? 1 : 0)) : 255;
  }
  const int indexBits = (mode == 0 || mode == 1) ? 3 : (mode == 6 ? 4 : 2);
  const int indexBits2 = mode == 4 ? 3 : (mode == 5 ? 2 : 0);
  int indices[16];
  for (int t = 0; t < 16; ++t) {
    const bool anchor = (refPartition(numPartitions, partition, t) & 0x80) != 0;
    indices[t] = static_cast<int>(reader.get(indexBits - (anchor ? 1 : 0)));
  }
  for (int t = 0; t < 16; ++t) {
    const int subset = refPartition(numPartitions, partition, t) & 0x03;
    const int* e0 = ep[subset * 2];
    const int* e1 = ep[subset * 2 + 1];
    int r, g, b, a;
    if (indexBits2 == 0) {
      const int w = refWeights(indexBits)[indices[t]];
      r = refLerp(e0[0], e1[0], w);
      g = refLerp(e0[1], e1[1], w);
      b = refLerp(e0[2], e1[2], w);
      a = refLerp(e0[3], e1[3], w);
    } else {
      const int index2 = static_cast<int>(reader.get(indexBits2 - (t == 0 ? 1 : 0)));
      const int* wColor = selection == 0 ? refWeights(indexBits) : refWeights(indexBits2);
      const int* wAlpha = selection == 0 ? refWeights(indexBits2) : refWeights(indexBits);
      const int iColor = selection == 0 ? indices[t] : index2;
      const int iAlpha = selection == 0 ? index2 : indices[t];
      r = refLerp(e0[0], e1[0], wColor[iColor]);
      g = refLerp(e0[1], e1[1], wColor[iColor]);
      b = refLerp(e0[2], e1[2], wColor[iColor]);
      a = refLerp(e0[3], e1[3], wAlpha[iAlpha]);
    }
    if (rotation == 1) std::swap(a, r);
    else if (rotation == 2) std::swap(a, g);
    else if (rotation == 3) std::swap(a, b);
    out.colors[t][0] = r < 0 ? 0 : (r > 255 ? 255 : r);
    out.colors[t][1] = g < 0 ? 0 : (g > 255 ? 255 : g);
    out.colors[t][2] = b < 0 ? 0 : (b > 255 ? 255 : b);
    out.colors[t][3] = a < 0 ? 0 : (a > 255 ? 255 : a);
  }
  return true;
}

// ---------------------------------------------------------------------------

struct Writer {
  u8 bytes[16] = {0};
  int pos = 0;
  void put(unsigned int value, int bits) {
    for (int i = 0; i < bits; ++i) {
      if (((value >> i) & 1U) != 0U) bytes[pos / 8] |= static_cast<u8>(1U << (pos % 8));
      ++pos;
    }
  }
};

int blockMode(const u8* q) {
  int mode = 0;
  while (mode < 8 && ((q[0] >> mode) & 1U) == 0U) ++mode;
  return mode;
}

bool allBlocksValid(const Bc7Image& output) {
  for (usize b = 0; b < output.blocks.size(); b += 16U) {
    RefBlock decoded{};
    if (!refDecode(&output.blocks[b], decoded)) return false;
  }
  return true;
}

void checkQualityMatches(const Image& source, const Bc7Image& output, const Bc7Quality& quality,
                         int channelCount) {
  const usize width = static_cast<usize>(source.width), height = static_cast<usize>(source.height);
  const usize channels = static_cast<usize>(source.channels);
  const usize blocksX = (width + 3U) / 4U;
  kimia::u64 squared = 0U;
  int maximum = 0;
  for (usize by = 0; by < (height + 3U) / 4U; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      RefBlock decoded{};
      KIMIA_REQUIRE(refDecode(&output.blocks[(by * blocksX + bx) * 16U], decoded));
      for (usize y = 0; y < 4U; ++y) {
        for (usize x = 0; x < 4U; ++x) {
          const usize px = bx * 4U + x, py = by * 4U + y;
          if (px >= width || py >= height) continue;
          const u8* pixel = &source.pixels[(py * width + px) * channels];
          for (int c = 0; c < channelCount; ++c) {
            const int delta = decoded.colors[y * 4 + x][c] - static_cast<int>(pixel[c]);
            squared += static_cast<kimia::u64>(delta * delta);
            if (std::abs(delta) > maximum) maximum = std::abs(delta);
          }
        }
      }
    }
  }
  const double mse =
      static_cast<double>(squared) /
      static_cast<double>(width * height * static_cast<usize>(channelCount));
  KIMIA_REQUIRE(std::abs(quality.meanSquaredError - mse) < 1e-10);
  KIMIA_REQUIRE(quality.maximumChannelError == maximum);
}

}  // namespace

// ---------------------------------------------------------------------------
// Hand-built layout tests: blocks are assembled bit-by-bit from known
// codewords and the expected colors are computed from the interpolation
// formula, pinning the bit layout independently of the encoder.
// ---------------------------------------------------------------------------

KIMIA_TEST(bc7_mode6_layout_roundtrip) {
  // Endpoints e0 = (100,150,200,250) with p0 = 0 (fields 50,75,100,125),
  // e1 = (10,20,30,40) with p1 = 0 (fields 5,10,15,20). 4-bit indices:
  // texel 0 (fix-up, 3 bits) = 2, texel 1 = 5, all others 0.
  Writer w;
  w.put(0x40, 7);  // mode 6
  const int e0[4] = {50, 75, 100, 125};
  const int e1[4] = {5, 10, 15, 20};
  for (int c = 0; c < 4; ++c) {
    w.put(static_cast<unsigned int>(e0[c]), 7);
    w.put(static_cast<unsigned int>(e1[c]), 7);
  }
  w.put(0, 1);  // p0
  w.put(0, 1);  // p1
  w.put(2, 3);  // anchor index (3 bits)
  w.put(5, 4);  // texel 1
  for (int t = 2; t < 16; ++t) w.put(0, 4);
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(w.bytes, decoded));
  KIMIA_REQUIRE(decoded.mode == 6);
  const int expanded0[4] = {100, 150, 200, 250};
  const int expanded1[4] = {10, 20, 30, 40};
  for (int c = 0; c < 4; ++c) {
    const int expected0 = (expanded0[c] * (64 - kRefWeights4[2]) + expanded1[c] * kRefWeights4[2] + 32) >> 6;
    const int expected1 = (expanded0[c] * (64 - kRefWeights4[5]) + expanded1[c] * kRefWeights4[5] + 32) >> 6;
    KIMIA_REQUIRE(decoded.colors[0][c] == expected0);
    KIMIA_REQUIRE(decoded.colors[1][c] == expected1);
    for (int t = 2; t < 16; ++t) KIMIA_REQUIRE(decoded.colors[t][c] == expanded0[c]);
  }
}

KIMIA_TEST(bc7_mode5_layout_and_rotation) {
  // Rotation 1 swaps decoded A and R after interpolation. Color stream is
  // flat (0,200,0), alpha stream ramps 0..255 with the fix-up index 1.
  Writer w;
  w.put(0x20, 6);  // mode 5
  w.put(1, 2);     // rotation 1 (swap A/R)
  w.put(0, 7);  w.put(0, 7);    // R0, R1
  w.put(100, 7); w.put(100, 7);  // G0, G1 (field 100 -> expand 201)
  w.put(0, 7);  w.put(0, 7);    // B0, B1
  w.put(0, 8);  w.put(255, 8);  // A0, A1
  w.put(0, 1);  // color anchor (1 bit) = 0
  for (int t = 1; t < 16; ++t) w.put(0, 2);
  w.put(1, 1);  // alpha anchor = 1 -> weight 21
  for (int t = 1; t < 16; ++t) w.put(0, 2);
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(w.bytes, decoded));
  KIMIA_REQUIRE(decoded.mode == 5);
  const int g = refExpand(100, 7);
  const int ramp = (255 * kRefWeights2[1] + 32) >> 6;  // lerp(0, 255, 21)
  KIMIA_REQUIRE(decoded.colors[0][0] == ramp);  // decoded R from alpha stream
  KIMIA_REQUIRE(decoded.colors[0][1] == g);
  KIMIA_REQUIRE(decoded.colors[0][2] == 0);
  KIMIA_REQUIRE(decoded.colors[0][3] == 0);  // decoded A from color stream
  for (int t = 1; t < 16; ++t) {
    KIMIA_REQUIRE(decoded.colors[t][0] == 0);
    KIMIA_REQUIRE(decoded.colors[t][3] == 0);
  }
}

KIMIA_TEST(bc7_mode4_selection_and_streams) {
  // selection 1: color uses the 3-bit secondary stream (fix-up value 2 ->
  // weight 18), alpha uses the 2-bit primary stream (fix-up value 1).
  Writer w;
  w.put(0x10, 5);  // mode 4
  w.put(0, 2);     // rotation 0
  w.put(1, 1);     // index selection 1
  w.put(0, 5);  w.put(31, 5);   // R0, R1 -> 0..255 ramp
  w.put(0, 5);  w.put(0, 5);    // G
  w.put(0, 5);  w.put(0, 5);    // B
  w.put(0, 6);  w.put(63, 6);   // A0, A1 -> 0..255 ramp
  w.put(1, 1);  // primary anchor (2-bit stream) = 1
  for (int t = 1; t < 16; ++t) w.put(0, 2);
  w.put(2, 2);  // secondary anchor (3-bit stream) = 2
  for (int t = 1; t < 16; ++t) w.put(0, 3);
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(w.bytes, decoded));
  KIMIA_REQUIRE(decoded.mode == 4);
  const int red = (255 * kRefWeights3[2] + 32) >> 6;   // color from secondary
  const int alpha = (255 * kRefWeights2[1] + 32) >> 6;  // alpha from primary
  KIMIA_REQUIRE(decoded.colors[0][0] == red);
  KIMIA_REQUIRE(decoded.colors[0][3] == alpha);
  // Texel 5: secondary index 0 -> endpoint 0, primary index 0 -> A endpoint 0.
  KIMIA_REQUIRE(decoded.colors[5][0] == 0);
  KIMIA_REQUIRE(decoded.colors[5][3] == 0);
}

KIMIA_TEST(bc7_mode1_partition_and_shared_pbits) {
  // Partition 0 (subset 0 left, subset 1 right; fix-ups at t=0 and t=15).
  // Subset 0 endpoints blue (63,0,63 fields, p=0), subset 1 red (63,0,0).
  Writer w;
  w.put(0x2, 2);  // mode 1
  w.put(0, 6);    // partition 0
  w.put(0, 6);  w.put(0, 6);     // R0, R1 (subset 0)
  w.put(63, 6); w.put(63, 6);    // R2, R3 (subset 1)
  w.put(0, 6);  w.put(0, 6);     // G
  w.put(0, 6);  w.put(0, 6);
  w.put(63, 6); w.put(63, 6);    // B0, B1 (subset 0 = blue)
  w.put(0, 6);  w.put(0, 6);     // B2, B3
  w.put(0, 1);  // shared p-bit subset 0
  w.put(0, 1);  // shared p-bit subset 1
  // Indices all zero: t=0 and t=15 are fix-ups (2 bits), the rest 3 bits.
  for (int t = 0; t < 16; ++t) {
    const bool anchor = t == 0 || t == 15;
    w.put(0, anchor ? 2 : 3);
  }
  RefBlock decoded{};
  KIMIA_REQUIRE(refDecode(w.bytes, decoded));
  KIMIA_REQUIRE(decoded.mode == 1);
  const int blue = refExpand((63 << 1) | 0, 7);
  const int red = refExpand((63 << 1) | 0, 7);
  // Partition 0 row y=0: x=0,1 subset 0; x=2,3 subset 1.
  KIMIA_REQUIRE(decoded.colors[0][2] == blue);
  KIMIA_REQUIRE(decoded.colors[2][0] == red);
  KIMIA_REQUIRE(decoded.colors[2][2] == 0);
  // Row y=2 is entirely subset 0; (x=0, y=2) = t = 2*4 = 8.
  KIMIA_REQUIRE(decoded.colors[8][2] == blue);
}

KIMIA_TEST(bc7_decoder_other_modes_and_reserved) {
  // Mode 3: two subsets, 7-bit fields + unique p-bits, 3-bit indices.
  {
    Writer w;
    w.put(0x8, 4);  // mode 3
    w.put(0, 6);    // partition 0
    for (int c = 0; c < 3; ++c) {
      w.put(c == 1 ? 64 : 0, 7);  // endpoint 0: G = 64 -> expand
      w.put(0, 7);                // endpoint 1
      w.put(0, 7);
      w.put(0, 7);
    }
    for (int e = 0; e < 4; ++e) w.put(e & 1, 1);  // unique p-bits: 0,1,0,1
    for (int t = 0; t < 16; ++t) w.put(0, (t == 0 || t == 15) ? 2 : 3);
    RefBlock decoded{};
    KIMIA_REQUIRE(refDecode(w.bytes, decoded));
    KIMIA_REQUIRE(decoded.mode == 3);
    const int green = refExpand((64 << 1) | 0, 8);  // endpoint 0 raw + p0 = 0
    KIMIA_REQUIRE(decoded.colors[0][1] == green);
    KIMIA_REQUIRE(decoded.colors[0][3] == 255);
    // Subset 1 (endpoints 2, 3) with p2 = 0: texel 2 decodes endpoint 2 = 0.
    KIMIA_REQUIRE(decoded.colors[2][1] == 0);
    KIMIA_REQUIRE(decoded.colors[2][3] == 255);
  }
  // Mode 2: three subsets, 5-bit fields, no p-bits, 2-bit indices.
  {
    Writer w;
    w.put(0x4, 3);  // mode 2
    w.put(0, 6);    // partition 0 (fix-ups at t=0, 3, 15)
    for (int c = 0; c < 3; ++c) {
      for (int e = 0; e < 6; ++e) w.put(e == 1 && c == 2 ? 15 : 0, 5);
    }
    // Fix-ups store 1 bit (index 0); other texels store index 3 (weight 64 =
    // endpoint 1 exactly).
    for (int t = 0; t < 16; ++t) {
      const bool anchor = t == 0 || t == 3 || t == 15;
      w.put(anchor ? 0 : 3, anchor ? 1 : 2);
    }
    RefBlock decoded{};
    KIMIA_REQUIRE(refDecode(w.bytes, decoded));
    KIMIA_REQUIRE(decoded.mode == 2);
    // Texel 1 is subset 0 (endpoints 0, 1): index 3 -> endpoint 1 (B = 15).
    KIMIA_REQUIRE(decoded.colors[1][2] == refExpand(15, 5));
    KIMIA_REQUIRE(decoded.colors[1][3] == 255);
    KIMIA_REQUIRE(decoded.colors[0][2] == 0);  // fix-up index 0 -> endpoint 0
  }
  // Mode 7: two subsets, 5-bit fields + unique p-bits, 2-bit indices.
  {
    Writer w;
    w.put(0x80, 8);  // mode 7
    w.put(0, 6);
    for (int c = 0; c < 3; ++c)
      for (int e = 0; e < 4; ++e) w.put(e == 0 ? 8 : 0, 5);
    for (int e = 0; e < 4; ++e) w.put(0, 1);
    for (int t = 0; t < 16; ++t) w.put(0, (t == 0 || t == 15) ? 1 : 2);
    RefBlock decoded{};
    KIMIA_REQUIRE(refDecode(w.bytes, decoded));
    KIMIA_REQUIRE(decoded.mode == 7);
    KIMIA_REQUIRE(decoded.colors[0][0] == refExpand((8 << 1) | 0, 6));
  }
  // Mode 0: three subsets, 4-bit fields + unique p-bits, 3-bit indices,
  // 4-bit partition field.
  {
    Writer w;
    w.put(0x1, 1);  // mode 0
    w.put(0, 4);    // partition 0
    for (int c = 0; c < 3; ++c)
      for (int e = 0; e < 6; ++e) w.put(e == 0 ? 9 : 0, 4);
    for (int e = 0; e < 6; ++e) w.put(1, 1);
    for (int t = 0; t < 16; ++t) w.put(0, (t == 0 || t == 3 || t == 15) ? 2 : 3);
    RefBlock decoded{};
    KIMIA_REQUIRE(refDecode(w.bytes, decoded));
    KIMIA_REQUIRE(decoded.mode == 0);
    KIMIA_REQUIRE(decoded.colors[0][0] == refExpand((9 << 1) | 1, 5));
  }
  // Reserved mode (no mode bit set): transparent black.
  {
    u8 zeros[16] = {0};
    RefBlock decoded{};
    KIMIA_REQUIRE(refDecode(zeros, decoded));
    KIMIA_REQUIRE(decoded.mode == 8);
    for (int t = 0; t < 16; ++t) {
      KIMIA_REQUIRE(decoded.colors[t][0] == 0 && decoded.colors[t][3] == 0);
    }
  }
}

// ---------------------------------------------------------------------------
// Encoder tests.
// ---------------------------------------------------------------------------

KIMIA_TEST(bc7_constant_blocks_bounds_and_determinism) {
  const u8 samples[3][3] = {{238, 51, 136}, {100, 100, 100}, {0, 255, 0}};
  for (const auto& sample : samples) {
    const Image source = image(4, 4, 3, sample[0], sample[1], sample[2]);
    Bc7Options options;
    Bc7Image first;
    Bc7Quality quality;
    KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, first, quality) == Bc7Status::Success);
    // A p-bit endpoint forces all four channel LSBs to share one parity, so
    // constants can miss by 1 in the worst case.
    KIMIA_REQUIRE(quality.maximumChannelError <= 1U);
    KIMIA_REQUIRE(allBlocksValid(first));
    checkQualityMatches(source, first, quality, 3);
    Bc7Image second;
    Bc7Quality quality2;
    KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, second, quality2) == Bc7Status::Success);
    KIMIA_REQUIRE(first.blocks == second.blocks);
  }
}

KIMIA_TEST(bc7_quality_matches_reference_decode) {
  Image source = image(13, 9, 3, 0, 0, 0);
  for (int y = 0; y < 9; ++y) {
    for (int x = 0; x < 13; ++x) {
      u8* p = source.at(x, y);
      p[0] = static_cast<u8>((x * 37 + y * 11) % 256);
      p[1] = static_cast<u8>((x * 5 + y * 61) % 256);
      p[2] = static_cast<u8>((x * 91 + y * 3) % 256);
    }
  }
  Bc7Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Bc7Image output;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, output, quality) == Bc7Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(source, output, quality, 3);
}

KIMIA_TEST(bc7_rgba_alpha_is_encoded) {
  // RGBA input with a smooth alpha ramp: alpha must survive within a modest
  // error, and statistics cover all four channels.
  Image source = image(8, 8, 4, 20, 40, 60);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      u8* p = source.at(x, y);
      p[3] = static_cast<u8>(16 * (x + y));
    }
  }
  Bc7Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Bc7Image output;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgba(source, options, output, quality) == Bc7Status::Success);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(source, output, quality, 4);
  KIMIA_REQUIRE(quality.maximumChannelError <= 32U);
}

KIMIA_TEST(bc7_edge_replication_partial_blocks) {
  Image source = image(5, 3, 3, 0, 0, 0);
  for (int y = 0; y < 3; ++y) {
    for (int x = 0; x < 5; ++x) {
      u8* p = source.at(x, y);
      p[0] = static_cast<u8>(30 * x);
      p[1] = static_cast<u8>(60 + 20 * y);
      p[2] = static_cast<u8>(200 - 25 * x);
    }
  }
  Bc7Options options;
  Bc7Image output;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, output, quality) == Bc7Status::Success);
  KIMIA_REQUIRE(output.blocks.size() == 2U * 1U * 16U);
  KIMIA_REQUIRE(allBlocksValid(output));
  checkQualityMatches(source, output, quality, 3);
}

KIMIA_TEST(bc7_split_blocks_use_mode1) {
  // Top two rows: red pair. Bottom two rows: blue pair. BC7 partition 13 is
  // exactly this 2+2 row split, so mode 1 fits losslessly while a single ramp
  // through four colors cannot: mode 1 must win with zero error.
  Image source = image(4, 4, 3, 0, 0, 0);
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      u8* p = source.at(x, y);
      if (y < 2) {
        p[0] = y == 0 ? 200U : 224U;
        p[1] = y == 0 ? 20U : 44U;
        p[2] = 20U;
      } else {
        p[0] = 20U;
        p[1] = y == 2 ? 20U : 44U;
        p[2] = y == 2 ? 200U : 224U;
      }
    }
  }
  Bc7Options options;
  Bc7Image output;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, output, quality) == Bc7Status::Success);
  checkQualityMatches(source, output, quality, 3);
  // Mode 1 endpoint fields + p-bit leave each channel at most 1 off.
  KIMIA_REQUIRE(quality.maximumChannelError <= 1U);
  KIMIA_REQUIRE(quality.meanSquaredError < 1.0);
  KIMIA_REQUIRE(blockMode(&output.blocks[0]) == 1);
}

KIMIA_TEST(bc7_gradient_prefers_single_subset) {
  Image source = image(8, 8, 3, 0, 0, 0);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      u8* p = source.at(x, y);
      p[0] = static_cast<u8>(20 + 28 * x);
      p[1] = static_cast<u8>(30 + 22 * y);
      p[2] = 90U;
    }
  }
  Bc7Options options;
  Bc7Image output;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, output, quality) == Bc7Status::Success);
  checkQualityMatches(source, output, quality, 3);
  KIMIA_REQUIRE(quality.maximumChannelError <= 12U);
  const int mode = blockMode(&output.blocks[0]);
  KIMIA_REQUIRE(mode != 1);  // no partition needed for a smooth ramp
}

KIMIA_TEST(bc7_mip_chain_structure_base_and_gate) {
  // Four quadrants with even-parity colors (exactly representable through a
  // p-bit endpoint), so the base level is lossless and any later mixing shows
  // up as level errors.
  Image source = image(8, 8, 3, 0, 0, 0);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      u8* p = source.at(x, y);
      const bool top = y < 4, left = x < 4;
      p[0] = (top && left) ? 254U : ((!top && left) ? 0U : (top ? 0U : 254U));
      p[1] = (top && left) ? 0U : ((!top && left) ? 254U : 0U);
      p[2] = (top && !left) ? 254U : ((!top && !left) ? 0U : 0U);
    }
  }
  Bc7Options options;
  options.maxMeanSquaredError = 65025.0;
  options.maxChannelError = 255U;
  Bc7MipChain chain;
  Bc7Quality quality;
  KIMIA_REQUIRE(kimia::encodeBc7RgbMipChain(source, options, chain, quality) ==
                Bc7Status::Success);
  KIMIA_REQUIRE(chain.width == 8 && chain.height == 8);
  KIMIA_REQUIRE(chain.levels.size() == 4U);  // 8 -> 4 -> 2 -> 1
  KIMIA_REQUIRE(chain.levels[0].width == 8 && chain.levels[1].width == 4);
  KIMIA_REQUIRE(chain.levels[2].width == 2 && chain.levels[3].width == 1);
  KIMIA_REQUIRE(chain.levels[0].blocks.size() == 4U * 16U);
  Bc7Image single;
  Bc7Quality singleQuality;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(source, options, single, singleQuality) ==
                Bc7Status::Success);
  KIMIA_REQUIRE(chain.levels[0].blocks == single.blocks);
  // Determinism of the whole chain.
  Bc7MipChain chain2;
  Bc7Quality quality2;
  KIMIA_REQUIRE(kimia::encodeBc7RgbMipChain(source, options, chain2, quality2) ==
                Bc7Status::Success);
  for (usize i = 0; i < chain.levels.size(); ++i) {
    KIMIA_REQUIRE(chain.levels[i].blocks == chain2.levels[i].blocks);
  }
  // Zero gate: the lossless base passes, a level that mixes quadrants fails,
  // the whole call rejects, and the reported quality is the failing level's.
  Bc7Options tight;
  tight.maxMeanSquaredError = 0.0;
  tight.maxChannelError = 0U;
  Bc7MipChain gated;
  Bc7Quality gatedQuality;
  KIMIA_REQUIRE(kimia::encodeBc7RgbMipChain(source, tight, gated, gatedQuality) ==
                Bc7Status::QualityRejected);
  KIMIA_REQUIRE(gatedQuality.meanSquaredError > 0.0);
  KIMIA_REQUIRE(gatedQuality.maximumChannelError > 0U);
  KIMIA_REQUIRE(gated.levels.empty());
}

KIMIA_TEST(bc7_rejects_invalid_inputs_transactionally) {
  Bc7Options options;
  Bc7Image sentinel;
  sentinel.width = 55;
  Bc7Quality quality;
  quality.meanSquaredError = -1.0;
  const Image odd = image(2, 2, 5, 1, 2, 3);
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(odd, options, sentinel, quality) == Bc7Status::InvalidInput);
  KIMIA_REQUIRE(sentinel.width == 55 && quality.meanSquaredError == -1.0);
  Image wrongBytes = image(2, 2, 3, 1, 2, 3);
  wrongBytes.pixels.pop_back();
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(wrongBytes, options, sentinel, quality) ==
                Bc7Status::InvalidInput);
  Image nonOpaque = image(2, 2, 4, 1, 2, 3, 250U);
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(nonOpaque, options, sentinel, quality) ==
                Bc7Status::NotOpaque);
  KIMIA_REQUIRE(sentinel.width == 55 && quality.meanSquaredError == -1.0);
  Image huge;
  huge.width = 8193;
  huge.height = 1;
  huge.channels = 3;
  huge.pixels.assign(8193U * 3U, 0U);
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(huge, options, sentinel, quality) == Bc7Status::InvalidInput);
  Bc7Options bad;
  bad.maxMeanSquaredError = -2.0;
  const Image ok = image(4, 4, 3, 10, 20, 30);
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(ok, bad, sentinel, quality) == Bc7Status::InvalidInput);
  // Budget.
  Bc7Options poor;
  poor.maxOutputBytes = 8U;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(ok, poor, sentinel, quality) == Bc7Status::BudgetExceeded);
  KIMIA_REQUIRE(sentinel.width == 55 && quality.meanSquaredError == -1.0);
  // Quality gate replaces quality only.
  Bc7Options gate;
  gate.maxMeanSquaredError = 0.0;
  gate.maxChannelError = 0U;
  const Image noisy = image(4, 4, 3, 0, 0, 0);
  Image noisyMutable = noisy;
  for (usize i = 0; i < noisyMutable.pixels.size(); ++i) {
    noisyMutable.pixels[i] = static_cast<u8>((i * 97U) % 256U);
  }
  Bc7Quality measured;
  KIMIA_REQUIRE(kimia::encodeBc7Rgb(noisyMutable, gate, sentinel, measured) ==
                Bc7Status::QualityRejected);
  KIMIA_REQUIRE(measured.meanSquaredError >= 0.0);
  KIMIA_REQUIRE(sentinel.width == 55);
  // RGBA API accepts 4-channel input only.
  const Image rgbOnly = image(4, 4, 3, 5, 5, 5);
  KIMIA_REQUIRE(kimia::encodeBc7Rgba(rgbOnly, options, sentinel, quality) ==
                Bc7Status::InvalidInput);
  const Image rgba = image(4, 4, 4, 5, 5, 5, 9U);
  KIMIA_REQUIRE(kimia::encodeBc7Rgba(rgba, options, sentinel, quality) == Bc7Status::Success);
}
