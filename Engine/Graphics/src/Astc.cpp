#include <kimia/Astc.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace kimia {

namespace {

constexpr int kBlockBytes = 16;
constexpr int kTexels = 16;
constexpr int kBlockBits = 128;

// ---------------------------------------------------------------------------
// 128-bit block helpers (LSB-first: bit 0 = bit 0 of byte 0).
// ---------------------------------------------------------------------------

u64 reverseBits64(u64 v) {
  v = ((v & 0x5555555555555555ULL) << 1) | ((v >> 1) & 0x5555555555555555ULL);
  v = ((v & 0x3333333333333333ULL) << 2) | ((v >> 2) & 0x3333333333333333ULL);
  v = ((v & 0x0F0F0F0F0F0F0F0FULL) << 4) | ((v >> 4) & 0x0F0F0F0F0F0F0F0FULL);
  v = ((v & 0x00FF00FF00FF00FFULL) << 8) | ((v >> 8) & 0x00FF00FF00FF00FFULL);
  v = ((v & 0x0000FFFF0000FFFFULL) << 16) | ((v >> 16) & 0x0000FFFF0000FFFFULL);
  return (v << 32) | (v >> 32);
}

struct BlockBits {
  u64 lo = 0, hi = 0;  // lo = bits 0..63, hi = bits 64..127
};

BlockBits loadBlock(const u8 bytes[16]) {
  BlockBits b;
  std::memcpy(&b.lo, bytes, 8);
  std::memcpy(&b.hi, bytes + 8, 8);
  return b;
}

void storeBlock(const BlockBits& b, u8 out[16]) {
  std::memcpy(out, &b.lo, 8);
  std::memcpy(out + 8, &b.hi, 8);
}

u64 getBits(const BlockBits& b, int start, int length) {
  // length <= 64, start + length <= 128
  if (length <= 0) return 0U;
  if (start >= 64) return (b.hi >> (start - 64)) &
                          (length == 64 ? ~0ULL : ((1ULL << length) - 1));
  const int lowLen = 64 - start;
  u64 v = b.lo >> start;
  if (length > lowLen) {
    v |= b.hi << lowLen;
  }
  return v & (length >= 64 ? ~0ULL : ((1ULL << length) - 1));
}

struct BitWriter {
  BlockBits bits;
  int pos = 0;
  void put(u64 value, int length) {
    for (int i = 0; i < length; ++i) {
      if (((value >> i) & 1ULL) != 0ULL) {
        if (pos < 64) {
          bits.lo |= 1ULL << pos;
        } else {
          bits.hi |= 1ULL << (pos - 64);
        }
      }
      ++pos;
    }
  }
};

struct BitReader {
  BlockBits bits;
  int pos = 0;
  u64 get(int length) {
    u64 v = getBits(bits, pos, length);
    pos += length;
    return v;
  }
};

// ---------------------------------------------------------------------------
// BISE (bounded integer sequence encoding) — trits (5 values / 8 bits) and
// quints (3 values / 7 bits) with interleaved value bits, per C.2.12.
// ---------------------------------------------------------------------------

const int kTritInterleave[5] = {2, 2, 1, 2, 1};
const int kQuintInterleave[3] = {3, 2, 2};

// Decoding tables (from the ASTC specification's C.2.12 construction).
const u8 kTritDecode[256][5] = {
{0, 0, 0, 0, 0},
{1, 0, 0, 0, 0},
{2, 0, 0, 0, 0},
{0, 0, 2, 0, 0},
{0, 1, 0, 0, 0},
{1, 1, 0, 0, 0},
{2, 1, 0, 0, 0},
{1, 0, 2, 0, 0},
{0, 2, 0, 0, 0},
{1, 2, 0, 0, 0},
{2, 2, 0, 0, 0},
{2, 0, 2, 0, 0},
{0, 2, 2, 0, 0},
{1, 2, 2, 0, 0},
{2, 2, 2, 0, 0},
{2, 0, 2, 0, 0},
{0, 0, 1, 0, 0},
{1, 0, 1, 0, 0},
{2, 0, 1, 0, 0},
{0, 1, 2, 0, 0},
{0, 1, 1, 0, 0},
{1, 1, 1, 0, 0},
{2, 1, 1, 0, 0},
{1, 1, 2, 0, 0},
{0, 2, 1, 0, 0},
{1, 2, 1, 0, 0},
{2, 2, 1, 0, 0},
{2, 1, 2, 0, 0},
{0, 0, 0, 2, 2},
{1, 0, 0, 2, 2},
{2, 0, 0, 2, 2},
{0, 0, 2, 2, 2},
{0, 0, 0, 1, 0},
{1, 0, 0, 1, 0},
{2, 0, 0, 1, 0},
{0, 0, 2, 1, 0},
{0, 1, 0, 1, 0},
{1, 1, 0, 1, 0},
{2, 1, 0, 1, 0},
{1, 0, 2, 1, 0},
{0, 2, 0, 1, 0},
{1, 2, 0, 1, 0},
{2, 2, 0, 1, 0},
{2, 0, 2, 1, 0},
{0, 2, 2, 1, 0},
{1, 2, 2, 1, 0},
{2, 2, 2, 1, 0},
{2, 0, 2, 1, 0},
{0, 0, 1, 1, 0},
{1, 0, 1, 1, 0},
{2, 0, 1, 1, 0},
{0, 1, 2, 1, 0},
{0, 1, 1, 1, 0},
{1, 1, 1, 1, 0},
{2, 1, 1, 1, 0},
{1, 1, 2, 1, 0},
{0, 2, 1, 1, 0},
{1, 2, 1, 1, 0},
{2, 2, 1, 1, 0},
{2, 1, 2, 1, 0},
{0, 1, 0, 2, 2},
{1, 1, 0, 2, 2},
{2, 1, 0, 2, 2},
{1, 0, 2, 2, 2},
{0, 0, 0, 2, 0},
{1, 0, 0, 2, 0},
{2, 0, 0, 2, 0},
{0, 0, 2, 2, 0},
{0, 1, 0, 2, 0},
{1, 1, 0, 2, 0},
{2, 1, 0, 2, 0},
{1, 0, 2, 2, 0},
{0, 2, 0, 2, 0},
{1, 2, 0, 2, 0},
{2, 2, 0, 2, 0},
{2, 0, 2, 2, 0},
{0, 2, 2, 2, 0},
{1, 2, 2, 2, 0},
{2, 2, 2, 2, 0},
{2, 0, 2, 2, 0},
{0, 0, 1, 2, 0},
{1, 0, 1, 2, 0},
{2, 0, 1, 2, 0},
{0, 1, 2, 2, 0},
{0, 1, 1, 2, 0},
{1, 1, 1, 2, 0},
{2, 1, 1, 2, 0},
{1, 1, 2, 2, 0},
{0, 2, 1, 2, 0},
{1, 2, 1, 2, 0},
{2, 2, 1, 2, 0},
{2, 1, 2, 2, 0},
{0, 2, 0, 2, 2},
{1, 2, 0, 2, 2},
{2, 2, 0, 2, 2},
{2, 0, 2, 2, 2},
{0, 0, 0, 0, 2},
{1, 0, 0, 0, 2},
{2, 0, 0, 0, 2},
{0, 0, 2, 0, 2},
{0, 1, 0, 0, 2},
{1, 1, 0, 0, 2},
{2, 1, 0, 0, 2},
{1, 0, 2, 0, 2},
{0, 2, 0, 0, 2},
{1, 2, 0, 0, 2},
{2, 2, 0, 0, 2},
{2, 0, 2, 0, 2},
{0, 2, 2, 0, 2},
{1, 2, 2, 0, 2},
{2, 2, 2, 0, 2},
{2, 0, 2, 0, 2},
{0, 0, 1, 0, 2},
{1, 0, 1, 0, 2},
{2, 0, 1, 0, 2},
{0, 1, 2, 0, 2},
{0, 1, 1, 0, 2},
{1, 1, 1, 0, 2},
{2, 1, 1, 0, 2},
{1, 1, 2, 0, 2},
{0, 2, 1, 0, 2},
{1, 2, 1, 0, 2},
{2, 2, 1, 0, 2},
{2, 1, 2, 0, 2},
{0, 2, 2, 2, 2},
{1, 2, 2, 2, 2},
{2, 2, 2, 2, 2},
{2, 0, 2, 2, 2},
{0, 0, 0, 0, 1},
{1, 0, 0, 0, 1},
{2, 0, 0, 0, 1},
{0, 0, 2, 0, 1},
{0, 1, 0, 0, 1},
{1, 1, 0, 0, 1},
{2, 1, 0, 0, 1},
{1, 0, 2, 0, 1},
{0, 2, 0, 0, 1},
{1, 2, 0, 0, 1},
{2, 2, 0, 0, 1},
{2, 0, 2, 0, 1},
{0, 2, 2, 0, 1},
{1, 2, 2, 0, 1},
{2, 2, 2, 0, 1},
{2, 0, 2, 0, 1},
{0, 0, 1, 0, 1},
{1, 0, 1, 0, 1},
{2, 0, 1, 0, 1},
{0, 1, 2, 0, 1},
{0, 1, 1, 0, 1},
{1, 1, 1, 0, 1},
{2, 1, 1, 0, 1},
{1, 1, 2, 0, 1},
{0, 2, 1, 0, 1},
{1, 2, 1, 0, 1},
{2, 2, 1, 0, 1},
{2, 1, 2, 0, 1},
{0, 0, 1, 2, 2},
{1, 0, 1, 2, 2},
{2, 0, 1, 2, 2},
{0, 1, 2, 2, 2},
{0, 0, 0, 1, 1},
{1, 0, 0, 1, 1},
{2, 0, 0, 1, 1},
{0, 0, 2, 1, 1},
{0, 1, 0, 1, 1},
{1, 1, 0, 1, 1},
{2, 1, 0, 1, 1},
{1, 0, 2, 1, 1},
{0, 2, 0, 1, 1},
{1, 2, 0, 1, 1},
{2, 2, 0, 1, 1},
{2, 0, 2, 1, 1},
{0, 2, 2, 1, 1},
{1, 2, 2, 1, 1},
{2, 2, 2, 1, 1},
{2, 0, 2, 1, 1},
{0, 0, 1, 1, 1},
{1, 0, 1, 1, 1},
{2, 0, 1, 1, 1},
{0, 1, 2, 1, 1},
{0, 1, 1, 1, 1},
{1, 1, 1, 1, 1},
{2, 1, 1, 1, 1},
{1, 1, 2, 1, 1},
{0, 2, 1, 1, 1},
{1, 2, 1, 1, 1},
{2, 2, 1, 1, 1},
{2, 1, 2, 1, 1},
{0, 1, 1, 2, 2},
{1, 1, 1, 2, 2},
{2, 1, 1, 2, 2},
{1, 1, 2, 2, 2},
{0, 0, 0, 2, 1},
{1, 0, 0, 2, 1},
{2, 0, 0, 2, 1},
{0, 0, 2, 2, 1},
{0, 1, 0, 2, 1},
{1, 1, 0, 2, 1},
{2, 1, 0, 2, 1},
{1, 0, 2, 2, 1},
{0, 2, 0, 2, 1},
{1, 2, 0, 2, 1},
{2, 2, 0, 2, 1},
{2, 0, 2, 2, 1},
{0, 2, 2, 2, 1},
{1, 2, 2, 2, 1},
{2, 2, 2, 2, 1},
{2, 0, 2, 2, 1},
{0, 0, 1, 2, 1},
{1, 0, 1, 2, 1},
{2, 0, 1, 2, 1},
{0, 1, 2, 2, 1},
{0, 1, 1, 2, 1},
{1, 1, 1, 2, 1},
{2, 1, 1, 2, 1},
{1, 1, 2, 2, 1},
{0, 2, 1, 2, 1},
{1, 2, 1, 2, 1},
{2, 2, 1, 2, 1},
{2, 1, 2, 2, 1},
{0, 2, 1, 2, 2},
{1, 2, 1, 2, 2},
{2, 2, 1, 2, 2},
{2, 1, 2, 2, 2},
{0, 0, 0, 1, 2},
{1, 0, 0, 1, 2},
{2, 0, 0, 1, 2},
{0, 0, 2, 1, 2},
{0, 1, 0, 1, 2},
{1, 1, 0, 1, 2},
{2, 1, 0, 1, 2},
{1, 0, 2, 1, 2},
{0, 2, 0, 1, 2},
{1, 2, 0, 1, 2},
{2, 2, 0, 1, 2},
{2, 0, 2, 1, 2},
{0, 2, 2, 1, 2},
{1, 2, 2, 1, 2},
{2, 2, 2, 1, 2},
{2, 0, 2, 1, 2},
{0, 0, 1, 1, 2},
{1, 0, 1, 1, 2},
{2, 0, 1, 1, 2},
{0, 1, 2, 1, 2},
{0, 1, 1, 1, 2},
{1, 1, 1, 1, 2},
{2, 1, 1, 1, 2},
{1, 1, 2, 1, 2},
{0, 2, 1, 1, 2},
{1, 2, 1, 1, 2},
{2, 2, 1, 1, 2},
{2, 1, 2, 1, 2},
{0, 2, 2, 2, 2},
{1, 2, 2, 2, 2},
{2, 2, 2, 2, 2},
{2, 1, 2, 2, 2},
};
const u8 kQuintDecode[128][3] = {
{0, 0, 0},
{1, 0, 0},
{2, 0, 0},
{3, 0, 0},
{4, 0, 0},
{0, 4, 0},
{4, 4, 0},
{4, 4, 4},
{0, 1, 0},
{1, 1, 0},
{2, 1, 0},
{3, 1, 0},
{4, 1, 0},
{1, 4, 0},
{4, 4, 1},
{4, 4, 4},
{0, 2, 0},
{1, 2, 0},
{2, 2, 0},
{3, 2, 0},
{4, 2, 0},
{2, 4, 0},
{4, 4, 2},
{4, 4, 4},
{0, 3, 0},
{1, 3, 0},
{2, 3, 0},
{3, 3, 0},
{4, 3, 0},
{3, 4, 0},
{4, 4, 3},
{4, 4, 4},
{0, 0, 1},
{1, 0, 1},
{2, 0, 1},
{3, 0, 1},
{4, 0, 1},
{0, 4, 1},
{4, 0, 4},
{0, 4, 4},
{0, 1, 1},
{1, 1, 1},
{2, 1, 1},
{3, 1, 1},
{4, 1, 1},
{1, 4, 1},
{4, 1, 4},
{1, 4, 4},
{0, 2, 1},
{1, 2, 1},
{2, 2, 1},
{3, 2, 1},
{4, 2, 1},
{2, 4, 1},
{4, 2, 4},
{2, 4, 4},
{0, 3, 1},
{1, 3, 1},
{2, 3, 1},
{3, 3, 1},
{4, 3, 1},
{3, 4, 1},
{4, 3, 4},
{3, 4, 4},
{0, 0, 2},
{1, 0, 2},
{2, 0, 2},
{3, 0, 2},
{4, 0, 2},
{0, 4, 2},
{2, 0, 4},
{3, 0, 4},
{0, 1, 2},
{1, 1, 2},
{2, 1, 2},
{3, 1, 2},
{4, 1, 2},
{1, 4, 2},
{2, 1, 4},
{3, 1, 4},
{0, 2, 2},
{1, 2, 2},
{2, 2, 2},
{3, 2, 2},
{4, 2, 2},
{2, 4, 2},
{2, 2, 4},
{3, 2, 4},
{0, 3, 2},
{1, 3, 2},
{2, 3, 2},
{3, 3, 2},
{4, 3, 2},
{3, 4, 2},
{2, 3, 4},
{3, 3, 4},
{0, 0, 3},
{1, 0, 3},
{2, 0, 3},
{3, 0, 3},
{4, 0, 3},
{0, 4, 3},
{0, 0, 4},
{1, 0, 4},
{0, 1, 3},
{1, 1, 3},
{2, 1, 3},
{3, 1, 3},
{4, 1, 3},
{1, 4, 3},
{0, 1, 4},
{1, 1, 4},
{0, 2, 3},
{1, 2, 3},
{2, 2, 3},
{3, 2, 3},
{4, 2, 3},
{2, 4, 3},
{0, 2, 4},
{1, 2, 4},
{0, 3, 3},
{1, 3, 3},
{2, 3, 3},
{3, 3, 3},
{4, 3, 3},
{3, 4, 3},
{0, 3, 4},
{1, 3, 4},
};


struct IseLayout {
  int trits = 0, quints = 0, bits = 0;
};

IseLayout iseLayout(int range) {
  IseLayout layout;
  // Ranges are 2^k-1, 3*2^k-1 or 5*2^k-1 (Table C.2.7 / C.2.10).
  int levels = range + 1;
  while ((levels % 2) == 0) {
    levels /= 2;
    ++layout.bits;
  }
  if (levels == 3) {
    layout.trits = 1;
  } else if (levels == 5) {
    layout.quints = 1;
  } else if (levels != 1) {
    // Not a legal ISE range; caller must not produce this.
    layout.bits = -1;
  }
  return layout;
}

int iseBitCount(int count, int range) {
  const IseLayout layout = iseLayout(range);
  const int tritBits = (count * 8 * layout.trits + 4) / 5;
  const int quintBits = (count * 7 * layout.quints + 2) / 3;
  return tritBits + quintBits + count * layout.bits;
}

int iseValsPerGroup(const IseLayout& layout) {
  return layout.trits != 0 ? 5 : (layout.quints != 0 ? 3 : 1);
}

int iseGroupBits(const IseLayout& layout) {
  const int n = iseValsPerGroup(layout);
  return n * layout.bits + (layout.trits != 0 ? 8 : (layout.quints != 0 ? 7 : 0));
}

void decodeIse(BitReader& reader, int count, int range, int* out) {
  const IseLayout layout = iseLayout(range);
  const int n = iseValsPerGroup(layout);
  const int groupBits = iseGroupBits(layout);
  const int* interleave = layout.trits != 0 ? kTritInterleave
                           : (layout.quints != 0 ? kQuintInterleave : nullptr);
  int bitsLeft = iseBitCount(count, range);
  int done = 0;
  while (bitsLeft > 0) {
    const u64 block = reader.get(std::min(bitsLeft, groupBits));
    int m[5] = {0, 0, 0, 0, 0};
    u64 encoded = 0;
    int encodedRead = 0;
    int cursor = 0;
    for (int i = 0; i < n; ++i) {
      m[i] = static_cast<int>((block >> cursor) & ((1U << layout.bits) - 1U));
      cursor += layout.bits;
      if (interleave != nullptr) {
        const u64 intBits = (block >> cursor) & ((1U << interleave[i]) - 1U);
        cursor += interleave[i];
        encoded |= intBits << encodedRead;
        encodedRead += interleave[i];
      }
    }
    for (int i = 0; i < n && done < count; ++i, ++done) {
      int value = m[i];
      if (layout.trits != 0) {
        value |= kTritDecode[static_cast<size_t>(encoded)][static_cast<size_t>(i)] << layout.bits;
      } else if (layout.quints != 0) {
        value |= kQuintDecode[static_cast<size_t>(encoded)][static_cast<size_t>(i)] << layout.bits;
      }
      out[done] = value;
    }
    bitsLeft -= groupBits;
  }
}

// Reverse maps for encoding: packed trits (base 3) -> encoded 8-bit pattern,
// packed quints (base 5) -> encoded 7-bit pattern. Built once, lazily.
struct IseReverse {
  int trit[243] = {0};
  int quint[125] = {0};
};

const IseReverse& iseReverse() {
  static const IseReverse* const reverse = []() {
    IseReverse* r = new IseReverse();
    for (int j = 0; j < 256; ++j) {
      int key = 0, p = 1;
      for (int i = 0; i < 5; ++i) {
        key += kTritDecode[j][i] * p;
        p *= 3;
      }
      r->trit[key] = j;  // first match wins, deterministic
    }
    for (int j = 0; j < 128; ++j) {
      int key = 0, p = 1;
      for (int i = 0; i < 3; ++i) {
        key += kQuintDecode[j][i] * p;
        p *= 5;
      }
      r->quint[key] = j;
    }
    return r;
  }();
  return *reverse;
}

void encodeIse(BitWriter& writer, const int* values, int count, int range) {
  const IseLayout layout = iseLayout(range);
  const int n = iseValsPerGroup(layout);
  const int encBits = layout.trits != 0 ? 8 : (layout.quints != 0 ? 7 : 0);
  const int* interleave = layout.trits != 0 ? kTritInterleave
                           : (layout.quints != 0 ? kQuintInterleave : nullptr);
  const IseReverse& reverse = iseReverse();
  int done = 0;
  while (done < count) {
    const int groupCount = std::min(n, count - done);
    // The bit budget for this group follows C.2.22; a partial group is
    // truncated exactly like the reference encoder (EncodeISEBlock).
    const int totalBits = ((groupCount * encBits) + n - 1) / n + groupCount * layout.bits;
    int m[5] = {0, 0, 0, 0, 0};
    int key = 0, p = 1;
    for (int i = 0; i < n; ++i) {
      const int v = done + i < count ? values[done + i] : 0;
      m[i] = v & ((1 << layout.bits) - 1);
      if (layout.trits != 0) {
        key += (v >> layout.bits) * p;
        p *= 3;
      } else if (layout.quints != 0) {
        key += (v >> layout.bits) * p;
        p *= 5;
      }
    }
    int encoded = 0;
    if (layout.trits != 0) {
      encoded = reverse.trit[key];
    } else if (layout.quints != 0) {
      encoded = reverse.quint[key];
    } else {
      encoded = m[0];
    }
    int bitsAdded = 0;
    for (int i = 0; i < groupCount; ++i) {
      if (bitsAdded + layout.bits <= totalBits) {
        writer.put(static_cast<u64>(m[i]), layout.bits);
        bitsAdded += layout.bits;
      }
      if (interleave != nullptr) {
        const int intBits = encoded & ((1 << interleave[i]) - 1);
        if (bitsAdded + interleave[i] <= totalBits) {
          writer.put(static_cast<u64>(intBits), interleave[i]);
          bitsAdded += interleave[i];
          encoded >>= interleave[i];
        }
      }
    }
    done += groupCount;
  }
}

// ---------------------------------------------------------------------------
// Quantization / unquantization (C.2.13 endpoints, C.2.17 weights).
// ---------------------------------------------------------------------------

int unquantTritValue(int trit, int bits, int range) {
  const int a = (bits & 1) ? 0x1FF : 0;
  int b = 0, c = 0;
  switch (range) {
    case 5: b = 0; c = 204; break;
    case 11: {
      const int x = (bits >> 1) & 0x1;
      b = (x << 1) | (x << 2) | (x << 4) | (x << 8);
      c = 93;
      break;
    }
    case 23: {
      const int x = (bits >> 1) & 0x3;
      b = x | (x << 2) | (x << 7);
      c = 44;
      break;
    }
    case 47: {
      const int x = (bits >> 1) & 0x7;
      b = x | (x << 6);
      c = 22;
      break;
    }
    case 95: {
      const int x = (bits >> 1) & 0xF;
      b = (x >> 2) | (x << 5);
      c = 11;
      break;
    }
    case 191: {
      const int x = (bits >> 1) & 0x1F;
      b = (x >> 4) | (x << 4);
      c = 5;
      break;
    }
    default: return 0;
  }
  int t = trit * c + b;
  t ^= a;
  return (a & 0x80) | (t >> 2);
}

int unquantQuintValue(int quint, int bits, int range) {
  const int a = (bits & 1) ? 0x1FF : 0;
  int b = 0, c = 0;
  switch (range) {
    case 9: b = 0; c = 113; break;
    case 19: {
      const int x = (bits >> 1) & 0x1;
      b = (x << 2) | (x << 3) | (x << 8);
      c = 54;
      break;
    }
    case 39: {
      const int x = (bits >> 1) & 0x3;
      b = (x >> 1) | (x << 1) | (x << 7);
      c = 26;
      break;
    }
    case 79: {
      const int x = (bits >> 1) & 0x7;
      b = (x >> 1) | (x << 6);
      c = 13;
      break;
    }
    case 159: {
      const int x = (bits >> 1) & 0xF;
      b = (x >> 3) | (x << 5);
      c = 6;
      break;
    }
    default: return 0;
  }
  int t = quint * c + b;
  t ^= a;
  return (a & 0x80) | (t >> 2);
}

int replicateBits(int value, int fromBits, int toBits) {
  int out = value;
  int have = fromBits;
  while (have < toBits) {
    const int take = std::min(fromBits, toBits - have);
    out <<= take;
    out |= value >> (fromBits - take);
    have += take;
  }
  return out;
}

int unquantTritWeight(int trit, int bits, int range) {
  const int a = (bits & 1) ? 0x7F : 0;
  int b = 0, c = 0;
  switch (range) {
    case 2: return (std::array<int, 3>{0, 32, 63})[static_cast<size_t>(trit)];
    case 5: c = 50; b = 0; break;
    case 11: {
      c = 23;
      b = (bits >> 1) & 1;
      b |= (b << 2) | (b << 6);
      break;
    }
    case 23: {
      c = 11;
      b = (bits >> 1) & 0x3;
      b |= (b << 5);
      break;
    }
    default: return 0;
  }
  int t = trit * c + b;
  t ^= a;
  return (a & 0x20) | (t >> 2);
}

int unquantQuintWeight(int quint, int bits, int range) {
  const int a = (bits & 1) ? 0x7F : 0;
  int b = 0, c = 0;
  switch (range) {
    case 4: return (std::array<int, 5>{0, 16, 32, 47, 63})[static_cast<size_t>(quint)];
    case 9: c = 28; b = 0; break;
    case 19: {
      c = 13;
      b = (bits >> 1) & 0x1;
      b = (b << 1) | (b << 6);
      break;
    }
    default: return 0;
  }
  int t = quint * c + b;
  t ^= a;
  return (a & 0x20) | (t >> 2);
}

// Unquantized levels for a range, indexed by the quantized value.
struct RangeTable {
  std::vector<int> levels;  // 0..255 (endpoints) or 0..64 (weights)
};

const RangeTable& endpointTable(int range) {
  static std::vector<RangeTable>* const cache = new std::vector<RangeTable>();
  for (const auto& t : *cache) {
    if (!t.levels.empty() && static_cast<int>(t.levels.size()) == range + 1) return t;
  }
  RangeTable table;
  const IseLayout layout = iseLayout(range);
  for (int v = 0; v <= range; ++v) {
    int level;
    if (layout.trits != 0) {
      level = unquantTritValue(v >> layout.bits, v & ((1 << layout.bits) - 1), range);
    } else if (layout.quints != 0) {
      level = unquantQuintValue(v >> layout.bits, v & ((1 << layout.bits) - 1), range);
    } else {
      level = replicateBits(v, layout.bits, 8);
    }
    table.levels.push_back(level);
  }
  cache->push_back(table);
  return cache->back();
}

const RangeTable& weightTable(int range) {
  static std::vector<RangeTable>* const cache = new std::vector<RangeTable>();
  for (const auto& t : *cache) {
    if (!t.levels.empty() && static_cast<int>(t.levels.size()) == range + 1) return t;
  }
  RangeTable table;
  const IseLayout layout = iseLayout(range);
  for (int v = 0; v <= range; ++v) {
    int level;
    if (layout.trits != 0) {
      level = unquantTritWeight(v >> layout.bits, v & ((1 << layout.bits) - 1), range);
    } else if (layout.quints != 0) {
      level = unquantQuintWeight(v >> layout.bits, v & ((1 << layout.bits) - 1), range);
    } else {
      level = replicateBits(v, layout.bits, 6);
    }
    // C.2.17: the unquantized weight lives in [0, 64); values above 32 are
    // bumped by one so the scale covers [0, 64] (this matches the reference
    // decoder's UnquantizeWeightFromRange).
    if (level > 32) level += 1;
    table.levels.push_back(level);
  }
  cache->push_back(table);
  return cache->back();
}

int quantizeToTable(const RangeTable& table, int target, int maximum) {
  int best = 0;
  int bestError = std::numeric_limits<int>::max();
  for (size_t i = 0; i < table.levels.size(); ++i) {
    const int delta = table.levels[i] - target;
    const int error = delta * delta;
    if (error < bestError) {
      bestError = error;
      best = static_cast<int>(i);
    }
  }
  (void)maximum;
  return best;
}

// ---------------------------------------------------------------------------
// Block mode (Table C.2.8) — parse and pack of the 11-bit weight config.
// ---------------------------------------------------------------------------

struct WeightConfig {
  int gridW = 0, gridH = 0;
  int range = 0;
  bool dualPlane = false;
  bool valid = false;
};

const int kWeightRangeTable[16] = {-1, -1, 1, 2, 3, 4, 5, 7, -1, -1, 9, 11, 15, 19, 23, 31};

WeightConfig parseBlockMode(u64 low) {
  WeightConfig config;
  if ((low & 0x1FF) == 0x1FC) return config;  // void extent: not a weight config
  int mode = -1;
  int a = 0;
  if ((low & 0x3) != 0) {
    const int m = static_cast<int>((low >> 2) & 0x3);
    a = static_cast<int>((low >> 5) & 0x3);
    if (m == 3) {
      mode = ((low >> 8) & 1) != 0 ? 4 : 3;
    } else {
      mode = m;
    }
  } else {
    const int m = static_cast<int>((low >> 5) & 0xF);
    if ((m & 0xC) == 0x0) {
      if ((low & 0xF) == 0) return config;  // reserved
      mode = 5;
    } else if ((m & 0xC) == 0x4) {
      mode = 6;
    } else if (m == 0xC) {
      mode = 7;
    } else if (m == 0xD) {
      mode = 8;
    } else if ((m & 0xC) == 0x8) {
      mode = 9;
    } else {
      return config;  // 0xE/0xF reserved
    }
    a = static_cast<int>((low >> 5) & 0x3);
  }
  // Grid dimensions per mode.
  switch (mode) {
    case 0: config.gridW = ((low >> 7) & 0x3) + 4; config.gridH = a + 2; break;
    case 1: config.gridW = ((low >> 7) & 0x3) + 8; config.gridH = a + 2; break;
    case 2: config.gridW = a + 2; config.gridH = ((low >> 7) & 0x3) + 8; break;
    case 3: config.gridW = a + 2; config.gridH = ((low >> 7) & 0x1) + 6; break;
    case 4: config.gridW = ((low >> 7) & 0x1) + 2; config.gridH = a + 2; break;
    case 5: config.gridW = 12; config.gridH = a + 2; break;
    case 6: config.gridW = a + 2; config.gridH = 12; break;
    case 7: config.gridW = 6; config.gridH = 10; break;
    case 8: config.gridW = 10; config.gridH = 6; break;
    case 9: config.gridW = a + 6; config.gridH = ((low >> 9) & 0x3) + 6; break;
  }
  // Weight range: r = bit4 | (bits0-1 or bits2-3) << 1, h = bit9 (mode 9: 0).
  int r = static_cast<int>((low >> 4) & 1);
  if (mode <= 4) {
    r |= static_cast<int>(low & 0x3) << 1;
  } else {
    r |= static_cast<int>((low >> 2) & 0x3) << 1;
  }
  const int h = (mode == 9) ? 0 : static_cast<int>((low >> 9) & 1);
  config.range = kWeightRangeTable[(h << 3) | r];
  if (config.range < 0) return config;
  config.dualPlane = mode != 9 && ((low >> 10) & 1) != 0;
  config.valid = true;
  return config;
}

// PackTable for block modes (inverse of parse): [mode] = {minW, maxW, minH,
// maxH, r0pos, r1pos, r2pos, xoffpos, yoffpos, singlePlaneLowPrec}.
struct PackModeInfo {
  int minW, maxW, minH, maxH;
  int r0pos, r1pos, r2pos;
  int xoffpos, yoffpos;
  bool singlePlaneLowPrec;
};

const PackModeInfo kPackModes[10] = {
    {4, 7, 2, 5, 4, 0, 1, 7, 5, false},   {8, 11, 2, 5, 4, 0, 1, 7, 5, false},
    {2, 5, 8, 11, 4, 0, 1, 5, 7, false},  {2, 5, 6, 7, 4, 0, 1, 5, 7, false},
    {2, 3, 2, 5, 4, 0, 1, 7, 5, false},   {12, 12, 2, 5, 4, 2, 3, -1, 5, false},
    {2, 5, 12, 12, 4, 2, 3, 5, -1, false},{6, 6, 10, 10, 4, 2, 3, -1, -1, false},
    {10, 10, 6, 6, 4, 2, 3, -1, -1, false}, {6, 9, 6, 9, 4, 2, 3, 5, 9, true},
};

const int kPackMasks[10] = {0x0, 0x4, 0x8, 0xC, 0x10C, 0x0, 0x80, 0x180, 0x1A0, 0x100};

const int kPackRanges[12] = {1, 2, 3, 4, 5, 7, 9, 11, 15, 19, 23, 31};
const int kPackRangeEnc[12][3] = {
    {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1},
    {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1},
};

bool packBlockMode(int gridW, int gridH, int range, bool dualPlane, u64& out11) {
  const bool highPrec = range > 7;
  int r[3] = {0, 0, 0};
  int slot = -1;
  for (int i = 0; i < 12; ++i) {
    if (kPackRanges[i] == range) {
      // Prefer the low-precision encoding slot when both exist (slots 0-5
      // versus 6-11 describe the same ranges at h = 0 / h = 1).
      slot = highPrec ? (i < 6 ? i + 6 : i) : (i < 6 ? i : i - 6);
      r[0] = kPackRangeEnc[slot][0];
      r[1] = kPackRangeEnc[slot][1];
      r[2] = kPackRangeEnc[slot][2];
      break;
    }
  }
  if (slot < 0) return false;
  for (int mode = 0; mode < 10; ++mode) {
    const PackModeInfo& info = kPackModes[mode];
    if (gridW < info.minW || gridW > info.maxW || gridH < info.minH || gridH > info.maxH) continue;
    if (info.singlePlaneLowPrec && (dualPlane || highPrec)) continue;
    u64 encoded = static_cast<u64>(kPackMasks[mode]);
    auto setBit = [&encoded](int value, int position) {
      if (position < 0) return;
      encoded = (encoded & ~(1ULL << position)) | ((static_cast<u64>(value) & 1ULL) << position);
    };
    setBit(r[0], info.r0pos);
    setBit(r[1], info.r1pos);
    setBit(r[2], info.r2pos);
    encoded |= static_cast<u64>(gridW - info.minW) << (info.xoffpos < 0 ? 0 : info.xoffpos);
    if (info.yoffpos >= 0) encoded |= static_cast<u64>(gridH - info.minH) << info.yoffpos;
    if (!info.singlePlaneLowPrec) {
      setBit(highPrec ? 1 : 0, 9);
      setBit(dualPlane ? 1 : 0, 10);
    }
    out11 = encoded;
    // Validate round-trip through the parser.
    const WeightConfig check = parseBlockMode(encoded);
    return check.valid && check.gridW == gridW && check.gridH == gridH && check.range == range &&
           check.dualPlane == dualPlane;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Partitioning (C.2.21 hash).
// ---------------------------------------------------------------------------

int selectPartition(int seed, int x, int y, int count, int numTexels) {
  if (count <= 1) return 0;
  if (numTexels < 31) {
    x <<= 1;
    y <<= 1;
  }
  seed += (count - 1) * 1024;
  u32 rnum = static_cast<u32>(seed);
  rnum ^= rnum >> 15;
  rnum -= rnum << 17;
  rnum += rnum << 7;
  rnum += rnum << 4;
  rnum ^= rnum >> 5;
  rnum += rnum << 16;
  rnum ^= rnum >> 7;
  rnum ^= rnum >> 3;
  rnum ^= rnum << 6;
  rnum ^= rnum >> 17;
  u32 s[12];
  s[0] = rnum & 0xF;
  s[1] = (rnum >> 4) & 0xF;
  s[2] = (rnum >> 8) & 0xF;
  s[3] = (rnum >> 12) & 0xF;
  s[4] = (rnum >> 16) & 0xF;
  s[5] = (rnum >> 20) & 0xF;
  s[6] = (rnum >> 24) & 0xF;
  s[7] = (rnum >> 28) & 0xF;
  s[8] = (rnum >> 18) & 0xF;
  s[9] = (rnum >> 22) & 0xF;
  s[10] = (rnum >> 26) & 0xF;
  s[11] = ((rnum >> 30) | (rnum << 2)) & 0xF;
  for (int i = 0; i < 12; ++i) s[i] *= s[i];
  int sh1, sh2;
  if ((seed & 1) != 0) {
    sh1 = (seed & 2) ? 4 : 5;
    sh2 = (count == 3) ? 6 : 5;
  } else {
    sh1 = (count == 3) ? 6 : 5;
    sh2 = (seed & 2) ? 4 : 5;
  }
  const int sh3 = (seed & 0x10) ? sh1 : sh2;
  s[0] >>= sh1;
  s[1] >>= sh2;
  s[2] >>= sh1;
  s[3] >>= sh2;
  s[4] >>= sh1;
  s[5] >>= sh2;
  s[6] >>= sh1;
  s[7] >>= sh2;
  s[8] >>= sh3;
  s[9] >>= sh3;
  s[10] >>= sh3;
  s[11] >>= sh3;
  const u32 ux = static_cast<u32>(x), uy = static_cast<u32>(y);
  // z is always 0 for the 4x4 2D footprint; the spec's seed*Z terms vanish.
  int a = static_cast<int>(s[0] * ux + s[1] * uy) + static_cast<int>(rnum >> 14);
  int b = static_cast<int>(s[2] * ux + s[3] * uy) + static_cast<int>(rnum >> 10);
  int c = static_cast<int>(s[4] * ux + s[5] * uy) + static_cast<int>(rnum >> 6);
  int d = static_cast<int>(s[6] * ux + s[7] * uy) + static_cast<int>(rnum >> 2);
  a &= 0x3F;
  b &= 0x3F;
  c &= 0x3F;
  d &= 0x3F;
  if (count <= 3) d = 0;
  if (count <= 2) c = 0;
  if (a >= b && a >= c && a >= d) return 0;
  if (b >= c && b >= d) return 1;
  if (c >= d) return 2;
  return 3;
}

// ---------------------------------------------------------------------------
// Weight infill (C.2.18) for a 4x4 footprint.
// ---------------------------------------------------------------------------

void infillWeights(const int* grid, int gridW, int gridH, int out[16]) {
  const int ds = (1024 + 2) / 3;  // footprint width 4: (1024 + (4>>1)) / (4-1)
  const int dt = (1024 + 2) / 3;
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const int cs = ds * x;
      const int ct = dt * y;
      const int gs = (cs * (gridW - 1) + 32) >> 6;
      const int gt = (ct * (gridH - 1) + 32) >> 6;
      const int js = gs >> 4;
      const int jt = gt >> 4;
      const int fs = gs & 0xF;
      const int ft = gt & 0xF;
      const int f3 = (fs * ft + 8) >> 4;
      const int f2 = ft - f3;
      const int f1 = fs - f3;
      const int f0 = 16 - fs - ft + f3;
      const int pts[4] = {js + gridW * jt, js + gridW * jt + 1, js + gridW * (jt + 1),
                          js + gridW * (jt + 1) + 1};
      const int factors[4] = {f0, f1, f2, f3};
      int weight = 0;
      for (int i = 0; i < 4; ++i) {
        if (pts[i] < gridW * gridH) weight += grid[pts[i]] * factors[i];
      }
      out[y * 4 + x] = (weight + 8) >> 4;
    }
  }
}

// ---------------------------------------------------------------------------
// Color endpoint modes (C.2.14) — LDR only.
// ---------------------------------------------------------------------------

void blueContract(int c[4]) {
  c[0] = (c[0] + c[2]) >> 1;
  c[1] = (c[1] + c[2]) >> 1;
}

void bitTransferSigned(int& a, int& b) {
  b >>= 1;
  b |= a & 0x80;
  a >>= 1;
  a &= 0x3F;
  if ((a & 0x20) != 0) a -= 0x40;
}

int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

int numColorValuesForMode(int mode) { return ((mode / 4) + 1) * 2; }

bool isHdrMode(int mode) {
  return mode == 2 || mode == 3 || mode == 7 || mode == 11 || mode == 14 || mode == 15;
}

void decodeEndpoints(int mode, const int* values, int range, int e0[4], int e1[4]) {
  const RangeTable& table = endpointTable(range);
  auto unq = [&table, range](int v) {
    if (v < 0 || v > range) return 0;
    return table.levels[static_cast<size_t>(v)];
  };
  for (int c = 0; c < 4; ++c) {
    e0[c] = 0;
    e1[c] = 0;
  }
  switch (mode) {
    case 0: {  // Luminance direct
      const int l0 = unq(values[0]), l1 = unq(values[1]);
      e0[0] = e0[1] = e0[2] = l0;
      e1[0] = e1[1] = e1[2] = l1;
      e0[3] = e1[3] = 255;
      break;
    }
    case 1: {  // Luminance base + offset
      const int v0 = unq(values[0]), v1 = unq(values[1]);
      const int l0 = (v0 >> 2) | (v1 & 0xC0);
      const int l1 = std::min(l0 + (v1 & 0x3F), 0xFF);
      e0[0] = e0[1] = e0[2] = l0;
      e1[0] = e1[1] = e1[2] = l1;
      e0[3] = e1[3] = 255;
      break;
    }
    case 4: {  // Luminance + alpha direct
      const int v0 = unq(values[0]), v1 = unq(values[1]);
      e0[0] = e0[1] = e0[2] = v0;
      e1[0] = e1[1] = e1[2] = v1;
      e0[3] = unq(values[2]);
      e1[3] = unq(values[3]);
      break;
    }
    case 5: {  // Luminance + alpha base + offset
      int v0 = unq(values[0]), v1 = unq(values[1]);
      int v2 = unq(values[2]), v3 = unq(values[3]);
      bitTransferSigned(v1, v0);
      bitTransferSigned(v3, v2);
      const int hi = v0 + v1;
      e0[0] = e0[1] = e0[2] = clamp255(v0);
      e1[0] = e1[1] = e1[2] = clamp255(hi);
      e0[3] = clamp255(v2);
      e1[3] = clamp255(v2 + v3);
      break;
    }
    case 6: {  // RGB base + scale
      const int v0 = unq(values[0]), v1 = unq(values[1]), v2 = unq(values[2]);
      const int scale = unq(values[3]);
      e1[0] = v0;
      e1[1] = v1;
      e1[2] = v2;
      e0[0] = (v0 * scale) >> 8;
      e0[1] = (v1 * scale) >> 8;
      e0[2] = (v2 * scale) >> 8;
      e0[3] = e1[3] = 255;
      break;
    }
    case 8: {  // RGB direct
      int v[6];
      for (int i = 0; i < 6; ++i) v[i] = unq(values[i]);
      const int s0 = v[0] + v[2] + v[4];
      const int s1 = v[1] + v[3] + v[5];
      e0[0] = v[0];
      e0[1] = v[2];
      e0[2] = v[4];
      e1[0] = v[1];
      e1[1] = v[3];
      e1[2] = v[5];
      e0[3] = e1[3] = 255;
      if (s1 < s0) {
        std::swap_ranges(e0, e0 + 4, e1);
        blueContract(e0);
        blueContract(e1);
      }
      break;
    }
    case 9: {  // RGB base + offset
      int v[6];
      for (int i = 0; i < 6; ++i) v[i] = unq(values[i]);
      bitTransferSigned(v[1], v[0]);
      bitTransferSigned(v[3], v[2]);
      bitTransferSigned(v[5], v[4]);
      e0[0] = v[0];
      e0[1] = v[2];
      e0[2] = v[4];
      e1[0] = v[0] + v[1];
      e1[1] = v[2] + v[3];
      e1[2] = v[4] + v[5];
      e0[3] = e1[3] = 255;
      if (v[1] + v[3] + v[5] < 0) {
        std::swap_ranges(e0, e0 + 4, e1);
        blueContract(e0);
        blueContract(e1);
      }
      for (int c = 0; c < 4; ++c) {
        e0[c] = clamp255(e0[c]);
        e1[c] = clamp255(e1[c]);
      }
      break;
    }
    case 10: {  // RGB base + scale, two alphas
      const int v0 = unq(values[0]), v1 = unq(values[1]), v2 = unq(values[2]);
      const int scale = unq(values[3]);
      e1[0] = v0;
      e1[1] = v1;
      e1[2] = v2;
      e0[0] = (v0 * scale) >> 8;
      e0[1] = (v1 * scale) >> 8;
      e0[2] = (v2 * scale) >> 8;
      e0[3] = unq(values[4]);
      e1[3] = unq(values[5]);
      break;
    }
    case 12: {  // RGBA direct
      int v[8];
      for (int i = 0; i < 8; ++i) v[i] = unq(values[i]);
      const int s0 = v[0] + v[2] + v[4];
      const int s1 = v[1] + v[3] + v[5];
      e0[0] = v[0];
      e0[1] = v[2];
      e0[2] = v[4];
      e0[3] = v[6];
      e1[0] = v[1];
      e1[1] = v[3];
      e1[2] = v[5];
      e1[3] = v[7];
      if (s1 < s0) {
        std::swap_ranges(e0, e0 + 4, e1);
        blueContract(e0);
        blueContract(e1);
      }
      break;
    }
    case 13: {  // RGBA base + offset
      int v[8];
      for (int i = 0; i < 8; ++i) v[i] = unq(values[i]);
      bitTransferSigned(v[1], v[0]);
      bitTransferSigned(v[3], v[2]);
      bitTransferSigned(v[5], v[4]);
      bitTransferSigned(v[7], v[6]);
      e0[0] = v[0];
      e0[1] = v[2];
      e0[2] = v[4];
      e0[3] = v[6];
      e1[0] = v[0] + v[1];
      e1[1] = v[2] + v[3];
      e1[2] = v[4] + v[5];
      e1[3] = v[6] + v[7];
      if (v[1] + v[3] + v[5] < 0) {
        std::swap_ranges(e0, e0 + 4, e1);
        blueContract(e0);
        blueContract(e1);
      }
      for (int c = 0; c < 4; ++c) {
        e0[c] = clamp255(e0[c]);
        e1[c] = clamp255(e1[c]);
      }
      break;
    }
    default:
      // HDR modes are not implemented; caller checks before calling.
      break;
  }
}

// ---------------------------------------------------------------------------
// Full block decode.
// ---------------------------------------------------------------------------

const int kErrorColor[4] = {0, 0, 0, 255};

void interpolateTexel(const int e0[4], const int e1[4], int weight, u8 out[4]) {
  for (int c = 0; c < 4; ++c) {
    const int c0 = (e0[c] << 8) | e0[c];
    const int c1 = (e1[c] << 8) | e1[c];
    const int mixed = (c0 * (64 - weight) + c1 * weight + 32) / 64;
    const int quantized = ((mixed * 255) + 32767) / 65536;
    out[c] = static_cast<u8>(quantized);
  }
}

struct DecodeResult {
  u8 colors[kTexels][4];
  bool errorBlock = false;
  bool voidExtent = false;
  int gridW = 0, gridH = 0, weightRange = 0;
  int numPartitions = 0;
  int cem = -1;
};

void decodeBlockFull(const u8 bytes[16], DecodeResult& result) {
  const BlockBits bits = loadBlock(bytes);
  for (int t = 0; t < kTexels; ++t) {
    for (int c = 0; c < 4; ++c) result.colors[t][c] = static_cast<u8>(kErrorColor[c]);
    result.colors[t][3] = 255U;
  }
  const u64 low = bits.lo;
  // Void extent: bits[8:0] == 0x1FC, reserved bits[11:10] == 3.
  if ((low & 0x1FF) == 0x1FC) {
    if (((low >> 10) & 0x3) != 0x3) {
      result.errorBlock = true;
      return;
    }
    const u64 colorBits = getBits(bits, 64, 64);
    const int r = static_cast<int>((colorBits >> 0) & 0xFFFF);
    const int g = static_cast<int>((colorBits >> 16) & 0xFFFF);
    const int b = static_cast<int>((colorBits >> 32) & 0xFFFF);
    const int a = static_cast<int>((colorBits >> 48) & 0xFFFF);
    const u8 rgba[4] = {static_cast<u8>((r * 255) / 65535), static_cast<u8>((g * 255) / 65535),
                        static_cast<u8>((b * 255) / 65535), static_cast<u8>((a * 255) / 65535)};
    for (int t = 0; t < kTexels; ++t) {
      for (int c = 0; c < 4; ++c) result.colors[t][c] = rgba[c];
    }
    result.voidExtent = true;
    return;
  }
  const WeightConfig config = parseBlockMode(low);
  if (!config.valid) {
    result.errorBlock = true;
    return;
  }
  const int numWeights = config.gridW * config.gridH * (config.dualPlane ? 2 : 1);
  const int weightBits = iseBitCount(numWeights, config.range);
  if (numWeights > 64 || weightBits < 24 || weightBits > 96) {
    result.errorBlock = true;
    return;
  }
  result.gridW = config.gridW;
  result.gridH = config.gridH;
  result.weightRange = config.range;
  const int numPartitions = 1 + static_cast<int>((low >> 11) & 0x3);
  result.numPartitions = numPartitions;

  // CEM(s).
  int cems[4] = {0, 0, 0, 0};
  int extraCemBits = 0;
  bool sharedCem = true;
  if (numPartitions == 1) {
    cems[0] = static_cast<int>((low >> 13) & 0xF);
    result.cem = cems[0];
    if (isHdrMode(cems[0])) {
      result.errorBlock = true;
      return;
    }
  } else {
    const int shared = static_cast<int>((low >> 23) & 0x3);
    if (shared == 0) {
      const int cem = static_cast<int>((low >> 25) & 0xF);
      for (int i = 0; i < numPartitions; ++i) cems[i] = cem;
      result.cem = cem;
    } else {
      sharedCem = false;
      extraCemBits = (std::array<int, 4>{0, 2, 5, 8})[static_cast<size_t>(numPartitions - 1)];
      const int baseClass = (shared - 1) * 4;
      u64 cem = (low >> 23) & 0x3F;
      cem >>= 2;
      // Extra CEM bits live just before the weight data at the end.
      const int extraStart = kBlockBits - extraCemBits - weightBits;
      const u64 extra = getBits(bits, extraStart, extraCemBits);
      cem |= extra << 4;
      int selectors[4] = {0, 0, 0, 0};
      for (int i = 0; i < numPartitions; ++i) {
        selectors[i] = static_cast<int>(cem & 0x1);
        cem >>= 1;
      }
      for (int i = 0; i < numPartitions; ++i) {
        const int m = static_cast<int>(cem & 0x3);
        cem >>= 2;
        cems[i] = baseClass + 4 * selectors[i] + m;
        if (isHdrMode(cems[i])) {
          result.errorBlock = true;
          return;
        }
      }
    }
    (void)sharedCem;
  }

  // Endpoint ISE values.
  int numColorValues = 0;
  for (int i = 0; i < numPartitions; ++i) numColorValues += numColorValuesForMode(cems[i]);
  if (numColorValues > 18) {
    result.errorBlock = true;
    return;
  }
  const int colorStart = numPartitions == 1 ? 17 : 29;
  const int dualPlaneStart = kBlockBits - weightBits - extraCemBits - (config.dualPlane ? 2 : 0);
  const int colorBitsAvailable = dualPlaneStart - colorStart;
  const int requiredColorBits = (13 * numColorValues + 4) / 5;
  if (colorBitsAvailable < requiredColorBits || colorBitsAvailable > 128) {
    result.errorBlock = true;
    return;
  }
  if (numPartitions == 4 && config.dualPlane) {
    result.errorBlock = true;
    return;
  }
  // Implicit endpoint range: the largest whose ISE bit count fits.
  int endpointRange = -1;
  for (int range = 255; range > 1; --range) {
    if (iseLayout(range).bits < 0) continue;
    if (iseBitCount(numColorValues, range) <= colorBitsAvailable) {
      endpointRange = range;
      break;
    }
  }
  if (endpointRange < 0) {
    result.errorBlock = true;
    return;
  }
  int values[18] = {0};
  {
    BitReader reader{bits, colorStart};
    decodeIse(reader, numColorValues, endpointRange, values);
  }

  // Weights (stored bit-reversed at the end of the block).
  const BlockBits reversed{reverseBits64(bits.hi), reverseBits64(bits.lo)};
  int weightQuant[64] = {0};
  {
    BitReader reader{reversed, 0};
    decodeIse(reader, numWeights, config.range, weightQuant);
  }
  int dualChannel = -1;
  if (config.dualPlane) {
    dualChannel = static_cast<int>(getBits(bits, kBlockBits - weightBits - extraCemBits - 2, 2));
  }
  const RangeTable& wTable = weightTable(config.range);
  int grids[2][64] = {{0}};
  for (int i = 0; i < config.gridW * config.gridH; ++i) {
    grids[0][i] = wTable.levels[static_cast<size_t>(weightQuant[i * (config.dualPlane ? 2 : 1)])];
    if (config.dualPlane)
      grids[1][i] = wTable.levels[static_cast<size_t>(weightQuant[i * 2 + 1])];
  }
  int weights0[16], weights1[16];
  infillWeights(grids[0], config.gridW, config.gridH, weights0);
  if (config.dualPlane) infillWeights(grids[1], config.gridW, config.gridH, weights1);

  // Endpoints per partition.
  int ep[4][2][4] = {{{0}}};
  {
    int cursor = 0;
    for (int p = 0; p < numPartitions; ++p) {
      const int count = numColorValuesForMode(cems[p]);
      decodeEndpoints(cems[p], values + cursor, endpointRange, ep[p][0], ep[p][1]);
      cursor += count;
    }
  }

  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const int t = y * 4 + x;
      const int part = selectPartition(numPartitions == 1 ? 0 : static_cast<int>((low >> 13) & 0x3FF),
                                       x, y, numPartitions, 16);
      const int* e0 = ep[part][0];
      const int* e1 = ep[part][1];
      u8 out[4];
      if (config.dualPlane && dualChannel >= 0) {
        // Two weight streams per texel: primary for all channels except the
        // dual one (C.2.19).
        for (int c = 0; c < 4; ++c) {
          const int weight = (c == dualChannel) ? weights1[t] : weights0[t];
          u8 channel[4];
          interpolateTexel(e0, e1, weight, channel);
          out[c] = channel[c];
        }
      } else {
        interpolateTexel(e0, e1, weights0[t], out);
      }
      for (int c = 0; c < 4; ++c) result.colors[t][c] = out[c];
    }
  }
}

