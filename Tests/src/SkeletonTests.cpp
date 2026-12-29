#include <kimia/AssetPipeline.h>
#include <kimia/Animator.h>
#include <kimia/Skeleton.h>
#include <kimia_test.h>

#include <cmath>
#include <string>
#include <vector>

namespace {

using kimia::test::near;
using kimia::test::near3;

using kimia::AnimationClip;
using kimia::Bone;
using kimia::BoneKey;
using kimia::BoneTrack;
using kimia::Mat4;
using kimia::MeshData;
using kimia::Quat;
using kimia::Skeleton;
using kimia::SkinnedMesh;
using kimia::Transform3D;
using kimia::Vec3;
using kimia::VertexSkin;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::usize;

constexpr f64 kPi = 3.14159265358979323846;

// A two bone chain: root at the origin, tip one unit up. This is the same
// shape as the shipped skinned_bar.fbx, so the numbers line up.
Skeleton twoBoneChain() {
  Skeleton skeleton;
  Bone root;
  root.name = "root";
  root.parent = kimia::kNoParentBone;
  root.inverseBindPose = Mat4{};  // identity: the root is at the origin
  skeleton.bones.push_back(root);

  Bone tip;
  tip.name = "tip";
  tip.parent = 0;
  tip.restPose.position = Vec3{0.0, 1.0, 0.0};
  // The tip's bind pose is one unit up, so its inverse moves the world down.
  tip.inverseBindPose = Mat4::translation(Vec3{0.0, -1.0, 0.0});
  skeleton.bones.push_back(tip);
  return skeleton;
}

}  // namespace

// --- Stage 25: skeletons ---

KIMIA_TEST(skeleton_validity_requires_parents_before_children) {
  Skeleton good = twoBoneChain();
  KIMIA_REQUIRE(good.isValid());
  KIMIA_REQUIRE(good.boneCount() == 2U);
  KIMIA_REQUIRE(good.findBone("root") == 0);
  KIMIA_REQUIRE(good.findBone("tip") == 1);
  KIMIA_REQUIRE(good.findBone("nope") == kimia::kNoParentBone);

  // A child listed before its parent breaks the single forward pass.
  Skeleton backwards;
  Bone child;
  child.name = "child";
  child.parent = 1;  // points at a bone that comes later
  backwards.bones.push_back(child);
  Bone parent;
  parent.name = "parent";
  backwards.bones.push_back(parent);
  KIMIA_REQUIRE(!backwards.isValid());

  // An out-of-range parent is invalid too.
  Skeleton dangling;
  Bone lost;
  lost.name = "lost";
  lost.parent = 7;
  dangling.bones.push_back(lost);
  KIMIA_REQUIRE(!dangling.isValid());
}

KIMIA_TEST(skeleton_world_matrices_chain_through_parents) {
  const Skeleton skeleton = twoBoneChain();
  std::vector<Transform3D> pose(2);
  pose[0].position = Vec3{5.0, 0.0, 0.0};  // move the root sideways
  pose[1].position = Vec3{0.0, 1.0, 0.0};  // tip stays one up from the root

  std::vector<Mat4> world;
  kimia::computeWorldMatrices(skeleton, pose, world);
  KIMIA_REQUIRE(world.size() == 2U);
  // The root lands where it was put.
  KIMIA_REQUIRE(near3(world[0] * Vec3{0.0, 0.0, 0.0}, Vec3{5.0, 0.0, 0.0}));
  // The tip inherits the root's move AND keeps its own offset: 5 across,
  // 1 up. That is the whole point of a hierarchy.
  KIMIA_REQUIRE(near3(world[1] * Vec3{0.0, 0.0, 0.0}, Vec3{5.0, 1.0, 0.0}));
}

KIMIA_TEST(skeleton_skin_matrix_is_identity_in_the_bind_pose) {
  // A skeleton posed exactly at its bind pose must not move a single
  // vertex: worldMatrix * inverseBind has to come out as the identity.
  const Skeleton skeleton = twoBoneChain();
  std::vector<Transform3D> bindPose(2);
  bindPose[0] = skeleton.bones[0].restPose;
  bindPose[1] = skeleton.bones[1].restPose;

  std::vector<Mat4> skinMatrices;
  kimia::computeSkinMatrices(skeleton, bindPose, skinMatrices);
  KIMIA_REQUIRE(skinMatrices.size() == 2U);
  const Vec3 probe{0.3, 1.7, -0.4};
  for (const Mat4& matrix : skinMatrices) {
    KIMIA_REQUIRE(near3(matrix * probe, probe, 1e-12));
  }
}

// --- Animation sampling ---

KIMIA_TEST(animation_track_interpolates_between_keys) {
  BoneTrack track;
  track.bone = 0;
  BoneKey first;
  first.time = 0.0;
  first.pose.position = Vec3{0.0, 0.0, 0.0};
  track.keys.push_back(first);
  BoneKey last;
  last.time = 2.0;
  last.pose.position = Vec3{10.0, 0.0, 0.0};
  track.keys.push_back(last);

  // Exactly on the keys.
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, 0.0).position, Vec3{0.0, 0.0, 0.0}));
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, 2.0).position, Vec3{10.0, 0.0, 0.0}));
  // Half way is exactly half way.
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, 1.0).position, Vec3{5.0, 0.0, 0.0}));
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, 0.5).position, Vec3{2.5, 0.0, 0.0}));
  // Outside the range it holds the end keys rather than flying off.
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, -5.0).position, Vec3{0.0, 0.0, 0.0}));
  KIMIA_REQUIRE(near3(kimia::sampleTrack(track, 99.0).position, Vec3{10.0, 0.0, 0.0}));
}

KIMIA_TEST(animation_rotation_uses_the_short_way_round) {
  BoneTrack track;
  track.bone = 0;
  BoneKey first;
  first.time = 0.0;
  first.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, 0.0);
  track.keys.push_back(first);
  BoneKey last;
  last.time = 1.0;
  last.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, kPi * 0.5);
  track.keys.push_back(last);

  // Half way through a 90 degree turn is 45 degrees: a point on +X ends up
  // on the 45 degree diagonal.
  const Transform3D middle = kimia::sampleTrack(track, 0.5);
  const Vec3 turned = middle.rotation.toMat4() * Vec3{1.0, 0.0, 0.0};
  const f64 root2 = std::sqrt(0.5);
  KIMIA_REQUIRE(near3(turned, Vec3{root2, root2, 0.0}, 1e-9));
  // And the quaternion stays a unit one, which is what keeps meshes from
  // shearing as they animate.
  const f64 length = std::sqrt(middle.rotation.x * middle.rotation.x + middle.rotation.y * middle.rotation.y +
                               middle.rotation.z * middle.rotation.z + middle.rotation.w * middle.rotation.w);
  KIMIA_REQUIRE(near(length, 1.0, 1e-12));
}

