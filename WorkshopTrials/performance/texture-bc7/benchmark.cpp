// BC7 RGB/RGBA encoder benchmark (modes 1, 4, 5, 6 best-of per block):
// 512x512 synthetic texture with color clusters and gradients, single level
// and full mip chain, plus one worst-case 1024x1024 pure-noise encode and a
// small RGBA run. Reports encode time, quality statistics and the emitted
// block-mode distribution. Encode time is CPU time of the quality-driven
// best-of search (see the report for honest scope notes).
#include <kimia/Bc7.h>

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
  image.channels = channels;
  image.pixels.resize(static_cast<std::size_t>(size * size * channels));
  unsigned state = 0x12345678U;
  for (auto& p : image.pixels) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    p = static_cast<kimia::u8>(state & 0xFFU);
  }
  return image;
}

// 1 warm-up run + 3 timed runs; median of the 3 (the BC7 best-of encoder is
// CPU-heavy, so the sample count is smaller than the ETC2 benchmark's).
template <typename Encode>
double medianOf(Encode encode, kimia::Bc7Quality& qualityOut) {
  std::vector<double> times;
  for (int sample = -1; sample < 3; ++sample) {
    kimia::Bc7Quality quality;
    const auto begin = std::chrono::steady_clock::now();
    const bool ok = encode(quality);
    const auto end = std::chrono::steady_clock::now();
    if (!ok) return -1.0;
    if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    if (sample == -1) qualityOut = quality;
  }
  std::sort(times.begin(), times.end());
  return times[1];
}

void reportModes(const kimia::Bc7Image& image, const char* label) {
  std::size_t counts[9] = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
  for (std::size_t b = 0; b < image.blocks.size(); b += 16U) {
    int mode = 0;
    while (mode < 8 && ((image.blocks[b] >> mode) & 1U) == 0U) ++mode;
    ++counts[mode];
  }
  std::printf("%s blocks (of %zu): mode1 %zu, mode4 %zu, mode5 %zu, mode6 %zu (reserved %zu)\n",
              label, image.blocks.size() / 16U, counts[1], counts[4], counts[5], counts[6],
              counts[8]);
}
}  // namespace

int main() {
  const auto source = makeScene(512);
  kimia::Bc7Options options;
  options.maxMeanSquaredError = 65025.0;  // measure, do not gate
  options.maxChannelError = 255U;

  kimia::Bc7Image single;
  kimia::Bc7Quality singleQuality;
  const double singleMedian = medianOf(
      [&](kimia::Bc7Quality& quality) {
        return kimia::encodeBc7Rgb(source, options, single, quality) == kimia::Bc7Status::Success;
      },
      singleQuality);
  if (singleMedian < 0.0) return 1;
  std::printf("single level 512x512: median %.3f ms  mse %.3f  max channel %u\n", singleMedian,
              singleQuality.meanSquaredError,
              static_cast<unsigned>(singleQuality.maximumChannelError));
  reportModes(single, "scene");

  kimia::Bc7MipChain chain;
  kimia::Bc7Quality chainQuality;
  const double chainMedian = medianOf(
      [&](kimia::Bc7Quality& quality) {
        return kimia::encodeBc7RgbMipChain(source, options, chain, quality) ==
               kimia::Bc7Status::Success;
      },
      chainQuality);
  if (chainMedian < 0.0) return 2;
  std::size_t payload = 0U;
  for (std::size_t i = 0; i < chain.levels.size(); ++i) {
    payload += chain.levels[i].blocks.size();
    std::printf("level %2zu: %dx%d %6zu bytes\n", i, chain.levels[i].width, chain.levels[i].height,
                chain.levels[i].blocks.size());
  }
  std::printf("mip chain: median %.3f ms  base mse %.3f  payload %zu bytes (%zu levels)\n",
              chainMedian, chainQuality.meanSquaredError, payload, chain.levels.size());

  // RGBA: small scene exercising alpha ramps through modes 4/5/6.
  kimia::Image rgba = makeNoise(256, 4);
  for (int y = 0; y < 256; ++y) {
    for (int x = 0; x < 256; ++x) {
      kimia::u8* p = rgba.at(x, y);
      p[3] = static_cast<kimia::u8>((x + y) & 0xFF);
    }
  }
  kimia::Bc7Image rgbaOut;
  kimia::Bc7Quality rgbaQuality;
  const double rgbaMedian = medianOf(
      [&](kimia::Bc7Quality& quality) {
        return kimia::encodeBc7Rgba(rgba, options, rgbaOut, quality) == kimia::Bc7Status::Success;
      },
      rgbaQuality);
  if (rgbaMedian < 0.0) return 3;
  std::printf("rgba 256x256: median %.3f ms  mse %.3f  max channel %u\n", rgbaMedian,
              rgbaQuality.meanSquaredError, static_cast<unsigned>(rgbaQuality.maximumChannelError));
  reportModes(rgbaOut, "rgba");

  // Worst case: 1024x1024 pure noise (every block is lossy, so every block
  // takes the full best-of path). One timed run.
  const auto noise = makeNoise(1024, 3);
  kimia::Bc7Image noiseOut;
  kimia::Bc7Quality noiseQuality;
  const auto begin = std::chrono::steady_clock::now();
  const bool ok =
      kimia::encodeBc7Rgb(noise, options, noiseOut, noiseQuality) == kimia::Bc7Status::Success;
  const auto end = std::chrono::steady_clock::now();
  if (!ok) return 4;
  std::printf("noise 1024x1024: single run %.3f ms  mse %.3f  max channel %u\n",
              std::chrono::duration<double, std::milli>(end - begin).count(),
              noiseQuality.meanSquaredError,
              static_cast<unsigned>(noiseQuality.maximumChannelError));
  reportModes(noiseOut, "noise");
  return 0;
}
