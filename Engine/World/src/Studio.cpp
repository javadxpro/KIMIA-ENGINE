#include <kimia/Architecture.h>
#include <kimia/AssetPipeline.h>
#include <kimia/AssetScan.h>
#include <kimia/MathUtils.h>
#include <kimia/Studio.h>
#include <kimia/TextFormat.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <sstream>
#include <limits>

namespace kimia {

// Defined by the build (cmake/EmbedFile.cmake over Engine/World/web/editor.html).
namespace embedded {
extern const unsigned char kEditorHtmlData[];
extern const std::size_t kEditorHtmlSize;
extern const unsigned char kArchitectureHtmlData[];
extern const std::size_t kArchitectureHtmlSize;
}  // namespace embedded

namespace studio {

namespace {

// --- Tiny JSON writing ---
// The engine only ever emits objects, arrays, strings and numbers, so a
// full JSON library would be a dependency bought for nothing. String
// escaping is Core's escapeJsonString, shared with the web server.

std::string quoted(const std::string& text) { return "\"" + escapeJsonString(text) + "\""; }

std::string number(f64 value) {
  std::ostringstream stream;
  stream.precision(6);
  stream << std::fixed << value;
  return stream.str();
}

std::string vec3Json(const Vec3& v) {
  return "[" + number(v.x) + "," + number(v.y) + "," + number(v.z) + "]";
}

std::string stringsJson(const std::vector<std::string>& values) {
  std::string out = "[";
  for (usize i = 0; i < values.size(); ++i) {
    if (i > 0U) out += ",";
    out += quoted(values[i]);
  }
  return out + "]";
}

std::string animationSuggestionsJson(const std::vector<assetscan::AnimationSuggestion>& values) {
  std::string out = "[";
  for (usize i = 0; i < values.size(); ++i) {
    const assetscan::AnimationSuggestion& value = values[i];
    if (i > 0U) out += ",";
    out += "{\"trigger\":" + quoted(value.trigger);
    out += ",\"file\":" + quoted(value.file);
    out += ",\"clip\":" + quoted(value.clip);
    out += ",\"confidence\":" + std::to_string(value.confidence) + "}";
  }
  return out + "]";
}

std::string errorJson(const std::string& why) { return "{\"ok\":false,\"error\":" + quoted(why) + "}"; }
std::string okJson() { return "{\"ok\":true}"; }
std::string okJson(const std::string& field, const std::string& value) {
  return "{\"ok\":true," + quoted(field) + ":" + quoted(value) + "}";
}

// --- Parameter helpers ---
// A missing or malformed parameter falls back rather than failing: a UI
// that forgets a field should get a sensible object, not an error page.

std::string param(const std::map<std::string, std::string>& params, const std::string& key,
                  const std::string& fallback = std::string()) {
  const auto found = params.find(key);
  return found == params.end() ? fallback : found->second;
}

f64 numberParam(const std::map<std::string, std::string>& params, const std::string& key, f64 fallback) {
  const auto found = params.find(key);
  if (found == params.end() || found->second.empty()) return fallback;
  try {
    const f64 value = std::stod(found->second);
    // std::stod happily reads "inf" and "nan". Neither is a number the world
    // can hold (a NaN position poisons the physics and is saved as "nan",
    // which the loader drops), so they are malformed like any other junk.
    return std::isfinite(value) ? value : fallback;
  } catch (...) {
    return fallback;
  }
}

// A whole-number parameter (an index, a count), read as a number and clamped
// into [lo, hi] BEFORE the cast: converting an out-of-range double to an
// integer is undefined behaviour, and "index=1e30" is one GET away.
f64 wholeParam(const std::map<std::string, std::string>& params, const std::string& key, f64 fallback, f64 lo,
               f64 hi) {
  return std::floor(clamp(numberParam(params, key, fallback), lo, hi));
}

// A rule index: anything that is not a real rule number (negative, huge,
// missing) becomes an index no book has, so the editor answers "no such
// rule" instead of casting a nonsense double.
usize indexParam(const std::map<std::string, std::string>& params, const std::string& key) {
  const f64 value = wholeParam(params, key, -1.0, -1.0, 1e9);
  return value < 0.0 ? static_cast<usize>(-1) : static_cast<usize>(value);
}

// Architecture operations must not silently replace malformed dimensions with
// defaults: that could create an unintended object in a user's project.
bool strictNumber(const std::map<std::string, std::string>& params, const std::string& key, f64& out) {
  const auto found = params.find(key);
  if (found == params.end() || found->second.empty()) return false;
  try {
    std::size_t consumed = 0;
    const f64 parsed = std::stod(found->second, &consumed);
    if (consumed != found->second.size() || !std::isfinite(parsed)) return false;
    out = parsed;
    return true;
  } catch (...) {
    return false;
  }
}

bool architectureLevelExists(const WorldEditor& editor,const std::string& id) {
  if (id.empty()) return true;
  for (const auto& level:editor.architectureLevels()) if (level.id==id) return true;
  return false;
}

std::string createArchitectureParts(WorldEditor& editor,const std::vector<architecture::Part>& parts,
                                    const std::string& level) {
  if (!architectureLevelExists(editor,level)) return errorJson("level not found");
  architecture::Assembly made;std::string error;const std::string previousSelection=editor.selectedName();
  if (!architecture::createAssembly(editor,parts,made,error)) return errorJson(error);
  if (!level.empty() && !editor.assignArchitectureLevel(level,made.names,error)) {
    for (const auto& name:made.names) editor.deleteEntity(name);
    editor.selectEntity(previousSelection);
    return errorJson(error);
  }
  return "{\"ok\":true,\"name\":" + quoted(made.names.back()) + ",\"names\":" + stringsJson(made.names) +
         ",\"group\":" + quoted(made.group) + "}";
}

bool flagParam(const std::map<std::string, std::string>& params, const std::string& key, bool fallback) {
  const auto found = params.find(key);
  if (found == params.end()) return fallback;
  return found->second == "1" || found->second == "true" || found->second == "on";
}

const char* bodyKindText(BodyKind kind) {
  switch (kind) {
    case BodyKind::Static: return "static";
    case BodyKind::Dynamic: return "dynamic";
    case BodyKind::Sphere: return "sphere";
    case BodyKind::None: break;
  }
  return "none";
}

BodyKind bodyKindFrom(const std::string& text) {
  if (text == "static") return BodyKind::Static;
  if (text == "dynamic") return BodyKind::Dynamic;
  if (text == "sphere") return BodyKind::Sphere;
  return BodyKind::None;
}

// How big the thing actually is in the world, in meters. For a built-in
// shape that is just its scale; for an imported model it is the file's
// own size multiplied by the transform.
f64 entitySpan(AssetManager& assets, const EntityData& entity) {
  const Vec3& s = entity.transform.scale;
  f64 largest = std::max(std::abs(s.x), std::max(std::abs(s.y), std::abs(s.z)));
  if (entity.meshFile.empty()) return largest;
  // The manager's parse, not a private one: measuring a model the frame is
  // about to draw must not read the file a second time.
  const assets::MeshAsset* loaded = assets.meshAsset(entity.meshFile);
  const MeshData* mesh = loaded != nullptr ? &loaded->mesh : nullptr;
  // A bare rig (an animation-only FBX) has no vertices; its rest-pose
  // joints measure it instead.
  std::vector<Vec3> rigJoints;
  if (mesh == nullptr || mesh->positions.empty()) {
    const assets::SkinnedAsset* rigged = assets.skinned(entity.meshFile);
    if (rigged != nullptr && !rigged->skinned.skeleton.isEmpty()) {
      rigJoints = restJointPositions(rigged->skinned.skeleton);
    }
  }
  const bool bareRig = !rigJoints.empty();
  if (!bareRig && (mesh == nullptr || mesh->positions.empty())) return largest;
  const std::vector<Vec3>& points = bareRig ? rigJoints : mesh->positions;
  Vec3 lo = points[0];
  Vec3 hi = lo;
  for (const Vec3& p : points) {
    lo.x = std::min(lo.x, p.x);
    lo.y = std::min(lo.y, p.y);
    lo.z = std::min(lo.z, p.z);
    hi.x = std::max(hi.x, p.x);
    hi.y = std::max(hi.y, p.y);
    hi.z = std::max(hi.z, p.z);
  }
  const f64 raw = std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z));
  return raw * largest;
}

// One object's full Dossier, as the panel shows it.
std::string dossierJson(AssetManager& assets, const EntityData& entity, const Vec3& rotationDegrees) {
  std::string out = "{";
  out += "\"name\":" + quoted(entity.name);
  out += ",\"mesh\":" + quoted(entity.meshFile);
  out += ",\"position\":" + vec3Json(entity.transform.position);
  out += ",\"rotation\":" + vec3Json(rotationDegrees);
  out += ",\"scale\":" + vec3Json(entity.transform.scale);
  // A raw scale multiplier is meaningless for an imported model: after
  // bring-in auto-fits the file, "3" means three times the original, not
  // three units across. The Bench shows this measured size instead.
  out += ",\"span\":" + number(entitySpan(assets, entity));
  out += ",\"color\":" + vec3Json(entity.color);
  out += ",\"roughness\":" + number(entity.roughness);
  out += ",\"metallic\":" + number(entity.metallic);
  out += ",\"labels\":" + stringsJson(entity.tags);

  out += ",\"body\":";
  if (entity.body.has_value()) {
    const BodyComponent& body = *entity.body;
    out += "{\"kind\":" + quoted(bodyKindText(body.kind));
    out += ",\"mass\":" + number(body.mass);
    out += ",\"density\":" + number(body.density);
    out += ",\"friction\":" + number(body.friction);
    out += ",\"bounce\":" + number(body.restitution);
    out += ",\"radius\":" + number(body.radius) + "}";
  } else {
    out += "null";
  }

  out += ",\"motor\":";
  if (entity.motor.has_value()) {
    const CharacterMotorComponent& motor = *entity.motor;
    out += "{\"speed\":" + number(motor.maxSpeed);
    out += ",\"accel\":" + number(motor.acceleration);
    out += ",\"air\":" + number(motor.airControl);
    out += ",\"jump\":" + number(motor.jumpSpeed);
    out += ",\"turn\":" + number(motor.turnRate) + "}";
  } else {
    out += "null";
  }

  out += ",\"motions\":[";
  for (usize i = 0; i < entity.animations.size(); ++i) {
    const AnimationComponent& clip = entity.animations[i];
    if (i > 0U) out += ",";
    out += "{\"clip\":" + quoted(clip.clip);
    out += ",\"wiring\":" + quoted(clip.trigger);
    out += ",\"loop\":" + std::string(clip.loop ? "true" : "false");
    out += ",\"speed\":" + number(clip.speed) + "}";
  }
  out += "]";

  // The character's own bones, so the Bench can list and drag them.
  out += ",\"bones\":[";
  for (usize i = 0; i < entity.rig.size(); ++i) {
    const RigBone& bone = entity.rig[i];
    if (i > 0U) out += ",";
    out += "{\"name\":" + quoted(bone.name);
    out += ",\"parent\":" + quoted(bone.parent);
    out += ",\"from\":" + vec3Json(bone.from);
    out += ",\"to\":" + vec3Json(bone.to);
    out += ",\"thickness\":" + number(bone.thickness);
    out += ",\"swing\":" + number(bone.swing) + "}";
  }
  out += "]";

  out += ",\"noises\":[";
  for (usize i = 0; i < entity.sounds.size(); ++i) {
    const SoundComponent& sound = entity.sounds[i];
    if (i > 0U) out += ",";
    out += "{\"sound\":" + quoted(sound.sound);
    out += ",\"wiring\":" + quoted(sound.trigger);
    out += ",\"volume\":" + number(sound.volume) + "}";
  }
  out += "]";
  return out + "}";
}

// A name the browser may touch on disk: bare, no folders, no tricks.
bool plainFileName(const std::string& name) {
  if (name.empty() || name.size() > 255U) return false;
  if (name == "." || name == "..") return false;
  for (const char c : name) {
    if (c == '/' || c == '\\' || c == '\0') return false;
  }
  return true;
}

namespace {

// How many players are still picking themselves up. The page draws it as a
// number next to the switch, because "contact is on" means nothing until you
// can see it bite.
usize staggeredPlayers(const WorldEditor& editor) {
  usize staggering = 0U;
  for (const u32 id : editor.characterIds()) {
    if (editor.characterStaggered(id)) ++staggering;
  }
  return staggering;
}

}  // namespace

// A path the browser may touch UNDER the import folder: "actions/Kick.fbx"
// is fine, but every segment must be plain, so "..", absolute paths and
// backslashes never reach the filesystem. The editor joins it onto the
// import folder itself.
bool safeAssetPath(const std::string& path) {
  if (path.empty() || path.size() > 1024U) return false;
  if (path.front() == '/' || path.front() == '\\') return false;
  usize begin = 0U;
  for (;;) {
    const usize slash = path.find('/', begin);
    const std::string part = path.substr(begin, slash == std::string::npos ? slash : slash - begin);
    if (!plainFileName(part)) return false;
    if (slash == std::string::npos) return true;
    begin = slash + 1U;
  }
}

bool fileExists(const std::string& path) {
  if (std::FILE* found = std::fopen(path.c_str(), "rb")) {
    std::fclose(found);
    return true;
  }
  return false;
}

}  // namespace


