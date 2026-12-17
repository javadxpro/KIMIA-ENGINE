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

// 4-color opaque palette (color0 > color1 mode).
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

// 3-color palette of punch-through mode (color0 <= color1): entry 3 is the
// transparent one and has no RGB. color2 is the truncated average per the
// S3TC/DXT1 convention.
std::array<Color, 4> punchPalette(unsigned int first, unsigned int second) {
  std::array<Color, 4> colors{};
  colors[0] = unpack565(first);
  colors[1] = unpack565(second);
  for (usize c = 0; c < 3U; ++c) colors[2][c] = (colors[0][c] + colors[1][c]) / 2;
  return colors;
}

Bc1Status validateOptions(const Bc1Options& options) {
  if (!std::isfinite(options.maxMeanSquaredError) || options.maxMeanSquaredError < 0.0)
    return Bc1Status::InvalidInput;
  return Bc1Status::Success;
}

Bc1Status validateImage(const Image& image, usize& pixels, usize& channels, bool requireOpaque,
                        Bc1Status opaqueStatus) {
  if (image.width <= 0 || image.height <= 0 || image.width > 8192 || image.height > 8192 ||
      (image.channels != 3 && image.channels != 4))
    return Bc1Status::InvalidInput;
  const usize width = static_cast<usize>(image.width), height = static_cast<usize>(image.height);
  channels = static_cast<usize>(image.channels);
  pixels = width * height;  // bounded by 8192 x 8192
  if (image.pixels.size() != pixels * channels) return Bc1Status::InvalidInput;
  if (requireOpaque && channels == 4U) {
    for (usize i = 0; i < pixels; ++i) {
      if (image.pixels[i * 4U + 3U] != 255U) return opaqueStatus;
    }
  }
  return Bc1Status::Success;
}

// One 4x4 block in opaque mode (color0 > color1). inBounds marks which of the
// 16 texels are real pixels (edge replication fills the rest).
void encodeOpaqueBlock(const std::array<Color, 16>& source, const std::array<bool, 16>& inBounds,
                       u8* out8, u64& squaredError, int& maxError) {
  usize end0 = 0U, end1 = 0U;
  int maxDistance = -1;
  for (usize i = 0; i < 16U; ++i) {
    for (usize j = i + 1U; j < 16U; ++j) {
      const int distance = distanceSquared(source[i], source[j]);
      if (distance > maxDistance) { maxDistance = distance; end0 = i; end1 = j; }
    }
  }
  unsigned int first = pack565(source[end0]), second = pack565(source[end1]);
  if (first < second) std::swap(first, second);
  if (first == second) {
    if (second > 0U) --second;
    else ++first;
  }
  const auto colors = palette(first, second);
  u32 selectors = 0U;
  for (usize index = 0; index < 16U; ++index) {
    int bestDistance = distanceSquared(source[index], colors[0]);
    unsigned int best = 0U;
    for (unsigned int p = 1U; p < 4U; ++p) {
      const int distance = distanceSquared(source[index], colors[p]);
      if (distance < bestDistance) { bestDistance = distance; best = p; }
    }
    selectors |= static_cast<u32>(best) << static_cast<unsigned int>(index * 2U);
    if (inBounds[index]) {
      squaredError += static_cast<u64>(bestDistance);
      for (usize c = 0; c < 3U; ++c) maxError = std::max(maxError, std::abs(source[index][c] - colors[best][c]));
    }
  }
  out8[0] = static_cast<u8>(first & 255U);
  out8[1] = static_cast<u8>((first >> 8U) & 255U);
  out8[2] = static_cast<u8>(second & 255U);
  out8[3] = static_cast<u8>((second >> 8U) & 255U);
  for (unsigned int byte = 0; byte < 4U; ++byte) {
    out8[4U + byte] = static_cast<u8>((selectors >> (byte * 8U)) & 255U);
  }
}

