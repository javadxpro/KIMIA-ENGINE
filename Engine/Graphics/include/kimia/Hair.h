// KIMIA Engine — strand-based hair: data contract, attachment, simulation
// and rendering.
//
// ============================== Scope ====================================
//
// This module implements REAL strand hair: every strand is a chain of
// points with its own thickness that becomes tapered tube geometry
// (`HairRenderMode::Strands`). A cheaper `CardsFallback` path exists and is
// deliberately VISUALLY DIFFERENT (wide flat ribbons per cluster); it is
// reported as `CardsFallback` in `HairRenderStatus` and is never presented
// as strand hair. `HairRenderMode::Off` disables hair entirely and leaves
// the scene untouched.
//
// ======================= Data contract ===================================
//
// Units are meters in the character's local bind space (the same space as
// `Skeleton::bones[i].restPose`). `HairStrand::points` is the rest shape,
// points[0] is the root and is pinned to its attachment. Thickness tapers
// linearly root -> tip. All numbers must be finite; a strand needs >= 2
// points and 0 < thicknessTip <= thicknessRoot. Invalid input is rejected
// with an error string; the engine never modifies its output on error
// (transactional).
//
// Attachment is BONE based: `bindHair` stores each point in the bone's
// local space, and `poseHairRigid` maps it through the bone's world
// matrix. That means the hair follows the head bone rigidly (translation,
// rotation, uniform scale) and does NOT follow per-vertex skin deformation
// of the scalp — a documented limitation. Rigid following is NOT a
// simulation; only `stepHairSim` is dynamics (verlet + length constraints +
// optional collision spheres + gravity).
//
// ====================== Quality and budget ==============================
//
// `HairBudget` caps strands / points / total segments; `validateHairAsset`
// enforces it at load time and `buildHairMesh` clamps again at render time
// (dropping overflow strands and saying so in `HairRenderStatus::reason`).
// Simulation can be switched off per scene (`HairSimSettings::enabled`);
// `hairCapability()` reports what this build actually implements and which
// platforms were actually verified (none of the mobile/desktop devices are
// verified in this CPU-only testbed — see its notes).
//
// ====================== Hair file loading ==============================
//
// A kchar asset may reference a hair file (`CharacterAsset::hairFile` +
// `hairBone`); that reference is PARSED AND VALIDATED but NEVER loaded by
// the character loader. Loading hair is an explicit, separate step
// (`loadHairFile`). The on-disk text (`parseHairText`) is an EXPERIMENTAL
// v1 interchange used by tests and tools; it is not a frozen final format.
#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Skeleton.h>
#include <kimia/Types.h>

#include <string>
#include <vector>

