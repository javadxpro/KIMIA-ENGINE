#include <kimia/MeshLod.h>
#include <kimia/Renderer.h>
#include <kimia_test.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
using kimia::MeshData;
using kimia::MeshLodStatus;
using kimia::u32;
using kimia::usize;

MeshData grid(usize size) {
  MeshData mesh;
  mesh.name = "grid";
  mesh.materialName = "surface";
  for (usize y = 0; y < size; ++y) {
    for (usize x = 0; x < size; ++x) {
      const double u = -1.0 + 2.0 * static_cast<double>(x) / static_cast<double>(size - 1U);
      const double v = -1.0 + 2.0 * static_cast<double>(y) / static_cast<double>(size - 1U);
      mesh.positions.push_back({u, v, 0.0});
      mesh.normals.push_back({0.0, 0.0, 1.0});
    }
  }
  for (usize y = 0; y + 1U < size; ++y) {
    for (usize x = 0; x + 1U < size; ++x) {
      const auto a = static_cast<u32>(y * size + x);
      const auto b = a + 1U;
      const auto c = static_cast<u32>((y + 1U) * size + x);
      const auto d = c + 1U;
      mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
    }
  }
  return mesh;
}

void requireUnchanged(const MeshData& output) {
  KIMIA_REQUIRE(output.name == "sentinel" && output.positions.size() == 1U && output.positions[0].x == 42.0);
}

bool sameMesh(const MeshData& a, const MeshData& b) {
  if (a.name != b.name || a.materialName != b.materialName || a.indices != b.indices ||
      a.positions.size() != b.positions.size() || a.normals.size() != b.normals.size() ||
      a.uvs.size() != b.uvs.size())
    return false;
  for (usize i = 0; i < a.positions.size(); ++i) {
    const auto& p = a.positions[i];
    const auto& q = b.positions[i];
    if (p.x != q.x || p.y != q.y || p.z != q.z) return false;
    const auto& n = a.normals[i];
    const auto& m = b.normals[i];
    if (n.x != m.x || n.y != m.y || n.z != m.z) return false;
  }
  for (usize i = 0; i < a.uvs.size(); ++i) {
    if (a.uvs[i].x != b.uvs[i].x || a.uvs[i].y != b.uvs[i].y) return false;
  }
  return true;
}
}

KIMIA_TEST(mesh_lod_reduces_grid_and_preserves_bounds) {
  const MeshData source = grid(17U);
  MeshData out;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.25, out) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(out.isValid());
  KIMIA_REQUIRE(out.vertexCount() < source.vertexCount());
  KIMIA_REQUIRE(out.triangleCount() < source.triangleCount());
  KIMIA_REQUIRE(out.name == "grid" && out.materialName == "surface");
  KIMIA_REQUIRE(out.uvs.empty());
  for (const auto& p : out.positions) {
    KIMIA_REQUIRE(p.x >= -1.0 - 1e-12 && p.x <= 1.0 + 1e-12);
    KIMIA_REQUIRE(p.y >= -1.0 - 1e-12 && p.y <= 1.0 + 1e-12);
    KIMIA_REQUIRE(std::abs(p.z) <= 1e-12);
  }
  for (const auto& n : out.normals) {
    KIMIA_REQUIRE(std::abs(n.x) <= 1e-12 && std::abs(n.y) <= 1e-12 && std::abs(n.z - 1.0) <= 1e-12);
  }
  for (usize i = 0; i < out.indices.size(); i += 3U) {
    const auto& a = out.positions[out.indices[i]];
    const auto& b = out.positions[out.indices[i + 1U]];
    const auto& c = out.positions[out.indices[i + 2U]];
    const double crossZ = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    KIMIA_REQUIRE(crossZ > 0.0);  // flat CCW grid keeps its orientation
  }
}

KIMIA_TEST(mesh_lod_is_deterministic) {
  const MeshData source = grid(11U);
  MeshData first, second;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.3, first) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.3, second) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(sameMesh(first, second));
}

