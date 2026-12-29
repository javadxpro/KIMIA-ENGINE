// Stage 44: KCHAR/KANIM quality validators. Each planted fault must be
// found with its stable code; a clean asset must come back clean. The
// shipped footballer is the regression fixture: it must validate with zero
// errors and pose inside a measured deformation budget.
#include <kimia/AssetPipeline.h>
#include <kimia/CharacterFormats.h>
#include <kimia/CharacterValidation.h>
#include <kimia_test.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#ifndef KIMIA_SOURCE_DIR
#error "KIMIA_SOURCE_DIR must be defined by CMake"
#endif

namespace kimia {
namespace {

using assets::AnimationValidationReport;
using assets::CharacterAsset;
using assets::CharacterPart;
using assets::KanimClip;
using assets::KanimNamedTrack;

bool hasCode(const std::vector<assets::ValidationIssue>& issues, const char* code) {
  for (const auto& issue : issues)
    if (issue.code == code) return true;
  return false;
}

Bone makeBone(const char* name, i32 parent, const Vec3& pos) {
  Bone bone;
  bone.name = name;
  bone.parent = parent;
  bone.restPose.position = pos;
  bone.restPose.rotation = Quat{0.0, 0.0, 0.0, 1.0};
  bone.restPose.scale = Vec3{1.0, 1.0, 1.0};
  return bone;
}

// root -> arm, one skinned triangle, one material. Valid by construction.
CharacterAsset makeCleanCharacter() {
  CharacterAsset asset;
  asset.header.name = "clean";
  asset.skeleton.bones.push_back(makeBone("root", -1, Vec3{0.0, 0.0, 0.0}));
  asset.skeleton.bones.push_back(makeBone("arm", 0, Vec3{1.0, 0.0, 0.0}));
  CharacterPart part;
  part.name = "body";
  part.mesh.materialName = "skin";
  part.mesh.positions = {Vec3{2.0, 0.0, 0.0}, Vec3{2.0, 1.0, 0.0}, Vec3{3.0, 0.0, 0.0}};
  part.mesh.normals = {Vec3{0.0, 0.0, 1.0}, Vec3{0.0, 0.0, 1.0}, Vec3{0.0, 0.0, 1.0}};
  part.mesh.indices = {0U, 1U, 2U};
  VertexSkin s0;
  s0.bones[0] = 0U;
  s0.weights[0] = 0.5;
  s0.bones[1] = 1U;
  s0.weights[1] = 0.5;
  VertexSkin s1;
  s1.bones[0] = 1U;
  s1.weights[0] = 1.0;
  VertexSkin s2;
  s2.bones[0] = 0U;
  s2.weights[0] = 1.0;
  part.skins = {s0, s1, s2};
  asset.parts.push_back(part);
  MaterialData material;
  material.name = "skin";
  material.color = Vec3{0.8, 0.6, 0.5};
  asset.materials.push_back(material);
  return asset;
}

BoneKey makeKey(f64 time, const Vec3& pos, const Quat& rot) {
  BoneKey key;
  key.time = time;
  key.pose.position = pos;
  key.pose.rotation = rot;
  key.pose.scale = Vec3{1.0, 1.0, 1.0};
  return key;
}

KanimClip makeClip(const char* name, bool loop) {
  KanimClip clip;
  clip.name = name;
  clip.profile = assets::KanimProfile::Kimia;
  clip.duration = 1.0;
  clip.loop = loop;
  return clip;
}

}  // namespace

KIMIA_TEST(character_validator_accepts_a_clean_character) {
  const auto report = assets::validateCharacter(makeCleanCharacter());
  KIMIA_REQUIRE(report.ok());
  KIMIA_REQUIRE(report.issues.empty());
  KIMIA_REQUIRE(report.bones == 2U);
  KIMIA_REQUIRE(report.skinnedVertices == 3U);
  KIMIA_REQUIRE(report.blendedVertices == 1U);
  KIMIA_REQUIRE(report.unusedBones == 0U);
}

KIMIA_TEST(character_validator_reports_planted_faults) {
  {  // duplicate bone name (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.skeleton.bones[1].name = "root";
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(!report.ok());
    KIMIA_REQUIRE(hasCode(report.issues, "duplicate_bone_name"));
  }
  {  // parent after child (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.skeleton.bones[1].parent = 1;
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "invalid_parent"));
  }
  {  // skin bound to a bone that does not exist (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].skins[1].bones[0] = 9U;
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "skin_bone_out_of_range"));
  }
  {  // weights that do not sum to one (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].skins[1].weights[0] = 0.5;
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "skin_weight_sum"));
  }
  {  // negative weight (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].skins[1].weights[0] = -0.25;
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "skin_weight_negative"));
  }
  {  // zero-weight vertex inside a skinned part (warning, still "ok")
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].skins[2] = VertexSkin{};
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(report.ok());
    KIMIA_REQUIRE(hasCode(report.issues, "rigid_vertex_in_skinned_part"));
    KIMIA_REQUIRE(report.rigidVertices >= 1U);
  }
  {  // material reference with no table entry (warning)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].mesh.materialName = "ghost";
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "missing_material_reference"));
  }
  {  // an unweighted extra bone (warning)
    CharacterAsset asset = makeCleanCharacter();
    asset.skeleton.bones.push_back(makeBone("tail", 0, Vec3{0.0, -1.0, 0.0}));
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "unused_bone"));
    KIMIA_REQUIRE(report.unusedBones == 1U);
  }
  {  // index past the vertex count (error)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].mesh.indices[2] = 40U;
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "index_out_of_range"));
  }
  {  // blend across unrelated branches (warning): a forearm-chain bone with
     // a shin-chain bone — their branches meet at the root, above both
     // parents, which is the mis-bound signature. (Blending spine+thigh at
     // the hip crease, where the meeting point IS one bone's parent, is
     // legitimate and must not warn: the shipped footballer proves that.)
    CharacterAsset asset = makeCleanCharacter();
    asset.skeleton.bones.push_back(makeBone("midArm", 1, Vec3{1.5, 0.0, 0.0}));   // index 2
    asset.skeleton.bones.push_back(makeBone("legMid", 0, Vec3{0.0, -1.0, 0.0}));  // index 3
    asset.skeleton.bones.push_back(makeBone("leg", 3, Vec3{0.0, -2.0, 0.0}));     // index 4
    asset.parts[0].skins[0].bones[0] = 2U;  // midArm
    asset.parts[0].skins[0].bones[1] = 4U;  // leg
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "cross_branch_blend"));
  }
  {  // degenerate triangle (warning)
    CharacterAsset asset = makeCleanCharacter();
    asset.parts[0].mesh.positions[2] = asset.parts[0].mesh.positions[0];
    const auto report = assets::validateCharacter(asset);
    KIMIA_REQUIRE(hasCode(report.issues, "degenerate_triangle"));
  }
}

