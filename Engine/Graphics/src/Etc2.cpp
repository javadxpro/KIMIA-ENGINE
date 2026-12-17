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

// ETC2 T/H distance LUT (Ström & Pettersson, "ETC2: Texture Compression",
// Graphics Hardware 2007; OES_texture_compression_ETC2).
constexpr int kEtc2Distance[8] = {3, 6, 11, 16, 23, 32, 41, 64};

int tableModifier(int table, int index) {
  const int a = kTables[table][0], b = kTables[table][1];
  if (index == 0) return a;
  if (index == 1) return b;
  if (index == 2) return -a;
  return -b;
}

int extend4(int v) { return v * 17; }
int extend5(int v) { return (v << 3) | (v >> 2); }
int extend6(int v) { return (v << 2) | ((v & 0x30) >> 4); }
int extend7(int v) { return (v << 1) | ((v & 0x40) >> 6); }

int quantize4(int c) { return std::min(15, std::max(0, (c + 8) / 17)); }
int quantize5(int c) { return std::min(31, std::max(0, (c * 31 + 127) / 255)); }
int quantizeN(int c, int bits) {
  // Nearest codeword under extend6/extend7 bit replication; evaluated over a
  // small window because the replication is not perfectly linear.
  const int maxValue = bits == 6 ? 63 : 127;
  const auto extend = bits == 6 ? extend6 : extend7;
  const int guess = std::min(maxValue, std::max(0, (c * maxValue + 127) / 255));
  int best = guess;
  int bestError = std::abs(extend(guess) - c);
  for (int step = -2; step <= 2; ++step) {
    const int v = guess + step;
    if (v < 0 || v > maxValue) continue;
    const int error = std::abs(extend(v) - c);
    if (error < bestError) {
      bestError = error;
      best = v;
    }
  }
  return best;
}

int clampChannel(int v) { return std::min(255, std::max(0, v)); }

int sign3(int v) { return v >= 4 ? v - 8 : v; }

int colorValue(const int c[3]) { return (c[0] << 16) + (c[1] << 8) + c[2]; }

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

// ---------------------------------------------------------------------------
// CPU reference decode (spec arithmetic). Used for quality statistics and as
// the ground truth the fitted candidates are scored against.
// ---------------------------------------------------------------------------

struct BlockDecode {
  Color colors[16];  // letter order t = x*4 + y
};

void decodeIndividual(int q0, int q1, int q2, int q3, std::uint32_t indexWord, BlockDecode& out) {
  int b1[3] = {extend4(q0 >> 4), extend4(q1 >> 4), extend4(q2 >> 4)};
  int b2[3] = {extend4(q0 & 15), extend4(q1 & 15), extend4(q2 & 15)};
  const int cw1 = (q3 >> 5) & 7, cw2 = (q3 >> 2) & 7;
  const bool flip = (q3 & 1) != 0;
  for (int t = 0; t < 16; ++t) {
    const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    const int* base = first ? b1 : b2;
    const int m = tableModifier(first ? cw1 : cw2, k);
    for (int c = 0; c < 3; ++c) out.colors[t][static_cast<usize>(c)] = clampChannel(base[c] + m);
  }
}

void decodeDifferential(int q0, int q1, int q2, int q3, std::uint32_t indexWord, BlockDecode& out) {
  int b1[3], b2[3];
  const int raw[3] = {q0, q1, q2};
  for (int c = 0; c < 3; ++c) {
    const int v1 = raw[c] >> 3;
    const int v2 = v1 + sign3(raw[c] & 7);
    b1[c] = extend5(v1);
    b2[c] = extend5(v2);
  }
  const int cw1 = (q3 >> 5) & 7, cw2 = (q3 >> 2) & 7;
  const bool flip = (q3 & 1) != 0;
  for (int t = 0; t < 16; ++t) {
    const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
    const bool first = flip == 0 ? (t < 8) : (t % 4 < 2);
    const int* base = first ? b1 : b2;
    const int m = tableModifier(first ? cw1 : cw2, k);
    for (int c = 0; c < 3; ++c) out.colors[t][static_cast<usize>(c)] = clampChannel(base[c] + m);
  }
}