KIMIA_TEST(mesh_lod_is_translation_invariant) {
  // grid(9) has exact binary coordinates spaced 0.25 apart; 0.33 keeps every
  // vertex away from a cell boundary, so translation cannot flip a floor().
  const MeshData source = grid(9U);
  MeshData moved = source;
  for (auto& p : moved.positions) {
    p.x += 5.0;
    p.y -= 3.0;
    p.z += 2.0;
  }
  MeshData a, b;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.33, a) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(moved, 0.33, b) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(a.positions.size() == b.positions.size());
  KIMIA_REQUIRE(a.indices == b.indices);
  for (usize i = 0; i < a.positions.size(); ++i) {
    KIMIA_REQUIRE(kimia::test::near3(a.positions[i], b.positions[i] - kimia::Vec3{5.0, -3.0, 2.0}));
  }
}

KIMIA_TEST(mesh_lod_preserves_source_and_rejects_aliasing) {
  MeshData source = grid(11U);
  const MeshData copy = source;
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  out.normals.push_back({0.0, 0.0, 1.0});
  out.indices.insert(out.indices.end(), {0U, 0U, 0U});
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 100.0, out) == MeshLodStatus::NotApplicable);
  requireUnchanged(out);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.3, source) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(sameMesh(source, copy));
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.3, out) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(sameMesh(source, copy));
}

KIMIA_TEST(mesh_lod_rejects_invalid_inputs) {
  MeshData source = grid(5U);
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  out.normals.push_back({0.0, 0.0, 1.0});
  out.indices.insert(out.indices.end(), {0U, 0U, 0U});
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.0, out) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, -1.0, out) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, nan, out) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, inf, out) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 1e-300, out) == MeshLodStatus::InvalidInput);
  requireUnchanged(out);

  MeshData bad = source;
  bad.normals.pop_back();
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.positions[0].x = nan;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.normals[0] = {0.0, 0.0, 0.0};
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.normals[1] = {inf, 0.0, 0.0};
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.indices[0] = 99U;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.indices.pop_back();
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  bad = source;
  bad.uvs.assign(bad.positions.size(), {nan, 0.0});
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(bad, 0.3, out) == MeshLodStatus::InvalidInput);
  MeshData empty;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(empty, 0.3, out) == MeshLodStatus::InvalidInput);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(source, 0.3, out, 4U) == MeshLodStatus::BudgetExceeded);
  requireUnchanged(out);
}

KIMIA_TEST(mesh_lod_requires_actual_simplification) {
  MeshData triangle;
  triangle.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  triangle.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  triangle.indices = {0U, 1U, 2U};
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  out.normals.push_back({0.0, 0.0, 1.0});
  out.indices.insert(out.indices.end(), {0U, 0U, 0U});
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(triangle, 1e-6, out) == MeshLodStatus::NotApplicable);
  requireUnchanged(out);
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(triangle, 100.0, out) == MeshLodStatus::NotApplicable);
  requireUnchanged(out);
}

