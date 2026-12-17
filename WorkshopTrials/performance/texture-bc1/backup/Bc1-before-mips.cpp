#include <kimia/Bc1.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <stdexcept>
#include <utility>

namespace kimia {
namespace {
using Color = std::array<int, 3>;

unsigned int pack565(const Color& c) {
  const auto r = static_cast<unsigned int>((c[0] * 31 + 127) / 255);
  const auto g = static_cast<unsigned int>((c[1] * 63 + 127) / 255);
  const auto b = static_cast<unsigned int>((c[2] * 31 + 127) / 255);
  return (r << 11U) | (g << 5U) | b;
}

Color unpack565(unsigned int packed) {
  const int r = static_cast<int>((packed >> 11U) & 31U);
  const int g = static_cast<int>((packed >> 5U) & 63U);
  const int b = static_cast<int>(packed & 31U);
  return Color{{(r * 255 + 15) / 31, (g * 255 + 31) / 63, (b * 255 + 15) / 31}};
}

int distanceSquared(const Color& a, const Color& b) {
  const int dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
  return dr * dr + dg * dg + db * db;
}

std::array<Color, 4> palette(unsigned int first, unsigned int second) {
  std::array<Color, 4> colors{};
  colors[0] = unpack565(first);
  colors[1] = unpack565(second);
  for (usize c = 0; c < 3U; ++c) {
    colors[2][c] = (2 * colors[0][c] + colors[1][c] + 1) / 3;
    colors[3][c] = (colors[0][c] + 2 * colors[1][c] + 1) / 3;
  }
  return colors;
}
}  // namespace

Bc1Status encodeBc1Opaque(const Image& image, const Bc1Options& options, Bc1Image& out, Bc1Quality& quality) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192 ||
      (image.channels != 3 && image.channels != 4) || !std::isfinite(options.maxMeanSquaredError) ||
      options.maxMeanSquaredError < 0.0) return Bc1Status::InvalidInput;
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  const usize channels = static_cast<usize>(image.channels);
  const usize pixels = width * height;  // bounded by 8192 x 8192
  if (image.pixels.size() != pixels * channels) return Bc1Status::InvalidInput;
  const usize blocksX = (width + 3U) / 4U, blocksY = (height + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 8U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return Bc1Status::BudgetExceeded;
  }
  if (channels == 4U) {
    for (usize i = 0; i < pixels; ++i) if (image.pixels[i * 4U + 3U] != 255U) return Bc1Status::NotOpaque;
  }
  Bc1Image result;
  result.width = image.width;
  result.height = image.height;
  try {
    result.blocks.resize(compressedBytes);
  } catch (const std::bad_alloc&) {
    return Bc1Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Bc1Status::AllocationFailure;
  }
  u64 squaredError = 0U;
  int maxError = 0;
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      std::array<Color, 16> source{};
      for (usize y = 0; y < 4U; ++y) for (usize x = 0; x < 4U; ++x) {
        const usize sx = std::min(bx * 4U + x, width - 1U);
        const usize sy = std::min(by * 4U + y, height - 1U);
        const usize offset = (sy * width + sx) * channels;
        source[y * 4U + x] = Color{{image.pixels[offset], image.pixels[offset + 1U], image.pixels[offset + 2U]}};
      }
      usize end0 = 0U, end1 = 0U;
      int maxDistance = -1;
      for (usize i = 0; i < 16U; ++i) for (usize j = i + 1U; j < 16U; ++j) {
        const int distance = distanceSquared(source[i], source[j]);
        if (distance > maxDistance) { maxDistance = distance; end0 = i; end1 = j; }
      }
      unsigned int first = pack565(source[end0]), second = pack565(source[end1]);
      if (first < second) std::swap(first, second);
      if (first == second) {
        if (second > 0U) --second;
        else ++first;
      }
      const auto colors = palette(first, second);
      u32 selectors = 0U;
      for (usize y = 0; y < 4U; ++y) for (usize x = 0; x < 4U; ++x) {
        const usize index = y * 4U + x;
        int bestDistance = distanceSquared(source[index], colors[0]);
        unsigned int best = 0U;
        for (unsigned int p = 1U; p < 4U; ++p) {
          const int distance = distanceSquared(source[index], colors[p]);
          if (distance < bestDistance) { bestDistance = distance; best = p; }
        }
        selectors |= static_cast<u32>(best) << static_cast<unsigned int>(index * 2U);
        if (bx * 4U + x < width && by * 4U + y < height) {
          squaredError += static_cast<u64>(bestDistance);
          for (usize c = 0; c < 3U; ++c) maxError = std::max(maxError, std::abs(source[index][c] - colors[best][c]));
        }
      }
      const usize offset = (by * blocksX + bx) * 8U;
      result.blocks[offset] = static_cast<u8>(first & 255U);
      result.blocks[offset + 1U] = static_cast<u8>((first >> 8U) & 255U);
      result.blocks[offset + 2U] = static_cast<u8>(second & 255U);
      result.blocks[offset + 3U] = static_cast<u8>((second >> 8U) & 255U);
      for (unsigned int byte = 0; byte < 4U; ++byte) {
        result.blocks[offset + 4U + byte] = static_cast<u8>((selectors >> (byte * 8U)) & 255U);
      }
    }
  }
  const Bc1Quality measured{static_cast<f64>(squaredError) / static_cast<f64>(pixels * 3U),
                            static_cast<u8>(maxError)};
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError || measured.maximumChannelError > options.maxChannelError) {
    return Bc1Status::QualityRejected;
  }
  out = std::move(result);
  return Bc1Status::Success;
}

}  // namespace kimia
