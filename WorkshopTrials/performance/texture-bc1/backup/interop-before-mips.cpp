// Generates a tiny DDS test fixture from the engine encoder. The independent
// decoder test is run separately with the ImageMagick installation.
#include <kimia/Bc1.h>

#include <array>
#include <fstream>
#include <string>

namespace {
void put32(std::ofstream& file, unsigned int n) {
  for (unsigned int i = 0; i < 4U; ++i) file.put(static_cast<char>((n >> (8U * i)) & 255U));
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
  std::ofstream file(".local/performance-bc1/interop.dds", std::ios::binary);
  if (!file) return 2;
  file.write("DDS ", 4);
  put32(file, 124U); put32(file, 0x81007U); put32(file, 4U); put32(file, 8U);
  put32(file, static_cast<unsigned int>(bc.blocks.size())); put32(file, 0U); put32(file, 0U);
  for (int i = 0; i < 11; ++i) put32(file, 0U);
  put32(file, 32U); put32(file, 4U); put32(file, 0x31545844U);
  for (int i = 0; i < 5; ++i) put32(file, 0U);
  put32(file, 0x1000U);
  for (int i = 0; i < 4; ++i) put32(file, 0U);
  file.write(reinterpret_cast<const char*>(bc.blocks.data()), static_cast<std::streamsize>(bc.blocks.size()));
  file.close();
  if (!file) return 3;
  std::ofstream expected(".local/performance-bc1/expected.rgb", std::ios::binary);
  expected.write(reinterpret_cast<const char*>(image.pixels.data()), static_cast<std::streamsize>(image.pixels.size()));
  expected.close();
  return expected ? 0 : 4;
}