KIMIA_TEST(animation_clip_transition_blends_position_and_rotation) {
  Transform3D from;
  Transform3D to;
  to.position = Vec3{2.0, 0.0, 0.0};
  to.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, kPi * 0.5);
  const Transform3D middle = kimia::blendTransforms(from, to, 0.5);
  KIMIA_REQUIRE(near3(middle.position, Vec3{1.0, 0.0, 0.0}));
  const f64 root2 = std::sqrt(0.5);
  const Vec3 turned = middle.rotation.toMat4() * Vec3{1.0, 0.0, 0.0};
  KIMIA_REQUIRE(near3(turned, Vec3{root2, root2, 0.0}, 1e-9));
}

KIMIA_TEST(animation_clip_loops_or_stops_at_the_end) {
  AnimationClip clip;
  clip.duration = 2.0;
  clip.loop = true;
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 0.5), 0.5));
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 2.0), 0.0));  // wrapped
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 2.5), 0.5));
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 6.5), 0.5));   // many loops later
  KIMIA_REQUIRE(near(kimia::clipTime(clip, -0.5), 1.5));  // played backwards

  clip.loop = false;
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 0.5), 0.5));
  KIMIA_REQUIRE(near(kimia::clipTime(clip, 9.0), 2.0));  // held at the end
  KIMIA_REQUIRE(near(kimia::clipTime(clip, -9.0), 0.0));

  // A clip with no duration is always at zero, never a divide by zero.
  AnimationClip still;
  KIMIA_REQUIRE(near(kimia::clipTime(still, 3.0), 0.0));
}

KIMIA_TEST(animation_untracked_bones_keep_their_rest_pose) {
  const Skeleton skeleton = twoBoneChain();
  AnimationClip clip;
  clip.duration = 1.0;
  BoneTrack track;
  track.bone = 1;  // only the tip is animated
  BoneKey key;
  key.time = 0.0;
  key.pose.position = Vec3{0.0, 3.0, 0.0};
  track.keys.push_back(key);
  clip.tracks.push_back(track);

  std::vector<Transform3D> pose;
  kimia::samplePose(skeleton, clip, 0.0, pose);
  KIMIA_REQUIRE(pose.size() == 2U);
  // The root was never mentioned, so it stands exactly where it rests.
  KIMIA_REQUIRE(near3(pose[0].position, skeleton.bones[0].restPose.position));
  // The tip follows its track.
  KIMIA_REQUIRE(near3(pose[1].position, Vec3{0.0, 3.0, 0.0}));
}

// --- Skinning ---

KIMIA_TEST(skin_weights_normalize_and_reject_bad_input) {
  VertexSkin skin;
  skin.bones[0] = 0U;
  skin.weights[0] = 3.0;
  skin.bones[1] = 1U;
  skin.weights[1] = 1.0;
  KIMIA_REQUIRE(near(skin.totalWeight(), 4.0));
  skin.normalize();
  KIMIA_REQUIRE(near(skin.weights[0], 0.75));
  KIMIA_REQUIRE(near(skin.weights[1], 0.25));
  KIMIA_REQUIRE(near(skin.totalWeight(), 1.0));

  // A vertex with no influences is left alone rather than dividing by zero.
  VertexSkin rigid;
  rigid.normalize();
  KIMIA_REQUIRE(rigid.totalWeight() == 0.0);

  // A mesh whose skin list does not match its vertices is invalid.
  SkinnedMesh mismatched;
  mismatched.skeleton = twoBoneChain();
  mismatched.bindMesh.positions.push_back(Vec3{0.0, 0.0, 0.0});
  mismatched.bindMesh.normals.push_back(Vec3{0.0, 1.0, 0.0});
  mismatched.bindMesh.indices = {0U, 0U, 0U};
  KIMIA_REQUIRE(!mismatched.isValid());
}

KIMIA_TEST(skin_moves_the_bound_half_and_leaves_the_rest_still) {
  // Two vertices: one owned by the root, one by the tip. Bending the tip
  // must move its vertex and leave the root's exactly where it was.
  SkinnedMesh mesh;
  mesh.skeleton = twoBoneChain();
  mesh.bindMesh.positions = {Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 2.0, 0.0}};
  mesh.bindMesh.normals = {Vec3{0.0, 1.0, 0.0}, Vec3{0.0, 1.0, 0.0}};
  mesh.bindMesh.indices = {0U, 1U, 0U};
  VertexSkin bottom;
  bottom.bones[0] = 0U;
  bottom.weights[0] = 1.0;
  VertexSkin top;
  top.bones[0] = 1U;
  top.weights[0] = 1.0;
  mesh.skins = {bottom, top};
  KIMIA_REQUIRE(mesh.isValid());

  // Bend the tip 90 degrees about Z.
  std::vector<Transform3D> pose(2);
  pose[1] = mesh.skeleton.bones[1].restPose;
  pose[1].rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, kPi * 0.5);

  std::vector<Mat4> matrices;
  kimia::computeSkinMatrices(mesh.skeleton, pose, matrices);
  MeshData posed;
  KIMIA_REQUIRE(kimia::skinMesh(mesh, matrices, posed));

  // The root's vertex never moves.
  KIMIA_REQUIRE(near3(posed.positions[0], Vec3{0.0, 0.0, 0.0}, 1e-12));
  // The tip's vertex was one unit above the joint; rotating 90 degrees
  // about Z swings it out to -X at the joint's height.
  KIMIA_REQUIRE(near3(posed.positions[1], Vec3{-1.0, 1.0, 0.0}, 1e-9));
  // The normal turned with it.
  KIMIA_REQUIRE(near3(posed.normals[1], Vec3{-1.0, 0.0, 0.0}, 1e-9));
  KIMIA_REQUIRE(near3(posed.normals[0], Vec3{0.0, 1.0, 0.0}, 1e-12));
  // Topology is untouched.
  KIMIA_REQUIRE(posed.indices == mesh.bindMesh.indices);
}

KIMIA_TEST(skin_at_the_bind_pose_reproduces_the_mesh_exactly) {
  SkinnedMesh mesh;
  mesh.skeleton = twoBoneChain();
  mesh.bindMesh.positions = {Vec3{0.2, 0.0, -0.3}, Vec3{0.7, 2.0, 0.4}};
  mesh.bindMesh.normals = {Vec3{0.0, 1.0, 0.0}, Vec3{1.0, 0.0, 0.0}};
  mesh.bindMesh.indices = {0U, 1U, 0U};
  VertexSkin bottom;
  bottom.bones[0] = 0U;
  bottom.weights[0] = 1.0;
  VertexSkin top;
  top.bones[0] = 1U;
  top.weights[0] = 1.0;
  mesh.skins = {bottom, top};

  std::vector<Transform3D> bindPose = {mesh.skeleton.bones[0].restPose, mesh.skeleton.bones[1].restPose};
  std::vector<Mat4> matrices;
  kimia::computeSkinMatrices(mesh.skeleton, bindPose, matrices);
  MeshData posed;
  KIMIA_REQUIRE(kimia::skinMesh(mesh, matrices, posed));
  // Not "close": the bind pose must give the vertices straight back.
  for (usize i = 0; i < mesh.bindMesh.positions.size(); ++i) {
    KIMIA_REQUIRE(near3(posed.positions[i], mesh.bindMesh.positions[i], 1e-12));
  }
}

// --- The real FBX ---

