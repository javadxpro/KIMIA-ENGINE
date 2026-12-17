#pragma once

#include <kimia/Renderer.h>

#include <string>

namespace kimia {

// Opt-in 2x-per-axis supersampling for the CPU rasterizer. Renders a scene at
// twice the output width and height, then box-filters 2x2 sRGB pixels in
// display-linear space. This is not MSAA, FXAA or a GPU/vendor technique.
// The rasterizer has already tone-mapped and composited transparency; this is
// not an HDR resolve. Draw UI after this call to keep text sharp.
//
// maxPixelBufferBytes limits the conservative sum of the 2x RGB buffer,
// its depth buffer, and output RGB buffer, not all scene/allocator overhead.
// Dimensions must be positive and <=4096 per axis (the existing rasterizer's
// maximum is 8192). On validation, render or allocation failure, out is
// unchanged, error explains the failure, and the caller may choose native
// renderSoftware explicitly. No existing render path enables this implicitly.
bool renderSoftwareSupersampled2x(const RenderScene& scene, i32 width, i32 height,
                                  const Vec3& clearColor, usize maxPixelBufferBytes,
                                  Image& out, std::string& error);

}  // namespace kimia
