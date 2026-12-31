#include <kimia_test.h>

#include <kimia/AssetPipeline.h>
#include <kimia/CharacterFormats.h>
#include <kimia/CharacterValidation.h>
#include <kimia/World.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace kimia {
namespace {

using assets::bindKanimToSkeleton;
using assets::CharacterAsset;
using assets::CharacterLoadOptions;
using assets::CharacterPart;
using assets::KanimApplyReport;
using assets::KanimClip;
using assets::KanimNamedTrack;
using assets::KanimProfile;
using assets::loadAnimationFile;
using assets::loadCharacterFile;
using assets::parseAnimationText;
using assets::parseCharacterText;
using assets::writeAnimationText;
using assets::writeCharacterText;

bool contains(const std::string& haystack, const char* needle) {
  return haystack.find(needle) != std::string::npos;
}

CharacterAsset makeSampleCharacter() {
  CharacterAsset asset;
  asset.header.name = "sample";
  asset.header.units = assets::CharacterUnits::Meters;
  asset.header.handedness = assets::CharacterHandedness::Right;
  asset.header.upAxis = assets::CharacterUpAxis::Y;

  Bone root;
  root.name = "root";
  root.parent = kNoParentBone;
  root.restPose.position = Vec3{0.0, 0.0, 0.0};
  root.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  root.restPose.scale = Vec3{1.0, 1.0, 1.0};
  Bone arm;
  arm.name = "mixamorig:Arm";
  arm.parent = 0;
  arm.restPose.position = Vec3{1.0, 0.0, 0.0};
  arm.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  arm.restPose.scale = Vec3{1.0, 1.0, 1.0};
  asset.skeleton.bones.push_back(root);
  asset.skeleton.bones.push_back(arm);

  CharacterPart part;
  part.name = "body";
  part.mesh.materialName = "skin";
  part.mesh.positions = {Vec3{2.0, 0.0, 0.0}, Vec3{2.0, 1.0, 0.0},
                         Vec3{3.0, 0.0, 0.0}};
  part.mesh.normals = {Vec3{0.0, 0.0, 1.0}, Vec3{0.0, 0.0, 1.0},
                       Vec3{0.0, 0.0, 1.0}};
  part.mesh.uvs = {Vec2{0.0, 0.0}, Vec2{0.0, 1.0}, Vec2{1.0, 0.0}};
  part.mesh.indices = {0U, 1U, 2U};
  VertexSkin skin0;
  skin0.bones[0] = 0;
  skin0.weights[0] = 0.25;
  skin0.bones[1] = 1;
  skin0.weights[1] = 0.75;
  VertexSkin skin1;
  skin1.bones[0] = 1;
  skin1.weights[0] = 1.0;
  VertexSkin skin2;
  skin2.bones[0] = 0;
  skin2.weights[0] = 1.0;
  part.skins = {skin0, skin1, skin2};
  asset.parts.push_back(part);

  MaterialData material;
  material.name = "skin";
  material.color = Vec3{0.1 + 0.2, 1.0 / 3.0, 1e-300};
  material.texturePath = "assets/body.png";
  asset.materials.push_back(material);
  asset.hairFile = "assets/hair.hair";
  asset.hairBone = "root";
  return asset;
}

KanimClip makeSampleClip() {
  KanimClip clip;
  clip.header.units = assets::CharacterUnits::Meters;
  clip.header.handedness = assets::CharacterHandedness::Right;
  clip.header.upAxis = assets::CharacterUpAxis::Y;
  clip.profile = KanimProfile::Fbx;
  clip.name = "walk";
  clip.duration = 1.0;
  clip.loop = false;

  KanimNamedTrack track;
  track.bone = "mixamorig:Arm";
  BoneKey first;
  first.time = 0.0;
  first.pose.position = Vec3{1.0, 0.0, 0.0};
  first.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  first.pose.scale = Vec3{1.0, 1.0, 1.0};
  BoneKey second;
  second.time = 0.1 + 0.2;
  second.pose.position = Vec3{1.0 / 3.0, 2.0, -1e-300};
  second.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, 3.141592653589793);
  second.pose.scale = Vec3{2.0, 1.0, 1.0};
  track.keys = {first, second};
  clip.tracks.push_back(track);

  KanimNamedTrack empty;
  empty.bone = "root";
  BoneKey single;
  single.time = 0.0;
  single.pose.position = Vec3{0.0, 0.0, 0.0};
  single.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  single.pose.scale = Vec3{1.0, 1.0, 1.0};
  empty.keys = {single};
  clip.tracks.push_back(empty);

  assets::KanimEvent event;
  event.name = "foot_contact";
  event.time = 0.25;
  event.label = "left";
  clip.events.push_back(event);
  clip.retarget.push_back(assets::KanimRetargetEntry{"mixamorig:Arm", "arm"});
  return clip;
}

void expectCharacterFailure(const std::string& text, const char* fragment) {
  CharacterAsset out;
  out.header.name = "SENTINEL";
  std::string error;
  const bool ok = parseCharacterText(text, out, error);
  KIMIA_REQUIRE(!ok);
  KIMIA_REQUIRE(!error.empty());
  if (fragment != nullptr) KIMIA_REQUIRE(contains(error, fragment));
  // Failed loads are transactional: the output must be untouched.
  KIMIA_REQUIRE(out.header.name == "SENTINEL");
}

void expectAnimationFailure(const std::string& text, const char* fragment) {
  KanimClip out;
  out.name = "SENTINEL";
  std::string error;
  const bool ok = parseAnimationText(text, out, error);
  KIMIA_REQUIRE(!ok);
  KIMIA_REQUIRE(!error.empty());
  if (fragment != nullptr) KIMIA_REQUIRE(contains(error, fragment));
  KIMIA_REQUIRE(out.name == "SENTINEL");
}

KIMIA_TEST(character_format_roundtrip_is_exact) {
  const CharacterAsset original = makeSampleCharacter();
  const std::string first = writeCharacterText(original);
  CharacterAsset parsed;
  std::string error;
  KIMIA_REQUIRE(parseCharacterText(first, parsed, error));
  KIMIA_REQUIRE(parsed.header.name == "sample");
  KIMIA_REQUIRE(parsed.skeleton.bones.size() == 2U);
  KIMIA_REQUIRE(parsed.parts.size() == 1U);
  KIMIA_REQUIRE(parsed.parts[0].mesh.positions.size() == 3U);
  KIMIA_REQUIRE(parsed.parts[0].skins.size() == 3U);
  KIMIA_REQUIRE(parsed.parts[0].mesh.uvs.size() == 3U);
  KIMIA_REQUIRE(parsed.materials.size() == 1U);
  KIMIA_REQUIRE(parsed.hairFile == "assets/hair.hair");
  // %.17g keeps every f64 bit: writing again must reproduce the text.
  const std::string second = writeCharacterText(parsed);
  KIMIA_REQUIRE(first == second);
  // Inverse bind poses are derived consistently from the rest hierarchy.
  KIMIA_REQUIRE(parsed.skeleton.bones[1].inverseBindPose.m_[12] == -1.0);
  // The tricky material values survived exactly.
  KIMIA_REQUIRE(parsed.materials[0].color.x == 0.1 + 0.2);
  KIMIA_REQUIRE(parsed.materials[0].color.y == 1.0 / 3.0);
  KIMIA_REQUIRE(parsed.materials[0].color.z == 1e-300);
}

KIMIA_TEST(animation_roundtrip_is_exact) {
  const KanimClip original = makeSampleClip();
  const std::string first = writeAnimationText(original);
  KanimClip parsed;
  std::string error;
  KIMIA_REQUIRE(parseAnimationText(first, parsed, error));
  KIMIA_REQUIRE(parsed.profile == KanimProfile::Fbx);
  KIMIA_REQUIRE(parsed.tracks.size() == 2U);
  KIMIA_REQUIRE(parsed.tracks[0].bone == "mixamorig:Arm");
  KIMIA_REQUIRE(parsed.tracks[0].keys.size() == 2U);
  KIMIA_REQUIRE(parsed.tracks[0].keys[1].time == 0.1 + 0.2);
  KIMIA_REQUIRE(parsed.tracks[0].keys[1].pose.position.x == 1.0 / 3.0);
  KIMIA_REQUIRE(parsed.events.size() == 1U);
  KIMIA_REQUIRE(parsed.retarget.size() == 1U);
  const std::string second = writeAnimationText(parsed);
  KIMIA_REQUIRE(first == second);
}

KIMIA_TEST(animation_sampling_lerp_slerp_known_values) {
  Skeleton skeleton;
  Bone root;
  root.name = "root";
  root.parent = kNoParentBone;
  root.restPose.position = Vec3{0.0, 0.0, 0.0};
  root.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  root.restPose.scale = Vec3{1.0, 1.0, 1.0};
  skeleton.bones.push_back(root);

  KanimClip clip;
  clip.profile = KanimProfile::Kimia;
  clip.duration = 1.0;
  clip.loop = true;
  KanimNamedTrack track;
  track.bone = "root";
  BoneKey a;
  a.time = 0.0;
  a.pose.position = Vec3{0.0, 0.0, 0.0};
  a.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  a.pose.scale = Vec3{1.0, 1.0, 1.0};
  BoneKey b;
  b.time = 1.0;
  b.pose.position = Vec3{2.0, 0.0, 0.0};
  b.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, 3.141592653589793 / 2.0);
  b.pose.scale = Vec3{3.0, 1.0, 1.0};
  track.keys = {a, b};
  clip.tracks.push_back(track);

  AnimationClip bound;
  KanimApplyReport report;
  std::string error;
  KIMIA_REQUIRE(bindKanimToSkeleton(clip, skeleton, bound, report, error));
  KIMIA_REQUIRE(report.matchedTracks == 1U);

  std::vector<Transform3D> pose;
  samplePose(skeleton, bound, 0.5, pose);
  KIMIA_REQUIRE(pose.size() == 1U);
  KIMIA_REQUIRE(test::near(pose[0].position.x, 1.0, 1e-12));  // linear
  KIMIA_REQUIRE(test::near(pose[0].scale.x, 2.0, 1e-12));     // linear
  // slerp midpoint of a 90-degree Z rotation is 45 degrees.
  KIMIA_REQUIRE(test::near(pose[0].rotation.z, std::sin(3.141592653589793 / 8.0), 1e-12));
  KIMIA_REQUIRE(test::near(pose[0].rotation.w, std::cos(3.141592653589793 / 8.0), 1e-12));
  // Looping clips wrap through clipTime.
  KIMIA_REQUIRE(test::near(clipTime(bound, 1.5), 0.5, 1e-12));
  // sampleTrack holds the end keys outside the key range.
  const Transform3D past = sampleTrack(bound.tracks[0], 5.0);
  KIMIA_REQUIRE(test::near(past.position.x, 2.0, 1e-12));
}

KIMIA_TEST(profile_fbx_requires_explicit_axes) {
  const char* base =
      "kanim 1\n"
      "profile fbx\n"
      "duration 1.0\n"
      "track root\n"
      "key 0 0 0 0 0 0 0 1 1 1 1\n"
      "key 1 0 0 0 0 0 0 1 1 1 1\n"
      "end\n";
  expectAnimationFailure(base, "units");
  expectAnimationFailure(
      "kanim 1\nprofile fbx\nunits meters\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n",
      "handedness");
  // profile kimia may rely on documented defaults.
  KanimClip clip;
  std::string error;
  KIMIA_REQUIRE(parseAnimationText(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n",
      clip, error));
  KIMIA_REQUIRE(clip.header.units == assets::CharacterUnits::Meters);
}

KIMIA_TEST(retarget_map_resolves_and_reports_unmatched) {
  Skeleton skeleton;
  Bone root;
  root.name = "root";
  root.parent = kNoParentBone;
  root.restPose.position = Vec3{0.0, 0.0, 0.0};
  root.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  root.restPose.scale = Vec3{1.0, 1.0, 1.0};
  Bone arm;
  arm.name = "arm";
  arm.parent = 0;
  arm.restPose.position = Vec3{1.0, 0.0, 0.0};
  arm.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  arm.restPose.scale = Vec3{1.0, 1.0, 1.0};
  skeleton.bones.push_back(root);
  skeleton.bones.push_back(arm);

  KanimClip clip = makeSampleClip();  // tracks: mixamorig:Arm (mapped), root
  clip.retarget.push_back(assets::KanimRetargetEntry{"ghost", "ghost2"});
  // Add an unmapped track to exercise the report.
  KanimNamedTrack missing;
  missing.bone = "no_such_bone";
  BoneKey single;
  single.time = 0.0;
  single.pose.position = Vec3{0.0, 0.0, 0.0};
  single.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  single.pose.scale = Vec3{1.0, 1.0, 1.0};
  missing.keys = {single};
  clip.tracks.push_back(missing);

  AnimationClip bound;
  KanimApplyReport report;
  std::string error;
  KIMIA_REQUIRE(bindKanimToSkeleton(clip, skeleton, bound, report, error));
  KIMIA_REQUIRE(report.matchedTracks == 2U);
  KIMIA_REQUIRE(report.unmatchedTracks.size() == 1U);
  KIMIA_REQUIRE(report.unmatchedTracks[0] == "no_such_bone");
  KIMIA_REQUIRE(bound.tracks.size() == 2U);
  // The mapped track resolved through the retarget row to bone 1.
  bool foundMapped = false;
  for (const BoneTrack& track : bound.tracks) {
    if (track.bone == 1) foundMapped = true;
  }
  KIMIA_REQUIRE(foundMapped);
}