// ---------------------------------------------------------------------------
// Block encode helpers (single partition, direct RGB/RGBA, no dual plane).
// ---------------------------------------------------------------------------

struct Texels {
  int v[kTexels][4];
};

struct Candidate {
  u8 bytes[kBlockBytes] = {0};
  long long sse = std::numeric_limits<long long>::max();
};

void offerCandidate(const Texels& texels, int channelCount, const u8 bytes[16], Candidate& best) {
  u8 decoded[64];
  decodeAstcBlock(bytes, decoded);
  long long sse = 0;
  for (int t = 0; t < kTexels; ++t) {
    for (int c = 0; c < channelCount; ++c) {
      const long long d = static_cast<int>(decoded[t * 4 + c]) - texels.v[t][c];
      sse += d * d;
    }
  }
  if (sse < best.sse) {
    best.sse = sse;
    for (int i = 0; i < kBlockBytes; ++i) best.bytes[i] = bytes[i];
  }
}

bool packVoidExtent(const int rgba[4], u8 out[16]) {
  BitWriter writer;
  writer.put(0xDFC, 12);
  for (int i = 0; i < 4; ++i) writer.put(0x1FFF, 13);  // coords all ones
  for (int c = 0; c < 4; ++c) writer.put(static_cast<u64>(rgba[c]) * 257U, 16);
  storeBlock(writer.bits, out);
  return true;
}