KIMIA_TEST(fbx_skinned_bar_loads_its_skeleton_and_animation) {
  std::string error;
  auto asset = kimia::assets::loadFBXSkinned("Tests/assets/skinned_bar.fbx", error);
  if (!asset.has_value()) {
    std::printf("SKIP: Tests/assets/skinned_bar.fbx not next to the test runner\n");
    return;
  }
  KIMIA_REQUIRE(asset->hasSkeleton());
  KIMIA_REQUIRE(asset->hasAnimation());

  // Exactly the two bones the asset defines — the FBX scene root must NOT
  // become a nameless extra bone.
  const Skeleton& skeleton = asset->skinned.skeleton;
  KIMIA_REQUIRE(skeleton.boneCount() == 2U);
  KIMIA_REQUIRE(skeleton.bones[0].name == "BoneRoot");
  KIMIA_REQUIRE(skeleton.bones[1].name == "BoneTip");
  KIMIA_REQUIRE(skeleton.bones[0].parent == kimia::kNoParentBone);
  KIMIA_REQUIRE(skeleton.bones[1].parent == 0);
  KIMIA_REQUIRE(skeleton.isValid());
  // The tip bone sits one unit up the bar.
  KIMIA_REQUIRE(near3(skeleton.bones[1].restPose.position, Vec3{0.0, 1.0, 0.0}, 1e-6));

  // The bar is a box: 6 quads = 12 triangles = 36 emitted vertices.
  KIMIA_REQUIRE(asset->skinned.bindMesh.positions.size() == 36U);
  KIMIA_REQUIRE(asset->skinned.bindMesh.indices.size() == 36U);
  KIMIA_REQUIRE(asset->skinned.isValid());
  // Every vertex is weighted, and every weight sums to one.
  for (const VertexSkin& skin : asset->skinned.skins) {
    KIMIA_REQUIRE(near(skin.totalWeight(), 1.0, 1e-6));
  }

  const AnimationClip& clip = asset->clips[0];
  KIMIA_REQUIRE(clip.name == "Bend");
  KIMIA_REQUIRE(near(clip.duration, 1.0, 1e-6));
  // Only the tip actually moves, so only it gets a track.
  KIMIA_REQUIRE(clip.tracks.size() == 1U);
  KIMIA_REQUIRE(clip.tracks[0].bone == 1);
  KIMIA_REQUIRE(clip.tracks[0].keys.size() > 1U);
}

KIMIA_TEST(fbx_skinned_bar_really_bends_when_it_is_posed) {
  std::string error;
  auto asset = kimia::assets::loadFBXSkinned("Tests/assets/skinned_bar.fbx", error);
  if (!asset.has_value()) {
    std::printf("SKIP: Tests/assets/skinned_bar.fbx not next to the test runner\n");
    return;
  }
  MeshData rest;
  MeshData bent;
  KIMIA_REQUIRE(kimia::poseMesh(asset->skinned, asset->clips[0], 0.0, rest));
  KIMIA_REQUIRE(kimia::poseMesh(asset->skinned, asset->clips[0], 0.5, bent));

  // At the start of the clip nothing has moved yet.
  for (usize i = 0; i < rest.positions.size(); ++i) {
    KIMIA_REQUIRE(near3(rest.positions[i], asset->skinned.bindMesh.positions[i], 1e-9));
  }

  // Half way through the bend: the bottom of the bar (owned by the root
  // bone) is nailed down, and the top has swung a long way.
  f64 worstBottom = 0.0;
  f64 bestTop = 0.0;
  for (usize i = 0; i < rest.positions.size(); ++i) {
    const f64 moved = (bent.positions[i] - rest.positions[i]).length();
    if (asset->skinned.bindMesh.positions[i].y < 1.0) {
      if (moved > worstBottom) worstBottom = moved;
    } else if (moved > bestTop) {
      bestTop = moved;
    }
  }
  KIMIA_REQUIRE(worstBottom < 1e-9);  // the base does not budge
  KIMIA_REQUIRE(bestTop > 0.5);       // the tip really swings
}

// --- Stage 33: the figure rig ---

KIMIA_TEST(figure_rig_is_a_valid_skeleton_with_named_joints) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  KIMIA_REQUIRE(rig.boneCount() == static_cast<usize>(kimia::FigureBone::Count));
  KIMIA_REQUIRE(rig.isValid());  // parents always before children

  // The joints a walking figure needs, wired up the way a body is.
  KIMIA_REQUIRE(rig.bones[0].name == "Hips");
  KIMIA_REQUIRE(rig.bones[0].parent == kimia::kNoParentBone);
  KIMIA_REQUIRE(rig.findBone("Head") >= 0);
  KIMIA_REQUIRE(rig.findBone("LeftFoot") >= 0);
  KIMIA_REQUIRE(rig.findBone("RightHand") >= 0);
  // A hand hangs off an arm, a foot off a leg — not straight off the hips.
  // findBone returns a SIGNED index (-1 = missing), so it is checked and
  // converted deliberately. Indexing a vector with it directly is what
  // broke the build on Clang: GCC's -Wconversion does not imply
  // -Wsign-conversion in C++, but Clang's does.
  const auto boneAt = [&rig](const char* name) -> const kimia::Bone& {
    const i32 index = rig.findBone(name);
    KIMIA_REQUIRE(index >= 0);
    return rig.bones[static_cast<usize>(index)];
  };
  KIMIA_REQUIRE(boneAt("LeftHand").parent == rig.findBone("LeftArm"));
  KIMIA_REQUIRE(boneAt("LeftFoot").parent == rig.findBone("LeftLeg"));

  // Every limb bone must have LENGTH. A zero-length bone cannot swing:
  // the first build gave the legs a sideways offset only, and they stayed
  // rigid however fast the figure ran.
  for (const char* name : {"LeftArm", "LeftHand", "LeftLeg", "LeftFoot"}) {
    KIMIA_REQUIRE(std::abs(boneAt(name).restPose.position.y) > 0.05);
  }
}

KIMIA_TEST(figure_stands_on_the_ground_at_its_own_height) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> pose;
  std::vector<kimia::FigureLimb> limbs;
  kimia::poseFigure(rig, kimia::FigureMotion{}, pose);
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  KIMIA_REQUIRE(limbs.size() >= 10U);

  f64 lowest = 1e9;
  f64 highest = -1e9;
  for (const kimia::FigureLimb& limb : limbs) {
    lowest = std::min(lowest, std::min(limb.from.y, limb.to.y));
    highest = std::max(highest, std::max(limb.from.y, limb.to.y));
  }
  // Feet on the floor, head near the stated height. The first attempt left
  // the figure floating half a metre up because the thighs had no length.
  KIMIA_REQUIRE(lowest >= -0.05);
  KIMIA_REQUIRE(lowest < 0.15);
  KIMIA_REQUIRE(highest > 1.5);
  KIMIA_REQUIRE(highest < 1.95);

  // A shorter figure really is shorter.
  const Skeleton child = kimia::makeFigureRig(1.0);
  kimia::poseFigure(child, kimia::FigureMotion{}, pose);
  kimia::figureLimbs(child, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  f64 top = -1e9;
  for (const kimia::FigureLimb& limb : limbs) top = std::max(top, std::max(limb.from.y, limb.to.y));
  KIMIA_REQUIRE(top < 1.2);
}

