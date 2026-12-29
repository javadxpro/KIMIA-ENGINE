// KIMIA Engine — KCHAR/KANIM quality validation (stage 44). See the header
// for the severity policy. Every number reported here is measured from the
// asset as given; nothing is repaired, sampled away, or assumed.
#include <kimia/CharacterValidation.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace kimia {
namespace assets {

namespace {

void addIssue(std::vector<ValidationIssue>& issues, ValidationSeverity severity, const char* code,
              const std::string& message, const std::string& part = "", const std::string& bone = "",
              i64 vertex = -1) {
  for (ValidationIssue& issue : issues) {
    if (issue.severity == severity && issue.code == code && issue.part == part && issue.bone == bone) {
      ++issue.occurrences;
      return;
    }
  }
  ValidationIssue issue;
  issue.severity = severity;
  issue.code = code;
  issue.message = message;
  issue.part = part;
  issue.bone = bone;
  issue.vertex = vertex;
  issues.push_back(std::move(issue));
}

std::string num(f64 value) {
  return std::to_string(value);
}

bool closeTo(f64 a, f64 b, f64 tolerance) {
  return std::abs(a - b) <= tolerance;
}

// Deepest bone that is an ancestor of both (including themselves). Walks
// are bounded by the bone count: a malformed skeleton (a parent cycle) is
// exactly what validation exists to report, so it must never hang here.
i32 lowestCommonAncestor(const Skeleton& skeleton, usize a, usize b) {
  const usize limit = skeleton.bones.size() + 1U;
  std::set<i32> ancestors;
  i32 current = static_cast<i32>(a);
  for (usize step = 0; step < limit && current >= 0 &&
                        static_cast<usize>(current) < skeleton.bones.size();
       ++step) {
    ancestors.insert(current);
    current = skeleton.bones[static_cast<usize>(current)].parent;
  }
  current = static_cast<i32>(b);
  for (usize step = 0; step < limit && current >= 0 &&
                        static_cast<usize>(current) < skeleton.bones.size();
       ++step) {
    if (ancestors.count(current) != 0U) return current;
    current = skeleton.bones[static_cast<usize>(current)].parent;
  }
  return -1;
}

f64 quatAngleDegrees(const Quat& a, const Quat& b) {
  const f64 dot = std::clamp(std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w), 0.0, 1.0);
  return 2.0 * std::acos(dot) * 57.29577951308232;  // radToDeg(2*acos(dot))
}

usize errorCountOf(const std::vector<ValidationIssue>& issues) {
  usize count = 0U;
  for (const ValidationIssue& issue : issues)
    if (issue.severity == ValidationSeverity::Error) count += issue.occurrences;
  return count;
}

usize warningCountOf(const std::vector<ValidationIssue>& issues) {
  usize count = 0U;
  for (const ValidationIssue& issue : issues)
    if (issue.severity == ValidationSeverity::Warning) count += issue.occurrences;
  return count;
}

const ValidationIssue* firstErrorOf(const std::vector<ValidationIssue>& issues) {
  for (const ValidationIssue& issue : issues)
    if (issue.severity == ValidationSeverity::Error) return &issue;
  return nullptr;
}

}  // namespace

bool CharacterValidationReport::ok() const { return errorCount() == 0U; }
usize CharacterValidationReport::errorCount() const { return errorCountOf(issues); }
usize CharacterValidationReport::warningCount() const { return warningCountOf(issues); }
const ValidationIssue* CharacterValidationReport::firstError() const { return firstErrorOf(issues); }

bool AnimationValidationReport::ok() const { return errorCount() == 0U; }
usize AnimationValidationReport::errorCount() const { return errorCountOf(issues); }
usize AnimationValidationReport::warningCount() const { return warningCountOf(issues); }
const ValidationIssue* AnimationValidationReport::firstError() const { return firstErrorOf(issues); }

// --- Character ---------------------------------------------------------------

