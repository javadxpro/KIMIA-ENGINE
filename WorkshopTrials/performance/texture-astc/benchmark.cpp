// ASTC 4x4 LDR RGB/RGBA encoder benchmark (single partition best-of):
// 512x512 synthetic texture with color clusters and gradients, single level
// and full mip chain, plus one worst-case 1024x1024 pure-noise encode, a
// small RGBA run and a decode-throughput case. Reports encode time, quality
// statistics and the emitted block-kind distribution. Encode time is CPU time
// of the quality-driven best-of search (see the report for honest scope
// notes: CPU only, no GPU/Android hardware).
#include <kimia/Astc.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace {
kimia::Image makeScene(int size) {
  kimia::Image image;
  image.width = size;
  image.height = size;
  image.channels = 3;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const double u = static_cast<double>(x) / size, v = static_cast<double>(y) / size;
      unsigned r, g, b;
      if (u < 0.5 && v < 0.5) {
        r = static_cast<unsigned>(40 + 200 * u);  // gradient
        g = static_cast<unsigned>(30 + 180 * v);
        b = 90U;
      } else if (u >= 0.5 && v < 0.5) {
        r = (x / 8 + y / 8) % 2 == 0 ? 235U : 30U;  // clustered checker
        g = (x / 8 + y / 8) % 2 == 0 ? 40U : 210U;
        b = 120U;
      } else if (u < 0.5) {
        r = static_cast<unsigned>((x * 29 + y * 7) % 256);  // noise
        g = static_cast<unsigned>((x * 13 + y * 91) % 256);
        b = static_cast<unsigned>((x * 77 + y * 31) % 256);
      } else {
        r = 200U;  // constant field
        g = 160U;
        b = 90U;
      }
      image.pixels.push_back(static_cast<kimia::u8>(r));
      image.pixels.push_back(static_cast<kimia::u8>(g));
      image.pixels.push_back(static_cast<kimia::u8>(b));
    }
  }
  return image;
}

kimia::Image makeNoise(int size, int channels) {
  kimia::Image image;
  image.width = size;
  image.height = size;
  image.channels = static_cast<kimia::u8>(channels);
  image.pixels.resize(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) *
                      static_cast<std::size_t>(channels));
  unsigned state = 0x12345678U;
  for (auto& p : image.pixels) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    p = static_cast<kimia::u8>(state & 0xFFU);
  }
  return image;
}

kimia::Image makeRgbaScene(int size) {
  kimia::Image image = makeScene(size);
  image.channels = 4;
  std::vector<kimia::u8> rgba;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const kimia::u8* p = &image.pixels[(static_cast<std::size_t>(y) * size +
                                          static_cast<std::size_t>(x)) * 3U];
      rgba.push_back(p[0]);
      rgba.push_back(p[1]);
      rgba.push_back(p[2]);
      rgba.push_back(static_cast<kimia::u8>((x * 255) / std::max(1, size - 1)));
    }
  }
  image.pixels = std::move(rgba);
  return image;
}

// 1 warm-up run + 3 timed runs; median of the 3.
template <typename Encode>
double medianOf(Encode encode, kimia::AstcQuality& qualityOut) {
  std::vector<double> times;
  for (int sample = -1; sample < 3; ++sample) {
    kimia::AstcQuality quality;
    const auto begin = std::chrono::steady_clock::now();
    const bool ok = encode(quality);
    const auto end = std::chrono::steady_clock::now();
    if (!ok) return -1.0;
    if (sample >= 0) {
      times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    if (sample == -1) qualityOut = quality;
  }
  std::sort(times.begin(), times.end());
  return times[1];
}

void reportBlocks(const kimia::AstcImage& image) {
  std::size_t voidExtent = 0, other = 0;
  for (std::size_t b = 0; b + 16 <= image.blocks.size(); b += 16) {
    // Void extent: bits[8:0] == 0x1FC (the engine's decoder path).
    const kimia::u32 lo = image.blocks[b] | (image.blocks[b + 1] << 8) |
                          (image.blocks[b + 2] << 16) | (image.blocks[b + 3] << 24);
    if ((lo & 0x1FFU) == 0x1FCU) {
      ++voidExtent;
    } else {
      ++other;
    }
  }
  std::printf("blocks (of %zu): void-extent %zu, weighted %zu\n",
              image.blocks.size() / 16U, voidExtent, other);
}
}  // namespace

