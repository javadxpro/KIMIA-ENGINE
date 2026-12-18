#include <kimia/Mesh.h>
#include <kimia/Skeleton.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <string>

namespace {

using kimia::MeshData;
using kimia::MeshValidationOptions;
using kimia::MeshValidationReport;
using kimia::SkinnedMesh;
using kimia::Vec2;
using kimia::Vec3;
using kimia::VertexSkin;
using kimia::f64;
using kimia::i32;
using kimia::meshBounds;
using kimia::usize;
using kimia::validateMeshData;

constexpr f64 kNan = std::numeric_limits<f64>::quiet_NaN();

MeshData twoTriangles() {
  MeshData mesh;
  mesh.positions = {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 0, 1}, Vec3{1, 0, 1}};
  mesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh.uvs = {Vec2{0, 0}, Vec2{1, 0}, Vec2{0, 1}, Vec2{1, 1}};
  mesh.indices = {0, 1, 2, 1, 3, 2};
  return mesh;
}

KIMIA_TEST(mesh_validation_contract_rejects_invalid_input) {
  std::string error;
  MeshValidationReport report;

  MeshData mesh = twoTriangles();
  KIMIA_REQUIRE(validateMeshData(mesh, error, MeshValidationOptions{}, &report));
  KIMIA_REQUIRE(report.triangleCount == 2);
  KIMIA_REQUIRE(report.degenerateTriangles == 0);
  KIMIA_REQUIRE(report.unusedVertices == 0);

  // NaN / Inf are rejected wherever they hide.
  MeshData bad = mesh;
  bad.positions[1].y = kNan;
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  KIMIA_REQUIRE(error.find("non-finite") != std::string::npos);
  bad = mesh;
  bad.normals[2].x = std::numeric_limits<f64>::infinity();
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  bad = mesh;
  bad.uvs[3].y = kNan;
  KIMIA_REQUIRE(!validateMeshData(bad, error));

  // Structural checks.
  bad = mesh;
  bad.normals.pop_back();
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  bad = mesh;
  bad.uvs.pop_back();
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  bad = mesh;
  bad.indices.pop_back();
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  KIMIA_REQUIRE(error.find("multiple of 3") != std::string::npos);
  bad = mesh;
  bad.indices[2] = 99;
  KIMIA_REQUIRE(!validateMeshData(bad, error));
  KIMIA_REQUIRE(error.find("out of range") != std::string::npos);

  // Empty mesh policy: error unless explicitly allowed.
  MeshData empty;
  KIMIA_REQUIRE(!validateMeshData(empty, error));
  KIMIA_REQUIRE(error.find("no positions") != std::string::npos);
  MeshData noTriangles = twoTriangles();
  noTriangles.indices.clear();
  KIMIA_REQUIRE(!validateMeshData(noTriangles, error));
  KIMIA_REQUIRE(error.find("no triangles") != std::string::npos);
  MeshValidationOptions allowEmpty;
  allowEmpty.allowEmpty = true;
  KIMIA_REQUIRE(validateMeshData(noTriangles, error, allowEmpty, &report));
  KIMIA_REQUIRE(report.triangleCount == 0);

  // Degenerate (zero-area) triangles: counted, error unless allowed.
  MeshData degenerate = twoTriangles();
  degenerate.positions[3] = degenerate.positions[1];  // second triangle flattens
  KIMIA_REQUIRE(!validateMeshData(degenerate, error));
  KIMIA_REQUIRE(error.find("degenerate") != std::string::npos);
  MeshValidationOptions allowDegenerate;
  allowDegenerate.allowDegenerateTriangles = true;
  KIMIA_REQUIRE(validateMeshData(degenerate, error, allowDegenerate, &report));
  KIMIA_REQUIRE(report.degenerateTriangles == 1);

  // Unused vertices: reported; error only when disallowed.
  MeshData unused = twoTriangles();
  unused.positions.push_back(Vec3{9, 9, 9});
  unused.normals.push_back(Vec3{0, 1, 0});
  unused.uvs.push_back(Vec2{0, 0});
  KIMIA_REQUIRE(validateMeshData(unused, error, MeshValidationOptions{}, &report));
  KIMIA_REQUIRE(report.unusedVertices == 1);
  MeshValidationOptions strict;
  strict.allowUnusedVertices = false;
  KIMIA_REQUIRE(!validateMeshData(unused, error, strict));

  // Triangle limit.
  MeshValidationOptions tiny;
  tiny.maxTriangles = 1;
  KIMIA_REQUIRE(!validateMeshData(mesh, error, tiny));
  KIMIA_REQUIRE(error.find("limit") != std::string::npos);
}

