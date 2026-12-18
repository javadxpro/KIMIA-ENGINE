#pragma once

#include <kimia/Quat.h>
#include <kimia/Vec.h>

#include <vector>

namespace kimia {

// A two-sided triangle in world space. A triangle has no volume; this query
// never fills a concave model's holes with its overall bounding box.
struct CollisionTriangle {
  Vec3 a, b, c;
};

struct SphereTriangleHit {
  f64 time = 0.0;   // fraction of the supplied translations in [0, 1]
  Vec3 point{};     // contact point on the translated triangle
  Vec3 normal{};    // from the triangle toward the sphere
};

// Pose of a mesh stored in local coordinates. Scale, if needed, must already
// be baked into the vertices. Each query documents its own motion model.
struct TriangleMeshPose {
  Vec3 position{};
  Quat rotation{};
};

// A rotating sweep can exhaust its convergence budget near grazing contacts.
// Indeterminate must never be treated as a definite miss by a physics solver.
enum class MeshSweepStatus { Invalid, Miss, Hit, Indeterminate };

struct MeshAabbHit {
  f64 time = 0.0;       // fraction of both translations, in [0, 1]
  Vec3 point{};         // point on the actual triangle, in world coordinates
  Vec3 normal{};        // from triangle toward box, unit length
  f64 penetration = 0.0; // minimum translation distance if initially overlapping
};

// Fixed-orientation triangle against a translating axis-aligned box. Exact
// translational SAT checks the triangle face, box faces and edge-cross axes;
// a two-sided triangle is not replaced by its bounding box. Hit point lies on
// the triangle. Initial overlaps are reported at t=0. Invalid and Miss leave
// hit unchanged. Does not solve a rigid body or account for rotation.
MeshSweepStatus sweepAabbTriangle(const Vec3& center, const Vec3& halfExtents, const Vec3& boxDelta,
                                  const CollisionTriangle& triangle, const Vec3& triangleDelta,
                                  MeshAabbHit& hit);

struct MeshPlaneHit {
  f64 time = 0.0;       // fraction of meshDelta, in [0, 1]
  Vec3 point{};         // mesh support vertex at impact, in world coordinates
  Vec3 normal{};        // unit plane normal, toward the allowed half-space
  f64 initialDistance = 0.0; // signed support distance; negative = penetration
};

struct MeshPlaneContact {
  Vec3 point{};             // actual mesh vertex in world coordinates
  f64 signedDistance = 0.0; // negative means below the plane
};

struct MeshSphereContact {
  Vec3 point{};       // closest point on a triangle, in world coordinates
  Vec3 normal{};      // triangle toward sphere; winding is used at distance zero
  f64 signedGap = 0.0; // center-to-surface distance minus radius
};

// Earliest collision between a sphere and a triangle moving by translations
// over the same interval. Both translations are linear and triangle orientation
// is fixed. This accounts for faces, edges and vertices and is two-sided.
// Starting overlap/touch reports time 0; caller handles separating contacts.
// The initial distance is computed without squaring tiny lengths; later sweep
// calculations can still underflow or overflow at extreme scales.
// Returns false for degenerate triangles, invalid inputs, or no collision.
// On false `hit` is unchanged. This is a low-level query, NOT a mesh body,
// solver, editor component or support for rotating/deforming geometry.
bool sweepSphereTriangle(const Vec3& sphereStart, f64 radius, const Vec3& sphereDelta,
                         const CollisionTriangle& triangle, const Vec3& triangleDelta,
                         SphereTriangleHit& hit);

// Bounded immutable triangle soup plus a deterministic BVH for sphere sweeps.
// These are collision queries, not a rigid-body solver; deformation is not supported.
class TriangleCollisionMesh {
 public:
  static constexpr usize kMaxTriangles = 100000U;
  // Rejects empty, non-finite, degenerate, or oversized inputs; on failure the
  // existing collider stays unchanged. Triangles use their initial world space.
  bool build(const std::vector<CollisionTriangle>& triangles);
  // Build directly from indexed local-space mesh vertices. Bake fixed scale
  // into the vertices before building the BVH, including non-uniform or
  // mirrored scale. Reject malformed indices/degenerate faces atomically.
  bool buildIndexed(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                    const Vec3& scale = Vec3{1.0, 1.0, 1.0});
  usize triangleCount() const { return triangles_.size(); }
  // `testedTriangles` optionally reports narrow-phase candidates; on a miss
  // `hit` is unchanged. Ties use the original input triangle order.
  bool sweepSphere(const Vec3& start, f64 radius, const Vec3& sphereDelta,
                   const Vec3& meshDelta, SphereTriangleHit& hit, usize* testedTriangles = nullptr) const;

