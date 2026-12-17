#pragma once

#include <kimia/Image.h>
#include <kimia/ImagePipeline.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

// Opt-in CPU texture upscaling: enlarges an 8-bit RGB/RGBA image with real
// interpolation kernels (the "افزایندهٔ کیفیت" deliverable — raising pixel
// counts with quality). Like the other opt-in pipeline steps this is a pure
// function: not connected to the asset pipeline or the renderer, no GPU, no
// threads. Upscaling only — downscaling is rejected (use resizeImage or
// buildMipChain, which antialias properly).
//
// Kernels (separable; the crosscheck reference reimplements this spec
// independently, and the Bilinear/Linear path is designed to agree with the
// existing enlargeImageBilinear):
//   Nearest   r=1  value of the single tap at floor(u + 0.5)
//   Bilinear  r=1  tent:      K(t) = 1 - t            (t < 1)
//   CatmullRom r=2 cubic:     K(t) = (t*t) * (1.5*t - 2.5) + 1          (t < 1)
//                             K(t) = ((-0.5*t + 2.5)*t - 4)*t + 2       (t < 2)
//   Lanczos3  r=3             K(t) = sinc(d) * sinc(d/3),  d = j - u, t = |d|
//                             sinc(x) = x == 0 ? 1 : sin(pi*x)/(pi*x)
// where t = |j - u| and K = 0 outside the shown range.
//
// Sampling rule: output pixel center maps to u = (x + 0.5) * srcW / dstW -
// 0.5, clamped to [0, srcW - 1] (the same mapping enlargeImageBilinear
// uses). Taps run over j = floor(u) - r ... floor(u) + r (inclusive), each
// fetched clamp-to-edge and weighted with K(j - u); weights are normalized
// (value = sum(K*tap) / sum(K)), accumulated in ascending j order. The
// horizontal pass writes a f64 buffer and the vertical pass finishes it.
//
// Colour: same conventions as the mip pipeline. Filter values live on the
// 0..255 scale — Linear uses raw byte values, Srgb converts each tap with
// srgbByteToLinear(byte) * 255 and converts back with linearToSrgbByte at
// the end. Alpha is linear by convention (never sRGB-transformed) and is
// filtered in raw 0..255 values. With premultiplyAlpha (RGBA only) each
// colour tap is stored premultiplied (value * tapAlpha / 255) and the
// filtered colour is unpremultiplied by the filtered alpha before output
// (alpha == 0 gives colour 0). Rounding: clampToByte / linearToSrgbByte.
//
// Same-size output is an exact identity for every kernel (all kernels are 1
// at 0 and 0 at the other integers). Aliasing (out == input) is supported;
// on any failure `out` is left unchanged and `error` explains why. Input
// must be exactly width*height*channels bytes; output must fit
// maxOutputBytes; dimensions 1..8192.
enum class UpscaleFilter {
  Nearest,
  Bilinear,
  CatmullRom,
  Lanczos3,
};

struct TextureUpscaleOptions {
  UpscaleFilter filter = UpscaleFilter::CatmullRom;
  ImageColorSpace colorSpace = ImageColorSpace::Linear;
  bool premultiplyAlpha = false;
};

bool upscaleTexture(const Image& input, i32 width, i32 height,
                    const TextureUpscaleOptions& options, usize maxOutputBytes,
                    Image& out, std::string& error);

}  // namespace kimia