KIMIA_TEST(engine_fbx_skeleton_binds_fbx_profile) {
  std::string error;
  const std::optional<assets::SkinnedAsset> fbx =
      assets::loadFBXSkinned("Tests/assets/skinned_materials.fbx", error);
  KIMIA_REQUIRE(fbx.has_value());
  KIMIA_REQUIRE(fbx->hasSkeleton());
  const Skeleton& rig = fbx->skinned.skeleton;

  // A profile-fbx clip addressing the FIRST bone of a real imported skeleton.
  KanimClip clip;
  clip.profile = KanimProfile::Fbx;
  clip.header.units = assets::CharacterUnits::Meters;
  clip.header.handedness = assets::CharacterHandedness::Right;
  clip.header.upAxis = assets::CharacterUpAxis::Y;
  clip.duration = 1.0;
  clip.loop = false;
  KanimNamedTrack track;
  track.bone = rig.bones[0].name;
  BoneKey key;
  key.time = 0.0;
  key.pose = rig.bones[0].restPose;
  track.keys.push_back(key);
  key.time = 1.0;
  track.keys.push_back(key);
  clip.tracks.push_back(track);

  AnimationClip bound;
  KanimApplyReport report;
  KIMIA_REQUIRE(bindKanimToSkeleton(clip, rig, bound, report, error));
  KIMIA_REQUIRE(report.matchedTracks == 1U);
  std::vector<Transform3D> pose;
  samplePose(rig, bound, 0.5, pose);
  KIMIA_REQUIRE(pose.size() == rig.bones.size());
  KIMIA_REQUIRE(test::near(pose[0].position.x, rig.bones[0].restPose.position.x, 1e-12));

  // And the reverse bridge: engine clip -> kanim text -> engine clip.
  if (fbx->hasAnimation()) {
    KanimClip exported;
    KIMIA_REQUIRE(assets::animateToKanim(fbx->clips[0], rig, KanimProfile::Fbx,
                                        clip.header, exported, error));
    KIMIA_REQUIRE(!exported.tracks.empty());
    AnimationClip rebound;
    KanimApplyReport report2;
    KIMIA_REQUIRE(bindKanimToSkeleton(exported, rig, rebound, report2, error));
    KIMIA_REQUIRE(rebound.tracks.size() == fbx->clips[0].tracks.size());
  }
}

KIMIA_TEST(pipeline_kchar_kanim_skining_moves_vertex) {
  // Two-bone chain: root at origin, arm joint at (1,0,0), vertex at (2,0,0)
  // rigidly weighted to the arm. Rotating the arm 180 degrees about Z must
  // send the vertex to (0,0,0); 90 degrees sends it to (1,1,0).
  CharacterAsset asset = makeSampleCharacter();
  asset.parts[0].mesh.positions = {Vec3{2.0, 0.0, 0.0}};
  asset.parts[0].mesh.normals = {Vec3{0.0, 0.0, 1.0}};
  asset.parts[0].mesh.uvs.clear();
  asset.parts[0].mesh.indices = {0U, 0U, 0U};
  VertexSkin skin;
  skin.bones[0] = 1;
  skin.weights[0] = 1.0;
  asset.parts[0].skins = {skin};

  const std::string text = writeCharacterText(asset);
  CharacterAsset parsed;
  std::string error;
  KIMIA_REQUIRE(parseCharacterText(text, parsed, error));

  KanimClip clip;
  clip.profile = KanimProfile::Kimia;
  clip.duration = 1.0;
  clip.loop = false;
  KanimNamedTrack track;
  track.bone = "mixamorig:Arm";
  BoneKey key;
  key.time = 0.0;
  key.pose.position = Vec3{1.0, 0.0, 0.0};
  key.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  key.pose.scale = Vec3{1.0, 1.0, 1.0};
  track.keys.push_back(key);
  key.time = 1.0;
  key.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, 3.141592653589793);
  track.keys.push_back(key);
  clip.tracks.push_back(track);

  AnimationClip bound;
  KanimApplyReport report;
  KIMIA_REQUIRE(bindKanimToSkeleton(clip, parsed.skeleton, bound, report, error));

  SkinnedMesh mesh;
  mesh.bindMesh = parsed.parts[0].mesh;
  mesh.skeleton = parsed.skeleton;
  mesh.skins = parsed.parts[0].skins;
  KIMIA_REQUIRE(mesh.isValid());

  std::vector<Transform3D> pose;
  std::vector<Mat4> matrices;
  MeshData posed;
  samplePose(parsed.skeleton, bound, 0.5, pose);
  computeSkinMatrices(parsed.skeleton, pose, matrices);
  KIMIA_REQUIRE(skinMesh(mesh, matrices, posed));
  KIMIA_REQUIRE(test::near(posed.positions[0].x, 1.0, 1e-9));
  KIMIA_REQUIRE(test::near(posed.positions[0].y, 1.0, 1e-9));

  samplePose(parsed.skeleton, bound, 1.0, pose);
  computeSkinMatrices(parsed.skeleton, pose, matrices);
  KIMIA_REQUIRE(skinMesh(mesh, matrices, posed));
  KIMIA_REQUIRE(test::near(posed.positions[0].x, 0.0, 1e-9));
  KIMIA_REQUIRE(test::near(posed.positions[0].y, 0.0, 1e-9));
}

KIMIA_TEST(malformed_character_inputs_are_rejected) {
  expectCharacterFailure("", "empty");
  expectCharacterFailure("kanim 1\n", "kchar 1");
  expectCharacterFailure("kchar 2\nunits meters\n", "kchar 1");
  expectCharacterFailure("kchar 1\n", "units");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 1 1\nv nan 0 0\nn 0 0 1\ni 0 0 0\nend\n",
      "nonfinite");
  expectCharacterFailure(
      "kchar 1\nunits meters\nskeleton\nbone a 0 0 0 0 0 0 0 1 1 1 1\nend\n",
      "parent");
  expectCharacterFailure(
      "kchar 1\nunits meters\nskeleton\nbone a -1 0 0 0 0 0 0 1 1 1 1\n"
      "bone a -1 0 0 0 0 0 0 1 1 1 1\nend\n",
      "duplicate bone");
  expectCharacterFailure(
      "kchar 1\nunits meters\nskeleton\nbone a -1 0 0 0 0 0 0 2 1 1 1\nend\n",
      "unit length");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 5\nend\n",
      "index");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 2 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n",
      "count mismatch");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 2 1\nv 0 0 0\nv 1 0 0\nn 0 0 1\nn 0 0 1\n"
      "t 0 0\ni 0 0 1\nend\n",
      "uv count");
  expectCharacterFailure(
      "kchar 1\nunits meters\nskeleton\nbone a -1 0 0 0 0 0 0 1 1 1 1\nend\n"
      "mesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n"
      "skin m\n0 0 0.5\nend\n",
      "sum to 1");
  expectCharacterFailure(
      "kchar 1\nunits meters\nskeleton\nbone a -1 0 0 0 0 0 0 1 1 1 1\nend\n"
      "mesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n"
      "skin m\n0 0 1 0 1 0 1 0 1 0 1\nend\n",
      "bad skin");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n"
      "skin m\n1 0 1\nend\n",
      "in order");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmaterial x\nalbedo_texture /etc/passwd\nend\n",
      "path");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmaterial x\nalbedo_texture ../secret.png\nend\n",
      "path");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmaterial x\nalbedo_texture a\\b.png\nend\n",
      "path");
  expectCharacterFailure("kchar 1\nunits meters\nfoo\n", "unknown");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 1 1\nv 0 0 0\nn 0 0 1\n",
      "without end");
  expectCharacterFailure("kchar 1\nunits meters\nmesh m 1 1\n", "without end");
  std::string longLine = "#";
  longLine.append(5000U, 'a');
  expectCharacterFailure("kchar 1\n" + longLine + "\n", "4096");
  expectCharacterFailure(
      "kchar 1\nunits meters\nmesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n"
      "hair a.hair bad/name\n",
      "hair");
  // Extension sections are skipped for forward compatibility.
  CharacterAsset asset;
  std::string error;
  KIMIA_REQUIRE(parseCharacterText(
      "kchar 1\nunits meters\nx-future stuff here\nwhatever\nend\n"
      "mesh m 1 1\nv 0 0 0\nn 0 0 1\ni 0 0 0\nend\n",
      asset, error));
}

KIMIA_TEST(malformed_animation_inputs_are_rejected) {
  expectAnimationFailure("kchar 1\n", "kanim 1");
  expectAnimationFailure("kanim 2\n", "kanim 1");
  expectAnimationFailure("kanim 1\nprofile kimia\n", "duration");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0.5 0 0 0 0 0 0 1 1 1 1\n"
      "key 0.2 0 0 0 0 0 0 1 1 1 1\nend\n",
      "strictly increase");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0.5 0 0 0 0 0 0 1 1 1 1\n"
      "key 0.5 0 0 0 0 0 0 1 1 1 1\nend\n",
      "strictly increase");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\n"
      "key 2 0 0 0 0 0 0 1 1 1 1\nend\n",
      "duration");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n"
      "event land 2.0\n",
      "event time");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\n"
      "key 1 0 0 0 0 0 0 1 1 1 1\nend\n",
      "duration 0");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\ntrack root\nend\n",
      "no keys");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 3 1 1 1\nend\n",
      "unit length");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 inf 0 0 0 1 1 1 1\nend\n",
      "nonfinite");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n",
      "duplicate track");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n"
      "retarget\nmap a b\nmap a c\nend\n",
      "duplicate map");
  expectAnimationFailure(
      "kanim 1\nprofile kimia\nduration 1.0\n"
      "track root\nkey 0 0 0 0 0 0 0 1 1 1 1\nend\n"
      "bogus 1\n",
      "unknown");
}

KIMIA_TEST(path_policy_and_missing_dependency) {
  CharacterAsset asset = makeSampleCharacter();
  const std::string text = writeCharacterText(asset);
  CharacterAsset parsed;
  std::string error;

  // Default load validates path policy only.
  KIMIA_REQUIRE(parseCharacterText(text, parsed, error));

  // requireTextureFiles checks existence under assetRoot.
  CharacterLoadOptions options;
  options.requireTextureFiles = true;
  options.assetRoot = ".";
  KIMIA_REQUIRE(!parseCharacterText(text, parsed, error, options));
  KIMIA_REQUIRE(contains(error, "not found"));

  // A present dependency file satisfies the check.
  CharacterAsset withRealTexture = makeSampleCharacter();
  withRealTexture.materials[0].texturePath = "Tests/assets/2x3.png";
  const std::string realText = writeCharacterText(withRealTexture);
  KIMIA_REQUIRE(parseCharacterText(realText, parsed, error, options));

  // File-level API reports a missing file without touching the output.
  CharacterAsset untouched;
  untouched.header.name = "SENTINEL";
  KIMIA_REQUIRE(!loadCharacterFile("Tests/assets/definitely_missing.kchar",
                                  untouched, error));
  KIMIA_REQUIRE(contains(error, "cannot open"));
  KIMIA_REQUIRE(untouched.header.name == "SENTINEL");
  KanimClip untouchedClip;
  untouchedClip.name = "SENTINEL";
  KIMIA_REQUIRE(!loadAnimationFile("Tests/assets/definitely_missing.kanim",
                                  untouchedClip, error));
  KIMIA_REQUIRE(untouchedClip.name == "SENTINEL");
}

KIMIA_TEST(writer_is_deterministic) {
  const CharacterAsset asset = makeSampleCharacter();
  KIMIA_REQUIRE(writeCharacterText(asset) == writeCharacterText(asset));
  const KanimClip clip = makeSampleClip();
  KIMIA_REQUIRE(writeAnimationText(clip) == writeAnimationText(clip));
}

KIMIA_TEST(character_samples_load_and_animate) {
  // --- sample character (committed data file) ---
  CharacterAsset hero;
  std::string error;
  KIMIA_REQUIRE(loadCharacterFile("Tests/assets/sample_hero.kchar", hero, error));
  KIMIA_REQUIRE(hero.skeleton.bones.size() == 3U);
  KIMIA_REQUIRE(hero.parts.size() == 2U);
  KIMIA_REQUIRE(hero.parts[0].skins.size() == 3U);
  KIMIA_REQUIRE(hero.parts[1].skins.empty());  // visor is rigid
  KIMIA_REQUIRE(hero.materials.size() == 2U);
  KIMIA_REQUIRE(hero.skeleton.findBone("spine") == 1);
  // Independent reference: spine joint sits at (0,1,0), so its inverse bind
  // translates by -1 along y.
  KIMIA_REQUIRE(test::near(hero.skeleton.bones[1].inverseBindPose.m_[13], -1.0, 1e-12));

  // --- profile kimia walk cycle against the hand-checked reference value ---
  KanimClip walk;
  KIMIA_REQUIRE(loadAnimationFile("Tests/assets/sample_walk.kanim", walk, error));
  KIMIA_REQUIRE(walk.profile == KanimProfile::Kimia);
  KIMIA_REQUIRE(walk.events.size() == 2U);
  AnimationClip bound;
  KanimApplyReport report;
  KIMIA_REQUIRE(bindKanimToSkeleton(walk, hero.skeleton, bound, report, error));
  KIMIA_REQUIRE(report.matchedTracks == 2U);
  std::vector<Transform3D> pose;
  samplePose(hero.skeleton, bound, 0.25, pose);
  KIMIA_REQUIRE(test::near(pose[0].position.y, 0.05, 1e-12));  // lerp(0, 0.1)
  KIMIA_REQUIRE(test::near(pose[1].position.y, 1.0, 1e-12));   // rest held

  // --- profile fbx walk cycle through the retarget map ---
  KanimClip walkFbx;
  KIMIA_REQUIRE(loadAnimationFile("Tests/assets/sample_walk_fbx.kanim", walkFbx, error));
  KIMIA_REQUIRE(walkFbx.profile == KanimProfile::Fbx);
  AnimationClip boundFbx;
  KanimApplyReport reportFbx;
  KIMIA_REQUIRE(bindKanimToSkeleton(walkFbx, hero.skeleton, boundFbx, reportFbx, error));
  KIMIA_REQUIRE(reportFbx.matchedTracks == 2U);
  KIMIA_REQUIRE(reportFbx.unmatchedTracks.empty());
  samplePose(hero.skeleton, boundFbx, 0.25, pose);
  KIMIA_REQUIRE(test::near(pose[0].position.y, 0.05, 1e-12));

  // --- canonical round-trip of every committed sample file ---
  CharacterAsset heroParsed;
  KIMIA_REQUIRE(loadCharacterFile("Tests/assets/sample_hero.kchar", heroParsed, error));
  KIMIA_REQUIRE(writeCharacterText(hero) == writeCharacterText(heroParsed));
  KanimClip walkParsed;
  KIMIA_REQUIRE(loadAnimationFile("Tests/assets/sample_walk.kanim", walkParsed, error));
  KIMIA_REQUIRE(writeAnimationText(walk) == writeAnimationText(walkParsed));

  // --- measured performance numbers (CPU, this sandbox) ---
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 2000; ++i) {
    CharacterAsset scratch;
    KIMIA_REQUIRE(parseCharacterText(writeCharacterText(hero), scratch, error));
  }
  const auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < 2000; ++i) {
    KanimClip scratch;
    KIMIA_REQUIRE(parseAnimationText(writeAnimationText(walkFbx), scratch, error));
  }
  const auto t2 = std::chrono::steady_clock::now();
  const f64 charUs =
      std::chrono::duration<f64, std::micro>(t1 - t0).count() / 2000.0;
  const f64 animUs =
      std::chrono::duration<f64, std::micro>(t2 - t1).count() / 2000.0;
  std::printf("NOTE kchar parse+write cycle: %.1f us/file\n", charUs);
  std::printf("NOTE kanim parse+write cycle: %.1f us/file\n", animUs);
}

