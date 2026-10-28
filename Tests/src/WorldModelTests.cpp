// World suite: imported models. Animation clips from the model's own FBX,
// triggered and looping clips, bare rigs, material tints, bone queries and
// retargeting a separate animation file onto an entity rig.
#include <world_test_helpers.h>
#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;

using kimia::Vec3;
using kimia::WorldEditor;
using kimia::i32;

}  // namespace

KIMIA_TEST(world_animation_clips_come_from_the_models_own_fbx) {
  // The Inspector's clip list: whatever the file holds, nothing else.
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  KIMIA_REQUIRE(editor.hasSkeleton(name));
  const std::vector<std::string> clips = editor.animationClips(name);
  KIMIA_REQUIRE(clips.size() == 1U);
  KIMIA_REQUIRE(clips[0] == "Bend");
  // No skeleton anywhere else: plain props, other files, wrong names.
  editor.createObject("cube", Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(!editor.hasSkeleton("Cube"));
  KIMIA_REQUIRE(editor.animationClips("Cube").empty());
  KIMIA_REQUIRE(!editor.hasSkeleton("nope"));
  KIMIA_REQUIRE(editor.animationClips("nope").empty());
  const std::string spider = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!spider.empty());
  KIMIA_REQUIRE(!editor.hasSkeleton(spider));
  KIMIA_REQUIRE(editor.animationClips(spider).empty());
}

KIMIA_TEST(world_triggered_clip_poses_from_the_fbx_skeleton) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  kimia::AnimationComponent clip;
  clip.clip = "Bend";
  clip.trigger = "k";
  clip.loop = false;
  KIMIA_REQUIRE(editor.addEntityAnimation(name, clip));

  kimia::MeshData posed;
  KIMIA_REQUIRE(!editor.posedMesh(name, posed));  // nothing playing, nothing posed
  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  KIMIA_REQUIRE(editor.posedMesh(name, posed));
  // Same topology as the bind mesh from the file itself.
  const auto skinned = kimia::assets::loadFBXSkinned("Tests/assets/skinned_bar.fbx", error);
  KIMIA_REQUIRE(skinned.has_value());
  KIMIA_REQUIRE(posed.positions.size() == skinned->skinned.bindMesh.positions.size());
  KIMIA_REQUIRE(posed.indices.size() == skinned->skinned.bindMesh.indices.size());
  const std::vector<Vec3> rest = posed.positions;

  // Half a second in, the bar has visibly bent (Bend runs a full second).
  KIMIA_REQUIRE(editor.enterPlayMode());
  for (i32 f = 0; f < 30; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.posedMesh(name, posed));
  kimia::usize moved = 0U;
  for (kimia::usize i = 0; i < posed.positions.size(); ++i) {
    const Vec3 d{posed.positions[i].x - rest[i].x, posed.positions[i].y - rest[i].y,
                 posed.positions[i].z - rest[i].z};
    if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > 1e-3) ++moved;
  }
  KIMIA_REQUIRE(moved > 0U);
  // Still playing at 0.9s: the length came from the file (1s), not the
  // old 0.8s guess — then it retires on its own past the end.
  for (i32 f = 0; f < 24; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playingAnimations().empty());
  KIMIA_REQUIRE(editor.posedMesh(name, posed));
  for (i32 f = 0; f < 24; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playingAnimations().empty());
  KIMIA_REQUIRE(!editor.posedMesh(name, posed));
}

KIMIA_TEST(world_looping_clip_wraps_until_stopped) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  kimia::AnimationComponent clip;
  clip.clip = "Bend";
  clip.trigger = "k";
  clip.loop = true;
  KIMIA_REQUIRE(editor.addEntityAnimation(name, clip));
  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  KIMIA_REQUIRE(editor.enterPlayMode());
  for (i32 f = 0; f < 150; ++f) editor.update(1.0 / 60.0);  // 2.5s: two full wraps
  KIMIA_REQUIRE(!editor.playingAnimations().empty());
  kimia::MeshData posed;
  KIMIA_REQUIRE(editor.posedMesh(name, posed));
  KIMIA_REQUIRE(editor.stopEntityClips(name));
  KIMIA_REQUIRE(editor.playingAnimations().empty());
  KIMIA_REQUIRE(!editor.posedMesh(name, posed));
  KIMIA_REQUIRE(!editor.stopEntityClips(name));  // nothing left to stop
  KIMIA_REQUIRE(!editor.stopEntityClips("nope"));
}

