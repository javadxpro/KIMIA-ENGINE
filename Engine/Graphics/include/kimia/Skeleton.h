#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Mat4.h>
#include <kimia/Quat.h>
#include <kimia/Vec.h>

#include <string>
#include <vector>

namespace kimia {

class JobSystem;

// --- Skeletons and skinning (stage 25) ---
//
// A skeleton is a flat array of bones. Every bone names its parent by index
// and a parent ALWAYS comes before its children, so one forward pass builds
// every world matrix — no recursion, no sorting at draw time.
//
// Two matrices matter per bone:
//   * the bind pose (where the bone was when the mesh was attached), kept as
//     its inverse because that is the only form skinning ever needs;
//   * the current local pose, which animation writes.
//
// A vertex is bound to at most kMaxBoneInfluences bones with weights that
// sum to 1. That is the usual game budget: four bones is enough for a
// shoulder or a hip, and it keeps the skinning loop tight.

inline constexpr u32 kMaxBoneInfluences = 4U;

// A bone with no parent (a root).
inline constexpr i32 kNoParentBone = -1;

// A local position/rotation/scale, kept apart from Scene's Transform so the
// Graphics module does not depend on Scene.
struct Transform3D {
  Vec3 position{0.0, 0.0, 0.0};
  Quat rotation{};
  Vec3 scale{1.0, 1.0, 1.0};

  Mat4 toMat4() const { return Mat4::translation(position) * rotation.toMat4() * Mat4::scaling(scale); }
};

struct Bone {
  std::string name;
  i32 parent = kNoParentBone;  // index into Skeleton::bones, always < own index
  // Where this bone sits relative to its parent in the rest pose.
  Transform3D restPose;
  // Inverse of the bone's world matrix in the bind pose. Skinning needs the
  // inverse only, so it is stored ready to use.
  Mat4 inverseBindPose;
};

struct Skeleton {
  std::vector<Bone> bones;

  usize boneCount() const { return bones.size(); }
  bool isEmpty() const { return bones.empty(); }

  // Index of a bone by name, or -1. Linear: skeletons are small and this is
  // used when loading, not per frame.
  i32 findBone(const std::string& name) const;

  // True when every parent index is valid AND appears before its child, so
  // a single forward pass is enough to pose the whole skeleton.
  bool isValid() const;
};

// Per-vertex bone binding. `bones[i]` is an index into Skeleton::bones and
// `weights[i]` how much it pulls; unused slots have weight 0.
struct VertexSkin {
  u32 bones[kMaxBoneInfluences] = {0U, 0U, 0U, 0U};
  f64 weights[kMaxBoneInfluences] = {0.0, 0.0, 0.0, 0.0};

  f64 totalWeight() const;
  // Scales the weights so they sum to 1. A vertex with no influences at all
  // is left alone (skinning treats it as rigid).
  void normalize();
};

// A mesh plus the skeleton it is bound to. The mesh positions/normals are
// the BIND POSE: skinning writes a posed copy rather than editing them, so
// the same asset can be posed many times.
struct SkinnedMesh {
  MeshData bindMesh;
  Skeleton skeleton;
  std::vector<VertexSkin> skins;  // one per bindMesh vertex

  bool isValid() const;
};

// --- Animation ---

// One keyframe of a bone's local transform.
struct BoneKey {
  f64 time = 0.0;  // seconds from the start of the clip
  Transform3D pose;
};

// Every keyframe for a single bone.
struct BoneTrack {
  i32 bone = kNoParentBone;   // index into Skeleton::bones
  std::vector<BoneKey> keys;  // sorted by time, at least one
};

struct AnimationClip {
  std::string name;
  f64 duration = 0.0;  // seconds; 0 for a single-pose clip
  bool loop = true;
  std::vector<BoneTrack> tracks;

