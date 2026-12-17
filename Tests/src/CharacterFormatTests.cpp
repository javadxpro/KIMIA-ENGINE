#include <kimia_test.h>

#include <kimia/AssetPipeline.h>
#include <kimia/CharacterFormats.h>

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

}  // namespace
}  // namespace kimia