void decodeT(int q0, int q1, int q2, int q3, std::uint32_t indexWord, BlockDecode& out) {
  const int r1 = ((q0 & 0x18) >> 1) | (q0 & 3);
  const int g1 = q1 >> 4, b1 = q1 & 15;
  const int r2 = q2 >> 4, g2 = q2 & 15, b2 = q3 >> 4;
  const int distance = kEtc2Distance[((q3 & 0x0C) >> 1) | (q3 & 1)];
  const int c1[3] = {extend4(r1), extend4(g1), extend4(b1)};
  const int c2[3] = {extend4(r2), extend4(g2), extend4(b2)};
  int palette[4][3];
  for (int c = 0; c < 3; ++c) {
    palette[0][c] = c1[c];
    palette[1][c] = clampChannel(c2[c] + distance);
    palette[2][c] = c2[c];
    palette[3][c] = clampChannel(c2[c] - distance);
  }
  for (int t = 0; t < 16; ++t) {
    const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
    for (int c = 0; c < 3; ++c) out.colors[t][static_cast<usize>(c)] = palette[k][c];
  }
}

void decodeH(int q0, int q1, int q2, int q3, std::uint32_t indexWord, BlockDecode& out) {
  const int r1 = (q0 >> 3) & 15;
  const int g1 = ((q0 & 7) << 1) | ((q1 >> 4) & 1);
  const int b1 = (q1 & 8) | ((q1 & 3) << 1) | ((q2 >> 7) & 1);
  const int r2 = (q2 >> 3) & 15;
  const int g2 = ((q2 & 7) << 1) | ((q3 >> 7) & 1);
  const int b2 = (q3 >> 3) & 15;
  const int c1[3] = {extend4(r1), extend4(g1), extend4(b1)};
  const int c2[3] = {extend4(r2), extend4(g2), extend4(b2)};
  const int implied = colorValue(c1) >= colorValue(c2) ? 1 : 0;
  const int distance = kEtc2Distance[(q3 & 4) | ((q3 & 1) << 1) | implied];
  int palette[4][3];
  for (int c = 0; c < 3; ++c) {
    palette[0][c] = clampChannel(c1[c] + distance);
    palette[1][c] = clampChannel(c1[c] - distance);
    palette[2][c] = clampChannel(c2[c] + distance);
    palette[3][c] = clampChannel(c2[c] - distance);
  }
  for (int t = 0; t < 16; ++t) {
    const int k = static_cast<int>(((indexWord >> t) & 1U) | (((indexWord >> (16 + t)) & 1U) << 1));
    for (int c = 0; c < 3; ++c) out.colors[t][static_cast<usize>(c)] = palette[k][c];
  }
}

void decodePlanar(int q0, int q1, int q2, int q3, int q4, int q5, int q6, int q7, BlockDecode& out) {
  const int ro = extend6((q0 & 0x7E) >> 1);
  const int go = extend7(((q0 & 1) << 6) | ((q1 & 0x7E) >> 1));
  const int bo = extend6(((q1 & 1) << 5) | (q2 & 0x18) | ((q2 & 3) << 1) | ((q3 >> 7) & 1));
  const int rh = extend6(((q3 & 0x7C) >> 1) | (q3 & 1));
  const int gh = extend7((q4 & 0xFE) >> 1);
  const int bh = extend6(((q4 & 1) << 5) | ((q5 & 0xF8) >> 3));
  const int rv = extend6(((q5 & 7) << 3) | ((q6 & 0xE0) >> 5));
  const int gv = extend7(((q6 & 0x1F) << 2) | ((q7 & 0xC0) >> 6));
  const int bv = extend6(q7 & 0x3F);
  const int origin[3] = {ro, go, bo};
  const int horizontal[3] = {rh, gh, bh};
  const int vertical[3] = {rv, gv, bv};
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const int t = x * 4 + y;
      for (int c = 0; c < 3; ++c) {
        const int value =
            (x * (horizontal[c] - origin[c]) + y * (vertical[c] - origin[c]) + 4 * origin[c] + 2) >> 2;
        out.colors[t][static_cast<usize>(c)] = clampChannel(value);
      }
    }
  }
}

