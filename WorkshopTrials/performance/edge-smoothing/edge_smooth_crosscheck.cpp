// EdgeSmooth crosscheck driver. Reads case directories produced by
// Tools/edge_smooth_crosscheck.py (A.raw, options.txt, expected.raw), runs
// kimia::smoothEdges and byte-compares the raw output with expected.raw.
//
// Build/run: see WorkshopTrials/performance/edge-smoothing/REPORT.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <kimia/EdgeSmooth.h>
#include <kimia/Image.h>

namespace {

bool readRaw(const std::string& path, std::vector<unsigned char>& bytes) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  bytes.assign(std::istreambuf_iterator<char>(file),
               std::istreambuf_iterator<char>());
  return true;
}

bool readCaseOptions(const std::string& path, kimia::EdgeSmoothOptions& options,
                     int& width, int& height, int& channels) {
  FILE* file = fopen(path.c_str(), "rb");
  if (!file) return false;
  char line[64];
  bool ok = true;
  while (fgets(line, sizeof(line), file)) {
    char key[32];
    char value[32];
    if (strncmp(line, "size ", 5) == 0) {
      if (sscanf(line + 5, "%d %d %d", &width, &height, &channels) != 3) ok = false;
      continue;
    }
    if (sscanf(line, "%31s %31s", key, value) != 2) continue;
    if (strcmp(key, "strength") == 0) {
      options.strength = strtof(value, nullptr);
    } else if (strcmp(key, "threshold") == 0) {
      options.lumaThreshold = (unsigned char)strtol(value, nullptr, 10);
    }
  }
  fclose(file);
  return ok;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s <caseDir> [caseDir...]\n", argv[0]);
    return 2;
  }

  int compared = 0;
  int matched = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string dir = argv[i];
    kimia::EdgeSmoothOptions options;
    int width = 0, height = 0, channels = 0;
    if (!readCaseOptions(dir + "/options.txt", options, width, height, channels)) {
      fprintf(stderr, "%s: bad options.txt\n", dir.c_str());
      return 1;
    }
    std::vector<unsigned char> rawA, expected;
    if (!readRaw(dir + "/A.raw", rawA) || !readRaw(dir + "/expected.raw", expected)) {
      fprintf(stderr, "%s: missing raw files\n", dir.c_str());
      return 1;
    }
    const kimia::usize bytes = (kimia::usize)width * (kimia::usize)height *
                               (kimia::usize)channels;
    if (rawA.size() != bytes) {
      fprintf(stderr, "%s: raw size mismatch\n", dir.c_str());
      return 1;
    }
    kimia::Image input;
    input.width = width;
    input.height = height;
    input.channels = channels;
    input.pixels.assign(rawA.begin(), rawA.end());

    kimia::Image out;
    std::string error;
    if (!kimia::smoothEdges(input, options, (kimia::usize)1 << 30, out, error)) {
      fprintf(stderr, "%s: smoothEdges failed: %s\n", dir.c_str(), error.c_str());
      return 1;
    }
    std::vector<unsigned char> result(out.pixels.begin(), out.pixels.end());
    FILE* dump = fopen((dir + "/result.raw").c_str(), "wb");
    if (dump) {
      if (!result.empty()) fwrite(result.data(), 1, result.size(), dump);
      fclose(dump);
    }

    ++compared;
    if (result == expected) {
      ++matched;
      printf("%s: MATCH %dx%d strength=%.3f thr=%u bytes=%zu\n", dir.c_str(),
             out.width, out.height, (double)options.strength,
             (unsigned)options.lumaThreshold, result.size());
    } else {
      size_t first = 0;
      const size_t limit = std::min(result.size(), expected.size());
      while (first < limit && result[first] == expected[first]) ++first;
      printf("%s: MISMATCH bytes result=%zu expected=%zu first=%zu\n", dir.c_str(),
             result.size(), expected.size(), first);
    }
  }
  printf("CROSSCHECK-%s %d/%d cases\n", matched == compared ? "MATCH" : "MISMATCH",
         matched, compared);
  return matched == compared ? 0 : 1;
}
