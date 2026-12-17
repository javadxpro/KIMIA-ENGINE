// FrameGeneration benchmark. Prints plain text; the runner saves two runs.
// Build/run: see WorkshopTrials/performance/frame-generation/REPORT.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <string>
#include <vector>

#include <kimia/FrameGeneration.h>
#include <kimia/Image.h>

using Clock = std::chrono::steady_clock;

namespace {

kimia::Image makeScene(int width, int height, unsigned seed) {
  kimia::Image image;
  image.width = width;
  image.height = height;
  image.channels = 3;
  image.pixels.resize((kimia::usize)width * (kimia::usize)height * 3u);
  unsigned state = seed ? seed : 1u;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      kimia::u8* pixel = image.at(x, y);
      pixel[0] = (kimia::u8)((x * 255) / (width > 1 ? width - 1 : 1));
      pixel[1] = (kimia::u8)((y * 255) / (height > 1 ? height - 1 : 1));
      state = state * 1664525u + 1013904223u;
      pixel[2] = (kimia::u8)((state >> 24) & 31u);
    }
  }
  return image;
}

kimia::Image shifted(const kimia::Image& source, int shift) {
  kimia::Image image = source;
  for (int y = 0; y < source.height; ++y) {
    for (int x = 0; x < source.width; ++x) {
      kimia::u8* dst = image.at(x, y);
      if (x >= shift) {
        const kimia::u8* src = source.at(x - shift, y);
        for (int c = 0; c < source.channels; ++c) dst[c] = src[c];
      } else {
        for (int c = 0; c < source.channels; ++c) dst[c] = 0;
      }
    }
  }
  return image;
}

double benchOnce(const kimia::Image& a, const kimia::Image& b,
                 const kimia::FrameGenOptions& options) {
  kimia::Image out;
  std::string error;
  const auto begin = Clock::now();
  const bool ok = kimia::generateFrame(a, b, options, (kimia::usize)1 << 30, out, error);
  const auto end = Clock::now();
  if (!ok) {
    fprintf(stderr, "generateFrame failed: %s\n", error.c_str());
    exit(1);
  }
  return std::chrono::duration<double, std::milli>(end - begin).count();
}

}  // namespace

int main() {
  printf("FrameGeneration benchmark (steady_clock, single run per row)\n");
  struct Scenario {
    const char* name;
    int width;
    int height;
    kimia::FrameGenOptions options;
  };
  kimia::FrameGenOptions motion;
  motion.position = 0.5f;
  motion.blockSize = 8;
  motion.searchRadius = 8;
  kimia::FrameGenOptions lerp;
  lerp.mode = kimia::FrameGenOptions::Mode::Lerp;
  lerp.position = 0.5f;
  kimia::FrameGenOptions motionSmall;
  motionSmall.position = 0.5f;
  motionSmall.blockSize = 8;
  motionSmall.searchRadius = 4;
  const Scenario scenarios[] = {
      {"motion r=8  256x256", 256, 256, motion},
      {"motion r=8  512x288", 512, 288, motion},
      {"motion r=8  512x288 (repeat)", 512, 288, motion},
      {"motion r=4  640x360", 640, 360, motionSmall},
      {"lerp        512x288", 512, 288, lerp},
      {"lerp       1280x720", 1280, 720, lerp},
  };
  for (const Scenario& scenario : scenarios) {
    const kimia::Image a = makeScene(scenario.width, scenario.height, 3u);
    const kimia::Image b = shifted(a, 3);
    const double ms = benchOnce(a, b, scenario.options);
    printf("%-30s %8.2f ms\n", scenario.name, ms);
  }
  return 0;
}