int endpointRangeFor(int numColorValues, int weightBits) {
  const int available = kBlockBits - weightBits - 17;  // single partition
  for (int range = 255; range > 1; --range) {
    if (iseLayout(range).bits < 0) continue;
    if (iseBitCount(numColorValues, range) <= available) return range;
  }
  return -1;
}

bool packDirectBlock(int cem, const int quantEndpoints[8], int numColorValues,
                     const int* weightsQuant, int gridW, int gridH, int weightRange,
                     u8 out[16]) {
  u64 modeBits = 0;
  if (!packBlockMode(gridW, gridH, weightRange, false, modeBits)) return false;
  const int weightBits = iseBitCount(gridW * gridH, weightRange);
  const int endpointRange = endpointRangeFor(numColorValues, weightBits);
  if (endpointRange < 0) return false;
  BitWriter writer;
  writer.put(modeBits, 11);
  writer.put(0, 2);  // one partition
  writer.put(static_cast<u64>(cem), 4);
  encodeIse(writer, quantEndpoints, numColorValues, endpointRange);
  // Zero-fill up to the extra-config position (none here), then reversed
  // weights at the end.
  while (writer.pos < kBlockBits - weightBits) writer.put(0, 1);
  BlockBits block = writer.bits;
  // Weight stream: encoded LSB-first into its own buffer; stream bit j goes
  // to block bit (127 - j) — i.e. the top of the block holds the reversed
  // stream, so decoding reads ReverseBits(block) LSB-first.
  BitWriter weightWriter;
  encodeIse(weightWriter, weightsQuant, gridW * gridH, weightRange);
  const BlockBits wbits = weightWriter.bits;
  for (int j = 0; j < weightBits; ++j) {
    const u64 value = j < 64 ? (wbits.lo >> j) & 1ULL : (wbits.hi >> (j - 64)) & 1ULL;
    if (value != 0ULL) {
      const int dst = 127 - j;
      if (dst < 64) {
        block.lo |= 1ULL << dst;
      } else {
        block.hi |= 1ULL << (dst - 64);
      }
    }
  }
  storeBlock(block, out);
  return true;
}

