#pragma once

#include <kimia/Image.h>

#include <string>

namespace kimia {

// Opt-in CPU bilinear enlargement for 8-bit RGB/RGBA images. Interpolates
// encoded channel values (including straight alpha), not linear-light or
// premultiplied-alpha colour. This is a basic fallback, not an FSR/GSR/AA
// implementation and not connected to a rendering backend.
//
// Pixel centers are mapped between input and output, clamping at the edges.
// Downscaling is rejected because bilinear sampling alone is not an adequate
// antialiasing filter. Input must contain exactly width*height*channels bytes;
// the output must fit maxOutputBytes. Supports input/output aliasing. On a
// validation/allocation failure, out is left unchanged and error is set.
bool enlargeImageBilinear(const Image& input, i32 width, i32 height, usize maxOutputBytes,
                          Image& out, std::string& error);

}  // namespace kimia