CharacterValidationReport validateCharacter(const CharacterAsset& character,
                                            const CharacterValidationOptions& options) {
  CharacterValidationReport report;
  const Skeleton& skeleton = character.skeleton;
  report.bones = skeleton.bones.size();
  report.parts = character.parts.size();

  // Skeleton hierarchy: unique names, parents strictly before children.
  {
    std::set<std::string> seen;
    for (usize i = 0; i < skeleton.bones.size(); ++i) {
      const Bone& bone = skeleton.bones[i];
      if (bone.name.empty()) {
        addIssue(report.issues, ValidationSeverity::Error, "empty_bone_name",
                 "bone " + std::to_string(i) + " has no name");
      } else if (!seen.insert(bone.name).second) {
        addIssue(report.issues, ValidationSeverity::Error, "duplicate_bone_name",
                 "bone name '" + bone.name + "' is used more than once", "", bone.name);
      }
      if (bone.parent < -1 || bone.parent >= static_cast<i32>(i)) {
        addIssue(report.issues, ValidationSeverity::Error, "invalid_parent",
                 "bone '" + bone.name + "' (index " + std::to_string(i) + ") has parent " +
                     std::to_string(bone.parent) +
                     "; a parent must come before its children (or -1 for a root)",
                 "", bone.name);
      }
    }
  }

  std::set<std::string> materialNames;
  for (const MaterialData& material : character.materials) materialNames.insert(material.name);
  std::set<std::string> partNames;
  std::vector<bool> boneUsed(skeleton.bones.size(), false);

  for (const CharacterPart& part : character.parts) {
    const MeshData& mesh = part.mesh;
    report.vertices += mesh.positions.size();
    report.triangles += mesh.indices.size() / 3U;
    if (!partNames.insert(part.name).second) {
      addIssue(report.issues, ValidationSeverity::Error, "duplicate_part_name",
               "part name '" + part.name + "' is used more than once", part.name);
    }
    if (mesh.positions.size() != mesh.normals.size() ||
        (!mesh.uvs.empty() && mesh.uvs.size() != mesh.positions.size())) {
      addIssue(report.issues, ValidationSeverity::Error, "mesh_size_mismatch",
               "part '" + part.name + "' has " + std::to_string(mesh.positions.size()) +
                   " positions, " + std::to_string(mesh.normals.size()) + " normals, " +
                   std::to_string(mesh.uvs.size()) + " uvs; positions/normals must match and uvs must match or be empty",
               part.name);
    }
    if (!mesh.materialName.empty() && materialNames.count(mesh.materialName) == 0U) {
      addIssue(report.issues, ValidationSeverity::Warning, "missing_material_reference",
               "part '" + part.name + "' is bound to material '" + mesh.materialName +
                   "' which is not in the character's material table (it will draw with the entity colour)",
               part.name);
    }

    // Indices and degenerate triangles (aggregated per part).
    const usize triCount = mesh.indices.size() / 3U;
    for (usize t = 0; t < triCount; ++t) {
      const u32 a = mesh.indices[t * 3U];
      const u32 b = mesh.indices[t * 3U + 1U];
      const u32 c = mesh.indices[t * 3U + 2U];
      bool outOfRange = false;
      for (const u32 index : {a, b, c}) {
        if (index >= mesh.positions.size()) {
          outOfRange = true;
          addIssue(report.issues, ValidationSeverity::Error, "index_out_of_range",
                   "part '" + part.name + "' triangle " + std::to_string(t) + " references vertex " +
                       std::to_string(index) + " but the part has " +
                       std::to_string(mesh.positions.size()) + " vertices",
                   part.name, "", static_cast<i64>(index));
        }
      }
      if (outOfRange || a == b || b == c || a == c) continue;
      const Vec3 ab = mesh.positions[b] - mesh.positions[a];
      const Vec3 ac = mesh.positions[c] - mesh.positions[a];
      const f64 area = 0.5 * cross(ab, ac).length();
      if (area < options.degenerateAreaEpsilon) {
        addIssue(report.issues, ValidationSeverity::Warning, "degenerate_triangle",
                 "part '" + part.name + "' triangle " + std::to_string(t) + " has area " + num(area) +
                     " m^2 (below " + num(options.degenerateAreaEpsilon) + "); it shades as a sliver",
                 part.name, "", static_cast<i64>(a));
      }
    }

    // Skin weights.
    const bool hasSkinBlock = !part.skins.empty();
    const bool skeletonEmpty = skeleton.bones.empty();
    if (hasSkinBlock && part.skins.size() != mesh.positions.size()) {
      addIssue(report.issues, ValidationSeverity::Error, "skin_count_mismatch",
               "part '" + part.name + "' has " + std::to_string(part.skins.size()) +
                   " skin entries for " + std::to_string(mesh.positions.size()) + " vertices",
               part.name);
    }
    if (skeletonEmpty && hasSkinBlock) {
      addIssue(report.issues, ValidationSeverity::Error, "skin_without_skeleton",
               "part '" + part.name + "' carries skin weights but the character has no skeleton", part.name);
    }
    bool anySkinned = false;
    const usize skinCount = std::min(part.skins.size(), mesh.positions.size());
    for (usize v = 0; v < skinCount; ++v) {
      const VertexSkin& skin = part.skins[v];
      f64 total = 0.0;
      usize influences = 0U;
      std::vector<usize> usedBones;
      for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
        const f64 weight = skin.weights[i];
        if (!std::isfinite(weight)) {
          addIssue(report.issues, ValidationSeverity::Error, "skin_weight_nonfinite",
                   "part '" + part.name + "' vertex " + std::to_string(v) + " influence " +
                       std::to_string(i) + " is not finite",
                   part.name, "", static_cast<i64>(v));
          continue;
        }
        if (weight < 0.0) {
          addIssue(report.issues, ValidationSeverity::Error, "skin_weight_negative",
                   "part '" + part.name + "' vertex " + std::to_string(v) + " influence " +
                       std::to_string(i) + " has weight " + num(weight),
                   part.name, "", static_cast<i64>(v));
          continue;
        }
        if (weight <= 0.0) continue;
        ++influences;
        total += weight;
        if (skin.bones[i] >= skeleton.bones.size()) {
          addIssue(report.issues, ValidationSeverity::Error, "skin_bone_out_of_range",
                   "part '" + part.name + "' vertex " + std::to_string(v) + " is bound to bone " +
                       std::to_string(skin.bones[i]) + " but the skeleton has " +
                       std::to_string(skeleton.bones.size()) + " bones",
                   part.name, "", static_cast<i64>(v));
        } else {
          boneUsed[skin.bones[i]] = true;
          usedBones.push_back(skin.bones[i]);
        }
      }
      if (total > 0.0) {
        anySkinned = true;
        ++report.skinnedVertices;
        if (influences > 1U) ++report.blendedVertices;
        if (!closeTo(total, 1.0, options.weightSumTolerance)) {
          addIssue(report.issues, ValidationSeverity::Error, "skin_weight_sum",
                   "part '" + part.name + "' vertex " + std::to_string(v) + " weights sum to " + num(total) +
                       " (tolerance " + num(options.weightSumTolerance) + ")",
                   part.name, "", static_cast<i64>(v));
        }
      } else {
        ++report.rigidVertices;
      }
      if (options.warnCrossBranchBlends && usedBones.size() > 1U && !skeletonEmpty) {
        for (usize x = 0; x < usedBones.size(); ++x) {
          for (usize y = x + 1U; y < usedBones.size(); ++y) {
            const i32 lca = lowestCommonAncestor(skeleton, usedBones[x], usedBones[y]);
            // Blending along a limb (one bone ancestor of the other) is the
            // normal case, and blending across one joint through their
            // parent (e.g. pelvis verts carrying spine+thigh at the hip
            // crease) is authored deliberately in real rigs. Warn only when
            // the branches meet strictly above both bones' parents — the
            // mis-bound vertex signature.
            const bool meetsAtParent =
                lca >= 0 && (skeleton.bones[usedBones[x]].parent == lca ||
                             skeleton.bones[usedBones[y]].parent == lca);
            if (lca < 0 ||
                (static_cast<usize>(lca) != usedBones[x] && static_cast<usize>(lca) != usedBones[y] &&
                 !meetsAtParent)) {
              const Bone& boneA = skeleton.bones[usedBones[x]];
              const Bone& boneB = skeleton.bones[usedBones[y]];
              addIssue(report.issues, ValidationSeverity::Warning, "cross_branch_blend",
                       "part '" + part.name + "' vertex " + std::to_string(v) + " blends '" + boneA.name +
                           "' with '" + boneB.name + "'; their branches only meet at '" +
                           (lca >= 0 ? skeleton.bones[static_cast<usize>(lca)].name : std::string("?")) +
                           "', which usually means a mis-bound vertex (candy-wrapper deformation)",
                       part.name, boneA.name, static_cast<i64>(v));
            }
          }
        }
      }
    }
    // Vertices beyond the skin block (or in a part with none) are rigid.
    if (part.skins.size() < mesh.positions.size()) {
      report.rigidVertices += mesh.positions.size() - part.skins.size();
    }
    if (options.warnRigidParts && !skeletonEmpty && !anySkinned) {
      addIssue(report.issues, ValidationSeverity::Warning, "rigid_part",
               "part '" + part.name + "' has no skin weights; it will follow its bind pose rigidly "
               "(correct for rigid attachments, a quality gap for body segments)",
               part.name);
    }
    if (options.warnRigidVertices && anySkinned) {
      for (usize v = 0; v < skinCount; ++v) {
        if (part.skins[v].totalWeight() <= 0.0) {
          addIssue(report.issues, ValidationSeverity::Warning, "rigid_vertex_in_skinned_part",
                   "part '" + part.name + "' vertex " + std::to_string(v) +
                       " has no bone influences inside an otherwise skinned part; it will stay behind when the limb moves",
                   part.name, "", static_cast<i64>(v));
        }
      }
    }
  }

  if (options.warnUnusedBones) {
    for (usize i = 0; i < skeleton.bones.size(); ++i) {
      if (!boneUsed[i]) {
        ++report.unusedBones;
        addIssue(report.issues, ValidationSeverity::Warning, "unused_bone",
                 "bone '" + skeleton.bones[i].name + "' (index " + std::to_string(i) +
                     ") is never weighted by any vertex; animation on it moves no geometry",
                 "", skeleton.bones[i].name);
      }
    }
  }
  return report;
}