KIMIA_TEST(figure_walks_with_opposite_arm_to_opposite_leg) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> pose;
  std::vector<kimia::FigureLimb> limbs;

  // Limb 7 is LeftLeg->LeftFoot, 9 is RightLeg->RightFoot, 3 is the left
  // forearm. (Reading the wrong index is how I first convinced myself the
  // legs were not moving when they were.)
  kimia::FigureMotion walking;
  walking.speed = 4.0;
  walking.time = 0.4;
  kimia::poseFigure(rig, walking, pose);
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  const f64 leftFoot = limbs[7].to.z;
  const f64 rightFoot = limbs[9].to.z;
  const f64 leftHand = limbs[3].to.z;

  // The feet are on opposite sides of the body: that is a stride.
  KIMIA_REQUIRE(std::abs(leftFoot) > 0.05);
  KIMIA_REQUIRE(leftFoot * rightFoot < 0.0);
  // And the arm opposite the leading leg swings the other way, which is
  // what makes a walk read as a walk rather than a shuffle.
  KIMIA_REQUIRE(leftFoot * leftHand < 0.0);
}

KIMIA_TEST(figure_stride_grows_with_speed_and_stops_when_still) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> pose;
  std::vector<kimia::FigureLimb> limbs;

  const auto strideAt = [&](f64 speed) {
    f64 lowest = 1e9;
    f64 highest = -1e9;
    for (i32 step = 0; step < 80; ++step) {
      kimia::FigureMotion motion;
      motion.speed = speed;
      motion.time = static_cast<f64>(step) * 0.02;
      kimia::poseFigure(rig, motion, pose);
      kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
      lowest = std::min(lowest, limbs[7].to.z);
      highest = std::max(highest, limbs[7].to.z);
    }
    return highest - lowest;
  };

  const f64 amble = strideAt(1.0);
  const f64 run = strideAt(4.0);
  const f64 sprint = strideAt(8.0);
  KIMIA_REQUIRE(amble > 0.02);
  KIMIA_REQUIRE(run > amble);
  KIMIA_REQUIRE(sprint > run);
  // A sprint is a stride, not a stretch: it stays a plausible step.
  KIMIA_REQUIRE(sprint < 1.5);

  // Standing still is perfectly still, at any moment in time. A figure
  // that jiggles on the spot looks broken.
  kimia::FigureMotion early;
  early.time = 1.0;
  kimia::poseFigure(rig, early, pose);
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  const f64 first = limbs[7].to.z;
  kimia::FigureMotion later;
  later.time = 9.9;
  kimia::poseFigure(rig, later, pose);
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  KIMIA_REQUIRE(first == limbs[7].to.z);
}

KIMIA_TEST(figure_faces_where_it_is_told_and_stands_where_it_is_put) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> pose;
  std::vector<kimia::FigureLimb> limbs;
  kimia::poseFigure(rig, kimia::FigureMotion{}, pose);

  // Facing 0, the left shoulder is off to +X.
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  const f64 shoulderX = limbs[2].to.x;
  KIMIA_REQUIRE(shoulderX > 0.05);

  // Turned a quarter turn, that same shoulder has swung round to Z.
  kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 1.5707963267948966, limbs);
  KIMIA_REQUIRE(std::abs(limbs[2].to.x) < 0.02);
  KIMIA_REQUIRE(std::abs(limbs[2].to.z) > 0.05);

  // Moved across the pitch, the whole figure moves with it.
  kimia::figureLimbs(rig, pose, Vec3{5.0, 0.0, -3.0}, 0.0, limbs);
  KIMIA_REQUIRE(near(limbs[2].to.x, 5.0 + shoulderX, 1e-9));
  KIMIA_REQUIRE(near3(limbs[0].from, Vec3{5.0, limbs[0].from.y, -3.0}, 1e-9));
}

KIMIA_TEST(figure_tucks_in_the_air_and_lies_flat_when_downed) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> pose;
  std::vector<kimia::FigureLimb> limbs;

  const auto topOf = [&](const kimia::FigureMotion& motion) {
    kimia::poseFigure(rig, motion, pose);
    kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
    f64 top = -1e9;
    for (const kimia::FigureLimb& limb : limbs) top = std::max(top, std::max(limb.from.y, limb.to.y));
    return top;
  };

  const f64 standing = topOf(kimia::FigureMotion{});

  // Knocked out: down on the floor, clearly not still standing.
  kimia::FigureMotion downed;
  downed.downed = true;
  const f64 flat = topOf(downed);
  KIMIA_REQUIRE(flat < standing * 0.6);

  // Airborne: the legs tuck, so the feet come UP relative to standing.
  // Measured against the standing pose rather than an invented number —
  // what matters is that the jump differs from a stand, not that the feet
  // clear some particular height.
  const auto lowestOf = [&](const kimia::FigureMotion& motion) {
    kimia::poseFigure(rig, motion, pose);
    kimia::figureLimbs(rig, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
    f64 lowest = 1e9;
    for (const kimia::FigureLimb& limb : limbs) lowest = std::min(lowest, std::min(limb.from.y, limb.to.y));
    return lowest;
  };
  kimia::FigureMotion jumping;
  jumping.airborne = true;
  KIMIA_REQUIRE(lowestOf(jumping) > lowestOf(kimia::FigureMotion{}) + 0.03);
}