KIMIA_TEST(world_play_clip_poses_every_entity_using_that_file) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string first = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  const std::string second = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!first.empty() && !second.empty() && first != second);
  // A bare file name matches too: buttons are wired to "hero.fbx", not
  // to full paths.
  editor.playClip("skinned_bar.fbx", "Bend");
  const std::vector<std::string> playing = editor.playingAnimations();
  KIMIA_REQUIRE(playing.size() == 2U);
  kimia::MeshData posed;
  KIMIA_REQUIRE(editor.posedMesh(first, posed));
  KIMIA_REQUIRE(editor.posedMesh(second, posed));
  // A clip the file does not hold: recorded, but there is nothing to pose.
  KIMIA_REQUIRE(editor.stopEntityClips(first));
  editor.playClip("Tests/assets/skinned_bar.fbx", "Nope");
  KIMIA_REQUIRE(!editor.posedMesh(first, posed));
  // A file nobody imported: remembered under its name, as before.
  editor.playClip("Tests/assets/other.fbx", "Idle");
  bool remembered = false;
  for (const std::string& each : editor.playingAnimations()) {
    if (each == "Tests/assets/other.fbx:Idle") remembered = true;
  }
  KIMIA_REQUIRE(remembered);
}

KIMIA_TEST(world_bare_rig_imports_as_a_playable_stick_figure) {
  // An animation-only FBX (no mesh, just a skeleton and a clip) still
  // imports — its live stick figure is the model.
  std::string probe;
  if (!kimia::assets::loadFBXSkinned("assets/animations/reactions/Victory.fbx", probe).has_value()) {
    std::printf("SKIP: assets/animations not next to the test runner\n");
    return;
  }
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("assets/animations/reactions/Victory.fbx", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  KIMIA_REQUIRE(editor.hasSkeleton(name));
  const std::vector<std::string> clips = editor.animationClips(name);
  KIMIA_REQUIRE(clips.size() == 1U);
  KIMIA_REQUIRE(clips[0] == "Victory");
  // The rest stick shows without anything playing ...
  kimia::MeshData stick;
  KIMIA_REQUIRE(editor.posedStickMesh(name, stick));
  KIMIA_REQUIRE(stick.isValid());
  const std::vector<Vec3> rest = stick.positions;
  // ... while a posed mesh stays impossible: there is no mesh to pose.
  kimia::MeshData posed;
  KIMIA_REQUIRE(!editor.posedMesh(name, posed));
  KIMIA_REQUIRE(!editor.posedStickMesh("nope", stick));

  kimia::AnimationComponent clip;
  clip.clip = "Victory";
  clip.trigger = "k";
  clip.loop = false;
  KIMIA_REQUIRE(editor.addEntityAnimation(name, clip));
  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  KIMIA_REQUIRE(editor.enterPlayMode());
  for (i32 f = 0; f < 30; ++f) editor.update(1.0 / 60.0);  // half a second in
  KIMIA_REQUIRE(editor.posedStickMesh(name, stick));
  kimia::usize moved = 0U;
  KIMIA_REQUIRE(stick.positions.size() == rest.size());
  for (kimia::usize i = 0; i < stick.positions.size(); ++i) {
    const Vec3 d{stick.positions[i].x - rest[i].x, stick.positions[i].y - rest[i].y,
                 stick.positions[i].z - rest[i].z};
    if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > 1e-3) ++moved;
  }
  KIMIA_REQUIRE(moved > 0U);
}

KIMIA_TEST(world_model_tints_pair_each_material_with_its_color) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  const kimia::assets::MeshAsset* asset = editor.assetFor("Tests/assets/spider.obj");
  KIMIA_REQUIRE(asset != nullptr);
  KIMIA_REQUIRE(!asset->subMeshes.empty());
  const std::vector<Vec3> tints = editor.modelTints(name);
  KIMIA_REQUIRE(tints.size() == asset->subMeshes.size());
  // A fresh import is white, so each tint is exactly its MTL color.
  for (kimia::usize i = 0; i < asset->subMeshes.size(); ++i) {
    Vec3 material{1.0, 1.0, 1.0};
    for (const kimia::MaterialData& entry : asset->materials) {
      if (entry.name == asset->subMeshes[i].materialName) material = entry.color;
    }
    KIMIA_REQUIRE(near3(tints[i], material, 1e-9));
  }
  // Painting the entity red tints every piece red.
  KIMIA_REQUIRE(editor.setEntityColor(name, Vec3{1.0, 0.0, 0.0}));
  const std::vector<Vec3> red = editor.modelTints(name);
  KIMIA_REQUIRE(red.size() == tints.size());
  for (kimia::usize i = 0; i < red.size(); ++i) {
    KIMIA_REQUIRE(near3(red[i], Vec3{tints[i].x, 0.0, 0.0}, 1e-9));
  }
  // Nothing to tint: unknown entities, plain props, files without
  // materials. The renderer falls back to the entity color then.
  KIMIA_REQUIRE(editor.modelTints("nope").empty());
  editor.createObject("cube", Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(editor.modelTints("Cube").empty());
  const std::string bar = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!bar.empty());
  KIMIA_REQUIRE(editor.modelTints(bar).empty());
  KIMIA_REQUIRE(editor.assetFor("Tests/assets/skinned_bar.fbx") == nullptr);
  KIMIA_REQUIRE(editor.assetFor("nope.obj") == nullptr);
}

