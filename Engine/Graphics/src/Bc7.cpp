#include <kimia/Bc7.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace kimia {
namespace {

using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr int kTexels = 16;
constexpr int kBlockSize = 16;  // BC7: 128 bits per 4x4 block

// Texel order is row-major: t = y * 4 + x (x fastest), matching the
// Direct3D 11 BC7 index scan order.

// ---------------------------------------------------------------------------
// Bit reader/writer. Little-endian bit layout: fields pack LSB-first starting
// at byte 0 bit 0 (verified empirically against the bcdec reference decoder).
// ---------------------------------------------------------------------------

struct BitWriter {
  u8 bytes[kBlockSize] = {0};
  int pos = 0;

  void put(u32 value, int bits) {
    for (int i = 0; i < bits; ++i) {
      if (pos < 128 && ((value >> i) & 1U) != 0U) {
        bytes[pos / 8] |= static_cast<u8>(1U << (pos % 8));
      }
      ++pos;
    }
  }

  void finish(u8* out) const {
    for (int i = 0; i < kBlockSize; ++i) out[i] = bytes[i];
  }
};

struct BitReader {
  const u8* bytes = nullptr;
  int pos = 0;

  u32 get(int bits) {
    u32 value = 0U;
    for (int i = 0; i < bits; ++i) {
      if (pos < 128) value |= static_cast<u32>((bytes[pos / 8] >> (pos % 8)) & 1U) << i;
      ++pos;
    }
    return value;
  }
};

// ---------------------------------------------------------------------------
// Shared BC7 constants (Direct3D 11 BC7 format reference).
// ---------------------------------------------------------------------------

const int kWeight2[4] = {0, 21, 43, 64};
const int kWeight3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
const int kWeight4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

const int* weightTable(int bits) {
  if (bits == 2) return kWeight2;
  if (bits == 3) return kWeight3;
  return kWeight4;
}

const int kColorBits[8] = {4, 6, 5, 7, 5, 7, 7, 5};
const int kAlphaBits[8] = {0, 0, 0, 0, 6, 8, 7, 5};
const int kModeHasPBits = 0b11001011;  // modes 0, 1, 3, 6, 7

// Endpoint expansion to 8 bits: replicate the MSB into the revealed low bits
// (x = v << (8 - bits); result = x | (x >> bits) — matches the reference).
int expandBits(int value, int bits) {
  const int x = value << (8 - bits);
  return x | (x >> bits);
}

int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

int lerp256(int a, int b, int weight) { return (a * (64 - weight) + b * weight + 32) >> 6; }

// Partition tables transcribed from the bcdec reference decoder
// (iOrange/bcdec, MIT/Unlicense). Values carry the subset id (0..2) with the
// 0x80 flag on each subset's fix-up (anchor) texel; row-major t = y*4 + x.
// Generated from bcdec.h partition tables (iOrange/bcdec, MIT/Unlicense).
// Values: subset id (0..2) with 0x80 flag on the subset fix-up (anchor)
// texel, in row-major order t = y*4 + x.
const u8 kPart2[64][16] = {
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

const u8 kPart3[64][16] = {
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

const u8* partitionTable(int numPartitions) {
  return numPartitions == 3 ? &kPart3[0][0] : &kPart2[0][0];
}

int partitionEntry(int numPartitions, int partition, int t) {
  if (numPartitions == 1) return t == 0 ? 128 : 0;
  return partitionTable(numPartitions)[partition * 16 + t];
}

// ---------------------------------------------------------------------------
// CPU reference decode (Direct3D 11 BC7 semantics). Used for quality
// statistics and to score encoder candidates against exactly what a decoder
// produces. All eight modes decode; the encoder emits modes 1, 4, 5, 6.
// ---------------------------------------------------------------------------

struct BlockDecode {
  int colors[kTexels][4];  // RGBA per texel, t = y*4 + x
};

void decodeBc7Block(const u8* in16, BlockDecode& out) {
  BitReader reader{in16, 0};
  int mode = 0;
  while (mode < 8 && reader.get(1) == 0U) ++mode;
  if (mode >= 8) {
    // Reserved mode: transparent black (reference decoder behavior).
    for (int t = 0; t < kTexels; ++t)
      for (int c = 0; c < 4; ++c) out.colors[t][c] = 0;
    return;
  }

  const int numPartitions =
      (mode == 0 || mode == 2) ? 3 : ((mode == 1 || mode == 3 || mode == 7) ? 2 : 1);
  int partition = 0;
  if (numPartitions > 1) partition = static_cast<int>(reader.get(mode == 0 ? 4 : 6));
  int rotation = 0, indexSelection = 0;
  if (mode == 4 || mode == 5) {
    rotation = static_cast<int>(reader.get(2));
    if (mode == 4) indexSelection = static_cast<int>(reader.get(1));
  }

  const int numEndpoints = numPartitions * 2;
  const int colorBits = kColorBits[mode], alphaBits = kAlphaBits[mode];
  int endpoints[6][4] = {{0}};
  for (int c = 0; c < 3; ++c)
    for (int e = 0; e < numEndpoints; ++e) endpoints[e][c] = static_cast<int>(reader.get(colorBits));
  for (int e = 0; e < numEndpoints; ++e)
    endpoints[e][3] = alphaBits > 0 ? static_cast<int>(reader.get(alphaBits)) : 0;

  const bool hasP = ((kModeHasPBits >> mode) & 1) != 0;
  if (mode == 0 || mode == 1 || mode == 3 || mode == 6 || mode == 7) {
    for (int e = 0; e < numEndpoints; ++e)
      for (int c = 0; c < 4; ++c) endpoints[e][c] <<= 1;
    if (mode == 1) {
      // Two shared p-bits: subset 0 (endpoints 0, 1) first, then subset 1.
      const int p0 = static_cast<int>(reader.get(1));
      const int p1 = static_cast<int>(reader.get(1));
      for (int c = 0; c < 3; ++c) {
        endpoints[0][c] |= p0;
        endpoints[1][c] |= p0;
        endpoints[2][c] |= p1;
        endpoints[3][c] |= p1;
      }
    } else {
      for (int e = 0; e < numEndpoints; ++e) {
        const int p = static_cast<int>(reader.get(1));
        for (int c = 0; c < 4; ++c) endpoints[e][c] |= p;
      }
    }
  }

  for (int e = 0; e < numEndpoints; ++e) {
    const int j = colorBits + (hasP ? 1 : 0);
    for (int c = 0; c < 3; ++c) endpoints[e][c] = expandBits(endpoints[e][c], j);
    endpoints[e][3] = alphaBits > 0 ? expandBits(endpoints[e][3], alphaBits + (hasP ? 1 : 0)) : 255;
  }

  const int indexBits = (mode == 0 || mode == 1) ? 3 : (mode == 6 ? 4 : 2);
  const int indexBits2 = (mode == 4) ? 3 : (mode == 5 ? 2 : 0);
  const int* weights = weightTable(indexBits);
  const int* weights2 = indexBits2 > 0 ? weightTable(indexBits2) : nullptr;

  // Pass 1: primary indices (fix-up texel stores one bit fewer).
  int indices[kTexels];
  for (int t = 0; t < kTexels; ++t) {
    const bool anchor = (partitionEntry(numPartitions, partition, t) & 0x80) != 0;
    indices[t] = static_cast<int>(reader.get(indexBits - (anchor ? 1 : 0)));
  }

  // Pass 2: secondary indices (modes 4/5) and interpolation.
  for (int t = 0; t < kTexels; ++t) {
    const int subset = partitionEntry(numPartitions, partition, t) & 0x03;
    const int* e0 = endpoints[subset * 2];
    const int* e1 = endpoints[subset * 2 + 1];
    int r, g, b, a;
    if (indexBits2 == 0) {
      const int w = weights[indices[t]];
      r = lerp256(e0[0], e1[0], w);
      g = lerp256(e0[1], e1[1], w);
      b = lerp256(e0[2], e1[2], w);
      a = lerp256(e0[3], e1[3], w);
    } else {
      const int index2 = static_cast<int>(reader.get(indexBits2 - (t == 0 ? 1 : 0)));
      const int* wColor = indexSelection == 0 ? weights : weights2;
      const int* wAlpha = indexSelection == 0 ? weights2 : weights;
      const int iColor = indexSelection == 0 ? indices[t] : index2;
      const int iAlpha = indexSelection == 0 ? index2 : indices[t];
      r = lerp256(e0[0], e1[0], wColor[iColor]);
      g = lerp256(e0[1], e1[1], wColor[iColor]);
      b = lerp256(e0[2], e1[2], wColor[iColor]);
      a = lerp256(e0[3], e1[3], wAlpha[iAlpha]);
    }
    if (rotation == 1) std::swap(a, r);
    else if (rotation == 2) std::swap(a, g);
    else if (rotation == 3) std::swap(a, b);
    out.colors[t][0] = clamp255(r);
    out.colors[t][1] = clamp255(g);
    out.colors[t][2] = clamp255(b);
    out.colors[t][3] = clamp255(a);
  }
}

// ---------------------------------------------------------------------------
// Encoder. Candidate fits produce packed block bytes; every candidate is
// scored by decoding its own bytes and comparing with the source texels, so
// quality statistics always describe the actual output.
// ---------------------------------------------------------------------------

struct Texels {
  int v[kTexels][4];  // RGBA 0..255
};

long long blockSse(const BlockDecode& decoded, const Texels& texels, int channelCount) {
  long long sse = 0;
  for (int t = 0; t < kTexels; ++t) {
    for (int c = 0; c < channelCount; ++c) {
      const long long d = decoded.colors[t][c] - texels.v[t][c];
      sse += d * d;
    }
  }
  return sse;
}

// Nearest quantized field value for a target 8-bit endpoint.
int nearestGrid(int target, int bits) {
  int best = 0;
  int bestError = std::numeric_limits<int>::max();
  const int count = 1 << bits;
  for (int v = 0; v < count; ++v) {
    const int error = std::abs(expandBits(v, bits) - target);
    if (error < bestError) {
      bestError = error;
      best = v;
    }
  }
  return best;
}

// p-bit modes: raw = (q << 1) | p, expanded from `bits` (7 for mode 1,
// 8 for mode 6 where the p-bit is the LSB of the full 8-bit value).
int nearestGridShared(int target, int p, int bits) {
  int best = 0;
  int bestError = std::numeric_limits<int>::max();
  const int count = 1 << (bits - 1);
  for (int q = 0; q < count; ++q) {
    const int error = std::abs(expandBits((q << 1) | p, bits) - target);
    if (error < bestError) {
      bestError = error;
      best = q;
    }
  }
  return best;
}

// Least-squares endpoint pair for one channel given fixed indices.
void lsEndpoints(const int* values, const int* indices, int count, const int* weights,
                 double& e0, double& e1) {
  double saa = 0.0, sab = 0.0, sbb = 0.0, sa = 0.0, sb = 0.0;
  for (int t = 0; t < count; ++t) {
    const double w = weights[indices[t]];
    const double a = 64.0 - w, b = w;
    const double v = 64.0 * values[t];
    saa += a * a;
    sab += a * b;
    sbb += b * b;
    sa += a * v;
    sb += b * v;
  }
  const double det = saa * sbb - sab * sab;
  if (std::abs(det) < 1e-8) {
    double mean = 0.0;
    for (int t = 0; t < count; ++t) mean += values[t];
    e0 = e1 = count > 0 ? mean / count : 0.0;
    return;
  }
  e0 = (sa * sbb - sb * sab) / det;
  e1 = (saa * sb - sab * sa) / det;
}

// Assign each texel the palette index with minimum squared error.
void assignIndices(const int values[][4], const int* texelList, int count, const int channelMap[],
                   int channelCount, const int palette[][4], int indexCount, int* indices,
                   long long& sse) {
  sse = 0;
  for (int i = 0; i < count; ++i) {
    const int t = texelList[i];
    int best = 0;
    long long bestError = std::numeric_limits<long long>::max();
    for (int k = 0; k < indexCount; ++k) {
      long long error = 0;
      for (int c = 0; c < channelCount; ++c) {
        const long long d = palette[k][channelMap[c]] - values[t][channelMap[c]];
        error += d * d;
      }
      if (error < bestError) {
        bestError = error;
        best = k;
      }
    }
    indices[i] = best;
    sse += bestError;
  }
}

// Initial indices from the principal axis of the texel cloud (power
// iteration on the covariance matrix; deterministic).
void initialIndices(const int values[][4], const int* texelList, int count, const int channelMap[],
                    int channelCount, int indexCount, int* indices) {
  if (count == 0) return;
  double mean[4] = {0, 0, 0, 0};
  for (int i = 0; i < count; ++i)
    for (int c = 0; c < channelCount; ++c) mean[c] += values[texelList[i]][channelMap[c]];
  for (int c = 0; c < channelCount; ++c) mean[c] /= count;
  double cov[4][4] = {{0}};
  for (int i = 0; i < count; ++i) {
    double d[4];
    for (int c = 0; c < channelCount; ++c) d[c] = values[texelList[i]][channelMap[c]] - mean[c];
    for (int a = 0; a < channelCount; ++a)
      for (int b = 0; b < channelCount; ++b) cov[a][b] += d[a] * d[b];
  }
  double axis[4] = {0.5, 0.5, 0.5, 0.5};
  for (int iteration = 0; iteration < 12; ++iteration) {
    double next[4] = {0, 0, 0, 0};
    for (int a = 0; a < channelCount; ++a)
      for (int b = 0; b < channelCount; ++b) next[a] += cov[a][b] * axis[b];
    double norm = 0.0;
    for (int c = 0; c < channelCount; ++c) norm += next[c] * next[c];
    norm = std::sqrt(norm);
    if (norm < 1e-12) break;
    for (int c = 0; c < channelCount; ++c) axis[c] = next[c] / norm;
  }
  double lo = 1e30, hi = -1e30;
  double positions[16];
  for (int i = 0; i < count; ++i) {
    double p = 0.0;
    for (int c = 0; c < channelCount; ++c)
      p += (values[texelList[i]][channelMap[c]] - mean[c]) * axis[c];
    positions[i] = p;
    lo = std::min(lo, p);
    hi = std::max(hi, p);
  }
  for (int i = 0; i < count; ++i) {
    if (hi - lo < 1e-9) {
      indices[i] = 0;
    } else {
      const double scaled = (positions[i] - lo) / (hi - lo) * (indexCount - 1);
      indices[i] = std::min(indexCount - 1, std::max(0, static_cast<int>(std::lround(scaled))));
    }
  }
}

// Quantizer description for ramp endpoint fields.
//   sharedP: raw value = (q << 1) | p with expansion from `bits` (p-bit modes).
//   sameP:   both endpoints of the ramp share one p-bit (mode 1 subsets);
//            otherwise each endpoint has its own (mode 6).
struct Quantizer {
  int bits = 8;
  bool sharedP = false;
  bool sameP = true;
};

// Fit a single-subset joint ramp: one index stream over a channel group.
// `anchorMember` is the position inside `texelList` of the format's fix-up
// texel (its index is stored one bit shorter and must stay below half the
// index range).
struct RampFit {
  int epq[2][4] = {{0}};  // quantized fields per endpoint (channel-mapped)
  int p[2] = {0, 0};      // p-bit per endpoint (sharedP modes)
  int indices[16] = {0};  // per local texel order of texelList
  long long sse = std::numeric_limits<long long>::max();
};

int endpointRaw(const RampFit& fit, const Quantizer& q, int e, int channel) {
  return q.sharedP ? ((fit.epq[e][channel] << 1) | fit.p[e]) : fit.epq[e][channel];
}

void rampPalette(const RampFit& fit, const Quantizer& q, const int channelMap[], int channelCount,
                 int indexBits, int palette[16][4]) {
  const int* weights = weightTable(indexBits);
  for (int k = 0; k < (1 << indexBits); ++k) {
    for (int c = 0; c < 4; ++c) palette[k][c] = 0;
    for (int c = 0; c < channelCount; ++c) {
      const int ch = channelMap[c];
      const int a = expandBits(endpointRaw(fit, q, 0, ch), q.bits);
      const int b = expandBits(endpointRaw(fit, q, 1, ch), q.bits);
      palette[k][ch] = lerp256(a, b, weights[k]);
    }
  }
}

RampFit fitRamp(const Texels& texels, const int* texelList, int count, const int channelMap[],
                int channelCount, int indexBits, const Quantizer& quantizer, int iterations,
                int anchorMember) {
  RampFit best;
  if (count == 0) return best;
  const int indexCount = 1 << indexBits;
  int indices[16];
  initialIndices(texels.v, texelList, count, channelMap, channelCount, indexCount, indices);

  for (int iteration = 0; iteration < iterations; ++iteration) {
    double target[2][4] = {{0}};
    for (int c = 0; c < channelCount; ++c) {
      int values[16];
      for (int i = 0; i < count; ++i) values[i] = texels.v[texelList[i]][channelMap[c]];
      double e0, e1;
      lsEndpoints(values, indices, count, weightTable(indexBits), e0, e1);
      target[0][channelMap[c]] = e0;
      target[1][channelMap[c]] = e1;
    }
    RampFit candidate;
    for (int i = 0; i < count; ++i) candidate.indices[i] = indices[i];
    if (quantizer.sharedP) {
      long long bestQError = std::numeric_limits<long long>::max();
      const int pCombos = quantizer.sameP ? 2 : 4;
      for (int combo = 0; combo < pCombos; ++combo) {
        const int p0 = quantizer.sameP ? combo : (combo & 1);
        const int p1 = quantizer.sameP ? combo : ((combo >> 1) & 1);
        int epq[2][4] = {{0}};
        long long error = 0;
        for (int e = 0; e < 2; ++e) {
          const int p = e == 0 ? p0 : p1;
          for (int c = 0; c < channelCount; ++c) {
            const int t = clamp255(static_cast<int>(std::lround(target[e][channelMap[c]])));
            epq[e][channelMap[c]] = nearestGridShared(t, p, quantizer.bits);
            const int got = expandBits((epq[e][channelMap[c]] << 1) | p, quantizer.bits);
            error += static_cast<long long>(got - t) * (got - t);
          }
        }
        if (error < bestQError) {
          bestQError = error;
          for (int e = 0; e < 2; ++e)
            for (int c = 0; c < 4; ++c) candidate.epq[e][c] = epq[e][c];
          candidate.p[0] = p0;
          candidate.p[1] = p1;
        }
      }
    } else {
      for (int e = 0; e < 2; ++e) {
        for (int c = 0; c < channelCount; ++c) {
          const int t = clamp255(static_cast<int>(std::lround(target[e][channelMap[c]])));
          candidate.epq[e][channelMap[c]] = nearestGrid(t, quantizer.bits);
        }
      }
    }
    int palette[16][4];
    rampPalette(candidate, quantizer, channelMap, channelCount, indexBits, palette);
    long long sse = 0;
    assignIndices(texels.v, texelList, count, channelMap, channelCount, palette, indexCount,
                  candidate.indices, sse);
    if (sse < best.sse) {
      best = candidate;
      best.sse = sse;
    }
    for (int i = 0; i < count; ++i) indices[i] = candidate.indices[i];
    if (best.sse == 0) break;
  }

  // Fix-up constraint: the anchor texel's index must fit in indexBits - 1
  // bits. Swapping the endpoints and inverting every index preserves the
  // decoded colors while moving the anchor index into range.
  const int limit = 1 << (indexBits - 1);
  if (best.indices[anchorMember] >= limit) {
    for (int c = 0; c < 4; ++c) std::swap(best.epq[0][c], best.epq[1][c]);
    std::swap(best.p[0], best.p[1]);
    for (int i = 0; i < count; ++i) best.indices[i] = (1 << indexBits) - 1 - best.indices[i];
  }
  return best;
}

// ---------------------------------------------------------------------------
// Packed candidates.
// ---------------------------------------------------------------------------

struct Candidate {
  u8 bytes[kBlockSize] = {0};
  long long sse = std::numeric_limits<long long>::max();
};

void offerCandidate(const Texels& texels, int channelCount, const u8* bytes, Candidate& best) {
  BlockDecode decoded{};
  decodeBc7Block(bytes, decoded);
  const long long sse = blockSse(decoded, texels, channelCount);
  if (sse < best.sse) {
    best.sse = sse;
    for (int i = 0; i < kBlockSize; ++i) best.bytes[i] = bytes[i];
  }
}

void writeIndices(BitWriter& writer, const int* indices, int count, int indexBits,
                  const bool* anchor) {
  for (int t = 0; t < count; ++t) {
    writer.put(static_cast<u32>(indices[t]), indexBits - (anchor[t] ? 1 : 0));
  }
}

// Mode 6: single subset, RGBA 7-bit fields + per-endpoint p-bits, 4-bit
// indices. The p-bit is the LSB of every channel of its endpoint.
void packMode6(const RampFit& fit, u8* out) {
  BitWriter writer;
  writer.put(0x40, 7);  // mode 6
  for (int c = 0; c < 4; ++c) {
    for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(fit.epq[e][c]), 7);
  }
  writer.put(static_cast<u32>(fit.p[0]), 1);
  writer.put(static_cast<u32>(fit.p[1]), 1);
  bool anchor[16] = {false};
  anchor[0] = true;
  writeIndices(writer, fit.indices, 16, 4, anchor);
  writer.finish(out);
}

// Mode 5: single subset, RGB 7-bit + A 8-bit, dual 2-bit index streams,
// rotation. The alpha stream stores the rotated source channel.
void packMode5(const RampFit& color, const RampFit& alpha, int rotation, int alphaChannel,
               u8* out) {
  BitWriter writer;
  writer.put(0x20, 6);  // mode 5
  writer.put(static_cast<u32>(rotation), 2);
  for (int c = 0; c < 3; ++c) {
    for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(color.epq[e][c]), 7);
  }
  for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(alpha.epq[e][alphaChannel]), 8);
  bool anchor[16] = {false};
  anchor[0] = true;
  writeIndices(writer, color.indices, 16, 2, anchor);
  writeIndices(writer, alpha.indices, 16, 2, anchor);
  writer.finish(out);
}