KIMIA_TEST(fbx_animation_only_file_loads_its_bare_rig) {
  // A Mixamo-style file: a full skeleton and a clip, but no mesh at all.
  std::string error;
  auto asset = kimia::assets::loadFBXSkinned("assets/animations/actions/Dribble.fbx", error);
  if (!asset.has_value()) {
    std::printf("SKIP: assets/animations not next to the test runner\n");
    return;
  }
  KIMIA_REQUIRE(asset->hasSkeleton());
  KIMIA_REQUIRE(asset->hasAnimation());
  const Skeleton& skeleton = asset->skinned.skeleton;
  KIMIA_REQUIRE(skeleton.boneCount() == 69U);
  KIMIA_REQUIRE(skeleton.isValid());
  KIMIA_REQUIRE(skeleton.bones[0].name == "mixamorig:Hips");
  // No mesh came along: the bind mesh and the skins stay empty.
  KIMIA_REQUIRE(asset->skinned.bindMesh.positions.empty());
  KIMIA_REQUIRE(asset->skinned.skins.empty());
  // The stack is exporter junk ("mixamo.com"), so the clip takes the
  // file's own name instead of blending in with the other 38.
  KIMIA_REQUIRE(asset->clips.size() == 1U);
  KIMIA_REQUIRE(asset->clips[0].name == "Dribble");
  KIMIA_REQUIRE(asset->clips[0].duration > 1.7 && asset->clips[0].duration < 1.8);
  KIMIA_REQUIRE(!asset->clips[0].tracks.empty());
  // The rest joints measure the figure: about 1.5m of Mixamo bones.
  const std::vector<Vec3> joints = kimia::restJointPositions(skeleton);
  KIMIA_REQUIRE(joints.size() == skeleton.boneCount());
  f64 span = 0.0;
  for (const Vec3& a : joints) {
    for (const Vec3& b : joints) {
      const Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
      span = std::max(span, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
    }
  }
  // The loader normalizes bones AND geometry to metres. Leaving the units
  // on an omitted FBX root used to create 100x exploding animation pivots.
  KIMIA_REQUIRE(span > 1.0 && span < 3.0);
}

KIMIA_TEST(stick_figure_draws_a_rig_and_moves_with_it) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  const std::vector<Vec3> rest = kimia::restJointPositions(rig);
  KIMIA_REQUIRE(rest.size() == rig.boneCount());
  const MeshData standing = kimia::skeletonStickMesh(rig, rest);
  KIMIA_REQUIRE(standing.isValid());
  KIMIA_REQUIRE(!standing.positions.empty());
  KIMIA_REQUIRE(!standing.indices.empty());
  // A hand raised half a metre redraws the figure around it.
  std::vector<Vec3> waved = rest;
  waved[static_cast<kimia::usize>(kimia::FigureBone::RightHand)].y += 0.5;
  const MeshData raised = kimia::skeletonStickMesh(rig, waved);
  KIMIA_REQUIRE(raised.isValid());
  KIMIA_REQUIRE(raised.positions.size() == standing.positions.size());
  kimia::usize moved = 0U;
  for (kimia::usize i = 0; i < raised.positions.size(); ++i) {
    const Vec3 d{raised.positions[i].x - standing.positions[i].x,
                 raised.positions[i].y - standing.positions[i].y,
                 raised.positions[i].z - standing.positions[i].z};
    if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > 1e-3) ++moved;
  }
  KIMIA_REQUIRE(moved > 0U);
  // Joints that do not line up with the bones draw nothing.
  const MeshData empty = kimia::skeletonStickMesh(rig, std::vector<Vec3>{rest[0]});
  KIMIA_REQUIRE(!empty.isValid());
  // Zero thickness picks 2% of the span on its own (a centimetre-scale
  // copy draws just as well as the metre original).
  const MeshData autoStick = kimia::skeletonStickMesh(rig, rest, 0.0);
  KIMIA_REQUIRE(autoStick.isValid());
  KIMIA_REQUIRE(autoStick.positions.size() == standing.positions.size());
}

KIMIA_TEST(bone_markers_report_current_joint_centers) {
  const Skeleton skeleton = twoBoneChain();
  std::vector<Transform3D> pose;
  for (const Bone& bone : skeleton.bones) pose.push_back(bone.restPose);
  const std::vector<kimia::BoneMarker> markers = kimia::boneMarkers(skeleton, pose);
  KIMIA_REQUIRE(markers.size() == 2U);
  KIMIA_REQUIRE(markers[0].name == "root");
  KIMIA_REQUIRE(near3(markers[0].start, Vec3{0.0, 0.0, 0.0}));
  KIMIA_REQUIRE(near3(markers[0].end, Vec3{0.0, 1.0, 0.0}));
  KIMIA_REQUIRE(near3(markers[0].center, Vec3{0.0, 0.5, 0.0}));
  KIMIA_REQUIRE(near(markers[0].length, 1.0));
  // A leaf has a stable joint marker even when it has no child endpoint.
  KIMIA_REQUIRE(near3(markers[1].center, Vec3{0.0, 1.0, 0.0}));
  KIMIA_REQUIRE(near3(markers[1].localCenter, markers[1].center));
}

KIMIA_TEST(animator_retargets_by_bone_name_and_crossfades_actions) {
  Skeleton source;
  Bone sourceRoot;
  sourceRoot.name = "mixamorig:Hips";
  source.bones.push_back(sourceRoot);
  Bone sourceSpine;
  sourceSpine.name = "mixamorig:Spine";
  sourceSpine.parent = 0;
  sourceSpine.restPose.position = Vec3{0.0, 1.0, 0.0};
  source.bones.push_back(sourceSpine);

  Skeleton target = source;
  target.bones[0].name = "Hips";
  target.bones[1].name = "Spine";

  AnimationClip idle;
  idle.name = "Idle";
  idle.duration = 1.0;
  idle.loop = true;
  BoneTrack idleTrack;
  idleTrack.bone = 0;
  BoneKey idleKey;
  idleKey.time = 0.0;
  idleTrack.keys.push_back(idleKey);
  idle.tracks.push_back(idleTrack);

  AnimationClip kick;
  kick.name = "Kick";
  kick.duration = 1.0;
  kick.loop = false;
  BoneTrack kickTrack;
  kickTrack.bone = 0;
  BoneKey kickKey;
  kickKey.time = 0.0;
  kickKey.pose.position = Vec3{0.0, 0.4, 0.0};
  kickTrack.keys.push_back(kickKey);
  kick.tracks.push_back(kickTrack);

  kimia::Animator animator(&target);
  KIMIA_REQUIRE(kimia::Animator::retargetable(source, target));
  KIMIA_REQUIRE(
      animator.bindAction("idle", kimia::AnimatorClip{&source, &idle, "idle.fbx"}, true, 1.0, 0.15));
  KIMIA_REQUIRE(animator.playAction("idle"));
  std::vector<Transform3D> pose;
  KIMIA_REQUIRE(animator.samplePose(pose));
  KIMIA_REQUIRE(pose.size() == target.bones.size());

  KIMIA_REQUIRE(
      animator.bindAction("kick", kimia::AnimatorClip{&source, &kick, "kick.fbx"}, false, 1.0, 0.15));
  KIMIA_REQUIRE(animator.playAction("kick"));
  KIMIA_REQUIRE(animator.currentClip() == "Kick");
  KIMIA_REQUIRE(animator.blendAmount() == 0.0);
  animator.update(0.075);
  KIMIA_REQUIRE(animator.samplePose(pose));
  // Halfway through the fade the old local pose still contributes.
  KIMIA_REQUIRE(pose[0].position.y > 0.0 && pose[0].position.y < 0.4);
  animator.update(0.1);
  KIMIA_REQUIRE(animator.blendAmount() == 1.0);
  KIMIA_REQUIRE(animator.samplePose(pose));
  KIMIA_REQUIRE(near(pose[0].position.y, 0.4));
  animator.update(1.0);
  KIMIA_REQUIRE(!animator.playing());
}