// --- Animation ---------------------------------------------------------------

AnimationValidationReport validateAnimation(const KanimClip& clip, const Skeleton* target,
                                            const AnimationValidationOptions& options) {
  AnimationValidationReport report;
  report.tracks = clip.tracks.size();
  const bool hasTarget = target != nullptr && !target->bones.empty();

  // Retarget rows whose destination does not exist on the target.
  if (hasTarget) {
    for (const KanimRetargetEntry& entry : clip.retarget) {
      if (target->findBone(entry.to) < 0) {
        addIssue(report.issues, ValidationSeverity::Warning, "retarget_unknown_bone",
                 "retarget row maps '" + entry.from + "' to '" + entry.to +
                     "' which the target skeleton does not have",
                 "", entry.to);
      }
    }
  }

  std::set<std::string> seenTracks;
  std::set<usize> drivenBones;
  const Skeleton emptySkeleton;
  const Skeleton& skeletonRef = hasTarget ? *target : emptySkeleton;

  for (const KanimNamedTrack& track : clip.tracks) {
    report.keys += track.keys.size();
    if (!seenTracks.insert(track.bone).second) {
      addIssue(report.issues, ValidationSeverity::Error, "duplicate_track",
               "clip '" + clip.name + "' has two tracks for bone '" + track.bone + "'", "", track.bone);
    }
    // Key-level continuity.
    f64 previousTime = 0.0;
    for (usize k = 0; k < track.keys.size(); ++k) {
      const BoneKey& key = track.keys[k];
      const Transform3D& pose = key.pose;
      const bool finite = std::isfinite(key.time) && std::isfinite(pose.position.x) &&
                          std::isfinite(pose.position.y) && std::isfinite(pose.position.z) &&
                          std::isfinite(pose.rotation.x) && std::isfinite(pose.rotation.y) &&
                          std::isfinite(pose.rotation.z) && std::isfinite(pose.rotation.w) &&
                          std::isfinite(pose.scale.x) && std::isfinite(pose.scale.y) &&
                          std::isfinite(pose.scale.z);
      if (!finite) {
        addIssue(report.issues, ValidationSeverity::Error, "nonfinite_key",
                 "track '" + track.bone + "' key " + std::to_string(k) + " contains a non-finite value",
                 "", track.bone);
        continue;
      }
      if (k > 0U) {
        if (key.time <= previousTime) {
          addIssue(report.issues, ValidationSeverity::Error, "key_times_not_increasing",
                   "track '" + track.bone + "' key " + std::to_string(k) + " at " + num(key.time) +
                       "s does not come after the previous key at " + num(previousTime) + "s",
                   "", track.bone);
        } else {
          const BoneKey& prev = track.keys[k - 1U];
          const f64 jump = (prev.pose.position - pose.position).length();
          report.maxPositionJump = std::max(report.maxPositionJump, jump);
          const f64 angle = quatAngleDegrees(prev.pose.rotation, pose.rotation);
          report.maxRotationStepDegrees = std::max(report.maxRotationStepDegrees, angle);
          const f64 velocity = angle / (key.time - previousTime);
          report.maxAngularVelocityDegrees = std::max(report.maxAngularVelocityDegrees, velocity);
          if (jump > options.maxKeyPositionJump) {
            addIssue(report.issues, ValidationSeverity::Warning, "position_jump",
                     "track '" + track.bone + "' jumps " + num(jump) + " m between keys " +
                         std::to_string(k - 1U) + " and " + std::to_string(k) + " (limit " +
                         num(options.maxKeyPositionJump) + " m)",
                     "", track.bone);
          }
          if (angle > options.maxRotationStepDegrees) {
            addIssue(report.issues, ValidationSeverity::Warning, "rotation_step",
                     "track '" + track.bone + "' rotates " + num(angle) + " degrees between keys " +
                         std::to_string(k - 1U) + " and " + std::to_string(k) + " (limit " +
                         num(options.maxRotationStepDegrees) + " degrees; slerp will sweep it in one step)",
                     "", track.bone);
          }
          if (velocity > options.maxAngularVelocityDegrees) {
            addIssue(report.issues, ValidationSeverity::Warning, "angular_velocity",
                     "track '" + track.bone + "' rotates at " + num(velocity) + " deg/s between keys " +
                         std::to_string(k - 1U) + " and " + std::to_string(k) + " (limit " +
                         num(options.maxAngularVelocityDegrees) + " deg/s)",
                     "", track.bone);
          }
        }
      }
      previousTime = key.time;
    }
    // Duration agreement.
    if (!track.keys.empty()) {
      const f64 lastTime = track.keys.back().time;
      if (clip.duration > 0.0 && lastTime > clip.duration + 1e-6) {
        addIssue(report.issues, ValidationSeverity::Warning, "keys_beyond_duration",
                 "track '" + track.bone + "' runs to " + num(lastTime) + "s but the clip duration is " +
                     num(clip.duration) + "s; the tail keys never play while looping",
                 "", track.bone);
      }
    }
    // Loop seam: end pose (sampleTrack holds the last key) vs first pose.
    if (clip.loop && clip.duration > 0.0 && !track.keys.empty()) {
      report.loopSeamChecked = true;
      const BoneTrack engineTrack{kNoParentBone, track.keys};
      const Transform3D firstPose = sampleTrack(engineTrack, 0.0);
      const Transform3D endPose = sampleTrack(engineTrack, clip.duration);
      f64 posError = (firstPose.position - endPose.position).length();
      if (hasTarget) {
        // Root track of a traveling loop (phase 45): a monotonic horizontal
        // end-start difference is the stride displacement — reported via
        // rootTravel / measureRootMotion, used by the runtime as a speed,
        // not a seam error. The vertical (bob) must still close.
        std::string resolved = track.bone;
        for (const KanimRetargetEntry& entry : clip.retarget) {
          if (entry.from == track.bone) resolved = entry.to;
        }
        const i32 boneIndex = target->findBone(resolved);
        if (boneIndex >= 0 && target->bones[static_cast<usize>(boneIndex)].parent == kNoParentBone) {
          const Vec3 delta = endPose.position - firstPose.position;
          const f64 horiz = std::sqrt(delta.x * delta.x + delta.z * delta.z);
          if (horiz > options.loopSeamPositionTolerance) {
            const f64 dirX = delta.x / horiz;
            const f64 dirZ = delta.z / horiz;
            f64 prevProj = 0.0;
            bool monotonic = true;
            for (const auto& keyFrame : track.keys) {
              const Vec3 rel = keyFrame.pose.position - firstPose.position;
              const f64 proj = rel.x * dirX + rel.z * dirZ;
              if (proj < prevProj - 1e-9) {
                monotonic = false;
                break;
              }
              prevProj = proj;
            }
            if (monotonic) posError = std::abs(delta.y);
          }
        }
      }
      const f64 rotError = quatAngleDegrees(firstPose.rotation, endPose.rotation);
      report.loopSeamMaxPositionError = std::max(report.loopSeamMaxPositionError, posError);
      report.loopSeamMaxRotationErrorDegrees = std::max(report.loopSeamMaxRotationErrorDegrees, rotError);
      if (posError > options.loopSeamPositionTolerance || rotError > options.loopSeamRotationToleranceDegrees) {
        addIssue(report.issues, ValidationSeverity::Warning, "loop_seam",
                 "track '" + track.bone + "' does not close its loop: end pose is " + num(posError) +
                     " m / " + num(rotError) + " degrees from its start (tolerances " +
                     num(options.loopSeamPositionTolerance) + " m / " +
                     num(options.loopSeamRotationToleranceDegrees) + " degrees); the wrap will pop",
                 "", track.bone);
      }
    }
    // Target compatibility.
    if (hasTarget) {
      std::string resolved = track.bone;
      for (const KanimRetargetEntry& entry : clip.retarget) {
        if (entry.from == track.bone) resolved = entry.to;
      }
      const i32 index = target->findBone(resolved);
      if (index < 0) {
        ++report.unmatchedTracks;
        addIssue(report.issues, ValidationSeverity::Warning, "unmatched_track",
                 "track '" + track.bone + "' has no bone '" + resolved +
                     "' in the target skeleton; binding drops it (the bone keeps its rest pose)",
                 "", track.bone);
      } else {
        ++report.matchedTracks;
        drivenBones.insert(static_cast<usize>(index));
      }
    }
  }

  if (hasTarget) {
    report.untrackedBones = target->bones.size() - drivenBones.size();
    if (report.untrackedBones > 0U) {
      addIssue(report.issues, ValidationSeverity::Warning, "missing_tracks",
               std::to_string(report.untrackedBones) + " of " + std::to_string(target->bones.size()) +
                   " skeleton bones have no track in clip '" + clip.name +
                   "'; they hold their rest pose (fine for partial clips, a gap for full-body ones)",
               "", "");
    }
    if (options.checkRootMotion) {
      // Root = a parentless bone. The first root defines root motion here.
      i32 rootIndex = -1;
      for (usize i = 0; i < target->bones.size(); ++i) {
        if (target->bones[i].parent == kNoParentBone) {
          rootIndex = static_cast<i32>(i);
          break;
        }
      }
      if (rootIndex >= 0) {
        const std::string& rootName = target->bones[static_cast<usize>(rootIndex)].name;
        for (const KanimNamedTrack& track : clip.tracks) {
          std::string resolved = track.bone;
          for (const KanimRetargetEntry& entry : clip.retarget) {
            if (entry.from == track.bone) resolved = entry.to;
          }
          if (resolved == rootName) {
            report.rootTrackPresent = true;
            const Vec3 origin = track.keys.empty() ? Vec3{} : track.keys.front().pose.position;
            for (const BoneKey& key : track.keys) {
              report.rootTravel =
                  std::max(report.rootTravel, (key.pose.position - origin).length());
            }
          }
        }
        if (!report.rootTrackPresent && !clip.tracks.empty()) {
          addIssue(report.issues, ValidationSeverity::Warning, "root_track_missing",
                   "clip '" + clip.name + "' does not animate root bone '" + rootName +
                       "'; the character stays planted while limbs move (in-place clip — intended for treadmill locomotion, wrong for travelling action)",
                   "", rootName);
        }
      }
    }
    (void)skeletonRef;
  }

  // Events must land inside the clip.
  for (const KanimEvent& event : clip.events) {
    if (event.time < 0.0 || (clip.duration > 0.0 && event.time > clip.duration + 1e-6)) {
      addIssue(report.issues, ValidationSeverity::Warning, "event_out_of_range",
               "event '" + event.name + "' at " + num(event.time) + "s is outside the clip duration " +
                   num(clip.duration) + "s",
               "", event.name);
    }
  }

  // Foot slide (treadmill-space measurement; see the header).
  if (hasTarget && clip.duration > 0.0 && !options.footBones.empty() && options.footSlideSamples > 1) {
    AnimationClip bound;
    KanimApplyReport bindReport;
    std::string bindError;
    if (bindKanimToSkeleton(clip, *target, bound, bindReport, bindError)) {
      std::vector<i32> footIndices;
      for (const std::string& name : options.footBones) {
        const i32 index = target->findBone(name);
        if (index >= 0) footIndices.push_back(index);
      }
      if (!footIndices.empty()) {
        // Root-relative sampling (phase 45): subtract the root bone's
        // horizontal position so a traveling clip measures residual slide
        // at matched body speed, wrap-safely (foot and root wrap together
        // at the loop point). Static-root clips measure identically to
        // the absolute method used before.
        i32 rootIndex = -1;
        for (usize i = 0; i < target->bones.size(); ++i) {
          if (target->bones[i].parent == kNoParentBone) {
            rootIndex = static_cast<i32>(i);
            break;
          }
        }
        const i32 samples = options.footSlideSamples;
        std::vector<std::vector<Vec3>> footPath(footIndices.size());
        f64 minFootY = 1e300;
        std::vector<Transform3D> pose;
        std::vector<Mat4> world;
        for (i32 s = 0; s < samples; ++s) {
          const f64 t = clip.duration * static_cast<f64>(s) / static_cast<f64>(samples - 1);
          samplePose(*target, bound, t, pose);
          computeWorldMatrices(*target, pose, world);
          Vec3 rootPos{0.0, 0.0, 0.0};
          if (rootIndex >= 0) {
            const Mat4& rm = world[static_cast<usize>(rootIndex)];
            rootPos = Vec3{rm.at(3, 0), rm.at(3, 1), rm.at(3, 2)};
          }
          for (usize f = 0; f < footIndices.size(); ++f) {
            const Mat4& m = world[static_cast<usize>(footIndices[f])];
            const Vec3 pos{m.at(3, 0) - rootPos.x, m.at(3, 1), m.at(3, 2) - rootPos.z};
            footPath[f].push_back(pos);
            minFootY = std::min(minFootY, pos.y);
          }
        }
        const f64 dt = clip.duration / static_cast<f64>(samples - 1);
        f64 slideSum = 0.0;
        usize slideCount = 0U;
        for (usize f = 0; f < footIndices.size(); ++f) {
          for (i32 s = 1; s < samples; ++s) {
            const Vec3& prev = footPath[f][static_cast<usize>(s - 1)];
            const Vec3& cur = footPath[f][static_cast<usize>(s)];
            const bool contacting =
                prev.y <= minFootY + options.footContactBand || cur.y <= minFootY + options.footContactBand;
            if (!contacting || dt <= 0.0) continue;
            const f64 vx = (cur.x - prev.x) / dt;
            const f64 vz = (cur.z - prev.z) / dt;
            const f64 speed = std::sqrt(vx * vx + vz * vz);
            report.maxFootSlideSpeed = std::max(report.maxFootSlideSpeed, speed);
            slideSum += speed;
            ++slideCount;
          }
        }
        if (slideCount > 0U) {
          report.footSlideMeasured = true;
          report.meanFootSlideSpeed = slideSum / static_cast<f64>(slideCount);
        } else {
          addIssue(report.issues, ValidationSeverity::Warning, "foot_slide_unmeasured",
                   "no foot ever reaches the contact band in clip '" + clip.name +
                       "'; refusing to invent a slide number for a clip that never plants a foot",
                   "", "");
        }
      }
    }
  }
  return report;
}