// --- Stage 43: the formats in the WORLD, not just the parser ---
//
// Everything above proves the files parse. These two prove the point of the
// stage: a .kchar named in meshfile and .kanim files named in anim lines
// play through the real WorldEditor — triggers, the Animator, and the
// character gait machinery — with geometry that actually moves.

using test::tmpPath;

struct RuntimeAssets43 {
  std::string character;
  std::string wave;      // looping swing on mixamorig:Arm
  std::string waveonce;  // one-shot twin
  std::string badwave;   // tracks a bone the sample skeleton does not have
};

KanimClip makeWaveClip43(const std::string& name, bool loop, const std::string& bone) {
  KanimClip clip;
  clip.header.units = assets::CharacterUnits::Meters;
  clip.header.handedness = assets::CharacterHandedness::Right;
  clip.header.upAxis = assets::CharacterUpAxis::Y;
  clip.profile = KanimProfile::Kimia;
  clip.name = name;
  clip.duration = 1.0;
  clip.loop = loop;
  KanimNamedTrack track;
  track.bone = bone;
  BoneKey first;
  first.time = 0.0;
  first.pose.position = Vec3{1.0, 0.0, 0.0};
  first.pose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  first.pose.scale = Vec3{1.0, 1.0, 1.0};
  BoneKey mid;
  mid.time = 0.5;
  mid.pose.position = Vec3{1.0, 0.0, 0.0};
  mid.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 1.5707963);
  mid.pose.scale = Vec3{1.0, 1.0, 1.0};
  BoneKey last;
  last.time = 1.0;
  last.pose.position = Vec3{1.0, 0.0, 0.0};
  last.pose.rotation = Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 3.1415926);
  last.pose.scale = Vec3{1.0, 1.0, 1.0};
  track.keys = {first, mid, last};
  clip.tracks.push_back(track);
  return clip;
}

RuntimeAssets43 writeRuntimeAssets43() {
  RuntimeAssets43 out;
  out.character = tmpPath("hero43.kchar");
  out.wave = tmpPath("wave43.kanim");
  out.waveonce = tmpPath("waveonce43.kanim");
  out.badwave = tmpPath("badwave43.kanim");
  std::string error;
  KIMIA_REQUIRE(assets::saveCharacterFile(out.character, makeSampleCharacter(), error));
  KIMIA_REQUIRE(assets::saveAnimationFile(out.wave, makeWaveClip43("wave", true, "mixamorig:Arm"), error));
  KIMIA_REQUIRE(
      assets::saveAnimationFile(out.waveonce, makeWaveClip43("waveonce", false, "mixamorig:Arm"), error));
  KIMIA_REQUIRE(
      assets::saveAnimationFile(out.badwave, makeWaveClip43("badwave", false, "no_such_bone"), error));
  return out;
}

bool writeText43(const std::string& path, const std::string& text) {
  std::FILE* out = std::fopen(path.c_str(), "wb");
  if (out == nullptr) return false;
  const bool ok = std::fwrite(text.data(), 1U, text.size(), out) == text.size();
  std::fclose(out);
  return ok;
}

f64 maxVertexDelta43(const MeshData& a, const MeshData& b) {
  f64 best = 0.0;
  const usize count = std::min(a.positions.size(), b.positions.size());
  for (usize v = 0; v < count; ++v) {
    const Vec3 d = a.positions[v] - b.positions[v];
    best = std::max(best, d.length());
  }
  return best;
}

KIMIA_TEST(kchar_character_plays_kanim_through_world_triggers) {
  const RuntimeAssets43 files = writeRuntimeAssets43();
  const std::string worldPath = tmpPath("kchar_runtime.kimia");
  const std::string text =
      "# KIMIA scene v1\n"
      "# name KcharRuntime\n"
      "e \"Ground\" mesh plane pos 0.000000 0.000000 0.000000 scale 30.000000 1.000000 30.000000 "
      "color 0.100000 0.350000 0.120000 rough 0.900000\n"
      "e \"Hero\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
      files.character +
      "\" color 0.900000 0.800000 0.700000 rough 0.600000"
      " anim \"wave\" \"idle\" loop 1.000000 \"" +
      files.wave + "\" anim \"waveonce\" \"kick\" once 1.000000 \"" + files.waveonce +
      "\" anim \"badwave\" \"bad\" once 1.000000 \"" + files.badwave + "\"\n";
  KIMIA_REQUIRE(writeText43(worldPath, text));

  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(worldPath, error));
  KIMIA_REQUIRE(editor.enterPlayMode());  // trigger clocks run in Play time
  // The character file is a meshfile like any FBX: skeleton, clips list.
  KIMIA_REQUIRE(editor.hasSkeleton("Hero"));
  const std::vector<std::string> clips = editor.animationClips("Hero");
  KIMIA_REQUIRE(std::find(clips.begin(), clips.end(), "wave") != clips.end());
  KIMIA_REQUIRE(std::find(clips.begin(), clips.end(), "waveonce") != clips.end());

  const auto bind = assets::loadCharacterSkinned(files.character, error);
  KIMIA_REQUIRE(bind.has_value());

  // Trigger-fired loop, posed by the Animator and skinned into geometry.
  KIMIA_REQUIRE(editor.fireTrigger("idle") >= 1U);
  editor.update(0.25);
  MeshData poseA;
  KIMIA_REQUIRE(editor.posedMesh("Hero", poseA));
  KIMIA_REQUIRE(poseA.positions.size() == bind->skinned.bindMesh.positions.size());
  editor.update(0.35);
  MeshData poseB;
  KIMIA_REQUIRE(editor.posedMesh("Hero", poseB));
  KIMIA_REQUIRE(maxVertexDelta43(poseA, poseB) > 0.01);  // the swing advances
  KIMIA_REQUIRE(maxVertexDelta43(poseB, bind->skinned.bindMesh) > 0.05);

  // One-shot trigger clip, reported as playing under its source file.
  KIMIA_REQUIRE(editor.fireTrigger("kick") >= 1U);
  editor.update(0.1);
  MeshData poseC;
  KIMIA_REQUIRE(editor.posedMesh("Hero", poseC));
  bool sawOnce = false;
  for (const std::string& playing : editor.playingAnimations())
    sawOnce = sawOnce || playing.find("waveonce") != std::string::npos;
  KIMIA_REQUIRE(sawOnce);

  // Direct playClip with only the .kanim path: the compatible character is
  // found by bone-name binding, the same way a loose FBX clip finds one.
  editor.playClip(files.wave, "wave", "");
  editor.update(0.1);
  MeshData poseD;
  KIMIA_REQUIRE(editor.posedMesh("Hero", poseD));

  // Retargeted playback through the World: the clip names a bone the
  // character does not have ("Arm_L") and its retarget table maps it onto
  // "mixamorig:Arm" — the runtime applies the map when binding.
  {
    KanimClip retargeted = makeWaveClip43("retargetwave", true, "Arm_L");
    retargeted.retarget.push_back(assets::KanimRetargetEntry{"Arm_L", "mixamorig:Arm"});
    const std::string retargetPath = tmpPath("retarget43.kanim");
    std::string saveError;
    KIMIA_REQUIRE(assets::saveAnimationFile(retargetPath, retargeted, saveError));
    const std::string worldPath2 = tmpPath("kchar_retarget.kimia");
    const std::string text2 =
        "# KIMIA scene v1\n# name KcharRetarget\n"
        "e \"Ground\" mesh plane pos 0.000000 0.000000 0.000000 scale 30.000000 1.000000 30.000000 "
        "color 0.100000 0.350000 0.120000 rough 0.900000\n"
        "e \"Hero\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
        files.character +
        "\" color 0.900000 0.800000 0.700000 rough 0.600000"
        " anim \"retargetwave\" \"retarget\" loop 1.000000 \"" +
        retargetPath + "\"\n";
    KIMIA_REQUIRE(writeText43(worldPath2, text2));
    WorldEditor retargetEditor;
    KIMIA_REQUIRE(retargetEditor.loadWorld(worldPath2, error));
    KIMIA_REQUIRE(retargetEditor.enterPlayMode());
    KIMIA_REQUIRE(retargetEditor.fireTrigger("retarget") >= 1U);
    retargetEditor.update(0.3);
    MeshData posedRetarget;
    KIMIA_REQUIRE(retargetEditor.posedMesh("Hero", posedRetarget));
    KIMIA_REQUIRE(retargetEditor.lastAnimationError().empty());
  }

  // A clip for a skeleton that is not there fails loudly and poses nothing:
  // the diagnostic names the mismatch instead of freezing in a fake pose.
  KIMIA_REQUIRE(editor.fireTrigger("bad") >= 1U);
  editor.update(0.05);
  MeshData poseE;
  KIMIA_REQUIRE(!editor.posedMesh("Hero", poseE));
  KIMIA_REQUIRE(editor.lastAnimationError().find("cannot play") != std::string::npos);
  KIMIA_REQUIRE(editor.lastAnimationError().find("no_such_bone") != std::string::npos);
}