KIMIA_TEST(mesh_lod_drops_cluster_degenerate_triangles) {
  MeshData quad;
  quad.positions = {{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  quad.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  quad.indices = {0U, 1U, 2U, 0U, 2U, 3U};
  MeshData out;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(quad, 1.0, out) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(out.vertexCount() == 3U);
  KIMIA_REQUIRE(out.triangleCount() == 1U);
  KIMIA_REQUIRE(out.indices[0] != out.indices[1] && out.indices[1] != out.indices[2] &&
                out.indices[0] != out.indices[2]);
}

KIMIA_TEST(mesh_lod_welds_box_and_keeps_normals_unit) {
  MeshData box;
  const double corners[8][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
                                {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
  const int quads[6][4] = {{0, 1, 2, 3}, {4, 7, 6, 5}, {0, 4, 5, 1},
                           {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}};
  const double faceNormals[6][3] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0},
                                    {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}};
  for (int f = 0; f < 6; ++f) {
    for (int v = 0; v < 4; ++v) {
      const int c = quads[f][v];
      box.positions.push_back({corners[c][0], corners[c][1], corners[c][2]});
      box.normals.push_back({faceNormals[f][0], faceNormals[f][1], faceNormals[f][2]});
    }
    const auto base = static_cast<u32>(f * 4);
    box.indices.insert(box.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
  }
  MeshData out;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(box, 0.6, out) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(out.vertexCount() == 8U);  // per-face duplicates weld at the corners
  KIMIA_REQUIRE(out.triangleCount() == 12U);
  for (const auto& n : out.normals) {
    KIMIA_REQUIRE(std::abs(n.x * n.x + n.y * n.y + n.z * n.z - 1.0) <= 1e-9);
  }
  for (const auto& p : out.positions) {
    KIMIA_REQUIRE(p.x >= -1e-12 && p.x <= 1.0 + 1e-12 && p.y >= -1e-12 && p.y <= 1.0 + 1e-12 &&
                  p.z >= -1e-12 && p.z <= 1.0 + 1e-12);
  }
}

KIMIA_TEST(mesh_lod_averages_uv_and_drops_unreferenced_vertices) {
  MeshData quad;
  quad.positions = {{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0},
                    {100.0, 100.0, 100.0}};
  quad.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0},
                  {0.0, 0.0, 1.0}};
  quad.uvs = {{0.0, 0.0}, {0.02, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {50.0, 50.0}};
  quad.indices = {0U, 1U, 2U, 0U, 2U, 3U};
  MeshData out;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(quad, 1.0, out) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(out.vertexCount() == 3U);  // the unreferenced vertex is dropped
  KIMIA_REQUIRE(out.uvs.size() == out.positions.size());
  for (const auto& uv : out.uvs) {
    KIMIA_REQUIRE(uv.x >= -1e-12 && uv.x <= 1.0 + 1e-12);
    KIMIA_REQUIRE(uv.y >= -1e-12 && uv.y <= 1.0 + 1e-12);
  }
  // The merged cluster averages (0,0) and (0.02,0) into (0.01,0).
  bool foundAverage = false;
  for (const auto& uv : out.uvs) {
    if (kimia::test::near(uv.x, 0.01) && kimia::test::near(uv.y, 0.0)) foundAverage = true;
  }
  KIMIA_REQUIRE(foundAverage);
}

// --- multi-level sets, measured error bounds, and level selection ---

namespace {
using kimia::MeshLodSet;
using kimia::MeshLodSetOptions;
using kimia::MeshLodSetStatus;
using kimia::MeshLodStats;
using kimia::f64;

void requireSentinel(const MeshLodSet& set) {
  KIMIA_REQUIRE(set.levels.size() == 1U && set.levels[0].mesh.positions.size() == 1U &&
                set.levels[0].mesh.positions[0].x == 42.0);
}
}

KIMIA_TEST(mesh_lod_set_contains_source_and_simplifies) {
  const MeshData source = grid(33U);
  MeshLodSetOptions options;
  options.baseCellSize = 0.15;
  options.cellSizeFactor = 2.0;
  options.maxAdditionalLevels = 3;
  MeshLodSet set;
  KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::Generated);
  KIMIA_REQUIRE(set.levels.size() == 4U);
  KIMIA_REQUIRE(sameMesh(set.levels[0].mesh, source));
  KIMIA_REQUIRE(set.levels[0].cellSize == 0.0 && set.levels[0].positionErrorBound == 0.0);
  for (usize k = 1; k < set.levels.size(); ++k) {
    const auto& level = set.levels[k];
    KIMIA_REQUIRE(level.mesh.isValid());
    KIMIA_REQUIRE(level.mesh.vertexCount() < source.vertexCount());
    KIMIA_REQUIRE(level.mesh.triangleCount() < source.triangleCount());
    KIMIA_REQUIRE(level.cellSize > set.levels[k - 1U].cellSize);
    KIMIA_REQUIRE(level.positionErrorBound <= level.cellSize * std::sqrt(3.0) + 1e-12);
    for (const auto& p : level.mesh.positions) {
      KIMIA_REQUIRE(p.x >= -1.0 - 1e-12 && p.x <= 1.0 + 1e-12);
      KIMIA_REQUIRE(p.y >= -1.0 - 1e-12 && p.y <= 1.0 + 1e-12);
    }
    if (k > 1U) {
      KIMIA_REQUIRE(set.levels[k].mesh.triangleCount() <= set.levels[k - 1U].mesh.triangleCount());
    }
  }
}

KIMIA_TEST(mesh_lod_set_measures_position_deviation) {
  MeshData quad;
  quad.positions = {{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  quad.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  quad.indices = {0U, 1U, 2U, 0U, 2U, 3U};
  MeshData out;
  MeshLodStats stats;
  KIMIA_REQUIRE(kimia::generateVertexClusterLod(quad, 1.0, out, 1000000U, &stats) == MeshLodStatus::Generated);
  KIMIA_REQUIRE(kimia::test::near(stats.maxPositionDeviation, 0.005));  // 0.01 to the centroid at 0.005
  KIMIA_REQUIRE(stats.droppedTriangles == 1U);

  MeshLodSetOptions options;
  options.baseCellSize = 1.0;
  options.maxAdditionalLevels = 1;
  MeshLodSet set;
  KIMIA_REQUIRE(kimia::generateMeshLodSet(quad, options, set) == MeshLodSetStatus::Generated);
  KIMIA_REQUIRE(set.levels.size() == 2U);
  KIMIA_REQUIRE(kimia::test::near(set.levels[1].positionErrorBound, 0.005));
  KIMIA_REQUIRE(kimia::test::near(set.levels[1].cellSize, 1.0));
}

KIMIA_TEST(mesh_lod_set_rejects_bad_options_transactionally) {
  MeshData source = grid(9U);
  const MeshData original = source;
  MeshLodSet set;
  set.levels.emplace_back();
  set.levels[0].mesh.name = "sentinel";
  set.levels[0].mesh.positions.push_back({42.0, 0.0, 0.0});
  set.levels[0].mesh.normals.push_back({0.0, 0.0, 1.0});
  set.levels[0].mesh.indices.insert(set.levels[0].mesh.indices.end(), {0U, 0U, 0U});
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  MeshLodSetOptions options;
  options.baseCellSize = 0.25;
  for (double badBase : {0.0, -1.0, nan, inf}) {
    options.baseCellSize = badBase;
    KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::InvalidInput);
    requireSentinel(set);
  }
  options.baseCellSize = 0.25;
  for (double badFactor : {1.0, 0.5, nan, inf}) {
    options.cellSizeFactor = badFactor;
    KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::InvalidInput);
    requireSentinel(set);
  }
  options.cellSizeFactor = 2.0;
  for (int badLevels : {0, 9, -1}) {
    options.maxAdditionalLevels = badLevels;
    KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::InvalidInput);
    requireSentinel(set);
  }
  options.maxAdditionalLevels = 3;
  options.maxVerticesPerLevel = 5U;
  KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::BudgetExceeded);
  requireSentinel(set);
  options.maxVerticesPerLevel = 1000000U;

  MeshData triangle;
  triangle.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  triangle.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  triangle.indices = {0U, 1U, 2U};
  KIMIA_REQUIRE(kimia::generateMeshLodSet(triangle, options, set) == MeshLodSetStatus::NotApplicable);
  requireSentinel(set);
  MeshData bad = source;
  bad.positions[0].x = nan;
  KIMIA_REQUIRE(kimia::generateMeshLodSet(bad, options, set) == MeshLodSetStatus::InvalidInput);
  requireSentinel(set);
  KIMIA_REQUIRE(sameMesh(source, original));
}