KIMIA_TEST(mesh_validation_and_bounds_are_non_mutating) {
  const MeshData original = twoTriangles();
  MeshData copy = original;
  std::string error;
  KIMIA_REQUIRE(validateMeshData(copy, error));
  KIMIA_REQUIRE(copy.positions.size() == original.positions.size());
  KIMIA_REQUIRE(copy.indices[5] == original.indices[5]);
  copy.positions[0].x = kNan;
  KIMIA_REQUIRE(!validateMeshData(copy, error));

  Vec3 low{7, 7, 7}, high{8, 8, 8};
  KIMIA_REQUIRE(meshBounds(original, low, high));
  KIMIA_REQUIRE(low.x == 0.0 && low.y == 0.0 && low.z == 0.0);
  KIMIA_REQUIRE(high.x == 1.0 && high.z == 1.0);

  // Failure leaves the outputs untouched.
  MeshData broken = original;
  broken.positions[1].x = kNan;
  Vec3 low2{7, 7, 7}, high2{8, 8, 8};
  KIMIA_REQUIRE(!meshBounds(broken, low2, high2));
  KIMIA_REQUIRE(low2.x == 7.0 && high2.z == 8.0);
  MeshData empty;
  KIMIA_REQUIRE(!meshBounds(empty, low2, high2));
}

KIMIA_TEST(mesh_dedupe_exact_merges_only_bit_identical_vertices) {
  MeshData mesh;
  // v0 and v2 are bit-identical; v1 differs by one ulp; v3 is -0.0 vs +0.0.
  const f64 base = 0.5;
  const f64 oneUlp = std::nextafter(base, 1.0);
  mesh.positions = {Vec3{base, 0, 0}, Vec3{oneUlp, 0, 0}, Vec3{base, 0, 0}, Vec3{-0.0, 1, 0}};
  mesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh.indices = {0, 1, 2, 1, 2, 3, 0, 2, 3};
  kimia::dedupeVerticesExact(mesh);
  // v0 and v2 merge; v1 (1 ulp) and v3 (-0.0) stay distinct.
  KIMIA_REQUIRE(mesh.positions.size() == 3);
  // Lossless: surviving values are exactly the input values.
  KIMIA_REQUIRE(mesh.positions[0].x == base);
  KIMIA_REQUIRE(mesh.positions[1].x == oneUlp);
  KIMIA_REQUIRE(mesh.positions[2].x == -0.0 && std::signbit(mesh.positions[2].x));

  // Invalid input leaves the mesh unchanged (transactional).
  MeshData broken = twoTriangles();
  broken.indices[0] = 42;
  const usize before = broken.positions.size();
  kimia::dedupeVerticesExact(broken);
  KIMIA_REQUIRE(broken.positions.size() == before);
}

KIMIA_TEST(mesh_dedupe_legacy_quantizes_at_one_micro) {
  // Pins the documented legacy contract: tuples within the 1e-6 grid merge
  // and the FIRST occurrence's values survive (approximate, importer path).
  MeshData mesh;
  const f64 base = 0.5;
  const f64 near = base + 5e-7;  // same 1e-6 grid cell
  mesh.positions = {Vec3{base, 0, 0}, Vec3{near, 0, 0}};
  mesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh.indices = {0, 1, 0};
  kimia::dedupeVertices(mesh);
  KIMIA_REQUIRE(mesh.positions.size() == 1);
  KIMIA_REQUIRE(mesh.positions[0].x == base);  // first values win
}