// Full ETC2 RGB8 decode: individual, differential, T, H or planar. Every
// 64-bit pattern maps to exactly one mode (overflow patterns select T/H/planar).
void decodeEtc2Block(const u8* in8, BlockDecode& out) {
  const int q0 = in8[0], q1 = in8[1], q2 = in8[2], q3 = in8[3];
  const int q4 = in8[4], q5 = in8[5], q6 = in8[6], q7 = in8[7];
  const std::uint32_t indexWord = (static_cast<std::uint32_t>(q4) << 24) |
                                  (static_cast<std::uint32_t>(q5) << 16) |
                                  (static_cast<std::uint32_t>(q6) << 8) | static_cast<std::uint32_t>(q7);
  if ((q3 & 2) == 0) {
    decodeIndividual(q0, q1, q2, q3, indexWord, out);
    return;
  }
  const auto overflows = [](int hi) {
    const int sum = (hi >> 3) + sign3(hi & 7);
    return sum < 0 || sum > 31;
  };
  if (overflows(q0)) decodeT(q0, q1, q2, q3, indexWord, out);
  else if (overflows(q1)) decodeH(q0, q1, q2, q3, indexWord, out);
  else if (overflows(q2)) decodePlanar(q0, q1, q2, q3, q4, q5, q6, q7, out);
  else decodeDifferential(q0, q1, q2, q3, indexWord, out);
}

// ---------------------------------------------------------------------------
// Individual / differential (ETC1-compatible) fitting.
// ---------------------------------------------------------------------------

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
    int indices[8];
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
      indices[i] = bestIndex;
      const int m = tableModifier(table, bestIndex);
      sse += static_cast<long long>(d0) * d0 + static_cast<long long>(d1) * d1 +
             static_cast<long long>(d2) * d2 - 2LL * m * sum + 3LL * m * m;
    }
    if (sse < bestSse) {
      bestSse = sse;
      bestTable = table;
      for (int i = 0; i < 8; ++i) bestIndices[i] = indices[i];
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
  for (int c = 0; c < 3; ++c) fit.base[c] = bits == 4 ? extend4(v[c]) : extend5(v[c]);
  fit.sse = searchTable(texels, fit.base, fit.table, fit.indices);
  return fit;
}

// Local search: start at the quantized average, then Lloyd-style refinements
// of the base for the currently best indices; best over all evaluated
// (base, table) pairs wins.
Fit fitSubblock(const Color* texels, int bits) {
  int avg[3] = {0, 0, 0};
  for (int i = 0; i < 8; ++i) {
    for (int c = 0; c < 3; ++c) avg[c] += texels[i][static_cast<usize>(c)];
  }
  int v[3];
  for (int c = 0; c < 3; ++c) v[c] = bits == 4 ? quantize4((avg[c] + 4) / 8) : quantize5((avg[c] + 4) / 8);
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
      refined[c] = bits == 4 ? quantize4((sum + 4) / 8) : quantize5((sum + 4) / 8);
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

std::uint32_t packIndexWord(const int indices[16]) {
  std::uint32_t word = 0;
  for (int t = 0; t < 16; ++t) {
    word |= static_cast<std::uint32_t>((indices[t] >> 1) & 1) << (16 + t);  // MSB plane
    word |= static_cast<std::uint32_t>(indices[t] & 1) << t;                // LSB plane
  }
  return word;
}

void emitIndexWord(std::uint32_t word, u8* out8) {
  out8[4] = static_cast<u8>((word >> 24) & 255U);
  out8[5] = static_cast<u8>((word >> 16) & 255U);
  out8[6] = static_cast<u8>((word >> 8) & 255U);
  out8[7] = static_cast<u8>(word & 255U);
}

void packEtc1Block(bool diff, int flip, const Fit& f1, const Fit& f2, u8* out8) {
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
  const std::uint32_t indexWord = packIndexWord(perLetter);
  word |= static_cast<std::uint64_t>(indexWord);
  for (int i = 0; i < 8; ++i) out8[i] = static_cast<u8>((word >> (56 - 8 * i)) & 255U);
}

// ---------------------------------------------------------------------------
// Planar mode: least-squares plane per channel (RGB676), then an exact-scored
// +-1 codeword neighborhood.
// ---------------------------------------------------------------------------

struct PlanarFit {
  long long sse = std::numeric_limits<long long>::max();
  int origin[3] = {0, 0, 0};      // RO, GO, BO codewords (6,7,6 bits)
  int horizontal[3] = {0, 0, 0};  // RH, GH, BH
  int vertical[3] = {0, 0, 0};    // RV, GV, BV
};

long long planarChannelSse(const Color* texels, int channel, int o, int h, int v, int bits) {
  const auto extend = bits == 6 ? extend6 : extend7;
  const int o8 = extend(o), h8 = extend(h), v8 = extend(v);
  long long sse = 0;
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const int predicted =
          (x * (h8 - o8) + y * (v8 - o8) + 4 * o8 + 2) >> 2;  // spec decode formula
      const int delta = predicted - texels[x * 4 + y][static_cast<usize>(channel)];
      sse += static_cast<long long>(delta) * delta;
    }
  }
  return sse;
}