KIMIA_TEST(world_clip_source_targets_one_character_and_bone_queries_keep_world_space) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string first = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  const std::string second = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!first.empty() && !second.empty());
  editor.playClip("Tests/assets/skinned_bar.fbx", "Bend", second);
  KIMIA_REQUIRE(editor.playingAnimations().size() == 1U);
  kimia::MeshData posed;
  KIMIA_REQUIRE(editor.posedMesh(second, posed));
  KIMIA_REQUIRE(!editor.posedMesh(first, posed));

  const std::vector<kimia::BoneMarker> live = editor.characterBoneMarkers(second);
  KIMIA_REQUIRE(!live.empty());
  const Vec3 local = live.front().localCenter;
  KIMIA_REQUIRE(editor.setEntityTransform(second, Vec3{3.0, 0.0, 4.0}, Vec3{2.0, 2.0, 2.0}));
  const std::optional<Vec3> center = editor.characterBoneCenter(second, live.front().name);
  KIMIA_REQUIRE(center.has_value());
  KIMIA_REQUIRE(near(center->x, 3.0 + local.x * 2.0, 1e-6));
  KIMIA_REQUIRE(near(center->z, 4.0 + local.z * 2.0, 1e-6));
}

KIMIA_TEST(world_entity_rig_is_a_bone_query_fallback_for_non_skinned_models) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  kimia::RigBone hand;
  hand.name = "hand tip";
  hand.from = Vec3{0.0, 1.0, 0.0};
  hand.to = Vec3{0.0, 2.0, 0.0};
  hand.thickness = 0.05;
  KIMIA_REQUIRE(editor.setEntityBone(name, hand));
  KIMIA_REQUIRE(editor.setEntityTransform(name, Vec3{5.0, 0.0, -2.0}, Vec3{1.5, 1.5, 1.5}));
  const std::optional<Vec3> center = editor.characterBoneCenter(name, "hand tip");
  KIMIA_REQUIRE(center.has_value());
  KIMIA_REQUIRE(near3(*center, Vec3{5.0, 2.25, -2.0}, 1e-9));
  // The explicit rig is a fallback for queries, but the OBJ still does not
  // claim to contain a real FBX skeleton in the Inspector compatibility API.
  KIMIA_REQUIRE(editor.animationClips(name).empty());
}

KIMIA_TEST(street_iran_animation_pack_retargets_to_the_shipped_character_rig) {
  std::string error;
  const auto body = kimia::assets::loadFBXSkinned("assets/characters/kid_simple.fbx", error);
  KIMIA_REQUIRE(body.has_value());
  KIMIA_REQUIRE(body->hasSkeleton());

  const std::vector<std::string> clips = {
      "assets/animations/goalkeeper/Goalkeeper Idle.fbx",
      "assets/animations/pleyer move/walk.fbx",
      "assets/animations/pleyer move/Jog Forward.fbx",
      "assets/animations/actions/Soccer Penalty Kick.fbx",
      "assets/animations/actions/Soccer Pass.fbx",
      "assets/animations/actions/Soccer Tackle.fbx",
      "assets/animations/goalkeeper/Goalkeeper Diving Save.fbx",
      "assets/animations/reactions/Victory.fbx",
      "assets/animations/reactions/Defeated.fbx",
      "assets/animations/actions/Dribble.fbx",
  };
  for (const std::string& path : clips) {
    error.clear();
    const auto animation = kimia::assets::loadFBXSkinned(path, error);
    KIMIA_REQUIRE(animation.has_value());
    KIMIA_REQUIRE(animation->hasSkeleton());
    KIMIA_REQUIRE(animation->hasAnimation());
    KIMIA_REQUIRE(kimia::Animator::retargetable(animation->skinned.skeleton, body->skinned.skeleton));
  }
}

KIMIA_TEST(world_separate_animation_fbx_retargets_onto_an_entity_rig_with_spaces) {
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string target = editor.importModel("assets/street/kids/kid_ali.obj", 1.0, error);
  if (target.empty()) {
    std::printf("SKIP: tracked assets/street not next to the test runner\n");
    return;
  }
  KIMIA_REQUIRE(editor.fitDefaultRig(target, 1.7));
  auto source = kimia::assets::loadFBXSkinned("assets/animations/pleyer move/walk.fbx", error);
  if (!source.has_value() || source->clips.empty()) {
    std::printf("SKIP: tracked animation FBX not next to the test runner\n");
    return;
  }
  editor.playClip("assets/animations/pleyer move/walk.fbx", source->clips.front().name, target);
  KIMIA_REQUIRE(editor.playingAnimations().size() == 1U);
  kimia::MeshData stick;
  KIMIA_REQUIRE(editor.posedStickMesh(target, stick));
  KIMIA_REQUIRE(stick.isValid());
  editor.enterPlayMode();
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.posedStickMesh(target, stick));
}
