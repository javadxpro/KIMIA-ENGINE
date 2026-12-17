#pragma once

#include <kimia/MeshLodSelection.h>
#include <kimia/Renderer.h>

#include <string>

namespace kimia {

class JobSystem;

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

// Per-call software-only selection. Native and SSAA produce RGB images at the
// requested output dimensions; neither feature relies on a vendor SDK. The
// byte budget covers only estimated colour/depth pixel buffers, not all
// allocations. SSAA fallback is explicit; an invalid mode is never accepted.
enum class SoftwareAAMode { None, Native, Supersample2x };

// Optional software color-pass culling, applied to the scene before either
// rendering mode. Classification is conservative (a two-output-pixel guard
// and fail-open on invalid geometry), so a culled frame must be pixel-
// identical to an unculled one; scene regression testing still applies.
// Off leaves the previous path byte-for-byte unchanged.
enum class SoftwareCullingMode { Off, SideCulling, ParallelSideCulling };

struct SoftwareQualityRequest {
  SoftwareAAMode mode = SoftwareAAMode::Native;
  bool allowNativeFallback = true;
  usize maxPixelBufferBytes = 0;
  SoftwareCullingMode culling = SoftwareCullingMode::Off;
  // Required non-null for ParallelSideCulling (the call fails otherwise) and
  // ignored for the other modes. The job system must outlive the call.
  JobSystem* jobs = nullptr;
  // Optional EdgeSmooth post-pass applied to the resolved RGB output of
  // either AA mode (including an SSAA-to-native fallback frame). 0 = off: the
  // resolved frame is byte-for-byte the previous path. edgeSmoothThreshold
  // follows EdgeSmooth semantics (255 disables the pass).
  f32 edgeSmoothStrength = 0.0f;
  u8 edgeSmoothThreshold = 16;
  // Optional automatic LOD selection before rendering (after culling): when
  // both pointers are non-null, each object's mesh is replaced by the chain
  // level chosen from its camera distance (MeshLodSelection semantics;
  // hysteresis state lives in the selector, not in this call). Objects
  // without a chain entry keep their mesh; a malformed chain fails the call
  // before rendering.
  MeshLodSelector* lodSelector = nullptr;
  const std::unordered_map<const MeshData*, MeshLodChain>* lodChains = nullptr;
};

struct SoftwareQualityStatus {
  SoftwareAAMode requested = SoftwareAAMode::None;
  SoftwareAAMode active = SoftwareAAMode::None;  // None until a frame succeeds
  bool usedFallback = false;
  // Reason for a fallback or a failed call; empty on direct success.
  std::string reason;
  // Culling that was applied to the attempted frame; Off on failure before
  // culling ran. culledObjects counts classified-outside objects, uncertain
  // counts fail-open kept objects.
  SoftwareCullingMode activeCulling = SoftwareCullingMode::Off;
  usize culledObjects = 0;
  usize uncertainObjects = 0;
  // Whether the requested EdgeSmooth post-pass ran on the produced frame.
  bool edgeSmoothApplied = false;
  // How many object meshes the LOD selection replaced this frame.
  usize lodReplacements = 0;
};

// Transactional: output is unchanged on failure. Status is replaced each
// call and distinguishes the requested method from the method that actually
// rendered the frame. When culling is requested it runs before either
// rendering mode (including an SSAA-to-native fallback) and its failure, a
// null jobs pointer for ParallelSideCulling, or an unknown culling mode fails
// the whole call with a reason. The EdgeSmooth post-pass (when requested)
// runs last, on the resolved frame. An out-of-range edgeSmoothStrength fails
// the call before rendering. LOD selection (when requested) runs after
// culling. History is not used (LOD hysteresis lives in the caller's
// MeshLodSelector). Does not render any UI.
bool renderSoftwareWithQuality(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                               const SoftwareQualityRequest& request, Image& out, SoftwareQualityStatus& status);

}  // namespace kimia