// --- The agent walker: what a remote pilot sees ---------------------------
//
// One JSON document an outside agent (a script, an AI, a test) can steer
// by: where its body is, which way it faces, how fast it really moves,
// and the nearest named things with their distance and the bearing to
// turn to face them. Bearing uses the aim convention (0 = straight
// ahead, positive = to the walker's left), so "turn by bearingDeg" is a
// complete instruction. Live bodies (the ball, the crates) report their
// physics positions; everything else reports where it was placed.
static std::string agentObservationJson(WorldEditor& editor, f64 radius, i32 nearCount) {
  const AgentWalker& walker = editor.agentWalker();
  const Vec3 pos = editor.playerPosition();
  const f64 toDeg = 180.0 / kPi;
  std::string out = "{\"ok\":true,\"playing\":" + std::string(editor.playing() ? "true" : "false");
  out += ",\"paused\":" + std::string(editor.paused() ? "true" : "false");
  out += ",\"world\":" + quoted(editor.profile().title);
  out += ",\"agentActive\":" + std::string(walker.active() ? "true" : "false");
  out += ",\"cameraMode\":" + quoted(agentCameraModeName(walker.cameraMode()));
  out += ",\"position\":" + vec3Json(pos);
  out += ",\"yawDeg\":" + number(walker.yaw() * toDeg);
  out += ",\"pitchDeg\":" + number(walker.pitch() * toDeg);
  out += ",\"aimYawDeg\":" + number(editor.aimYaw() * toDeg);
  out += ",\"forwardInput\":" + number(walker.forwardInput());
  out += ",\"strafeInput\":" + number(walker.strafeInput());
  out += ",\"sprint\":" + std::string(walker.sprintHeld() ? "true" : "false");
  out += ",\"speed\":" + number(editor.squadSpeed(kPrimaryCharacter));
  out += ",\"pace\":" + number(editor.playerPace());
  out += ",\"onGround\":" + std::string(editor.physicsCharacterOnGround() ? "true" : "false");
  out += ",\"gait\":" + quoted(WorldEditor::gaitStateName(editor.gaitState(editor.localCharacter())));
  out += ",\"bounds\":{\"halfWidth\":" + number(editor.world().halfWidth()) +
         ",\"halfLength\":" + number(editor.world().halfLength()) + "}";
  out += ",\"near\":[";
  if (nearCount > 0 && editor.hasWorld()) {
    struct NearItem {
      std::string name;
      f64 dist;
      f64 bearingDeg;
      Vec3 at;
    };
    std::vector<NearItem> items;
    const f64 limit = std::clamp(radius, 0.0, 1000.0);
    for (const std::string& name : editor.entityNames()) {
      if (name == "Player") continue;  // the walker's own rest transform, not a sight
      const EntityData* entity = editor.entity(name);
      if (entity == nullptr) continue;
      Vec3 at = entity->transform.position;
      if (name == "Ball") {
        at = editor.ballPosition();
      } else if (objectKindForName(name) == ObjectKind::Crate) {
        at = editor.cratePosition(name);
      }
      const f64 dx = at.x - pos.x;
      const f64 dz = at.z - pos.z;
      const f64 dist = std::sqrt(dx * dx + dz * dz);
      if (dist > limit) continue;
      f64 bearing = 0.0;
      if (dist > 1e-6) {
        bearing = AgentWalker::wrapAngle(std::atan2(-dx, -dz) - walker.yaw()) * toDeg;
      }
      items.push_back(NearItem{name, dist, bearing, at});
    }
    std::sort(items.begin(), items.end(),
              [](const NearItem& a, const NearItem& b) { return a.dist < b.dist; });
    const usize shown =
        std::min<usize>(static_cast<usize>(std::clamp(nearCount, 0, 50)), items.size());
    for (usize i = 0; i < shown; ++i) {
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(items[i].name);
      out += ",\"dist\":" + number(items[i].dist);
      out += ",\"bearingDeg\":" + number(items[i].bearingDeg);
      out += ",\"position\":" + vec3Json(items[i].at) + "}";
    }
  }
  return out + "]}";
}