KIMIA_TEST(kchar_squad_drives_character_gait_from_kanim_clips) {
  // The match-character half: the role entity ("Squad") carries a .kchar as
  // meshfile and .kanim bindings for the gait triggers, and AI bodies pose
  // from them through bindAnimComponent — no FBX anywhere on the path.
  const RuntimeAssets43 files = writeRuntimeAssets43();
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(editor.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Squad\"", 0U) != 0U) {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  text +=
      "e \"Squad\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
      files.character +
      "\" color 0.250000 0.450000 0.950000 rough 0.600000"
      " anim \"wave\" \"idle\" loop 1.000000 \"" +
      files.wave + "\" anim \"wave\" \"walk\" loop 1.000000 \"" + files.wave +
      "\" anim \"wave\" \"run\" loop 1.000000 \"" +
      files.wave + "\"\n";
  const std::string worldPath = tmpPath("kchar_gait.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));
  const auto bind = assets::loadCharacterSkinned(files.character, error);
  KIMIA_REQUIRE(bind.has_value());
  play.setAiSkill(0.6);
  KIMIA_REQUIRE(play.enterPlayMode());

  bool sawClip = false;
  bool sawIdle = false;
  bool sawWalk = false;
  bool sawRun = false;
  f64 bestDelta = 0.0;
  for (i32 f = 0; f < 1800 && (bestDelta <= 0.05 || !sawRun); ++f) {
    play.update(1.0 / 60.0);
    for (const u32 id : play.squadIds()) {
      if (id == kPrimaryCharacter) continue;
      if (play.characterClip(id) != "wave") continue;
      sawClip = true;
      switch (play.gaitState(id)) {
        case WorldEditor::Gait::Idle: sawIdle = true; break;
        case WorldEditor::Gait::Walk: sawWalk = true; break;
        case WorldEditor::Gait::Run:
        case WorldEditor::Gait::Sprint: sawRun = true; break;
        case WorldEditor::Gait::Stopping: break;
        case WorldEditor::Gait::Start: sawWalk = true; break;
        case WorldEditor::Gait::Turn: sawIdle = true; break;
        case WorldEditor::Gait::Backward: sawWalk = true; break;
      }
      MeshData pose;
      if (play.posedCharacterMesh(id, pose)) {
        bestDelta = std::max(bestDelta, maxVertexDelta43(pose, bind->skinned.bindMesh));
      }
    }
  }
  if (!sawIdle) {
    // A live match may never stand still long enough to read Idle; switch
    // the AI off and let the bodies settle — Stopping hands back to Idle,
    // which is the transition under test.
    play.setAiSkill(0.0);
    for (i32 f = 0; f < 600 && !sawIdle; ++f) {
      play.update(1.0 / 60.0);
      for (const u32 id : play.squadIds()) {
        if (id == kPrimaryCharacter) continue;
        if (play.characterClip(id) != "wave") continue;
        if (play.gaitState(id) == WorldEditor::Gait::Idle) sawIdle = true;
      }
    }
  }
  if (!sawWalk) {
    // AI pace is playerSpeed * 0.92 * skill (Ai.cpp), so skill 0.2 puts every
    // moving body at ~18% of the run reference — squarely in the Walk band
    // (10–30%), which a full-speed chase jumps straight over.
    play.setAiSkill(0.2);
    for (i32 f = 0; f < 900 && !sawWalk; ++f) {
      play.update(1.0 / 60.0);
      for (const u32 id : play.squadIds()) {
        if (id == kPrimaryCharacter) continue;
        if (play.characterClip(id) != "wave") continue;
        if (play.gaitState(id) == WorldEditor::Gait::Walk) sawWalk = true;
      }
    }
  }
  KIMIA_REQUIRE(sawClip);          // gait machinery bound the .kanim
  KIMIA_REQUIRE(bestDelta > 0.05); // ...and the mesh really posed from it
  // One continuous session crossed Idle -> Walk -> Run on .kanim bindings:
  // the gait hand-offs (and their Animator blends) ride the native format.
  KIMIA_REQUIRE(sawIdle);
  KIMIA_REQUIRE(sawWalk);
  KIMIA_REQUIRE(sawRun);
}

KIMIA_TEST(kchar_animator_root_strip_pins_travel) {
  // Phase 45: StripHorizontal pins the root's local XZ to rest inside each
  // state (before any cross-fade), keeping vertical bob and rotation;
  // Apply keeps the authored travel. Locomotion bindings in World strip so
  // the physics body owns displacement exactly once.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const auto kanim = assets::loadAnimationAsset(root + "footballer/walk.kanim", error);
  KIMIA_REQUIRE(kanim.has_value());
  AnimationClip bound;
  KanimApplyReport report;
  KIMIA_REQUIRE(bindKanimToSkeleton(*kanim, skinned->skinned.skeleton, bound, report, error));
  const i32 hips = skinned->skinned.skeleton.findBone("Hips");
  KIMIA_REQUIRE(hips >= 0);
  const Vec3& hipsRest = skinned->skinned.skeleton.bones[static_cast<usize>(hips)].restPose.position;

  const auto sampleRootAt = [&](RootMotionMode mode, f64 advanceTo) {
    Animator animator;
    animator.setTarget(&skinned->skinned.skeleton);
    const AnimatorClip ref{&skinned->skinned.skeleton, &bound, "walk"};
    KIMIA_REQUIRE(animator.bindAction("walk", ref, true, 1.0, 0.0, mode));
    KIMIA_REQUIRE(animator.playAction("walk"));
    animator.update(advanceTo);
    std::vector<Transform3D> pose;
    KIMIA_REQUIRE(animator.samplePose(pose));
    return pose[static_cast<usize>(hips)].position;
  };

  // Stripped: XZ at rest at both phases; Y still bobs (0.980 @0.2s vs
  // 0.927 @0.4s on the authored keys).
  const Vec3 stripA = sampleRootAt(RootMotionMode::StripHorizontal, 0.2);
  const Vec3 stripB = sampleRootAt(RootMotionMode::StripHorizontal, 0.4);
  KIMIA_REQUIRE(std::abs(stripA.x - hipsRest.x) < 1e-6);
  KIMIA_REQUIRE(std::abs(stripA.z - hipsRest.z) < 1e-6);
  KIMIA_REQUIRE(std::abs(stripB.x - hipsRest.x) < 1e-6);
  KIMIA_REQUIRE(std::abs(stripB.z - hipsRest.z) < 1e-6);
  KIMIA_REQUIRE(std::abs(stripA.y - stripB.y) > 0.02);

  // Applied: authored travel intact (z=0.303 @0.2s, z=0.606 @0.4s).
  const Vec3 applyA = sampleRootAt(RootMotionMode::Apply, 0.2);
  const Vec3 applyB = sampleRootAt(RootMotionMode::Apply, 0.4);
  KIMIA_REQUIRE(std::abs(applyA.x - hipsRest.x) < 1e-6);
  KIMIA_REQUIRE(std::abs(applyA.z - 0.303) < 0.02);
  KIMIA_REQUIRE(std::abs(applyB.z - 0.606) < 0.02);
}

KIMIA_TEST(kchar_runtime_foot_lock_settled_walk) {
  // Phase 45 runtime proof, protocol-identical to kimia_bench_anim's world
  // phases (same fixture surgery, same warm-up run phase, same first-two
  // sampled bodies): root travel stripped, playback rate-matched, sole
  // anchor planted through authored contact. Bench settled-walk slide:
  // 0.551 m/s with the lock ablated vs 0.199 m/s locked — the threshold
  // sits between, so this fails if the lock (or rate matching, or the
  // facing convention) regresses. Facing is asserted in the same run:
  // squadFacing must track velocity (dot > 0.8), not its Z mirror.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 footBones[2] = {skel.findBone("LeftFoot"), skel.findBone("RightFoot")};
  KIMIA_REQUIRE(footBones[0] >= 0 && footBones[1] >= 0);
  i32 anchorVert[2] = {-1, -1};
  for (usize foot = 0; foot < 2U; ++foot) {
    f64 bestY = 1e300, bestZ = 0.0;
    for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
      const VertexSkin& skin = skinned->skinned.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) {
          best = skin.weights[k];
          dominant = static_cast<i32>(skin.bones[k]);
        }
      }
      if (dominant != footBones[foot]) continue;
      const Vec3& p = skinned->skinned.bindMesh.positions[v];
      if (p.y < bestY - 1e-9 || (std::abs(p.y - bestY) <= 1e-9 && std::abs(p.z) < std::abs(bestZ))) {
        bestY = p.y;
        bestZ = p.z;
        anchorVert[foot] = static_cast<i32>(v);
      }
    }
    KIMIA_REQUIRE(anchorVert[foot] >= 0);
  }

  WorldEditor editor;
  KIMIA_REQUIRE(editor.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(editor.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Squad\"", 0U) != 0U) {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  text +=
      "e \"Squad\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
      root +
      "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
      " anim \"idle\" \"idle\" loop 1.000000 \"" +
      root + "footballer/idle.kanim\" anim \"walk\" \"walk\" loop 1.000000 \"" + root +
      "footballer/walk.kanim\" anim \"run\" \"run\" loop 1.000000 \"" + root +
      "footballer/run.kanim\"\n";
  const std::string worldPath = tmpPath("kchar_footlock.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));
  KIMIA_REQUIRE(play.enterPlayMode());
  std::vector<u32> sampled;
  for (const u32 id : play.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    sampled.push_back(id);
    if (sampled.size() >= 2U) break;
  }
  KIMIA_REQUIRE(sampled.size() == 2U);

  play.setAiSkill(0.6);
  for (i32 f = 0; f < 720; ++f) play.update(1.0 / 60.0);  // bench warm-up phase

  struct FootSample {
    u32 id;
    usize foot;
    i32 frame;
    Vec3 world;
    Vec3 body;
    f64 localY;
    f64 yaw;
    bool walk;
    i32 clipAge;
    bool locked;  // engine plant live this frame (AnimDebugState)
  };
  std::vector<FootSample> samples;
  std::map<u32, std::string> prevClip;
  std::map<u32, i32> clipAgeOf;
  std::map<u32, Vec3> lastBody;
  long long facingPairs = 0;
  long long facingAligned = 0;
  MeshData pose;
  play.setAiSkill(0.2);
  for (i32 f = 0; f < 720; ++f) {
    play.update(1.0 / 60.0);
    for (const u32 id : sampled) {
      const std::string clipNow = play.characterClip(id);
      clipAgeOf[id] = clipNow == prevClip[id] ? clipAgeOf[id] + 1 : 0;
      prevClip[id] = clipNow;
      const Vec3 body = play.squadPosition(id);
      const f64 yaw = play.squadFacing(id);
      const auto last = lastBody.find(id);
      if (last != lastBody.end()) {
        const f64 dx = body.x - last->second.x;
        const f64 dz = body.z - last->second.z;
        const f64 len = std::sqrt(dx * dx + dz * dz);
        if (len * 60.0 > 0.2) {
          ++facingPairs;
          const f64 dot = (dx / len) * std::sin(yaw) + (dz / len) * std::cos(yaw);
          if (dot > 0.8) ++facingAligned;
        }
      }
      lastBody[id] = body;
      if (!play.posedCharacterMesh(id, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(std::max(anchorVert[0], anchorVert[1])) + 1U)
        continue;
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      const bool walk = play.gaitState(id) == WorldEditor::Gait::Walk;
      WorldEditor::AnimDebugState dbg;
      const bool haveDbg = play.animDebugState(id, dbg);
      for (usize foot = 0; foot < 2U; ++foot) {
        const Vec3 local = pose.positions[static_cast<usize>(anchorVert[foot])];
        const Vec3 world{body.x + local.x * c + local.z * s, body.y - 0.5 + local.y,
                         body.z - local.x * s + local.z * c};
        samples.push_back(FootSample{id, foot, f, world, body, local.y, yaw, walk, clipAgeOf[id],
                                     haveDbg && dbg.lockPlantValid[foot]});
      }
    }
  }

  f64 minY = 1e300;
  for (const FootSample& sample : samples) minY = std::min(minY, sample.localY);
  std::map<u64, FootSample> lastByTrack;
  f64 settledSum = 0.0;
  long long settledCount = 0;
  for (const FootSample& cur : samples) {
    const u64 key = static_cast<u64>(cur.id) * 2U + static_cast<u64>(cur.foot);
    const auto prev = lastByTrack.find(key);
    // Stage 48: planted-only pairs (engine lock live both frames) — the
    // contract being measured. The authored in-band speed is unchanged
    // behaviour and is reported in the sprint-plant probe NOTE.
    if (prev != lastByTrack.end() && cur.frame == prev->second.frame + 1 && cur.walk &&
        cur.clipAge >= 18 && cur.locked && prev->second.locked &&
        (cur.localY <= minY + 0.04 || prev->second.localY <= minY + 0.04)) {
      const f64 dx = cur.world.x - prev->second.world.x;
      const f64 dz = cur.world.z - prev->second.world.z;
      if (std::sqrt(dx * dx + dz * dz) <= 0.5) {
        settledSum += std::sqrt(dx * dx + dz * dz) * 60.0;
        ++settledCount;
      }
    }
    lastByTrack[key] = cur;
  }
  const f64 settledMean = settledCount > 0 ? settledSum / static_cast<f64>(settledCount) : 0.0;
  std::printf("NOTE footlock settled walk: mean=%.3f m/s samples=%lld facing=%lld/%lld aligned\n",
              settledMean, settledCount, facingAligned, facingPairs);
  KIMIA_REQUIRE(settledCount >= 150);
  KIMIA_REQUIRE(settledMean < 0.35);
  KIMIA_REQUIRE(facingPairs >= 100);
  KIMIA_REQUIRE(static_cast<f64>(facingAligned) >= 0.9 * static_cast<f64>(facingPairs));
}

KIMIA_TEST(kchar_runtime_sprint_plant) {
  // Stage 48 sprint-plant regression: steady straight running at walk /
  // run / sprint paces on flat ground. The lock's contract is a still
  // planted foot: sole-anchor world speed during engine-planted frames
  // (lockPlantValid both frames) must stay near zero, and the authored
  // drift from the plant must stay inside the lock offset clamp — the
  // pre-48 window-entry capture anchored the foot up to ~0.6 m before
  // its planted spot on run/sprint clips, saturating the clamp and
  // reading ~1 m/s of slide (probe: sprint planted slide 0.98 m/s,
  // drift max 0.89 m; post-fix 0.013 m/s, max 0.15 m). The near-ground
  // band mean is reported into NOTE only: it also counts the airborne
  // roll-in reach, which is not slide.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 footBones[2] = {skel.findBone("LeftFoot"), skel.findBone("RightFoot")};
  KIMIA_REQUIRE(footBones[0] >= 0 && footBones[1] >= 0);
  i32 anchorVert[2] = {-1, -1};
  for (usize foot = 0; foot < 2U; ++foot) {
    f64 bestY = 1e300, bestZ = 0.0;
    for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
      const VertexSkin& skin = skinned->skinned.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) { best = skin.weights[k]; dominant = static_cast<i32>(skin.bones[k]); }
      }
      if (dominant != footBones[foot]) continue;
      const Vec3& pp = skinned->skinned.bindMesh.positions[v];
      if (pp.y < bestY - 1e-9 || (std::abs(pp.y - bestY) <= 1e-9 && std::abs(pp.z) < std::abs(bestZ))) {
        bestY = pp.y; bestZ = pp.z; anchorVert[foot] = static_cast<i32>(v);
      }
    }
    KIMIA_REQUIRE(anchorVert[foot] >= 0);
  }

  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  const auto footballerLine = [&](const char* name) {
    return std::string("e \"") + name +
           "\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
           root + "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
           " anim \"idle\" \"idle\" loop 1.000000 \"" +
           root + "footballer/idle.kanim\" anim \"walk\" \"walk\" loop 1.000000 \"" + root +
           "footballer/walk.kanim\" anim \"run\" \"run\" loop 1.000000 \"" + root +
           "footballer/run.kanim\" anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
           "footballer/sprint.kanim\"\n";
  };
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    const bool isSquad = line.rfind("e \"Squad\"", 0U) == 0U;
    const bool isPlayer = line.rfind("e \"Player\"", 0U) == 0U;
    if (isSquad || isPlayer) text += footballerLine(isPlayer ? "Player" : "Squad");
    else { text += line; text += "\n"; }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_sprintplant.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  struct PlantStats {
    f64 lockSum = 0.0; long long lockN = 0;         // posed anchor speed, planted both frames
    f64 driftSum = 0.0, driftMax = 0.0;             // authored anchor distance from plant
    f64 speedSum = 0.0; long long speedN = 0;
    long long sprintFrames = 0, runFrames = 0, walkFrames = 0;
  };
  // Pace pins the run reference at 5.0 m/s; analog input magnitude picks
  // the band. The street pitch is 16 m long, so the lane is legs:
  // teleport back at z < -6, measure only leg-age > 50 frames.
  const auto drive = [&](f64 inputMag, f64 maxLockSlide, const char* label) {
    PlantStats st;
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld(worldPath, error));
    KIMIA_REQUIRE(play.enterPlayMode());
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    play.setPlayerPosition(Vec3{0.0, 0.8, 6.0});
    play.setAimYaw(3.141592653589793);
    play.setPlayerPace(5.0);
    play.setMoveInput(0.0, -inputMag);
    MeshData pose;
    Vec3 lastBody{}; bool haveLast = false;
    struct Rec { i32 frame; i32 legAge; Vec3 anchor[2]; Vec3 authored[2]; Vec3 plant[2]; bool locked[2]; };
    std::vector<Rec> recs;
    i32 legAge = 0;
    for (i32 f = 0; f < 1500; ++f) {
      play.update(1.0 / 60.0);
      ++legAge;
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      if (body.z < -6.0) {
        play.setPlayerPosition(Vec3{0.0, 0.8, 6.0});
        play.setAimYaw(3.141592653589793);
        legAge = 0;
        haveLast = false;
        continue;
      }
      if (haveLast && legAge > 50) {
        const f64 sp = (body - lastBody).length() * 60.0;
        if (sp < 20.0) { st.speedSum += sp; ++st.speedN; }
      }
      lastBody = body; haveLast = true;
      if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(std::max(anchorVert[0], anchorVert[1])) + 1U) continue;
      Rec rec; rec.frame = f; rec.legAge = legAge;
      const f64 yaw = play.squadFacing(kPrimaryCharacter);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      WorldEditor::AnimDebugState dbg;
      const bool haveDbg = play.animDebugState(kPrimaryCharacter, dbg);
      for (usize foot = 0; foot < 2U; ++foot) {
        const Vec3 local = pose.positions[static_cast<usize>(anchorVert[foot])];
        rec.anchor[foot] = Vec3{body.x + local.x * c + local.z * s, body.y - 0.5 + local.y,
                                body.z - local.x * s + local.z * c};
        rec.locked[foot] = haveDbg && dbg.lockPlantValid[foot];
        rec.authored[foot] = haveDbg ? dbg.footAnchorWorld[foot] : rec.anchor[foot];
        rec.plant[foot] = haveDbg ? dbg.lockPlantWorld[foot] : Vec3{};
      }
      if (haveDbg && legAge > 50) {
        if (dbg.gait == WorldEditor::Gait::Sprint) ++st.sprintFrames;
        else if (dbg.gait == WorldEditor::Gait::Run) ++st.runFrames;
        else if (dbg.gait == WorldEditor::Gait::Walk) ++st.walkFrames;
      }
      recs.push_back(rec);
    }
    for (usize i = 1; i < recs.size(); ++i) {
      if (recs[i].frame != recs[i - 1].frame + 1 || recs[i].legAge < 50) continue;
      for (usize foot = 0; foot < 2U; ++foot) {
        if (!(recs[i].locked[foot] && recs[i - 1].locked[foot])) continue;
        const f64 v = (recs[i].anchor[foot] - recs[i - 1].anchor[foot]).length() * 60.0;
        if (v > 20.0) continue;
        st.lockSum += v; ++st.lockN;
        const Vec3 dd{recs[i].authored[foot].x - recs[i].plant[foot].x, 0.0,
                      recs[i].authored[foot].z - recs[i].plant[foot].z};
        const f64 drift = dd.length();
        st.driftSum += drift;
        st.driftMax = std::max(st.driftMax, drift);
      }
    }
    const f64 lockMean = st.lockN ? st.lockSum / static_cast<f64>(st.lockN) : 1e300;
    std::printf("NOTE sprintplant %s speed=%.3f gait(W/R/S)=%lld/%lld/%lld planted=%.3f (n=%lld) driftMean=%.3f driftMax=%.3f\n",
                label, st.speedN ? st.speedSum / static_cast<f64>(st.speedN) : 0.0,
                st.walkFrames, st.runFrames, st.sprintFrames, lockMean, st.lockN,
                st.lockN ? st.driftSum / static_cast<f64>(st.lockN) : 0.0, st.driftMax);
    KIMIA_REQUIRE(st.lockN >= 150);
    KIMIA_REQUIRE(lockMean < maxLockSlide);
    KIMIA_REQUIRE(st.driftMax < 0.40);  // inside the lock offset clamp (was 0.89 pre-fix)
  };
  drive(0.24, 0.10, "walk");
  drive(0.50, 0.35, "run");
  drive(1.00, 0.10, "sprint");
}