  // Reuse the local-space BVH at an arbitrary rigid pose and linearly translate
  // it over the query. Orientation does NOT change during the sweep; the ball
  // is not inflated into a box and openings remain open. Inputs and hit are in
  // world coordinates. A zero or invalid quaternion is rejected.
  bool sweepSphereAtPose(const TriangleMeshPose& pose, const Vec3& start, f64 radius,
                         const Vec3& sphereDelta, const Vec3& meshDelta, SphereTriangleHit& hit,
                         usize* testedTriangles = nullptr) const;

  // Conservative advancement for a sphere against a rigid mesh translating and
  // rotating about an axis through its origin. |angle| <= pi radians. A hit is
  // reported within approximately min(1e-7 m, radius * 1e-6) of the surface
  // (plus a 1e-6 relative margin and floating-point error); it may be early.
  // This tighter tolerance can increase iterations/Indeterminate at small radii.
  // Conservative advancement uses the smaller of a triangle-radius bound and
  // a co-rotating center-path bound; both remain subject to floating-point error.
  // A grazing query that does not converge within maxIterations returns Indeterminate,
  // never Miss; the caller must subdivide/retry instead of ignoring it. Invalid
  // input also has its own status. The zero-angle path conservatively rejects
  // extreme magnitudes and squared-radius/motion underflow as Invalid, rather
  // than treating detectable numerical failure as a miss. The older bool
  // queries cannot distinguish invalid input from a miss. On anything except
  // Hit, hit is unchanged. This is not a guarantee for all floating-point
  // boundary cases. Does not resolve impulses or deform the mesh.
  MeshSweepStatus sweepSphereRotating(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                      const Vec3& start, f64 radius, const Vec3& sphereDelta,
                                      const Vec3& meshDelta, SphereTriangleHit& hit,
                                      u32 maxIterations = 256U, usize* testedTriangles = nullptr) const;

  // Translating world-axis-aligned box against this mesh at a fixed pose;
  // neither shape rotates during the sweep. Traverses the BVH with a
  // conservative swept hull; results are identical to a full scan (ties
  // resolve by ascending triangle index).
  // Returns earliest hit; ties use original triangle order. Invalid/Miss leave
  // hit unchanged. This is a query, not a box/character rigid-body solver.
  MeshSweepStatus sweepAabbAtPose(const TriangleMeshPose& pose, const Vec3& center, const Vec3& halfExtents,
                                   const Vec3& boxDelta, const Vec3& meshDelta, MeshAabbHit& hit) const;

  // Largest individual triangle-vs-box penetration at one fixed pose. Tests
  // every triangle and breaks equal-depth ties by original input order. A
  // validated world-axis separation skips the remaining SAT work; cases with
  // numerical uncertainty fall back to the complete triangle query. This is
  // Traverses the BVH with a conservative static hull (identical results to
  // a full scan, ties by ascending triangle index).
  // Unlike sweepAabbAtPose, this does not choose the first time-zero contact.
  // The depth is per-triangle SAT depth, not a complete mesh manifold or the
  // minimum translation for the whole mesh. Miss/Invalid leave hit unchanged.
  MeshSweepStatus deepestAabbContactAtPose(const TriangleMeshPose& pose, const Vec3& center,
                                           const Vec3& halfExtents, MeshAabbHit& hit) const;