// One 4x4 block in punch-through mode (color0 <= color1, selector 3 =
// transparent). Endpoints come from opaque texels only; a fully transparent
// block gets zero endpoints and only transparent selectors.
void encodePunchThroughBlock(const std::array<Color, 16>& source,
                             const std::array<u8, 16>& alphas, u8 alphaThreshold,
                             const std::array<bool, 16>& inBounds, u8* out8, u64& squaredError,
                             int& maxError) {
  usize opaqueIndices[16];
  usize opaqueCount = 0U;
  for (usize i = 0; i < 16U; ++i) {
    if (alphas[i] >= alphaThreshold) opaqueIndices[opaqueCount++] = i;
  }
  unsigned int first = 0U, second = 0U;
  if (opaqueCount > 0U) {
    usize end0 = opaqueIndices[0], end1 = opaqueIndices[0];
    int maxDistance = -1;
    for (usize a = 0; a < opaqueCount; ++a) {
      for (usize b = a + 1U; b < opaqueCount; ++b) {
        const int distance = distanceSquared(source[opaqueIndices[a]], source[opaqueIndices[b]]);
        if (distance > maxDistance) {
          maxDistance = distance;
          end0 = opaqueIndices[a];
          end1 = opaqueIndices[b];
        }
      }
    }
    first = pack565(source[end0]);
    second = pack565(source[end1]);
    if (first > second) std::swap(first, second);  // punch-through needs first <= second
  }
  const auto colors = punchPalette(first, second);
  u32 selectors = 0U;
  for (usize index = 0; index < 16U; ++index) {
    unsigned int best = 3U;  // transparent
    int bestDistance = 0;
    if (alphas[index] >= alphaThreshold) {
      bestDistance = distanceSquared(source[index], colors[0]);
      best = 0U;
      for (unsigned int p = 1U; p < 3U; ++p) {
        const int distance = distanceSquared(source[index], colors[p]);
        if (distance < bestDistance) { bestDistance = distance; best = p; }
      }
    }
    selectors |= static_cast<u32>(best) << static_cast<unsigned int>(index * 2U);
    if (best != 3U && inBounds[index]) {
      squaredError += static_cast<u64>(bestDistance);
      for (usize c = 0; c < 3U; ++c) maxError = std::max(maxError, std::abs(source[index][c] - colors[best][c]));
    }
  }
  out8[0] = static_cast<u8>(first & 255U);
  out8[1] = static_cast<u8>((first >> 8U) & 255U);
  out8[2] = static_cast<u8>(second & 255U);
  out8[3] = static_cast<u8>((second >> 8U) & 255U);
  for (unsigned int byte = 0; byte < 4U; ++byte) {
    out8[4U + byte] = static_cast<u8>((selectors >> (byte * 8U)) & 255U);
  }
}

