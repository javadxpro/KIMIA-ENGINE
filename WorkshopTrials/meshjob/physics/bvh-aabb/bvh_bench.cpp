// BVH vs linear benchmark for the mesh AABB queries (meshjob part 1).
// Timing only; the brute-force loop uses the public per-triangle query and
// stands for the pre-BVH linear cost.
#include <kimia/TriangleCollision.h>
#include <chrono>
#include <cstdio>
#include <vector>

using namespace kimia;

int main() {
  // 20k-triangle deterministic heightfield (100x100 quads).
  std::vector<CollisionTriangle> triangles;
  unsigned int state = 424242U;
  const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
  auto height = [](f64 x, f64 z) {
    return 0.35 * std::sin(x * 0.7) * std::cos(z * 0.6) + 0.1 * std::sin(x * 2.1 + z * 1.7);
  };
  const int n = 100;
  for (int z = 0; z < n; ++z) {
    for (int x = 0; x < n; ++x) {
      const f64 x0 = x * 0.25, z0 = z * 0.25;
      const Vec3 a{x0, height(x0, z0), z0};
      const Vec3 b{x0 + 0.25, height(x0 + 0.25, z0), z0};
      const Vec3 c{x0 + 0.25, height(x0 + 0.25, z0 + 0.25), z0 + 0.25};
      const Vec3 d{x0, height(x0, z0 + 0.25), z0 + 0.25};
      triangles.push_back(CollisionTriangle{a, b, c});
      triangles.push_back(CollisionTriangle{a, c, d});
    }
  }
  TriangleCollisionMesh mesh;
  if (!mesh.build(triangles)) { std::printf("build failed\n"); return 1; }
  std::printf("mesh: %zu triangles\n", triangles.size());

  const int queries = 2000;
  std::vector<Vec3> centers(queries), halfs(queries), deltas(queries);
  for (int q = 0; q < queries; ++q) {
    centers[q] = Vec3{random() * 24.0 + 0.5, random() * 2.0 + 0.2, random() * 24.0 + 0.5};
    halfs[q] = Vec3{0.1 + random() * 0.4, 0.1 + random() * 0.4, 0.1 + random() * 0.4};
    deltas[q] = Vec3{(random() - 0.5) * 2.0, (random() - 0.5) * 2.0, (random() - 0.5) * 2.0};
  }
  TriangleMeshPose pose;

  auto timeIt = [&](const char* label, auto&& fn) {
    const auto start = std::chrono::steady_clock::now();
    const int hits = fn();
    const auto end = std::chrono::steady_clock::now();
    const f64 ms = std::chrono::duration<f64, std::milli>(end - start).count();
    std::printf("%-28s %8.2f ms   (%d hits of %d)\n", label, ms, hits, queries);
    return ms;
  };

  int sink = 0;
  const f64 bvhSweep = timeIt("sweepAabbAtPose (BVH)", [&] {
    for (int q = 0; q < queries; ++q) {
      MeshAabbHit hit;
      if (mesh.sweepAabbAtPose(pose, centers[q], halfs[q], deltas[q], {}, hit) == MeshSweepStatus::Hit) ++sink;
    }
    return sink;
  });
  sink = 0;
  const f64 linearSweep = timeIt("sweepAabbAtPose (linear ref)", [&] {
    for (int q = 0; q < queries; ++q) {
      MeshAabbHit best;
      bool found = false;
      for (const CollisionTriangle& tri : triangles) {
        MeshAabbHit candidate;
        const auto st = sweepAabbTriangle(centers[q], halfs[q], deltas[q], tri, {}, candidate);
        if (st == MeshSweepStatus::Hit && (!found || candidate.time < best.time)) { best = candidate; found = true; }
      }
      if (found) ++sink;
    }
    return sink;
  });
  sink = 0;
  const f64 bvhDeep = timeIt("deepestAabb (BVH)", [&] {
    for (int q = 0; q < queries; ++q) {
      MeshAabbHit hit;
      if (mesh.deepestAabbContactAtPose(pose, centers[q], halfs[q], hit) == MeshSweepStatus::Hit) ++sink;
    }
    return sink;
  });
  sink = 0;
  const f64 linearDeep = timeIt("deepestAabb (linear ref)", [&] {
    for (int q = 0; q < queries; ++q) {
      MeshAabbHit best;
      bool found = false;
      for (const CollisionTriangle& tri : triangles) {
        MeshAabbHit candidate;
        const auto st = sweepAabbTriangle(centers[q], halfs[q], {}, tri, {}, candidate);
        if (st == MeshSweepStatus::Hit && (!found || candidate.penetration > best.penetration)) { best = candidate; found = true; }
      }
      if (found) ++sink;
    }
    return sink;
  });
  std::printf("speedup sweep : %.1fx\n", linearSweep / bvhSweep);
  std::printf("speedup deepest: %.1fx\n", linearDeep / bvhDeep);
  return 0;
}