PlanarFit fitPlanar(const Color texels[16]) {
  PlanarFit best;
  // Per channel: least-squares fit of pred = o*(4-x-y)/4 + h*x/4 + v*y/4,
  // solved on the unclamped linear model, then rounded and locally refined.
  for (int channel = 0; channel < 3; ++channel) {
    double ata[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    double atb[3] = {0, 0, 0};
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 4; ++x) {
        const double row[3] = {static_cast<double>(4 - x - y), static_cast<double>(x),
                              static_cast<double>(y)};
        const double target = 4.0 * texels[x * 4 + y][static_cast<usize>(channel)];
        for (int i = 0; i < 3; ++i) {
          for (int j = 0; j < 3; ++j) ata[i][j] += row[i] * row[j];
          atb[i] += row[i] * target;
        }
      }
    }
    // Gaussian elimination on the 3x3 system (fallback: constant fit).
    double solution[3] = {0, 0, 0};
    double matrix[3][4] = {{ata[0][0], ata[0][1], ata[0][2], atb[0]},
                           {ata[1][0], ata[1][1], ata[1][2], atb[1]},
                           {ata[2][0], ata[2][1], ata[2][2], atb[2]}};
    bool singular = false;
    for (int pivot = 0; pivot < 3; ++pivot) {
      int bestRow = pivot;
      for (int row = pivot + 1; row < 3; ++row) {
        if (std::abs(matrix[row][pivot]) > std::abs(matrix[bestRow][pivot])) bestRow = row;
      }
      if (std::abs(matrix[bestRow][pivot]) < 1e-9) {
        singular = true;
        break;
      }
      if (bestRow != pivot) {
        for (int col = pivot; col < 4; ++col) std::swap(matrix[pivot][col], matrix[bestRow][col]);
      }
      for (int row = 0; row < 3; ++row) {
        if (row == pivot) continue;
        const double factor = matrix[row][pivot] / matrix[pivot][pivot];
        for (int col = pivot; col < 4; ++col) matrix[row][col] -= factor * matrix[pivot][col];
      }
    }
    if (!singular) {
      for (int i = 0; i < 3; ++i) solution[i] = matrix[i][3] / matrix[i][i];
    } else {
      int mean = 0;
      for (int i = 0; i < 16; ++i) mean += texels[i][static_cast<usize>(channel)];
      solution[0] = solution[1] = solution[2] = mean / 16.0;
    }
    const int bits = channel == 1 ? 7 : 6;
    int codewords[3];
    for (int i = 0; i < 3; ++i) {
      codewords[i] = quantizeN(static_cast<int>(std::lround(std::clamp(solution[i], 0.0, 255.0))), bits);
    }
    // Exact-scored +-1 neighborhood around the quantized triple.
    int bestTriple[3] = {codewords[0], codewords[1], codewords[2]};
    long long bestSse = std::numeric_limits<long long>::max();
    for (int doStep = -1; doStep <= 1; ++doStep) {
      for (int dhStep = -1; dhStep <= 1; ++dhStep) {
        for (int dvStep = -1; dvStep <= 1; ++dvStep) {
          const int maxValue = bits == 6 ? 63 : 127;
          const int o = std::min(maxValue, std::max(0, codewords[0] + doStep));
          const int h = std::min(maxValue, std::max(0, codewords[1] + dhStep));
          const int v = std::min(maxValue, std::max(0, codewords[2] + dvStep));
          const long long sse = planarChannelSse(texels, channel, o, h, v, bits);
          if (sse < bestSse) {
            bestSse = sse;
            bestTriple[0] = o;
            bestTriple[1] = h;
            bestTriple[2] = v;
          }
        }
      }
    }
    if (channel == 0) {
      best.origin[0] = bestTriple[0];
      best.horizontal[0] = bestTriple[1];
      best.vertical[0] = bestTriple[2];
    } else if (channel == 1) {
      best.origin[1] = bestTriple[0];
      best.horizontal[1] = bestTriple[1];
      best.vertical[1] = bestTriple[2];
    } else {
      best.origin[2] = bestTriple[0];
      best.horizontal[2] = bestTriple[1];
      best.vertical[2] = bestTriple[2];
    }
  }
  best.sse = 0;
  for (int c = 0; c < 3; ++c) {
    best.sse += planarChannelSse(texels, c, best.origin[c], best.horizontal[c], best.vertical[c],
                                 c == 1 ? 7 : 6);
  }
  return best;
}

