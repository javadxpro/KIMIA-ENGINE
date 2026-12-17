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

// Scene-only variant for callers that render through their own path (the
// software quality pipeline, supersampling, future renderers). visible is
// replaced by a scene sharing the source's meshes/textures/camera and holding
// only Inside/Uncertain objects in source order; the source scene is not
// mutated. Same classification, guard and fail-open semantics as the render
// variants above. On an invalid size or allocation failure visible is
// unchanged and error explains the failure. Stats are reset each call.
bool filterSoftwareSceneSideCulling(const RenderScene& scene, i32 width, i32 height,
                                    RenderScene& visible, SoftwareCullingStats& stats, std::string& error);

// Explicit parallel variant of the scene filter; worker rules match
// renderSoftwareWithParallelSideCulling.
bool filterSoftwareSceneSideCulling(const RenderScene& scene, i32 width, i32 height, JobSystem& jobs,
                                    RenderScene& visible, SoftwareCullingStats& stats, std::string& error);

}  // namespace kimia
