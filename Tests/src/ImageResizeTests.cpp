#include <kimia/ImageResize.h>
#include <kimia_test.h>

#include <limits>
#include <string>

namespace {
kimia::Image makeImage(kimia::i32 w, kimia::i32 h, kimia::i32 c, std::vector<kimia::u8> pixels) {
  kimia::Image image;
  image.width = w;
  image.height = h;
  image.channels = c;
  image.pixels = std::move(pixels);
  return image;
}
}  // namespace

KIMIA_TEST(image_enlarge_identity_preserves_rgba) {
  const auto source = makeImage(2, 1, 4, {1, 2, 3, 4, 251, 252, 253, 254});
  kimia::Image output;
  std::string error = "old error";
  KIMIA_REQUIRE(kimia::enlargeImageBilinear(source, 2, 1, 8, output, error));
  KIMIA_REQUIRE(output.pixels == source.pixels);
  KIMIA_REQUIRE(error.empty());
}

KIMIA_TEST(image_enlarge_bilinear_center_and_edges) {
  const auto source = makeImage(2, 2, 3, {0, 0, 0, 100, 0, 0, 0, 100, 0, 100, 100, 200});
  kimia::Image output;
  std::string error;
  KIMIA_REQUIRE(kimia::enlargeImageBilinear(source, 3, 3, 27, output, error));
  KIMIA_REQUIRE(output.width == 3 && output.height == 3 && output.channels == 3);
  KIMIA_REQUIRE(output.at(0, 0)[0] == 0 && output.at(2, 2)[2] == 200);
  KIMIA_REQUIRE(output.at(1, 1)[0] == 50 && output.at(1, 1)[1] == 50 && output.at(1, 1)[2] == 50);
}

KIMIA_TEST(image_enlarge_single_pixel_and_aliasing) {
  auto image = makeImage(1, 1, 4, {8, 17, 33, 64});
  std::string error;
  KIMIA_REQUIRE(kimia::enlargeImageBilinear(image, 3, 2, 24, image, error));
  KIMIA_REQUIRE(image.width == 3 && image.height == 2);
  for (kimia::i32 y = 0; y < image.height; ++y) {
    for (kimia::i32 x = 0; x < image.width; ++x) {
      const auto* p = image.at(x, y);
      KIMIA_REQUIRE(p[0] == 8 && p[1] == 17 && p[2] == 33 && p[3] == 64);
    }
  }
}

KIMIA_TEST(image_enlarge_interpolates_straight_alpha) {
  const auto source = makeImage(2, 1, 4, {0, 0, 0, 0, 200, 0, 0, 200});
  kimia::Image output;
  std::string error;
  KIMIA_REQUIRE(kimia::enlargeImageBilinear(source, 3, 1, 12, output, error));
  KIMIA_REQUIRE(output.at(1, 0)[0] == 100 && output.at(1, 0)[3] == 100);
}

KIMIA_TEST(image_enlarge_rejects_bad_input_without_changing_output) {
  const auto source = makeImage(2, 2, 3, {1, 2, 3});
  auto output = makeImage(1, 1, 3, {4, 5, 6});
  const auto original = output.pixels;
  std::string error;
  KIMIA_REQUIRE(!kimia::enlargeImageBilinear(source, 4, 4, 100, output, error));
  KIMIA_REQUIRE(!error.empty() && output.width == 1 && output.pixels == original);
}

KIMIA_TEST(image_enlarge_rejects_downscale_and_budget_without_mutation) {
  auto source = makeImage(2, 1, 3, {1, 2, 3, 4, 5, 6});
  const auto original = source.pixels;
  std::string error;
  KIMIA_REQUIRE(!kimia::enlargeImageBilinear(source, 1, 1, 100, source, error));
  KIMIA_REQUIRE(source.width == 2 && source.pixels == original);
  KIMIA_REQUIRE(!kimia::enlargeImageBilinear(source, 3, 1, 8, source, error));
  KIMIA_REQUIRE(source.width == 2 && source.pixels == original);
}

KIMIA_TEST(image_enlarge_rejects_invalid_channels_and_large_output) {
  const auto gray = makeImage(1, 1, 1, {128});
  kimia::Image output;
  std::string error;
  KIMIA_REQUIRE(!kimia::enlargeImageBilinear(gray, 2, 2, 100, output, error));
  const auto source = makeImage(1, 1, 3, {1, 2, 3});
  const auto huge = std::numeric_limits<kimia::i32>::max();
  KIMIA_REQUIRE(!kimia::enlargeImageBilinear(source, huge, huge, 1000, output, error));
  KIMIA_REQUIRE(output.isEmpty());
}
