// KIMIA Engine — Surface detail synthesis (افزایندهٔ جزئیات هندسی سطح)
//
// Takes smooth/simple geometry (a few rocks side by side, plain shapes) and
// carves REAL surface relief into it: granular rock grain, crack networks
// and pits. This is NOT smoothing and NOT upscaling — the silhouette stays
// where it is; the surface gets depressions, cracks and grain.
//
// Pipeline (both steps are pure geometry math, deterministic per seed):
//
//   tessellate()      splits every triangle into 4 per level (linear
//                     midpoint split). The surface is geometrically
//                     UNCHANGED — only the vertex density grows so the
//                     detail pass has points to carve.
//   addSurfaceDetail() moves every vertex along its own normal by
//       grain   : high-frequency fBm bumps   (±grainAmplitude)  — rock grain
//       cracks  : narrow Voronoi-boundary grooves (≤ crackDepth) — real cracks
//       pits    : soft low-frequency depressions (≤ pitDepth)    — گودی
//
// Bounds are exact: the signed movement along the normal always stays in
// [-(grainAmplitude + pitDepth + crackDepth), +grainAmplitude]. Topology,
// materials and UVs are untouched. A failed call is transactional (out
// stays untouched); inputs are finite/range-checked; nothing is executed.
#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

struct TessellateOptions {
  u32 levels = 1;  // 1..4; faces x4 and vertices ~x4 per level
};

bool tessellate(const MeshData& in, const TessellateOptions& options, MeshData& out,
                std::string& error);
bool tessellate(const MeshData& in, u32 levels, MeshData& out, std::string& error);

struct DetailOptions {
  u32 seed = 1;
  // Granular rock grain (high-frequency bumps along the normal).
  f64 grainAmplitude = 0.02;
  f64 grainFrequency = 14.0;
  u32 grainOctaves = 3;
  // Crack network: grooves carved along Voronoi cell boundaries.
  f64 crackDepth = 0.05;
  f64 crackWidth = 0.06;  // noise-space width of the groove (0..1]
  f64 crackScale = 2.2;   // cells per unit of mesh space
  // Pits: soft depressions from low-frequency noise.
  f64 pitDepth = 0.035;
  f64 pitScale = 3.0;
};

bool addSurfaceDetail(const MeshData& in, const DetailOptions& options, MeshData& out,
                      std::string& error);

}  // namespace kimia
