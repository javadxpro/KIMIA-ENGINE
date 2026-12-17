#include <kimia/Etc2.h>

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
using Color = std::array<int, 3>;

// Khronos OES_compressed_ETC1_RGB8_texture, Table 3.17.2 as (a, b) pairs:
// modifier table k gives offsets {+a, +b, -a, -b} for pixel indices
// (msb,lsb) = (0,0), (0,1), (1,0), (1,1) per Table 3.17.3.
constexpr int kTables[8][2] = {{2, 8},    {5, 17},   {9, 29},   {13, 42},
                               {18, 60},  {24, 80},  {33, 106}, {47, 183}};

int tableModifier(int table, int index) {
  const int a = kTables[table][0], b = kTables[table][1];
  if (index == 0) return a;
  if (index == 1) return b;
  if (index == 2) return -a;
  return -b;
}

int extend4(int v) { return v * 17; }
int extend5(int v) { return (v << 3) | (v >> 2); }

int quantize4(int c) { return std::min(15, std::max(0, (c + 8) / 17)); }
int quantize5(int c) { return std::min(31, std::max(0, (c * 31 + 127) / 255)); }

int extendN(int v, int bits) { return bits == 4 ? extend4(v) : extend5(v); }
int quantizeN(int c, int bits) { return bits == 4 ? quantize4(c) : quantize5(c); }

int clampChannel(int v) { return std::min(255, std::max(0, v)); }

Etc2Status validateOptions(const Etc2Options& options) {
  if (!std::isfinite(options.maxMeanSquaredError) || options.maxMeanSquaredError < 0.0)
    return Etc2Status::InvalidInput;
  return Etc2Status::Success;
}

Etc2Status validateImage(const Image& image, usize& pixels, usize& channels) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192 ||
      (image.channels != 3 && image.channels != 4))
    return Etc2Status::InvalidInput;
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  channels = static_cast<usize>(image.channels);
  pixels = width * height;  // bounded by 8192 x 8192
  if (image.pixels.size() != pixels * channels) return Etc2Status::InvalidInput;
  if (channels == 4U) {
    for (usize i = 0; i < pixels; ++i) {
      if (image.pixels[i * 4U + 3U] != 255U) return Etc2Status::NotOpaque;
    }
  }
  return Etc2Status::Success;
}

usize levelBytes(i32 width, i32 height) {
  return ((static_cast<usize>(width) + 3U) / 4U) * ((static_cast<usize>(height) + 3U) / 4U) * 8U;
}

Image boxDownsample(const Image& level) {
  Image next;
  next.width = std::max(1, level.width / 2);
  next.height = std::max(1, level.height / 2);
  next.channels = level.channels;
  const usize channels = static_cast<usize>(level.channels);
  const usize sourceWidth = static_cast<usize>(level.width), sourceHeight = static_cast<usize>(level.height);
  const usize targetWidth = static_cast<usize>(next.width), targetHeight = static_cast<usize>(next.height);
  next.pixels.resize(targetWidth * targetHeight * channels);
  // Exact-range box: output (x, y) averages source [x0, x1) x [y0, y1) with
  // x0 = x*sw/dw ... x1 = (x+1)*sw/dw, so no source texel is ever dropped.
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
        next.pixels[(y * targetWidth + x) * channels + c] = static_cast<u8>((sum + count / 2U) / count);
      }
    }
  }
  return next;
}

// One subblock's best encoding: base codewords, table and per-texel indices.
struct Fit {
  bool valid = false;
  long long sse = std::numeric_limits<long long>::max();
  int v[3] = {0, 0, 0};     // codewords in the 4- or 5-bit domain
  int base[3] = {0, 0, 0};  // extended 8-bit base color
  int table = 0;
  int indices[8] = {0, 0, 0, 0, 0, 0, 0, 0};
};