KIMIA_TEST(animation_validator_measures_continuity_and_compatibility) {
  const Skeleton rig = makeCleanCharacter().skeleton;  // root, arm

  {  // clean swing returning to start: measured, no findings
    KanimClip clip = makeClip("swing", true);
    KanimNamedTrack track;
    track.bone = "arm";
    track.keys = {makeKey(0.0, Vec3{1.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0}),
                  makeKey(0.5, Vec3{1.0, 0.0, 0.0}, Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 1.5707963)),
                  makeKey(1.0, Vec3{1.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0})};
    clip.tracks.push_back(track);
    const auto report = assets::validateAnimation(clip, &rig);
    KIMIA_REQUIRE(report.ok());
    KIMIA_REQUIRE(std::abs(report.maxRotationStepDegrees - 90.0) < 0.5);
    KIMIA_REQUIRE(report.loopSeamChecked);
    KIMIA_REQUIRE(report.loopSeamMaxRotationErrorDegrees < 0.5);
    KIMIA_REQUIRE(report.matchedTracks == 1U);
    KIMIA_REQUIRE(report.unmatchedTracks == 0U);
  }
  {  // loop that does not close: seam measured and flagged
    KanimClip clip = makeClip("open", true);
    KanimNamedTrack track;
    track.bone = "arm";
    track.keys = {makeKey(0.0, Vec3{1.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0}),
                  makeKey(1.0, Vec3{1.0, 0.0, 0.0}, Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 3.1415926))};
    clip.tracks.push_back(track);
    const auto report = assets::validateAnimation(clip, nullptr);
    KIMIA_REQUIRE(hasCode(report.issues, "loop_seam"));
    KIMIA_REQUIRE(report.loopSeamMaxRotationErrorDegrees > 170.0);
  }
  {  // position jump between keys: measured and flagged
    KanimClip clip = makeClip("jump", false);
    KanimNamedTrack track;
    track.bone = "arm";
    track.keys = {makeKey(0.0, Vec3{1.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0}),
                  makeKey(0.5, Vec3{3.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0})};
    clip.tracks.push_back(track);
    const auto report = assets::validateAnimation(clip, nullptr);
    KIMIA_REQUIRE(hasCode(report.issues, "position_jump"));
    KIMIA_REQUIRE(std::abs(report.maxPositionJump - 2.0) < 1e-9);
  }
  {  // track for a bone the target lacks: counted, flagged
    KanimClip clip = makeClip("alien", false);
    KanimNamedTrack track;
    track.bone = "wing";
    track.keys = {makeKey(0.0, Vec3{0.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0})};
    clip.tracks.push_back(track);
    const auto report = assets::validateAnimation(clip, &rig);
    KIMIA_REQUIRE(hasCode(report.issues, "unmatched_track"));
    KIMIA_REQUIRE(report.unmatchedTracks == 1U);
    KIMIA_REQUIRE(report.untrackedBones == 2U);
  }
  {  // duplicate tracks and out-of-range events
    KanimClip clip = makeClip("dup", false);
    KanimNamedTrack track;
    track.bone = "arm";
    track.keys = {makeKey(0.0, Vec3{1.0, 0.0, 0.0}, Quat{0.0, 0.0, 0.0, 1.0})};
    clip.tracks.push_back(track);
    clip.tracks.push_back(track);
    clip.events.push_back(assets::KanimEvent{"late", 5.0, ""});
    const auto report = assets::validateAnimation(clip, nullptr);
    KIMIA_REQUIRE(!report.ok());
    KIMIA_REQUIRE(hasCode(report.issues, "duplicate_track"));
    KIMIA_REQUIRE(hasCode(report.issues, "event_out_of_range"));
  }
}

