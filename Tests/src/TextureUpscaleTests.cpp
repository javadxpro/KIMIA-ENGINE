#include <kimia/ImageResize.h>
#include <kimia/TextureUpscale.h>
#include <kimia_test.h>

#include <string>
#include <utility>
#include <vector>

namespace {
using kimia::Image;
using kimia::ImageColorSpace;
using kimia::TextureUpscaleOptions;
using kimia::UpscaleFilter;
using kimia::i32;
using kimia::u8;
using kimia::usize;

Image makeImage(i32 width, i32 height, i32 channels, u8 value) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) *
                          static_cast<usize>(channels),
                      value);
  return image;
}

Image makeGradient(i32 width, i32 height, i32 channels) {
  Image image = makeImage(width, height, channels, 0);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      u8* px = image.at(x, y);
      for (i32 c = 0; c < channels; ++c) {
        px[c] = static_cast<u8>((x * 255 / (width > 1 ? width - 1 : 1) + y * 7 + c * 31) & 255);
      }
      if (channels == 4) px[3] = static_cast<u8>(128 + (x + y) * 13 % 128);
    }
  }
  return image;
}

Image upscale(const Image& input, i32 width, i32 height,
              const TextureUpscaleOptions& options) {
  Image out;
  std::string error;
  KIMIA_REQUIRE(kimia::upscaleTexture(input, width, height, options,
                                      1u << 30, out, error));
  KIMIA_REQUIRE(error.empty());
  return out;
}
}  // namespace

KIMIA_TEST(tupscale_identity_same_size) {
  for (auto filter : {UpscaleFilter::Nearest, UpscaleFilter::Bilinear,
                      UpscaleFilter::CatmullRom, UpscaleFilter::Lanczos3}) {
    for (auto space : {ImageColorSpace::Linear, ImageColorSpace::Srgb}) {
      for (bool premultiply : {false, true}) {
        for (i32 channels : {3, 4}) {
          const Image input = makeGradient(6, 5, channels);
          TextureUpscaleOptions options;
          options.filter = filter;
          options.colorSpace = space;
          options.premultiplyAlpha = premultiply;
          const Image out = upscale(input, 6, 5, options);
          KIMIA_REQUIRE(out.pixels == input.pixels);
        }
      }
    }
  }
}

KIMIA_TEST(tupscale_nearest_blocks) {
  Image input = makeImage(2, 2, 3, 0);
  input.at(0, 0)[0] = 10;
  input.at(1, 0)[0] = 200;
  input.at(0, 1)[0] = 30;
  input.at(1, 1)[0] = 240;
  TextureUpscaleOptions options;
  options.filter = UpscaleFilter::Nearest;
  const Image out = upscale(input, 4, 6, options);
  // Each source pixel becomes an exact block of nearest taps.
  for (i32 y = 0; y < 6; ++y) {
    for (i32 x = 0; x < 4; ++x) {
      const i32 sx = x >= 2 ? 1 : 0;
      const i32 sy = y >= 3 ? 1 : 0;
      KIMIA_REQUIRE(out.at(x, y)[0] == input.at(sx, sy)[0]);
    }
  }
}

KIMIA_TEST(tupscale_bilinear_anchor) {
  // Bilinear + Linear + no premultiply must agree with the existing
  // enlargeImageBilinear pixel-for-pixel.
  for (auto dims : {std::pair<i32, i32>(3, 2), std::pair<i32, i32>(7, 5),
                    std::pair<i32, i32>(16, 9)}) {
    for (auto factor : {std::pair<i32, i32>(2, 3), std::pair<i32, i32>(5, 4)}) {
      const Image input = makeGradient(dims.first, dims.second, 4);
      TextureUpscaleOptions options;
      options.filter = UpscaleFilter::Bilinear;
      const Image mine = upscale(input, dims.first * factor.first,
                                 dims.second * factor.second, options);
      Image theirs;
      std::string error;
      KIMIA_REQUIRE(kimia::enlargeImageBilinear(
          input, dims.first * factor.first, dims.second * factor.second,
          1u << 30, theirs, error));
      KIMIA_REQUIRE(mine.pixels == theirs.pixels);
    }
  }
}

