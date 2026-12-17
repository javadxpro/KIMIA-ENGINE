// KIMIA Engine — Text character/animation formats (فرمت‌های متنی کاراکتر و انیمیشن)
//
// Two NEW, additive text formats. They do not replace or modify any existing
// engine format, the FBX importer (ufbx path) or the kimia_assets CLI:
//
//   .kchar — a character: skeleton, bind mesh (positions/normals/UVs/indices),
//            per-vertex skin weights, materials, and optional references to a
//            hair file and texture assets.
//   .kanim — an animation clip with TWO profiles:
//              profile kimia — targets a KIMIA skeleton (kchar skeletons and
//                              the engine's procedural figure rigs).
//              profile fbx   — targets an FBX skeleton as the engine's
//                              importer surfaces it (bone NAMES must match);
//                              units/handedness/upaxis headers are REQUIRED
//                              because FBX sources vary.
//
// Both files are UTF-8 text, `\n` lines, `#` comments to end of line,
// whitespace-separated tokens. They are DATA: a loader never executes code,
// never follows paths outside its policy, and is transactional (a failed load
// leaves the output untouched and reports why).
//
// ============================== KCHAR v1 ==================================
//
//   kchar 1
//   name hero                    # optional, identifier-safe
//   units meters                 # meters | centimeters   (required)
//   handedness right             # right | left           (required)
//   upaxis y                     # y | z                  (required)
//
//   skeleton                     # optional (rigid characters may omit)
//   bone <name> <parent> px py pz qx qy qz qw sx sy sz
//   ...                          # parent < own index; roots use -1
//   end
//
//   mesh <name> <vertexCount> <triangleCount>
//   material <materialName>      # optional ("" = none)
//   v px py pz                   # exactly vertexCount, in order
//   n nx ny nz                   # exactly vertexCount, in order
//   t u v                        # OPTIONAL, but exactly vertexCount if present
//   i a b c                      # exactly triangleCount, indices in range
//   ...                          # winding: counter-clockwise, right-handed
//   end
//
//   skin <meshName>              # optional; exactly one per skinned mesh,
//                                #   the mesh must be defined above it
//   <vertexIndex> (<boneIndex> <weight>){1,4}   # exactly vertexCount lines
//   ...                          # weights finite, >= 0, sum to 1 (±1e-6)
//   end
//
//   material <name>
//   albedo r g b                 # 0..1, optional (default 1 1 1)
//   albedo_texture <relpath>     # optional; POLICY below
//   end
//
//   hair <relpath> <boneName>    # optional single line; reserved for the
//                                # strand-hair phase, validated but not loaded
//
//   x-anything ...               # extension sections: skipped, preserved on
//                                # round-trip only through save-from-asset
//
// ============================== KANIM v1 ==================================
//
//   kanim 1
//   profile kimia                # kimia | fbx               (required)
//   name walk                    # optional
//   units meters                 # required for profile fbx, optional (default
//   handedness right             #   meters/right/y) for profile kimia
//   upaxis y
//   duration 1.0                 # seconds, > 0 (0 allowed only for a clip
//                                #   with a single key per track)
//   loop true                    # true | false (default true)
//
//   track <boneName>
//   key <time> px py pz qx qy qz qw sx sy sz
//   ...                          # times in seconds, strictly increasing
//   end
//
//   event <name> <time> [label]  # optional timed markers; descriptive DATA
//                                #   only — never executed
//
//   retarget                     # optional editable mapping (profile fbx)
//   map <clipBoneName> <targetBoneName>
//   ...                          # applied before name lookup when binding
//   end
//
// ============================ Conventions =================================
//
// * Units: metres by default (`units` states the file's unit; binding to the
//   engine does NOT rescale — write data in the target's units). Rotation is
//   quaternion `qx qy qz qw` (vector first, scalar last — the engine's Quat
//   layout), unit length within 1e-3 (the loader normalizes; this is the one
//   documented numeric normalization, alongside nothing else).
// * Handedness/axes describe the data; the engine consumes transforms as-is.
// * Transforms in tracks are LOCAL, relative to the parent bone (root tracks
//   are relative to the character origin). Root motion lives inside the root
//   bone track — there is no separate extraction channel in v1.
// * Interpolation (engine `sampleTrack`): position/scale linear, rotation
//   slerp (shortest arc). Outside the key range the end keys hold
//   (`clipTime` wraps looping clips and holds one-shot clips at the end).
// * Bones without a track keep their rest pose (`samplePose` semantics).
//
// =========================== Loader policy ================================
//
// * Limits: file ≤ 64 MiB; line ≤ 4096 chars; ≤ 1024 bones; ≤ 64 meshes;
//   ≤ 1,048,576 vertices and triangles per mesh; ≤ 256 materials; ≤ 1024
//   tracks; ≤ 1,048,576 keys per track; ≤ 1024 events and retarget rows.
// * All numbers must be finite. Out-of-range counts/indices, duplicate
//   names, unsorted or duplicate key times, wrong block sizes, unknown
//   keywords (outside `x-` sections) and versions > 1 are ERRORS.
// * Names match [A-Za-z0-9_.-]+ (no spaces, no path separators).
// * Texture/hair paths: forward-slash relative paths only; rejected if they
//   are absolute, contain `..`, backslashes, drive colons, or control chars.
//   Loading a kchar does NOT read texture pixels; `CharacterLoadOptions::
//   requireTextureFiles` additionally checks existence under `assetRoot`.
//   Textures are raster images consumed by the engine's image loader (PNG
//   with the engine's color policy). SVG is 2D vector artwork only and is
//   never accepted as a mesh or texture replacement in these formats.
// * Unknown `x-` sections/lines are skipped (forward compatibility); the
//   v1 writer does not preserve them (documented: round-trip of a parsed
//   file re-emits canonical v1 only).
// * Round-trip: `writeCharacterText`/`writeAnimationText` use %.17g floats,
//   so parse(write(x)) is bit-exact for every f64 field.
#pragma once