void packPlanarBlock(const PlanarFit& fit, u8* out8) {
  const int ro = fit.origin[0], go = fit.origin[1], bo = fit.origin[2];
  const int rh = fit.horizontal[0], gh = fit.horizontal[1], bh = fit.horizontal[2];
  const int rv = fit.vertical[0], gv = fit.vertical[1], bv = fit.vertical[2];
  // Free header bits keep the R and G differential sums in [0, 31] so the
  // block is detected as planar (B sum overflows by construction).
  const int rSum = ((ro >> 2) & 15) + sign3(((ro & 3) << 1) | ((go >> 6) & 1));
  const int gSum = ((go >> 2) & 15) + sign3(((go & 3) << 1) | ((bo >> 5) & 1));
  const int rBit = rSum >= 0 ? 0 : 1;
  const int gBit = gSum >= 0 ? 0 : 1;
  const int ab = (bo >> 3) & 3, cd = (bo >> 1) & 3;
  const int bSig = ab + cd >= 4 ? 7 : 0;
  const int bBit2 = ab + cd >= 4 ? 0 : 1;
  out8[0] = static_cast<u8>((rBit << 7) | ((ro & 0x3F) << 1) | ((go >> 6) & 1));
  out8[1] = static_cast<u8>((gBit << 7) | ((go & 0x3F) << 1) | ((bo >> 5) & 1));
  out8[2] = static_cast<u8>((bSig << 5) | (bo & 0x18) | (bBit2 << 2) | ((bo >> 1) & 3));
  out8[3] = static_cast<u8>(((bo & 1) << 7) | (((rh >> 1) & 31) << 2) | 0x02 | (rh & 1));
  out8[4] = static_cast<u8>(((gh & 0x7F) << 1) | ((bh >> 5) & 1));
  out8[5] = static_cast<u8>(((bh & 0x1F) << 3) | ((rv >> 3) & 7));
  out8[6] = static_cast<u8>(((rv & 7) << 5) | ((gv >> 2) & 31));
  out8[7] = static_cast<u8>(((gv & 3) << 6) | (bv & 0x3F));
}

// ---------------------------------------------------------------------------
// T and H modes: iterative cluster fit per distance, RGB444 bases.
// ---------------------------------------------------------------------------

struct ThFit {
  long long sse = std::numeric_limits<long long>::max();
  int v1[3] = {0, 0, 0};
  int v2[3] = {0, 0, 0};
  int distanceIndex = 0;
  int indices[16] = {0};
};

