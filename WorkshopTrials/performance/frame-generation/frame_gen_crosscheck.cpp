// FrameGeneration crosscheck driver. Reads case directories produced by
// Tools/frame_gen_crosscheck.py (A.raw, B.raw, options.txt, expected.raw),
// runs kimia::generateFrame and byte-compares the raw output with expected.raw.
//
// Build/run: see WorkshopTrials/performance/frame-generation/REPORT.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <kimia/FrameGeneration.h>
#include <kimia/Image.h>

namespace {

bool readRaw(const std::string& path, std::vector<unsigned char>& bytes) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  bytes.assign(std::istreambuf_iterator<char>(file),
               std::istreambuf_iterator<char>());
  return true;
}

bool readCaseOptions(const std::string& path, kimia::FrameGenOptions& options,
                     std::string& mode, int& width, int& height, int& channels) {
  FILE* file = fopen(path.c_str(), "rb");
  if (!file) return false;
  char line[64];
  bool ok = true;
  while (fgets(line, sizeof(line), file)) {
    char key[32];
    char value[32];
    if (sscanf(line, "%31s %31s", key, value) != 2) {
      // "size W H C" needs three values.
    }
    if (strncmp(line, "size ", 5) == 0) {
      if (sscanf(line + 5, "%d %d %d", &width, &height, &channels) != 3) ok = false;
      continue;
    }
    if (strcmp(key, "mode") == 0) {
      mode = value;
      if (mode == "motion") {
        options.mode = kimia::FrameGenOptions::Mode::MotionCompensated;
      } else if (mode == "lerp") {
        options.mode = kimia::FrameGenOptions::Mode::Lerp;
      } else {
        ok = false;
      }
    } else if (strcmp(key, "position") == 0) {
      options.position = strtof(value, nullptr);
    } else if (strcmp(key, "block") == 0) {
      options.blockSize = (int)strtol(value, nullptr, 10);
    } else if (strcmp(key, "radius") == 0) {
      options.searchRadius = (int)strtol(value, nullptr, 10);
    } else if (strcmp(key, "threshold") == 0) {
      options.occlusionThreshold = (unsigned char)strtol(value, nullptr, 10);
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
    kimia::FrameGenOptions options;
    std::string mode;
    int width = 0, height = 0, channels = 0;
    if (!readCaseOptions(dir + "/options.txt", options, mode, width, height,
                         channels)) {
      fprintf(stderr, "%s: bad options.txt\n", dir.c_str());
      return 1;
    }
    std::vector<unsigned char> rawA, rawB, expected;
    if (!readRaw(dir + "/A.raw", rawA) || !readRaw(dir + "/B.raw", rawB) ||
        !readRaw(dir + "/expected.raw", expected)) {
      fprintf(stderr, "%s: missing raw files\n", dir.c_str());
      return 1;
    }
    const kimia::usize bytes = (kimia::usize)width * (kimia::usize)height *
                               (kimia::usize)channels;
    if (rawA.size() != bytes || rawB.size() != bytes) {
      fprintf(stderr, "%s: raw size mismatch\n", dir.c_str());
      return 1;
    }
    kimia::Image frameA;
    kimia::Image frameB;
    frameA.width = frameB.width = width;
    frameA.height = frameB.height = height;
    frameA.channels = frameB.channels = channels;
    frameA.pixels.assign(rawA.begin(), rawA.end());
    frameB.pixels.assign(rawB.begin(), rawB.end());

    kimia::Image out;
    std::string error;
    if (!kimia::generateFrame(frameA, frameB, options,
                              (kimia::usize)1 << 30, out, error)) {
      fprintf(stderr, "%s: generateFrame failed: %s\n", dir.c_str(), error.c_str());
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
      printf("%s: MATCH %dx%d %s bytes=%zu\n", dir.c_str(), out.width, out.height,
             mode.c_str(), result.size());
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