#include <kimia/GraphicsTypes.h>
#include <kimia/Skeleton.h>
#include <kimia/Types.h>

#include <string>
#include <vector>

namespace kimia {
namespace assets {

enum class CharacterUnits { Meters, Centimeters };
enum class CharacterHandedness { Right, Left };
enum class CharacterUpAxis { Y, Z };

struct CharacterHeader {
  std::string name;
  CharacterUnits units = CharacterUnits::Meters;
  CharacterHandedness handedness = CharacterHandedness::Right;
  CharacterUpAxis upAxis = CharacterUpAxis::Y;
};

// One renderable part of the character (body, skin, clothing, ...). `skins`
// is empty for a rigid/static part; otherwise it has one entry per vertex.
struct CharacterPart {
  std::string name;
  MeshData mesh;
  std::vector<VertexSkin> skins;
};

struct CharacterAsset {
  CharacterHeader header;
  Skeleton skeleton;                 // one rig shared by all parts
  std::vector<CharacterPart> parts;
  std::vector<MaterialData> materials;
  std::string hairFile;              // "" = none (validated, not loaded)
  std::string hairBone;
};

struct CharacterLoadOptions {
  // When true, every albedo_texture path must exist under assetRoot.
  bool requireTextureFiles = false;
  std::string assetRoot;
};

bool parseCharacterText(const std::string& text, CharacterAsset& out,
                        std::string& error,
                        const CharacterLoadOptions& options = CharacterLoadOptions{});
std::string writeCharacterText(const CharacterAsset& asset);
bool loadCharacterFile(const std::string& path, CharacterAsset& out,
                       std::string& error,
                       const CharacterLoadOptions& options = CharacterLoadOptions{});
bool saveCharacterFile(const std::string& path, const CharacterAsset& asset,
                       std::string& error);

enum class KanimProfile { Kimia, Fbx };

struct KanimEvent {
  std::string name;
  f64 time = 0.0;
  std::string label;                 // "" = none
};

struct KanimRetargetEntry {
  std::string from;
  std::string to;
};

// Named track: the clip references bones by NAME; `bindKanimToSkeleton`
// resolves names (through the retarget map) to Skeleton indices.
struct KanimNamedTrack {
  std::string bone;
  std::vector<BoneKey> keys;         // strictly increasing time, >= 1
};

struct KanimClip {
  CharacterHeader header;
  KanimProfile profile = KanimProfile::Kimia;
  std::string name;
  f64 duration = 0.0;                // seconds
  bool loop = true;
  std::vector<KanimNamedTrack> tracks;
  std::vector<KanimEvent> events;
  std::vector<KanimRetargetEntry> retarget;
};

struct KanimLoadOptions {
  // Reserved; v1 parses text only and reads no external files.
};

bool parseAnimationText(const std::string& text, KanimClip& out, std::string& error);
std::string writeAnimationText(const KanimClip& clip);
bool loadAnimationFile(const std::string& path, KanimClip& out, std::string& error);
bool saveAnimationFile(const std::string& path, const KanimClip& clip,
                       std::string& error);

// Binds a named-track clip to a concrete skeleton: applies the retarget map,
// resolves every track's bone name (Skeleton::findBone), and produces the
// engine AnimationClip that samplePose consumes. Tracks whose bone does not
// exist in the target are reported in `report.unmatched` and dropped (the
// skeleton's rest pose covers those bones). Transactional on failure.
struct KanimApplyReport {
  usize matchedTracks = 0;
  std::vector<std::string> unmatchedTracks;
};
bool bindKanimToSkeleton(const KanimClip& clip, const Skeleton& target,
                         AnimationClip& out, KanimApplyReport& report,
                         std::string& error);

// The reverse bridge: turns an engine AnimationClip (e.g. a clip loaded from
// FBX by loadFBXSkinned) into named kanim tracks against its skeleton, for
// writing profile fbx or profile kimia text.
bool animateToKanim(const AnimationClip& clip, const Skeleton& skeleton,
                    KanimProfile profile, const CharacterHeader& header,
                    KanimClip& out, std::string& error);

}  // namespace assets
}  // namespace kimia