KIMIA_TEST(animation_validator_measures_foot_slide_on_a_figure_rig) {
  // A treadmill walk on the engine figure rig: Hips stays planted, legs
  // swing. The slide number must be measured (finite, positive while a foot
  // is planted and travelling), demonstrating the metric reads real motion.
  const Skeleton rig = makeFigureRig(1.7);
  KanimClip clip = makeClip("treadmill", true);
  clip.duration = 0.8;
  const auto rest = rig.bones[static_cast<usize>(FigureBone::Hips)].restPose.position;
  KanimNamedTrack hips;
  hips.bone = rig.bones[static_cast<usize>(FigureBone::Hips)].name;
  hips.keys = {makeKey(0.0, rest, Quat{0.0, 0.0, 0.0, 1.0}), makeKey(0.8, rest, Quat{0.0, 0.0, 0.0, 1.0})};
  clip.tracks.push_back(hips);
  for (const FigureBone leg : {FigureBone::LeftLeg, FigureBone::RightLeg}) {
    KanimNamedTrack track;
    track.bone = rig.bones[static_cast<usize>(leg)].name;
    const Vec3 lp = rig.bones[static_cast<usize>(leg)].restPose.position;
    const f64 phase = leg == FigureBone::LeftLeg ? 0.0 : 3.1415926;
    for (i32 i = 0; i <= 4; ++i) {
      const f64 t = 0.8 * static_cast<f64>(i) / 4.0;
      const f64 s = std::sin(2.0 * 3.1415926 * t / 0.8 + phase);
      track.keys.push_back(makeKey(t, lp, Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, -0.5 * s)));
    }
    clip.tracks.push_back(track);
  }
  const auto report = assets::validateAnimation(clip, &rig);
  KIMIA_REQUIRE(report.footSlideMeasured);
  KIMIA_REQUIRE(std::isfinite(report.maxFootSlideSpeed));
  KIMIA_REQUIRE(report.maxFootSlideSpeed > 0.1);  // treadmill swing really moves planted feet
  KIMIA_REQUIRE(report.rootTrackPresent);
}