KIMIA_TEST(kchar_runtime_arm_ik) {
  // Phase 48 arm IK wiring: caller world hand targets on the arm chains.
  // Contract: an engaged arm brings its hand tip to the target (clamped
  // to reach), the other arm stays authored, an unreachable target clamps
  // at full reach instead of stretching, and clearing the target releases
  // the arm back to the authored pose (weight decays to zero).
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 handBone = skel.findBone("LeftHand");
  KIMIA_REQUIRE(handBone >= 0);
  // Hand tip: dominant-weight vertex farthest from the elbow (hand bone)
  // bind origin — the same material point the engine solves to.
  i32 tipVert = -1;
  {
    std::vector<Transform3D> restLocals;
    restLocals.reserve(skel.bones.size());
    for (const Bone& b : skel.bones) restLocals.push_back(b.restPose);
    std::vector<Mat4> bindWorld;
    computeWorldMatrices(skel, restLocals, bindWorld);
    const Mat4& hm = bindWorld[static_cast<usize>(handBone)];
    const Vec3 elbow{hm.at(3, 0), hm.at(3, 1), hm.at(3, 2)};
    f64 bestD = -1.0;
    for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
      const VertexSkin& skin = skinned->skinned.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) { best = skin.weights[k]; dominant = static_cast<i32>(skin.bones[k]); }
      }
      if (dominant != handBone) continue;
      const f64 d = (skinned->skinned.bindMesh.positions[v] - elbow).length();
      if (d > bestD) { bestD = d; tipVert = static_cast<i32>(v); }
    }
  }
  KIMIA_REQUIRE(tipVert >= 0);

  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  const auto footballerLine = [&](const char* name) {
    return std::string("e \"") + name +
           "\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
           root + "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
           " anim \"idle\" \"idle\" loop 1.000000 \"" +
           root + "footballer/idle.kanim\" anim \"walk\" \"walk\" loop 1.000000 \"" + root +
           "footballer/walk.kanim\" anim \"run\" \"run\" loop 1.000000 \"" + root +
           "footballer/run.kanim\" anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
           "footballer/sprint.kanim\"\n";
  };
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    const bool isSquad = line.rfind("e \"Squad\"", 0U) == 0U;
    const bool isPlayer = line.rfind("e \"Player\"", 0U) == 0U;
    if (isSquad || isPlayer) text += footballerLine(isPlayer ? "Player" : "Squad");
    else { text += line; text += "\n"; }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_armik.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));
  KIMIA_REQUIRE(play.enterPlayMode());
  for (const u32 id : play.squadIds()) {
    if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
  }
  // Ball well inside the pitch: on a touch/end line the rules would
  // award a restart (playStopped) and freeze animation updates.
  play.setBallPosition(Vec3{0.0, 0.6, -6.0});
  play.setPlayerPosition(Vec3{0.0, 0.8, 6.0});
  play.setAimYaw(3.141592653589793);  // facing -Z
  play.setPlayerPace(5.0);

  MeshData pose;
  const auto tipWorld = [&]() {
    if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) return Vec3{1e300, 0.0, 0.0};
    const Vec3 body = play.squadPosition(kPrimaryCharacter);
    const f64 yaw = play.squadFacing(kPrimaryCharacter);
    const f64 c = std::cos(yaw), sn = std::sin(yaw);
    const Vec3 local = pose.positions[static_cast<usize>(tipVert)];
    return Vec3{body.x + local.x * c + local.z * sn, body.y - 0.5 + local.y,
                body.z - local.x * sn + local.z * c};
  };
  const auto runFrames = [&](i32 n) {
    for (i32 f = 0; f < n; ++f) play.update(1.0 / 60.0);
  };

  runFrames(60);  // settle into idle; chains discovered at bind
  WorldEditor::AnimDebugState dbg;
  KIMIA_REQUIRE(play.animDebugState(kPrimaryCharacter, dbg));
  KIMIA_REQUIRE(!dbg.armEngaged[0] && !dbg.armEngaged[1]);
  const Vec3 authored = tipWorld();
  KIMIA_REQUIRE(authored.x < 1e299);
  const Vec3 body = play.squadPosition(kPrimaryCharacter);
  const f64 yaw = play.squadFacing(kPrimaryCharacter);
  const Vec3 facing{std::sin(yaw), 0.0, std::cos(yaw)};
  const Vec3 right{std::cos(yaw), 0.0, -std::sin(yaw)};
  // Reachable hand target: in front of the left shoulder, mid-height.
  const Vec3 target{body.x + right.x * 0.22 + facing.x * 0.35, body.y + 0.55,
                    body.z + right.z * 0.22 + facing.z * 0.35};
  play.setArmIkTarget(kPrimaryCharacter, 0U, target, 1.0);
  runFrames(40);  // engagement ramp (~90 ms) long settled
  const Vec3 reached = tipWorld();
  KIMIA_REQUIRE(play.animDebugState(kPrimaryCharacter, dbg));
  const f64 reachErr = (reached - target).length();
  std::printf("NOTE armik clip=%s reached err=%.3f m weight=%.3f flexion=%.1f engaged=%d/%d\n",
              dbg.clip.c_str(), reachErr, dbg.armWeight[0], dbg.armFlexionDeg[0],
              dbg.armEngaged[0] ? 1 : 0, dbg.armEngaged[1] ? 1 : 0);
  KIMIA_REQUIRE(dbg.armEngaged[0]);
  KIMIA_REQUIRE(!dbg.armEngaged[1]);  // side isolation
  KIMIA_REQUIRE(dbg.armWeight[0] > 0.95);
  KIMIA_REQUIRE(reachErr < 0.06);
  KIMIA_REQUIRE((reached - authored).length() > 0.15);
  KIMIA_REQUIRE(dbg.armFlexionDeg[0] >= 0.0 && dbg.armFlexionDeg[0] < 175.0);

  // Unreachable target: clamps at full reach toward it, no stretch and
  // no explosion (tip stays near the body and swings forward).
  const Vec3 farTarget{body.x + facing.x * 3.0, body.y + 0.5, body.z + facing.z * 3.0};
  play.setArmIkTarget(kPrimaryCharacter, 0U, farTarget, 1.0);
  runFrames(40);
  const Vec3 clamped = tipWorld();
  std::printf("NOTE armik clamp tip-to-target=%.3f tip-to-body=%.3f\n",
              (clamped - farTarget).length(), (clamped - body).length());
  KIMIA_REQUIRE((clamped - farTarget).length() > 2.0);
  KIMIA_REQUIRE((clamped - body).length() < 1.2);
  KIMIA_REQUIRE(clamped.z < authored.z - 0.10);  // swung forward (-Z facing)

  // Release: weight decays to zero and the hand leaves the target.
  play.clearArmIkTarget(kPrimaryCharacter, 0U);
  runFrames(40);
  KIMIA_REQUIRE(play.animDebugState(kPrimaryCharacter, dbg));
  const Vec3 released = tipWorld();
  std::printf("NOTE armik released weight=%.3f engaged=%d tip-to-target=%.3f\n",
              dbg.armWeight[0], dbg.armEngaged[0] ? 1 : 0,
              (released - farTarget).length());
  KIMIA_REQUIRE(dbg.armWeight[0] < 0.02);
  KIMIA_REQUIRE(!dbg.armEngaged[0]);
}

KIMIA_TEST(kchar_runtime_rotated_collider) {
  // Stage 49 rotated-collider regression: an entity rotated 90 degrees
  // must collide where it VISIBLY stands. The wall (4 m long in X) is
  // yawed to run along Z; physics stores the conservative axis-aligned
  // bake of the rotated box. Pre-49 the collider kept the unrotated
  // scale box: characters ghosted through the visible wall (lane x=0
  // reached z=2.6 through its span) and hit an invisible wall where
  // none shows (lane x=-1.5 stopped at the same z=2.6).
  std::string error;
  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld("Worlds/anim46_test.kimia", error));
  KIMIA_REQUIRE(play.enterPlayMode());
  for (const u32 id : play.squadIds()) {
    if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
  }
  play.setBallPosition(Vec3{0.0, 0.6, -6.0});  // in play: no restart freeze
  const std::string wall = play.createObject("wall", Vec3{0.0, 0.0, 3.0});
  KIMIA_REQUIRE(!wall.empty());
  KIMIA_REQUIRE(play.setEntityTransform(wall, Vec3{0.0, 0.5, 3.0}, Vec3{4.0, 1.0, 0.2}));
  KIMIA_REQUIRE(play.setEntityRotation(
      wall, Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 3.141592653589793 / 2.0)));
  KIMIA_REQUIRE(std::abs(play.entityEulerDegrees(wall).y - 90.0) < 1e-6);
  play.rebuildPhysicsForProfile();
  play.setPlayerPace(2.0);
  play.setAimYaw(0.0);
  play.setMoveInput(0.0, 1.0);  // +Z world travel
  const auto lane = [&](Vec3 start) {
    play.setPlayerPosition(start);
    f64 maxZ = -1e300;
    for (i32 f = 0; f < 400; ++f) {
      play.update(1.0 / 60.0);
      maxZ = std::max(maxZ, play.squadPosition(kPrimaryCharacter).z);
    }
    return maxZ;
  };
  // On the visual wall's lane (x=0, wall z 1..5): blocked at its south
  // face (centre stops at 1.0 - charHalf ~ 0.7), never through it.
  const f64 ghostLane = lane(Vec3{0.0, 0.8, 0.2});
  // Beside it (x=-1.5): no visual wall, no invisible one either.
  const f64 clearLane = lane(Vec3{-1.5, 0.8, 1.5});
  std::printf("NOTE rotatedcollider ghostLane maxZ=%.3f clearLane maxZ=%.3f\n", ghostLane,
              clearLane);
  KIMIA_REQUIRE(ghostLane > 0.5 && ghostLane < 1.0);
  KIMIA_REQUIRE(clearLane > 3.5);
}

KIMIA_TEST(world_ground_probe_fallthrough) {
  // Stage 49 probe fall-through regression: groundBelow re-casts below
  // filtered hits (steep surfaces, IkIgnore volumes) so a thin ignored
  // skin over real footing still reports support — capped 0.10 m below
  // the first filtered hit, so the thick phase-47 slab keeps reporting
  // no footing (and the existing foot_ik material-filter test is
  // unchanged). Fixture: anim46_test + a 0.02 m Block_IkIgnoreGlass
  // panel (top 0.08) floating over the ground plane at (-3,-3).
  std::string error;
  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/anim46_test.kimia", error));
  std::string text;
  KIMIA_REQUIRE(WorldIO::save(base.world(), text));
  text += "e \"Block_IkIgnoreGlass\" mesh cube pos -3.000000 0.070000 -3.000000 scale 2.000000 "
          "0.020000 2.000000 color 0.900000 0.500000 0.200000 rough 0.400000\n";
  const std::string worldPath = tmpPath("world_groundprobe49.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));
  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));

  const WorldEditor::GroundHit thin = play.groundBelow(Vec3{-3.0, 1.0, -3.0}, 2.0);
  std::printf("NOTE groundprobe thin hit=%d y=%.3f\n", thin.hit ? 1 : 0, thin.point.y);
  KIMIA_REQUIRE(thin.hit);
  KIMIA_REQUIRE(std::abs(thin.point.y) < 1e-6);  // the ground plane, through the glass
  KIMIA_REQUIRE(thin.normal.y > 0.99);

  const WorldEditor::GroundHit slab = play.groundBelow(Vec3{1.5, 1.0, -3.0}, 2.0);
  KIMIA_REQUIRE(!slab.hit);  // thick ignored slab: phase-47 semantics preserved

  const WorldEditor::GroundHit plain = play.groundBelow(Vec3{-3.0, 1.0, -5.5}, 2.0);
  KIMIA_REQUIRE(plain.hit && std::abs(plain.point.y) < 1e-6);
}