KIMIA_TEST(animator_inertialization_preserves_pose_and_velocity) {
  // Phase 46: with inertialization on, a clip switch (blendSeconds=0, a hard
  // cut for the cross-fade path) must preserve BOTH the outgoing pose and
  // its velocity: the output spring-starts at the previous pose moving at
  // the previous velocity and settles onto the new clip. Same switch with
  // inertialization off jumps the full offset — the pop inertialization
  // exists to remove.
  Skeleton source;
  Bone root;
  root.name = "Hips";
  root.restPose.position = Vec3{0.0, 0.0, 0.0};
  source.bones.push_back(root);

  AnimationClip rise;
  rise.name = "Rise";
  rise.duration = 2.0;
  rise.loop = true;
  BoneTrack riseTrack;
  riseTrack.bone = 0;
  BoneKey k0;
  k0.time = 0.0;
  k0.pose.position = Vec3{0.0, 0.0, 0.0};
  BoneKey k1;
  k1.time = 2.0;
  k1.pose.position = Vec3{0.0, 2.0, 0.0};  // +1 m/s authored rise
  riseTrack.keys = {k0, k1};
  rise.tracks.push_back(riseTrack);

  AnimationClip hold;
  hold.name = "Hold";
  hold.duration = 1.0;
  hold.loop = true;
  BoneTrack holdTrack;
  holdTrack.bone = 0;
  BoneKey hk;
  hk.time = 0.0;
  hk.pose.position = Vec3{0.0, 0.0, 0.0};
  holdTrack.keys = {hk};
  hold.tracks.push_back(holdTrack);

  const auto runSwitch = [&](bool inertial) {
    kimia::Animator animator(&source);
    animator.setInertialization(inertial, 0.18);
    KIMIA_REQUIRE(animator.bindAction("rise", kimia::AnimatorClip{&source, &rise, "rise.fbx"}, true,
                                      1.0, 0.0));
    KIMIA_REQUIRE(animator.bindAction("hold", kimia::AnimatorClip{&source, &hold, "hold.fbx"}, true,
                                      1.0, 0.0));
    KIMIA_REQUIRE(animator.playAction("rise"));
    animator.update(0.5);  // rise pose y=0.5, rising at +1 m/s
    std::vector<Transform3D> pose;
    KIMIA_REQUIRE(animator.samplePose(pose));
    const f64 beforeY = pose[0].position.y;
    KIMIA_REQUIRE(animator.playAction("hold"));
    KIMIA_REQUIRE(animator.samplePose(pose));
    const f64 atSwitchY = pose[0].position.y;
    animator.update(0.001);  // 1 ms probe: the spring's initial velocity
    KIMIA_REQUIRE(animator.samplePose(pose));
    const f64 velAfter = (pose[0].position.y - atSwitchY) / 0.001;
    f64 maxY = pose[0].position.y;
    for (i32 f = 0; f < 120; ++f) {
      animator.update(1.0 / 60.0);
      KIMIA_REQUIRE(animator.samplePose(pose));
      maxY = std::max(maxY, pose[0].position.y);
    }
    return std::array<f64, 5>{beforeY, atSwitchY, velAfter, pose[0].position.y, maxY};
  };

  const std::array<f64, 5> cut = runSwitch(false);
  const std::array<f64, 5> inertial = runSwitch(true);
  const f64 beforeY = cut[0];
  const f64 cutY = cut[1];
  const f64 inertialY = inertial[1];
  const f64 inertialVel = inertial[2];
  const f64 settledY = inertial[3];
  const f64 maxY = inertial[4];
  KIMIA_REQUIRE(near(beforeY, 0.5, 0.02));
  KIMIA_REQUIRE(near(cutY, 0.0, 0.02));                       // hard cut: full 0.5 m pop
  KIMIA_REQUIRE(near(inertialY, beforeY, 0.02));              // inertial: pose continuous
  KIMIA_REQUIRE(inertialVel > 0.4 && inertialVel < 1.3);      // ...and still moving up at ~+1 m/s
  KIMIA_REQUIRE(near(settledY, 0.0, 0.01));                   // settles onto the new clip
  KIMIA_REQUIRE(maxY < beforeY + 0.06);                       // no spring overshoot worth naming
}

KIMIA_TEST(animator_inertialization_budget_selects_by_group_weight) {
  // Phase 47 budget proof: with maxBones=1 on a 3-bone rig (root w=1.0,
  // arm w=0.7, head w=0.4), only the root carries the momentum offset at
  // a hard switch; arm/head pose exactly at the new clip (zero offset).
  // Unlimited budget preserves all three. This is the Low/Medium cost
  // knob: the least visible bones are dropped first.
  Skeleton source;
  Bone root;
  root.name = "Hips";
  root.restPose.position = Vec3{0.0, 0.0, 0.0};
  source.bones.push_back(root);
  Bone arm;
  arm.name = "LeftArm";
  arm.parent = 0;
  arm.restPose.position = Vec3{0.2, 0.0, 0.0};
  source.bones.push_back(arm);
  Bone head;
  head.name = "Head";
  head.parent = 0;
  head.restPose.position = Vec3{0.0, 0.3, 0.0};
  source.bones.push_back(head);

  const auto makeTrack = [](i32 bone, f64 y1) {
    BoneTrack track;
    track.bone = bone;
    BoneKey k0;
    k0.time = 0.0;
    BoneKey k1;
    k1.time = 2.0;
    k1.pose.position = Vec3{0.0, y1, 0.0};
    track.keys = {k0, k1};
    return track;
  };
  AnimationClip rise;
  rise.name = "Rise";
  rise.duration = 2.0;
  rise.loop = true;
  rise.tracks = {makeTrack(0, 2.0), makeTrack(1, 2.0), makeTrack(2, 2.0)};
  AnimationClip hold;
  hold.name = "Hold";
  hold.duration = 1.0;
  hold.loop = true;
  for (i32 b = 0; b < 3; ++b) {
    BoneTrack track;
    track.bone = b;
    BoneKey hk;
    hk.time = 0.0;
    hold.tracks.push_back(track);
  }

  const auto atSwitch = [&](usize budget) {
    kimia::Animator animator(&source);
    animator.setInertialization(true, 0.18, budget);
    KIMIA_REQUIRE(animator.bindAction("rise", kimia::AnimatorClip{&source, &rise, "rise.fbx"},
                                      true, 1.0, 0.0));
    KIMIA_REQUIRE(animator.bindAction("hold", kimia::AnimatorClip{&source, &hold, "hold.fbx"},
                                      true, 1.0, 0.0));
    KIMIA_REQUIRE(animator.playAction("rise"));
    animator.update(0.5);  // every bone at y=0.5 in local offset terms... rest adds
    KIMIA_REQUIRE(animator.playAction("hold"));
    std::vector<Transform3D> pose;
    KIMIA_REQUIRE(animator.samplePose(pose));
    return pose;
  };

  const std::vector<Transform3D> unlimited = atSwitch(0);
  const std::vector<Transform3D> budgeted = atSwitch(1);
  std::printf("NOTE inertialbudget unlimited y=%.3f/%.3f/%.3f budgeted y=%.3f/%.3f/%.3f\n",
              unlimited[0].position.y, unlimited[1].position.y, unlimited[2].position.y,
              budgeted[0].position.y, budgeted[1].position.y, budgeted[2].position.y);
  // Unlimited: every bone still carries its weighted share of the
  // outgoing pose (+0.5 authored at the switch): root 0.5, arm 0.5*0.7,
  // head rest 0.3 + (0.5-0.3)*0.4. Budget 1: only the root (highest
  // group weight) is preserved; arm/head sit exactly on the hold pose.
  KIMIA_REQUIRE(near(unlimited[0].position.y, 0.5, 1e-3));
  KIMIA_REQUIRE(near(unlimited[1].position.y, 0.35, 0.02));
  KIMIA_REQUIRE(near(unlimited[2].position.y, 0.38, 0.02));
  KIMIA_REQUIRE(near(budgeted[0].position.y, 0.5, 1e-3));
  KIMIA_REQUIRE(near(budgeted[1].position.y, 0.0, 1e-3));
  KIMIA_REQUIRE(near(budgeted[2].position.y, head.restPose.position.y, 1e-3));
}