static std::string handleApiImpl(WorldEditor& editor, const std::string& path,
                                 const std::map<std::string, std::string>& params, bool networkRequested) {
  // --- Reading the world ---

  // The Rack: everything in the world, with just enough per row to draw a
  // list without a second request each.
  if (path == "/api/rack") {
    if (!editor.hasWorld()) return "{\"ok\":true,\"world\":null,\"items\":[]}";
    std::string out = "{\"ok\":true,\"world\":" + quoted(editor.profile().title);
    out += ",\"game\":" + quoted(editor.profile().name);
    out += ",\"labels\":" + stringsJson(editor.allTags());
    out += ",\"items\":[";
    const std::vector<std::string> names = editor.entityNames();
    for (usize i = 0; i < names.size(); ++i) {
      const EntityData* entity = editor.entity(names[i]);
      if (entity == nullptr) continue;
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(entity->name);
      out += ",\"body\":" + quoted(entity->body.has_value() ? bodyKindText(entity->body->kind) : "");
      out += ",\"labels\":" + std::to_string(entity->tags.size());
      out += ",\"motions\":" + std::to_string(entity->animations.size());
      out += ",\"noises\":" + std::to_string(entity->sounds.size());
      std::string levelId;
      const std::string prefix="architecture_level_";
      for (const auto& tag:entity->tags) if (tag.rfind(prefix,0U)==0U) {levelId=tag.substr(prefix.size());break;}
      out += ",\"level\":" + quoted(levelId);
      out += ",\"imported\":" + std::string(entity->meshFile.empty() ? "false" : "true") + "}";
    }
    return out + "]}";
  }

  // One object's Dossier.
  if (path == "/api/dossier") {
    const EntityData* entity = editor.entity(param(params, "name"));
    if (entity == nullptr) return errorJson("no such object");
    return "{\"ok\":true,\"dossier\":" +
           dossierJson(editor.assetManager(), *entity, editor.entityEulerDegrees(entity->name)) + "}";
  }

  // Everything carrying a label — the point of labels is addressing a
  // GROUP, so the Bench has to be able to show that group.
  if (path == "/api/labelled") {
    return "{\"ok\":true,\"items\":" + stringsJson(editor.entitiesWithTag(param(params, "label"))) + "}";
  }

  // --- The game's own interface ---

  if (path == "/api/panels") {
    std::string out = "{\"ok\":true,\"panels\":[";
    const HudLayout& hud = editor.hud();
    for (usize i = 0; i < hud.panels.size(); ++i) {
      const Panel& panel = hud.panels[i];
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(panel.name);
      out += ",\"kind\":" + quoted(panelKindName(panel.kind));
      out += ",\"visible\":" + std::string(panel.visible ? "true" : "false");
      out += ",\"x\":" + number(panel.x) + ",\"y\":" + number(panel.y);
      out += ",\"w\":" + number(panel.width) + ",\"h\":" + number(panel.height);
      out += ",\"text\":" + quoted(panel.text);
      out += ",\"variable\":" + quoted(panel.variable);
      out += ",\"maximum\":" + number(panel.maximum);
      out += ",\"event\":" + quoted(panel.event);
      out += ",\"color\":" + vec3Json(panel.color);
      out += ",\"background\":" + vec3Json(panel.background);
      out += ",\"opacity\":" + number(panel.opacity);
      out += ",\"scale\":" + std::to_string(panel.scale) + "}";
    }
    return out + "]}";
  }

  // Add or move a panel. "Set" rather than "add" because dragging one in
  // the editor calls this over and over with the same name.
  if (path == "/api/set-panel") {
    Panel panel;
    panel.name = param(params, "panel");
    if (panel.name.empty()) return errorJson("a panel needs a name");
    if (!panelKindFromName(param(params, "kind", "label"), panel.kind)) panel.kind = PanelKind::Label;
    panel.visible = flagParam(params, "visible", true);
    panel.x = numberParam(params, "x", 0.02);
    panel.y = numberParam(params, "y", 0.02);
    panel.width = numberParam(params, "w", 0.3);
    panel.height = numberParam(params, "h", 0.06);
    panel.text = param(params, "text");
    panel.variable = param(params, "variable");
    panel.maximum = numberParam(params, "maximum", 100.0);
    panel.event = param(params, "event");
    panel.color =
        Vec3{numberParam(params, "r", 0.9), numberParam(params, "g", 0.9), numberParam(params, "b", 0.95)};
    panel.background = Vec3{numberParam(params, "br", 0.1), numberParam(params, "bg", 0.12),
                            numberParam(params, "bb", 0.15)};
    panel.opacity = numberParam(params, "opacity", 0.75);
    panel.scale = static_cast<i32>(wholeParam(params, "scale", 2.0, 1.0, 16.0));
    if (!editor.setPanel(panel)) return errorJson("could not set that panel");
    return okJson();
  }

  if (path == "/api/drop-panel") {
    if (!editor.removePanel(param(params, "panel"))) return errorJson("no such panel");
    return okJson();
  }

  // Press a button by name, to check the wiring without playing.
  if (path == "/api/press") {
    const Panel* panel = editor.hud().find(param(params, "panel"));
    if (panel == nullptr) return errorJson("no such panel");
    if (panel->kind != PanelKind::Button) return errorJson("that panel is not a button");
    const std::string hit = editor.pressHudAt(1000, 1000, (panel->x + panel->width * 0.5) * 1000.0,
                                              (panel->y + panel->height * 0.5) * 1000.0);
    if (hit.empty()) return errorJson("the press missed");
    return okJson("pressed", hit);
  }

  // --- The asset folder: what the user dropped in ---

  // Lists the folder and, when asked, looks inside each model to find
  // its skeleton and clips. Deep is opt-in because opening every FBX is
  // slow enough to notice on a phone.
  if (path == "/api/assets") {
    const bool deep = flagParam(params, "deep", false);
    const std::vector<assetscan::ScannedAsset> found =
        assetscan::scan(param(params, "folder", editor.importDirectory()), deep);
    std::string out = "{\"ok\":true,\"deep\":" + std::string(deep ? "true" : "false");
    out += ",\"assets\":[";
    for (usize i = 0; i < found.size(); ++i) {
      const assetscan::ScannedAsset& asset = found[i];
      if (i > 0U) out += ",";
      out += "{\"file\":" + quoted(asset.file);
      // The browser must never save or echo the server's absolute path. The
      // relative asset name is stable in a .kimia world and in a package.
      out += ",\"path\":" + quoted(asset.file);
      out += ",\"kind\":" + quoted(assetscan::assetKindName(asset.kind));
      out += ",\"bytes\":" + std::to_string(asset.bytes);
      out += ",\"skeleton\":" + std::string(asset.hasSkeleton ? "true" : "false");
      out += ",\"skinnedMesh\":" + std::string(asset.hasSkinnedMesh ? "true" : "false");
      out += ",\"bones\":" + std::to_string(asset.boneCount);
      out += ",\"vertices\":" + std::to_string(asset.vertexCount);
      out += ",\"triangles\":" + std::to_string(asset.triangleCount);
      out += ",\"uvs\":" + std::string(asset.hasUvs ? "true" : "false");
      out += ",\"bounds\":[" + number(asset.boundsMax.x - asset.boundsMin.x) + "," +
             number(asset.boundsMax.y - asset.boundsMin.y) + "," +
             number(asset.boundsMax.z - asset.boundsMin.z) + "]";
      out += ",\"clips\":" + stringsJson(asset.clips);
      out += ",\"suggestedRole\":" + quoted(asset.suggestedRole);
      out += ",\"confidence\":" + std::to_string(asset.confidence);
      out += ",\"reasons\":" + stringsJson(asset.reasons);
      out += ",\"suggestedTriggers\":" + stringsJson(asset.suggestedTriggers);
      out += ",\"suggestedAnimations\":" + animationSuggestionsJson(asset.suggestedAnimations);
      out += ",\"note\":" + quoted(asset.note) + "}";
    }
    return out + "]}";
  }

  // Explainable, local-only character setup: a deep scan proposes a role and
  // compatible Mixamo clips; only `apply=1` mutates the selected entity.
  if (path == "/api/model/setup") {
    const std::string file = param(params, "file");
    const std::string target = param(params, "target", "Player");
    if (file.empty() || target.empty()) return errorJson("choose a character model and target entity");
    const std::vector<assetscan::ScannedAsset> found = assetscan::scan(editor.importDirectory(), true);
    const auto candidate = std::find_if(found.begin(), found.end(), [&file](const assetscan::ScannedAsset& asset) {
      return asset.file == file && asset.kind == assetscan::AssetKind::Model;
    });
    if (candidate == found.end()) return errorJson("model not found in the configured import folder");
    if (candidate->suggestedRole != "character" || candidate->confidence < 70U) {
      return errorJson("the model did not score as a reliable skinned character");
    }

    std::vector<AnimationComponent> bindings;
    std::vector<assetscan::AnimationSuggestion> selectedSuggestions;
    for (const assetscan::AnimationSuggestion& suggestion : candidate->suggestedAnimations) {
      if (suggestion.confidence < 70U) continue;
      selectedSuggestions.push_back(suggestion);
      AnimationComponent binding;
      binding.trigger = suggestion.trigger;
      binding.clip = suggestion.clip;
      binding.clipFile = suggestion.file;
      binding.loop = suggestion.trigger == "idle" || suggestion.trigger == "walk" ||
                     suggestion.trigger == "run" || suggestion.trigger == "sprint";
      bindings.push_back(std::move(binding));
    }
    const bool hasIdle = std::any_of(bindings.begin(), bindings.end(), [](const AnimationComponent& clip) {
      return clip.trigger == "idle";
    });
    const bool hasLocomotion = std::any_of(bindings.begin(), bindings.end(), [](const AnimationComponent& clip) {
      return clip.trigger == "walk" || clip.trigger == "run";
    });
    if (!hasIdle || !hasLocomotion) {
      return errorJson("could not find compatible idle and walk/run clips for this skeleton");
    }

    const bool apply = param(params, "apply") == "1";
    if (apply) {
      std::string error;
      if (!editor.autoConfigureCharacterModel(target, file, bindings, error)) return errorJson(error);
    }
    std::string out = "{\"ok\":true,\"applied\":" + std::string(apply ? "true" : "false");
    out += ",\"target\":" + quoted(target) + ",\"model\":" + quoted(file);
    out += ",\"fitHeight\":1.650000,\"confidence\":" + std::to_string(candidate->confidence);
    out += ",\"reasons\":" + stringsJson(candidate->reasons);
    out += ",\"animations\":" + animationSuggestionsJson(selectedSuggestions) + "}";
    return out;
  }

  if (path == "/api/model/setup/undo") {
    return editor.undoAutoModelSetup() ? okJson() : errorJson("no untouched automatic model setup to undo");
  }

  // Paint an image from the folder onto an object.
  if (path == "/api/skin") {
    const std::string name = param(params, "name");
    const std::string image = param(params, "image");
    if (image.empty()) {
      if (!editor.clearEntityTexture(name)) return errorJson("nothing to remove");
      return okJson();
    }
    if (!editor.setEntityTexture(name, image)) return errorJson("could not use that image");
    return okJson();
  }

  // --- Controls: one action, many ways to do it ---

  if (path == "/api/controls") {
    const InputMap& map = editor.input();
    std::string out = "{\"ok\":true,\"stick\":" + std::string(map.showStick ? "true" : "false");
    out += ",\"controls\":[";
    for (usize i = 0; i < map.controls.size(); ++i) {
      const Control& control = map.controls[i];
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(control.name);
      out += ",\"label\":" + quoted(control.spot.label);
      out += ",\"x\":" + number(control.spot.x) + ",\"y\":" + number(control.spot.y);
      out += ",\"size\":" + number(control.spot.size);
      out += ",\"clipFile\":" + quoted(control.clipFile);
      out += ",\"clip\":" + quoted(control.clip);
      out += ",\"target\":" + quoted(control.target);
      out += ",\"sound\":" + quoted(control.sound);
      out += ",\"bindings\":[";
      for (usize b = 0; b < control.bindings.size(); ++b) {
        if (b > 0U) out += ",";
        out += "{\"source\":" + quoted(sourceName(control.bindings[b].source));
        out += ",\"code\":" + quoted(control.bindings[b].code) + "}";
      }
      out += "]}";
    }
    return out + "]}";
  }

  // Add or edit a control, with its bindings in one go: "jump" is the
  // space key AND an on-screen button AND the pad's A, all at once.
  if (path == "/api/set-control") {
    Control control;
    control.name = param(params, "control");
    if (control.name.empty()) return errorJson("a control needs a name");
    control.spot.label = param(params, "label", control.name);
    control.spot.x = numberParam(params, "x", 0.85);
    control.spot.y = numberParam(params, "y", 0.8);
    control.spot.size = numberParam(params, "size", 0.12);
    control.clipFile = param(params, "clipfile");
    control.clip = param(params, "clip");
    control.target = param(params, "target");
    control.sound = param(params, "sound");

    const std::string key = param(params, "key");
    if (!key.empty()) {
      Binding binding;
      binding.source = Source::Key;
      binding.code = key;
      control.bindings.push_back(binding);
    }
    if (flagParam(params, "touch", false)) {
      Binding binding;
      binding.source = Source::Touch;
      binding.code = control.name;
      control.bindings.push_back(binding);
    }
    const std::string pad = param(params, "pad");
    if (!pad.empty()) {
      Binding binding;
      binding.source = Source::Pad;
      binding.code = pad;
      control.bindings.push_back(binding);
    }
    if (!editor.setControl(control)) return errorJson("could not set that control");
    return okJson();
  }

  if (path == "/api/drop-control") {
    if (!editor.removeControl(param(params, "control"))) return errorJson("no such control");
    return okJson();
  }
  if (path == "/api/stick") {
    editor.setShowStick(flagParam(params, "on", true));
    return okJson();
  }
  // Fire a control from the Bench to check its clip and sound.
  if (path == "/api/do") {
    if (!editor.fireControl(param(params, "control"))) return errorJson("no such control");
    const std::string& warning = editor.lastAnimationError();
    if (warning.empty()) return okJson();
    return "{\"ok\":true,\"warning\":" + quoted(warning) + "}";
  }

  // --- Particles ---

  if (path == "/api/effects") {
    std::string out = "{\"ok\":true,\"live\":" + std::to_string(editor.particles().count());
    out += ",\"effects\":[";
    const EmitterBook& book = editor.emitters();
    for (usize i = 0; i < book.emitters.size(); ++i) {
      const Emitter& emitter = book.emitters[i];
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(emitter.name);
      out += ",\"count\":" + std::to_string(emitter.count);
      out += ",\"life\":" + number(emitter.life);
      out += ",\"speed\":" + number(emitter.speed);
      out += ",\"spread\":" + number(emitter.spread);
      out += ",\"gravity\":" + number(emitter.gravity);
      out += ",\"size\":" + number(emitter.size);
      out += ",\"from\":" + vec3Json(emitter.colorStart);
      out += ",\"to\":" + vec3Json(emitter.colorEnd) + "}";
    }
    return out + "]}";
  }

  if (path == "/api/set-effect") {
    Emitter emitter;
    emitter.name = param(params, "effect");
    if (emitter.name.empty()) return errorJson("an effect needs a name");
    emitter.count = static_cast<u32>(wholeParam(params, "count", 24.0, 0.0, 100000.0));
    emitter.life = numberParam(params, "life", 0.8);
    emitter.speed = numberParam(params, "speed", 3.0);
    emitter.spread = numberParam(params, "spread", 1.0);
    emitter.direction =
        Vec3{numberParam(params, "dx", 0.0), numberParam(params, "dy", 1.0), numberParam(params, "dz", 0.0)};
    emitter.gravity = numberParam(params, "gravity", -4.0);
    emitter.size = numberParam(params, "size", 0.12);
    emitter.shrink = numberParam(params, "shrink", 1.0);
    emitter.colorStart =
        Vec3{numberParam(params, "r", 1.0), numberParam(params, "g", 0.75), numberParam(params, "b", 0.2)};
    emitter.colorEnd =
        Vec3{numberParam(params, "r2", 0.5), numberParam(params, "g2", 0.1), numberParam(params, "b2", 0.0)};
    emitter.drag = numberParam(params, "drag", 0.0);
    if (!editor.setEmitter(emitter)) return errorJson("could not set that effect");
    return okJson();
  }

  if (path == "/api/drop-effect") {
    if (!editor.removeEmitter(param(params, "effect"))) return errorJson("no such effect");
    return okJson();
  }

  // Fire one from the Bench, to see it without playing the game.
  if (path == "/api/fire-effect") {
    const Vec3 at{numberParam(params, "x", 0.0), numberParam(params, "y", 1.0),
                  numberParam(params, "z", 0.0)};
    if (!editor.playEffect(param(params, "effect"), at)) return errorJson("no such effect");
    return "{\"ok\":true,\"live\":" + std::to_string(editor.particles().count()) + "}";
  }

  // --- Publishing: handing the game to somebody else ---
  if (path == "/api/publish") {
    std::string error;
    const std::string folder = editor.publish(param(params, "folder", "published"), error);
    if (folder.empty()) return errorJson(error.empty() ? "could not publish" : error);
    return okJson("folder", folder);
  }

  // --- Blueprints and stages ---

  if (path == "/api/library") {
    std::string out = "{\"ok\":true,\"blueprints\":" + stringsJson(editor.blueprintNames());
    out += ",\"stages\":" + stringsJson(editor.stageNames());
    out += ",\"stage\":" + quoted(editor.currentStage());
    return out + "}";
  }
  // Save the selected object as a reusable blueprint.
  if (path == "/api/keep") {
    const std::string as = param(params, "as", param(params, "name"));
    if (!editor.keepBlueprint(param(params, "name"), as)) return errorJson("no such object");
    return okJson("name", as);
  }
  if (path == "/api/forget") {
    if (!editor.forgetBlueprint(param(params, "blueprint"))) return errorJson("no such blueprint");
    return okJson();
  }
  // Stamp one into the scene — the whole point of saving it.
  if (path == "/api/stamp") {
    const Vec3 at{numberParam(params, "x", 0.0), numberParam(params, "y", 0.0),
                  numberParam(params, "z", 0.0)};
    const std::string name = editor.stampBlueprint(param(params, "blueprint"), at);
    if (name.empty()) return errorJson("no such blueprint");
    return okJson("name", name);
  }
  if (path == "/api/add-stage") {
    if (!editor.addStage(param(params, "stage"))) return errorJson("that stage already exists");
    return okJson();
  }
  if (path == "/api/go-stage") {
    if (!editor.goToStage(param(params, "stage"))) return errorJson("no such stage");
    return okJson("stage", editor.currentStage());
  }
  if (path == "/api/drop-stage") {
    if (!editor.removeStage(param(params, "stage"))) {
      return errorJson("cannot remove the stage you are on");
    }
    return okJson();
  }

  // Architecture tools operate on the real KIMIA world, not browser-only
  // geometry. All numeric inputs are strict and validated before creation.
  if (path == "/api/architecture/point") {
    f64 x = 0.0, y = 0.0, elevation = 0.0, grid = 0.0;
    if (!strictNumber(params, "x", x) || !strictNumber(params, "y", y) ||
        !strictNumber(params, "elevation", elevation) || !strictNumber(params, "grid", grid) || grid < 0.0)
      return errorJson("invalid viewport point");
    const pick::Viewport& view = editor.viewport();
    if (view.width <= 0 || view.height <= 0 || x < 0.0 || y < 0.0 || x >= view.width || y >= view.height)
      return errorJson("point outside viewport");
    Vec3 point;
    if (!pick::pixelOnPlane(view, x, y, elevation, point)) return errorJson("point misses drawing plane");
    point = pick::snapTo(point, grid);
    if (!isFinite(point)) return errorJson("point outside numerical range");
    return "{\"ok\":true,\"point\":" + vec3Json(point) + "}";
  }
  if (path == "/api/architecture/levels") {
    std::string out="{\"ok\":true,\"levels\":[";
    const auto& levels=editor.architectureLevels();
    for (usize i=0;i<levels.size();++i) {
      if (i) out+=",";
      std::ostringstream elevation;
      elevation.precision(std::numeric_limits<f64>::max_digits10);
      elevation << levels[i].elevation;
      out+="{\"id\":"+quoted(levels[i].id)+",\"name\":"+quoted(levels[i].name)+
           ",\"elevation\":"+elevation.str()+"}";
    }
    return out+"]}";
  }
  if (path == "/api/architecture/level/create" || path == "/api/architecture/level/update") {
    f64 elevation=0;std::string id=param(params,"id"),error;
    if (!strictNumber(params,"elevation",elevation)) return errorJson("invalid level elevation");
    const bool ok=path=="/api/architecture/level/create"
        ?editor.createArchitectureLevel(param(params,"name"),elevation,id,error)
        :editor.updateArchitectureLevel(id,param(params,"name"),elevation,error);
    return ok?okJson("id",id):errorJson(error);
  }
  if (path == "/api/architecture/level/delete") {
    std::string error;
    if (!editor.deleteArchitectureLevel(param(params,"id"),error)) return errorJson(error);
    return okJson();
  }
  if (path == "/api/architecture/level/assign") {
    f64 count=0;
    if (!strictNumber(params,"count",count) || count<1 || count>128 || std::floor(count)!=count)
      return errorJson("choose between 1 and 128 objects per operation");
    std::vector<std::string> names;
    for (int i=0;i<static_cast<int>(count);++i) names.push_back(param(params,"name"+std::to_string(i)));
    std::string error;
    if (!editor.assignArchitectureLevel(param(params,"id"),names,error)) return errorJson(error);
    return "{\"ok\":true,\"names\":"+stringsJson(names)+"}";
  }
  if (path == "/api/architecture/cut-opening") {
    f64 width=0,height=0,sill=0,offset=0;
    if (!strictNumber(params,"openingWidth",width) || !strictNumber(params,"openingHeight",height) ||
        !strictNumber(params,"sill",sill) || !strictNumber(params,"offset",offset))
      return errorJson("invalid opening parameters");
    architecture::Assembly made;std::string error;
    if (!architecture::cutOpening(editor,param(params,"name"),width,height,sill,offset,made,error))
      return errorJson(error);
    return "{\"ok\":true,\"name\":"+quoted(made.names.back())+",\"group\":"+quoted(made.group)+
           ",\"names\":"+stringsJson(made.names)+"}";
  }
  if (path == "/api/architecture/group-create") {
    f64 count=0;
    if (!strictNumber(params,"count",count) || count<2 || count>128 || std::floor(count)!=count)
      return errorJson("choose between 2 and 128 objects per group");
    std::vector<std::string> names;
    for (int i=0;i<static_cast<int>(count);++i) names.push_back(param(params,"name"+std::to_string(i)));
    std::string group,error;
    if (!architecture::groupEntities(editor,names,group,error)) return errorJson(error);
    return "{\"ok\":true,\"group\":"+quoted(group)+",\"names\":"+stringsJson(names)+"}";
  }
  if (path == "/api/architecture/group-ungroup") {
    std::vector<std::string> names;std::string error;
    if (!architecture::ungroupEntities(editor,param(params,"group"),names,error)) return errorJson(error);
    return "{\"ok\":true,\"names\":"+stringsJson(names)+"}";
  }
  if (path == "/api/architecture/group" || path == "/api/architecture/group-move" ||
      path == "/api/architecture/group-delete") {
    if (!editor.hasWorld() || editor.playing()) return errorJson("open an editable world first");
    const std::string group=param(params,"group");
    if (group.rfind("architecture_group_",0)!=0U || group.size()>256U)
      return errorJson("invalid architecture group");
    std::vector<std::string> names;
    std::map<std::string,usize> nameCounts;
    editor.world().scene.forEach([&](EntityHandle, const EntityData& entity) {
      ++nameCounts[entity.name];
      if (entity.hasTag(group)) names.push_back(entity.name);
    });
    if (names.empty()) return errorJson("group not found");
    for (const auto& name : names) {
      if (name.empty() || nameCounts[name]!=1U || name=="Ground" || name=="Player" || name=="Ball")
        return errorJson("group contains a protected or ambiguous name");
    }
    if (path == "/api/architecture/group")
      return "{\"ok\":true,\"names\":" + stringsJson(names) + "}";
    if (path == "/api/architecture/group-delete") {
      for (const auto& name : names) editor.deleteEntity(name);
      return "{\"ok\":true,\"names\":" + stringsJson(names) + "}";
    }
    f64 dx=0,dy=0,dz=0;
    if (!strictNumber(params,"dx",dx) || !strictNumber(params,"dy",dy) || !strictNumber(params,"dz",dz))
      return errorJson("invalid group movement");
    std::vector<Vec3> positions, scales;
    for (const auto& name : names) {
      const EntityData* entity=editor.entity(name);
      positions.push_back(entity->transform.position);
      scales.push_back(entity->transform.scale);
      if (!isFinite(positions.back()+Vec3{dx,dy,dz})) return errorJson("group movement exceeds numerical range");
    }
    for (usize i=0; i<names.size(); ++i) {
      if (!editor.setEntityTransform(names[i],positions[i]+Vec3{dx,dy,dz},scales[i])) {
        for (usize j=0; j<i; ++j) editor.setEntityTransform(names[j],positions[j],scales[j]);
        return errorJson("could not move group");
      }
    }
    return "{\"ok\":true,\"names\":" + stringsJson(names) + "}";
  }
  if (path == "/api/architecture/curve" || path == "/api/architecture/stairs") {
    if (!editor.hasWorld() || editor.playing()) return errorJson("open an editable world first");
    const bool curve=path == "/api/architecture/curve";
    f64 x1=0, z1=0, x2=0, z2=0, base=0, height=0, width=0, count=0, cx=0, cz=0;
    if (!strictNumber(params,"x1",x1) || !strictNumber(params,"z1",z1) ||
        !strictNumber(params,"x2",x2) || !strictNumber(params,"z2",z2) ||
        !strictNumber(params,"base",base) || !strictNumber(params,curve?"height":"rise",height) ||
        !strictNumber(params,curve?"thickness":"width",width) ||
        !strictNumber(params,curve?"segments":"steps",count) ||
        (curve && (!strictNumber(params,"cx",cx) || !strictNumber(params,"cz",cz))) ||
        height <= 0 || width <= 0 || count < (curve?2:1) || count > 128 || std::floor(count)!=count)
      return errorJson("invalid dimensions or part count (maximum 128 per operation)");
    std::vector<architecture::Part> parts; std::string error;
    bool ok=false;
    if (curve) {
      architecture::CurveSpec spec; spec.start={x1,0,z1}; spec.end={x2,0,z2}; spec.control={cx,0,cz};
      spec.base=base; spec.height=height; spec.thickness=width; spec.segments=static_cast<int>(count);
      ok=architecture::planCurve(spec,parts,error);
    } else {
      architecture::StairsSpec spec; spec.start={x1,0,z1}; spec.end={x2,0,z2};
      spec.base=base; spec.rise=height; spec.width=width; spec.steps=static_cast<int>(count);
      ok=architecture::planStairs(spec,parts,error);
    }
    if (!ok) return errorJson(error);
    return createArchitectureParts(editor,parts,param(params,"level"));
  }
  if (path == "/api/architecture/opening") {
    if (!editor.hasWorld() || editor.playing()) return errorJson("open an editable world first");
    f64 x1=0, z1=0, x2=0, z2=0, base=0, height=0, thickness=0, width=0, openingHeight=0, sill=0, offset=0;
    if (!strictNumber(params,"x1",x1) || !strictNumber(params,"z1",z1) ||
        !strictNumber(params,"x2",x2) || !strictNumber(params,"z2",z2) ||
        !strictNumber(params,"base",base) || !strictNumber(params,"height",height) ||
        !strictNumber(params,"thickness",thickness) || !strictNumber(params,"openingWidth",width) ||
        !strictNumber(params,"openingHeight",openingHeight) || !strictNumber(params,"sill",sill) ||
        !strictNumber(params,"offset",offset)) return errorJson("invalid opening parameters");
    architecture::OpeningSpec spec;spec.start={x1,0,z1};spec.end={x2,0,z2};
    spec.base=base;spec.height=height;spec.thickness=thickness;spec.width=width;
    spec.openingHeight=openingHeight;spec.sill=sill;spec.offset=offset;
    std::vector<architecture::Part> parts;std::string error;
    if (!architecture::planOpening(spec,parts,error)) return errorJson(error);
    return createArchitectureParts(editor,parts,param(params,"level"));
  }
  if (path == "/api/architecture/wall") {
    f64 x1 = 0.0, z1 = 0.0, x2 = 0.0, z2 = 0.0, base = 0.0, height = 0.0, thickness = 0.0;
    if (!editor.hasWorld() || editor.playing()) return errorJson("open an editable world first");
    if (!strictNumber(params, "x1", x1) || !strictNumber(params, "z1", z1) ||
        !strictNumber(params, "x2", x2) || !strictNumber(params, "z2", z2) ||
        !strictNumber(params, "base", base) || !strictNumber(params, "height", height) ||
        !strictNumber(params, "thickness", thickness) || height <= 0.0 || thickness <= 0.0)
      return errorJson("wall coordinates and dimensions must be finite; dimensions must be positive");
    const std::string level=param(params,"level");
    if (!architectureLevelExists(editor,level)) return errorJson("level not found");
    const std::string previousSelection=editor.selectedName();
    const f64 dx = x2-x1, dz = z2-z1, length = std::hypot(dx, dz);
    const Vec3 position{x1*0.5+x2*0.5, base+height*0.5, z1*0.5+z2*0.5};
    const Vec3 scale{length, height, thickness};
    if (!std::isfinite(length) || length <= 1e-9 || !isFinite(position) || !isFinite(scale))
      return errorJson("wall has no usable length or exceeds numerical range");
    const std::string name = editor.createObject("cube", position);
    if (name.empty()) return errorJson("could not create wall");
    const f64 yaw = -degrees(std::atan2(dz, dx));
    if (!editor.setEntityTransform(name, position, scale) ||
        !editor.setEntityEulerDegrees(name, {0.0, yaw, 0.0}) ||
        !editor.setEntityColor(name, {0.77, 0.75, 0.70})) {
      editor.deleteEntity(name);
      return errorJson("could not configure wall");
    }
    std::string levelError;
    if (!level.empty() && !editor.assignArchitectureLevel(level,{name},levelError)) {
      editor.deleteEntity(name);editor.selectEntity(previousSelection);return errorJson(levelError);
    }
    return "{\"ok\":true,\"name\":" + quoted(name) + ",\"length\":" + number(length) + "}";
  }
  if (path == "/api/architecture/box" || path == "/api/architecture/transform") {
    if (!editor.hasWorld() || editor.playing()) return errorJson("open an editable world first");
    f64 px = 0.0, py = 0.0, pz = 0.0, sx = 0.0, sy = 0.0, sz = 0.0;
    f64 rx = 0.0, ry = 0.0, rz = 0.0, red = 0.0, green = 0.0, blue = 0.0;
    if (!strictNumber(params, "px", px) || !strictNumber(params, "py", py) || !strictNumber(params, "pz", pz) ||
        !strictNumber(params, "sx", sx) || !strictNumber(params, "sy", sy) || !strictNumber(params, "sz", sz) ||
        !strictNumber(params, "rx", rx) || !strictNumber(params, "ry", ry) || !strictNumber(params, "rz", rz) ||
        !strictNumber(params, "r", red) || !strictNumber(params, "g", green) || !strictNumber(params, "b", blue) ||
        sx <= 0.0 || sy <= 0.0 || sz <= 0.0 || std::abs(rx) > 3600000000.0 ||
        std::abs(ry) > 3600000000.0 || std::abs(rz) > 3600000000.0 ||
        red < 0.0 || red > 1.0 || green < 0.0 || green > 1.0 || blue < 0.0 || blue > 1.0)
      return errorJson("invalid transform, size or color");
    const bool materialRequested = params.count("roughness") != 0U || params.count("metallic") != 0U;
    f64 roughness=0, metallic=0;
    if (materialRequested && (!strictNumber(params,"roughness",roughness) ||
        !strictNumber(params,"metallic",metallic) || roughness < 0 || roughness > 1 || metallic < 0 || metallic > 1))
      return errorJson("roughness and metallic must both be between 0 and 1");
    const bool creating = path == "/api/architecture/box";
    const std::string level=creating?param(params,"level"):std::string();
    if (!architectureLevelExists(editor,level)) return errorJson("level not found");
    const std::string previousSelection=editor.selectedName();
    const std::string name = creating ? editor.createObject("cube", {px, py, pz}) : param(params, "name");
    const EntityData* old = editor.entity(name);
    if (old == nullptr) return errorJson("no such object");
    const Vec3 previousPosition = old->transform.position, previousScale = old->transform.scale, previousColor = old->color;
    const Quat previousRotation = old->transform.rotation;
    const f64 previousRoughness=old->roughness, previousMetallic=old->metallic;
    if (!editor.setEntityTransform(name, {px, py, pz}, {sx, sy, sz}) ||
        !editor.setEntityEulerDegrees(name, {rx, ry, rz}) || !editor.setEntityColor(name, {red, green, blue}) ||
        (materialRequested && !editor.setEntityMaterial(name,roughness,metallic))) {
      if (creating) editor.deleteEntity(name);
      else {
        editor.setEntityTransform(name, previousPosition, previousScale);
        editor.setEntityRotation(name, previousRotation);
        editor.setEntityColor(name, previousColor);
        editor.setEntityMaterial(name,previousRoughness,previousMetallic);
      }
      return errorJson("could not apply transform");
    }
    std::string levelError;
    if (creating && !level.empty() && !editor.assignArchitectureLevel(level,{name},levelError)) {
      editor.deleteEntity(name);editor.selectEntity(previousSelection);return errorJson(levelError);
    }
    return okJson("name", name);
  }
  if (path == "/api/architecture/export") {
    if (!editor.hasWorld()) return errorJson("no world to export");
    std::string text;
    if (!WorldIO::save(editor.world(), text)) return errorJson("failed to serialize world");
    return okJson("data", text);
  }
  if (path == "/api/architecture/save") {
    if (editor.playing()) return errorJson("stop play before saving");
    std::string error;
    if (!editor.saveWorld(editor.worldPath(), error)) return errorJson(error);
    return okJson("path", editor.worldPath());
  }
  if (path == "/api/architecture/load") {
    if (editor.playing()) return errorJson("stop play before loading");
    std::string error;
    if (!editor.loadWorld(editor.worldPath(), error)) return errorJson(error);
    return okJson("path", editor.worldPath());
  }

  // --- The live viewport: tap and drag on the scene itself ---

  // What did I tap? Returns the object's name and opens its Dossier, so a
  // tap on the picture and a click in the Rack do the same thing.
  if (path == "/api/tap") {
    const std::string name =
        editor.pickEntityAt(numberParam(params, "x", 0.0), numberParam(params, "y", 0.0));
    if (name.empty()) return "{\"ok\":true,\"name\":\"\"}";  // a miss is not an error
    editor.selectEntity(name);
    return okJson("name", name);
  }

  // Slide the object across the ground between two pixels.
  if (path == "/api/drag") {
    const std::string name = param(params, "name");
    if (!editor.dragEntity(name, numberParam(params, "fromx", 0.0), numberParam(params, "fromy", 0.0),
                           numberParam(params, "tox", 0.0), numberParam(params, "toy", 0.0),
                           numberParam(params, "grid", 0.0))) {
      return errorJson("that drag went nowhere useful");
    }
    const EntityData* moved = editor.entity(name);
    if (moved == nullptr) return errorJson("no such object");
    return "{\"ok\":true,\"position\":" + vec3Json(moved->transform.position) + "}";
  }

  // --- Rules: the game's logic, without code ---

  // The rule list, each one as the sentence it reads as.
  // What the pitch is made of (stage 35). The page asks for the list rather
  // than hard-coding one, and sets it by name — the same pairing the rule
  // editor's dropdowns use.
  if (path == "/api/surface") {
    GameProfile& profile = editor.profileRef();
    const std::string wanted = param(params, "name");
    if (!wanted.empty()) {
      SurfaceKind kind = SurfaceKind::Grass;
      if (!surfaceFromName(wanted, kind)) return errorJson("no such surface");
      profile.surface = kind;
      // Rebuild so a material change is live immediately, without a restart.
      editor.rebuildPhysicsForProfile();
    }
    const SurfaceTuning tuning = surfaceTuning(profile.surface);
    std::string out = "{\"ok\":true,\"surface\":" + quoted(surfaceName(profile.surface));
    out += ",\"grip\":" + number(tuning.grip) + ",\"bounce\":" + number(tuning.restitution);
    out += ",\"surfaces\":[";
    const SurfaceKind all[] = {SurfaceKind::Grass, SurfaceKind::Asphalt, SurfaceKind::Concrete,
                               SurfaceKind::Metal, SurfaceKind::Wood,    SurfaceKind::Rubber,
                               SurfaceKind::Sand};
    for (usize i = 0U; i < sizeof(all) / sizeof(all[0]); ++i) {
      if (i > 0U) out += ",";
      out += quoted(surfaceName(all[i]));
    }
    return out + "]}";
  }

  // --- Contact play (stage 39) ---

  // Who owns a player's feet: the authored plan, or the contacts. Reports, and
  // with ?on=0 / ?on=1 sets it for the whole world at once — the same rule
  // /api/surface follows, because a switch you need a restart to feel is not a
  // switch. Nothing else about the world is touched: the pitch, the squads and
  // the score stay exactly where they were.
  if (path == "/api/contact") {
    const std::string wanted = param(params, "on");
    if (!wanted.empty()) {
      if (wanted != "0" && wanted != "1") return errorJson("on must be 0 or 1");
      editor.profileRef().contactPhysics = wanted == "1";
      editor.rebuildPhysicsForProfile();
    }
    std::string out = std::string("{\"ok\":true,\"contact\":") + (editor.contactPlay() ? "true" : "false");
    out += ",\"players\":" + std::to_string(editor.characterCount());
    out += ",\"staggering\":" + std::to_string(staggeredPlayers(editor));
    return out + "}";
  }

  // The only settings endpoint permitted by a published game. The HTTP
  // layer requires POST for changes; it cannot load files or edit the world.
  if (path == "/api/game/ai" || path == "/api/game/ai/set") {
    if (path == "/api/game/ai/set") {
      const std::string mode = param(params, "mode");
      if (mode != "code" && mode != "neural") return errorJson("AI mode must be code or neural");
      if ((mode == "neural" && networkRequested) ||
          !editor.setAiMode(mode == "neural" ? WorldEditor::AiMode::Neural : WorldEditor::AiMode::Code))
        return errorJson("neural AI requires a loaded model and local play");
    }
    return std::string("{\"ok\":true,\"mode\":") +
           quoted(editor.aiMode() == WorldEditor::AiMode::Neural ? "neural" : "code") +
           ",\"modelLoaded\":" + (editor.hasNeuralPolicy() ? "true" : "false") +
           ",\"positionModelLoaded\":" + (editor.hasNeuralPositionPolicy() ? "true" : "false") +
           ",\"predictivePassConfigured\":" + (editor.neuralPredictivePass() ? "true" : "false") +
           ",\"network\":" + (networkRequested || editor.netMode() ? "true" : "false") + "}";
  }

  // --- AI debug view (stage 37) ---
  // Phase 6 asks for a tool that SHOWS what the computer players are thinking:
  // role, target point, the action they picked and the score it won with, plus
  // the runners-up. A decision nobody can inspect is a decision nobody can
  // tune, and "the AI plays better now" would be an unfalsifiable claim.
  if (path == "/api/ai") {
    std::string out = "{\"ok\":true,\"active\":" + std::string(editor.aiActive() ? "true" : "false");
    out += ",\"skill\":" + number(editor.profile().aiSkill);
    out += ",\"mode\":" + quoted(editor.aiMode() == WorldEditor::AiMode::Neural ? "neural" : "code");
    out += ",\"players\":[";
    bool first = true;
    for (const u32 id : editor.squadIds()) {
      WorldEditor::AiPositionDecision position;
      const Vec3 target = editor.aiTargetFor(id, &position);
      const WorldEditor::AiDecision decision = editor.aiDecision(id);
      if (!first) out += ",";
      first = false;
      out += "{\"id\":" + std::to_string(id);
      out += ",\"team\":" + std::to_string(editor.squadTeam(id));
      out += ",\"role\":" + quoted(WorldEditor::aiRoleName(editor.aiRole(id)));
      out += ",\"gait\":" + quoted(WorldEditor::gaitStateName(editor.gaitState(id)));
      out += ",\"gaitBlend\":" + number(editor.gaitBlend(id));
      // The pose that gait is actually playing, and how fast: the same numbers
      // the frame poses the model with, so the panel and the pitch agree.
      out += ",\"clip\":" + quoted(editor.characterClip(id));
      out += ",\"clipSpeed\":" + number(editor.characterClipSpeed(id));
      out += ",\"action\":" + quoted(WorldEditor::aiActionName(decision.action));
      out += ",\"x\":" + number(editor.squadPosition(id).x);
      out += ",\"z\":" + number(editor.squadPosition(id).z);
      out += ",\"targetX\":" + number(target.x);
      out += ",\"targetZ\":" + number(target.z);
      out += ",\"positionNeural\":" + std::string(position.usedNeural ? "true" : "false");
      out += ",\"positionOffsetX\":" + number(position.offsetX);
      out += ",\"positionProbabilities\":[" + number(position.probabilities[0]) + "," +
             number(position.probabilities[1]) + "," + number(position.probabilities[2]) + "]";
      out += ",\"targetId\":" + std::to_string(decision.targetId);
      out += ",\"score\":" + number(decision.score);
      out += ",\"runnerUp\":" + number(decision.runnerUp);
      out += ",\"shoot\":" + number(decision.shootScore);
      out += ",\"pass\":" + number(decision.passScore);
      out += ",\"carry\":" + number(decision.carryScore);
      out += ",\"neural\":" + std::string(decision.usedNeural ? "true" : "false");
      out += ",\"probabilities\":[" + number(decision.probabilities[0]) + "," +
             number(decision.probabilities[1]) + "," + number(decision.probabilities[2]) + "]";
      out += "}";
    }
    return out + "]}";
  }

  if (path == "/api/rules") {
    const LogicBook& book = editor.logic();
    std::string out = "{\"ok\":true,\"rules\":[";
    for (usize i = 0; i < book.rules.size(); ++i) {
      const Rule& rule = book.rules[i];
      if (i > 0U) out += ",";
      out += "{\"index\":" + std::to_string(i);
      out += ",\"name\":" + quoted(rule.name);
      out += ",\"enabled\":" + std::string(rule.enabled ? "true" : "false");
      out += ",\"trigger\":" + quoted(triggerName(rule.trigger));
      out += ",\"subject\":" + quoted(rule.subject);
      out += ",\"other\":" + quoted(rule.other);
      out += ",\"number\":" + number(rule.number);
      out += ",\"reads\":" + quoted(describeRule(rule));
      out += ",\"conditions\":" + std::to_string(rule.conditions.size());
      out += ",\"actions\":" + std::to_string(rule.actions.size()) + "}";
    }
    out += "],\"variables\":[";
    for (usize i = 0; i < book.variables.size(); ++i) {
      const Variable& variable = book.variables[i];
      if (i > 0U) out += ",";
      out += "{\"name\":" + quoted(variable.name);
      out += ",\"number\":" + number(variable.number);
      out += ",\"text\":" + quoted(variable.text);
      out += ",\"isText\":" + std::string(variable.isText ? "true" : "false") + "}";
    }
    out += "]";
    out += ",\"finished\":" + std::string(editor.logicFinished() ? "true" : "false");
    out += ",\"won\":" + std::string(editor.logicWon() ? "true" : "false");
    out += ",\"message\":" + quoted(editor.logicMessage());
    return out + "}";
  }

  // Everything the rule editor's dropdowns need, so the page never has to
  // hard-code a list that could drift from the engine.
  if (path == "/api/rule-parts") {
    std::string out = "{\"ok\":true,\"triggers\":[";
    const char* triggers[] = {"start",      "every-frame", "key",   "key-held", "collision",
                              "area-enter", "area-exit",   "timer", "variable", "event"};
    for (usize i = 0; i < sizeof(triggers) / sizeof(triggers[0]); ++i) {
      if (i > 0U) out += ",";
      out += quoted(triggers[i]);
    }
    out += "],\"compares\":[\"==\",\"!=\",\"<\",\"<=\",\">\",\">=\"],\"actions\":[";
    const char* acts[] = {"set",   "add",     "move",    "move-to", "rotate", "spawn", "destroy",
                          "sound", "animate", "message", "raise",   "scene",  "wait",  "end-game"};
    for (usize i = 0; i < sizeof(acts) / sizeof(acts[0]); ++i) {
      if (i > 0U) out += ",";
      out += quoted(acts[i]);
    }
    return out + "]}";
  }

  if (path == "/api/add-rule") {
    Rule rule;
    rule.name = param(params, "rulename", "new rule");
    if (!triggerFromName(param(params, "trigger", "start"), rule.trigger)) rule.trigger = Trigger::Start;
    rule.subject = param(params, "subject");
    rule.other = param(params, "other");
    rule.number = numberParam(params, "number", 0.0);
    const usize index = editor.addRule(rule);
    return "{\"ok\":true,\"index\":" + std::to_string(index) + "}";
  }

  // Conditions and actions are added to an existing rule, so the editor
  // builds a sentence a piece at a time the way a person says it.
  if (path == "/api/add-condition") {
    const usize index = indexParam(params, "index");
    LogicBook& book = editor.logic();
    if (index >= book.rules.size()) return errorJson("no such rule");
    Condition condition;
    condition.variable = param(params, "variable");
    if (!compareFromName(param(params, "compare", "=="), condition.compare))
      condition.compare = Compare::Equal;
    condition.text = param(params, "text");
    condition.useText = !condition.text.empty();
    condition.number = numberParam(params, "number", 0.0);
    if (condition.variable.empty()) return errorJson("a condition needs a variable");
    book.rules[index].conditions.push_back(condition);
    return okJson();
  }

  if (path == "/api/add-action") {
    const usize index = indexParam(params, "index");
    LogicBook& book = editor.logic();
    if (index >= book.rules.size()) return errorJson("no such rule");
    Action action;
    if (!actFromName(param(params, "act", "set"), action.act)) action.act = Act::SetVariable;
    action.target = param(params, "target");
    action.text = param(params, "text");
    action.number = numberParam(params, "number", 0.0);
    action.amount =
        Vec3{numberParam(params, "ax", 0.0), numberParam(params, "ay", 0.0), numberParam(params, "az", 0.0)};
    book.rules[index].actions.push_back(action);
    return okJson();
  }

  if (path == "/api/drop-rule") {
    if (!editor.removeRule(indexParam(params, "index"))) {
      return errorJson("no such rule");
    }
    return okJson();
  }
  if (path == "/api/toggle-rule") {
    const usize index = indexParam(params, "index");
    if (!editor.enableRule(index, flagParam(params, "on", true))) return errorJson("no such rule");
    return okJson();
  }
  // Order matters: it decides which rule wins when two disagree.
  if (path == "/api/move-rule") {
    if (!editor.moveRule(indexParam(params, "index"), param(params, "dir") == "up")) {
      return errorJson("cannot move it there");
    }
    return okJson();
  }

  if (path == "/api/set-var") {
    const std::string name = param(params, "variable");
    if (name.empty()) return errorJson("a variable needs a name");
    const std::string text = param(params, "text");
    if (!text.empty()) {
      editor.setVariableText(name, text);
    } else {
      editor.setVariable(name, numberParam(params, "number", 0.0));
    }
    return okJson();
  }
  if (path == "/api/drop-var") {
    if (!editor.removeVariable(param(params, "variable"))) return errorJson("no such variable");
    return okJson();
  }

  // --- Changing the world ---

  if (path == "/api/place") {
    const std::string name = param(params, "name");
    const Vec3 position{numberParam(params, "px", 0.0), numberParam(params, "py", 0.0),
                        numberParam(params, "pz", 0.0)};
    const Vec3 scale{numberParam(params, "sx", 1.0), numberParam(params, "sy", 1.0),
                     numberParam(params, "sz", 1.0)};
    if (!editor.setEntityTransform(name, position, scale)) return errorJson("no such object");
    return okJson();
  }

  if (path == "/api/paint") {
    const Vec3 color{numberParam(params, "r", 1.0), numberParam(params, "g", 1.0),
                     numberParam(params, "b", 1.0)};
    if (!editor.setEntityColor(param(params, "name"), color)) return errorJson("no such object");
    return okJson();
  }

  // Fittings: the physics component.
  if (path == "/api/fit-body") {
    const std::string kind = param(params, "kind", "none");
    if (kind == "off") {
      if (!editor.clearEntityBody(param(params, "name"))) return errorJson("nothing to remove");
      return okJson();
    }
    BodyComponent body;
    body.kind = bodyKindFrom(kind);
    body.mass = numberParam(params, "mass", 1.0);
    const auto density = params.find("density");
    if (density != params.end() &&
        (!parseF64Token(density->second, body.density) || body.density < 0.0 || body.density > 1000000.0))
      return errorJson("invalid density");
    body.friction = numberParam(params, "friction", 0.4);
    body.restitution = numberParam(params, "bounce", 0.3);
    body.radius = numberParam(params, "radius", 0.0);
    if (!editor.setEntityBody(param(params, "name"), body)) return errorJson("no such object");
    return okJson();
  }

  // How this entity walks (phase 3): the character motor. Every number a
  // request leaves out stays the component's own default, so the Bench can
  // attach a motor by asking for nothing at all.
  if (path == "/api/fit-motor") {
    const std::string name = param(params, "name");
    if (flagParam(params, "clear", false)) {
      if (!editor.clearEntityMotor(name)) return errorJson("nothing to remove");
      return okJson();
    }
    CharacterMotorComponent motor;  // the defaults are the contract
    motor.maxSpeed = numberParam(params, "speed", motor.maxSpeed);
    motor.acceleration = numberParam(params, "accel", motor.acceleration);
    motor.airControl = numberParam(params, "air", motor.airControl);
    motor.jumpSpeed = numberParam(params, "jump", motor.jumpSpeed);
    motor.turnRate = numberParam(params, "turn", motor.turnRate);
    if (!editor.setEntityMotor(name, motor)) return errorJson("no such object");
    return okJson();
  }

  // A spoken line (phase 3): text, what wakes it, how loud, how long on
  // screen. The Workbench is how a story is authored before any dialogue
  // system exists, and the line goes into the .kimia file like everything else.
  if (path == "/api/wire-line") {
    const std::string name = param(params, "name");
    // Clearing is a different request from writing one: it must not be
    // refused for missing the text it is trying to remove.
    if (flagParam(params, "clear", false)) {
      if (!editor.clearEntityDialogue(name)) return errorJson("nothing to clear");
      return okJson();
    }
    DialogueComponent line;
    line.line = param(params, "text");
    line.trigger = param(params, "wiring");
    line.volume = numberParam(params, "volume", 1.0);
    line.holdSeconds = numberParam(params, "hold", 3.0);
    if (line.line.empty() || line.trigger.empty()) {
      return errorJson("a line needs text and a wiring");
    }
    if (!editor.addEntityDialogue(name, line)) return errorJson("no such object");
    return okJson();
  }

  // What the camera watches (phase 3).
  if (path == "/api/watch-camera") {
    const std::string name = param(params, "name");
    if (flagParam(params, "clear", false)) {
      if (!editor.clearEntityCameraTarget(name)) return errorJson("nothing to clear");
      return okJson();
    }
    CameraTargetComponent target;
    target.weight = numberParam(params, "weight", 1.0);
    target.whilePlaying = flagParam(params, "play", true);
    target.offset =
        Vec3{numberParam(params, "ox", 0.0), numberParam(params, "oy", 0.0), numberParam(params, "oz", 0.0)};
    if (!editor.setEntityCameraTarget(name, target)) return errorJson("no such object");
    return okJson();
  }

  // Wiring a motion to a button or a game event.
  if (path == "/api/wire-motion") {
    AnimationComponent clip;
    clip.clip = param(params, "clip");
    clip.trigger = param(params, "wiring");
    clip.loop = flagParam(params, "loop", true);
    clip.speed = numberParam(params, "speed", 1.0);
    const std::string clipFile = param(params, "clipfile");
    if (clipFile != "-") clip.clipFile = clipFile;
    if (clip.clip.empty() || clip.trigger.empty()) return errorJson("a motion needs a clip and a wiring");
    if (!editor.addEntityAnimation(param(params, "name"), clip)) return errorJson("no such object");
    return okJson();
  }

  if (path == "/api/wire-noise") {
    SoundComponent sound;
    sound.sound = param(params, "sound");
    sound.trigger = param(params, "wiring");
    sound.volume = numberParam(params, "volume", 1.0);
    if (sound.sound.empty() || sound.trigger.empty()) return errorJson("a noise needs a sound and a wiring");
    if (!editor.addEntitySound(param(params, "name"), sound)) return errorJson("no such object");
    return okJson();
  }

  if (path == "/api/unwire") {
    const std::string name = param(params, "name");
    const std::string what = param(params, "what");
    if (what == "motions") return editor.clearEntityAnimations(name) ? okJson() : errorJson("no such object");
    if (what == "noises") return editor.clearEntitySounds(name) ? okJson() : errorJson("no such object");
    return errorJson("unwire what?");
  }

  // --- A character's own bones (stage 35) ---
  // "Set" rather than "add": dragging a bone in the Bench calls this over
  // and over with the same name.
  if (path == "/api/set-bone") {
    RigBone bone;
    bone.name = param(params, "bone");
    bone.parent = param(params, "parent");
    bone.from =
        Vec3{numberParam(params, "fx", 0.0), numberParam(params, "fy", 0.0), numberParam(params, "fz", 0.0)};
    bone.to =
        Vec3{numberParam(params, "tx", 0.0), numberParam(params, "ty", 0.0), numberParam(params, "tz", 0.0)};
    bone.thickness = numberParam(params, "thickness", 0.08);
    bone.swing = numberParam(params, "swing", 0.0);
    if (bone.name.empty()) return errorJson("a bone needs a name");
    if (!editor.setEntityBone(param(params, "name"), bone)) return errorJson("no such object");
    return okJson();
  }
  if (path == "/api/drop-bone") {
    if (!editor.removeEntityBone(param(params, "name"), param(params, "bone"))) {
      return errorJson("no such bone");
    }
    return okJson();
  }
  if (path == "/api/clear-rig") {
    if (!editor.clearEntityRig(param(params, "name"))) return errorJson("no such object");
    return okJson();
  }
  // A starting point to edit, not a thing to accept as-is.
  if (path == "/api/default-rig") {
    if (!editor.fitDefaultRig(param(params, "name"), numberParam(params, "height", 1.7))) {
      return errorJson("no such object");
    }
    return okJson();
  }

  // Labels.
  if (path == "/api/label") {
    if (!editor.addEntityTag(param(params, "name"), param(params, "label")))
      return errorJson("could not label");
    return okJson();
  }
  if (path == "/api/unlabel") {
    if (!editor.removeEntityTag(param(params, "name"), param(params, "label")))
      return errorJson("no such label");
    return okJson();
  }

  // Bringing a model in from a file, and throwing one away.
  if (path == "/api/bring-in") {
    std::string error;
    const std::string name =
        editor.importModel(param(params, "file"), numberParam(params, "size", 1.0), error);
    if (name.empty()) return errorJson(error.empty() ? "could not import" : error);
    return okJson("name", name);
  }
  if (path == "/api/scrap") {
    if (!editor.deleteEntity(param(params, "name"))) return errorJson("no such object");
    return okJson();
  }

  // Pull the wiring by hand, to check it does what you meant without
  // leaving the Bench and playing the game.
  if (path == "/api/pull") {
    const std::string wiring = param(params, "wiring");
    const u32 fired = editor.fireTrigger(wiring);
    std::string out = "{\"ok\":true,\"fired\":" + std::to_string(fired);
    out += ",\"playing\":" + stringsJson(editor.playingAnimations());
    out += ",\"sounds\":" + stringsJson(editor.drainTriggeredSounds());
    return out + "}";
  }

  // What the engine is doing right now, for the status strip.
  if (path == "/api/pulse") {
    std::string out = "{\"ok\":true";
    out += ",\"playing\":" + std::string(editor.playing() ? "true" : "false");
    out += ",\"paused\":" + std::string(editor.paused() ? "true" : "false");
    out += ",\"clips\":" + stringsJson(editor.playingAnimations());
    out += ",\"stats\":" + quoted(editor.statsLine());
    return out + "}";
  }

  // --- Unity-style object control (the Hierarchy panel's verbs) ---

  if (path == "/api/object/create") {
    const std::string name = editor.createObject(
        param(params, "kind"), Vec3{numberParam(params, "x", 0.0), 0.0, numberParam(params, "z", 0.0)});
    if (name.empty()) return errorJson("unknown kind, or no world is open");
    return okJson("name", name);
  }
  if (path == "/api/object/duplicate") {
    std::string copy;
    if (!editor.duplicateEntity(param(params, "name"), copy)) return errorJson("no such object");
    return okJson("name", copy);
  }
  if (path == "/api/object/rename") {
    if (!editor.renameEntity(param(params, "name"), param(params, "to")))
      return errorJson("cannot rename that (the Player, Ball and Ground keep their names)");
    return okJson();
  }
  // Turntable yaw + tilt in DEGREES, the units the Inspector shows; the
  // page drags in pixels and converts, so the route speaks human units.
  if (path == "/api/object/rotate") {
    const std::string name = param(params, "name");
    if (!editor.rotateEntity(name, radians(numberParam(params, "dyaw", 0.0)),
                             radians(numberParam(params, "dpitch", 0.0)))) {
      return errorJson("no such object");
    }
    return "{\"ok\":true,\"rotation\":" + vec3Json(editor.entityEulerDegrees(name)) + "}";
  }
  if (path == "/api/object/scale") {
    const std::string name = param(params, "name");
    if (!editor.scaleEntity(name, numberParam(params, "factor", 1.0))) return errorJson("cannot scale that");
    const EntityData* grown = editor.entity(name);
    if (grown == nullptr) return errorJson("no such object");
    return "{\"ok\":true,\"scale\":" + vec3Json(grown->transform.scale) + "}";
  }
  if (path == "/api/object/euler") {
    if (!editor.setEntityEulerDegrees(param(params, "name"),
                                      Vec3{numberParam(params, "x", 0.0), numberParam(params, "y", 0.0),
                                           numberParam(params, "z", 0.0)})) {
      return errorJson("no such object");
    }
    return okJson();
  }
  // The Inspector's Animation section: which clips this object's own file
  // holds, and whether there is a skeleton to play them on.
  if (path == "/api/object/clips") {
    const std::string name = param(params, "name");
    std::string out = "{\"ok\":true";
    out += ",\"skeleton\":" + std::string(editor.hasSkeleton(name) ? "true" : "false");
    out += ",\"clips\":" + stringsJson(editor.animationClips(name));
    return out + "}";
  }
  if (path == "/api/object/play-clip") {
    const EntityData* target = editor.entity(param(params, "name"));
    if (target == nullptr || target->meshFile.empty()) return errorJson("that object has no model file");
    // Inspector playback is an action on this object, so preserve the
    // legacy `Entity:Clip` diagnostic. Controls use the three-argument
    // source form when they intentionally play a separate FBX.
    editor.playClip(std::string(), param(params, "clip"), target->name);
    const std::string& warning = editor.lastAnimationError();
    if (warning.empty()) return okJson();
    return "{\"ok\":true,\"warning\":" + quoted(warning) + "}";
  }

  // Live body anchors for gameplay and editor effects. The response keeps
  // both rig-local and entity/world coordinates, including x/z explicitly
  // so a caller does not have to know how the vector array is encoded.
  if (path == "/api/object/bones" || path == "/api/bones" || path == "/api/object/bone" ||
      path == "/api/bone") {
    const std::string name = param(params, "name");
    const std::vector<BoneMarker> markers = editor.characterBoneMarkers(name);
    const std::string requested = param(params, "bone");
    if (!requested.empty()) {
      for (const BoneMarker& marker : markers) {
        if (marker.name != requested) continue;
        return "{\"ok\":true,\"name\":" + quoted(marker.name) + ",\"local\":" + vec3Json(marker.localCenter) +
               ",\"world\":" + vec3Json(marker.center) + ",\"x\":" + number(marker.center.x) +
               ",\"z\":" + number(marker.center.z) + "}";
      }
      return errorJson("no such bone");
    }
    std::string out = "{\"ok\":true,\"bones\":[";
    for (usize i = 0; i < markers.size(); ++i) {
      if (i > 0U) out += ",";
      const BoneMarker& marker = markers[i];
      out += "{\"name\":" + quoted(marker.name);
      out += ",\"localStart\":" + vec3Json(marker.localStart);
      out += ",\"localEnd\":" + vec3Json(marker.localEnd);
      out += ",\"localCenter\":" + vec3Json(marker.localCenter);
      out += ",\"start\":" + vec3Json(marker.start);
      out += ",\"end\":" + vec3Json(marker.end);
      out += ",\"center\":" + vec3Json(marker.center);
      out += ",\"x\":" + number(marker.center.x) + ",\"z\":" + number(marker.center.z);
      out += ",\"length\":" + number(marker.length) + "}";
    }
    return out + "]}";
  }
  if (path == "/api/object/stop-clips") {
    const bool stopped = editor.stopEntityClips(param(params, "name"));
    return "{\"ok\":true,\"stopped\":" + std::string(stopped ? "true" : "false") + "}";
  }


  // --- The agent walker: a remote pilot for the primary character -------
  //
  // An outside agent walks the scene like a person: start a session,
  // hold a move stick, turn its head, jump, step the simulation
  // deterministically, and read back where it ended up and what is
  // nearby. The frame it sees is /frame.jpg as always. Movement is
  // heading-relative (forward = where the walker looks), clamped by the
  // character controller and the field bounds like any player.
  if (path.rfind("/api/agent/", 0) == 0) {
    const f64 toRad = kPi / 180.0;
    AgentWalker& walker = editor.agentWalker();
    const auto ensureAgent = [&]() -> bool {
      if (walker.active()) return true;
      if (!editor.playing() && !editor.enterPlayMode()) return false;
      return walker.start(editor, AgentCameraMode::Follow, editor.aimYaw(), 0.0);
    };
    const auto observe = [&](f64 radius, i32 nearCount) {
      return agentObservationJson(editor, radius, nearCount);
    };

    if (path == "/api/agent/start") {
      if (!editor.hasWorld()) return errorJson("no world is open");
      if (!editor.playing() && !editor.enterPlayMode()) return errorJson("no world is open");
      AgentCameraMode mode = AgentCameraMode::Follow;
      agentCameraModeFromName(param(params, "mode", "follow").c_str(), mode);
      const f64 yawRad =
          params.count("yaw") != 0U ? numberParam(params, "yaw", 0.0) * toRad
                                    : editor.aimYaw();
      const f64 pitchRad = params.count("pitch") != 0U
                               ? std::clamp(numberParam(params, "pitch", 0.0) * toRad,
                                            -AgentWalker::kMaxPitch, AgentWalker::kMaxPitch)
                               : walker.pitch();
      if (!walker.start(editor, mode, yawRad, pitchRad)) return errorJson("could not start the walker");
      if (params.count("x") != 0U && params.count("z") != 0U) {
        Vec3 at = editor.playerPosition();
        at.x = std::clamp(numberParam(params, "x", at.x), -editor.world().halfWidth(),
                          editor.world().halfWidth());
        at.z = std::clamp(numberParam(params, "z", at.z), -editor.world().halfLength(),
                          editor.world().halfLength());
        editor.setPlayerPosition(at);  // a spawn, not a walk: the body teleports, velocity zeroed
      }
      return observe(30.0, static_cast<i32>(wholeParam(params, "near", 8.0, 0.0, 50.0)));
    }

    if (path == "/api/agent/stop") {
      walker.stop(editor);
      return observe(0.0, 0);
    }

    if (path == "/api/agent/move") {
      if (!ensureAgent()) return errorJson("no world is open");
      const f64 forward = std::clamp(numberParam(params, "forward", 0.0), -1.0, 1.0);
      const f64 strafe = std::clamp(numberParam(params, "strafe", 0.0), -1.0, 1.0);
      walker.setMove(forward, strafe, flagParam(params, "sprint", false));
      return observe(0.0, 0);
    }

    if (path == "/api/agent/look") {
      if (!ensureAgent()) return errorJson("no world is open");
      if (params.count("dyaw") != 0U || params.count("dpitch") != 0U) {
        walker.turn(numberParam(params, "dyaw", 0.0) * toRad,
                    numberParam(params, "dpitch", 0.0) * toRad);
      } else {
        walker.look(params.count("yaw") != 0U ? numberParam(params, "yaw", 0.0) * toRad
                                               : walker.yaw(),
                    params.count("pitch") != 0U ? numberParam(params, "pitch", 0.0) * toRad
                                                 : walker.pitch());
      }
      if (params.count("zoom") != 0U) walker.zoomFollow(numberParam(params, "zoom", 1.0));
      return observe(0.0, 0);
    }

    if (path == "/api/agent/jump") {
      if (!ensureAgent()) return errorJson("no world is open");
      walker.queueJump();
      return observe(0.0, 0);
    }

    if (path == "/api/agent/camera") {
      AgentCameraMode mode = walker.cameraMode();
      if (!agentCameraModeFromName(param(params, "mode").c_str(), mode))
        return errorJson("mode must be follow or first");
      walker.setCameraMode(mode);
      return observe(0.0, 0);
    }

    if (path == "/api/agent/goto") {
      // A teleport to a ground point (velocity zeroed by the setter):
      // for repositioning between walks, not a substitute for one.
      if (!editor.playing()) return errorJson("enter play first (/api/agent/start)");
      Vec3 at = editor.playerPosition();
      at.x = std::clamp(numberParam(params, "x", at.x), -editor.world().halfWidth(),
                        editor.world().halfWidth());
      at.z = std::clamp(numberParam(params, "z", at.z), -editor.world().halfLength(),
                        editor.world().halfLength());
      editor.setPlayerPosition(at);
      return observe(numberParam(params, "radius", 30.0),
                     static_cast<i32>(wholeParam(params, "near", 8.0, 0.0, 50.0)));
    }

    if (path == "/api/agent/step") {
      // Advance the simulation by exact fixed steps, walker input held,
      // whatever the render loop's wall-clock pace is. This is the
      // deterministic walk: count steps of dt seconds, read the result.
      if (!editor.hasWorld()) return errorJson("no world is open");
      const i32 count = static_cast<i32>(wholeParam(params, "count", 60.0, 1.0, 3600.0));
      const f64 dt = std::clamp(numberParam(params, "dt", 1.0 / 60.0), 0.001, 0.1);
      for (i32 i = 0; i < count; ++i) {
        if (walker.active()) walker.applyTo(editor, dt);
        editor.stepOnce(dt);
      }
      return observe(numberParam(params, "radius", 30.0),
                     static_cast<i32>(wholeParam(params, "near", 8.0, 0.0, 50.0)));
    }

    if (path == "/api/agent/observe" || path == "/api/agent/state") {
      const bool brief = path == "/api/agent/state";
      return observe(brief ? 0.0 : numberParam(params, "radius", 30.0),
                     brief ? 0 : static_cast<i32>(wholeParam(params, "near", 8.0, 0.0, 50.0)));
    }

    return errorJson("unknown agent command");
  }

  // --- Transport: the toolbar's Play/Pause/Step ---

  if (path == "/api/transport/play") {
    if (!editor.enterPlayMode()) return errorJson("no world is open");
    return "{\"ok\":true,\"playing\":true}";
  }
  if (path == "/api/transport/pause") {
    editor.setPaused(flagParam(params, "paused", true));
    return "{\"ok\":true,\"paused\":" + std::string(editor.paused() ? "true" : "false") + "}";
  }
  if (path == "/api/transport/step") {
    editor.stepOnce(1.0 / 60.0);
    return okJson();
  }
  if (path == "/api/transport/state") {
    std::string out = "{\"ok\":true";
    out += ",\"playing\":" + std::string(editor.playing() ? "true" : "false");
    out += ",\"paused\":" + std::string(editor.paused() ? "true" : "false");
    return out + "}";
  }

  // --- Asset files: the Project panel's file manager ---

  if (path == "/api/asset/rename") {
    const std::string from = param(params, "file");
    const std::string to = param(params, "to");
    // `to` stays a bare name: a rename never moves a file between folders.
    if (!safeAssetPath(from) || !plainFileName(to)) return errorJson("a plain file name, no tricks");
    const std::string oldPath = editor.importDirectory() + "/" + from;
    const usize slash = from.find_last_of('/');
    const std::string folder = slash == std::string::npos
                                   ? editor.importDirectory()
                                   : editor.importDirectory() + "/" + from.substr(0U, slash);
    const std::string newPath = folder + "/" + to;
    if (!fileExists(oldPath)) return errorJson("no such file");
    if (fileExists(newPath)) return errorJson("that name is taken");
    if (std::rename(oldPath.c_str(), newPath.c_str()) != 0) return errorJson("could not rename that file");
    return okJson();
  }
  if (path == "/api/asset/delete") {
    const std::string file = param(params, "file");
    if (!safeAssetPath(file)) return errorJson("a plain file name, no tricks");
    const std::string target = editor.importDirectory() + "/" + file;
    if (!fileExists(target)) return errorJson("no such file");
    if (std::remove(target.c_str()) != 0) return errorJson("could not delete that file");
    return okJson();
  }

  return errorJson("unknown request: " + path);
}