KIMIA_TEST(world_ground_probe_ikignore_cache_follows_mutators) {
  // Stage 54: groundBelow filters IkIgnore volumes from a list baked by
  // rebuildPhysics() instead of walking the whole scene per probe. The
  // bake must follow every blessed mutator exactly like the colliders do:
  // move the panel up 5 m and its OLD spot probes clean while its NEW
  // spot filters (hit, then no footing within the fall-through cap);
  // delete it and an ordinary block standing in its volume reports its
  // own top instead of being filtered by a ghost.
  std::string error;
  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/anim46_test.kimia", error));
  std::string text;
  KIMIA_REQUIRE(WorldIO::save(base.world(), text));
  text += "e \"Block_IkIgnoreGlass\" mesh cube pos -3.000000 0.070000 -3.000000 scale 2.000000 "
          "0.020000 2.000000 color 0.900000 0.500000 0.200000 rough 0.400000\n";
  const std::string worldPath = tmpPath("world_groundprobe54.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));
  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));

  const WorldEditor::GroundHit before = play.groundBelow(Vec3{-3.0, 1.0, -3.0}, 2.0);
  KIMIA_REQUIRE(before.hit && std::abs(before.point.y) < 1e-6);  // through the thin glass

  KIMIA_REQUIRE(play.setEntityTransform("Block_IkIgnoreGlass", Vec3{-3.0, 5.0, -3.0}, Vec3{2.0, 0.02, 2.0}));
  const WorldEditor::GroundHit oldSpot = play.groundBelow(Vec3{-3.0, 1.0, -3.0}, 2.0);
  KIMIA_REQUIRE(oldSpot.hit && std::abs(oldSpot.point.y) < 1e-6);  // the panel left
  const WorldEditor::GroundHit newSpot = play.groundBelow(Vec3{-3.0, 6.0, -3.0}, 8.0);
  KIMIA_REQUIRE(!newSpot.hit);  // filtered at the panel; real ground is beyond the cap

  KIMIA_REQUIRE(play.deleteEntity("Block_IkIgnoreGlass"));
  const std::string block = play.createObject("block", Vec3{-3.0, 4.5, -3.0});
  KIMIA_REQUIRE(!block.empty());
  const WorldEditor::GroundHit blockTop = play.groundBelow(Vec3{-3.0, 6.0, -3.0}, 8.0);
  KIMIA_REQUIRE(blockTop.hit);
  const EntityData* blockEntity = play.world().scene.get(play.world().scene.find(block));
  KIMIA_REQUIRE(blockEntity != nullptr);
  const f64 blockTopY = blockEntity->transform.position.y + blockEntity->transform.scale.y * 0.5;
  KIMIA_REQUIRE(std::abs(blockTop.point.y - blockTopY) < 1e-6);  // the block's own top, not a ghost filter
  KIMIA_REQUIRE(blockTop.normal.y > 0.99);
}

KIMIA_TEST(kchar_runtime_foot_ik_steps) {
  // Phase 46 foot IK proof, deterministic player drive: the local player
  // (footballer skin) runs -Z down three 0.10 m steps from a 0.30 m deck.
  // The physics body rides the step-up logic, so authored feet land
  // mid-transition: the lower foot floats, the upper penetrates the riser
  // top by up to ~0.10 m. With AnimQuality::Medium the runtime foot IK
  // (ground raycast + two-bone solve in posedCharacterMesh) must bound the
  // sole anchor's penetration below the surface under its own XZ; with Low
  // (IK+lock off) the authored penetration shows through. Penetration is
  // measured per frame as groundY(anchorXZ) - anchorY for anchors at or
  // below the surface — the same ground probe the IK itself casts.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 footBones[2] = {skel.findBone("LeftFoot"), skel.findBone("RightFoot")};
  KIMIA_REQUIRE(footBones[0] >= 0 && footBones[1] >= 0);
  i32 anchorVert[2] = {-1, -1};
  for (usize foot = 0; foot < 2U; ++foot) {
    f64 bestY = 1e300, bestZ = 0.0;
    for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
      const VertexSkin& skin = skinned->skinned.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) {
          best = skin.weights[k];
          dominant = static_cast<i32>(skin.bones[k]);
        }
      }
      if (dominant != footBones[foot]) continue;
      const Vec3& p = skinned->skinned.bindMesh.positions[v];
      if (p.y < bestY - 1e-9 || (std::abs(p.y - bestY) <= 1e-9 && std::abs(p.z) < std::abs(bestZ))) {
        bestY = p.y;
        bestZ = p.z;
        anchorVert[foot] = static_cast<i32>(v);
      }
    }
    KIMIA_REQUIRE(anchorVert[foot] >= 0);
  }

  // Fixture: street_iran with Player+Squad re-skinned to the footballer,
  // plus a three-step staircase and deck crossing the pitch at x=0.
  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  const auto footballerLine = [&](const char* name) {
    return std::string("e \"") + name +
           "\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
           root +
           "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
           " anim \"idle\" \"idle\" loop 1.000000 \"";
  };
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    const bool isSquad = line.rfind("e \"Squad\"", 0U) == 0U;
    const bool isPlayer = line.rfind("e \"Player\"", 0U) == 0U;
    if (isSquad || isPlayer) {
      text += footballerLine(isPlayer ? "Player" : "Squad") + root + "footballer/idle.kanim\"" +
              " anim \"walk\" \"walk\" loop 1.000000 \"" + root + "footballer/walk.kanim\"" +
              " anim \"run\" \"run\" loop 1.000000 \"" + root + "footballer/run.kanim\"" +
              " anim \"sprint\" \"sprint\" loop 1.000000 \"" + root + "footballer/sprint.kanim\"\n";
    } else {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  text += "e \"Block_IkStepA\" mesh cube pos 0.000000 0.050000 0.000000 scale 8.000000 0.100000 2.000000 color 0.600000 0.600000 0.620000 rough 0.900000\n";
  text += "e \"Block_IkStepB\" mesh cube pos 0.000000 0.100000 2.000000 scale 8.000000 0.200000 2.000000 color 0.600000 0.600000 0.620000 rough 0.900000\n";
  text += "e \"Block_IkDeck\" mesh cube pos 0.000000 0.150000 4.500000 scale 8.000000 0.300000 3.000000 color 0.600000 0.600000 0.620000 rough 0.900000\n";
  const std::string worldPath = tmpPath("kchar_footik.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  struct IkStats {
    f64 maxPen = 0.0;
    long long penSamples = 0;
    long long posedFrames = 0;
    f64 maxGroundY = 0.0;
    Vec3 lastBody{};
    f64 maxTilt = 0.0;      // phase 47 pelvis tilt excursion (rad)
    bool stepSeen = false;  // phase 47 step detection fired
    f64 maxStride = 0.0;    // phase 47 measured plant-to-plant stride (m)
    std::vector<f64> pens;
  };
  const auto runOnce = [&](WorldEditor::AnimQuality quality) {
    IkStats stats;
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld(worldPath, error));
    play.setAnimQuality(quality);
    KIMIA_REQUIRE(play.enterPlayMode());
    // Clear the sprint lane: park every AI body and the ball far away so
    // the driven player meets only the staircase.
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    // Descend the staircase from the deck: the physics step-up stalls on
    // risers (its ground probe accepts a tread under the footprint edge),
    // while descending crosses each tread edge mid-stride — the front foot
    // strikes the lower tread while the hip is still at upper level.
    play.setPlayerPosition(Vec3{0.0, 0.8, 5.5});
    play.setAimYaw(3.141592653589793);
    play.setPlayerPace(2.0);
    play.setMoveInput(0.0, -1.0);
    MeshData pose;
    for (i32 f = 0; f < 600; ++f) {
      play.update(1.0 / 60.0);
      if (f < 10) continue;  // settle onto the deck first
      if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(std::max(anchorVert[0], anchorVert[1])) + 1U)
        continue;
      ++stats.posedFrames;
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      stats.lastBody = body;
      {
        WorldEditor::AnimDebugState dbg;
        if (play.animDebugState(kPrimaryCharacter, dbg)) {
          stats.maxTilt =
              std::max({stats.maxTilt, std::abs(dbg.pelvisTiltRoll), std::abs(dbg.pelvisTiltPitch)});
          if (dbg.stepAge < 0.5) stats.stepSeen = true;
          stats.maxStride = std::max({stats.maxStride, dbg.strideLength[0], dbg.strideLength[1]});
        }
      }
      const f64 yaw = play.squadFacing(kPrimaryCharacter);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      for (usize foot = 0; foot < 2U; ++foot) {
        const Vec3 local = pose.positions[static_cast<usize>(anchorVert[foot])];
        const Vec3 world{body.x + local.x * c + local.z * s, body.y - 0.5 + local.y,
                         body.z - local.x * s + local.z * c};
        const WorldEditor::GroundHit ground =
            play.groundBelow(Vec3{world.x, world.y + 0.6, world.z}, 1.6);
        if (!ground.hit) continue;
        stats.maxGroundY = std::max(stats.maxGroundY, ground.point.y);
        const f64 pen = ground.point.y - world.y;
        if (pen > 0.0) {
          ++stats.penSamples;
          stats.maxPen = std::max(stats.maxPen, pen);
          stats.pens.push_back(pen);
        }
      }
    }
    play.setMoveInput(0.0, 0.0);
    return stats;
  };

  const auto penMean = [](IkStats& st) {
    f64 sum = 0.0;
    for (const f64 v : st.pens) sum += v;
    return st.pens.empty() ? 0.0 : sum / static_cast<f64>(st.pens.size());
  };
  const auto penP95 = [](IkStats& st) {
    if (st.pens.empty()) return 0.0;
    std::vector<f64> sorted = st.pens;
    std::sort(sorted.begin(), sorted.end());
    const usize idx = static_cast<usize>(0.95 * static_cast<f64>(sorted.size() - 1U));
    return sorted[idx];
  };
  IkStats medium = runOnce(WorldEditor::AnimQuality::Medium);
  IkStats low = runOnce(WorldEditor::AnimQuality::Low);
  std::printf("NOTE footik steps: medium maxPen=%.4f penSamples=%lld posed=%lld maxGroundY=%.3f | "
              "low maxPen=%.4f penSamples=%lld posed=%lld\n",
              medium.maxPen, medium.penSamples, medium.posedFrames, medium.maxGroundY,
              low.maxPen, low.penSamples, low.posedFrames);
  std::printf("NOTE footik lastBody medium=(%.2f,%.2f,%.2f) low(z)=%.2f\n",
              medium.lastBody.x, medium.lastBody.y, medium.lastBody.z, low.lastBody.z);
  std::printf("NOTE footik pen mean/p95 medium=%.4f/%.4f low=%.4f/%.4f\n", penMean(medium),
              penP95(medium), penMean(low), penP95(low));
  std::printf("NOTE footik47 medium maxTilt=%.4f stepSeen=%d maxStride=%.3f | low maxTilt=%.6f\n",
              medium.maxTilt, medium.stepSeen ? 1 : 0, medium.maxStride, low.maxTilt);
  KIMIA_REQUIRE(medium.posedFrames >= 300);
  KIMIA_REQUIRE(low.posedFrames >= 300);
  KIMIA_REQUIRE(medium.maxGroundY > 0.25);  // the player really crossed the deck (0.30 m)
  KIMIA_REQUIRE(low.penSamples >= 40);      // authored penetration exists without IK
  KIMIA_REQUIRE(low.maxPen > 0.05);
  // Sustained penetration is what IK+pelvis-drop owns: mean and p95 at
  // least halve. The single-frame max is a strike transient bounded by the
  // riser height (the weight ramps over ~2 frames at tread entry), so it
  // is asserted only to never exceed the uncorrected worst case.
  KIMIA_REQUIRE(penMean(medium) < penMean(low) * 0.5);
  KIMIA_REQUIRE(penP95(medium) < penP95(low) * 0.5);
  KIMIA_REQUIRE(medium.maxPen <= low.maxPen + 1e-9);
  // Phase 47 pelvis/step behaviour: crossing the treads must actually
  // tilt the pelvis (flat-ground runs stay at ~0) and fire step detection;
  // Low (no probes) must keep the pelvis level. Stride is measured.
  KIMIA_REQUIRE(medium.maxTilt > 0.015);
  KIMIA_REQUIRE(medium.stepSeen);
  KIMIA_REQUIRE(medium.maxStride > 0.25);
  KIMIA_REQUIRE(low.maxTilt < 1e-6);
}

KIMIA_TEST(kchar_runtime_foot_ik_slope_and_material_filter) {
  // Phase 47 integration proof for (a) sloped footing: a tilted ground
  // plane must reach the foot-IK inputs (supportValid, groundNormalWorld
  // == plane normal, positive penetration at the anchors) and (b)
  // material filtering: an IkIgnore slab is collidable but reports NO
  // footing, while ordinary ground does. The sole-alignment math itself
  // is proven at solver level (two_bone_ik_aligns_end_to_surface_normal);
  // here the plumbing is asserted. Walking protocols (idle invites the
  // street match's kickoff reset onto the primary character). Fixture:
  // anim46_test deck (top 0.30/0.20/0.10) + off-lane Block_IkIgnoreSlab
  // (top 0.30, x 3.5..6.5, z -1..1).
  std::string error;
  const Vec3 slopeNormal = Vec3{0.40, 1.0, 0.15}.normalized();

  struct Probe {
    bool anySupport = false;
    f64 bestUpDot = 0.0;    // max dot(groundNormal, +Y)
    f64 bestSlopeDot = 0.0; // max dot(groundNormal, slopeNormal)
    f64 maxPenetration = 0.0;
    i32 slabFrames = 0;     // frames with an anchor over the slab x-range
    i32 slabSupportLeaks = 0;  // anchors over the slab reporting support
  };
  const auto runProbe = [&](bool withSlope) {
    Probe probe;
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld("Worlds/anim46_test.kimia", error));
    KIMIA_REQUIRE(play.enterPlayMode());
    if (withSlope) KIMIA_REQUIRE(play.addGroundSlope(slopeNormal, 0.0) != 0U);
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    // Leg 1: descend the deck lane (-Z, the foot_ik protocol) — ordinary
    // footing, up normals. Leg 2 is sampled in the same run below via a
    // teleport to the slab lane and a +X walk (aim pi/2, input (0,-1)
    // mirrors the -Z protocol rotated -90 degrees).
    play.setPlayerPosition(Vec3{0.0, 0.8, 5.5});
    play.setAimYaw(3.141592653589793);
    play.setPlayerPace(2.0);
    play.setMoveInput(0.0, -1.0);
    const auto sample = [&]() {
      WorldEditor::AnimDebugState dbg;
      if (!play.animDebugState(kPrimaryCharacter, dbg)) return;
      for (usize foot = 0; foot < 2U; ++foot) {
        const Vec3& anchor = dbg.footAnchorWorld[foot];
        if (anchor.x > 0.6 && anchor.x < 2.4 && anchor.z > -3.9 && anchor.z < -2.1) {
          ++probe.slabFrames;
          if (dbg.supportValid[foot]) ++probe.slabSupportLeaks;
          continue;
        }
        if (!dbg.supportValid[foot]) continue;
        probe.anySupport = true;
        const Vec3& n = dbg.groundNormalWorld[foot];
        probe.bestUpDot = std::max(probe.bestUpDot, n.y);
        probe.bestSlopeDot = std::max(probe.bestSlopeDot, n.x * slopeNormal.x +
                                                             n.y * slopeNormal.y +
                                                             n.z * slopeNormal.z);
        probe.maxPenetration = std::max(probe.maxPenetration, dbg.penetration[foot]);
      }
    };
    for (i32 f = 0; f < 600; ++f) {
      play.update(1.0 / 60.0);
      if (f >= 30) sample();
    }
    // Leg 2: slab lane (x 0.5..2.5, z -4..-2). Teleport north of it and
    // walk -Z across it (the motor clamps x to the pitch, so the slab
    // lane runs along Z at x=1.5, clear of leg 1's x=0 lane).
    play.setPlayerPosition(Vec3{1.5, 0.8, -1.0});
    play.setAimYaw(3.141592653589793);
    play.setMoveInput(0.0, -1.0);
    for (i32 f = 0; f < 360; ++f) {
      play.update(1.0 / 60.0);
      if (f >= 10) sample();
    }
    return probe;
  };

  const Probe flat = runProbe(false);
  const Probe slope = runProbe(true);

  std::printf("NOTE slope47 flat support=%d upDot=%.3f slopeDot=%.3f slabFrames=%d leaks=%d genePen="
              "%.3f | slope support=%d slopeDot=%.3f pen=%.3f leaks=%d\n",
              flat.anySupport ? 1 : 0, flat.bestUpDot, flat.bestSlopeDot, flat.slabFrames,
              flat.slabSupportLeaks, flat.maxPenetration, slope.anySupport ? 1 : 0,
              slope.bestSlopeDot, slope.maxPenetration, slope.slabSupportLeaks);
  // Ordinary ground: footing found with up normals, no slope claimed.
  KIMIA_REQUIRE(flat.anySupport);
  KIMIA_REQUIRE(flat.bestUpDot > 0.99);
  KIMIA_REQUIRE(flat.bestSlopeDot < 0.98);
  // The slab lane was actually crossed (anchors over the slab sampled)
  // and the filter never leaked support there.
  KIMIA_REQUIRE(flat.slabFrames > 30);
  KIMIA_REQUIRE(flat.slabSupportLeaks == 0);
  // Tilted plane: the probe reports the plane normal and penetration.
  KIMIA_REQUIRE(slope.anySupport);
  KIMIA_REQUIRE(slope.bestSlopeDot > 0.98);
  KIMIA_REQUIRE(slope.maxPenetration > 0.03);
  KIMIA_REQUIRE(slope.slabSupportLeaks == 0);
}

