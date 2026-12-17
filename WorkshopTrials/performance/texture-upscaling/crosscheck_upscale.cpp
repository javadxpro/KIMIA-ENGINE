// Crosscheck comparator for the Kimia texture upscaler: recomputes every case
// in the manifest with the engine module and compares byte-for-byte against
// the independent Python reference (Tools/texture_upscale_crosscheck.py).
//
// Usage: crosscheck_upscale <manifest.txt>
// Manifest format (KIMIA-UPSCALE-CROSSCHECK-1):
//   CASE <name> <srcW> <srcH> <c> <dstW> <dstH> <filter> <srgb> <premult> <in> <expect>
//   COUNT <n>
// filter: nearest | bilinear | catmull | lanczos3. Files are resolved
// relative to the manifest's directory.
#include <kimia/TextureUpscale.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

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

bool parseFilter(const std::string& name, kimia::UpscaleFilter* filter) {
  if (name == "nearest") *filter = kimia::UpscaleFilter::Nearest;
  else if (name == "bilinear") *filter = kimia::UpscaleFilter::Bilinear;
  else if (name == "catmull") *filter = kimia::UpscaleFilter::CatmullRom;
  else if (name == "lanczos3") *filter = kimia::UpscaleFilter::Lanczos3;
  else return false;
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: crosscheck_upscale <manifest.txt>\n";
    return 2;
  }
  const std::string dir = dirOf(argv[1]);
  std::ifstream in(argv[1]);
  if (!in) {
    std::cerr << "cannot open manifest\n";
    return 2;
  }
  std::string line;
  if (!std::getline(in, line) || line != "KIMIA-UPSCALE-CROSSCHECK-1") {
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
    std::string name, filterName, inFile, expectFile;
    int srcW = 0, srcH = 0, channels = 0, dstW = 0, dstH = 0, srgb = 0, premult = 0;
    stream >> name >> srcW >> srcH >> channels >> dstW >> dstH >> filterName >>
        srgb >> premult >> inFile >> expectFile;
    kimia::UpscaleFilter filter = kimia::UpscaleFilter::Bilinear;
    if (!parseFilter(filterName, &filter)) {
      std::cout << "CASE " << name << " bad filter\n";
      ok = false;
      continue;
    }

    bool readOk = false;
    const std::vector<kimia::u8> input = readBinary(dir + "/" + inFile, &readOk);
    const std::vector<kimia::u8> expect = readBinary(dir + "/" + expectFile, &readOk);
    const std::size_t inNeed = static_cast<std::size_t>(srcW) *
                               static_cast<std::size_t>(srcH) *
                               static_cast<std::size_t>(channels);
    const std::size_t outNeed = static_cast<std::size_t>(dstW) *
                                static_cast<std::size_t>(dstH) *
                                static_cast<std::size_t>(channels);
    if (!readOk || input.size() != inNeed || expect.size() != outNeed) {
      std::cout << "CASE " << name << " " << filterName << " READ-SIZE-ERROR\n";
      ok = false;
      continue;
    }

    kimia::Image image;
    image.width = srcW;
    image.height = srcH;
    image.channels = channels;
    image.pixels = input;

    kimia::TextureUpscaleOptions options;
    options.filter = filter;
    options.colorSpace =
        srgb ? kimia::ImageColorSpace::Srgb : kimia::ImageColorSpace::Linear;
    options.premultiplyAlpha = premult != 0;

    kimia::Image out;
    std::string error;
    ++total;
    if (!kimia::upscaleTexture(image, dstW, dstH, options, 1u << 30, out,
                               error)) {
      std::cout << "CASE " << name << " " << filterName << " s=" << srgb
                << " p=" << premult << " ENGINE-ERROR: " << error << "\n";
      ok = false;
      continue;
    }
    int caseBad = 0, caseWorst = 0;
    for (std::size_t i = 0; i < outNeed; ++i) {
      const int diff = std::abs(static_cast<int>(out.pixels[i]) -
                                static_cast<int>(expect[i]));
      if (diff != 0) {
        ++caseBad;
        if (diff > caseWorst) caseWorst = diff;
      }
    }
    totalBytes += static_cast<long long>(outNeed);
    badBytes += caseBad;
    if (caseWorst > worstDiff) worstDiff = caseWorst;
    if (caseBad == 0) {
      ++match;
    } else {
      ok = false;
      std::cout << "CASE " << name << " " << filterName << " s=" << srgb
                << " p=" << premult << " BYTE-MISMATCH " << caseBad
                << " bytes, worst |delta| " << caseWorst << "\n";
    }
  }

  std::cout << "bytes compared: " << totalBytes << ", mismatching: " << badBytes
            << ", worst |delta|: " << worstDiff << "\n";
  std::cout << (ok ? "CROSSCHECK-MATCH " : "CROSSCHECK-MISMATCH ") << match
            << "/" << total << "\n";
  return ok ? 0 : 1;
}
