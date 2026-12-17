// ETC2 RGB encoder benchmark (all five modes: individual, differential, T,
// H, planar): 1024x1024 synthetic texture with color clusters and gradients,
// single level and full mip chain. Reports encode time, quality statistics,
// and block-mode distribution.
#include <kimia/Etc2.h>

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

template <typename Encode>
double medianOf(Encode encode, kimia::Etc2Quality& qualityOut) {
  std::vector<double> times;
  for (int sample = -2; sample < 12; ++sample) {
    kimia::Etc2Quality quality;
    const auto begin = std::chrono::steady_clock::now();
    const bool ok = encode(quality);
    const auto end = std::chrono::steady_clock::now();
    if (!ok) return -1.0;
    if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    if (sample == -1) qualityOut = quality;
  }
  std::sort(times.begin(), times.end());
  return (times[5] + times[6]) / 2.0;
}
}

int main() {
  const auto source = makeScene(1024);
  kimia::Etc2Options options;
  options.maxMeanSquaredError = 65025.0;  // measure, do not gate
  options.maxChannelError = 255U;

  kimia::Etc2Image single;
  kimia::Etc2Quality singleQuality;
  const double singleMedian = medianOf(
      [&](kimia::Etc2Quality& quality) {
        return kimia::encodeEtc2Rgb(source, options, single, quality) == kimia::Etc2Status::Success;
      },
      singleQuality);
  if (singleMedian < 0.0) return 1;
  // Classify each block with the ETC2 dispatch rule: diffbit clear ->
  // individual; otherwise T/H/planar by sign-extension overflow of R/G/B,
  // else a defined differential block.
  auto overflows = [](int hi) {
    const int sign = (hi & 7) >= 4 ? (hi & 7) - 8 : (hi & 7);
    const int s = (hi >> 3) + sign;
    return s < 0 || s > 31;
  };
  std::size_t counts[5] = {0U, 0U, 0U, 0U, 0U};  // individual, differential, T, H, planar
  for (std::size_t b = 0; b < single.blocks.size(); b += 8U) {
    const unsigned char* q = &single.blocks[b];
    int mode = 0;
    if ((q[3] & 2U) != 0U) {
      if (overflows(q[0])) mode = 2;
      else if (overflows(q[1])) mode = 3;
      else if (overflows(q[2])) mode = 4;
      else mode = 1;
    }
    ++counts[mode];
  }
  std::printf("single level 1024x1024: median %.3f ms  mse %.3f  max channel %u\n", singleMedian,
              singleQuality.meanSquaredError, static_cast<unsigned>(singleQuality.maximumChannelError));
  std::printf("blocks (of %zu): individual %zu, differential %zu, T %zu, H %zu, planar %zu\n",
              single.blocks.size() / 8U, counts[0], counts[1], counts[2], counts[3], counts[4]);

  kimia::Etc2MipChain chain;
  kimia::Etc2Quality chainQuality;
  const double chainMedian = medianOf(
      [&](kimia::Etc2Quality& quality) {
        return kimia::encodeEtc2RgbMipChain(source, options, chain, quality) ==
               kimia::Etc2Status::Success;
      },
      chainQuality);
  if (chainMedian < 0.0) return 2;
  std::size_t payload = 0U;
  for (std::size_t i = 0; i < chain.levels.size(); ++i) {
    payload += chain.levels[i].blocks.size();
    std::printf("level %2zu: %dx%d %6zu bytes\n", i, chain.levels[i].width, chain.levels[i].height,
                chain.levels[i].blocks.size());
  }
  std::printf("mip chain: median %.3f ms  base mse %.3f  payload %zu bytes (%zu levels)\n", chainMedian,
              chainQuality.meanSquaredError, payload, chain.levels.size());
  return 0;
}