KIMIA_TEST(deformation_measure_reads_stretch) {
  MeshData bind;
  bind.positions = {Vec3{0.0, 0.0, 0.0}, Vec3{1.0, 0.0, 0.0}, Vec3{1.0, 1.0, 0.0}, Vec3{0.0, 1.0, 0.0}};
  bind.normals.assign(4U, Vec3{0.0, 0.0, 1.0});
  bind.indices = {0U, 1U, 2U, 0U, 2U, 3U};
  const auto same = assets::measureDeformation(bind, bind);
  KIMIA_REQUIRE(same.valid);
  KIMIA_REQUIRE(std::abs(same.maxStretch - 1.0) < 1e-9);

  MeshData stretched = bind;
  for (Vec3& p : stretched.positions) p.x *= 2.0;
  const auto doubled = assets::measureDeformation(bind, stretched);
  KIMIA_REQUIRE(doubled.valid);
  KIMIA_REQUIRE(doubled.maxStretch > 1.9);        // x-edges doubled
  KIMIA_REQUIRE(doubled.meanStretch > 1.2);
  KIMIA_REQUIRE(doubled.worstEdgeA != doubled.worstEdgeB);

  MeshData broken = bind;
  broken.positions.pop_back();
  KIMIA_REQUIRE(!assets::measureDeformation(bind, broken).valid);
}