  bool isEmpty() const { return tracks.empty(); }
};

// Blends two local bone transforms (linear position/scale, shortest-arc
// spherical rotation). Runtime clip cross-fades and keyframe sampling use the
// same operation, so a transition never snaps at a joint.
Transform3D blendTransforms(const Transform3D& from, const Transform3D& to, f64 amount);

// Samples one track at `time`, interpolating between the surrounding keys
// (linear for position/scale, slerp for rotation). Before the first key or
// after the last it holds that key — clamping is the caller's job via the
// clip's loop flag.
Transform3D sampleTrack(const BoneTrack& track, f64 time);

// Wraps `time` into the clip: looping clips repeat, one-shot clips stop at
// the end. Returns 0 for a clip with no duration.
f64 clipTime(const AnimationClip& clip, f64 time);

// Poses `skeleton` at `time` and writes one local transform per bone into
// `out` (resized to the bone count). Bones with no track keep their rest
// pose, so a clip that only animates an arm leaves the legs standing.
void samplePose(const Skeleton& skeleton, const AnimationClip& clip, f64 time, std::vector<Transform3D>& out);

// Turns local poses into a world matrix per bone (one forward pass; a
// parent is always already done). `localPoses` must have one entry per bone.
void computeWorldMatrices(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses,
                          std::vector<Mat4>& out);

// A live locator for gameplay, effects and editor tools. For a bone with
// children, `end` is the average child-joint position; for a leaf bone the
// joint itself is a stable point. This gives every named body bone a useful
// center in the current pose without inventing a second rig.
struct BoneMarker {
  std::string name;
  // `start/end/center` are in the skeleton's current space. The explicit
  // local aliases let a World query add entity/world transforms without
  // losing the source rig coordinates.
  Vec3 start{0.0, 0.0, 0.0};
  Vec3 end{0.0, 0.0, 0.0};
  Vec3 center{0.0, 0.0, 0.0};
  Vec3 localStart{0.0, 0.0, 0.0};
  Vec3 localEnd{0.0, 0.0, 0.0};
  Vec3 localCenter{0.0, 0.0, 0.0};
  f64 length = 0.0;
};

std::vector<BoneMarker> boneMarkers(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses);

// The matrices skinning actually multiplies by: worldMatrix * inverseBind
// for each bone. Pass these to skinMesh().
void computeSkinMatrices(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses,
                         std::vector<Mat4>& out);

// Analytic two-bone IK (stage 46): rotates the root+mid bones of a
// parent->child chain in `pose` (skeleton space, same space samplePose
// produces) so the end effector — a point rigidly attached to the mid
// bone, given at its bind position `endRest` — lands on `target`.
// `poleDir` (skeleton space) is the direction the mid joint bends toward.
// Reach is clamped to the chain length and the mid joint's flexion to
// [minFlexionDeg, maxFlexionDeg] (0 = straight, 180 = folded flat), so an
// unreachable target yields the closest legal pose instead of garbage.
// Returns false without touching the pose when the chain is degenerate
// (bad indices, mid not parented to root, zero-length bones).
// Assumes unit-scale bone transforms (true for engine character poses);
// `achievedEnd`, when given, receives the end point after the solve.
struct TwoBoneIKParams {
  i32 rootBone = -1;
  i32 midBone = -1;
  Vec3 endRest{};
  Vec3 target{};
  Vec3 poleDir{0.0, 0.0, 1.0};
  f64 minFlexionDeg = 0.0;
  f64 maxFlexionDeg = 150.0;
  // Phase 47 foot orientation: desired *surface* normal (skeleton space,
  // pointing away from the surface, e.g. ground normal). The end bone is
  // rotated about the achieved end point so its sole normal aligns to
  // -endNormal; position of the end point is preserved. Zero = disabled.
  Vec3 endNormal{};
  // Sole outward normal in bind-world space. Zero derives it from the end
  // bone's bind world rotation applied to (0,-1,0) (flat-footed bind).
  Vec3 soleNormalBind{};
  f64 endNormalWeight = 1.0;  // 0..1 slerp fraction toward full alignment
};

bool solveTwoBoneIK(const Skeleton& skeleton, std::vector<Transform3D>& pose, const TwoBoneIKParams& params,
                    Vec3* achievedEnd = nullptr);

// Deforms `mesh.bindMesh` by `skinMatrices` into `out`. Topology (indices,
// uvs, names) is copied unchanged; only positions and normals move.
//
// Contract:
// * Weights are normalized on the fly (a binding whose weights do not sum to
//   one still deforms correctly instead of shrinking). A vertex with no
//   influences at all (total weight <= kEpsilon) stays rigid at its bind
//   position. kMaxBoneInfluences is 4; further influences cannot be
//   represented in VertexSkin.
// * INPUT VALIDATION (strict): non-finite or negative weights, or a
//   nonzero-weight influence whose bone index is out of range, make the call
//   fail with `out` untouched. Nothing is silently repaired or dropped.
// * Normals blend per influence through the inverse transpose of each skin
//   matrix (correct under non-uniform scale; identical in direction to the
//   direct transform for rotation and uniform scale). A singular or
//   non-finite determinant falls back to the direct matrix transform for
//   that influence — a documented approximation, not the mathematically
//   defined value.
// * `jobs` (optional, phase 45): when given and the mesh is large enough,
//   vertex ranges skin on the pool in parallel. Per-vertex work is
//   independent, so results are bit-identical at any thread count; a
//   saturated pool simply finishes the remaining ranges on the caller.
//   nullptr (the default) is the original serial path.
bool skinMesh(const SkinnedMesh& mesh, const std::vector<Mat4>& skinMatrices, MeshData& out,
              JobSystem* jobs = nullptr);

// The whole chain in one call: sample the clip at `time` and write the
// deformed mesh. Convenient for a renderer that just wants "this model, at
// this moment". `jobs` forwards to skinMesh (see above).
bool poseMesh(const SkinnedMesh& mesh, const AnimationClip& clip, f64 time, MeshData& out,
              JobSystem* jobs = nullptr);

// --- Stick figures for animation-only files ---
//
// An animation-only FBX (a bare Mixamo-style rig) has a skeleton but no
// mesh, so there is nothing to skin. This builds a plain jointed figure —
// one stretched box per bone plus a cube on every joint — from the live
// joint positions, the way motion-capture previews draw a performer.
// `joints` must hold one world position per bone (samplePose followed by
// computeWorldMatrices); `thickness` is the stick width in the joints'
// units. Zero or negative picks 2% of the figure's own span, so a
// centimetre-authored rig and a metre-authored rig draw the same.
MeshData skeletonStickMesh(const Skeleton& skeleton, const std::vector<Vec3>& joints, f64 thickness = 0.035);

// One world position per bone in the rest pose — for measuring a bare rig
// (import fit, picking span) without playing anything.
std::vector<Vec3> restJointPositions(const Skeleton& skeleton);

// --- Posing a figure without a model (stage 33) ---
//
// The engine must never invent game CONTENT, but a character still has to
// be visible before anyone has supplied an FBX. These build a plain
// jointed figure — a rig, not a character — so the players on the pitch
// have arms and legs that move instead of being boxes that slide about.
// Bring your own model and it replaces this entirely.

// The bones a walking figure needs, in the order makeFigureRig() builds
// them. Parents always come before children.
// One row per limb.
// clang-format off
enum class FigureBone : u32 {
  Hips = 0U, Chest, Head,
  LeftArm, LeftHand, RightArm, RightHand,
  LeftLeg, LeftFoot, RightLeg, RightFoot,
  Count,
};
// clang-format on

// A rig roughly `height` metres tall, standing at the origin with its feet
// on the ground. Every bone's rest pose and inverse bind matrix is filled
// in, so it can be posed immediately.
Skeleton makeFigureRig(f64 height = 1.7);

// How a figure is moving, which is all the engine needs to choose a pose.
struct FigureMotion {
  f64 speed = 0.0;  // metres per second along the ground
  f64 time = 0.0;   // seconds, for the swing cycle
  bool airborne = false;
  bool downed = false;  // arena: knocked out
  bool seated = false;  // on a curb, knees up (the lobby); wins over speed
};

// Poses `rig` for that motion: legs and arms swing when walking, the
// figure tucks when airborne, and lies flat when downed. Writes one local
// transform per bone.
void poseFigure(const Skeleton& rig, const FigureMotion& motion, std::vector<Transform3D>& out);

// A drawable segment of a posed figure: where a limb is and how long.
struct FigureLimb {
  Vec3 from{0.0, 0.0, 0.0};
  Vec3 to{0.0, 0.0, 0.0};
  f64 thickness = 0.08;
};

// Turns a posed rig into the segments to draw, in world space, for a
// figure standing at `position` and facing `yaw` radians. This is what a
// renderer with no skinned mesh uses.
void figureLimbs(const Skeleton& rig, const std::vector<Transform3D>& pose, const Vec3& position, f64 yaw,
                 std::vector<FigureLimb>& out);

// --- Hand-authored rigs (stage 35) ---
//
// A character whose bones the user drew, rather than the engine's default
// figure. Each bone is "from here to there" in the character's own space
// (feet at y = 0), which is how a person describes a limb and how the
// Workbench lets one be dragged.
struct CustomBone {
  std::string name;
  std::string parent;  // "" = a root
  Vec3 from{0.0, 0.0, 0.0};
  Vec3 to{0.0, 0.0, 0.0};
  f64 thickness = 0.08;
  f64 swing = 0.0;  // how much this bone swings when walking; sign = phase
};

// Poses a hand-authored rig and returns the segments to draw, in world
// space. Bones swing about their own start point, so a thigh pivots at the
// hip and takes its shin with it. A bone whose parent is missing is drawn
// where it was authored rather than dropped, so a half-built rig is still
// visible while you are building it.
void customFigureLimbs(const std::vector<CustomBone>& bones, const FigureMotion& motion, const Vec3& position,
                       f64 yaw, std::vector<FigureLimb>& out);

}  // namespace kimia
