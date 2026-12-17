#pragma once

#include <kimia/Skeleton.h>

#include <vector>

namespace kimia {

// Experimental geometric query, independent of gameplay and the solver.
// Selects triangles associated with named foot/toe bones and tests the exact
// skinned triangle surface at ONE pose. It does not drive a character, apply
// an impulse, synchronize an action, or sweep between animation frames.
struct FootContactHit {
  Vec3 point{};
  f64 distance = 0.0;
};

class FootContactMesh {
 public:
  // On failure leaves this object unchanged. The query must use the same mesh
  // from which the cache was built, without mutating its topology/weights.
  bool build(const SkinnedMesh& mesh);
  usize triangleCount() const { return triangles_.size(); }
  bool sphereContact(const SkinnedMesh& mesh, const std::vector<Transform3D>& pose,
                     const Mat4& modelToWorld, const Vec3& center, f64 radius,
                     FootContactHit& hit) const;

 private:
  struct Triangle { u32 a, b, c; };
  std::vector<Triangle> triangles_;
  std::vector<u32> vertices_;
  usize meshVertices_ = 0U;
  usize meshBones_ = 0U;
};

}  // namespace kimia
