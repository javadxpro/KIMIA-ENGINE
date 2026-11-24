#pragma once

#include <kimia/Audio.h>
#include <kimia/GraphicsTypes.h>
#include <kimia/Image.h>
#include <kimia/Mesh.h>
#include <kimia/Skeleton.h>

#include <optional>
#include <string>
#include <vector>

namespace kimia {
namespace assets {

enum class AssetType { Mesh, Image, Audio };

// Case-insensitive extension detection. Returns nullopt for unknown types.
// `.mtl` is auxiliary (read through its OBJ); `.blend` is documented as an
// export path, not a loadable format.
std::optional<AssetType> detectType(const std::string& path);

// --- Meshes: .obj (+ .mtl) / .fbx ---
struct MeshLoadResult {
  MeshData mesh;
  std::string sourceFormat;  // "obj" | "fbx"
};

std::optional<MeshLoadResult> loadMesh(const std::string& path, std::string& error);

// Loads every mesh in the FBX scene (FBX files can contain several).
std::optional<std::vector<MeshData>> loadFBXAll(const std::string& path, std::string& error);

// A mesh together with its materials: the combined mesh, the material table
// (OBJ MTL / FBX materials) and one sub-mesh per material group. When an
// image is placed on an object, its MaterialData entry is what gets created
// or updated. Sub-meshes are empty when the file defines no materials.
struct MeshAsset {
  MeshData mesh;
  std::vector<MaterialData> materials;
  std::vector<MeshData> subMeshes;
};

// OBJ + MTL: parses `newmtl` / `Kd` / `map_Kd` (texture paths are resolved
// against the MTL file's directory) and splits `usemtl` runs into sub-meshes.
std::optional<MeshAsset> loadOBJAsset(const std::string& path, std::string& error);

// FBX: extracts material names, diffuse colors and diffuse textures. Embedded
// texture data is written next to the FBX file as `<base>_<material>.png`.
std::optional<MeshAsset> loadFBXAsset(const std::string& path, std::string& error);

// Whichever of the two the extension calls for. Callers that just want
// "the model and its materials" should not have to care about the format.
std::optional<MeshAsset> loadMeshAsset(const std::string& path, std::string& error);

// True when a model's materials say enough to draw it as separate tinted
// pieces (one draw call per `usemtl` run) instead of one entity-coloured
// object. A file with no material table at all, or with sub-meshes that carry
// no material name, is not worth splitting.
//
// The rule lives here, once, because two callers must agree on it: the
// editor, which decides whether a file has a material view at all, and the
// frame's draw-list builder, which decides whether to use it. A disagreement
// shows up as a model that draws in a different number of pieces depending on
// which of the two asked first.
bool splitsByMaterial(const MeshAsset& asset);

// --- Skeletons and animation (stage 25) ---
//
// Loads all skinned mesh parts in an FBX plus their shared skeleton and every
// animation stack in the file. An FBX with no skin deformer is not an
// error here — it simply has no skeleton — so callers should check
// `skinned.skeleton.isEmpty()`.
// Each group indexes the emitted (not control-point) vertices of bindMesh.
// Skinning preserves that topology, so the same groups partition any pose.
struct SkinnedMaterialGroup {
  std::string materialName;
  std::vector<u32> vertices;
};

struct SkinnedAsset {
  SkinnedMesh skinned;
  std::vector<SkinnedMaterialGroup> materialGroups;
  std::vector<AnimationClip> clips;

  bool hasSkeleton() const { return !skinned.skeleton.isEmpty(); }
  bool hasAnimation() const { return !clips.empty(); }
};

std::optional<SkinnedAsset> loadFBXSkinned(const std::string& path, std::string& error);
// Split a posed mesh without losing faces or skinning data. False leaves out
// empty when groups/topology are incompatible; caller can draw the whole pose.
bool splitSkinnedMaterialGroups(const MeshData& pose, const std::vector<SkinnedMaterialGroup>& groups,
                                std::vector<MeshData>& out);

// --- Images: .png / .jpg / .jpeg ---
std::optional<Image> loadImage(const std::string& path, std::string& error);

// --- Audio: .wav / .mp3 / .ogg (Vorbis) / .flac ---
std::optional<AudioBuffer> loadAudio(const std::string& path, std::string& error);

}  // namespace assets
}  // namespace kimia