// Best (table, indices) for one fixed base; SSE over all 8 texels.
long long searchTable(const Color* texels, const int base[3], int& bestTable, int* bestIndices) {
  long long bestSse = std::numeric_limits<long long>::max();
  for (int table = 0; table < 8; ++table) {
    long long sse = 0;
    for (int i = 0; i < 8; ++i) {
      const int d0 = texels[i][0] - base[0], d1 = texels[i][1] - base[1], d2 = texels[i][2] - base[2];
      const int sum = d0 + d1 + d2;
      int bestIndex = 0;
      long long bestCost = std::numeric_limits<long long>::max();
      for (int k = 0; k < 4; ++k) {
        const int m = tableModifier(table, k);
        const long long cost = 3LL * m * m - 2LL * m * sum;  // argmin of sum (d_c - m)^2
        if (cost < bestCost) {
          bestCost = cost;
          bestIndex = k;
        }
      }
      const int m = tableModifier(table, bestIndex);
      sse += static_cast<long long>(d0) * d0 + static_cast<long long>(d1) * d1 +
             static_cast<long long>(d2) * d2 - 2LL * m * sum + 3LL * m * m;
    }
    if (sse < bestSse) {
      bestSse = sse;
      bestTable = table;
      for (int i = 0; i < 8; ++i) {
        const int d0 = texels[i][0] - base[0], d1 = texels[i][1] - base[1], d2 = texels[i][2] - base[2];
        const int sum = d0 + d1 + d2;
        int bestIndex = 0;
        long long bestCost = std::numeric_limits<long long>::max();
        for (int k = 0; k < 4; ++k) {
          const int m = tableModifier(table, k);
          const long long cost = 3LL * m * m - 2LL * m * sum;
          if (cost < bestCost) {
            bestCost = cost;
            bestIndex = k;
          }
        }
        bestIndices[i] = bestIndex;
      }
    }
  }
  return bestSse;
}

Fit fitFixedBase(const Color* texels, int bits, const int v[3]) {
  Fit fit;
  fit.valid = true;
  fit.v[0] = v[0];
  fit.v[1] = v[1];
  fit.v[2] = v[2];
  for (int c = 0; c < 3; ++c) fit.base[c] = extendN(v[c], bits);
  fit.sse = searchTable(texels, fit.base, fit.table, fit.indices);
  return fit;
}

// Local search: start at the quantized average, then one to three Lloyd-style
// refinements of the base for the currently best indices; best over all
// evaluated (base, table) pairs wins.
Fit fitSubblock(const Color* texels, int bits) {
  int avg[3] = {0, 0, 0};
  for (int i = 0; i < 8; ++i) {
    for (int c = 0; c < 3; ++c) avg[c] += texels[i][static_cast<usize>(c)];
  }
  int v[3];
  for (int c = 0; c < 3; ++c) v[c] = quantizeN((avg[c] + 4) / 8, bits);
  Fit best;
  for (int iteration = 0; iteration < 4; ++iteration) {
    Fit current = fitFixedBase(texels, bits, v);
    if (current.sse < best.sse) best = current;
    // Refine base toward mean(texel - modifier) for the best indices.
    int refined[3];
    for (int c = 0; c < 3; ++c) {
      int sum = 0;
      for (int i = 0; i < 8; ++i) {
        sum += texels[i][static_cast<usize>(c)] - tableModifier(current.table, current.indices[i]);
      }
      refined[c] = quantizeN((sum + 4) / 8, bits);
    }
    if (refined[0] == v[0] && refined[1] == v[1] && refined[2] == v[2]) break;
    v[0] = refined[0];
    v[1] = refined[1];
    v[2] = refined[2];
  }
  return best;
}

// Letter order of the spec (Figure 3.9.1): t = x * 4 + y.
void gatherSubblocks(const Color texels[16], int flip, Color s1[8], Color s2[8]) {
  int i1 = 0, i2 = 0;
  for (int t = 0; t < 16; ++t) {
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    if (first) s1[i1++] = texels[t];
    else s2[i2++] = texels[t];
  }
}

void packBlock(bool diff, int flip, const Fit& f1, const Fit& f2, u8* out8) {
  std::uint64_t word = 0;
  if (diff) {
    for (int c = 0; c < 3; ++c) {
      const int shift = 59 - c * 8;
      word |= static_cast<std::uint64_t>(f1.v[c] & 31) << shift;
      word |= static_cast<std::uint64_t>((f2.v[c] - f1.v[c]) & 7) << (shift - 3);
    }
  } else {
    for (int c = 0; c < 3; ++c) {
      const int shift = 60 - c * 8;
      word |= static_cast<std::uint64_t>(f1.v[c] & 15) << shift;
      word |= static_cast<std::uint64_t>(f2.v[c] & 15) << (shift - 4);
    }
  }
  word |= static_cast<std::uint64_t>(f1.table & 7) << 37;
  word |= static_cast<std::uint64_t>(f2.table & 7) << 34;
  word |= static_cast<std::uint64_t>(diff ? 1 : 0) << 33;
  word |= static_cast<std::uint64_t>(flip & 1) << 32;
  int perLetter[16];
  int i1 = 0, i2 = 0;
  for (int t = 0; t < 16; ++t) {
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    perLetter[t] = first ? f1.indices[i1++] : f2.indices[i2++];
  }
  for (int t = 0; t < 16; ++t) {
    const int k = perLetter[t];
    word |= static_cast<std::uint64_t>((k >> 1) & 1) << (16 + t);  // MSB plane
    word |= static_cast<std::uint64_t>(k & 1) << t;                // LSB plane
  }
  for (int i = 0; i < 8; ++i) out8[i] = static_cast<u8>((word >> (56 - 8 * i)) & 255U);
}