KIMIA_TEST(mesh_lod_select_by_error_tolerance) {
  MeshLodSet set;
  for (f64 bound : {0.0, 0.5, 1.5, 3.0}) {
    set.levels.emplace_back();
    set.levels.back().positionErrorBound = bound;
  }
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, 0.25) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, 0.5) == 1U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, 1.4) == 1U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, 1.5) == 2U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, 100.0) == 3U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, -1.0) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, std::numeric_limits<double>::quiet_NaN()) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(set, std::numeric_limits<double>::infinity()) == 0U);
  MeshLodSet nonMonotone;
  for (f64 bound : {0.0, 3.0, 1.0, 2.0}) {
    nonMonotone.levels.emplace_back();
    nonMonotone.levels.back().positionErrorBound = bound;
  }
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(nonMonotone, 2.5) == 3U);  // coarsest within budget
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(nonMonotone, 1.5) == 2U);
  MeshLodSet empty;
  KIMIA_REQUIRE(kimia::selectMeshLodByErrorTolerance(empty, 10.0) == 0U);
}

KIMIA_TEST(mesh_lod_select_by_distance) {
  MeshLodSet set;
  for (f64 bound : {0.0, 0.5, 1.5, 3.0}) {
    set.levels.emplace_back();
    set.levels.back().positionErrorBound = bound;
  }
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 100.0, 0.01) == 1U);  // allowed 1.0
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 200.0, 0.01) == 2U);  // allowed 2.0
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 400.0, 0.01) == 3U);  // allowed 4.0
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 0.0, 0.01) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, -5.0, 0.01) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 100.0, 0.0) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 100.0, -0.01) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, 100.0, std::numeric_limits<double>::quiet_NaN()) == 0U);
  KIMIA_REQUIRE(kimia::selectMeshLodByDistance(set, std::numeric_limits<double>::infinity(), 0.01) == 0U);
}