namespace kimia {

// ============================== Data ====================================

struct HairStrand {
  std::vector<Vec3> points;      // >= 2; points[0] = root (bind space)
  f64 thicknessRoot = 0.006;     // meters, radius at the root
  f64 thicknessTip = 0.0015;     // meters, radius at the tip (<= root)
  Vec3 color{0.14, 0.10, 0.07};  // diffuse albedo of this strand
};

struct HairAsset {
  std::string name;
  std::string attachmentBoneName;  // data-level reference (e.g. "Head")
  i32 attachmentBone = -1;       // Skeleton index; resolved at bind time
  std::vector<HairStrand> strands;
};

struct HairBudget {
  usize maxStrands = 20000;
  usize maxPointsPerStrand = 64;
  usize maxTotalSegments = 400000;  // sum(points-1) over all strands
};

// Validates finiteness, thickness, point counts, bone index (when
// `skeleton` is non-null) and the budget. On failure `error` explains and
// nothing is modified.
bool validateHairAsset(const HairAsset& asset, const Skeleton* skeleton,
                       const HairBudget& budget, std::string& error);

// ============================ Attachment ================================

struct HairBinding {
  bool bound = false;
  i32 boneIndex = -1;
  // Per strand, per point: the bind-space point expressed in the bone's
  // local space (world = boneWorldMatrix * boneLocalPoint).
  std::vector<std::vector<Vec3>> boneLocalPoints;
};

// Stores every strand point in the attachment bone's local space using the
// bone's bind-pose world matrix (computed from the skeleton's rest pose).
// Fails on invalid assets or missing bone.
bool bindHair(const HairAsset& asset, const Skeleton& skeleton,
              HairBinding& out, std::string& error);

// Maps the bound points through `boneWorld` (from computeWorldMatrices).
// Rigid: every point follows the bone. `outWorld` is fully replaced.
void poseHairRigid(const HairAsset& asset, const HairBinding& binding,
                   const std::vector<Mat4>& boneWorld,
                   std::vector<std::vector<Vec3>>& outWorld);

// ============================ Simulation ================================
//
// Verlet integration with per-segment length constraints (max stretch),
// shape stiffness toward the rigid pose, optional collision spheres and
// gravity. Roots stay pinned to the rigid pose. This is a deliberate,
// small, measurable approximation — NOT a full hair solver and NOT
// self-collision.

struct HairCollisionSphere {
  i32 boneIndex = -1;            // sphere rides this bone (-1 = static)
  Vec3 centerBoneLocal{0, 0, 0};
  f64 radius = 0.1;
};

struct HairSimSettings {
  bool enabled = true;
  Vec3 gravity{0.0, -9.81, 0.0};
  f64 damping = 0.06;            // per-substep velocity damping (0..1)
  f64 stiffness = 0.2;           // pull toward the rigid pose (0..1)
  f64 maxStretch = 1.02;         // segment length cap vs rest length
  usize substeps = 2;
  usize constraintIterations = 3;
  f64 teleportDistance = 0.75;   // root jump (m) => snap back to rigid
  f64 minTimestep = 1.0 / 480.0;
  f64 maxTimestep = 1.0 / 24.0;
  std::vector<HairCollisionSphere> collisions;
};

struct HairSimState {
  bool initialized = false;
  std::vector<std::vector<Vec3>> points;    // world space, current
  std::vector<std::vector<Vec3>> previous;  // verlet history
  std::vector<std::vector<f64>> restLength; // per segment
  std::vector<f64> restThicknessRoot;       // copies for NaN-safe rebuild
  std::vector<f64> restThicknessTip;
};

struct HairSimReport {
  bool anyReset = false;         // teleport or NaN recovery happened
  usize resetStrands = 0;
  usize clampedSegments = 0;     // length constraints applied
  f64 maxStretchObserved = 1.0;  // worst length / rest length seen
};

// Snap the state onto the given rigid pose (start of simulation, teleport,
// or recovery). `rigidPoints` is the output of poseHairRigid.
void resetHairSim(const std::vector<std::vector<Vec3>>& rigidPoints,
                  const HairAsset& asset, HairSimState& state);

// Advance one frame. `dt` is clamped into [minTimestep, maxTimestep]; a
// non-finite dt or rigid input triggers a full reset (reported, never a
// crash). Non-finite internal state is reset strand-by-strand. Returns
// false only when the arguments themselves are unusable (unbound state
// size mismatch), in which case `state` is reset to `rigidPoints`.
bool stepHairSim(const std::vector<std::vector<Vec3>>& rigidPoints,
                 f64 dt, const HairSimSettings& settings, HairSimState& state,
                 HairSimReport& report, std::string& error);

// Maps collision spheres through the current bone world matrices.
std::vector<HairCollisionSphere> hairCollisionSpheresWorld(
    const std::vector<HairCollisionSphere>& local,
    const std::vector<Mat4>& boneWorld);

// ============================= Rendering ================================

enum class HairRenderMode { Off, Strands, CardsFallback };

struct HairRenderSettings {
  HairRenderMode mode = HairRenderMode::Strands;
  usize radialSides = 3;         // tube cross-section (>= 3)
  f64 thicknessScale = 1.0;      // artistic thinning/thickening
  usize maxStrands = 20000;      // render budget; overflow is dropped
  usize cardClusters = 16;       // CardsFallback only
  usize cardSegments = 8;        // CardsFallback only
};

struct HairRenderStatus {
  HairRenderMode requested = HairRenderMode::Strands;
  HairRenderMode active = HairRenderMode::Strands;
  std::string reason;            // why active != requested ("" = none)
  usize strandsBuilt = 0;
  usize segmentsBuilt = 0;
  usize trianglesBuilt = 0;
};

// Builds renderable geometry from per-strand world points (simulated or
// rigid). `Strands` produces tapered tubes (the real strand path);
// `CardsFallback` produces wide ribbons per cluster of strands (visibly
// different, never claimed as strand hair); `Off` produces an empty mesh.
// Transactional: on error `out` is untouched.
bool buildHairMesh(const HairAsset& asset,
                   const std::vector<std::vector<Vec3>>& worldPoints,
                   const HairRenderSettings& settings,
                   const HairBudget& budget, MeshData& out,
                   HairRenderStatus& status, std::string& error);

// ============================ Capability ================================
//
// Honest capability report: what is implemented AND tested in this build
// versus what merely exists as code or was never run on a device. Nothing
// here is a promise of GPU or platform support.

struct HairCapability {
  bool strandGeometryCpu = true;   // buildHairMesh / HairRenderMode::Strands
  bool simulationCpu = true;       // stepHairSim
  bool cardsFallback = true;       // HairRenderMode::CardsFallback
  bool strandGeometryGpu = false;  // no GPU strand path in this build
  bool simulationGpu = false;      // no compute-solver in this build
  bool deviceVerifiedWindows = false;
  bool deviceVerifiedAndroid = false;
  bool selfCollision = false;      // intentionally out of scope
  const char* notes = "";
};

HairCapability hairCapability() noexcept;

// ==================== Experimental text interchange ====================
//
// `khair 1` text: a compact, test-oriented representation of HairAsset.
// EXPERIMENTAL — not the final format (the hair job keeps format authority
// with the user). Numbers use %.17g and parse/write round-trips are
// bit-exact. Hair text is never read implicitly: loadCharacterFile does
// not touch hair files.
//
//   khair 1
//   name <name>
//   attach <boneName>            # resolved against a Skeleton at bind time
//   strand <thicknessRoot> <thicknessTip> <r> <g> <b>
//   point <x> <y> <z>
//   ...
//   endstrand
//   ...
//   end
bool parseHairText(const std::string& text, HairAsset& out,
                   std::string& error, const Skeleton* skeleton = nullptr,
                   const HairBudget& budget = HairBudget{});
std::string writeHairText(const HairAsset& asset);
bool loadHairFile(const std::string& path, HairAsset& out, std::string& error,
                  const Skeleton* skeleton = nullptr,
                  const HairBudget& budget = HairBudget{});
bool saveHairFile(const std::string& path, const HairAsset& asset,
                  std::string& error);

}  // namespace kimia