void thPalette(bool tMode, const int c1[3], const int c2[3], int distance, int palette[4][3]) {
  for (int c = 0; c < 3; ++c) {
    if (tMode) {
      palette[0][c] = c1[c];
      palette[1][c] = clampChannel(c2[c] + distance);
      palette[2][c] = c2[c];
      palette[3][c] = clampChannel(c2[c] - distance);
    } else {
      palette[0][c] = clampChannel(c1[c] + distance);
      palette[1][c] = clampChannel(c1[c] - distance);
      palette[2][c] = clampChannel(c2[c] + distance);
      palette[3][c] = clampChannel(c2[c] - distance);
    }
  }
}

int thOffsets(bool tMode, int index, int distance) {
  if (tMode) return index == 1 ? distance : (index == 3 ? -distance : 0);
  return index < 2 ? (index == 0 ? distance : -distance) : (index == 2 ? distance : -distance);
}

long long thAssign(const Color texels[16], const int palette[4][3], int indices[16]) {
  long long sse = 0;
  for (int t = 0; t < 16; ++t) {
    int bestIndex = 0;
    long long bestCost = std::numeric_limits<long long>::max();
    for (int k = 0; k < 4; ++k) {
      long long cost = 0;
      for (int c = 0; c < 3; ++c) {
        const int delta = palette[k][c] - texels[t][static_cast<usize>(c)];
        cost += static_cast<long long>(delta) * delta;
      }
      if (cost < bestCost) {
        bestCost = cost;
        bestIndex = k;
      }
    }
    indices[t] = bestIndex;
    sse += bestCost;
  }
  return sse;
}

long long thEvaluateQuantized(bool tMode, const Color texels[16], const int v1[3], const int v2[3],
                              int distance, int indices[16]) {
  int c1[3] = {extend4(v1[0]), extend4(v1[1]), extend4(v1[2])};
  int c2[3] = {extend4(v2[0]), extend4(v2[1]), extend4(v2[2])};
  int palette[4][3];
  thPalette(tMode, c1, c2, distance, palette);
  return thAssign(texels, palette, indices);
}

// Alternating fit for one distance: assign to the nearest palette entry,
// update bases as cluster means (minus the intensity offsets), quantize to
// RGB444. Best exact-scored quantized state wins.
ThFit fitThForDistance(bool tMode, const Color texels[16], int distanceIndex) {
  const int distance = kEtc2Distance[distanceIndex];
  ThFit best;
  best.distanceIndex = distanceIndex;
  // Seed by the farthest pair of texels.
  int seedA = 0, seedB = 1;
  long long farthest = -1;
  for (int i = 0; i < 16; ++i) {
    for (int j = i + 1; j < 16; ++j) {
      long long cost = 0;
      for (int c = 0; c < 3; ++c) {
        const int delta = texels[i][static_cast<usize>(c)] - texels[j][static_cast<usize>(c)];
        cost += static_cast<long long>(delta) * delta;
      }
      if (cost > farthest) {
        farthest = cost;
        seedA = i;
        seedB = j;
      }
    }
  }
  double c1[3], c2[3];
  for (int c = 0; c < 3; ++c) {
    c1[c] = texels[seedA][static_cast<usize>(c)];
    c2[c] = texels[seedB][static_cast<usize>(c)];
  }
  int indices[16] = {0};
  for (int iteration = 0; iteration < 4; ++iteration) {
    int palette[4][3];
    int p1[3] = {clampChannel(static_cast<int>(std::lround(c1[0]))),
                 clampChannel(static_cast<int>(std::lround(c1[1]))),
                 clampChannel(static_cast<int>(std::lround(c1[2])))};
    int p2[3] = {clampChannel(static_cast<int>(std::lround(c2[0]))),
                 clampChannel(static_cast<int>(std::lround(c2[1]))),
                 clampChannel(static_cast<int>(std::lround(c2[2])))};
    thPalette(tMode, p1, p2, distance, palette);
    thAssign(texels, palette, indices);
    // Update: T keeps one singleton (index 0) and one modulated center
    // (indices 1/2/3); H has two modulated centers (0/1 and 2/3).
    double n1 = 0, n2 = 0;
    double s1[3] = {0, 0, 0}, s2[3] = {0, 0, 0};
    for (int t = 0; t < 16; ++t) {
      const int k = indices[t];
      const int offset = thOffsets(tMode, k, distance);
      const bool groupOne = tMode ? (k == 0) : (k < 2);
      double* sum = groupOne ? s1 : s2;
      double& count = groupOne ? n1 : n2;
      count += 1.0;
      for (int c = 0; c < 3; ++c) sum[c] += texels[t][static_cast<usize>(c)] - offset;
    }
    if (n1 > 0) for (int c = 0; c < 3; ++c) c1[c] = clampChannel(static_cast<int>(std::lround(s1[c] / n1)));
    if (n2 > 0) for (int c = 0; c < 3; ++c) c2[c] = clampChannel(static_cast<int>(std::lround(s2[c] / n2)));
    // Score the quantized state from this iteration.
    int q1[3] = {quantize4(static_cast<int>(std::lround(c1[0]))),
                 quantize4(static_cast<int>(std::lround(c1[1]))),
                 quantize4(static_cast<int>(std::lround(c1[2])))};
    int q2[3] = {quantize4(static_cast<int>(std::lround(c2[0]))),
                 quantize4(static_cast<int>(std::lround(c2[1]))),
                 quantize4(static_cast<int>(std::lround(c2[2])))};
    int scored[16];
    const long long sse = thEvaluateQuantized(tMode, texels, q1, q2, distance, scored);
    if (sse < best.sse) {
      best.sse = sse;
      for (int c = 0; c < 3; ++c) {
        best.v1[c] = q1[c];
        best.v2[c] = q2[c];
      }
      for (int t = 0; t < 16; ++t) best.indices[t] = scored[t];
    }
    if (best.sse == 0) break;
  }
  return best;
}