Bc1Status encodeLevel(const Image& level, bool punchThrough, u8 alphaThreshold, Bc1Image& result,
                      Bc1Quality& stats) {
  const usize width = static_cast<usize>(level.width), height = static_cast<usize>(level.height);
  const usize channels = static_cast<usize>(level.channels);
  const usize pixels = width * height;
  const usize blocksX = (width + 3U) / 4U, blocksY = (height + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 8U;
  Bc1Image levelOut;
  levelOut.width = level.width;
  levelOut.height = level.height;
  try {
    levelOut.blocks.resize(compressedBytes);
  } catch (const std::bad_alloc&) {
    return Bc1Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Bc1Status::AllocationFailure;
  }
  u64 squaredError = 0U;
  int maxError = 0;
  usize opaqueTexels = 0U;
  for (usize by = 0; by < blocksY; ++by) {
    for (usize bx = 0; bx < blocksX; ++bx) {
      std::array<Color, 16> source{};
      std::array<u8, 16> alphas{};
      std::array<bool, 16> inBounds{};
      bool anyTransparent = false;
      for (usize y = 0; y < 4U; ++y) {
        for (usize x = 0; x < 4U; ++x) {
          const usize index = y * 4U + x;
          const usize sx = std::min(bx * 4U + x, width - 1U);
          const usize sy = std::min(by * 4U + y, height - 1U);
          const usize offset = (sy * width + sx) * channels;
          source[index] = Color{{level.pixels[offset], level.pixels[offset + 1U], level.pixels[offset + 2U]}};
          const u8 alpha = channels == 4U ? level.pixels[offset + 3U] : 255U;
          alphas[index] = punchThrough ? alpha : 255U;
          inBounds[index] = bx * 4U + x < width && by * 4U + y < height;
          if (inBounds[index] && alphas[index] >= alphaThreshold) ++opaqueTexels;
          if (alphas[index] < alphaThreshold) anyTransparent = true;
        }
      }
      u8* out8 = levelOut.blocks.data() + (by * blocksX + bx) * 8U;
      if (punchThrough && anyTransparent) {
        encodePunchThroughBlock(source, alphas, alphaThreshold, inBounds, out8, squaredError, maxError);
      } else {
        encodeOpaqueBlock(source, inBounds, out8, squaredError, maxError);
      }
    }
  }
  const usize statPixels = punchThrough ? opaqueTexels : pixels;
  stats.meanSquaredError =
      statPixels == 0U ? 0.0
                       : static_cast<f64>(squaredError) / static_cast<f64>(statPixels * 3U);
  stats.maximumChannelError = static_cast<u8>(maxError);
  result = std::move(levelOut);
  return Bc1Status::Success;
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
  // x0 = x*sw/dw ... x1 = (x+1)*sw/dw, so no source texel is ever dropped and
  // even sizes reduce to the plain 2x2 box.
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

// Punch-through chain downsample: for RGBA input, RGB is averaged with the
// source alpha as weight (premultiplied box) and alpha is averaged linearly,
// both half-up over the same exact footprint. If the alpha weights sum to
// zero, RGB falls back to the unweighted box. 3-channel input (or an input
// that somehow lacks alpha) uses the plain box unchanged.
Image boxDownsamplePunchThrough(const Image& level) {
  if (level.channels != 4) return boxDownsample(level);
  Image next;
  next.width = std::max(1, level.width / 2);
  next.height = std::max(1, level.height / 2);
  next.channels = 4;
  const usize sourceWidth = static_cast<usize>(level.width), sourceHeight = static_cast<usize>(level.height);
  const usize targetWidth = static_cast<usize>(next.width), targetHeight = static_cast<usize>(next.height);
  next.pixels.resize(targetWidth * targetHeight * 4U);
  for (usize y = 0; y < targetHeight; ++y) {
    const usize y0 = y * sourceHeight / targetHeight, y1 = (y + 1U) * sourceHeight / targetHeight;
    for (usize x = 0; x < targetWidth; ++x) {
      const usize x0 = x * sourceWidth / targetWidth, x1 = (x + 1U) * sourceWidth / targetWidth;
      const unsigned int count = static_cast<unsigned int>((x1 - x0) * (y1 - y0));
      unsigned int alphaSum = 0U;
      unsigned int weightedRgb[3] = {0U, 0U, 0U};
      unsigned int plainRgb[3] = {0U, 0U, 0U};
      for (usize sy = y0; sy < y1; ++sy) {
        for (usize sx = x0; sx < x1; ++sx) {
          const u8* texel = &level.pixels[(sy * sourceWidth + sx) * 4U];
          const unsigned int weight = texel[3];
          alphaSum += weight;
          for (usize c = 0; c < 3U; ++c) {
            weightedRgb[c] += static_cast<unsigned int>(texel[c]) * weight;
            plainRgb[c] += texel[c];
          }
        }
      }
      u8* outTexel = &next.pixels[(y * targetWidth + x) * 4U];
      for (usize c = 0; c < 3U; ++c) {
        outTexel[c] = alphaSum == 0U
                          ? static_cast<u8>((plainRgb[c] + count / 2U) / count)
                          : static_cast<u8>((weightedRgb[c] + alphaSum / 2U) / alphaSum);
      }
      outTexel[3] = static_cast<u8>((alphaSum + count / 2U) / count);
    }
  }
  return next;
}

void put32(std::vector<u8>& bytes, u32 value) {
  bytes.push_back(static_cast<u8>(value & 255U));
  bytes.push_back(static_cast<u8>((value >> 8U) & 255U));
  bytes.push_back(static_cast<u8>((value >> 16U) & 255U));
  bytes.push_back(static_cast<u8>((value >> 24U) & 255U));
}

usize levelBytes(i32 width, i32 height) {
  return ((static_cast<usize>(width) + 3U) / 4U) * ((static_cast<usize>(height) + 3U) / 4U) * 8U;
}
}  // namespace

Bc1Status encodeBc1Opaque(const Image& image, const Bc1Options& options, Bc1Image& out, Bc1Quality& quality) {
  if (validateOptions(options) != Bc1Status::Success) return Bc1Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc1Status valid = validateImage(image, pixels, channels, true, Bc1Status::NotOpaque);
  if (valid != Bc1Status::Success) return valid;
  const usize blocksX = (static_cast<usize>(image.width) + 3U) / 4U;
  const usize blocksY = (static_cast<usize>(image.height) + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 8U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return Bc1Status::BudgetExceeded;
  }
  Bc1Image result;
  Bc1Quality measured{};
  const Bc1Status encoded = encodeLevel(image, false, 0U, result, measured);
  if (encoded != Bc1Status::Success) return encoded;
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError || measured.maximumChannelError > options.maxChannelError) {
    return Bc1Status::QualityRejected;
  }
  out = std::move(result);
  return Bc1Status::Success;
}

