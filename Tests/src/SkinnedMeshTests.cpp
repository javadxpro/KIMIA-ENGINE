#include <kimia/Mesh.h>
#include <kimia/Skeleton.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <string>

namespace {

using kimia::AnimationClip;
using kimia::BoneKey;
using kimia::BoneTrack;
using kimia::Mat4;
using kimia::MeshData;
using kimia::Quat;
using kimia::SkinnedMesh;
using kimia::Skeleton;
using kimia::Transform3D;
using kimia::Vec3;
using kimia::VertexSkin;
using kimia::computeSkinMatrices;
using kimia::f64;
using kimia::i32;
using kimia::skinMesh;
using kimia::usize;

constexpr f64 kNan = std::numeric_limits<f64>::quiet_NaN();

// One-bone skinned unit "quad" for controlled skin-matrix tests.
SkinnedMesh oneBoneMesh() {
  SkinnedMesh mesh;
  mesh.skeleton.bones.push_back(kimia::Bone{});
  mesh.skeleton.bones[0].parent = -1;
  mesh.skeleton.bones[0].restPose = Transform3D{};
  mesh.skeleton.bones[0].inverseBindPose = Mat4{};  // identity
  mesh.bindMesh.positions = {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{1, 1, 0}};
  mesh.bindMesh.normals = {Vec3{0, 0, 1}, Vec3{0, 0, 1}, Vec3{0, 0, 1}, Vec3{0, 0, 1}};
  mesh.bindMesh.uvs = {kimia::Vec2{0, 0}, kimia::Vec2{1, 0}, kimia::Vec2{0, 1}, kimia::Vec2{1, 1}};
  mesh.bindMesh.indices = {0, 1, 2, 1, 3, 2};
  mesh.skins.resize(4);
  for (auto& skin : mesh.skins) {
    skin.bones[0] = 0;
    skin.weights[0] = 1.0;
  }
  return mesh;
}

KIMIA_TEST(skin_weights_policy_rejects_invalid_bindings_atomically) {
  SkinnedMesh mesh = oneBoneMesh();
  std::vector<Mat4> matrices{Mat4{}};
  MeshData out;
  out.positions.push_back(Vec3{42, 42, 42});  // sentinel

  SkinnedMesh bad = mesh;
  bad.skins[1].weights[0] = kNan;
  KIMIA_REQUIRE(!skinMesh(bad, matrices, out));
  KIMIA_REQUIRE(out.positions.size() == 1 && out.positions[0].x == 42.0);

  bad = mesh;
  bad.skins[2].weights[0] = -0.5;
  KIMIA_REQUIRE(!skinMesh(bad, matrices, out));
  KIMIA_REQUIRE(out.positions.size() == 1);

  bad = mesh;
  bad.skins[3].bones[0] = 7;  // out of range with nonzero weight
  KIMIA_REQUIRE(!skinMesh(bad, matrices, out));
  KIMIA_REQUIRE(out.positions.size() == 1);

  // An unused slot may hold an arbitrary bone index: zero weight means the
  // influence does not exist.
  SkinnedMesh ok = mesh;
  ok.skins[0].bones[3] = 99;
  ok.skins[0].weights[3] = 0.0;
  KIMIA_REQUIRE(skinMesh(ok, matrices, out));
  KIMIA_REQUIRE(out.positions.size() == 4);

  // Non-unit weight sums normalize on the fly (no shrinking).
  SkinnedMesh scaled = mesh;
  scaled.skins[0].weights[0] = 3.0;
  const Mat4 translated = Mat4::translation(Vec3{10, 0, 0});
  KIMIA_REQUIRE(skinMesh(scaled, std::vector<Mat4>{translated}, out));
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].x, 10.0, 1e-12));

  // A vertex with no influences stays rigid at its bind position.
  SkinnedMesh rigid = mesh;
  rigid.skins[2].weights[0] = 0.0;
  KIMIA_REQUIRE(skinMesh(rigid, std::vector<Mat4>{translated}, out));
  KIMIA_REQUIRE(kimia::test::near(out.positions[2].x, 0.0, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.positions[2].y, 1.0, 1e-12));
}

