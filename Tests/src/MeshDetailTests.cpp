#include <kimia/Mesh.h>
#include <kimia/MeshDetail.h>
#include <kimia_test.h>

#include <cmath>
#include <string>

namespace {

using kimia::DetailOptions;
using kimia::MeshData;
using kimia::TessellateOptions;
using kimia::addSurfaceDetail;
using kimia::f64;
using kimia::i32;
using kimia::tessellate;
using kimia::u32;
using kimia::usize;

MeshData flatPlane() {
  MeshData mesh;
  mesh.positions = {kimia::Vec3{-1.0, 0.0, -1.0}, kimia::Vec3{1.0, 0.0, -1.0},
                    kimia::Vec3{1.0, 0.0, 1.0}, kimia::Vec3{-1.0, 0.0, 1.0}};
  mesh.normals = {kimia::Vec3{0.0, 1.0, 0.0}, kimia::Vec3{0.0, 1.0, 0.0},
                  kimia::Vec3{0.0, 1.0, 0.0}, kimia::Vec3{0.0, 1.0, 0.0}};
  mesh.indices = {0U, 1U, 2U, 0U, 2U, 3U};
  return mesh;
}

KIMIA_TEST(tessellate_multiplies_faces_and_keeps_the_surface) {
  const MeshData plane = flatPlane();
  MeshData level1;
  MeshData level2;
  std::string error;
  KIMIA_REQUIRE(tessellate(plane, 1U, level1, error));
  KIMIA_REQUIRE(tessellate(plane, 2U, level2, error));

  KIMIA_REQUIRE(level1.indices.size() == 24U);   // 2 -> 8 triangles
  KIMIA_REQUIRE(level2.indices.size() == 96U);   // 2 -> 8 -> 32
  KIMIA_REQUIRE(level1.positions.size() == 9U);  // 4 + 5 edge midpoints

  // The surface is geometrically unchanged: every vertex stays on y=0 and
  // inside the original bounds.
  for (const kimia::Vec3& v : level2.positions) {
    KIMIA_REQUIRE(std::abs(v.y) < 1e-12);
    KIMIA_REQUIRE(std::abs(v.x) <= 1.0 + 1e-12);
    KIMIA_REQUIRE(std::abs(v.z) <= 1.0 + 1e-12);
  }
  // Midpoints land exactly in the middle of their edge.
  bool foundMidpoint = false;
  for (const kimia::Vec3& v : level1.positions) {
    if (std::abs(v.x) < 1e-12 && std::abs(v.z + 1.0) < 1e-12) foundMidpoint = true;
  }
  KIMIA_REQUIRE(foundMidpoint);

  // Invalid options are rejected transactionally.
  MeshData untouched;
  untouched.positions = {kimia::Vec3{9.0, 9.0, 9.0}};
  TessellateOptions bad;
  bad.levels = 99;
  KIMIA_REQUIRE(!tessellate(plane, bad, untouched, error));
  KIMIA_REQUIRE(untouched.positions.size() == 1U);
  KIMIA_REQUIRE(untouched.positions[0].x == 9.0);
}

KIMIA_TEST(surface_detail_bounds_determinism_and_zero_case) {
  const MeshData sphere = kimia::makeSphere(12, 8);
  DetailOptions options;
  options.seed = 7;
  options.grainAmplitude = 0.02;
  options.crackDepth = 0.05;
  options.pitDepth = 0.035;

  MeshData first;
  MeshData second;
  MeshData differentSeed;
  std::string error;
  KIMIA_REQUIRE(addSurfaceDetail(sphere, options, first, error));
  KIMIA_REQUIRE(addSurfaceDetail(sphere, options, second, error));
  KIMIA_REQUIRE(first.positions.size() == sphere.positions.size());
  KIMIA_REQUIRE(first.indices.size() == sphere.indices.size());
  for (usize i = 0; i < first.positions.size(); ++i) {
    KIMIA_REQUIRE(first.positions[i].x == second.positions[i].x);
    KIMIA_REQUIRE(first.positions[i].y == second.positions[i].y);
    KIMIA_REQUIRE(first.positions[i].z == second.positions[i].z);
  }
  options.seed = 8;
  KIMIA_REQUIRE(addSurfaceDetail(sphere, options, differentSeed, error));
  bool anyDifferent = false;
  for (usize i = 0; i < first.positions.size(); ++i) {
    if (first.positions[i].x != differentSeed.positions[i].x) anyDifferent = true;
  }
  KIMIA_REQUIRE(anyDifferent);

  // Movement is strictly along the vertex normal and inside the documented
  // bounds: [-(grain + pit + crack), +grain].
  options.seed = 7;
  const f64 upBound = options.grainAmplitude + 1e-9;
  const f64 downBound = -(options.grainAmplitude + options.pitDepth + options.crackDepth) - 1e-9;
  for (usize i = 0; i < first.positions.size(); ++i) {
    const kimia::Vec3 delta = first.positions[i] - sphere.positions[i];
    const kimia::Vec3 normal = sphere.normals[i].normalized();
    const f64 along = delta.x * normal.x + delta.y * normal.y + delta.z * normal.z;
    KIMIA_REQUIRE(along <= upBound);
    KIMIA_REQUIRE(along >= downBound);
    const kimia::Vec3 lateral = delta - normal * along;
    KIMIA_REQUIRE(std::abs(lateral.x) + std::abs(lateral.y) + std::abs(lateral.z) < 1e-12);
  }

  // All-zero detail leaves the mesh bit-identical.
  DetailOptions zero;
  zero.grainAmplitude = 0.0;
  zero.crackDepth = 0.0;
  zero.pitDepth = 0.0;
  MeshData unchanged;
  KIMIA_REQUIRE(addSurfaceDetail(sphere, zero, unchanged, error));
  for (usize i = 0; i < sphere.positions.size(); ++i) {
    KIMIA_REQUIRE(unchanged.positions[i].x == sphere.positions[i].x);
    KIMIA_REQUIRE(unchanged.positions[i].y == sphere.positions[i].y);
    KIMIA_REQUIRE(unchanged.positions[i].z == sphere.positions[i].z);
  }
}

KIMIA_TEST(surface_detail_carves_cracks_and_pits) {
  // A dense flat plane: with grain off, the crack/pit fields must carve some
  // vertices deeply while leaving cell interiors nearly untouched.
  MeshData dense;
  std::string error;
  KIMIA_REQUIRE(tessellate(flatPlane(), 3U, dense, error));
  DetailOptions options;
  options.seed = 3;
  options.grainAmplitude = 0.0;
  options.crackDepth = 0.05;
  options.crackWidth = 0.35;
  options.crackScale = 2.2;
  options.pitDepth = 0.035;
  MeshData carved;
  KIMIA_REQUIRE(addSurfaceDetail(dense, options, carved, error));

  f64 maxInward = 0.0;
  usize deep = 0;
  usize shallow = 0;
  for (usize i = 0; i < dense.positions.size(); ++i) {
    const f64 inward = dense.positions[i].y - carved.positions[i].y;  // normal is +y
    if (inward > maxInward) maxInward = inward;
    if (inward >= 0.05) ++deep;
    if (inward <= 0.02) ++shallow;
  }
  // Deep grooves were carved (near the crack depth) and stayed within the
  // documented bound (seed 3: measured max = 0.078 on this plane).
  KIMIA_REQUIRE(maxInward > 0.05);
  KIMIA_REQUIRE(maxInward <= options.crackDepth + options.pitDepth + 1e-9);
  // The deep groove zone exists but stays narrow (< half the surface), and
  // calm cell interiors survive next to it (measured 31 deep / 10 shallow).
  KIMIA_REQUIRE(deep >= 1U && deep <= 40U);
  KIMIA_REQUIRE(shallow >= 5U);

  // Bad options are rejected transactionally.
  DetailOptions bad;
  bad.crackWidth = -1.0;
  MeshData untouchedOut = dense;
  KIMIA_REQUIRE(!addSurfaceDetail(dense, bad, untouchedOut, error));
  KIMIA_REQUIRE(!error.empty());
  KIMIA_REQUIRE(untouchedOut.positions.size() == dense.positions.size());
  KIMIA_REQUIRE(untouchedOut.positions[0].x == dense.positions[0].x);
}

}  // namespace
