#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Mat4.h>

namespace kimia {

struct LocalBounds {
  Vec3 min;
  Vec3 max;
};

// Computes bounds from all current positions. Empty or non-finite vertices
// fail without changing out. No cache: dynamic/skinned geometry must use
// bounds covering its current pose, not a stale bind-pose box.
bool calculateLocalBounds(const MeshData& mesh, LocalBounds& out);

enum class ClipDepthRange { MinusOneToOne, ZeroToOne };
enum class VisibilityResult { Outside, MaybeVisible, Invalid };

// Conservative homogeneous AABB-vs-clip-planes test. clipFromLocal must
// represent the precise matrix sequence used by the tested pass. Returns
// Outside only when the entire finite box is strictly outside one plane;
// intersections and boundary cases remain visible. Invalid inputs must be
// treated as visible by the caller. Floating-point tests include a tolerance;
// they are not a substitute for backend-specific visual validation.
//
// This is a visibility query only: it does not remove objects from a scene.
// In particular, camera-frustum results must not suppress off-screen shadow
// casters, reflection probes or other passes with a different frustum.
VisibilityResult testClipFrustum(const LocalBounds& bounds, const Mat4& clipFromLocal, ClipDepthRange depthRange);

// Tests only left/right/top/bottom planes, expanded by the specified positive
// NDC margins. If the box touches or crosses the eye plane, keeps it. Useful
// for the software rasterizer, which does not implement the full homogeneous
// near/far clipping contract for every projection. Still fail open on Invalid.
// extraTolerance is an absolute clip-coordinate error allowance for callers
// composing matrices rather than evaluating the original transforms in order.
VisibilityResult testClipSides(const LocalBounds& bounds, const Mat4& clipFromLocal,
                               f64 guardX, f64 guardY, f64 extraTolerance = 0.0);

}  // namespace kimia