ThFit fitTh(bool tMode, const Color texels[16]) {
  ThFit best;
  for (int distanceIndex = 0; distanceIndex < 8; ++distanceIndex) {
    ThFit candidate = fitThForDistance(tMode, texels, distanceIndex);
    if (candidate.sse < best.sse) best = candidate;
    if (best.sse == 0) break;
  }
  return best;
}

void packTBlock(const ThFit& fit, u8* out8) {
  const int r1 = fit.v1[0], g1 = fit.v1[1], b1 = fit.v1[2];
  const int r2 = fit.v2[0], g2 = fit.v2[1], b2 = fit.v2[2];
  const int ab = (r1 >> 2) & 3, cd = r1 & 3;
  const int sig = ab + cd >= 4 ? 0xE0 : 0x04;
  out8[0] = static_cast<u8>(sig | (((r1 >> 3) & 1) << 4) | (((r1 >> 2) & 1) << 3) |
                            (((r1 >> 1) & 1) << 1) | (r1 & 1));
  out8[1] = static_cast<u8>((g1 << 4) | b1);
  out8[2] = static_cast<u8>((r2 << 4) | g2);
  out8[3] = static_cast<u8>((b2 << 4) | (((fit.distanceIndex >> 2) & 1) << 3) |
                            (((fit.distanceIndex >> 1) & 1) << 2) | 0x02 | (fit.distanceIndex & 1));
  emitIndexWord(packIndexWord(fit.indices), out8);
}

void packHBlock(const ThFit& fit, u8* out8) {
  const int r1 = fit.v1[0], g1 = fit.v1[1], b1 = fit.v1[2];
  const int r2 = fit.v2[0], g2 = fit.v2[1], b2 = fit.v2[2];
  // R sum must stay in range (free top bit of q0); G overflow signature in q1.
  const int rSum = r1 + sign3((g1 >> 1) & 7);
  const int rBit = rSum >= 0 ? 0 : 1;
  const int ab = ((g1 & 1) << 1) | ((b1 >> 3) & 1);
  const int cd = (b1 >> 1) & 3;
  const int gSig = ab + cd >= 4 ? 7 : 0;
  const int gBit2 = ab + cd >= 4 ? 0 : 1;
  out8[0] = static_cast<u8>((rBit << 7) | (r1 << 3) | ((g1 >> 1) & 7));
  out8[1] = static_cast<u8>((gSig << 5) | ((g1 & 1) << 4) | (b1 & 8) | (gBit2 << 2) | ((b1 >> 1) & 3));
  out8[2] = static_cast<u8>(((b1 & 1) << 7) | (r2 << 3) | ((g2 >> 1) & 7));
  out8[3] = static_cast<u8>(((g2 & 1) << 7) | (b2 << 3) | (((fit.distanceIndex >> 2) & 1) << 2) | 0x02 |
                            ((fit.distanceIndex >> 1) & 1));
  emitIndexWord(packIndexWord(fit.indices), out8);
}