KIMIA_TEST(skin_normals_use_inverse_transpose_under_non_uniform_scale) {
  SkinnedMesh mesh = oneBoneMesh();
  // Diagonal-ish normal at 45 degrees in the XY plane.
  const Vec3 n{std::sqrt(0.5), std::sqrt(0.5), 0.0};
  for (auto& normal : mesh.bindMesh.normals) normal = n;

  // Non-uniform scale (2,1,1): the mathematically correct normal transform
  // is the inverse transpose, scale(0.5,1,1) applied to n.
  const Mat4 stretched = Mat4::scaling(Vec3{2.0, 1.0, 1.0});
  MeshData out;
  KIMIA_REQUIRE(skinMesh(mesh, std::vector<Mat4>{stretched}, out));
  const f64 expectedX = 0.5 * std::sqrt(0.5);
  const f64 expectedY = 1.0 * std::sqrt(0.5);
  const f64 expectedLen = std::sqrt(expectedX * expectedX + expectedY * expectedY);
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].x, expectedX / expectedLen, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].y, expectedY / expectedLen, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].z, 0.0, 1e-12));

  // Rotation: inverse transpose equals the rotation itself (direction).
  const Mat4 rotation = Quat::fromAxisAngle(Vec3{0, 0, 1}, 0.9).toMat4();
  KIMIA_REQUIRE(skinMesh(mesh, std::vector<Mat4>{rotation}, out));
  const Vec3 rotated = rotation.transformDirection(n);
  const f64 rotLen = std::sqrt(rotated.x * rotated.x + rotated.y * rotated.y + rotated.z * rotated.z);
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].x, rotated.x / rotLen, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].y, rotated.y / rotLen, 1e-12));

  // Uniform scale: direction is preserved.
  const Mat4 uniform = Mat4::scaling(Vec3{3.0, 3.0, 3.0});
  KIMIA_REQUIRE(skinMesh(mesh, std::vector<Mat4>{uniform}, out));
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].x, n.x, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.normals[0].y, n.y, 1e-12));

  // Singular matrix (zero scale): the documented fallback is the direct
  // matrix transform — finite output, never NaN.
  const Mat4 singular = Mat4::scaling(Vec3{0.0, 1.0, 1.0});
  KIMIA_REQUIRE(skinMesh(mesh, std::vector<Mat4>{singular}, out));
  KIMIA_REQUIRE(std::isfinite(out.normals[0].x) && std::isfinite(out.normals[0].y));
  KIMIA_REQUIRE(std::isfinite(out.positions[0].x));
}