// --- Deformation -------------------------------------------------------------

DeformationReport measureDeformation(const MeshData& bindPose, const MeshData& posed) {
  DeformationReport report;
  if (bindPose.positions.empty() || posed.positions.size() != bindPose.positions.size() ||
      bindPose.indices.size() != posed.indices.size() || bindPose.indices.size() % 3U != 0U) {
    return report;
  }
  // Unique edges from the shared topology.
  std::set<std::pair<u32, u32>> edges;
  for (usize i = 0; i < bindPose.indices.size(); i += 3U) {
    const u32 tri[3] = {bindPose.indices[i], bindPose.indices[i + 1U], bindPose.indices[i + 2U]};
    for (u32 e = 0; e < 3U; ++e) {
      u32 a = tri[e];
      u32 b = tri[(e + 1U) % 3U];
      if (a > b) std::swap(a, b);
      edges.insert({a, b});
    }
  }
  f64 stretchSum = 0.0;
  f64 minStretch = 1e300;
  bool any = false;
  for (const auto& edge : edges) {
    const f64 bindLength = (bindPose.positions[edge.second] - bindPose.positions[edge.first]).length();
    if (bindLength < 1e-12) continue;  // degenerate in bind: no stretch meaning
    const f64 posedLength = (posed.positions[edge.second] - posed.positions[edge.first]).length();
    const f64 stretch = posedLength / bindLength;
    if (!std::isfinite(stretch)) continue;
    any = true;
    stretchSum += stretch;
    if (stretch > report.maxStretch) {
      report.maxStretch = stretch;
      report.worstEdgeA = edge.first;
      report.worstEdgeB = edge.second;
    }
    minStretch = std::min(minStretch, stretch);
  }
  if (!any) return report;
  report.valid = true;
  report.edges = edges.size();
  report.meanStretch = stretchSum / static_cast<f64>(edges.size());
  report.maxCompression = minStretch;
  return report;
}