std::string handleApi(WorldEditor& editor, const std::string& path,
                      const std::map<std::string, std::string>& params, bool networkRequested) {
  if (path == "/api/history/state")
    return "{\"ok\":true,\"undo\":" + std::string(editor.canUndoSceneEdit()?"true":"false") +
           ",\"redo\":" + std::string(editor.canRedoSceneEdit()?"true":"false") +
           ",\"limited\":" + std::string(editor.sceneHistoryLimited()?"true":"false") + "}";
  if (path == "/api/history/undo" || path == "/api/history/redo") {
    std::string error;
    const bool ok=path == "/api/history/undo"?editor.undoSceneEdit(error):editor.redoSceneEdit(error);
    return ok?okJson():errorJson(error);
  }
  const bool edit = path == "/api/architecture/curve" || path == "/api/architecture/stairs" ||
      path == "/api/architecture/opening" || path == "/api/architecture/cut-opening" || path == "/api/architecture/wall" ||
      path == "/api/architecture/box" || path == "/api/architecture/transform" ||
      path == "/api/architecture/group-move" || path == "/api/architecture/group-delete" ||
      path == "/api/architecture/group-create" || path == "/api/architecture/group-ungroup" ||
      path == "/api/architecture/level/assign" || path == "/api/drag" || path == "/api/scrap" || path == "/api/object/duplicate" ||
      path == "/api/object/rename" || path == "/api/object/create" || path == "/api/object/euler" ||
      path == "/api/object/rotate" || path == "/api/object/scale";
  if (!edit || !editor.hasWorld() || editor.playing()) return handleApiImpl(editor,path,params,networkRequested);
  auto transaction=editor.beginSceneEdit();
  const std::string result=handleApiImpl(editor,path,params,networkRequested);
  if (result.rfind("{\"ok\":true",0U)==0U) editor.commitSceneEdit(std::move(transaction));
  return result;
}