KIMIA_TEST(mesh_dedupe_approx_measures_its_own_error) {
  MeshData mesh;
  const f64 base = 0.5;
  const f64 near = base + 4e-7;
  mesh.positions = {Vec3{base, 0, 0}, Vec3{near, 0, 0}, Vec3{2.0, 0, 0}};
  mesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh.indices = {0, 1, 2};

  f64 displacement = -1.0;
  kimia::dedupeVerticesApprox(mesh, 1e-6, &displacement);
  KIMIA_REQUIRE(mesh.positions.size() == 2);
  KIMIA_REQUIRE(std::abs(displacement - 4e-7) < 1e-12);  // measured error

  // A grid finer than the gap keeps them separate.
  MeshData exact = mesh;
  MeshData mesh2;
  mesh2.positions = {Vec3{base, 0, 0}, Vec3{near, 0, 0}};
  mesh2.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh2.indices = {0, 1, 0};
  f64 displacement2 = -1.0;
  kimia::dedupeVerticesApprox(mesh2, 1e-9, &displacement2);
  KIMIA_REQUIRE(mesh2.positions.size() == 2);
  KIMIA_REQUIRE(displacement2 == 0.0);
  (void)exact;

  // Invalid epsilon and invalid indices leave the mesh unchanged.
  MeshData unchanged = twoTriangles();
  const usize before = unchanged.positions.size();
  kimia::dedupeVerticesApprox(unchanged, 0.0);
  kimia::dedupeVerticesApprox(unchanged, kNan);
  KIMIA_REQUIRE(unchanged.positions.size() == before);
  MeshData broken = twoTriangles();
  broken.indices[1] = 77;
  kimia::dedupeVerticesApprox(broken, 1e-6);
  KIMIA_REQUIRE(broken.positions.size() == before);
}

KIMIA_TEST(skinned_dedupe_never_merges_across_weight_boundaries) {
  SkinnedMesh mesh;
  // v0/v1: identical geometry AND identical binding -> merged.
  // v2/v3: identical geometry but different binding -> both kept.
  mesh.bindMesh.positions = {Vec3{0, 0, 0}, Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{1, 0, 0}};
  mesh.bindMesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  mesh.bindMesh.indices = {0, 1, 2, 3};
  VertexSkin a;
  a.bones[0] = 1;
  a.weights[0] = 1.0;
  VertexSkin b;
  b.bones[0] = 2;  // same geometry as v2, different bone
  b.weights[0] = 1.0;
  mesh.skins = {a, a, a, b};

  kimia::dedupeSkinnedVertices(mesh);
  KIMIA_REQUIRE(mesh.bindMesh.positions.size() == 3);
  KIMIA_REQUIRE(mesh.skins.size() == 3);
  KIMIA_REQUIRE(mesh.skins[0].bones[0] == 1);
  KIMIA_REQUIRE(mesh.skins[2].bones[0] == 2);

  // Truly identical entries (geometry + full binding) merge.
  SkinnedMesh same;
  same.bindMesh.positions = {Vec3{0, 0, 0}, Vec3{0, 0, 0}};
  same.bindMesh.normals = {Vec3{0, 1, 0}, Vec3{0, 1, 0}};
  same.bindMesh.indices = {0, 1, 0};
  same.skins = {a, a};
  kimia::dedupeSkinnedVertices(same);
  KIMIA_REQUIRE(same.bindMesh.positions.size() == 1);
  KIMIA_REQUIRE(same.skins.size() == 1);

  // Mismatched skins array: unchanged (2 positions, 0 skins -> no merge).
  SkinnedMesh broken = same;
  broken.bindMesh.positions.push_back(Vec3{5, 5, 5});
  broken.bindMesh.normals.push_back(Vec3{0, 1, 0});
  broken.skins.clear();
  kimia::dedupeSkinnedVertices(broken);
  KIMIA_REQUIRE(broken.bindMesh.positions.size() == 2);
}

