#pragma once

#include <kimia/GraphicsTypes.h>

#include <map>

namespace kimia {

enum class MeshLodStatus { Generated, NotApplicable, InvalidInput, BudgetExceeded };

struct MeshLodStats {
  f64 maxPositionDeviation = 0.0;
  usize droppedTriangles = 0U;
};

// Deterministic vertex-clustering LOD for arbitrary indexed triangle meshes.
// Vertices whose positions fall into the same axis-aligned cell of size
// cellSize are merged into one representative at their centroid; the
// representative normal is the normalized sum of the merged normals (first
// merged normal if the sum cancels) and the representative UV is the average
// of the merged UVs. Triangles whose three vertices collapse into fewer than
// two distinct clusters are dropped; surviving triangles keep their authored
// vertex order. Unreferenced vertices are dropped. name/materialName are
// copied.
//
// Conservative properties: output positions are centroids of source
// positions, so the output AABB stays inside the source AABB (up to
// floating-point rounding); output normals are unit length; output UVs stay
// inside the source UV range; the same input and cellSize always produce
// byte-identical output. Cell assignment itself is floating-point: a vertex
// lying exactly on a cell boundary can cluster differently after translation
// or rescaling of the source.
//
// A generated mesh is NOT automatically used by any renderer. It is NOT a
// substitute for a collider, skinned/deforming geometry, transparent
// surfaces, or per-face shading, and it is NOT error-bounded: clustering moves
// vertices, averages normals/UVs, can change raster coverage, silhouette,
// lighting and texture mapping, and can flip the geometric orientation of a
// surviving sliver triangle even though the authored winding order is kept.
// LOD switching can pop. Callers must validate the intended passes and the
// visual result. Rebuild/invalidate if any source data changes.
//
// Rejects malformed input (including non-finite attributes, zero-length
// normals, out-of-range indices), non-positive/non-finite cellSize, a cellSize
// so small that cell indices would overflow, and meshes over maxVertices
// (BudgetExceeded). Returns NotApplicable, with out unchanged, when nothing
// is simplified: no vertex merged and no triangle removed (single triangle,
// cellSize too coarse to leave any triangle, or cellSize so fine that nothing
// merges). On failure out is unchanged; allocation failures may throw, with
// out unchanged.
//
// If stats is non-null it is filled on Success with the measured maximum
// distance from any referenced source vertex to its cluster centroid (0 when
// nothing merged) and the number of dropped triangles. This distance is a
// provable bound on surface displacement for surviving triangles: every
// source point inside a surviving triangle stays within that distance of its
// decimated position (dropped triangles become holes). The bound never
// exceeds cellSize * sqrt(3) in exact arithmetic.
MeshLodStatus generateVertexClusterLod(const MeshData& source, f64 cellSize, MeshData& out,
                                       usize maxVertices = 1000000U, MeshLodStats* stats = nullptr);

// Multi-level LOD built from one source mesh. Every level is decimated
// INDEPENDENTLY from the original source (never from a coarser level), so each
// level's positionErrorBound is that level's own measured deviation and does
// not accumulate across levels. levels[0] is an exact copy of the source with
// bound 0; later levels use cell sizes baseCellSize, baseCellSize *
// cellSizeFactor, ... . Levels that do not simplify are skipped.
struct MeshLodLevel {
  MeshData mesh;
  f64 cellSize = 0.0;
  f64 positionErrorBound = 0.0;
};

struct MeshLodSet {
  std::vector<MeshLodLevel> levels;
};

struct MeshLodSetOptions {
  f64 baseCellSize = 0.0;      // required: finite and > 0
  f64 cellSizeFactor = 2.0;    // required: finite and > 1; triangle counts are
                               // provably non-increasing only for integer factors
  int maxAdditionalLevels = 3; // 1..8 required; total levels = 1 + generated additional
  usize maxVerticesPerLevel = 1000000U;
};

enum class MeshLodSetStatus { Generated, NotApplicable, InvalidInput, BudgetExceeded };

// On Success out is replaced and levels[0] equals source exactly. Returns
// NotApplicable, with out unchanged, when no additional level simplifies.
// Rejects invalid options/source and propagates BudgetExceeded; on every
// failure out and source are unchanged. Allocation failures may throw, with
// out unchanged.
MeshLodSetStatus generateMeshLodSet(const MeshData& source, const MeshLodSetOptions& options,
                                    MeshLodSet& out);

// Level-selection heuristics with no camera/projection knowledge; they only
// compare declared world-space error bounds. Both return the index of the
// COARSEST (highest-index) level whose positionErrorBound is within the
// allowed error, i.e. the largest saving that stays inside the budget; they
// return 0 when no generated level qualifies (including tolerance/distance 0
// or an invalid slope) and levels.size()-1 when all qualify. An empty set
// returns 0. Non-monotone bounds across levels are handled by searching all
// levels; the result is a quality/performance heuristic, not a guarantee.
usize selectMeshLodByErrorTolerance(const MeshLodSet& set, f64 tolerance);
usize selectMeshLodByDistance(const MeshLodSet& set, f64 distance, f64 errorSlope);

// --- lazy per-mesh LOD cache with distance-based selection ---

struct MeshLodCacheOptions {
  f64 baseCellSize = 0.0;      // required: finite and > 0
  f64 cellSizeFactor = 2.0;    // required: finite and > 1
  int maxAdditionalLevels = 3; // 1..8 required
  // Allowed position error at distance d is errorSlope * d (finite, >= 0).
  f64 errorSlope = 0.0;
  usize maxVerticesPerLevel = 1000000U;
};

struct MeshLodCacheStats {
  usize setsBuilt = 0;
  usize failedMeshes = 0;      // meshes remembered as not simplifiable/invalid
  usize selectionCalls = 0;
  usize levelSelections = 0;   // calls that used a level above 0
  usize selectedTriangles = 0;
  usize sourceTriangles = 0;   // what the sources would have cost per call
};

struct MeshLodSelection {
  const MeshData* mesh = nullptr;  // source, or a level mesh owned by the cache
  f64 positionErrorBound = 0.0;    // measured bound of the chosen level (0 = source)
  usize levelIndex = 0;
  bool usedLevel = false;
};

// Lazily builds and caches one MeshLodSet per source mesh, then selects per
// call the coarsest level within errorSlope * distance (equivalent to
// selectMeshLodByDistance) and otherwise the source. Fails safe to the source
// when options are invalid, distance is not finite/positive, the source does
// not simplify or is invalid, or generation failed earlier (failures are
// remembered and never retried). The cache is unbounded and keyed by mesh
// address: sources must stay alive and unmodified while cached; clear() drops
// all sets (returned pointers then dangle). Allocation failures may throw.
// Not thread-safe. Selection uses per-object distance only: no object size,
// projection, screen size or temporal smoothing, so screen-space error and
// LOD popping are the caller's problem to validate.
class MeshLodCache {
 public:
  explicit MeshLodCache(const MeshLodCacheOptions& options);
  MeshLodSelection select(const MeshData& source, f64 distance);
  const MeshLodCacheStats& stats() const noexcept { return stats_; }
  void clear();

 private:
  MeshLodCacheOptions options_;
  std::map<const MeshData*, MeshLodSet> sets_;
  std::map<const MeshData*, bool> failed_;
  MeshLodCacheStats stats_;
};

}  // namespace kimia