// ---------------------------------------------------------------------------
// Ramp fitting for the encoder (PCA + least squares + iterative refine),
// weighted by the quantized weight levels of a chosen range.
// ---------------------------------------------------------------------------

struct RampFit {
  int epq[2][4] = {{0}};  // quantized endpoint fields (channel-mapped)
  int weightQuant[16] = {0};
  long long sse = std::numeric_limits<long long>::max();
};

void lsEndpoints(const int* values, const int* weights, int count, double& e0, double& e1) {
  double saa = 0, sab = 0, sbb = 0, sa = 0, sb = 0;
  for (int i = 0; i < count; ++i) {
    const double w = weights[i];
    const double a = 64.0 - w, b = w;
    const double v = 64.0 * values[i];
    saa += a * a;
    sab += a * b;
    sbb += b * b;
    sa += a * v;
    sb += b * v;
  }
  const double det = saa * sbb - sab * sab;
  if (std::abs(det) < 1e-8) {
    double mean = 0;
    for (int i = 0; i < count; ++i) mean += values[i];
    e0 = e1 = count > 0 ? mean / count : 0.0;
    return;
  }
  e0 = (sa * sbb - sb * sab) / det;
  e1 = (saa * sb - sab * sa) / det;
}

// Per-texel optimal weight values (unquantized 0..64 levels of the range)
// from a PCA projection of the texels onto their principal axis.
void initialWeightValues(const Texels& texels, int channelCount, const int channelMap[],
                         const std::vector<int>& levels, int* weightValues) {
  double mean[4] = {0, 0, 0, 0};
  for (int t = 0; t < kTexels; ++t)
    for (int c = 0; c < channelCount; ++c) mean[c] += texels.v[t][channelMap[c]];
  for (int c = 0; c < channelCount; ++c) mean[c] /= kTexels;
  double cov[4][4] = {{0}};
  for (int t = 0; t < kTexels; ++t) {
    double d[4] = {0, 0, 0, 0};
    for (int c = 0; c < channelCount; ++c) d[c] = texels.v[t][channelMap[c]] - mean[c];
    for (int a = 0; a < channelCount; ++a)
      for (int b = 0; b < channelCount; ++b) cov[a][b] += d[a] * d[b];
  }
  double axis[4] = {0.5, 0.5, 0.5, 0.5};
  for (int iteration = 0; iteration < 12; ++iteration) {
    double next[4] = {0, 0, 0, 0};
    for (int a = 0; a < channelCount; ++a)
      for (int b = 0; b < channelCount; ++b) next[a] += cov[a][b] * axis[b];
    double norm = 0;
    for (int c = 0; c < channelCount; ++c) norm += next[c] * next[c];
    norm = std::sqrt(norm);
    if (norm < 1e-12) break;
    for (int c = 0; c < channelCount; ++c) axis[c] = next[c] / norm;
  }
  double lo = 1e30, hi = -1e30;
  double positions[kTexels];
  for (int t = 0; t < kTexels; ++t) {
    double p = 0;
    for (int c = 0; c < channelCount; ++c) p += (texels.v[t][channelMap[c]] - mean[c]) * axis[c];
    positions[t] = p;
    lo = std::min(lo, p);
    hi = std::max(hi, p);
  }
  for (int t = 0; t < kTexels; ++t) {
    if (hi - lo < 1e-9) {
      weightValues[t] = 0;
    } else {
      const double scaled = (positions[t] - lo) / (hi - lo) * 64.0;
      const int target = std::min(64, std::max(0, static_cast<int>(std::lround(scaled))));
      int best = 0, bestError = std::numeric_limits<int>::max();
      for (size_t i = 0; i < levels.size(); ++i) {
        const int delta = levels[i] - target;
        const int error = delta * delta;
        if (error < bestError) {
          bestError = error;
          best = levels[i];
        }
      }
      weightValues[t] = best;
    }
  }
}