KIMIA_TEST(mesh_lod_set_levels_render_equal_when_plane_fills_frame) {
  // The plane extends far beyond the view, so clustering the outer boundary
  // cannot change coverage; an ambient-only render must be pixel-identical.
  MeshData source = grid(41U);
  for (auto& p : source.positions) { p.x *= 3.0; p.y *= 3.0; }
  MeshLodSetOptions options;
  options.baseCellSize = 0.3;
  options.maxAdditionalLevels = 2;
  MeshLodSet set;
  KIMIA_REQUIRE(kimia::generateMeshLodSet(source, options, set) == MeshLodSetStatus::Generated);
  KIMIA_REQUIRE(set.levels.size() == 3U);
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.lightColor = {0.0, 0.0, 0.0};
  scene.ambient = 1.0;
  kimia::Image reference, coarse;
  scene.objects.push_back({&source, {}, {0.3, 0.5, 0.7}, 0.5});
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 160, 160, {}, reference));
  scene.objects[0].mesh = &set.levels[2].mesh;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 160, 160, {}, coarse));
  KIMIA_REQUIRE(reference.pixels == coarse.pixels);
}

// --- lazy cache with distance-based selection ---

KIMIA_TEST(mesh_lod_cache_selects_by_distance_and_caches_once) {
  const MeshData source = grid(33U);
  const MeshData original = source;
  kimia::MeshLodCacheOptions options;
  options.baseCellSize = 0.15;
  options.cellSizeFactor = 2.0;
  options.maxAdditionalLevels = 3;
  options.errorSlope = 0.05;
  kimia::MeshLodCache cache(options);
  const auto zero = cache.select(source, 0.0);
  KIMIA_REQUIRE(zero.mesh == &source && !zero.usedLevel && zero.positionErrorBound == 0.0 && zero.levelIndex == 0U);
  const auto tiny = cache.select(source, 0.001);
  KIMIA_REQUIRE(tiny.mesh == &source && !tiny.usedLevel);
  for (double distance : {0.5, 1.0, 2.0, 5.0, 20.0}) {
    const auto selection = cache.select(source, distance);
    KIMIA_REQUIRE(selection.mesh != nullptr && selection.mesh->triangleCount() <= source.triangleCount());
    if (selection.usedLevel) {
      KIMIA_REQUIRE(selection.mesh != &source && selection.levelIndex > 0U);
      KIMIA_REQUIRE(selection.positionErrorBound <= options.errorSlope * distance + 1e-12);
      KIMIA_REQUIRE(std::isfinite(selection.positionErrorBound));
    } else {
      KIMIA_REQUIRE(selection.mesh == &source && selection.positionErrorBound == 0.0);
    }
  }
  const auto repeat = cache.select(source, 20.0);
  KIMIA_REQUIRE(repeat.usedLevel);
  KIMIA_REQUIRE(cache.stats().setsBuilt == 1U);
  KIMIA_REQUIRE(cache.stats().selectionCalls == 8U);
  KIMIA_REQUIRE(cache.stats().levelSelections >= 1U);
  KIMIA_REQUIRE(cache.stats().failedMeshes == 0U);
  KIMIA_REQUIRE(cache.stats().sourceTriangles == 8U * source.triangleCount());
  KIMIA_REQUIRE(cache.stats().selectedTriangles < cache.stats().sourceTriangles);
  KIMIA_REQUIRE(sameMesh(source, original));  // sources are never mutated
}

