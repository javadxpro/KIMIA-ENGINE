#pragma once

#include <kimia/TriangleCollision.h>

namespace kimia {

struct SphereAabbHit {
  f64 time = 0.0;
  Vec3 point{};       // on the box in world coordinates
  Vec3 normal{};      // outward from the box toward the sphere
  f64 penetration = 0.0; // nonnegative at the reported time
};

// Sphere versus translating world-axis-aligned solid box. Uses the exact
// closest point on the box, including rounded edge/corner distance, rather
// than an inflated rectangular box. Conservative advancement may report a
// hit up to 1e-7 m early or return Indeterminate; neither Indeterminate nor
// invalid inputs are treated as a miss. Hit is unchanged on non-Hit.
MeshSweepStatus sweepSphereAabb(const Vec3& sphereCenter, f64 radius, const Vec3& sphereDelta,
                                 const Vec3& boxCenter, const Vec3& boxHalf, const Vec3& boxDelta,
                                 SphereAabbHit& hit, u32 maxIterations = 256U);

struct AabbAabbHit {
  f64 time = 0.0;
  Vec3 point{};        // centre of the overlapping contact patch
  Vec3 normal{};       // from A towards B
  f64 penetration = 0.0;
};

// Continuous collision of two translating axis-aligned boxes. Touching at the
// initial instant counts as Hit, even if they are separating. Tie axes are
// chosen deterministically X, Y, Z. Invalid/Miss leave hit unchanged. These
// queries do not resolve impact, gravity, torque or persistent contacts.
MeshSweepStatus sweepAabbAabb(const Vec3& centerA, const Vec3& halfA, const Vec3& deltaA,
                              const Vec3& centerB, const Vec3& halfB, const Vec3& deltaB,
                              AabbAabbHit& hit);

}  // namespace kimia