// Aggregates the per-texel weight values (0..64) into grid cells (mean per
// cell, clamped to the range's levels).
void aggregateWeights(const int* texelValues, int gridW, int gridH, int* gridValues) {
  for (int gy = 0; gy < gridH; ++gy) {
    for (int gx = 0; gx < gridW; ++gx) {
      const int x0 = (gx * 4) / gridW;
      const int x1 = std::max(x0 + 1, ((gx + 1) * 4 + gridW - 1) / gridW);
      const int y0 = (gy * 4) / gridH;
      const int y1 = std::max(y0 + 1, ((gy + 1) * 4 + gridH - 1) / gridH);
      int sum = 0, count = 0;
      for (int y = y0; y < std::min(4, y1); ++y) {
        for (int x = x0; x < std::min(4, x1); ++x) {
          sum += texelValues[y * 4 + x];
          ++count;
        }
      }
      gridValues[gy * gridW + gx] = count > 0 ? (sum + count / 2) / count : 0;
    }
  }
}

// Fits one ramp over a weight grid. Weights live in the unquantized 0..64
// domain during fitting (matching C.2.18 infill); the returned RampFit holds
// quantized endpoint fields and quantized weight indices ready for packing.
RampFit fitRampGrid(const Texels& texels, int channelCount, const int channelMap[],
                    int gridW, int gridH, int weightRange, int iterations) {
  RampFit best;
  const RangeTable& wTable = weightTable(weightRange);
  const int numColorValues = channelCount == 4 ? 8 : 6;
  const RangeTable& eTable =
      endpointTable(endpointRangeFor(numColorValues, iseBitCount(gridW * gridH, weightRange)));
  int texelValues[16];
  initialWeightValues(texels, channelCount, channelMap, wTable.levels, texelValues);
  int gridValues[16] = {0};
  aggregateWeights(texelValues, gridW, gridH, gridValues);
  int weights[16] = {0};
  for (int iteration = 0; iteration < iterations; ++iteration) {
    infillWeights(gridValues, gridW, gridH, weights);
    double target[2][4] = {{0}};
    for (int c = 0; c < channelCount; ++c) {
      int values[16];
      for (int t = 0; t < kTexels; ++t) values[t] = texels.v[t][channelMap[c]];
      double e0, e1;
      lsEndpoints(values, weights, kTexels, e0, e1);
      target[0][channelMap[c]] = e0;
      target[1][channelMap[c]] = e1;
    }
    RampFit candidate;
    for (int c = 0; c < channelCount; ++c) {
      const int t0 = clamp255(static_cast<int>(std::lround(target[0][channelMap[c]])));
      const int t1 = clamp255(static_cast<int>(std::lround(target[1][channelMap[c]])));
      candidate.epq[0][channelMap[c]] = quantizeToTable(eTable, t0, 0);
      candidate.epq[1][channelMap[c]] = quantizeToTable(eTable, t1, 0);
    }
#ifdef KIMIA_ASTC_DEBUG
    fprintf(stderr, "[fit] iter=%d grid=%dx%d wrange=%d erange=%d w0=", iteration, gridW,
            gridH, weightRange, static_cast<int>(eTable.levels.size()) - 1);
    for (int i = 0; i < gridW * gridH; ++i) fprintf(stderr, "%d ", gridValues[i]);
    fprintf(stderr, " targets=%.1f/%.1f,%.1f/%.1f,%.1f/%.1f q=", target[0][0], target[1][0],
            target[0][1], target[1][1], target[0][2], target[1][2]);
    for (int c = 0; c < channelCount; ++c)
      fprintf(stderr, "%d/%d ", candidate.epq[0][channelMap[c]], candidate.epq[1][channelMap[c]]);
    fprintf(stderr, "\n");
#endif
    // Per-texel best weight value (0..64) for the current endpoints.
    for (int t = 0; t < kTexels; ++t) {
      int bestValue = 0;
      long long bestError = std::numeric_limits<long long>::max();
      for (size_t level = 0; level < wTable.levels.size(); ++level) {
        const int w = wTable.levels[level];
        long long error = 0;
        for (int c = 0; c < channelCount; ++c) {
          const int u0 = eTable.levels[static_cast<size_t>(candidate.epq[0][channelMap[c]])];
          const int u1 = eTable.levels[static_cast<size_t>(candidate.epq[1][channelMap[c]])];
          const int c0 = (u0 << 8) | u0;
          const int c1 = (u1 << 8) | u1;
          const int mixed = (c0 * (64 - w) + c1 * w + 32) / 64;
          const int pixel = ((mixed * 255) + 32767) / 65536;
          const int d = pixel - texels.v[t][channelMap[c]];
          error += static_cast<long long>(d) * d;
        }
        if (error < bestError) {
          bestError = error;
          bestValue = w;
        }
      }
      texelValues[t] = bestValue;
    }
    aggregateWeights(texelValues, gridW, gridH, gridValues);
    // Quantize the grid values and score the exact block decode.
    for (int i = 0; i < gridW * gridH; ++i)
      candidate.weightQuant[i] = quantizeToTable(wTable, gridValues[i], 0);
    int quantizedValues[16];
    for (int i = 0; i < gridW * gridH; ++i)
      quantizedValues[i] = wTable.levels[static_cast<size_t>(candidate.weightQuant[i])];
    infillWeights(quantizedValues, gridW, gridH, weights);
    long long total = 0;
    for (int t = 0; t < kTexels; ++t) {
      for (int c = 0; c < channelCount; ++c) {
        const int u0 = eTable.levels[static_cast<size_t>(candidate.epq[0][channelMap[c]])];
        const int u1 = eTable.levels[static_cast<size_t>(candidate.epq[1][channelMap[c]])];
        const int c0 = (u0 << 8) | u0;
        const int c1 = (u1 << 8) | u1;
        const int mixed = (c0 * (64 - weights[t]) + c1 * weights[t] + 32) / 64;
        const int pixel = ((mixed * 255) + 32767) / 65536;
        const int d = pixel - texels.v[t][channelMap[c]];
        total += static_cast<long long>(d) * d;
      }
    }
    if (total < best.sse) {
      best = candidate;
      best.sse = total;
    }
    if (best.sse == 0) break;
  }
  return best;
}