// CPU reference decode of one block (spec arithmetic). Returns false when a
// differential block would under/overflow (the spec leaves those undefined).
bool decodeBlock(const u8* in8, Color out16[16]) {
  std::uint64_t word = 0;
  for (int i = 0; i < 8; ++i) word = (word << 8) | in8[i];
  const bool diff = ((word >> 33) & 1U) != 0;
  const bool flip = ((word >> 32) & 1U) != 0;
  const int cw1 = static_cast<int>((word >> 37) & 7U);
  const int cw2 = static_cast<int>((word >> 34) & 7U);
  int b1[3], b2[3];
  if (diff) {
    for (int c = 0; c < 3; ++c) {
      const int shift = 59 - c * 8;
      const int v1 = static_cast<int>((word >> shift) & 31U);
      int d = static_cast<int>((word >> (shift - 3)) & 7U);
      if (d >= 4) d -= 8;
      const int v2 = v1 + d;
      if (v2 < 0 || v2 > 31) return false;
      b1[c] = extend5(v1);
      b2[c] = extend5(v2);
    }
  } else {
    for (int c = 0; c < 3; ++c) {
      const int shift = 60 - c * 8;
      b1[c] = extend4(static_cast<int>((word >> shift) & 15U));
      b2[c] = extend4(static_cast<int>((word >> (shift - 4)) & 15U));
    }
  }
  for (int t = 0; t < 16; ++t) {
    const int msb = static_cast<int>((word >> (16 + t)) & 1U);
    const int lsb = static_cast<int>((word >> t) & 1U);
    const int k = (msb << 1) | lsb;
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    const int* base = first ? b1 : b2;
    const int table = first ? cw1 : cw2;
    const int m = tableModifier(table, k);
    for (int c = 0; c < 3; ++c) out16[t][static_cast<usize>(c)] = clampChannel(base[c] + m);
  }
  return true;
}

void encodeEtcBlock(const Color texels[16], u8* out8) {
  struct Choice {
    long long sse = std::numeric_limits<long long>::max();
    bool diff = false;
    int flip = 0;
    Fit f1, f2;
  };
  Choice best;
  for (int flip = 0; flip < 2; ++flip) {
    Color s1[8], s2[8];
    gatherSubblocks(texels, flip, s1, s2);
    // Individual mode: two independent 4-bit bases.
    const Fit i1 = fitSubblock(s1, 4);
    const Fit i2 = fitSubblock(s2, 4);
    if (i1.sse + i2.sse < best.sse) {
      best.sse = i1.sse + i2.sse;
      best.diff = false;
      best.flip = flip;
      best.f1 = i1;
      best.f2 = i2;
    }
    // Differential mode: 5-bit bases with base2 = base1 + d, d in [-4, 3].
    Fit d1 = fitSubblock(s1, 5);
    Fit d2 = fitSubblock(s2, 5);
    for (int attempt = 0; attempt < 2; ++attempt) {
      int v1[3] = {d1.v[0], d1.v[1], d1.v[2]};
      int v2[3] = {d2.v[0], d2.v[1], d2.v[2]};
      if (attempt == 0) {
        for (int c = 0; c < 3; ++c) {
          v2[c] = std::min(v1[c] + 3, std::max(v1[c] - 4, v2[c]));
          v2[c] = std::min(31, std::max(0, v2[c]));
        }
      } else {
        for (int c = 0; c < 3; ++c) {
          v1[c] = std::min(v2[c] + 4, std::max(v2[c] - 3, v1[c]));
          v1[c] = std::min(31, std::max(0, v1[c]));
        }
      }
      Fit a1 = (v1[0] == d1.v[0] && v1[1] == d1.v[1] && v1[2] == d1.v[2]) ? d1 : fitFixedBase(s1, 5, v1);
      Fit a2 = (v2[0] == d2.v[0] && v2[1] == d2.v[1] && v2[2] == d2.v[2]) ? d2 : fitFixedBase(s2, 5, v2);
      if (a1.sse + a2.sse < best.sse) {
        best.sse = a1.sse + a2.sse;
        best.diff = true;
        best.flip = flip;
        best.f1 = a1;
        best.f2 = a2;
      }
    }
  }
  packBlock(best.diff, best.flip, best.f1, best.f2, out8);
}