KIMIA_TEST(animator_retarget_preserves_target_rest_lengths_and_scale) {
  Skeleton source;
  Bone root;
  root.name = "mixamorig:Hips";
  root.restPose.position = Vec3{0.0, 100.0, 0.0};
  root.restPose.scale = Vec3{2.0, 2.0, 2.0};
  source.bones.push_back(root);
  Skeleton target = source;
  target.bones[0].name = "mixamorig6:Hips";
  target.bones[0].restPose.position.y = 80.0;
  target.bones[0].restPose.scale = Vec3{1.0, 1.0, 1.0};
  AnimationClip clip;
  clip.name = "Idle";
  clip.duration = 1.0;
  BoneTrack track;
  track.bone = 0;
  BoneKey key;
  key.pose = root.restPose;
  key.pose.position.y += 3.0;
  track.keys.push_back(key);
  clip.tracks.push_back(track);
  kimia::Animator animator(&target);
  KIMIA_REQUIRE(animator.playClip(kimia::AnimatorClip{&source, &clip, "rest-delta"}));
  std::vector<Transform3D> pose;
  KIMIA_REQUIRE(animator.samplePose(pose));
  KIMIA_REQUIRE(near(pose[0].position.y, 82.4));
  KIMIA_REQUIRE(near(pose[0].scale.x, 1.0));
}

KIMIA_TEST(fbx_skinned_face_materials_follow_the_pose_without_losing_triangles) {
  std::string error;
  auto asset = kimia::assets::loadFBXSkinned("Tests/assets/skinned_materials.fbx", error);
  KIMIA_REQUIRE(asset.has_value());
  KIMIA_REQUIRE(asset->materialGroups.size() == 2U);
  KIMIA_REQUIRE(asset->materialGroups[0].materialName == "Red");
  KIMIA_REQUIRE(asset->materialGroups[1].materialName == "Blue");
  KIMIA_REQUIRE(asset->materialGroups[0].vertices.size() == 18U);
  KIMIA_REQUIRE(asset->materialGroups[1].vertices.size() == 18U);
  KIMIA_REQUIRE(!asset->clips.empty());
  kimia::MeshData pose;
  KIMIA_REQUIRE(kimia::poseMesh(asset->skinned, asset->clips[0], 0.5, pose));
  std::vector<kimia::MeshData> parts;
  KIMIA_REQUIRE(kimia::assets::splitSkinnedMaterialGroups(pose, asset->materialGroups, parts));
  KIMIA_REQUIRE(parts.size() == 2U);
  kimia::usize vertices = 0U;
  for (kimia::usize i = 0; i < parts.size(); ++i) {
    KIMIA_REQUIRE(parts[i].isValid());
    KIMIA_REQUIRE(parts[i].materialName == asset->materialGroups[i].materialName);
    vertices += parts[i].positions.size();
    for (kimia::usize v = 0; v < parts[i].positions.size(); ++v) {
      const kimia::u32 original = asset->materialGroups[i].vertices[v];
      KIMIA_REQUIRE(kimia::test::near3(parts[i].positions[v], pose.positions[original]));
      KIMIA_REQUIRE(parts[i].indices[v] == v);
    }
  }
  KIMIA_REQUIRE(vertices == pose.positions.size());
  // Corrupt metadata is never allowed to produce a partial draw.
  auto invalid = asset->materialGroups;
  invalid[0].vertices[0] = static_cast<kimia::u32>(pose.positions.size());
  KIMIA_REQUIRE(!kimia::assets::splitSkinnedMaterialGroups(pose, invalid, parts));
  KIMIA_REQUIRE(parts.empty());
  invalid = asset->materialGroups;
  invalid[0].vertices[0] = invalid[1].vertices[0];
  KIMIA_REQUIRE(!kimia::assets::splitSkinnedMaterialGroups(pose, invalid, parts));
  KIMIA_REQUIRE(parts.empty());
}

namespace {

// Leg-shaped chain mirroring the shipped footballer: Hips -> Leg (origin at
// the hip joint) -> Foot (origin mid-shin), sole point rigid to Foot.
Skeleton ikLegChain() {
  Skeleton skel;
  const auto addBone = [&skel](const char* name, i32 parent, const Vec3& pos) {
    Bone bone;
    bone.name = name;
    bone.parent = parent;
    bone.restPose.position = pos;
    bone.restPose.rotation = Quat{};
    bone.restPose.scale = Vec3{1.0, 1.0, 1.0};
    skel.bones.push_back(bone);
  };
  addBone("Hips", -1, Vec3{0.0, 0.98, 0.0});
  addBone("Leg", 0, Vec3{0.11, -0.03, 0.0});
  addBone("Foot", 1, Vec3{0.0, -0.47, 0.0});
  std::vector<Transform3D> locals;
  for (const Bone& bone : skel.bones) locals.push_back(bone.restPose);
  std::vector<Mat4> world;
  kimia::computeWorldMatrices(skel, locals, world);
  for (usize i = 0; i < skel.bones.size(); ++i)
    skel.bones[i].inverseBindPose = world[i].inverse();
  return skel;
}

std::vector<Transform3D> restPoseOf(const Skeleton& skel) {
  std::vector<Transform3D> pose;
  for (const Bone& bone : skel.bones) pose.push_back(bone.restPose);
  return pose;
}

Vec3 jointPos(const Skeleton& skel, const std::vector<Transform3D>& pose, i32 bone) {
  std::vector<Mat4> world;
  kimia::computeWorldMatrices(skel, pose, world);
  const Mat4& m = world[static_cast<usize>(bone)];
  return Vec3{m.m_[12], m.m_[13], m.m_[14]};
}

}  // namespace

KIMIA_TEST(two_bone_ik_reaches_target_with_pole) {
  const Skeleton skel = ikLegChain();
  std::vector<Transform3D> pose = restPoseOf(skel);
  kimia::TwoBoneIKParams params;
  params.rootBone = 1;
  params.midBone = 2;
  params.endRest = Vec3{0.11, 0.0, 0.12};  // sole point, bind space
  params.target = Vec3{0.11, 0.05, 0.30};
  params.poleDir = Vec3{0.0, 0.0, 1.0};
  Vec3 achieved;
  KIMIA_REQUIRE(kimia::solveTwoBoneIK(skel, pose, params, &achieved));
  KIMIA_REQUIRE(near3(achieved, params.target, 1e-3));
  // The knee (Foot origin) bends toward the pole: ahead of the hip->target line.
  const Vec3 j0 = jointPos(skel, pose, 1);
  const Vec3 j1 = jointPos(skel, pose, 2);
  const f64 along = (j1.z - j0.z) / (params.target.z - j0.z);
  KIMIA_REQUIRE(along > 0.55);  // straight-line fraction would be ~0.49 (L1/dist)
  KIMIA_REQUIRE(j1.z > j0.z + 0.10);
}