void fitDirect(const Texels& texels, int channelCount, bool rgba, Candidate& best) {
  const int channelMap[4] = {0, 1, 2, 3};
  const int numColorValues = rgba ? 8 : 6;
  const int cem = rgba ? 12 : 8;
  const int grids[3][2] = {{4, 4}, {4, 2}, {2, 4}};
  const int ranges[2] = {31, 15};
  for (const auto& grid : grids) {
    for (int weightRange : ranges) {
      const int weightBits = iseBitCount(grid[0] * grid[1], weightRange);
      if (weightBits < 24 || weightBits > 96) continue;
      const RampFit fit = fitRampGrid(texels, rgba ? 4 : 3, channelMap, grid[0], grid[1],
                                      weightRange, 3);
      if (fit.sse == std::numeric_limits<long long>::max()) continue;
      // Avoid the blue-contraction branch by ordering endpoints so the
      // decoded sums satisfy s0 <= s1; remap weights when swapping.
      int values[8];
      for (int c = 0; c < (rgba ? 4 : 3); ++c) {
        values[c * 2] = fit.epq[0][c];
        values[c * 2 + 1] = fit.epq[1][c];
      }
      if (!rgba) {
        values[6] = 0;
        values[7] = 0;
      }
      const RangeTable& eTable = endpointTable(endpointRangeFor(numColorValues, weightBits));
      auto sum = [&eTable](int base) {
        int s = 0;
        for (int c = 0; c < 3; ++c) s += eTable.levels[static_cast<size_t>(base + c * 2)];
        return s;
      };
      int s0 = sum(0), s1 = sum(1);
      int weightQuant[16];
      for (int i = 0; i < grid[0] * grid[1]; ++i) weightQuant[i] = fit.weightQuant[i];
      if (s1 < s0) {
        for (int c = 0; c < (rgba ? 4 : 3); ++c) std::swap(values[c * 2], values[c * 2 + 1]);
        const RangeTable& wTable = weightTable(weightRange);
        for (int i = 0; i < grid[0] * grid[1]; ++i) {
          const int inverted = 64 - wTable.levels[static_cast<size_t>(weightQuant[i])];
          weightQuant[i] = quantizeToTable(wTable, inverted, weightRange);
        }
      }
      u8 bytes[kBlockBytes];
      if (packDirectBlock(cem, values, numColorValues, weightQuant, grid[0], grid[1], weightRange,
                          bytes)) {
        offerCandidate(texels, channelCount, bytes, best);
      }
      if (best.sse == 0) return;
    }
  }
}

