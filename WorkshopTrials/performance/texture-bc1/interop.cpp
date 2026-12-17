// Generates DDS test fixtures from the engine encoder: the original
// hand-rolled single-level header (kept as a cross-check against writeBc1Dds),
// a full mip chain, and a punch-through alpha texture. The independent decoder
// checks are run separately with the ImageMagick installation.
#include <kimia/Bc1.h>

#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {
void put32(std::ofstream& file, unsigned int n) {
  for (unsigned int i = 0; i < 4U; ++i) file.put(static_cast<char>((n >> (8U * i)) & 255U));
}
bool writeAll(const std::string& path, const std::vector<kimia::u8>& bytes) {
  std::ofstream file(path, std::ios::binary);
  if (!file) return false;
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  file.close();
  return static_cast<bool>(file);
}
}

int main() {
  kimia::Image image;
  image.width = 8;
  image.height = 4;
  image.channels = 3;
  const std::array<std::array<kimia::u8, 3>, 4> palette{{{{255, 0, 0}}, {{170, 85, 0}}, {{85, 170, 0}}, {{0, 255, 0}}}};
  for (int y = 0; y < image.height; ++y) for (int x = 0; x < image.width; ++x) {
    const auto& c = palette[static_cast<std::size_t>((x + y) % 4)];
    image.pixels.insert(image.pixels.end(), c.begin(), c.end());
  }
  kimia::Bc1Image bc;
  kimia::Bc1Quality quality;
  if (kimia::encodeBc1Opaque(image, {}, bc, quality) != kimia::Bc1Status::Success) return 1;

  // Original hand-written header fixture, byte-identical to writeBc1Dds.
  std::ofstream file(".local/performance-bc1/interop.dds", std::ios::binary);
  if (!file) return 2;
  file.write("DDS ", 4);
  put32(file, 124U); put32(file, 0x81007U); put32(file, 4U); put32(file, 8U);
  put32(file, static_cast<unsigned int>(bc.blocks.size())); put32(file, 0U); put32(file, 1U);
  for (int i = 0; i < 11; ++i) put32(file, 0U);
  put32(file, 32U); put32(file, 4U); put32(file, 0x31545844U);
  for (int i = 0; i < 5; ++i) put32(file, 0U);
  put32(file, 0x1000U);
  for (int i = 0; i < 4; ++i) put32(file, 0U);
  file.write(reinterpret_cast<const char*>(bc.blocks.data()), static_cast<std::streamsize>(bc.blocks.size()));
  file.close();
  if (!file) return 3;

  kimia::Bc1MipChain single;
  single.width = image.width;
  single.height = image.height;
  single.levels.push_back(bc);
  std::vector<kimia::u8> singleBytes;
  if (kimia::writeBc1Dds(single, singleBytes) != kimia::Bc1Status::Success) return 4;
  std::ifstream hand(".local/performance-bc1/interop.dds", std::ios::binary);
  std::vector<char> handBytes((std::istreambuf_iterator<char>(hand)), std::istreambuf_iterator<char>());
  if (handBytes.size() != singleBytes.size()) return 5;
  for (std::size_t i = 0; i < handBytes.size(); ++i) {
    if (static_cast<kimia::u8>(handBytes[i]) != singleBytes[i]) return 6;
  }

  std::ofstream expected(".local/performance-bc1/expected.rgb", std::ios::binary);
  expected.write(reinterpret_cast<const char*>(image.pixels.data()), static_cast<std::streamsize>(image.pixels.size()));
  expected.close();
  if (!expected) return 7;

  // Full mip chain fixture (8x4 -> 4x2 -> 2x1 -> 1x1).
  kimia::Bc1MipChain chain;
  if (kimia::encodeBc1MipChain(image, {}, chain, quality) != kimia::Bc1Status::Success) return 8;
  if (chain.levels.size() != 4U) return 9;
  std::vector<kimia::u8> chainBytes;
  if (kimia::writeBc1Dds(chain, chainBytes) != kimia::Bc1Status::Success) return 10;
  if (!writeAll(".local/performance-bc1/mips.dds", chainBytes)) return 11;

  // Punch-through fixture: per 4x4 block exactly two endpoint colors plus
  // transparent texels, so selectors are only ever 0/1/3 and decoding is
  // unambiguous regardless of the (c0+c1)/2 rounding convention.
  kimia::Image punch;
  punch.width = 8;
  punch.height = 4;
  punch.channels = 4;
  for (int y = 0; y < punch.height; ++y) for (int x = 0; x < punch.width; ++x) {
    const int column = x % 4;
    if (column == 2) {
      punch.pixels.insert(punch.pixels.end(), {0U, 0U, 0U, 0U});
    } else if (column == 0 || column == 3) {
      punch.pixels.insert(punch.pixels.end(), {255U, 0U, 0U, 255U});
    } else {
      punch.pixels.insert(punch.pixels.end(), {0U, 255U, 0U, 255U});
    }
  }
  kimia::Bc1Image punchBc;
  if (kimia::encodeBc1PunchThrough(punch, {}, 128U, punchBc, quality) != kimia::Bc1Status::Success) return 12;
  kimia::Bc1MipChain punchChain;
  punchChain.width = punch.width;
  punchChain.height = punch.height;
  punchChain.levels.push_back(punchBc);
  std::vector<kimia::u8> punchBytes;
  if (kimia::writeBc1Dds(punchChain, punchBytes) != kimia::Bc1Status::Success) return 13;
  if (!writeAll(".local/performance-bc1/punch.dds", punchBytes)) return 14;
  std::ofstream punchExpected(".local/performance-bc1/punch.rgba", std::ios::binary);
  punchExpected.write(reinterpret_cast<const char*>(punch.pixels.data()),
                      static_cast<std::streamsize>(punch.pixels.size()));
  punchExpected.close();
  return punchExpected ? 0 : 15;
}