KIMIA_TEST(mesh_lod_cache_fails_safe_and_remembers_failures) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const MeshData source = grid(9U);
  kimia::MeshLodCacheOptions options;
  options.baseCellSize = 0.25;
  options.errorSlope = 0.05;
  kimia::MeshLodCache good(options);
  KIMIA_REQUIRE(good.select(source, nan).mesh == &source);
  KIMIA_REQUIRE(good.select(source, -1.0).mesh == &source);
  KIMIA_REQUIRE(good.stats().setsBuilt == 0U && good.stats().failedMeshes == 0U);

  MeshData triangle;
  triangle.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  triangle.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  triangle.indices = {0U, 1U, 2U};
  KIMIA_REQUIRE(good.select(triangle, 10.0).mesh == &triangle);
  KIMIA_REQUIRE(good.select(triangle, 10.0).mesh == &triangle);
  KIMIA_REQUIRE(good.stats().failedMeshes == 1U);  // remembered, not retried
  KIMIA_REQUIRE(good.stats().setsBuilt == 0U);

  MeshData bad = source;
  bad.positions[0].x = nan;
  KIMIA_REQUIRE(good.select(bad, 10.0).mesh == &bad);
  KIMIA_REQUIRE(good.select(bad, 10.0).mesh == &bad);
  KIMIA_REQUIRE(good.stats().failedMeshes == 2U);

  kimia::MeshLodCacheOptions invalid;
  invalid.baseCellSize = 0.0;
  invalid.errorSlope = 0.05;
  kimia::MeshLodCache badOptions(invalid);
  KIMIA_REQUIRE(badOptions.select(source, 10.0).mesh == &source);
  invalid = options;
  invalid.errorSlope = nan;
  kimia::MeshLodCache badSlope(invalid);
  KIMIA_REQUIRE(badSlope.select(source, 10.0).mesh == &source);
  invalid = options;
  invalid.maxAdditionalLevels = 0;
  kimia::MeshLodCache badLevels(invalid);
  KIMIA_REQUIRE(badLevels.select(source, 10.0).mesh == &source);
  KIMIA_REQUIRE(badOptions.stats().setsBuilt == 0U && badSlope.stats().setsBuilt == 0U &&
                badLevels.stats().setsBuilt == 0U);
}

KIMIA_TEST(mesh_lod_cache_clear_resets_cache_and_stats) {
  const MeshData source = grid(33U);
  kimia::MeshLodCacheOptions options;
  options.baseCellSize = 0.15;
  options.errorSlope = 0.05;
  kimia::MeshLodCache cache(options);
  KIMIA_REQUIRE(cache.select(source, 20.0).usedLevel);
  KIMIA_REQUIRE(cache.stats().setsBuilt == 1U && cache.stats().levelSelections == 1U);
  cache.clear();
  KIMIA_REQUIRE(cache.stats().setsBuilt == 0U && cache.stats().selectionCalls == 0U);
  KIMIA_REQUIRE(cache.select(source, 20.0).usedLevel);  // rebuilt after clear
  KIMIA_REQUIRE(cache.stats().setsBuilt == 1U);
}