// Mode 4: single subset, RGB 5-bit + A 6-bit; primary index stream 2-bit,
// secondary 3-bit; rotation + index selection. `primary` is always the 2-bit
// stream (color with selection 0, alpha with selection 1).
void packMode4(const RampFit& primary, const RampFit& secondary, int rotation, int selection,
               int colorChannel[3], int alphaChannel, u8* out) {
  BitWriter writer;
  writer.put(0x10, 5);  // mode 4
  writer.put(static_cast<u32>(rotation), 2);
  writer.put(static_cast<u32>(selection), 1);
  const RampFit& color = selection == 0 ? primary : secondary;
  const RampFit& alpha = selection == 0 ? secondary : primary;
  for (int c = 0; c < 3; ++c) {
    for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(color.epq[e][colorChannel[c]]), 5);
  }
  for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(alpha.epq[e][alphaChannel]), 6);
  bool anchor[16] = {false};
  anchor[0] = true;
  writeIndices(writer, primary.indices, 16, 2, anchor);
  writeIndices(writer, secondary.indices, 16, 3, anchor);
  writer.finish(out);
}

// Mode 1: two RGB subsets (64 partitions), 6-bit endpoint fields + shared
// p-bits per subset, 3-bit indices.
void packMode1(const RampFit& subset0, const RampFit& subset1, int partition, const bool* anchor0,
               const bool* anchor1, const int* subsetOf, u8* out) {
  BitWriter writer;
  writer.put(0x2, 2);  // mode 1
  writer.put(static_cast<u32>(partition), 6);
  for (int c = 0; c < 3; ++c) {
    for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(subset0.epq[e][c]), 6);
    for (int e = 0; e < 2; ++e) writer.put(static_cast<u32>(subset1.epq[e][c]), 6);
  }
  writer.put(static_cast<u32>(subset0.p[0]), 1);
  writer.put(static_cast<u32>(subset1.p[0]), 1);
  int indices[16];
  bool anchor[16];
  int cursor0 = 0, cursor1 = 0;
  for (int t = 0; t < 16; ++t) {
    if (subsetOf[t] == 0) {
      indices[t] = subset0.indices[cursor0];
      anchor[t] = anchor0[t];
      ++cursor0;
    } else {
      indices[t] = subset1.indices[cursor1];
      anchor[t] = anchor1[t];
      ++cursor1;
    }
  }
  writeIndices(writer, indices, 16, 3, anchor);
  writer.finish(out);
}