KIMIA_TEST(kchar_runtime_locomotion_direction) {
  // Phase 47 locomotion completion proof: the gait state machine must
  // classify direction changes honestly — running -Z, an instant
  // 180-degree facing reversal (velocity travels against the still-
  // turning facing => Backward), and settled travel again. All drives
  // stay on the flat lane south of the steps (ascending a riser pins the
  // character controller — a pre-existing physics limit outside this
  // phase's no-Physics boundary) and the ball is held in play (a dead
  // ball parked out of bounds makes the street match kickoff-reset every
  // character mid-drive). Multi-character: squad members must pose in
  // the same frame (probes/IK are per-foot per-character state).
  std::string error;
  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld("Worlds/anim46_test.kimia", error));
  KIMIA_REQUIRE(play.enterPlayMode());
  // A motor with a slow turn rate (3 rad/s vs the 12 default): the body
  // velocity reverses at 24 m/s^2 while the facing lags ~1 s behind, so
  // travel genuinely runs against facing for a measurable window. The
  // stock fixture Player has no motor (facing snaps to velocity), which
  // makes Backward unreachable — this is the honest fixture for it.
  {
    CharacterMotorComponent motor;
    motor.maxSpeed = 4.0;
    motor.acceleration = 24.0;
    motor.airControl = 0.25;
    motor.jumpSpeed = 0.0;
    motor.turnRate = 3.0;
    KIMIA_REQUIRE(play.setEntityMotor("Player", motor));
  }
  for (const u32 id : play.squadIds()) {
    if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
  }
  play.setPlayerPace(2.0);

  const auto drive = [&](f64 aimYaw, f64 inY, i32 frames, bool& sawMove, bool& sawBackward,
                         bool& sawTurn) {
    play.setAimYaw(aimYaw);
    play.setMoveInput(0.0, inY);
    for (i32 f = 0; f < frames; ++f) {
      play.setBallPosition(Vec3{0.5, 0.6, -3.0});  // held in play: no kickoff reset
      play.update(1.0 / 60.0);
      const WorldEditor::Gait g = play.gaitState(kPrimaryCharacter);
      if (g == WorldEditor::Gait::Walk || g == WorldEditor::Gait::Run ||
          g == WorldEditor::Gait::Sprint)
        sawMove = true;
      if (g == WorldEditor::Gait::Backward) sawBackward = true;
      if (g == WorldEditor::Gait::Turn) sawTurn = true;
    }
  };

  bool moveA = false, backA = false, turnA = false;
  bool moveB = false, backB = false, turnB = false;
  bool moveC = false, backC = false, turnC = false;

  // Phase A: launch and run -Z (aim pi, input (0,-1) mirrors foot_ik).
  play.setPlayerPosition(Vec3{0.0, 0.8, -3.0});
  drive(3.141592653589793, -1.0, 60, moveA, backA, turnA);
  // Phase B: reverse the stick 180 degrees. The motor flips the
  // velocity at 24 m/s^2; the facing turns at 3 rad/s, so travel runs
  // against facing for a measurable window => Backward.
  drive(3.141592653589793, 1.0, 90, moveB, backB, turnB);
  // Phase C: fresh flat run in the settled direction.
  play.setPlayerPosition(Vec3{0.0, 0.8, -3.0});
  drive(3.141592653589793, -1.0, 60, moveC, backC, turnC);

  const Vec3 endA = play.squadPosition(kPrimaryCharacter);
  std::printf("NOTE direction47 A move=%d | B move=%d back=%d turn=%d | C move=%d end z=%.2f\n",
              moveA ? 1 : 0, moveB ? 1 : 0, backB ? 1 : 0, turnB ? 1 : 0, moveC ? 1 : 0, endA.z);
  KIMIA_REQUIRE(moveA);
  KIMIA_REQUIRE(backB);
  KIMIA_REQUIRE(moveC);

  // Multi-character: primary + two squad members pose simultaneously.
  MeshData pose;
  KIMIA_REQUIRE(play.posedCharacterMesh(kPrimaryCharacter, pose));
  i32 posedOthers = 0;
  for (const u32 id : play.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    MeshData other;
    if (play.posedCharacterMesh(id, other)) ++posedOthers;
  }
  std::printf("NOTE direction47 multi posedOthers=%d of %zu squad\n", posedOthers,
              play.squadIds().size());
  KIMIA_REQUIRE(posedOthers >= 2);
}

KIMIA_TEST(kchar_runtime_motion_warp) {
  // Phase 46 motion-warp proof, deterministic A/B: identical drive
  // protocols (same fixture, same inputs, seeded sim), one run warped to a
  // point 1.2 m ahead of the body at trigger time. The posed mesh (hip
  // vertex, world XZ) must differ from the control by the warp offset:
  // ~the remaining delta at window end (0.30 s), back to ~0 after the
  // 0.30 s fade. The physics body is never moved by the warp.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 hipsBone = skel.findBone("Hips");
  KIMIA_REQUIRE(hipsBone >= 0);
  i32 hipVert = -1;
  f64 hipBest = 1e300;
  for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
    const VertexSkin& skin = skinned->skinned.skins[v];
    f64 best = 0.0;
    i32 dominant = -1;
    for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
      if (skin.weights[k] > best) {
        best = skin.weights[k];
        dominant = static_cast<i32>(skin.bones[k]);
      }
    }
    if (dominant != hipsBone) continue;
    const Vec3& p = skinned->skinned.bindMesh.positions[v];
    const f64 d = (p - Vec3{0.0, 0.98, 0.0}).length();
    if (d < hipBest) {
      hipBest = d;
      hipVert = static_cast<i32>(v);
    }
  }
  KIMIA_REQUIRE(hipVert >= 0);

  // Fixture: street_iran, Player re-skinned to the footballer (all gaits).
  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Player\"", 0U) == 0U) {
      text += "e \"Player\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
              root +
              "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
              " anim \"idle\" \"idle\" loop 1.000000 \"" +
              root + "footballer/idle.kanim\"" + " anim \"walk\" \"walk\" loop 1.000000 \"" + root +
              "footballer/walk.kanim\"" + " anim \"run\" \"run\" loop 1.000000 \"" + root +
              "footballer/run.kanim\"" + " anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
              "footballer/sprint.kanim\"\n";
    } else {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_warp.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  constexpr i32 kTriggerFrame = 180;
  const auto runWarp = [&](bool doWarp) {
    std::map<i32, Vec3> hipWorldByFrame;
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld(worldPath, error));
    KIMIA_REQUIRE(play.enterPlayMode());
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    play.setPlayerPosition(Vec3{0.0, 0.6, -4.0});
    play.setAimYaw(0.0);
    play.setPlayerPace(2.0);
    play.setMoveInput(0.0, 1.0);
    MeshData pose;
    for (i32 f = 0; f <= kTriggerFrame + 60; ++f) {
      if (doWarp && f == kTriggerFrame) {
        const Vec3 body = play.squadPosition(kPrimaryCharacter);
        const f64 yaw = play.squadFacing(kPrimaryCharacter);
        const Vec3 ahead{std::sin(yaw), 0.0, std::cos(yaw)};
        KIMIA_REQUIRE(play.warpCharacter(kPrimaryCharacter, body + ahead * 1.2, 0.30, 0.30));
      }
      play.update(1.0 / 60.0);
      if (f < kTriggerFrame - 2) continue;
      if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(hipVert) + 1U) continue;
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      const f64 yaw = play.squadFacing(kPrimaryCharacter);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      const Vec3 local = pose.positions[static_cast<usize>(hipVert)];
      hipWorldByFrame[f] = Vec3{body.x + local.x * c + local.z * s, 0.0,
                                body.z - local.x * s + local.z * c};
    }
    return hipWorldByFrame;
  };

  const std::map<i32, Vec3> warped = runWarp(true);
  const std::map<i32, Vec3> control = runWarp(false);
  const auto offsetAt = [&](i32 frame) {
    const auto w = warped.find(frame);
    const auto c = control.find(frame);
    if (w == warped.end() || c == control.end()) return Vec3{1e9, 0.0, 0.0};
    return w->second - c->second;
  };
  // Player runs +Z (yaw ~0): the warp offset is overwhelmingly +Z.
  const Vec3 atWindowEnd = offsetAt(kTriggerFrame + 18);  // 0.30 s == window
  const Vec3 afterFade = offsetAt(kTriggerFrame + 50);    // 0.83 s > window+fade
  std::printf("NOTE motionwarp offset@window=%.3f/%.3f afterFade=%.3f/%.3f (z/x)\n",
              atWindowEnd.z, atWindowEnd.x, afterFade.z, afterFade.x);
  KIMIA_REQUIRE(warped.size() >= 50U);
  KIMIA_REQUIRE(atWindowEnd.z > 0.30 && atWindowEnd.z < 1.10);
  KIMIA_REQUIRE(std::abs(atWindowEnd.x) < 0.25);
  KIMIA_REQUIRE(std::sqrt(afterFade.x * afterFade.x + afterFade.z * afterFade.z) < 0.10);
}

KIMIA_TEST(kchar_runtime_motion_warp_moving) {
  // Phase 47 motion-warp completion proof: a moving target (constant
  // velocity prediction) must produce a larger window-end offset than the
  // static snapshot (the target runs away from the body), and the yaw
  // component must steer the root by the requested delta (clamped to
  // +-0.6 rad) through AnimDebugState.warpYawOffset. Same deterministic
  // A/B protocol as the phase-46 warp test: identical drives, one warped
  // to a point 1.2 m ahead moving away at 3 m/s with a +0.5 rad yaw ask.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 hipsBone = skel.findBone("Hips");
  KIMIA_REQUIRE(hipsBone >= 0);
  i32 hipVert = -1;
  f64 hipBest = 1e300;
  for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
    const VertexSkin& skin = skinned->skinned.skins[v];
    f64 best = 0.0;
    i32 dominant = -1;
    for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
      if (skin.weights[k] > best) {
        best = skin.weights[k];
        dominant = static_cast<i32>(skin.bones[k]);
      }
    }
    if (dominant != hipsBone) continue;
    const Vec3& p = skinned->skinned.bindMesh.positions[v];
    const f64 d = (p - Vec3{0.0, 0.98, 0.0}).length();
    if (d < hipBest) {
      hipBest = d;
      hipVert = static_cast<i32>(v);
    }
  }
  KIMIA_REQUIRE(hipVert >= 0);

  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Player\"", 0U) == 0U) {
      text += "e \"Player\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
              root +
              "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
              " anim \"idle\" \"idle\" loop 1.000000 \"" +
              root + "footballer/idle.kanim\" anim \"walk\" \"walk\" loop 1.000000 \"" + root +
              "footballer/walk.kanim\" anim \"run\" \"run\" loop 1.000000 \"" + root +
              "footballer/run.kanim\" anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
              "footballer/sprint.kanim\"\n";
    } else {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_warp47.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  constexpr i32 kTriggerFrame = 180;
  const auto runWarp = [&](bool doWarp) {
    std::map<i32, Vec3> hipWorldByFrame;
    f64 yawAtWindow = 0.0;
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld(worldPath, error));
    KIMIA_REQUIRE(play.enterPlayMode());
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    play.setPlayerPosition(Vec3{0.0, 0.6, -4.0});
    play.setAimYaw(0.0);
    play.setPlayerPace(2.0);
    play.setMoveInput(0.0, 1.0);
    MeshData pose;
    for (i32 f = 0; f <= kTriggerFrame + 60; ++f) {
      if (doWarp && f == kTriggerFrame) {
        const Vec3 body = play.squadPosition(kPrimaryCharacter);
        const f64 yaw = play.squadFacing(kPrimaryCharacter);
        const Vec3 ahead{std::sin(yaw), 0.0, std::cos(yaw)};
        KIMIA_REQUIRE(play.warpCharacterEx(kPrimaryCharacter, body + ahead * 1.2, ahead * 3.0,
                                           yaw + 0.5, true, 0.30, 0.30));
      }
      play.update(1.0 / 60.0);
      if (f == kTriggerFrame + 18) {
        WorldEditor::AnimDebugState dbg;
        KIMIA_REQUIRE(play.animDebugState(kPrimaryCharacter, dbg));
        yawAtWindow = dbg.warpYawOffset;
      }
      if (f < kTriggerFrame - 2) continue;
      if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(hipVert) + 1U) continue;
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      const f64 yaw = play.squadFacing(kPrimaryCharacter);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      const Vec3 local = pose.positions[static_cast<usize>(hipVert)];
      hipWorldByFrame[f] = Vec3{body.x + local.x * c + local.z * s, 0.0,
                                body.z - local.x * s + local.z * c};
    }
    return std::pair<std::map<i32, Vec3>, f64>(hipWorldByFrame, yawAtWindow);
  };

  const auto moving = runWarp(true);
  const auto control = runWarp(false);
  const auto offsetAt = [&](i32 frame) {
    const auto w = moving.first.find(frame);
    const auto c = control.first.find(frame);
    if (w == moving.first.end() || c == control.first.end()) return Vec3{1e9, 0.0, 0.0};
    return w->second - c->second;
  };
  const Vec3 atWindowEnd = offsetAt(kTriggerFrame + 18);
  const Vec3 afterFade = offsetAt(kTriggerFrame + 50);
  std::printf("NOTE motionwarp47 offset@window=%.3f/%.3f yaw=%.3f afterFade=%.3f/%.3f (z/x)\n",
              atWindowEnd.z, atWindowEnd.x, moving.second, afterFade.z, afterFade.x);
  KIMIA_REQUIRE(moving.first.size() >= 50U);
  // Static phase-46 baseline was 0.562; a target receding at 3 m/s adds
  // ~0.9 m of predicted delta (clamped at 1.5 m), so the offset must be
  // clearly larger — prediction is doing real work, not a snapshot chase.
  KIMIA_REQUIRE(atWindowEnd.z > 0.95 && atWindowEnd.z < 1.60);
  KIMIA_REQUIRE(moving.second > 0.35 && moving.second < 0.65);
  KIMIA_REQUIRE(std::sqrt(afterFade.x * afterFade.x + afterFade.z * afterFade.z) < 0.10);
}