KIMIA_TEST(mesh_primitives_documented_contract) {
  std::string error;

  // Cube: 24 verts / 36 indices, CCW from outside, unit normals, UV in [0,1].
  const MeshData cube = kimia::makeCube(2.0);
  KIMIA_REQUIRE(cube.positions.size() == 24 && cube.indices.size() == 36);
  KIMIA_REQUIRE(validateMeshData(cube, error));
  for (const Vec3& n : cube.normals) {
    KIMIA_REQUIRE(std::abs(std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z) - 1.0) < 1e-12);
  }
  for (const Vec2& uv : cube.uvs) {
    KIMIA_REQUIRE(uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0);
  }
  Vec3 low, high;
  KIMIA_REQUIRE(meshBounds(cube, low, high));
  KIMIA_REQUIRE(low.x == -1.0 && high.x == 1.0);
  for (usize t = 0; t < 12; ++t) {
    const Vec3& a = cube.positions[cube.indices[t * 3]];
    const Vec3& b = cube.positions[cube.indices[t * 3 + 1]];
    const Vec3& c = cube.positions[cube.indices[t * 3 + 2]];
    const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
    const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
    const Vec3 cross{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                     ab.x * ac.y - ab.y * ac.x};
    // CCW from outside: the geometric normal agrees with the face normal.
    const Vec3& n = cube.normals[cube.indices[t * 3]];
    KIMIA_REQUIRE(cross.x * n.x + cross.y * n.y + cross.z * n.z > 0.0);
  }

  // Plane: 4 verts / 6 indices facing +Y.
  const MeshData plane = kimia::makePlane(3.0, 2.0);
  KIMIA_REQUIRE(plane.positions.size() == 4 && plane.indices.size() == 6);
  KIMIA_REQUIRE(validateMeshData(plane, error));
  KIMIA_REQUIRE(meshBounds(plane, low, high));
  KIMIA_REQUIRE(low.x == -1.5 && high.z == 1.0);

  // Sphere: documented counts, clamped inputs, unit normals.
  // The latitude sphere duplicates the pole rings. At the top pole
  // sin(0) == 0 exactly, so the 8 triangles touching that ring are exactly
  // zero-area; the bottom pole ring sits at sin(pi) ~ 1.2e-16 and keeps a
  // microscopic but nonzero area. Deep validation counts the top-pole
  // degenerates and they must be explicitly allowed.
  const MeshData sphere = kimia::makeSphere(16, 8);
  KIMIA_REQUIRE(sphere.positions.size() == 17 * 9);
  KIMIA_REQUIRE(sphere.indices.size() == 16 * 8 * 6);
  KIMIA_REQUIRE(!validateMeshData(sphere, error));
  KIMIA_REQUIRE(error.find("degenerate") != std::string::npos);
  MeshValidationOptions sphereOk;
  sphereOk.allowDegenerateTriangles = true;
  MeshValidationReport sphereReport;
  KIMIA_REQUIRE(validateMeshData(sphere, error, sphereOk, &sphereReport));
  KIMIA_REQUIRE(sphereReport.degenerateTriangles == 8);
  for (const Vec3& n : sphere.normals) {
    KIMIA_REQUIRE(std::abs(std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z) - 1.0) < 1e-9);
  }
  const MeshData clamped = kimia::makeSphere(0, 0);
  const MeshData reference = kimia::makeSphere(2, 3);
  KIMIA_REQUIRE(clamped.positions.size() == reference.positions.size());

  // Degenerate sizes produce zero-area triangles that deep validation
  // catches: a zero plane is rejected unless degenerates are allowed.
  const MeshData zeroPlane = kimia::makePlane(0.0, 0.0);
  KIMIA_REQUIRE(!validateMeshData(zeroPlane, error));
  KIMIA_REQUIRE(error.find("degenerate") != std::string::npos);
  MeshValidationOptions allow;
  allow.allowDegenerateTriangles = true;
  MeshValidationReport report;
  KIMIA_REQUIRE(validateMeshData(zeroPlane, error, allow, &report));
  KIMIA_REQUIRE(report.degenerateTriangles == 2);
}

}  // namespace