// ---------------------------------------------------------------------------
// Per-mode fitting. Rotation semantics: the decode-time swap trades alpha
// with channel (rotation - 1), so the encoded color channel (rotation - 1)
// carries source alpha and the encoded alpha field carries that source
// channel.
// ---------------------------------------------------------------------------

struct RotationMap {
  int color[3];   // source channel per encoded color channel
  int alpha;      // source channel for the encoded alpha field
};

RotationMap rotationMap(int rotation) {
  RotationMap map{{0, 1, 2}, 3};
  if (rotation != 0) {
    map.alpha = rotation - 1;
    map.color[map.alpha] = 3;
  }
  return map;
}

void fitMode6(const Texels& texels, int channelCount, Candidate& best) {
  const int all[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  const int channels[4] = {0, 1, 2, 3};
  Quantizer quantizer;
  quantizer.bits = 8;
  quantizer.sharedP = true;
  quantizer.sameP = false;
  RampFit fit = fitRamp(texels, all, 16, channels, channelCount, 4, quantizer, 3, 0);
  u8 bytes[kBlockSize];
  packMode6(fit, bytes);
  offerCandidate(texels, channelCount, bytes, best);
}

void fitMode5(const Texels& texels, int channelCount, Candidate& best) {
  const int all[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  for (int rotation = 0; rotation < 4; ++rotation) {
    const RotationMap map = rotationMap(rotation);
    Quantizer colorQuantizer;
    colorQuantizer.bits = 7;
    RampFit color = fitRamp(texels, all, 16, map.color, 3, 2, colorQuantizer, 3, 0);
    Quantizer alphaQuantizer;
    alphaQuantizer.bits = 8;
    const int alphaMap[1] = {map.alpha};
    RampFit alpha = fitRamp(texels, all, 16, alphaMap, 1, 2, alphaQuantizer, 3, 0);
    u8 bytes[kBlockSize];
    packMode5(color, alpha, rotation, map.alpha, bytes);
    offerCandidate(texels, channelCount, bytes, best);
    if (best.sse == 0) break;
  }
}

void fitMode4(const Texels& texels, int channelCount, Candidate& best) {
  const int all[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  for (int rotation = 0; rotation < 4; ++rotation) {
    const RotationMap map = rotationMap(rotation);
    const int alphaMap[1] = {map.alpha};
    for (int selection = 0; selection < 2; ++selection) {
      // selection 0: color uses the 2-bit primary stream, alpha the 3-bit
      // secondary; selection 1 swaps the roles.
      const int colorIndexBits = selection == 0 ? 2 : 3;
      const int alphaIndexBits = selection == 0 ? 3 : 2;
      Quantizer colorQuantizer;
      colorQuantizer.bits = 5;
      RampFit color = fitRamp(texels, all, 16, map.color, 3, colorIndexBits, colorQuantizer, 3, 0);
      Quantizer alphaQuantizer;
      alphaQuantizer.bits = 6;
      RampFit alpha = fitRamp(texels, all, 16, alphaMap, 1, alphaIndexBits, alphaQuantizer, 3, 0);
      RampFit primary = selection == 0 ? color : alpha;
      RampFit secondary = selection == 0 ? alpha : color;
      u8 bytes[kBlockSize];
      int colorMapCopy[3] = {map.color[0], map.color[1], map.color[2]};
      packMode4(primary, secondary, rotation, selection, colorMapCopy, map.alpha, bytes);
      offerCandidate(texels, channelCount, bytes, best);
    }
    if (best.sse == 0) break;
  }
}

void fitMode1(const Texels& texels, int channelCount, Candidate& best) {
  struct PartitionScore {
    int partition;
    long long prefit;
  };
  PartitionScore scores[64];
  const int channels[3] = {0, 1, 2};
  const u8* table = &kPart2[0][0];
  for (int partition = 0; partition < 64; ++partition) {
    long long sse = 0;
    for (int subset = 0; subset < 2; ++subset) {
      int members[16];
      int count = 0;
      for (int t = 0; t < 16; ++t)
        if ((table[partition * 16 + t] & 0x03) == subset) members[count++] = t;
      Quantizer quantizer;
      quantizer.bits = 7;
      quantizer.sharedP = true;
      quantizer.sameP = true;
      RampFit fit = fitRamp(texels, members, count, channels, 3, 3, quantizer, 1, 0);
      sse += fit.sse;
    }
    scores[partition] = {partition, sse};
  }
  std::stable_sort(scores, scores + 64, [](const PartitionScore& a, const PartitionScore& b) {
    return a.prefit < b.prefit;
  });
  for (int rank = 0; rank < 8; ++rank) {
    const int partition = scores[rank].partition;
    RampFit fits[2];
    int subsetOf[16];
    bool anchor[2][16] = {{false}};
    for (int subset = 0; subset < 2; ++subset) {
      int members[16];
      int count = 0;
      int anchorLocal = 0;
      for (int t = 0; t < 16; ++t) {
        subsetOf[t] = table[partition * 16 + t] & 0x03;
        if (subsetOf[t] == subset) {
          anchor[subset][t] = (table[partition * 16 + t] & 0x80) != 0;
          if (anchor[subset][t]) anchorLocal = count;
          members[count++] = t;
        }
      }
      Quantizer quantizer;
      quantizer.bits = 7;
      quantizer.sharedP = true;
      quantizer.sameP = true;
      fits[subset] = fitRamp(texels, members, count, channels, 3, 3, quantizer, 3, anchorLocal);
    }
    u8 bytes[kBlockSize];
    packMode1(fits[0], fits[1], partition, anchor[0], anchor[1], subsetOf, bytes);
    offerCandidate(texels, channelCount, bytes, best);
    if (best.sse == 0) break;
  }
}

void encodeBc7Block(const Texels& texels, int channelCount, u8* out16) {
  Candidate best;
  fitMode1(texels, channelCount, best);
  if (best.sse > 0) fitMode4(texels, channelCount, best);
  if (best.sse > 0) fitMode5(texels, channelCount, best);
  if (best.sse > 0) fitMode6(texels, channelCount, best);
  for (int i = 0; i < kBlockSize; ++i) out16[i] = best.bytes[i];
}

// ---------------------------------------------------------------------------
// Public API plumbing (mirrors the ETC2 encoder's validation, transactional
// and mip-chain rules).
// ---------------------------------------------------------------------------

Bc7Status validateOptions(const Bc7Options& options) {
  if (!std::isfinite(options.maxMeanSquaredError) || options.maxMeanSquaredError < 0.0)
    return Bc7Status::InvalidInput;
  return Bc7Status::Success;
}

Bc7Status validateImage(const Image& image, bool rgba, usize& pixels, usize& channels) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192)
    return Bc7Status::InvalidInput;
  channels = static_cast<usize>(image.channels);
  if (rgba) {
    if (image.channels != 4) return Bc7Status::InvalidInput;
  } else if (image.channels != 3 && image.channels != 4) {
    return Bc7Status::InvalidInput;
  }
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  pixels = width * height;
  if (image.pixels.size() != pixels * channels) return Bc7Status::InvalidInput;
  if (!rgba && channels == 4U) {
    for (usize i = 0; i < pixels; ++i) {
      if (image.pixels[i * 4U + 3U] != 255U) return Bc7Status::NotOpaque;
    }
  }
  return Bc7Status::Success;
}

usize levelBytes(i32 width, i32 height) {
  return ((static_cast<usize>(width) + 3U) / 4U) * ((static_cast<usize>(height) + 3U) / 4U) * 16U;
}

Image boxDownsample(const Image& level) {
  Image next;
  next.width = std::max(1, level.width / 2);
  next.height = std::max(1, level.height / 2);
  next.channels = level.channels;
  const usize channels = static_cast<usize>(level.channels);
  const usize sourceWidth = static_cast<usize>(level.width),
             sourceHeight = static_cast<usize>(level.height);
  const usize targetWidth = static_cast<usize>(next.width),
             targetHeight = static_cast<usize>(next.height);
  next.pixels.resize(targetWidth * targetHeight * channels);
  for (usize y = 0; y < targetHeight; ++y) {
    const usize y0 = y * sourceHeight / targetHeight, y1 = (y + 1U) * sourceHeight / targetHeight;
    for (usize x = 0; x < targetWidth; ++x) {
      const usize x0 = x * sourceWidth / targetWidth, x1 = (x + 1U) * sourceWidth / targetWidth;
      const unsigned int count = static_cast<unsigned int>((x1 - x0) * (y1 - y0));
      for (usize c = 0; c < channels; ++c) {
        unsigned int sum = 0U;
        for (usize sy = y0; sy < y1; ++sy) {
          for (usize sx = x0; sx < x1; ++sx) {
            sum += level.pixels[(sy * sourceWidth + sx) * channels + c];
          }
        }
        next.pixels[(y * targetWidth + x) * channels + c] =
            static_cast<u8>((sum + count / 2U) / count);
      }
    }
  }
  return next;
}

Bc7Status encodeLevel(const Image& image, int channelCount, Bc7Image& out, Bc7Quality& stats) {
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  const usize channels = static_cast<usize>(image.channels);
  const usize blocksX = (width + 3U) / 4U, blocksY = (height + 3U) / 4U;
  Bc7Image result;
  result.width = image.width;
  result.height = image.height;
  result.blocks.assign(blocksX * blocksY * 16U, 0U);
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      Texels texels{};
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const usize px = std::min(bx * 4U + static_cast<usize>(x), width - 1U);
          const usize py = std::min(by * 4U + static_cast<usize>(y), height - 1U);
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          texels.v[y * 4 + x][0] = pixel[0];
          texels.v[y * 4 + x][1] = pixel[1];
          texels.v[y * 4 + x][2] = pixel[2];
          texels.v[y * 4 + x][3] = channels == 4U ? pixel[3] : 255;
        }
      }
      encodeBc7Block(texels, channelCount, &result.blocks[(by * blocksX + bx) * 16U]);
    }
  }
  u64 squaredError = 0U;
  int maxError = 0;
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      BlockDecode decoded{};
      decodeBc7Block(&result.blocks[(by * blocksX + bx) * 16U], decoded);
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const usize px = bx * 4U + static_cast<usize>(x), py = by * 4U + static_cast<usize>(y);
          if (px >= width || py >= height) continue;
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          for (int c = 0; c < channelCount; ++c) {
            const int delta = decoded.colors[y * 4 + x][c] - pixel[c];
            squaredError += static_cast<u64>(delta * delta);
            maxError = std::max(maxError, std::abs(delta));
          }
        }
      }
    }
  }
  stats.meanSquaredError =
      static_cast<f64>(squaredError) /
      static_cast<f64>(width * height * static_cast<usize>(channelCount));
  stats.maximumChannelError = static_cast<u8>(std::min(255, maxError));
  out = std::move(result);
  return Bc7Status::Success;
}