KIMIA_TEST(kchar_runtime_stride_warp) {
  // Phase 46 stride-warp proof: gaitClipSpeed clamps the playback rate to
  // [0.35, 1.60], so at body speeds far above the sprint clip's root speed
  // (6.576 m/s) the residual mismatch must be carried by stride amplitude
  // (leg-chain rotations scaled about rest), not cadence. Protocol: the
  // player runs back and forth across the pitch (input flips at |z|>5)
  // once at pace 4 (achieved/clip well inside the clamp: residual 1.0) and
  // once at pace 12 (residual saturates). Stride amplitude = peak-to-peak
  // model-space Z travel of each sole anchor over steady Sprint frames.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());
  const Skeleton& skel = skinned->skinned.skeleton;
  const i32 footBones[2] = {skel.findBone("LeftFoot"), skel.findBone("RightFoot")};
  KIMIA_REQUIRE(footBones[0] >= 0 && footBones[1] >= 0);
  i32 anchorVert[2] = {-1, -1};
  for (usize foot = 0; foot < 2U; ++foot) {
    f64 bestY = 1e300, bestZ = 0.0;
    for (usize v = 0; v < skinned->skinned.skins.size(); ++v) {
      const VertexSkin& skin = skinned->skinned.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) {
          best = skin.weights[k];
          dominant = static_cast<i32>(skin.bones[k]);
        }
      }
      if (dominant != footBones[foot]) continue;
      const Vec3& p = skinned->skinned.bindMesh.positions[v];
      if (p.y < bestY - 1e-9 || (std::abs(p.y - bestY) <= 1e-9 && std::abs(p.z) < std::abs(bestZ))) {
        bestY = p.y;
        bestZ = p.z;
        anchorVert[foot] = static_cast<i32>(v);
      }
    }
    KIMIA_REQUIRE(anchorVert[foot] >= 0);
  }

  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Player\"", 0U) == 0U) {
      text += "e \"Player\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
              root +
              "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
              " anim \"idle\" \"idle\" loop 1.000000 \"" +
              root + "footballer/idle.kanim\"" + " anim \"walk\" \"walk\" loop 1.000000 \"" + root +
              "footballer/walk.kanim\"" + " anim \"run\" \"run\" loop 1.000000 \"" + root +
              "footballer/run.kanim\"" + " anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
              "footballer/sprint.kanim\"\n";
    } else {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_stride.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  struct StrideStats {
    f64 amp[2] = {0.0, 0.0};
    f64 meanSpeed = 0.0;
    long long frames = 0;
  };
  const auto runPace = [&](f64 pace) {
    StrideStats stats;
    f64 zMin[2] = {1e300, 1e300};
    f64 zMax[2] = {-1e300, -1e300};
    WorldEditor play;
    KIMIA_REQUIRE(play.loadWorld(worldPath, error));
    KIMIA_REQUIRE(play.enterPlayMode());
    for (const u32 id : play.squadIds()) {
      if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
    }
    play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
    play.setPlayerPosition(Vec3{0.0, 0.6, -4.0});
    play.setAimYaw(0.0);
    play.setPlayerPace(pace);
    play.setMoveInput(0.0, 1.0);
    MeshData pose;
    for (i32 f = 0; f < 900; ++f) {
      play.update(1.0 / 60.0);
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      if (body.z > 5.0) play.setMoveInput(0.0, -1.0);
      if (body.z < -5.0) play.setMoveInput(0.0, 1.0);
      if (f < 120) continue;  // let gait + strideScale settle
      if (play.gaitState(kPrimaryCharacter) != WorldEditor::Gait::Sprint) continue;
      if (std::abs(body.z) > 4.0) continue;  // exclude turnarounds
      if (!play.posedCharacterMesh(kPrimaryCharacter, pose)) continue;
      if (pose.positions.size() < static_cast<usize>(std::max(anchorVert[0], anchorVert[1])) + 1U)
        continue;
      ++stats.frames;
      stats.meanSpeed += play.squadSpeed(kPrimaryCharacter);
      for (usize foot = 0; foot < 2U; ++foot) {
        const f64 z = pose.positions[static_cast<usize>(anchorVert[foot])].z;
        zMin[foot] = std::min(zMin[foot], z);
        zMax[foot] = std::max(zMax[foot], z);
      }
    }
    for (usize foot = 0; foot < 2U; ++foot) {
      stats.amp[foot] = zMax[foot] > zMin[foot] ? zMax[foot] - zMin[foot] : 0.0;
    }
    if (stats.frames > 0) stats.meanSpeed /= static_cast<f64>(stats.frames);
    return stats;
  };

  const StrideStats slow = runPace(4.0);
  const StrideStats fast = runPace(12.0);
  const f64 ampSlow = 0.5 * (slow.amp[0] + slow.amp[1]);
  const f64 ampFast = 0.5 * (fast.amp[0] + fast.amp[1]);
  std::printf("NOTE stridewarp pace4: speed=%.2f amp=%.3f frames=%lld | pace12: speed=%.2f amp=%.3f frames=%lld\n",
              slow.meanSpeed, ampSlow, slow.frames, fast.meanSpeed, ampFast, fast.frames);
  KIMIA_REQUIRE(slow.frames >= 100);
  KIMIA_REQUIRE(fast.frames >= 100);
  KIMIA_REQUIRE(fast.meanSpeed > slow.meanSpeed * 1.5);
  KIMIA_REQUIRE(ampFast > ampSlow * 1.03);
}

KIMIA_TEST(kchar_runtime_motion_matching_suggest_apply) {
  // Phase 46 motion-matching wiring proof: at sprint pace the suggestion
  // for "keep running forward at 6.5 m/s" must come from the sprint clip
  // (its root speed 6.576 m/s and trajectory dominate the cost), the
  // evaluation budget must cap the scan exactly, and applying the
  // suggestion must seek the animator inside the same clip without
  // breaking the gait binding (foot lock stays consistent by phase).
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  WorldEditor base;
  KIMIA_REQUIRE(base.loadWorld("Worlds/street_iran.kimia", error));
  std::string saved;
  KIMIA_REQUIRE(WorldIO::save(base.world(), saved));
  std::string text;
  usize cursor = 0U;
  while (cursor <= saved.size()) {
    const usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Player\"", 0U) == 0U) {
      text += "e \"Player\" mesh cube pos 0.000000 0.500000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
              root +
              "footballer.kchar\" color 0.250000 0.450000 0.950000 rough 0.600000"
              " anim \"idle\" \"idle\" loop 1.000000 \"" +
              root + "footballer/idle.kanim\"" + " anim \"walk\" \"walk\" loop 1.000000 \"" + root +
              "footballer/walk.kanim\"" + " anim \"run\" \"run\" loop 1.000000 \"" + root +
              "footballer/run.kanim\"" + " anim \"sprint\" \"sprint\" loop 1.000000 \"" + root +
              "footballer/sprint.kanim\"\n";
    } else {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  const std::string worldPath = tmpPath("kchar_mm.kimia");
  KIMIA_REQUIRE(writeText43(worldPath, text));

  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld(worldPath, error));
  KIMIA_REQUIRE(play.enterPlayMode());
  for (const u32 id : play.squadIds()) {
    if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
  }
  play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
  play.setPlayerPosition(Vec3{0.0, 0.6, -4.0});
  play.setAimYaw(0.0);
  play.setPlayerPace(6.5);
  play.setMoveInput(0.0, 1.0);
  MeshData pose;
  WorldEditor::MotionMatchSuggestion suggestion;
  bool captured = false;
  for (i32 f = 0; f < 600 && !captured; ++f) {
    play.update(1.0 / 60.0);
    if (f >= 60) {
      const Vec3 body = play.squadPosition(kPrimaryCharacter);
      if (body.z > 5.0) play.setMoveInput(0.0, -1.0);
      if (body.z < -5.0) play.setMoveInput(0.0, 1.0);
      KIMIA_REQUIRE(play.posedCharacterMesh(kPrimaryCharacter, pose));
      if (f >= 200 && std::abs(body.z) < 4.0 &&
          play.gaitState(kPrimaryCharacter) == WorldEditor::Gait::Sprint) {
        suggestion = play.motionMatchSuggest(kPrimaryCharacter, Vec3{0.0, 0.0, 6.5});
        captured = suggestion.found;
      }
    }
  }
  KIMIA_REQUIRE(captured);
  std::printf("NOTE motionmatching world: clip=%s time=%.3f cost=%.4f evaluated=%zu\n",
              suggestion.clip.c_str(), suggestion.time, suggestion.cost, suggestion.evaluated);
  KIMIA_REQUIRE(suggestion.found);
  KIMIA_REQUIRE(suggestion.clip == "sprint");
  KIMIA_REQUIRE(suggestion.time >= 0.0 && suggestion.time <= 0.5);
  KIMIA_REQUIRE(suggestion.evaluated > 0U);

  const WorldEditor::MotionMatchSuggestion budgeted =
      play.motionMatchSuggest(kPrimaryCharacter, Vec3{0.0, 0.0, 6.5}, 1.0 / 60.0, 10U, 0.0);
  KIMIA_REQUIRE(budgeted.found);
  KIMIA_REQUIRE(budgeted.evaluated == 10U);

  KIMIA_REQUIRE(play.applyMotionMatch(kPrimaryCharacter, suggestion));
  for (i32 f = 0; f < 3; ++f) play.update(1.0 / 60.0);
  KIMIA_REQUIRE(play.characterClip(kPrimaryCharacter) == "sprint");

  WorldEditor::MotionMatchSuggestion bogus;
  bogus.found = true;
  bogus.clip = "no-such-clip";
  KIMIA_REQUIRE(!play.applyMotionMatch(kPrimaryCharacter, bogus));
}

KIMIA_TEST(kchar_runtime_anim_debug_state) {
  // Phase 46 debug-state surface, on the shipped anim46 test world: while
  // sprinting, animDebugState must report the live gait/clip, both sole
  // anchors, a near-unity stride scale (rate in-clamp at clip speed), and
  // the warp once armed. The debug-draw toggle round-trips.
  std::string error;
  WorldEditor play;
  KIMIA_REQUIRE(play.loadWorld("Worlds/anim46_test.kimia", error));
  KIMIA_REQUIRE(play.enterPlayMode());
  for (const u32 id : play.squadIds()) {
    if (id != kPrimaryCharacter) play.setSquadPosition(id, Vec3{-14.0, 0.6, -14.0});
  }
  play.setBallPosition(Vec3{-14.0, 0.6, -14.0});
  play.setPlayerPosition(Vec3{0.0, 0.6, -4.0});
  play.setAimYaw(0.0);
  play.setPlayerPace(6.5);
  play.setMoveInput(0.0, 1.0);
  KIMIA_REQUIRE(!play.animDebugDraw());
  play.setAnimDebugDraw(true);
  KIMIA_REQUIRE(play.animDebugDraw());

  WorldEditor::AnimDebugState dbg;
  bool captured = false;
  MeshData pose;
  for (i32 f = 0; f < 600 && !captured; ++f) {
    play.update(1.0 / 60.0);
    KIMIA_REQUIRE(play.posedCharacterMesh(kPrimaryCharacter, pose));
    const Vec3 body = play.squadPosition(kPrimaryCharacter);
    if (body.z > 5.0) play.setMoveInput(0.0, -1.0);
    if (body.z < -5.0) play.setMoveInput(0.0, 1.0);
    if (f >= 200 && std::abs(body.z) < 4.0 &&
        play.gaitState(kPrimaryCharacter) == WorldEditor::Gait::Sprint) {
      captured = play.animDebugState(kPrimaryCharacter, dbg);
    }
  }
  KIMIA_REQUIRE(captured);
  KIMIA_REQUIRE(dbg.valid);
  KIMIA_REQUIRE(dbg.gait == WorldEditor::Gait::Sprint);
  KIMIA_REQUIRE(dbg.clip == "sprint");
  KIMIA_REQUIRE(dbg.footAnchorValid[0] && dbg.footAnchorValid[1]);
  KIMIA_REQUIRE(dbg.strideScale > 0.95 && dbg.strideScale < 1.05);
  KIMIA_REQUIRE(!dbg.warpActive);

  const Vec3 body = play.squadPosition(kPrimaryCharacter);
  KIMIA_REQUIRE(play.warpCharacter(kPrimaryCharacter, body + Vec3{0.0, 0.0, 1.0}, 0.30, 0.30));
  play.update(1.0 / 60.0);
  KIMIA_REQUIRE(play.animDebugState(kPrimaryCharacter, dbg));
  KIMIA_REQUIRE(dbg.warpActive);
  KIMIA_REQUIRE(std::abs(dbg.warpTargetWorld.z - (body.z + 1.0)) < 1e-9);
}

}  // namespace
}  // namespace kimia