KIMIA_TEST(shipped_footballer_validates_and_deforms_within_budget) {
  // The regression fixture for stage 44: the generated footballer must stay
  // validator-clean, and at the kick's strike pose its triangles must not
  // tear beyond the budget a blended skin achieves.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto character = assets::loadCharacterAsset(root + "footballer.kchar", error);
  KIMIA_REQUIRE(character.has_value());
  const auto characterReport = assets::validateCharacter(*character);
  std::printf("NOTE footballer character: %zu bones, %zu parts, %zu verts, %zu skinned, %zu blended, "
              "%zu rigid, %zu warnings, %zu errors\n",
              characterReport.bones, characterReport.parts, characterReport.vertices,
              characterReport.skinnedVertices, characterReport.blendedVertices,
              characterReport.rigidVertices, characterReport.warningCount(), characterReport.errorCount());
  for (const auto& issue : characterReport.issues) {
    std::printf("NOTE footballer issue [%s] %s: %s (x%zu)\n",
                issue.severity == assets::ValidationSeverity::Error ? "error" : "warning",
                issue.code.c_str(), issue.message.c_str(), issue.occurrences);
  }
  KIMIA_REQUIRE(characterReport.ok());

  const auto skinned = assets::loadCharacterSkinned(root + "footballer.kchar", error);
  KIMIA_REQUIRE(skinned.has_value());

  const char* clips[4] = {"idle", "walk", "run", "kick"};
  for (const char* clipName : clips) {
    const auto kanim = assets::loadAnimationAsset(root + "footballer/" + clipName + ".kanim", error);
    KIMIA_REQUIRE(kanim.has_value());
    const auto animReport = assets::validateAnimation(*kanim, &character->skeleton);
    std::printf("NOTE footballer %s: slide=%.3f m/s (measured=%d) seam=%.3fm/%.2fdeg warnings=%zu\n",
                clipName, animReport.maxFootSlideSpeed, animReport.footSlideMeasured ? 1 : 0,
                animReport.loopSeamMaxPositionError, animReport.loopSeamMaxRotationErrorDegrees,
                animReport.warningCount());
    KIMIA_REQUIRE(animReport.ok());
    if (std::string(clipName) == "walk" || std::string(clipName) == "run") {
      KIMIA_REQUIRE(animReport.footSlideMeasured);
    }

    // Deformation at sampled poses of this clip.
    AnimationClip bound;
    assets::KanimApplyReport bindReport;
    KIMIA_REQUIRE(assets::bindKanimToSkeleton(*kanim, character->skeleton, bound, bindReport, error));
    const f64 probeTimes[3] = {0.0, bound.duration * 0.5, bound.duration};
    for (const f64 t : probeTimes) {
      MeshData posed;
      KIMIA_REQUIRE(poseMesh(skinned->skinned, bound, t, posed));
      const auto deformation = assets::measureDeformation(skinned->skinned.bindMesh, posed);
      std::printf("NOTE footballer %s t=%.2f: maxStretch=%.3f mean=%.3f worst=(%zu,%zu)\n", clipName, t,
                  deformation.maxStretch, deformation.meanStretch, deformation.worstEdgeA,
                  deformation.worstEdgeB);
      KIMIA_REQUIRE(deformation.valid);
      KIMIA_REQUIRE(std::isfinite(deformation.maxStretch));
      KIMIA_REQUIRE(deformation.maxStretch < 1.60);  // budget: no torn triangles at key poses
    }
  }
  // The kick strike, specifically: the moment the leg whips through.
  const auto kick = assets::loadAnimationAsset(root + "footballer/kick.kanim", error);
  KIMIA_REQUIRE(kick.has_value());
  AnimationClip boundKick;
  assets::KanimApplyReport kickReport;
  KIMIA_REQUIRE(assets::bindKanimToSkeleton(*kick, character->skeleton, boundKick, kickReport, error));
  MeshData strike;
  KIMIA_REQUIRE(poseMesh(skinned->skinned, boundKick, 0.38, strike));
  const auto strikeDeformation = assets::measureDeformation(skinned->skinned.bindMesh, strike);
  std::printf("NOTE footballer kick strike: maxStretch=%.3f mean=%.3f worst=(%zu,%zu)\n",
              strikeDeformation.maxStretch, strikeDeformation.meanStretch,
              strikeDeformation.worstEdgeA, strikeDeformation.worstEdgeB);
  KIMIA_REQUIRE(strikeDeformation.valid);
  KIMIA_REQUIRE(strikeDeformation.maxStretch < 1.45);

  // Load and pose costs, printed for the benchmark report (no assert: wall
  // clocks vary; the numbers are the deliverable, recorded in the docs).
  {
    const auto t0 = std::chrono::steady_clock::now();
    for (i32 i = 0; i < 200; ++i) {
      const auto loaded = assets::loadCharacterSkinned(root + "footballer.kchar", error);
      KIMIA_REQUIRE(loaded.has_value());
    }
    const auto t1 = std::chrono::steady_clock::now();
    for (i32 i = 0; i < 1000; ++i) {
      MeshData posed;
      KIMIA_REQUIRE(poseMesh(skinned->skinned, boundKick, 0.38, posed));
    }
    const auto t2 = std::chrono::steady_clock::now();
    std::printf("NOTE footballer loadCharacterSkinned: %.1f us/file | poseMesh(kick): %.1f us/pose\n",
                std::chrono::duration<f64, std::micro>(t1 - t0).count() / 200.0,
                std::chrono::duration<f64, std::micro>(t2 - t1).count() / 1000.0);
  }
  // Joint separation: vertices from different parts, dominated by different
  // bones, that sit together in the bind pose must still sit together when
  // posed. Rigid per-part skinning passes the stretch metric trivially
  // (every part moves as a rigid body) and fails HERE: the parts swing
  // apart at the joint and the silhouette cracks open.
  {
    const auto& skins = skinned->skinned.skins;
    const auto& bindPos = skinned->skinned.bindMesh.positions;
    std::vector<i32> dominant(skins.size(), -1);
    for (usize v = 0; v < skins.size(); ++v) {
      f64 best = 0.0;
      for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
        if (skins[v].weights[i] > best) {
          best = skins[v].weights[i];
          dominant[v] = static_cast<i32>(skins[v].bones[i]);
        }
      }
    }
    f64 maxSeparation = 0.0;
    f64 separationSum = 0.0;
    usize pairCount = 0U;
    for (usize i = 0; i < bindPos.size(); ++i) {
      for (usize j = i + 1U; j < bindPos.size(); ++j) {
        if (dominant[i] < 0 || dominant[i] == dominant[j]) continue;
        if ((bindPos[i] - bindPos[j]).length() > 0.025) continue;
        const f64 sep = (strike.positions[j] - strike.positions[i]).length();
        maxSeparation = std::max(maxSeparation, sep);
        separationSum += sep;
        ++pairCount;
      }
    }
    const f64 meanSeparation = pairCount > 0U ? separationSum / static_cast<f64>(pairCount) : 0.0;
    std::printf("NOTE footballer kick strike joints: %zu cross-bone pairs, maxSep=%.4f m meanSep=%.4f m\n",
                pairCount, maxSeparation, meanSeparation);
    KIMIA_REQUIRE(pairCount > 0U);
    KIMIA_REQUIRE(maxSeparation < 0.04);
  }
}