  // AABB and mesh translate while the mesh rotates about a world axis through
  // its origin, by at most pi radians. Conservative advancement uses a bound
  // on relative speed and SAT separation; Indeterminate must be retried, not
  // treated as a miss. Contact may be early by ~1e-7 m per box axis. Linear in triangles.
  // On Miss/Invalid/Indeterminate hit is unchanged. No collision response.
  MeshSweepStatus sweepAabbRotating(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                     const Vec3& center, const Vec3& halfExtents, const Vec3& boxDelta,
                                     const Vec3& meshDelta, MeshAabbHit& hit, u32 maxIterations = 256U) const;

  // Nearest actual triangle point within radius + maxDistance. Unlike a sweep,
  // this tests a single pose and reports overlap by a negative signed gap.
  // For a nonzero computed center-to-point displacement, normal points toward
  // the center; at computed zero distance triangle winding selects the normal.
  // Floating-point cancellation at extreme coordinates can still hide a gap.
  // If equally close, input triangle order breaks the tie. Uses the BVH; on
  // Miss/Invalid contact is unchanged. This is a single point, not a complete
  // manifold of simultaneous sphere contacts.
  MeshSweepStatus closestSphereContactAtPose(const TriangleMeshPose& pose, const Vec3& center, f64 radius,
                                             f64 maxDistance, MeshSphereContact& contact) const;

  // Exact support-vertex query against an infinite plane n.p = offset, with
  // the allowed half-space n.p >= offset. Sweeps a fixed-orientation mesh by
  // meshDelta, including initial contact/penetration at time zero. Normals
  // need not be unit length. This detects a mesh hitting a plane, not contact
  // with finite terrain or any rotation occurring during the sweep. On a miss
  // or invalid input hit is unchanged. This query does not resolve impulses.
  bool sweepPlaneAtPose(const TriangleMeshPose& pose, const Vec3& planeNormal, f64 planeOffset,
                        const Vec3& meshDelta, MeshPlaneHit& hit, usize* testedTriangles = nullptr) const;
  // Checked variant distinguishes numerical/invalid input from a true miss.
  MeshSweepStatus sweepPlaneAtPoseChecked(const TriangleMeshPose& pose, const Vec3& planeNormal,
                                          f64 planeOffset, const Vec3& meshDelta, MeshPlaneHit& hit,
                                          usize* testedTriangles = nullptr) const;

  // Plane sweep while translating AND rotating about a fixed world-space axis
  // through the mesh origin. Angle is radians over this interval, |angle| <= pi.
  // Each vertex follows its exact circular arc; extrema are checked so contact
  // between two non-contacting endpoint poses is not missed. Linear search in
  // triangles; intended as an experimental query, not a full rigid-body solver.
  // MeshPlaneHit.initialDistance is the initial minimum over the entire mesh.
  bool sweepPlaneRotating(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                          const Vec3& planeNormal, f64 planeOffset, const Vec3& meshDelta,
                          MeshPlaneHit& hit) const;
  // Checked variant distinguishes numerical/invalid input from a true miss.
  MeshSweepStatus sweepPlaneRotatingChecked(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                            const Vec3& planeNormal, f64 planeOffset, const Vec3& meshDelta,
                                            MeshPlaneHit& hit) const;

  // Up to five representative actual vertices touching/penetrating an infinite
  // plane: deepest plus extrema along four diagonal plane directions. Duplicates
  // are removed. maxDistance is the contact skin in metres (>= 0). Linear
  // scan over all triangle vertices. On Miss/Invalid `contacts` is unchanged.
  MeshSweepStatus planeContactManifold(const TriangleMeshPose& pose, const Vec3& planeNormal,
                                        f64 planeOffset, f64 maxDistance,
                                        std::vector<MeshPlaneContact>& contacts) const;

 private:
  struct Bounds { Vec3 low{}, high{}; };
  struct Node { Bounds bounds{}; usize begin = 0U, end = 0U, left = 0U, right = 0U; bool leaf = false; };
  usize buildNode(usize begin, usize end);
  std::vector<CollisionTriangle> triangles_;
  std::vector<Bounds> bounds_;
  std::vector<usize> order_;
  std::vector<Node> nodes_;
};

}  // namespace kimia
