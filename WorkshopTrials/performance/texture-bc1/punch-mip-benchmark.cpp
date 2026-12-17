// Punch-through mip chain benchmark: 1024x1024 RGBA with a large transparent
// hole, encoded to a full BC1 punch-through chain. Reports encode time, level
// sizes, per-level transparency classification, and the DDS byte total.
#include <kimia/Bc1.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
kimia::Image makeRing(int size) {
  kimia::Image image;
  image.width = size;
  image.height = size;
  image.channels = 4;
  const double center = (size - 1) * 0.5;
  const double outer = size * 0.42, inner = size * 0.22;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const double dx = x - center, dy = y - center;
      const double radius = std::sqrt(dx * dx + dy * dy);
      const bool transparent = radius < inner || radius > outer;
      image.pixels.push_back(static_cast<kimia::u8>((x * 251 + y * 13) % 256));
      image.pixels.push_back(static_cast<kimia::u8>((y * 199 + x * 7) % 256));
      image.pixels.push_back(static_cast<kimia::u8>((x * 29 + y * 223) % 256));
      image.pixels.push_back(transparent ? 0U : 255U);
    }
  }
  return image;
}
}

int main() {
  const auto source = makeRing(1024);
  kimia::Bc1Options options;
  options.maxMeanSquaredError = 65025.0;  // measure, do not gate
  options.maxChannelError = 255U;
  kimia::Bc1MipChain chain;
  kimia::Bc1Quality quality;
  std::vector<double> times;
  for (int sample = -2; sample < 12; ++sample) {
    kimia::Bc1MipChain frame;
    kimia::Bc1Quality frameQuality;
    const auto begin = std::chrono::steady_clock::now();
    const auto status = kimia::encodeBc1PunchThroughMipChain(source, options, 128U, frame, frameQuality);
    const auto end = std::chrono::steady_clock::now();
    if (status != kimia::Bc1Status::Success) return 1;
    if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    if (sample == -1) {
      chain = std::move(frame);
      quality = frameQuality;
    }
  }
  std::sort(times.begin(), times.end());
  std::printf("punch-through mip chain 1024x1024: median %.3f ms max %.3f ms (%zu levels)\n",
              (times[5] + times[6]) / 2.0, times.back(), chain.levels.size());
  std::printf("base quality: mse %.3f max channel %u\n", quality.meanSquaredError,
              static_cast<unsigned>(quality.maximumChannelError));
  std::size_t payload = 0U;
  for (std::size_t i = 0; i < chain.levels.size(); ++i) {
    const auto& level = chain.levels[i];
    payload += level.blocks.size();
    std::size_t transparentBlocks = 0U;
    for (std::size_t b = 0; b < level.blocks.size(); b += 8U) {
      const unsigned e0 = level.blocks[b] | (static_cast<unsigned>(level.blocks[b + 1U]) << 8U);
      const unsigned e1 = level.blocks[b + 2U] | (static_cast<unsigned>(level.blocks[b + 3U]) << 8U);
      if (e0 <= e1) ++transparentBlocks;  // punch-through mode
    }
    std::printf("level %2zu: %dx%d %6zu bytes %4zu punch-through blocks\n", i, level.width, level.height,
                level.blocks.size(), transparentBlocks);
  }
  std::vector<kimia::u8> dds;
  if (kimia::writeBc1Dds(chain, dds) != kimia::Bc1Status::Success) return 2;
  std::printf("payload %zu bytes; DDS file %zu bytes (header 128)\n", payload, dds.size());
  return 0;
}
