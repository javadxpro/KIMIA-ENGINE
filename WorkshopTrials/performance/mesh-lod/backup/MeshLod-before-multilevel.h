#pragma once

#include <kimia/GraphicsTypes.h>

namespace kimia {

enum class MeshLodStatus { Generated, NotApplicable, InvalidInput, BudgetExceeded };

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
MeshLodStatus generateVertexClusterLod(const MeshData& source, f64 cellSize, MeshData& out,
                                       usize maxVertices = 1000000U);

}  // namespace kimia
