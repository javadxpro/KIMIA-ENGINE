// EdgeSmooth benchmark. Prints plain text; the runner saves two runs.
// Build/run: see WorkshopTrials/performance/edge-smoothing/REPORT.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <string>
#include <vector>

#include <kimia/EdgeSmooth.h>
#include <kimia/Image.h>

using Clock = std::chrono::steady_clock;

namespace {

kimia::Image makeScene(int width, int height, int channels, unsigned seed) {
  kimia::Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.resize((kimia::usize)width * (kimia::usize)height *
                      (kimia::usize)channels);
  unsigned state = seed ? seed : 1u;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      kimia::u8* pixel = image.at(x, y);
      // Diagonal bands -> plenty of edges to detect and soften.
      const int band = (x + 2 * y) & 31;
      pixel[0] = (kimia::u8)(band * 8);
      pixel[1] = (kimia::u8)((x * 255) / (width > 1 ? width - 1 : 1));
      pixel[2] = (kimia::u8)((y * 255) / (height > 1 ? height - 1 : 1));
      if (channels == 4) {
        state = state * 1664525u + 1013904223u;
        pixel[3] = (kimia::u8)((state >> 24) & 255u);
      }
    }
  }
  return image;
}

double benchOnce(const kimia::Image& input,
                 const kimia::EdgeSmoothOptions& options) {
  kimia::Image out;
  std::string error;
  const auto begin = Clock::now();
  const bool ok = kimia::smoothEdges(input, options, (kimia::usize)1 << 30, out, error);
  const auto end = Clock::now();
  if (!ok) {
    fprintf(stderr, "smoothEdges failed: %s\n", error.c_str());
    exit(1);
  }
  return std::chrono::duration<double, std::milli>(end - begin).count();
}

}  // namespace

int main() {
  printf("EdgeSmooth benchmark (steady_clock, single run per row)\n");
  kimia::EdgeSmoothOptions options;
  struct Scenario {
    const char* name;
    int width;
    int height;
    int channels;
  };
  const Scenario scenarios[] = {
      {"512x512 RGB", 512, 512, 3},
      {"1280x720 RGB", 1280, 720, 3},
      {"1280x720 RGBA", 1280, 720, 4},
      {"1920x1080 RGB", 1920, 1080, 3},
  };
  for (const Scenario& scenario : scenarios) {
    const kimia::Image input =
        makeScene(scenario.width, scenario.height, scenario.channels, 5u);
    const double ms = benchOnce(input, options);
    printf("%-18s %8.2f ms\n", scenario.name, ms);
  }
  return 0;
}