Bc7Status encode(const Image& image, const Bc7Options& options, bool rgba, Bc7Image& out,
                 Bc7Quality& quality) {
  if (validateOptions(options) != Bc7Status::Success) return Bc7Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc7Status valid = validateImage(image, rgba, pixels, channels);
  if (valid != Bc7Status::Success) return valid;
  const usize blocksX = (static_cast<usize>(image.width) + 3U) / 4U;
  const usize blocksY = (static_cast<usize>(image.height) + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 16U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return Bc7Status::BudgetExceeded;
  }
  Bc7Image result;
  Bc7Quality measured{};
  const Bc7Status encoded = encodeLevel(image, rgba ? 4 : 3, result, measured);
  if (encoded != Bc7Status::Success) return encoded;
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError ||
      measured.maximumChannelError > options.maxChannelError) {
    return Bc7Status::QualityRejected;
  }
  out = std::move(result);
  return Bc7Status::Success;
}

Bc7Status encodeChain(const Image& image, const Bc7Options& options, bool rgba, Bc7MipChain& out,
                      Bc7Quality& quality) {
  if (validateOptions(options) != Bc7Status::Success) return Bc7Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc7Status valid = validateImage(image, rgba, pixels, channels);
  if (valid != Bc7Status::Success) return valid;
  usize totalBytes = 0U;
  i32 width = image.width, height = image.height;
  const int levels = static_cast<int>(std::log2(std::max(width, height))) + 1;
  for (int i = 0; i < levels; ++i) {
    totalBytes += levelBytes(width, height);
    width = std::max(1, width / 2);
    height = std::max(1, height / 2);
  }
  if (totalBytes > options.maxOutputBytes) return Bc7Status::BudgetExceeded;
  Bc7MipChain result;
  result.width = image.width;
  result.height = image.height;
  Bc7Quality firstFailed{};
  bool failed = false;
  Image level = image;
  for (int i = 0; i < levels; ++i) {
    Bc7Image encoded;
    Bc7Quality measured{};
    const Bc7Status status = encodeLevel(level, rgba ? 4 : 3, encoded, measured);
    if (status != Bc7Status::Success) return status;
    if (!failed) {
      if (measured.meanSquaredError > options.maxMeanSquaredError ||
          measured.maximumChannelError > options.maxChannelError) {
        firstFailed = measured;
        failed = true;
      } else if (i == 0) {
        quality = measured;
      }
    }
    result.levels.push_back(std::move(encoded));
    if (i + 1 < levels) level = boxDownsample(level);
  }
  if (failed) {
    quality = firstFailed;
    return Bc7Status::QualityRejected;
  }
  out = std::move(result);
  return Bc7Status::Success;
}

}  // namespace

Bc7Status encodeBc7Rgb(const Image& image, const Bc7Options& options, Bc7Image& out,
                       Bc7Quality& quality) {
  return encode(image, options, false, out, quality);
}

Bc7Status encodeBc7Rgba(const Image& image, const Bc7Options& options, Bc7Image& out,
                        Bc7Quality& quality) {
  return encode(image, options, true, out, quality);
}

Bc7Status encodeBc7RgbMipChain(const Image& image, const Bc7Options& options, Bc7MipChain& out,
                               Bc7Quality& quality) {
  return encodeChain(image, options, false, out, quality);
}

Bc7Status encodeBc7RgbaMipChain(const Image& image, const Bc7Options& options, Bc7MipChain& out,
                                Bc7Quality& quality) {
  return encodeChain(image, options, true, out, quality);
}

}  // namespace kimia
