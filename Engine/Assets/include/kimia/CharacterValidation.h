#pragma once

// KIMIA Engine — KCHAR/KANIM quality validation (stage 44)
//
// The parsers guarantee a file is *readable*; these validators answer the
// harder question the pipeline actually needs: is this character
// *animatable* — sane hierarchy, weights that deform the way the author
// meant, clips that loop and contact the ground the way they claim?
//
// Everything here is measurement, not opinion: each issue carries a stable
// machine-readable `code`, the affected part/bone/first vertex, and a
// message built from the measured numbers. Thresholds live in the options
// structs so a project can tighten them without recompiling the checks.
//
// Severity policy: Error = the asset fails to load/bind, or deforms
// invalidly (bad indices, wild weights, broken hierarchy). Warning = it
// plays, but the measurement says the deformation or motion is suspect
// (unused bones, cross-branch blends, loop seams, foot slide). Validators
// never modify the asset.

#include <kimia/CharacterFormats.h>
#include <kimia/Skeleton.h>
#include <kimia/Types.h>

#include <string>
#include <vector>

namespace kimia {
namespace assets {

enum class ValidationSeverity { Error, Warning };

struct ValidationIssue {
  ValidationSeverity severity = ValidationSeverity::Warning;
  std::string code;     // stable: "duplicate_bone_name", "skin_weight_sum", ...
  std::string message;  // human-actionable, built from measured values
  std::string part;     // character part name, "" when not part-specific
  std::string bone;     // bone name, "" when not bone-specific
  i64 vertex = -1;      // first offending vertex, -1 when not vertex-specific
  usize occurrences = 1U;  // aggregated count for repeated findings
};

// --- Character validation ---------------------------------------------------

struct CharacterValidationOptions {
  // |sum(weights) - 1| above this is a skin_weight_sum error. The text
  // parser enforces 1e-6 at load; this looser default is for in-code assets
  // (generators, importers) that produce weights programmatically.
  f64 weightSumTolerance = 1e-3;
  // Triangle area (m^2) below this counts as degenerate.
  f64 degenerateAreaEpsilon = 1e-12;
  bool warnUnusedBones = true;
  bool warnRigidParts = true;          // part carries no skin weights at all
  bool warnRigidVertices = true;       // zero-weight vertex inside a skinned part
  bool warnCrossBranchBlends = true;   // influences from unrelated subtrees
};

struct CharacterValidationReport {
  std::vector<ValidationIssue> issues;
  usize bones = 0U;
  usize parts = 0U;
  usize vertices = 0U;
  usize triangles = 0U;
  usize skinnedVertices = 0U;   // total weight > 0
  usize rigidVertices = 0U;     // total weight == 0 (bind pose, unskinned)
  usize blendedVertices = 0U;   // more than one positive influence
  usize unusedBones = 0U;       // never referenced by any skin weight

  bool ok() const;              // no Error-severity issues
  usize errorCount() const;
  usize warningCount() const;
  const ValidationIssue* firstError() const;
};

CharacterValidationReport validateCharacter(const CharacterAsset& character,
                                            const CharacterValidationOptions& options = {});

// --- Animation validation ---------------------------------------------------

struct AnimationValidationOptions {
  f64 maxKeyPositionJump = 0.5;             // metres between consecutive keys (local space)
  f64 maxRotationStepDegrees = 150.0;       // angle between consecutive key quaternions
  f64 maxAngularVelocityDegrees = 1440.0;   // degrees per second between keys
  f64 loopSeamPositionTolerance = 0.05;     // metres, first-key vs end pose (looping clips)
  f64 loopSeamRotationToleranceDegrees = 10.0;
  bool checkRootMotion = true;
  // Bone names treated as feet for the slide measurement (looked up in the
  // target skeleton; absent names are skipped, not errors).
  std::vector<std::string> footBones = {"LeftFoot", "RightFoot"};
  i32 footSlideSamples = 60;
  // A foot counts as contacting when its world Y is within this many metres
  // of the lowest sampled foot height (bind-space assumption: the clip plays
  // the skeleton in its own space, ground at the feet's rest height).
  f64 footContactBand = 0.04;
};

struct AnimationValidationReport {
  std::vector<ValidationIssue> issues;
  usize tracks = 0U;
  usize keys = 0U;
  f64 maxPositionJump = 0.0;                 // metres
  f64 maxRotationStepDegrees = 0.0;
  f64 maxAngularVelocityDegrees = 0.0;
  bool loopSeamChecked = false;
  f64 loopSeamMaxPositionError = 0.0;        // metres
  f64 loopSeamMaxRotationErrorDegrees = 0.0;
  bool footSlideMeasured = false;
  // Treadmill-space slide speed: the clip's own space has a static root, so
  // a contacting foot's horizontal speed IS its slide speed under the
  // assumption that the body root translates at the matching stride speed.
  // Read it as "how fast the foot moves while it should be planted", not as
  // a world-space measurement.
  f64 maxFootSlideSpeed = 0.0;               // m/s during contact
  f64 meanFootSlideSpeed = 0.0;              // m/s during contact
  bool rootTrackPresent = false;
  f64 rootTravel = 0.0;                      // max distance between root keys (m)
  usize matchedTracks = 0U;                  // with target: tracks that bind
  usize unmatchedTracks = 0U;
  usize untrackedBones = 0U;                 // with target: bones no track drives

  bool ok() const;
  usize errorCount() const;
  usize warningCount() const;
  const ValidationIssue* firstError() const;
};

// `target` is optional: without it, only clip-intrinsic checks run (keys,
// continuity, seam, events). With it, binding compatibility, missing
// tracks, root motion and foot slide are measured against that skeleton.
AnimationValidationReport validateAnimation(const KanimClip& clip, const Skeleton* target = nullptr,
                                            const AnimationValidationOptions& options = {});

// --- Deformation measurement --------------------------------------------------

// Compares a posed mesh against its bind pose over the same topology:
// per-edge stretch (posed length / bind length). Values near 1 deform
// rigidly; a large maximum means some triangles are being torn or squashed
// at this pose — the measurable form of "the mesh broke while animating".
struct DeformationReport {
  bool valid = false;               // same vertex count, sane indices
  usize edges = 0U;
  f64 maxStretch = 0.0;
  f64 meanStretch = 0.0;
  usize worstEdgeA = 0U;            // vertex indices of the worst edge
  usize worstEdgeB = 0U;
  f64 maxCompression = 0.0;         // smallest stretch seen (1 = none)
};

DeformationReport measureDeformation(const MeshData& bindPose, const MeshData& posed);

}  // namespace assets
}  // namespace kimia