KIMIA_TEST(two_bone_ik_clamps_reach_and_flexion) {
  const Skeleton skel = ikLegChain();
  // Unreachable target: the end stops at full reach along the target dir.
  {
    std::vector<Transform3D> pose = restPoseOf(skel);
    kimia::TwoBoneIKParams params;
    params.rootBone = 1;
    params.midBone = 2;
    params.endRest = Vec3{0.11, 0.0, 0.12};
    params.target = Vec3{0.11, 0.95, 3.0};
    params.poleDir = Vec3{0.0, 0.0, 1.0};
    Vec3 achieved;
    KIMIA_REQUIRE(kimia::solveTwoBoneIK(skel, pose, params, &achieved));
    const Vec3 j0 = jointPos(skel, pose, 1);
    const f64 reach = (achieved - j0).length();
    KIMIA_REQUIRE(reach > 0.94 && reach < 0.98);  // L1+L2 = 0.465+0.495 ≈ 0.965
    KIMIA_REQUIRE(std::isfinite(achieved.x) && std::isfinite(achieved.y) &&
                  std::isfinite(achieved.z));
  }
  // Flexion limit: a near-folded target stops at the 30-degree flexion floor
  // distance instead of collapsing the chain onto the hip.
  {
    std::vector<Transform3D> pose = restPoseOf(skel);
    kimia::TwoBoneIKParams params;
    params.rootBone = 1;
    params.midBone = 2;
    params.endRest = Vec3{0.11, 0.0, 0.12};
    params.target = Vec3{0.11, 0.85, 0.05};
    params.poleDir = Vec3{0.0, 0.0, 1.0};
    params.maxFlexionDeg = 30.0;
    Vec3 achieved;
    KIMIA_REQUIRE(kimia::solveTwoBoneIK(skel, pose, params, &achieved));
    const Vec3 j0 = jointPos(skel, pose, 1);
    KIMIA_REQUIRE((achieved - j0).length() > 0.85);
  }
  // Degenerate chain (mid not parented to root) is refused untouched.
  {
    std::vector<Transform3D> pose = restPoseOf(skel);
    const Quat before = pose[1].rotation;
    kimia::TwoBoneIKParams params;
    params.rootBone = 0;
    params.midBone = 2;  // Foot's parent is Leg(1), not Hips(0)
    params.endRest = Vec3{0.11, 0.0, 0.12};
    params.target = Vec3{0.11, 0.05, 0.30};
    KIMIA_REQUIRE(!kimia::solveTwoBoneIK(skel, pose, params));
    KIMIA_REQUIRE(pose[1].rotation.x == before.x && pose[1].rotation.y == before.y &&
                  pose[1].rotation.z == before.z && pose[1].rotation.w == before.w);
  }
}

KIMIA_TEST(two_bone_ik_frame_independent_arm_chain) {
  // Same solver on an arm-like chain whose bones carry 90-degree rest
  // rotations (offsets extend along +Z in bind space): the solve is in
  // world space, so rest-frame choices must not matter.
  Skeleton skel;
  const auto addBone = [&skel](const char* name, i32 parent, const Vec3& pos, const Quat& rot) {
    Bone bone;
    bone.name = name;
    bone.parent = parent;
    bone.restPose.position = pos;
    bone.restPose.rotation = rot;
    bone.restPose.scale = Vec3{1.0, 1.0, 1.0};
    skel.bones.push_back(bone);
  };
  const Quat rotX90 = Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, kPi * 0.5);
  addBone("Shoulder", -1, Vec3{0.0, 1.4, 0.0}, rotX90);
  addBone("Elbow", 0, Vec3{0.0, 0.28, 0.0}, rotX90);
  std::vector<Transform3D> locals;
  for (const Bone& bone : skel.bones) locals.push_back(bone.restPose);
  std::vector<Mat4> world;
  kimia::computeWorldMatrices(skel, locals, world);
  for (usize i = 0; i < skel.bones.size(); ++i)
    skel.bones[i].inverseBindPose = world[i].inverse();

  std::vector<Transform3D> pose = locals;
  kimia::TwoBoneIKParams params;
  params.rootBone = 0;
  params.midBone = 1;
  params.endRest = Vec3{0.0, 1.4, 0.56};  // hand point in bind space
  params.target = Vec3{0.22, 1.18, 0.38};  // |target-J0| = 0.49 < L1+L2 = 0.56
  params.poleDir = Vec3{0.0, -1.0, 0.0};  // elbow bends downward/back
  Vec3 achieved;
  KIMIA_REQUIRE(kimia::solveTwoBoneIK(skel, pose, params, &achieved));
  KIMIA_REQUIRE(near3(achieved, params.target, 1e-3));
}

KIMIA_TEST(two_bone_ik_aligns_end_to_surface_normal) {
  // Phase 47 foot orientation: with a tilted desired surface normal, the
  // end bone rotates about the achieved end point until its sole normal
  // matches -surfaceNormal, WITHOUT giving up the target position.
  const Skeleton skel = ikLegChain();
  const auto soleNowOf = [&](const std::vector<Transform3D>& pose) {
    std::vector<Mat4> world;
    kimia::computeWorldMatrices(skel, pose, world);
    return kimia::Quat::fromMat4(world[2]).rotate(Vec3{0.0, -1.0, 0.0});
  };
  const Vec3 surfaceNormal = Vec3{0.35, 1.0, 0.25}.normalized();
  const Vec3 wantSole = surfaceNormal * -1.0;
  const auto solveWith = [&](f64 weight, f64& achievedErr, std::vector<Transform3D>& outPose) {
    outPose = restPoseOf(skel);
    kimia::TwoBoneIKParams params;
    params.rootBone = 1;
    params.midBone = 2;
    params.endRest = Vec3{0.11, 0.0, 0.12};
    params.target = Vec3{0.11, 0.05, 0.30};
    params.poleDir = Vec3{0.0, 0.0, 1.0};
    if (weight > 0.0) {
      params.endNormal = surfaceNormal;
      params.endNormalWeight = weight;
    }
    Vec3 achieved;
    KIMIA_REQUIRE(kimia::solveTwoBoneIK(skel, outPose, params, &achieved));
    achievedErr = (achieved - params.target).length();
  };
  std::vector<Transform3D> poseRef, poseHalf, poseFull;
  f64 errRef = 0.0, errHalf = 0.0, errFull = 0.0;
  solveWith(0.0, errRef, poseRef);
  solveWith(0.5, errHalf, poseHalf);
  solveWith(1.0, errFull, poseFull);
  const f64 dotRef = soleNowOf(poseRef).x * wantSole.x + soleNowOf(poseRef).y * wantSole.y +
                     soleNowOf(poseRef).z * wantSole.z;
  const Vec3 soleHalf = soleNowOf(poseHalf);
  const f64 dotHalf = soleHalf.x * wantSole.x + soleHalf.y * wantSole.y + soleHalf.z * wantSole.z;
  const Vec3 soleFull = soleNowOf(poseFull);
  const f64 dotFull = soleFull.x * wantSole.x + soleFull.y * wantSole.y + soleFull.z * wantSole.z;
  KIMIA_REQUIRE(errFull < 1e-3);       // end point preserved through the alignment
  KIMIA_REQUIRE(dotFull > 0.998);      // sole aligned to the tilted normal (< ~3.6 deg)
  KIMIA_REQUIRE(dotHalf > dotRef);     // half weight lands strictly between
  KIMIA_REQUIRE(dotHalf < dotFull);
}
