#pragma once

#include <kimia/GraphicsTypes.h>

namespace kimia {

enum class PlanarGridLodStatus { Generated, NotApplicable, InvalidInput, BudgetExceeded };

// Automatically recognizes a row-major, axis-aligned, rectangular planar
// grid, validates every cell, and builds an alternate two-triangle render mesh.
// This deliberately narrow case preserves the planar surface and winding in
// real arithmetic; every vertex must have identical finite normals and either
// no UVs or identical finite UVs. Source material/name are copied. Rows and
// columns may be nonuniformly spaced but must be strictly monotonic.
//
// A generated mesh is NOT automatically used by any renderer. It is NOT a
// substitute for a collider, skinned/deforming geometry, per-face shading,
// transparent surfaces, or arbitrary textured/normal-mapped geometry. Even
// for eligible surfaces, interpolation, flat triangle shading, raster edges,
// depth, shadows and finite precision may differ; callers must validate the
// intended passes and visual result. Bounds on geometry are not bounds on
// shading error. Rebuild/invalidate if any source data changes.
//
// Rejects unrecognized topology, mixed winding, overlaps/holes within the
// grid, varying attributes, aliasing input/output, malformed input and grids
// over maxVertices. On failure out is unchanged. Allocation failures may
// throw, with out unchanged.
PlanarGridLodStatus generatePlanarGridLod(const MeshData& source, MeshData& out,
                                          usize maxVertices = 1000000U);

}  // namespace kimia