RootMotionInfo measureRootMotion(const AnimationClip& clip, const Skeleton& skeleton) {
  RootMotionInfo info;
  info.duration = clip.duration;
  for (usize i = 0; i < skeleton.bones.size(); ++i) {
    if (skeleton.bones[i].parent == kNoParentBone) {
      info.rootBone = static_cast<i32>(i);
      break;
    }
  }
  if (info.rootBone < 0) return info;
  const BoneTrack* track = nullptr;
  for (const BoneTrack& candidate : clip.tracks) {
    if (candidate.bone == info.rootBone) {
      track = &candidate;
      break;
    }
  }
  if (track == nullptr || track->keys.empty()) return info;
  info.hasRootTrack = true;

  const Vec3 start = sampleTrack(*track, 0.0).position;
  const Vec3 end = sampleTrack(*track, clip.duration).position;
  info.displacement = end - start;
  const f64 horiz = std::sqrt(info.displacement.x * info.displacement.x +
                              info.displacement.z * info.displacement.z);
  info.averageSpeedXZ = clip.duration > 0.0 ? horiz / clip.duration : 0.0;
  info.loopingTravel = clip.loop && horiz > 1e-6;

  // Peak instantaneous horizontal speed + vertical bob range over uniform
  // samples of the track itself (no loop wrap: within [0, duration] the
  // authored keys are the motion). 64 steps keep this O(1) for runtime use.
  constexpr i32 kSamples = 64;
  f64 minY = start.y, maxY = start.y;
  Vec3 prev = start;
  for (i32 s = 1; s <= kSamples; ++s) {
    const f64 t = clip.duration * static_cast<f64>(s) / static_cast<f64>(kSamples);
    const Vec3 pos = sampleTrack(*track, t).position;
    minY = std::min(minY, pos.y);
    maxY = std::max(maxY, pos.y);
    if (clip.duration > 0.0) {
      const f64 stepDt = clip.duration / static_cast<f64>(kSamples);
      const f64 vx = (pos.x - prev.x) / stepDt;
      const f64 vz = (pos.z - prev.z) / stepDt;
      info.maxSpeedXZ = std::max(info.maxSpeedXZ, std::sqrt(vx * vx + vz * vz));
    }
    prev = pos;
  }
  info.verticalRange = maxY - minY;
  return info;
}

}  // namespace assets
}  // namespace kimia