void encodeBlock(const Texels& texels, int channelCount, bool rgba, u8 out16[16]) {
  Candidate best;
  // Constant blocks are exact through void extent.
  bool constant = true;
  for (int t = 1; t < kTexels; ++t) {
    for (int c = 0; c < channelCount; ++c) {
      if (texels.v[t][c] != texels.v[0][c]) constant = false;
    }
  }
  if (constant) {
    int rgba4[4] = {texels.v[0][0], texels.v[0][1], texels.v[0][2],
                    channelCount == 4 ? texels.v[0][3] : 255};
    u8 bytes[kBlockBytes];
    packVoidExtent(rgba4, bytes);
    offerCandidate(texels, channelCount, bytes, best);
    if (best.sse == 0) {
      for (int i = 0; i < kBlockBytes; ++i) out16[i] = best.bytes[i];
      return;
    }
  }
  fitDirect(texels, channelCount, rgba, best);
  for (int i = 0; i < kBlockBytes; ++i) out16[i] = best.bytes[i];
}

// ---------------------------------------------------------------------------
// Image-level plumbing (mirrors the ETC2/BC7 encoders: validation,
// transactional outputs, mip chains with a per-level quality gate).
// ---------------------------------------------------------------------------

AstcStatus validateOptions(const AstcOptions& options) {
  if (!std::isfinite(options.maxMeanSquaredError) || options.maxMeanSquaredError < 0.0)
    return AstcStatus::InvalidInput;
  return AstcStatus::Success;
}