KIMIA_TEST(skin_deformation_reference_cases_and_hierarchy) {
  SkinnedMesh mesh = oneBoneMesh();
  // Two influences on the first vertex: 50/50 between bone 0 and bone 1.
  mesh.skeleton.bones.push_back(kimia::Bone{});
  mesh.skeleton.bones[1].parent = 0;
  mesh.skeleton.bones[1].restPose = Transform3D{};
  mesh.skeleton.bones[1].inverseBindPose = Mat4{};
  mesh.skins[0].bones[1] = 1;
  mesh.skins[0].weights[1] = 1.0;  // total 2.0 -> 50/50 after normalization

  const Mat4 translateX = Mat4::translation(Vec3{1, 0, 0});
  const Mat4 translateY = Mat4::translation(Vec3{0, 2, 0});
  MeshData out;
  KIMIA_REQUIRE(skinMesh(mesh, std::vector<Mat4>{translateX, translateY}, out));
  // Analytic blend: 0.5*(p+x) + 0.5*(p+y) with p = (0,0,0).
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].x, 0.5, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].y, 1.0, 1e-12));

  // Hierarchy through computeSkinMatrices: rotating the parent rotates a
  // child-bound vertex exactly around the parent origin.
  Skeleton rig;
  kimia::Bone root;
  root.parent = -1;
  root.restPose = Transform3D{};
  root.inverseBindPose = Mat4{};
  kimia::Bone child;
  child.parent = 0;
  child.restPose.position = Vec3{1, 0, 0};
  child.inverseBindPose = Mat4::translation(Vec3{-1, 0, 0});
  rig.bones = {root, child};

  std::vector<Transform3D> locals(2);
  locals[0].rotation = Quat::fromAxisAngle(Vec3{0, 0, 1}, 1.5707963267948966);
  locals[1] = rig.bones[1].restPose;  // no track: the child keeps its rest pose
  std::vector<Mat4> skinMatrices;
  computeSkinMatrices(rig, locals, skinMatrices);
  KIMIA_REQUIRE(skinMatrices.size() == 2);

  SkinnedMesh bound = oneBoneMesh();
  bound.skeleton = rig;
  bound.bindMesh.positions[0] = Vec3{1, 0, 0};  // the child joint position
  bound.skins[0].bones[0] = 1;
  bound.skins[0].weights[0] = 1.0;
  KIMIA_REQUIRE(skinMesh(bound, skinMatrices, out));
  // The vertex sits at the child joint (1,0,0); after a 90-degree parent
  // rotation it must be at (0,1,0).
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].x, 0.0, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].y, 1.0, 1e-12));

  // Uniform scale of the parent preserves distance ratios.
  locals[0] = Transform3D{};
  locals[0].scale = Vec3{2, 2, 2};
  computeSkinMatrices(rig, locals, skinMatrices);
  KIMIA_REQUIRE(skinMesh(bound, skinMatrices, out));
  KIMIA_REQUIRE(kimia::test::near(out.positions[0].x, 2.0, 1e-12));
}

KIMIA_TEST(skin_preserves_topology_and_looping_clips_wrap_cleanly) {
  SkinnedMesh mesh = oneBoneMesh();
  mesh.bindMesh.name = "Arm";
  mesh.bindMesh.materialName = "Skin";

  AnimationClip clip;
  clip.name = "Wave";
  clip.duration = 1.0;
  clip.loop = true;
  BoneTrack track;
  track.bone = 0;
  BoneKey a;
  a.time = 0.0;
  a.pose.rotation = Quat::fromAxisAngle(Vec3{0, 1, 0}, 0.0);
  BoneKey b;
  b.time = 1.0;
  b.pose.rotation = Quat::fromAxisAngle(Vec3{0, 1, 0}, 0.7);
  track.keys = {a, b};
  clip.tracks.push_back(track);

  MeshData first, wrapped;
  KIMIA_REQUIRE(kimia::poseMesh(mesh, clip, 0.0, first));
  KIMIA_REQUIRE(kimia::poseMesh(mesh, clip, 1.0, wrapped));
  // A looping clip wraps the end back to the start: identical pose.
  for (usize i = 0; i < first.positions.size(); ++i) {
    KIMIA_REQUIRE(kimia::test::near(first.positions[i].x, wrapped.positions[i].x, 1e-12));
    KIMIA_REQUIRE(kimia::test::near(first.positions[i].y, wrapped.positions[i].y, 1e-12));
    KIMIA_REQUIRE(kimia::test::near(first.positions[i].z, wrapped.positions[i].z, 1e-12));
  }
  // Topology and attributes survive deformation untouched.
  KIMIA_REQUIRE(first.indices.size() == mesh.bindMesh.indices.size());
  for (usize i = 0; i < first.indices.size(); ++i) {
    KIMIA_REQUIRE(first.indices[i] == mesh.bindMesh.indices[i]);
  }
  KIMIA_REQUIRE(first.uvs.size() == mesh.bindMesh.uvs.size());
  KIMIA_REQUIRE(first.name == "Arm");
  KIMIA_REQUIRE(first.materialName == "Skin");
}

}  // namespace