int main() {
  kimia::AstcOptions gate;
  gate.maxMeanSquaredError = 1e9;  // measure; do not gate
  gate.maxChannelError = 255;
  gate.maxOutputBytes = 256ULL * 1024ULL * 1024ULL;

  const kimia::Image scene = makeScene(512);
  kimia::AstcImage out;
  kimia::AstcQuality quality;
  const double singleMedian = medianOf(
      [&](kimia::AstcQuality& q) {
        return kimia::encodeAstcRgb(scene, gate, out, q) == kimia::AstcStatus::Success;
      },
      quality);
  std::printf("single level 512x512: median %.3f ms  mse %.3f  max channel %u\n", singleMedian,
              quality.meanSquaredError,
              static_cast<unsigned>(quality.maximumChannelError));
  reportBlocks(out);

  std::vector<kimia::AstcImage> chain;
  kimia::AstcQuality chainQuality;
  const double chainMedian = medianOf(
      [&](kimia::AstcQuality& q) {
        chain.clear();
        return kimia::encodeAstcRgbMipChain(scene, gate, chain, q) == kimia::AstcStatus::Success;
      },
      chainQuality);
  std::size_t payload = 0;
  for (const auto& level : chain) payload += level.blocks.size();
  for (std::size_t i = 0; i < chain.size(); ++i) {
    std::printf("level %2zu: %dx%d %6zu bytes\n", i, chain[i].width, chain[i].height,
                chain[i].blocks.size());
  }
  std::printf("mip chain: median %.3f ms  base mse %.3f  payload %zu bytes (%zu levels)\n",
              chainMedian, chainQuality.meanSquaredError, payload, chain.size());

  const kimia::Image rgba = makeRgbaScene(256);
  kimia::AstcImage rgbaOut;
  kimia::AstcQuality rgbaQuality;
  const double rgbaMedian = medianOf(
      [&](kimia::AstcQuality& q) {
        return kimia::encodeAstcRgba(rgba, gate, rgbaOut, q) == kimia::AstcStatus::Success;
      },
      rgbaQuality);
  std::printf("rgba 256x256: median %.3f ms  mse %.3f  max channel %u\n", rgbaMedian,
              rgbaQuality.meanSquaredError,
              static_cast<unsigned>(rgbaQuality.maximumChannelError));

  const kimia::Image noise = makeNoise(1024, 3);
  kimia::AstcImage noiseOut;
  kimia::AstcQuality noiseQuality;
  const auto begin = std::chrono::steady_clock::now();
  const bool noiseOk = kimia::encodeAstcRgb(noise, gate, noiseOut, noiseQuality) ==
                       kimia::AstcStatus::Success;
  const auto end = std::chrono::steady_clock::now();
  const double noiseMs = std::chrono::duration<double, std::milli>(end - begin).count();
  std::printf("noise 1024x1024: single run %.3f ms  mse %.3f  max channel %u (%s)\n", noiseMs,
              noiseQuality.meanSquaredError,
              static_cast<unsigned>(noiseQuality.maximumChannelError),
              noiseOk ? "ok" : "FAILED");

  // Decode throughput on the encoded 512x512 scene (CPU decode path).
  {
    std::vector<kimia::u8> pixels(64);
    const auto decodeBegin = std::chrono::steady_clock::now();
    long long decodedBlocks = 0;
    for (int rep = 0; rep < 4; ++rep) {
      for (std::size_t b = 0; b + 16 <= out.blocks.size(); b += 16) {
        kimia::decodeAstcBlock(&out.blocks[b], pixels.data());
        ++decodedBlocks;
      }
    }
    const auto decodeEnd = std::chrono::steady_clock::now();
    const double decodeMs = std::chrono::duration<double, std::milli>(decodeEnd - decodeBegin).count();
    std::printf("decode 512x512 x4: %.3f ms total, %.4f ms per block (%lld blocks)\n", decodeMs,
                decodeMs / static_cast<double>(decodedBlocks), decodedBlocks);
  }
  return 0;
}