Bc1Status encodeBc1MipChain(const Image& image, const Bc1Options& options, Bc1MipChain& out,
                            Bc1Quality& quality) {
  if (validateOptions(options) != Bc1Status::Success) return Bc1Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc1Status valid = validateImage(image, pixels, channels, true, Bc1Status::NotOpaque);
  if (valid != Bc1Status::Success) return valid;
  Bc1MipChain result;
  result.width = image.width;
  result.height = image.height;
  Bc1Quality baseQuality{};
  try {
    Image level = image;
    usize totalBytes = 0U;
    bool first = true;
    while (true) {
      totalBytes += levelBytes(level.width, level.height);
      if (totalBytes > options.maxOutputBytes) {
        return Bc1Status::BudgetExceeded;
      }
      Bc1Image encodedLevel;
      Bc1Quality measured{};
      const Bc1Status encoded = encodeLevel(level, false, 0U, encodedLevel, measured);
      if (encoded != Bc1Status::Success) return encoded;
      if (measured.meanSquaredError > options.maxMeanSquaredError ||
          measured.maximumChannelError > options.maxChannelError) {
        quality = measured;
        return Bc1Status::QualityRejected;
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
    return Bc1Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Bc1Status::AllocationFailure;
  }
  quality = baseQuality;
  out = std::move(result);
  return Bc1Status::Success;
}

Bc1Status encodeBc1PunchThrough(const Image& image, const Bc1Options& options, u8 alphaThreshold,
                                Bc1Image& out, Bc1Quality& quality) {
  if (validateOptions(options) != Bc1Status::Success) return Bc1Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc1Status valid = validateImage(image, pixels, channels, false, Bc1Status::NotOpaque);
  if (valid != Bc1Status::Success) return valid;
  const usize blocksX = (static_cast<usize>(image.width) + 3U) / 4U;
  const usize blocksY = (static_cast<usize>(image.height) + 3U) / 4U;
  const usize compressedBytes = blocksX * blocksY * 8U;
  if (compressedBytes > options.maxOutputBytes || compressedBytes > out.blocks.max_size()) {
    return Bc1Status::BudgetExceeded;
  }
  Bc1Image result;
  Bc1Quality measured{};
  const Bc1Status encoded = encodeLevel(image, true, alphaThreshold, result, measured);
  if (encoded != Bc1Status::Success) return encoded;
  quality = measured;
  if (measured.meanSquaredError > options.maxMeanSquaredError || measured.maximumChannelError > options.maxChannelError) {
    return Bc1Status::QualityRejected;
  }
  out = std::move(result);
  return Bc1Status::Success;
}

Bc1Status encodeBc1PunchThroughMipChain(const Image& image, const Bc1Options& options,
                                        u8 alphaThreshold, Bc1MipChain& out, Bc1Quality& quality) {
  if (validateOptions(options) != Bc1Status::Success) return Bc1Status::InvalidInput;
  usize pixels = 0U, channels = 0U;
  const Bc1Status valid = validateImage(image, pixels, channels, false, Bc1Status::NotOpaque);
  if (valid != Bc1Status::Success) return valid;
  Bc1MipChain result;
  result.width = image.width;
  result.height = image.height;
  Bc1Quality baseQuality{};
  try {
    Image level = image;
    usize totalBytes = 0U;
    bool first = true;
    while (true) {
      totalBytes += levelBytes(level.width, level.height);
      if (totalBytes > options.maxOutputBytes) {
        return Bc1Status::BudgetExceeded;
      }
      Bc1Image encodedLevel;
      Bc1Quality measured{};
      const Bc1Status encoded = encodeLevel(level, true, alphaThreshold, encodedLevel, measured);
      if (encoded != Bc1Status::Success) return encoded;
      if (measured.meanSquaredError > options.maxMeanSquaredError ||
          measured.maximumChannelError > options.maxChannelError) {
        quality = measured;
        return Bc1Status::QualityRejected;
      }
      if (first) {
        baseQuality = measured;
        first = false;
      }
      result.levels.push_back(std::move(encodedLevel));
      if (level.width <= 1 && level.height <= 1) break;
      level = boxDownsamplePunchThrough(level);
    }
  } catch (const std::bad_alloc&) {
    return Bc1Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Bc1Status::AllocationFailure;
  }
  quality = baseQuality;
  out = std::move(result);
  return Bc1Status::Success;
}

Bc1Status writeBc1Dds(const Bc1MipChain& chain, std::vector<u8>& bytes, usize maxBytes) {
  if (chain.width <= 0 || chain.height <= 0 || chain.width > 8192 || chain.height > 8192 ||
      chain.levels.empty())
    return Bc1Status::InvalidInput;
  i32 expectedWidth = chain.width, expectedHeight = chain.height;
  usize totalBytes = 128U;
  for (const Bc1Image& level : chain.levels) {
    if (level.width != expectedWidth || level.height != expectedHeight) return Bc1Status::InvalidInput;
    if (level.blocks.size() != levelBytes(level.width, level.height)) return Bc1Status::InvalidInput;
    totalBytes += level.blocks.size();
    expectedWidth = std::max(1, expectedWidth / 2);
    expectedHeight = std::max(1, expectedHeight / 2);
  }
  if (chain.levels.size() > 1U && (expectedWidth != 1 || expectedHeight != 1))
    return Bc1Status::InvalidInput;  // chain must continue down to 1x1
  if (totalBytes > maxBytes) return Bc1Status::BudgetExceeded;
  std::vector<u8> result;
  try {
    result.reserve(totalBytes);
  } catch (const std::bad_alloc&) {
    return Bc1Status::AllocationFailure;
  } catch (const std::length_error&) {
    return Bc1Status::AllocationFailure;
  }
  const u32 mipCount = static_cast<u32>(chain.levels.size());
  result.push_back('D'); result.push_back('D'); result.push_back('S'); result.push_back(' ');
  put32(result, 124U);
  put32(result, 0x1U | 0x2U | 0x4U | 0x1000U | 0x80000U | (mipCount > 1U ? 0x20000U : 0U));
  put32(result, static_cast<u32>(chain.height));
  put32(result, static_cast<u32>(chain.width));
  put32(result, static_cast<u32>(chain.levels[0].blocks.size()));
  put32(result, 0U);  // depth
  put32(result, mipCount);
  for (int i = 0; i < 11; ++i) put32(result, 0U);  // reserved
  put32(result, 32U);  // pixel format size
  put32(result, 4U);   // DDPF_FOURCC
  put32(result, 0x31545844U);  // 'DXT1'
  for (int i = 0; i < 5; ++i) put32(result, 0U);
  put32(result, 0x1000U | (mipCount > 1U ? 0x8U | 0x400000U : 0U));  // caps
  for (int i = 0; i < 4; ++i) put32(result, 0U);  // caps2-4, reserved
  for (const Bc1Image& level : chain.levels) {
    result.insert(result.end(), level.blocks.begin(), level.blocks.end());
  }
  bytes = std::move(result);
  return Bc1Status::Success;
}

}  // namespace kimia
