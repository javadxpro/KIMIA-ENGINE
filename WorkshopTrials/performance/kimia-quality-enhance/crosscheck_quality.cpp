// Crosscheck comparator for the Kimia quality enhancer: recomputes every case
// in the manifest with the engine module and compares byte-for-byte against
// the independent Python reference (Tools/quality_enhance_crosscheck.py), and
// verifies the sharpness->peak curve against AMD FidelityFX CAS CasSetup.
//
// Usage: crosscheck_quality <manifest.txt>
// Manifest format (KIMIA-QUALITY-CROSSCHECK-1):
//   CASE <name> <w> <h> <c> <sharpness> <in_file> <expect_file>
//   COUNT <n>
// Files are resolved relative to the manifest's directory.
#include <kimia/QualityEnhance.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

extern "C" int casAnchorPeak(float sharpness, double* peakOut);

namespace {

std::vector<kimia::u8> readBinary(const std::string& path, bool* ok) {
  std::ifstream in(path, std::ios::binary);
  std::vector<kimia::u8> bytes;
  *ok = static_cast<bool>(in);
  if (!*ok) return bytes;
  bytes.assign(std::istreambuf_iterator<char>(in),
               std::istreambuf_iterator<char>());
  return bytes;
}

std::string dirOf(const std::string& path) {
  const std::size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: crosscheck_quality <manifest.txt>\n";
    return 2;
  }
  const std::string dir = dirOf(argv[1]);
  std::ifstream in(argv[1]);
  if (!in) {
    std::cerr << "cannot open manifest\n";
    return 2;
  }
  std::string line;
  if (!std::getline(in, line) || line != "KIMIA-QUALITY-CROSSCHECK-1") {
    std::cerr << "bad manifest header\n";
    return 2;
  }

  int match = 0, total = 0, badBytes = 0, worstDiff = 0;
  long long totalBytes = 0;
  bool ok = true;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    std::istringstream stream(line);
    std::string tag;
    stream >> tag;
    if (tag == "COUNT") continue;
    if (tag != "CASE") {
      std::cout << "unknown record: " << line << "\n";
      ok = false;
      continue;
    }
    std::string name, inFile, expectFile;
    int width = 0, height = 0, channels = 0;
    double sharpness = 0.0;
    stream >> name >> width >> height >> channels >> sharpness >> inFile >> expectFile;

    bool readOk = false;
    const std::vector<kimia::u8> input = readBinary(dir + "/" + inFile, &readOk);
    const std::vector<kimia::u8> expect = readBinary(dir + "/" + expectFile, &readOk);
    const std::size_t need = static_cast<std::size_t>(width) *
                             static_cast<std::size_t>(height) *
                             static_cast<std::size_t>(channels);
    if (!readOk || input.size() != need || expect.size() != need) {
      std::cout << "CASE " << name << " s=" << sharpness << " READ-SIZE-ERROR\n";
      ok = false;
      continue;
    }

    kimia::Image image;
    image.width = width;
    image.height = height;
    image.channels = channels;
    image.pixels = input;

    kimia::QualityEnhanceOptions options;
    options.sharpness = static_cast<kimia::f32>(sharpness);
    kimia::Image out;
    std::string error;
    const kimia::QualityEnhanceStatus status =
        kimia::enhanceQuality(image, options, 1u << 30, out, error);
    ++total;
    if (status != kimia::QualityEnhanceStatus::Success) {
      std::cout << "CASE " << name << " s=" << sharpness << " ENGINE-ERROR: "
                << error << "\n";
      ok = false;
      continue;
    }
    int caseBad = 0, caseWorst = 0;
    for (std::size_t i = 0; i < need; ++i) {
      const int diff = std::abs(static_cast<int>(out.pixels[i]) -
                                static_cast<int>(expect[i]));
      if (diff != 0) {
        ++caseBad;
        if (diff > caseWorst) caseWorst = diff;
      }
    }
    totalBytes += static_cast<long long>(need);
    badBytes += caseBad;
    if (caseWorst > worstDiff) worstDiff = caseWorst;
    if (caseBad == 0) {
      ++match;
    } else {
      ok = false;
      std::cout << "CASE " << name << " s=" << sharpness << " BYTE-MISMATCH "
                << caseBad << " bytes, worst |delta| " << caseWorst << "\n";
    }
  }

  // Sharpness->peak curve against the real FidelityFX CasSetup constants.
  bool anchorOk = true;
  double worstAnchor = 0.0;
  for (double s : {0.0, 0.25, 0.5, 0.75, 1.0}) {
    double amd = 0.0;
    casAnchorPeak(static_cast<float>(s), &amd);
    const double ours = kimia::qualityEnhancePeak(static_cast<kimia::f32>(s));
    const double diff = std::abs(amd - ours);
    if (diff > worstAnchor) worstAnchor = diff;
    if (diff > 1e-6) {
      anchorOk = false;
      std::cout << "ANCHOR MISMATCH sharpness " << s << ": amd " << amd
                << " ours " << ours << "\n";
    }
  }
  std::cout << "anchor worst |delta| vs FidelityFX CasSetup: " << worstAnchor
            << "\n";
  std::cout << "bytes compared: " << totalBytes << ", mismatching: " << badBytes
            << ", worst |delta|: " << worstDiff << "\n";
  std::cout << (ok && anchorOk ? "CROSSCHECK-MATCH " : "CROSSCHECK-MISMATCH ")
            << match << "/" << total << "\n";
  return ok && anchorOk ? 0 : 1;
}