std::string importWorldText(WorldEditor& editor, const std::string& text) {
  std::string error;
  if (!editor.loadWorldText(text,error)) return errorJson(error);
  return okJson();
}

std::string saveAssetFile(WorldEditor& editor, const std::map<std::string, std::string>& params,
                          const std::string& bytes) {
  const std::string name = param(params, "name");
  if (!plainFileName(name)) return errorJson("a plain file name, no folders");
  const std::string target = editor.importDirectory() + "/" + name;
  // Never overwrite: an upload landing on an existing model would silently
  // swap every scene that uses it. Rename or delete first, on purpose.
  if (fileExists(target)) return errorJson("that name is taken (rename or delete it first)");
  std::FILE* out = std::fopen(target.c_str(), "wb");
  if (out == nullptr) return errorJson("could not write that file");
  const usize written = bytes.empty() ? 0U : std::fwrite(bytes.data(), 1U, bytes.size(), out);
  std::fclose(out);
  if (written != bytes.size()) {
    std::remove(target.c_str());  // a half-written model is worse than none
    return errorJson("could not write that file");
  }
  return okJson("file", name);
}

std::string architecturePage() {
  return std::string(reinterpret_cast<const char*>(embedded::kArchitectureHtmlData), embedded::kArchitectureHtmlSize);
}

std::string benchPage() {
  // One self-contained document: no external files, so the editor works
  // offline on a phone exactly as it does on a desktop. The layout copies
  // Unity (Hierarchy | Inspector | Game, transport on top, Project and
  // Console below) with Unity terms; every line of markup, style and
  // script is written from scratch for this engine.
  //
  // The page itself is Engine/World/web/editor.html — a real HTML file,
  // edited and diffed as markup — which cmake/EmbedFile.cmake turns into
  // the byte array below at build time. Nothing is read from disk at run
  // time, so a single binary still carries its own editor.
  return std::string(reinterpret_cast<const char*>(embedded::kEditorHtmlData), embedded::kEditorHtmlSize);
}

}  // namespace studio
}  // namespace kimia