// ---------------------------------------------------------------------------
// Block encode: best of individual, differential, T, H and planar.
// ---------------------------------------------------------------------------

void encodeEtcBlock(const Color texels[16], u8* out8) {
  struct Choice {
    long long sse = std::numeric_limits<long long>::max();
    u8 bytes[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  };
  Choice best;
  auto offer = [&best](long long sse, const u8* bytes) {
    if (sse < best.sse) {
      best.sse = sse;
      for (int i = 0; i < 8; ++i) best.bytes[i] = bytes[i];
    }
  };

  // Individual and differential (ETC1-compatible) candidates.
  for (int flip = 0; flip < 2; ++flip) {
    Color s1[8], s2[8];
    gatherSubblocks(texels, flip, s1, s2);
    const Fit i1 = fitSubblock(s1, 4);
    const Fit i2 = fitSubblock(s2, 4);
    {
      u8 bytes[8];
      packEtc1Block(false, flip, i1, i2, bytes);
      offer(i1.sse + i2.sse, bytes);
    }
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
      u8 bytes[8];
      packEtc1Block(true, flip, a1, a2, bytes);
      offer(a1.sse + a2.sse, bytes);
    }
  }

  if (best.sse > 0) {
    // Planar: closed-form plane fit.
    const PlanarFit planar = fitPlanar(texels);
    u8 bytes[8];
    packPlanarBlock(planar, bytes);
    offer(planar.sse, bytes);
  }
  if (best.sse > 0) {
    // T and H: cluster fits over all eight distances.
    const ThFit tFit = fitTh(true, texels);
    if (tFit.sse < best.sse) {
      u8 bytes[8];
      packTBlock(tFit, bytes);
      offer(tFit.sse, bytes);
    }
    const ThFit hFit = fitTh(false, texels);
    if (hFit.sse < best.sse) {
      // H packs an implied distance LSB from the base order; swap the bases
      // (and remap palette indices 0<->2, 1<->3) when the implied bit does
      // not match the fitted distance index.
      const int c1v =
          colorValue(std::array<int, 3>{extend4(hFit.v1[0]), extend4(hFit.v1[1]), extend4(hFit.v1[2])}.data());
      const int c2v =
          colorValue(std::array<int, 3>{extend4(hFit.v2[0]), extend4(hFit.v2[1]), extend4(hFit.v2[2])}.data());
      ThFit packed = hFit;
      bool feasible = true;
      if ((c1v >= c2v ? 1 : 0) != (hFit.distanceIndex & 1)) {
        for (int c = 0; c < 3; ++c) std::swap(packed.v1[c], packed.v2[c]);
        for (int t = 0; t < 16; ++t) packed.indices[t] ^= 2;
        feasible = (c2v >= c1v ? 1 : 0) == (hFit.distanceIndex & 1);
      }
      if (feasible) {
        u8 bytes[8];
        packHBlock(packed, bytes);
        offer(packed.sse, bytes);
      }
    }
  }
  for (int i = 0; i < 8; ++i) out8[i] = best.bytes[i];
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
      BlockDecode decoded{};
      decodeEtc2Block(&result.blocks[(by * blocksX + bx) * 8U], decoded);
      for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
          const usize px = bx * 4U + static_cast<usize>(x), py = by * 4U + static_cast<usize>(y);
          if (px >= width || py >= height) continue;
          const u8* pixel = &image.pixels[(py * width + px) * channels];
          for (int c = 0; c < 3; ++c) {
            const int delta = decoded.colors[x * 4 + y][static_cast<usize>(c)] - pixel[c];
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
