// KIMIA Engine — Automatic mesh LOD selection (انتخاب خودکار سطح LOD)
//
// Camera-distance level selection with hysteresis, wired into the software
// quality flow (SoftwareQualityRequest). LOD GENERATION lives elsewhere
// (kimia/MeshLod.h generateVertexClusterLod, kimia/PlanarGridLod.h
// generatePlanarGridLod); this header decides WHICH level renders.
//
// Spec (single source of truth):
//
// * A MeshLodChain lists levels coarse-ward: levels[0] is full detail and
//   each later index is coarser. switchDistances[i] (world units, >= 0) is
//   the camera distance at which level i+1 becomes the candidate; there are
//   exactly levels.size() - 1 entries and they are non-decreasing.
// * Candidate level at distance d: the largest k with
//   (k == 0 or d >= switchDistances[k - 1]).
// * Hysteresis (band fraction `hysteresis` in 0..0.5): moving to a COARSER
//   level happens immediately at its threshold; moving to a FINER level
//   (candidate k < current) happens only when
//   d < (1 - hysteresis) * switchDistances[k]. hysteresis = 0 is the pure
//   candidate rule. The active level is remembered per state key and `reset`
//   clears that memory.
// * Distance = |cameraPosition - object position|, with the object position
//   taken as the model matrix's translation column (the affine image of the
//   origin).
// * A missing chain for an object keeps its mesh (not an error). A malformed
//   chain (empty levels, a null level, sizes mismatched, a negative or
//   non-decreasing-violating switchDistances entry) fails the call before
//   any rendering.
// * State keys: `selectForScene` keys the hysteresis memory by the object's
//   BASE mesh pointer, so instances that share one mesh also share one
//   hysteresis state; use `select` with a custom key for per-instance state.
#pragma once

#include <kimia/Mesh.h>
#include <kimia/Renderer.h>
#include <kimia/Types.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace kimia {

struct MeshLodChain {
  std::vector<const MeshData*> levels;
  std::vector<f64> switchDistances;
};

// Strict chain validation; `error` explains the first problem found.
bool validateMeshLodChain(const MeshLodChain& chain, std::string& error);

class MeshLodSelector final {
 public:
  struct Config {
    f64 hysteresis = 0.1;  // 0..0.5; 0 disables the band
  };

  MeshLodSelector();
  explicit MeshLodSelector(const Config& config);

  // Drops all hysteresis memory.
  void reset();

  // Core stateful step: picks the level for one object at `distance`.
  // The chain must be valid (validateMeshLodChain); returns nullptr and
  // leaves the state untouched on an invalid chain or invalid config.
  const MeshData* select(const void* stateKey, const MeshLodChain& chain,
                         f64 distance);

  // Convenience for the render flow: copies `scene` into `out`, replacing
  // each object's mesh with its selected level (objects without a chain
  // entry are copied unchanged). `out` is only replaced on success and
  // `replacements` counts the swapped meshes. On failure `out` is unchanged
  // and `error` explains why.
  bool selectForScene(const RenderScene& scene,
                      const std::unordered_map<const MeshData*, MeshLodChain>& chains,
                      RenderScene& out, usize& replacements, std::string& error);

 private:
  Config config_;
  std::unordered_map<const void*, i32> activeLevels_;
};

}  // namespace kimia