Etc2Status encodeLevel(const Image& image, Etc2Image& out, Etc2Quality& stats) {
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  const usize channels = static_cast<usize>(image.channels);
  const usize blocksX = (width + 3U) / 4U, blocksY = (height + 3U) / 4U;
  Etc2Image result;
  result.width = image.width;
  result.height = image.height;
  result.blocks.assign(blocksX * blocksY * 8U, 0U);
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      Color texels[16];
      for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
          const usize px = std::min(bx * 4U + static_cast<usize>(x), width - 1U);
          const usize py = std::min(by * 4U + static_cast<usize>(y), height - 1U);
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          texels[x * 4 + y] = Color{{pixel[0], pixel[1], pixel[2]}};
        }
      }
      encodeEtcBlock(texels, &result.blocks[(by * blocksX + bx) * 8U]);
    }
  }
  // Quality statistics: decode every block and compare against the source for
  // logical texels only (edge replicas excluded).
  u64 squaredError = 0U;
  int maxError = 0;
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      Color decoded[16];
      if (!decodeBlock(&result.blocks[(by * blocksX + bx) * 8U], decoded)) {
        continue;  // unreachable: the encoder never emits undefined blocks
      }
      for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
          const usize px = bx * 4U + static_cast<usize>(x), py = by * 4U + static_cast<usize>(y);
          if (px >= width || py >= height) continue;
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          for (int c = 0; c < 3; ++c) {
            const int delta = decoded[x * 4 + y][static_cast<usize>(c)] - pixel[c];
            squaredError += static_cast<u64>(delta * delta);
            maxError = std::max(maxError, std::abs(delta));
          }
        }
      }
    }
  }
  stats.meanSquaredError = static_cast<f64>(squaredError) / static_cast<f64>(width * height * 3U);
  stats.maximumChannelError = static_cast<u8>(std::min(255, maxError));
  out = std::move(result);
  return Etc2Status::Success;
}
}  // namespace

Etc2Status encodeEtc2Rgb(const Image& image, const Etc2Options& options, Etc2Image& out,
                         Etc2Quality& quality) {
  if (validateOptions(options) != Etc2Status::Success) return Etc2Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Etc2Status valid = validateImage(image, pixels, channels);
  if (valid != Etc2Status::Success) return valid;
  const usize blocksX = (static_cast<usize>(image.width) + 3U) / 4U;
  const usize blocksY = (static_cast<usize>(image.height) + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 8U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return Etc2Status::BudgetExceeded;
  }
  Etc2Image result;
  Etc2Quality measured{};
  const Etc2Status encoded = encodeLevel(image, result, measured);
  if (encoded != Etc2Status::Success) return encoded;
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError ||
      measured.maximumChannelError > options.maxChannelError) {
    return Etc2Status::QualityRejected;
  }
  out = std::move(result);
  return Etc2Status::Success;
}

Etc2Status encodeEtc2RgbMipChain(const Image& image, const Etc2Options& options, Etc2MipChain& out,
                                 Etc2Quality& quality) {
  if (validateOptions(options) != Etc2Status::Success) return Etc2Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Etc2Status valid = validateImage(image, pixels, channels);
  if (valid != Etc2Status::Success) return valid;
  Etc2MipChain result;
  result.width = image.width;
  result.height = image.height;
  Etc2Quality baseQuality{};
  try {
    Image level = image;
    usize totalBytes = 0U;
    bool first = true;
    while (true) {
      totalBytes += levelBytes(level.width, level.height);
      if (totalBytes > options.maxOutputBytes) {
        return Etc2Status::BudgetExceeded;
      }
      Etc2Image encodedLevel;
      Etc2Quality measured{};
      const Etc2Status encoded = encodeLevel(level, encodedLevel, measured);
      if (encoded != Etc2Status::Success) return encoded;
      if (measured.meanSquaredError > options.maxMeanSquaredError ||
          measured.maximumChannelError > options.maxChannelError) {
        quality = measured;
        return Etc2Status::QualityRejected;
      }
      if (first) {
        baseQuality = measured;
        first = false;
      }
      result.levels.push_back(std::move(encodedLevel));
      if (level.width <= 1 && level.height <= 1) break;
      level = boxDownsample(level);
    }
  } catch (const std::bad_alloc&) {
    return Etc2Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Etc2Status::AllocationFailure;
  }
  quality = baseQuality;
  out = std::move(result);
  return Etc2Status::Success;
}

}  // namespace kimia
