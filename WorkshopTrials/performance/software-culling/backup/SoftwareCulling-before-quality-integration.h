#pragma once

#include <kimia/Renderer.h>

#include <string>

namespace kimia {

class JobSystem;

struct SoftwareCullingStats {
  usize totalObjects = 0;
  usize rejectedObjects = 0;
  usize uncertainObjects = 0;
};

// Experimental, opt-in software color-pass frustum culling. Recomputes bounds
// for each mesh each call, so dynamic poses are not cached. Tests only side
// planes with a two-output-pixel guard, and keeps objects with malformed
// bounds/matrices or an eye-plane crossing. Does not mutate the input scene.
// No shadows or other passes are filtered. In practice extreme geometry and
// floating-point limits still require scene-level regression testing.
// On an invalid size or allocation/render failure, output remains unchanged;
// error explains the failure. Stats are reset each call.
bool renderSoftwareWithSideCulling(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                                   Image& out, SoftwareCullingStats& stats, std::string& error);

// Explicit parallel variant. Only independent bounds/side-plane queries run
// on workers; object order and rasterization remain serial. Caller's scene,
// meshes and textures must remain alive and unmodified until the call returns.
// See JobSystem::parallelFor for queue-full, nested-worker and shutdown rules.
// Like the serial variant this is experimental and not enabled by default.
bool renderSoftwareWithParallelSideCulling(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                                           JobSystem& jobs, Image& out, SoftwareCullingStats& stats,
                                           std::string& error);

}  // namespace kimia