KIMIA_TEST(tupscale_alpha_and_premultiply) {
  const Image input = makeGradient(5, 4, 4);
  TextureUpscaleOptions plain;
  plain.filter = UpscaleFilter::CatmullRom;
  TextureUpscaleOptions premultiplied = plain;
  premultiplied.premultiplyAlpha = true;
  const Image a = upscale(input, 13, 11, plain);
  const Image b = upscale(input, 13, 11, premultiplied);
  // Straight vs premultiplied filtering differ where alpha varies...
  KIMIA_REQUIRE(a.pixels != b.pixels);
  // ...but on an opaque image premultiplication is a no-op.
  Image opaque = input;
  for (usize i = 3; i < opaque.pixels.size(); i += 4) opaque.pixels[i] = 255;
  KIMIA_REQUIRE(upscale(opaque, 13, 11, plain).pixels ==
                upscale(opaque, 13, 11, premultiplied).pixels);
  // Alpha is filtered the same way in both modes (premultiply only touches
  // colour): the alpha planes must be byte-identical.
  for (usize i = 3; i < b.pixels.size(); i += 4) {
    KIMIA_REQUIRE(a.pixels[i] == b.pixels[i]);
  }
}

KIMIA_TEST(tupscale_kernels_differ_and_srgb) {
  const Image input = makeGradient(4, 4, 3);
  TextureUpscaleOptions options;
  std::vector<std::vector<u8>> outputs;
  for (auto filter : {UpscaleFilter::Nearest, UpscaleFilter::Bilinear,
                      UpscaleFilter::CatmullRom, UpscaleFilter::Lanczos3}) {
    options.filter = filter;
    outputs.push_back(upscale(input, 10, 9, options).pixels);
  }
  for (std::size_t i = 0; i < outputs.size(); ++i) {
    for (std::size_t j = i + 1; j < outputs.size(); ++j) {
      KIMIA_REQUIRE(outputs[i] != outputs[j]);
    }
  }
  options.filter = UpscaleFilter::CatmullRom;
  options.colorSpace = ImageColorSpace::Srgb;
  const Image srgbOut = upscale(input, 10, 9, options);
  options.colorSpace = ImageColorSpace::Linear;
  const Image linearOut = upscale(input, 10, 9, options);
  KIMIA_REQUIRE(srgbOut.pixels != linearOut.pixels);
}

KIMIA_TEST(tupscale_invalid_inputs) {
  std::string error;
  TextureUpscaleOptions options;
  Image out = makeImage(4, 4, 3, 5);

  const Image input = makeImage(4, 4, 3, 9);
  KIMIA_REQUIRE(!kimia::upscaleTexture(input, 2, 8, options, 1u << 30, out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "downscaling"));
  KIMIA_REQUIRE(!kimia::upscaleTexture(input, 8, 2, options, 1u << 30, out, error));

  Image wrongChannels = makeImage(4, 4, 2, 9);
  KIMIA_REQUIRE(!kimia::upscaleTexture(wrongChannels, 8, 8, options, 1u << 30, out, error));

  Image badSize = makeImage(4, 4, 3, 9);
  badSize.pixels.pop_back();
  KIMIA_REQUIRE(!kimia::upscaleTexture(badSize, 8, 8, options, 1u << 30, out, error));

  Image empty;
  KIMIA_REQUIRE(!kimia::upscaleTexture(empty, 8, 8, options, 1u << 30, out, error));

  // Budget failure leaves out unchanged.
  const Image sentinel = out;
  KIMIA_REQUIRE(!kimia::upscaleTexture(input, 8, 8, options, 16, out, error));
  KIMIA_REQUIRE(out.pixels == sentinel.pixels);

  // Aliasing works and matches the non-aliased path.
  options.filter = UpscaleFilter::Lanczos3;
  const Image expected = upscale(input, 9, 7, options);
  Image aliased = input;
  KIMIA_REQUIRE(kimia::upscaleTexture(aliased, 9, 7, options, 1u << 30, aliased, error));
  KIMIA_REQUIRE(aliased.pixels == expected.pixels);
}
