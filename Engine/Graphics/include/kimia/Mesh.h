#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Skeleton.h>

#include <string>

namespace kimia {

// --- Primitive meshes (all CCW from outside, per-face normals) ---

// Cube centered at origin. 24 vertices / 36 indices (4 verts per face, no
// sharing, correct per-face normals). `size` is the full edge length.
MeshData makeCube(f64 size = 1.0);

// Quad in the XZ plane (facing +Y), centered at origin.
// 4 vertices / 6 indices.
MeshData makePlane(f64 width = 1.0, f64 depth = 1.0);

// UV sphere built as a latitude grid with a duplicated seam column (pole rows
// are rings of points so every vertex carries its own normal/uv).
// verts = (rings + 1) * (segments + 1), indices = rings * segments * 6.
// The reference sphere makeSphere(16, 8) = 153 vertices / 768 indices.
MeshData makeSphere(u32 rings = 16, u32 segments = 8);

// --- Wavefront OBJ (subset) ---
// Supports `v`, `vn`, `vt`, `f` (triangles and n-gon fans, negative indices,
// v/vt/vn triplets), `o`/`g` (name), `#` comments and blank lines. Faces are
// kept as authored (OBJ is CCW). UVs are stored with the OBJ convention
// v-flipped (0,0 at bottom) to match image row order (0,0 at top).
// `dedupe` merges identical vertex tuples (position+normal+uv).
//
// With `groups` (requires dedupe=false) the loader also reports the `usemtl`
// runs: contiguous face ranges sharing one material, with their vertex and
// index ranges inside `out`. Faces before the first `usemtl` are one group
// with an empty material name.
struct OBJFaceGroup {
  std::string material;  // usemtl value ("" = no material was active)
  usize vertexBegin = 0;
  usize vertexCount = 0;
  usize indexBegin = 0;
  usize indexCount = 0;
};

bool loadFromOBJText(const std::string& text, MeshData& out, std::string& error, bool dedupe = false,
                     std::vector<OBJFaceGroup>* groups = nullptr);
bool loadFromOBJFile(const std::string& path, MeshData& out, std::string& error, bool dedupe = false,
                     std::vector<OBJFaceGroup>* groups = nullptr);

// --- Deep validation (explicit; not the cheap hot-path isValid) -----------
//
// MeshData contract: positions and normals have equal, non-zero sizes; uvs is
// empty or matches positions; indices size is a multiple of 3; every value is
// finite; every index is in range. Policy for the rest is OPT-IN per option:
// a mesh with no triangles, exact zero-area triangles and unused vertices are
// reported; the first two are errors unless explicitly allowed. The function
// never modifies its input. `report` is written only on success.
struct MeshValidationOptions {
  bool allowEmpty = false;               // mesh without any triangle
  bool allowDegenerateTriangles = false; // exact zero-area triangles
  bool allowUnusedVertices = true;       // counted in the report, not an error
  usize maxTriangles = 1048576;          // format limit
};

struct MeshValidationReport {
  usize triangleCount = 0;
  usize degenerateTriangles = 0;
  usize unusedVertices = 0;
};

bool validateMeshData(const MeshData& mesh, std::string& error,
                      const MeshValidationOptions& options = MeshValidationOptions{},
                      MeshValidationReport* report = nullptr);

// Axis-aligned bounds of the positions. False (and no output) when the mesh
// has no positions or any position is non-finite.
bool meshBounds(const MeshData& mesh, Vec3& outMin, Vec3& outMax);

// --- Vertex deduplication (three explicit contracts) ---------------------
//
// 1. `dedupeVertices` (legacy, used by the FBX importer): merges tuples whose
//    position+normal+uv quantize to the same 1e-6 grid. APPROXIMATE: the
//    first occurrence's values survive and other merged vertices' data is
//    discarded (up to 1e-6 per component). Kept byte-compatible for the
//    importer; new code should pick the exact or explicit-epsilon variant.
void dedupeVertices(MeshData& mesh);

// 2. `dedupeVerticesExact`: merges ONLY bit-identical (position, normal, uv)
//    tuples (exact f64 bit patterns; -0.0 and +0.0 do not merge). Truly
//    lossless: every surviving vertex keeps its exact input values.
void dedupeVerticesExact(MeshData& mesh);

// 3. `dedupeVerticesApprox`: merges tuples that agree on a quantization grid
//    of `epsilon` per component (epsilon must be > 0 and finite, otherwise
//    the mesh is left unchanged). Like the legacy variant it is APPROXIMATE;
//    when `maxDisplacementOut` is provided it receives the largest distance
//    between a discarded vertex and the vertex that replaced it, so the
//    approximation error is measurable. On invalid indices the mesh is left
//    unchanged (transactional).
void dedupeVerticesApprox(MeshData& mesh, f64 epsilon,
                          f64* maxDisplacementOut = nullptr);

// Skinned variant: merges ONLY vertices whose geometry AND full bone binding
// (all bone indices and weights) are bit-identical. Vertices that share
// geometry but differ in any weight or bone index are never merged — a
// skinned mesh's deformation depends on the weights.
void dedupeSkinnedVertices(SkinnedMesh& mesh);

// --- KIMIA mesh text format v1 (round-trip safe) ---
//
//   # KIMIA mesh v1
//   name Cube
//   positions 24
//   x y z
//   ...
//   normals 24
//   ...
//   uvs 24
//   u v
//   ...
//   indices 36
//   a b c
//   ...
//
// `#` lines are comments; unknown keywords are skipped (tolerant load).
bool meshToText(const MeshData& mesh, std::string& out);
bool meshFromText(const std::string& text, MeshData& out, std::string& error);

}  // namespace kimia