KIMIA_TEST(character_root_motion_extraction_measures_shipped_gaits) {
  // Phase 45: the runtime extracts each clip's authored root travel to
  // rate-match playback (achieved speed / root speed) and to strip it at
  // sample time. The shipped gait clips carry real travel; idle does not;
  // the kick is a short authored lunge.
  const std::string root = std::string(KIMIA_SOURCE_DIR) + "/assets/characters/";
  std::string error;
  const auto character = assets::loadCharacterAsset(root + "footballer.kchar", error);
  KIMIA_REQUIRE(character.has_value());

  const auto measure = [&](const char* clipName) {
    const auto kanim = assets::loadAnimationAsset(root + "footballer/" + clipName + ".kanim", error);
    KIMIA_REQUIRE(kanim.has_value());
    AnimationClip bound;
    assets::KanimApplyReport report;
    KIMIA_REQUIRE(assets::bindKanimToSkeleton(*kanim, character->skeleton, bound, report, error));
    return assets::measureRootMotion(bound, character->skeleton);
  };

  const assets::RootMotionInfo walk = measure("walk");
  const f64 walkTravel = std::sqrt(walk.displacement.x * walk.displacement.x +
                                   walk.displacement.z * walk.displacement.z);
  std::printf("NOTE root walk: speed=%.3f m/s travel=%.3f m loop=%d vrange=%.3f\n",
              walk.averageSpeedXZ, walkTravel, walk.loopingTravel ? 1 : 0, walk.verticalRange);
  KIMIA_REQUIRE(walk.hasRootTrack);
  KIMIA_REQUIRE(walk.rootBone == character->skeleton.findBone("Hips"));
  KIMIA_REQUIRE(std::abs(walk.duration - 0.8) < 0.01);
  KIMIA_REQUIRE(walk.averageSpeedXZ > 1.35 && walk.averageSpeedXZ < 1.65);
  KIMIA_REQUIRE(std::abs(walkTravel - 1.212) < 0.06);
  KIMIA_REQUIRE(walk.loopingTravel);
  KIMIA_REQUIRE(walk.verticalRange < 0.12);

  const assets::RootMotionInfo run = measure("run");
  KIMIA_REQUIRE(run.hasRootTrack);
  KIMIA_REQUIRE(run.averageSpeedXZ > 4.3 && run.averageSpeedXZ < 5.1);
  KIMIA_REQUIRE(run.loopingTravel);

  const assets::RootMotionInfo idle = measure("idle");
  KIMIA_REQUIRE(idle.averageSpeedXZ < 0.01);
  KIMIA_REQUIRE(!idle.loopingTravel);

  const assets::RootMotionInfo kick = measure("kick");
  const f64 kickTravel = std::sqrt(kick.displacement.x * kick.displacement.x +
                                   kick.displacement.z * kick.displacement.z);
  std::printf("NOTE root kick: travel=%.3f m avg=%.3f m/s\n", kickTravel, kick.averageSpeedXZ);
  KIMIA_REQUIRE(kickTravel > 0.04 && kickTravel < 0.25);  // net lunge of the authored rows
}

}  // namespace kimia