AstcStatus validateImage(const Image& image, bool rgba, usize& pixels, usize& channels) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192)
    return AstcStatus::InvalidInput;
  channels = static_cast<usize>(image.channels);
  if (rgba) {
    if (image.channels != 4) return AstcStatus::InvalidInput;
  } else if (image.channels != 3 && image.channels != 4) {
    return AstcStatus::InvalidInput;
  }
  pixels = static_cast<usize>(image.width) * static_cast<usize>(image.height);
  if (image.pixels.size() != pixels * channels) return AstcStatus::InvalidInput;
  if (!rgba) {
    for (usize i = 0; i < pixels; ++i) {
      if (image.channels == 4 && image.pixels[i * channels + 3U] != 255U)
        return AstcStatus::NotOpaque;
    }
  }
  return AstcStatus::Success;
}

usize levelBytes(i32 width, i32 height) {
  return (((static_cast<usize>(width) + 3U) / 4U) * ((static_cast<usize>(height) + 3U) / 4U)) *
         16U;
}

Image boxDownsample(const Image& source) {
  const usize width = static_cast<usize>(source.width);
  const usize height = static_cast<usize>(source.height);
  const usize channels = static_cast<usize>(source.channels);
  const usize targetWidth = std::max<usize>(1, width / 2U);
  const usize targetHeight = std::max<usize>(1, height / 2U);
  Image next;
  next.width = static_cast<i32>(targetWidth);
  next.height = static_cast<i32>(targetHeight);
  next.channels = source.channels;
  next.pixels.assign(targetWidth * targetHeight * channels, 0U);
  for (usize y = 0; y < targetHeight; ++y) {
    for (usize x = 0; x < targetWidth; ++x) {
      for (usize c = 0; c < channels; ++c) {
        u32 sum = 0U;
        usize count = 0U;
        for (usize dy = 0; dy < 2U; ++dy) {
          for (usize dx = 0; dx < 2U; ++dx) {
            const usize sx = std::min(width - 1U, x * 2U + dx);
            const usize sy = std::min(height - 1U, y * 2U + dy);
            sum += source.pixels[(sy * width + sx) * channels + c];
            ++count;
          }
        }
        next.pixels[(y * targetWidth + x) * channels + c] =
            static_cast<u8>((sum + count / 2U) / count);
      }
    }
  }
  return next;
}

AstcStatus encodeLevel(const Image& image, int channelCount, AstcImage& out, AstcQuality& stats) {
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  const usize channels = static_cast<usize>(image.channels);
  const usize blocksX = (width + 3U) / 4U, blocksY = (height + 3U) / 4U;
  AstcImage result;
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
      encodeBlock(texels, channelCount, channelCount == 4, &result.blocks[(by * blocksX + bx) * 16U]);
    }
  }
  u64 squaredError = 0U;
  int maxError = 0;
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      u8 decoded[64];
      decodeAstcBlock(&result.blocks[(by * blocksX + bx) * 16U], decoded);
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const usize px = bx * 4U + static_cast<usize>(x);
          const usize py = by * 4U + static_cast<usize>(y);
          if (px >= width || py >= height) continue;
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          for (int c = 0; c < channelCount; ++c) {
            const int delta = static_cast<int>(decoded[(y * 4 + x) * 4 + c]) -
                              static_cast<int>(pixel[c]);
            squaredError += static_cast<u64>(delta * delta);
            if (std::abs(delta) > maxError) maxError = std::abs(delta);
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
  return AstcStatus::Success;
}

AstcStatus encode(const Image& image, const AstcOptions& options, bool rgba, AstcImage& out,
                  AstcQuality& quality) {
  if (validateOptions(options) != AstcStatus::Success) return AstcStatus::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const AstcStatus valid = validateImage(image, rgba, pixels, channels);
  if (valid != AstcStatus::Success) return valid;
  const usize blocksX = (static_cast<usize>(image.width) + 3U) / 4U;
  const usize blocksY = (static_cast<usize>(image.height) + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 16U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return AstcStatus::BudgetExceeded;
  }
  AstcImage result;
  AstcQuality measured{};
  const AstcStatus encoded = encodeLevel(image, rgba ? 4 : 3, result, measured);
  if (encoded != AstcStatus::Success) return encoded;
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError ||
      measured.maximumChannelError > options.maxChannelError) {
    return AstcStatus::QualityRejected;
  }
  out = std::move(result);
  return AstcStatus::Success;
}

AstcStatus encodeChain(const Image& image, const AstcOptions& options, bool rgba,
                       std::vector<AstcImage>& out, AstcQuality& quality) {
  if (validateOptions(options) != AstcStatus::Success) return AstcStatus::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const AstcStatus valid = validateImage(image, rgba, pixels, channels);
  if (valid != AstcStatus::Success) return valid;
  usize totalBytes = 0U;
  i32 width = image.width, height = image.height;
  const int levels = static_cast<int>(std::log2(std::max(width, height))) + 1;
  for (int i = 0; i < levels; ++i) {
    totalBytes += levelBytes(width, height);
    width = std::max(1, width / 2);
    height = std::max(1, height / 2);
  }
  if (totalBytes > options.maxOutputBytes) return AstcStatus::BudgetExceeded;
  std::vector<AstcImage> result;
  AstcQuality firstFailed{};
  AstcQuality baseMeasured{};
  bool failed = false;
  Image level = image;
  for (int i = 0; i < levels; ++i) {
    AstcImage encoded;
    AstcQuality measured{};
    const AstcStatus status = encodeLevel(level, rgba ? 4 : 3, encoded, measured);
    if (status != AstcStatus::Success) return status;
    if (measured.meanSquaredError > options.maxMeanSquaredError ||
        measured.maximumChannelError > options.maxChannelError) {
      if (!failed) {
        failed = true;
        firstFailed = measured;
      }
      break;
    }
    if (i == 0) baseMeasured = measured;
    result.push_back(std::move(encoded));
    if (i + 1 < levels) level = boxDownsample(level);
  }
  if (failed) {
    quality = firstFailed;
    return AstcStatus::QualityRejected;
  }
  quality = baseMeasured;
  out = std::move(result);
  return AstcStatus::Success;
}

}  // namespace

void decodeAstcBlock(const u8 block[16], u8 outRgba[64]) {
  DecodeResult result;
  decodeBlockFull(block, result);
  for (int t = 0; t < kTexels; ++t) {
    for (int c = 0; c < 4; ++c) outRgba[t * 4 + c] = result.colors[t][c];
  }
}

AstcStatus encodeAstcRgb(const Image& source, const AstcOptions& options, AstcImage& out,
                         AstcQuality& quality) {
  return encode(source, options, false, out, quality);
}

AstcStatus encodeAstcRgba(const Image& source, const AstcOptions& options, AstcImage& out,
                          AstcQuality& quality) {
  return encode(source, options, true, out, quality);
}

AstcStatus encodeAstcRgbMipChain(const Image& source, const AstcOptions& options,
                                 std::vector<AstcImage>& levels, AstcQuality& quality) {
  return encodeChain(source, options, false, levels, quality);
}

AstcStatus encodeAstcRgbaMipChain(const Image& source, const AstcOptions& options,
                                  std::vector<AstcImage>& levels, AstcQuality& quality) {
  return encodeChain(source, options, true, levels, quality);
}

}  // namespace kimia
