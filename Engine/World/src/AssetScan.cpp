#include <kimia/AssetPipeline.h>
#include <kimia/AssetScan.h>
#include <kimia/TextFormat.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace kimia {
namespace assetscan {

namespace {

bool endsWith(const std::string& text, const std::string& tail) {
  return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

bool contains(const std::string& text, const std::string& word) {
  return text.find(word) != std::string::npos;
}

void measure(ScannedAsset& asset, const MeshData& mesh) {
  asset.vertexCount = mesh.vertexCount();
  asset.triangleCount = mesh.triangleCount();
  asset.hasUvs = !mesh.uvs.empty();
  if (mesh.positions.empty()) return;

  asset.boundsMin = mesh.positions.front();
  asset.boundsMax = mesh.positions.front();
  for (const Vec3& point : mesh.positions) {
    asset.boundsMin.x = std::min(asset.boundsMin.x, point.x);
    asset.boundsMin.y = std::min(asset.boundsMin.y, point.y);
    asset.boundsMin.z = std::min(asset.boundsMin.z, point.z);
    asset.boundsMax.x = std::max(asset.boundsMax.x, point.x);
    asset.boundsMax.y = std::max(asset.boundsMax.y, point.y);
    asset.boundsMax.z = std::max(asset.boundsMax.z, point.z);
  }
}

std::string triggerForClip(const std::string& clip) {
  const std::string name = asciiLowered(clip);
  if (contains(name, "idle") || contains(name, "stand")) return "idle";
  if (contains(name, "walk") || contains(name, "backward") || contains(name, "strafe")) return "walk";
  if (contains(name, "jog") || contains(name, "run") || contains(name, "sprint")) return "run";
  if (contains(name, "kick") || contains(name, "shoot") || contains(name, "penalty")) return "shoot";
  if (contains(name, "pass")) return "pass";
  if (contains(name, "tackle")) return "tackle";
  if (contains(name, "save") || contains(name, "dive") || contains(name, "catch")) return "save";
  if (contains(name, "victory") || contains(name, "celebrat")) return "victory";
  if (contains(name, "defeat") || contains(name, "fall")) return "defeat";
  return std::string();
}

u32 humanoidLandmarks(const ScannedAsset& asset) {
  u32 found = 0U;
  bool hips = false;
  bool spine = false;
  bool head = false;
  bool arm = false;
  bool leg = false;
  bool hand = false;
  bool foot = false;
  for (const std::string& bone : asset.boneNames) {
    const std::string name = asciiLowered(bone);
    hips = hips || contains(name, "hip");
    spine = spine || contains(name, "spine") || contains(name, "chest");
    head = head || contains(name, "head");
    arm = arm || contains(name, "arm") || contains(name, "shoulder");
    leg = leg || contains(name, "leg") || contains(name, "thigh");
    hand = hand || contains(name, "hand");
    foot = foot || contains(name, "foot");
  }
  found += hips ? 1U : 0U;
  found += spine ? 1U : 0U;
  found += head ? 1U : 0U;
  found += arm ? 1U : 0U;
  found += leg ? 1U : 0U;
  found += hand ? 1U : 0U;
  found += foot ? 1U : 0U;
  return found;
}

std::string normalizedBone(const std::string& source) {
  std::string name = asciiLowered(source);
  if (contains(name, "mixamorig")) {
    const std::size_t prefix = name.find("mixamorig");
    if (prefix == 0U) {
      std::size_t at = 9U;
      while (at < name.size() && (std::isdigit(static_cast<unsigned char>(name[at])) || name[at] == '_')) ++at;
      if (at < name.size() && (name[at] == ':' || name[at] == '|')) ++at;
      name.erase(0U, at);
    }
  } else {
    const std::size_t separator = name.find_last_of(":|");
    if (separator != std::string::npos) name.erase(0U, separator + 1U);
  }
  return name;
}

u32 sharedBones(const ScannedAsset& first, const ScannedAsset& second) {
  u32 shared = 0U;
  for (const std::string& firstBone : first.boneNames) {
    const std::string normalizedFirst = normalizedBone(firstBone);
    if (normalizedFirst.empty()) continue;
    const bool found = std::any_of(second.boneNames.begin(), second.boneNames.end(),
                                   [&normalizedFirst](const std::string& secondBone) {
                                     return normalizedBone(secondBone) == normalizedFirst;
                                   });
    if (found) ++shared;
  }
  return shared;
}

void suggestCompatibleAnimations(std::vector<ScannedAsset>& found) {
  for (ScannedAsset& character : found) {
    if (!character.hasSkinnedMesh) continue;
    character.suggestedAnimations.clear();
    for (const ScannedAsset& animation : found) {
      if (!animation.hasSkeleton || animation.hasSkinnedMesh || animation.clips.empty()) continue;
      const u32 shared = sharedBones(character, animation);
      const u32 denominator = std::min(character.boneCount, animation.boneCount);
      if (shared == 0U || denominator == 0U) continue;
      const u32 coverage = std::min<u32>(100U, (shared * 100U) / denominator);
      // A single shared bone is technically retargetable in KIMIA but too
      // weak for an automatic proposal. Keep candidates only with evidence
      // across at least 40% of the smaller rig.
      if (coverage < 40U) continue;
      for (const std::string& clip : animation.clips) {
        const std::string trigger = triggerForClip(clip);
        if (trigger.empty()) continue;
        AnimationSuggestion suggestion;
        suggestion.trigger = trigger;
        suggestion.file = animation.file;
        suggestion.clip = clip;
        suggestion.confidence = std::min<u32>(99U, 50U + coverage / 2U);
        const auto current = std::find_if(character.suggestedAnimations.begin(),
                                          character.suggestedAnimations.end(),
                                          [&trigger](const AnimationSuggestion& item) {
                                            return item.trigger == trigger;
                                          });
        if (current == character.suggestedAnimations.end()) {
          character.suggestedAnimations.push_back(std::move(suggestion));
        } else if (suggestion.confidence > current->confidence ||
                   (suggestion.confidence == current->confidence &&
                    (suggestion.file < current->file ||
                     (suggestion.file == current->file && suggestion.clip < current->clip)))) {
          *current = std::move(suggestion);
        }
      }
    }
    std::sort(character.suggestedAnimations.begin(), character.suggestedAnimations.end(),
              [](const AnimationSuggestion& a, const AnimationSuggestion& b) {
                if (a.trigger != b.trigger) return a.trigger < b.trigger;
                if (a.file != b.file) return a.file < b.file;
                return a.clip < b.clip;
              });
    for (const AnimationSuggestion& suggestion : character.suggestedAnimations) {
      if (std::find(character.suggestedTriggers.begin(), character.suggestedTriggers.end(),
                    suggestion.trigger) == character.suggestedTriggers.end()) {
        character.suggestedTriggers.push_back(suggestion.trigger);
      }
    }
    if (!character.suggestedAnimations.empty()) {
      character.reasons.push_back("found " + std::to_string(character.suggestedAnimations.size()) +
                                  " retargetable gameplay clip(s) by skeleton overlap");
    } else {
      character.reasons.push_back("no animation clip passed the skeleton compatibility threshold");
    }
  }
}

void advise(ScannedAsset& asset) {
  const std::string name = asciiLowered(asset.file);
  asset.suggestedTriggers.clear();
  for (const std::string& clip : asset.clips) {
    const std::string trigger = triggerForClip(clip);
    if (!trigger.empty() && std::find(asset.suggestedTriggers.begin(), asset.suggestedTriggers.end(), trigger) ==
                                asset.suggestedTriggers.end()) {
      asset.suggestedTriggers.push_back(trigger);
    }
  }

  if (asset.hasSkeleton && !asset.hasSkinnedMesh && !asset.clips.empty()) {
    asset.suggestedRole = "animation";
    asset.confidence = 88U;
    asset.reasons.push_back("contains a skeleton and animation clips but no skinned mesh");
    if (!asset.suggestedTriggers.empty()) {
      asset.confidence = std::min<u32>(100U, asset.confidence + 8U);
      asset.reasons.push_back("clip names match gameplay actions: " +
                              [&asset]() {
                                std::string joined;
                                for (const std::string& trigger : asset.suggestedTriggers) {
                                  if (!joined.empty()) joined += ", ";
                                  joined += trigger;
                                }
                                return joined;
                              }());
    }
    return;
  }

  if (asset.hasSkinnedMesh) {
    asset.suggestedRole = "character";
    asset.confidence = 68U;
    asset.reasons.push_back("contains both a skinned mesh and a skeleton");
    if (asset.boneCount >= 15U && asset.boneCount <= 256U) {
      asset.confidence += 12U;
      asset.reasons.push_back("bone count is in the usual humanoid range");
    } else {
      asset.reasons.push_back("unusual bone count; inspect the rig before applying it");
    }
    const u32 landmarks = humanoidLandmarks(asset);
    if (landmarks >= 5U) {
      asset.confidence += 15U;
      asset.reasons.push_back("recognised " + std::to_string(landmarks) + " humanoid bone landmarks");
    } else {
      asset.reasons.push_back("few standard humanoid bone names; retargeting may need review");
    }
    if (asset.triangleCount > 0U && asset.triangleCount <= 10000U) {
      asset.confidence += 5U;
      asset.reasons.push_back("mesh is within the light-demo triangle budget");
    } else if (asset.triangleCount > 10000U) {
      asset.reasons.push_back("mesh exceeds the 10,000-triangle demo budget; simplify before shipping");
    }
    asset.confidence = std::min<u32>(asset.confidence, 100U);
    return;
  }

  if (asset.vertexCount == 0U) return;
  if (contains(name, "goal") || contains(name, "net")) {
    asset.suggestedRole = "goal";
    asset.confidence = 91U;
    asset.reasons.push_back("filename identifies a goal/net prop");
  } else if (contains(name, "ball")) {
    asset.suggestedRole = "ball";
    asset.confidence = 91U;
    asset.reasons.push_back("filename identifies a ball asset");
  } else {
    asset.suggestedRole = "prop";
    asset.confidence = 64U;
    asset.reasons.push_back("static, readable triangle mesh; likely a world prop");
  }
  if (asset.triangleCount <= 3000U) {
    asset.confidence = std::min<u32>(100U, asset.confidence + 7U);
    asset.reasons.push_back("mesh is within the light-demo prop budget");
  } else {
    asset.reasons.push_back("mesh exceeds the 3,000-triangle prop budget");
  }
}

// Lists one folder into `found`, descending into subfolders: an animation
// pack arrives as actions/, dances/, goalkeeper/... and the editor must see
// all of it, not just the top level. `file` stays relative to the scanned
// root ("actions/Dribble.fbx"), `path` is the whole thing.
void scanInto(const std::string& root, const std::string& folder, std::vector<ScannedAsset>& found) {
  namespace fs = std::filesystem;
  std::error_code error;
  const fs::path rootPath = fs::weakly_canonical(fs::path(root), error);
  if (error) return;
  error.clear();
  const fs::path folderPath = fs::weakly_canonical(fs::path(folder), error);
  if (error) return;
  // Do not follow symlinks: an imported pack must not escape its root or
  // recurse through a symlink cycle while a deep scan is running.
  fs::directory_iterator iterator(folderPath, fs::directory_options::skip_permission_denied, error);
  if (error) return;  // a missing or inaccessible folder is empty, not a crash

  const fs::directory_iterator end;
  for (; iterator != end; iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    const fs::directory_entry& entry = *iterator;
    std::error_code entryError;
    const fs::file_status linkStatus = entry.symlink_status(entryError);
    if (entryError || fs::is_symlink(linkStatus)) continue;
    if (entry.is_directory(entryError)) {
      scanInto(root, entry.path().string(), found);
      continue;
    }
    if (entryError || !entry.is_regular_file(entryError)) continue;

    const std::string name = entry.path().filename().string();
    const AssetKind kind = kindOfFile(name);
    // Anything the engine cannot use is left out: showing a list full of
    // .txt and .zip would make the useful entries harder to find.
    if (kind == AssetKind::Unknown) continue;

    ScannedAsset asset;
    const fs::path wholePath = entry.path();
    std::error_code relativeError;
    fs::path relativePath = fs::relative(wholePath, rootPath, relativeError);
    if (relativeError || relativePath.empty()) relativePath = wholePath.filename();
    asset.file = relativePath.generic_string();
    asset.path = wholePath.generic_string();
    asset.kind = kind;
    std::error_code sizeError;
    asset.bytes = static_cast<u64>(entry.file_size(sizeError));
    if (sizeError) asset.bytes = 0U;
    found.push_back(std::move(asset));
  }
}

}  // namespace

const char* assetKindName(AssetKind kind) {
  switch (kind) {
    case AssetKind::Model: return "model";
    case AssetKind::Texture: return "texture";
    case AssetKind::Sound: return "sound";
    case AssetKind::Unknown: break;
  }
  return "unknown";
}

AssetKind kindOfFile(const std::string& file) {
  const std::string name = asciiLowered(file);
  if (endsWith(name, ".fbx") || endsWith(name, ".obj")) return AssetKind::Model;
  if (endsWith(name, ".png") || endsWith(name, ".jpg") || endsWith(name, ".jpeg")) return AssetKind::Texture;
  if (endsWith(name, ".wav") || endsWith(name, ".mp3") || endsWith(name, ".ogg") || endsWith(name, ".flac")) {
    return AssetKind::Sound;
  }
  return AssetKind::Unknown;
}

std::vector<ScannedAsset> scan(const std::string& folder, bool deep) {
  std::vector<ScannedAsset> found;
  scanInto(folder, folder, found);

  // Sorted so the list does not shuffle between scans: a person picking
  // the third item should get the same file next time.
  std::sort(found.begin(), found.end(),
            [](const ScannedAsset& a, const ScannedAsset& b) { return a.file < b.file; });

  if (!deep) return found;

  // The slow part: inspect models once to collect measurable evidence. We do
  // not infer from filenames alone except as a low-confidence role hint.
  for (ScannedAsset& asset : found) {
    if (asset.kind != AssetKind::Model) continue;
    std::string error;
    const auto skinned = assets::loadFBXSkinned(asset.path, error);
    if (skinned.has_value()) {
      asset.hasSkeleton = skinned->hasSkeleton();
      asset.boneCount = static_cast<u32>(skinned->skinned.skeleton.boneCount());
      for (const Bone& bone : skinned->skinned.skeleton.bones) asset.boneNames.push_back(bone.name);
      asset.hasSkinnedMesh = !skinned->skinned.bindMesh.positions.empty() &&
                             skinned->skinned.skins.size() == skinned->skinned.bindMesh.positions.size();
      if (!skinned->skinned.bindMesh.positions.empty()) measure(asset, skinned->skinned.bindMesh);
      for (const AnimationClip& clip : skinned->clips) {
        // A clip with no name cannot be picked from a list, so it is
        // given its position instead of being dropped.
        asset.clips.push_back(clip.name.empty() ? ("clip " + std::to_string(asset.clips.size() + 1U))
                                                : clip.name);
      }
      if (!asset.hasSkinnedMesh && !asset.clips.empty()) {
        asset.note = "animation rig only; pair with a compatible skinned model";
      }
      advise(asset);
      continue;
    }

    // No skeleton is normal for an OBJ/FBX prop. Use the ordinary mesh loader
    // after the skeletal loader declines it; no FBX material extraction or
    // embedded-texture writes are triggered by an inventory scan.
    std::string meshError;
    const auto mesh = assets::loadMesh(asset.path, meshError);
    if (mesh.has_value()) {
      measure(asset, mesh->mesh);
      advise(asset);
    } else {
      asset.note = meshError.empty() ? (error.empty() ? "cannot read this file" : error) : meshError;
    }
  }
  suggestCompatibleAnimations(found);
  return found;
}

}  // namespace assetscan
}  // namespace kimia
