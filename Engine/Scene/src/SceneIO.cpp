#include <kimia/SceneIO.h>
#include <kimia/TextFormat.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace kimia {

namespace {

// The versions this file format has had. What a build WRITES is decided per
// scene (see needsIds below); what it can READ is the whole list.
constexpr const char* kHeaderV1 = "# KIMIA scene v1";
constexpr const char* kHeaderV2 = "# KIMIA scene v2";
constexpr const char* kHeaderV3 = "# KIMIA scene v3";
constexpr const char* kHeaderV4 = "# KIMIA scene v4";
constexpr const char* kHeaderPrefix = "# KIMIA scene v";

const char* headerFor(i32 version) {
  if (version >= 5) return "# KIMIA scene v5";
  if (version >= 4) return kHeaderV4;
  if (version >= 3) return kHeaderV3;
  if (version >= 2) return kHeaderV2;
  return kHeaderV1;
}

// Reads the version out of a header line, or 0 when the line is not one.
// The text comes from the file, so anything at all can be in it.
i32 versionOfHeader(const std::string& line) {
  const std::string prefix = kHeaderPrefix;
  if (line.compare(0U, prefix.size(), prefix) != 0) return 0;
  const std::string digits = line.substr(prefix.size());
  if (digits.empty()) return 0;
  i32 version = 0;
  for (const char c : digits) {
    if (c < '0' || c > '9') return 0;
    version = version * 10 + (c - '0');
    if (version > 1000) return 0;  // a corrupt header, not a version
  }
  return version;
}

// True when the scene's handles are not 1..N, which is the only thing v2 adds.
// forEach visits in ascending handle order, so one pass answers it.
bool needsIds(const Scene& scene) {
  u32 expected = 1U;
  bool needed = false;
  scene.forEach([&expected, &needed](EntityHandle handle, const EntityData&) {
    if (handle != expected) needed = true;
    expected = handle + 1U;
  });
  return needed;
}

// The version a scene needs: the newest feature it actually uses, and nothing
// more. A scene that needs neither ids nor a motor is still a v1 file, byte for
// byte what it always was, so an older engine keeps reading it.
//
// `withIds` is passed in rather than recomputed: whether the scene needs ids
// and which version that makes the file are two DIFFERENT questions, and
// deriving one from the other wrote `id` on every v3 file, including the ones
// whose handles were already 1..N.
i32 versionFor(const Scene& scene, bool withIds) {
  i32 version = withIds ? SceneIO::kIdVersion : 1;
  // One line per feature of the format: adding a field below must not renumber
  // every file that never uses it.
  scene.forEach([&version](EntityHandle, const EntityData& entity) {
    if (entity.ai.has_value()) version = std::max(version, SceneIO::kAiVersion);
    if (entity.motor.has_value()) version = std::max(version, SceneIO::kMotorVersion);
    if (entity.body.has_value() && entity.body->density > 0.0)
      version = std::max(version, SceneIO::kDensityVersion);
  });
  return version;
}

// Splits a line into tokens. A double-quoted section becomes ONE token with
// quotes removed and \" / \\ unescaped, so names may contain spaces.
std::vector<std::string> tokenizeLine(const std::string& line) {
  std::vector<std::string> tokens;
  usize i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= line.size()) break;
    if (line[i] == '"') {
      ++i;
      std::string token;
      bool closed = false;
      while (i < line.size()) {
        const char c = line[i];
        if (c == '\\' && i + 1U < line.size()) {
          token += line[i + 1U];
          i += 2U;
          continue;
        }
        if (c == '"') {
          ++i;
          closed = true;
          break;
        }
        token += c;
        ++i;
      }
      tokens.push_back(std::move(token));
      if (!closed) break;  // unterminated quote: rest of line is the token
      continue;
    }
    const usize start = i;
    while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
    tokens.push_back(line.substr(start, i - start));
  }
  return tokens;
}

const char* bodyKindName(BodyKind kind) {
  switch (kind) {
    case BodyKind::Static: return "static";
    case BodyKind::Dynamic: return "dynamic";
    case BodyKind::Sphere: return "sphere";
    case BodyKind::None: break;
  }
  return "none";
}

std::optional<BodyKind> bodyKindFromName(const std::string& name) {
  if (name == "none") return BodyKind::None;
  if (name == "static") return BodyKind::Static;
  if (name == "dynamic") return BodyKind::Dynamic;
  if (name == "sphere") return BodyKind::Sphere;
  return std::nullopt;
}

// Reads a positive whole handle. 0 is not an entity, and neither is a
// negative number or a fractional one.
bool parseHandle(const std::string& token, EntityHandle& out) {
  if (token.empty()) return false;
  for (const char c : token) {
    if (c < '0' || c > '9') return false;
  }
  try {
    const unsigned long value = std::stoul(token);
    if (value == 0UL || value > static_cast<unsigned long>(std::numeric_limits<EntityHandle>::max())) {
      return false;
    }
    out = static_cast<EntityHandle>(value);
    return true;
  } catch (...) {
    return false;
  }
}

// Reads tokens[i+1 .. i+3] as a Vec3 and advances i past them.
bool parseVec3(const std::vector<std::string>& tokens, usize& i, Vec3& out) {
  if (i + 3U >= tokens.size()) return false;
  f64 x = 0.0, y = 0.0, z = 0.0;
  if (!parseF64Token(tokens[i + 1U], x) || !parseF64Token(tokens[i + 2U], y) ||
      !parseF64Token(tokens[i + 3U], z))
    return false;
  out = Vec3{x, y, z};
  i += 4U;
  return true;
}

// Deterministic shortest-ish formatting: guarantees byte-stable round-trips.
std::string format(f64 value, int precision) {
  std::ostringstream stream;
  stream << std::setprecision(precision) << value;
  return stream.str();
}

std::string quoteName(const std::string& name) {
  std::string out;
  out.reserve(name.size() + 2U);
  out += '"';
  for (const char c : name) {
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  out += '"';
  return out;
}

const char* meshName(MeshKind kind) {
  switch (kind) {
    case MeshKind::Cube: return "cube";
    case MeshKind::Plane: return "plane";
    case MeshKind::Sphere: return "sphere";
  }
  return "cube";
}

std::optional<MeshKind> meshKind(const std::string& token) {
  if (token == "cube") return MeshKind::Cube;
  if (token == "plane") return MeshKind::Plane;
  if (token == "sphere") return MeshKind::Sphere;
  return std::nullopt;
}

}  // namespace

static bool saveScene(const Scene& scene, std::string& out, int precision) {
  // The oldest version that can express this scene. Every scene saved before
  // ids existed, and every scene that has never had an object deleted and
  // carries no motor, still writes exactly the same bytes it always did.
  const bool withIds = needsIds(scene);
  const i32 version = versionFor(scene, withIds);
  std::ostringstream stream;
  stream << headerFor(version) << '\n';
  scene.forEach([&stream, withIds, precision](EntityHandle handle, const EntityData& entity) {
    const Transform& t = entity.transform;
    stream << "e " << quoteName(entity.name);
    if (withIds) stream << " id " << handle;
    stream << " mesh " << meshName(entity.mesh);
    if (!entity.meshFile.empty()) stream << " meshfile " << quoteName(entity.meshFile);
    if (!entity.texture.empty()) stream << " texture " << quoteName(entity.texture);
    stream << " pos " << format(t.position.x, precision) << ' ' << format(t.position.y, precision) << ' ' << format(t.position.z, precision);
    stream << " scale " << format(t.scale.x, precision) << ' ' << format(t.scale.y, precision) << ' ' << format(t.scale.z, precision);
    // Rotation (the Unity-style rotate tool). Written only when the entity
    // is actually turned, so every scene saved before this existed still
    // saves byte-identically.
    const Quat& r = t.rotation;
    if (r.x != 0.0 || r.y != 0.0 || r.z != 0.0 || r.w != 1.0) {
      stream << " rot " << format(r.x, precision) << ' ' << format(r.y, precision) << ' ' << format(r.z, precision) << ' ' << format(r.w, precision);
    }
    stream << " color " << format(entity.color.x, precision) << ' ' << format(entity.color.y, precision) << ' '
           << format(entity.color.z, precision);
    stream << " rough " << format(entity.roughness, precision);
    if (entity.metallic != 0.0) stream << " metal " << format(entity.metallic, precision);
    if (entity.emissive.x != 0.0 || entity.emissive.y != 0.0 || entity.emissive.z != 0.0) {
      stream << " emissive " << format(entity.emissive.x, precision) << ' ' << format(entity.emissive.y, precision) << ' '
             << format(entity.emissive.z, precision);
    }
    if (entity.alpha != 1.0) stream << " alpha " << format(entity.alpha, precision);
    if (entity.clearcoat != 0.0) stream << " coat " << format(entity.clearcoat, precision);
    if (entity.wetness != 0.0) stream << " wet " << format(entity.wetness, precision);
    if (entity.reflectivity != 0.0) stream << " refl " << format(entity.reflectivity, precision);
    // Components (stage 31). Each is optional, so a scene that uses none
    // of them saves byte-identically to before they existed.
    for (const std::string& tag : entity.tags) stream << " tag " << quoteName(tag);
    if (entity.body.has_value()) {
      const BodyComponent& b = *entity.body;
      stream << " body " << bodyKindName(b.kind) << ' ' << format(b.mass, precision) << ' ' << format(b.friction, precision) << ' '
             << format(b.restitution, precision) << ' ' << format(b.radius, precision);
      if (b.density > 0.0) stream << " density " << format(b.density, precision);
    }
    if (entity.ai.has_value()) stream << " ai-power " << format(entity.ai->power, precision);
    // Character motor (scene v3): how this entity walks.
    if (entity.motor.has_value()) {
      const CharacterMotorComponent& motor = *entity.motor;
      stream << " motor " << format(motor.maxSpeed, precision) << ' ' << format(motor.acceleration, precision) << ' '
             << format(motor.airControl, precision) << ' ' << format(motor.jumpSpeed, precision) << ' ' << format(motor.turnRate, precision);
    }
    for (const AnimationComponent& clip : entity.animations) {
      stream << " anim " << quoteName(clip.clip) << ' ' << quoteName(clip.trigger) << ' '
             << (clip.loop ? "loop" : "once") << ' ' << format(clip.speed, precision) << ' '
             << quoteName(clip.clipFile.empty() ? "-" : clip.clipFile);
    }
    // Rig bones (stage 35): name, parent, from, to, thickness, swing.
    for (const RigBone& bone : entity.rig) {
      stream << " bone " << quoteName(bone.name) << ' ' << quoteName(bone.parent.empty() ? "-" : bone.parent)
             << ' ' << format(bone.from.x, precision) << ' ' << format(bone.from.y, precision) << ' ' << format(bone.from.z, precision) << ' '
             << format(bone.to.x, precision) << ' ' << format(bone.to.y, precision) << ' ' << format(bone.to.z, precision) << ' '
             << format(bone.thickness, precision) << ' ' << format(bone.swing, precision);
    }
    for (const SoundComponent& sound : entity.sounds) {
      stream << " sound " << quoteName(sound.sound) << ' ' << quoteName(sound.trigger) << ' '
             << format(sound.volume, precision);
    }
    // Dialogue (phase 3): one line per component, all four fields or none.
    for (const DialogueComponent& line : entity.dialogue) {
      stream << " say " << quoteName(line.line) << ' ' << quoteName(line.trigger) << ' '
             << format(line.volume, precision) << ' ' << format(line.holdSeconds, precision);
    }
    // Camera target (phase 3): what the camera should look at, if the world
    // says so. Written only when present, so no old file grows a line.
    if (entity.cameraTarget.has_value()) {
      const CameraTargetComponent& target = *entity.cameraTarget;
      stream << " camtarget " << format(target.weight, precision) << ' ' << (target.whilePlaying ? "play" : "edit")
             << ' ' << format(target.offset.x, precision) << ' ' << format(target.offset.y, precision) << ' '
             << format(target.offset.z, precision);
    }
    stream << '\n';
  });
  if (scene.demoShot.has_value()) {
    stream << "# demo " << format(scene.demoShot->aim, precision) << ' ' << format(scene.demoShot->power, precision) << '\n';
  }
  out = stream.str();
  return true;
}

bool SceneIO::save(const Scene& scene, std::string& out) { return saveScene(scene,out,9); }
bool SceneIO::saveExact(const Scene& scene, std::string& out) {
  return saveScene(scene,out,std::numeric_limits<f64>::max_digits10);
}

bool SceneIO::saveToFile(const Scene& scene, const std::string& path) {
  std::string text;
  if (!save(scene, text)) return false;
  std::ofstream file(path, std::ios::binary);
  if (!file) return false;
  file << text;
  return static_cast<bool>(file);
}

bool SceneIO::load(const std::string& text, Scene& out, std::string& error) {
  LoadReport ignored;
  return load(text, out, error, ignored);
}

bool SceneIO::load(const std::string& text, Scene& out, std::string& error, LoadReport& report) {
  report = LoadReport{};
  Scene result;
  std::istringstream stream(text);
  std::string rawLine;
  usize lineNumber = 0U;
  std::vector<std::string> ignoredKeywords;
  while (std::getline(stream, rawLine)) {
    ++lineNumber;
    const std::string line = trimmed(rawLine);
    if (line.empty()) continue;
    if (line[0] == '#') {
      // The version line. A world file can carry more than one (WorldIO
      // writes its own header and embeds the scene text), so the highest
      // one seen wins: the file as a whole is as new as its newest part.
      const i32 declared = versionOfHeader(line);
      if (declared != 0) {
        report.version = std::max(report.version, declared);
        if (declared > kVersion) {
          error = "scene file version " + std::to_string(declared) +
                  " is newer than this engine understands (" + std::to_string(kVersion) + ")";
          return false;
        }
        continue;
      }
      // Comments are ignored except "# demo <aim> <power>".
      const std::string body = trimmed(line.substr(1));
      const std::vector<std::string> tokens = tokenizeLine(body);
      if (tokens.size() >= 3U && tokens[0] == "demo") {
        f64 aim = 0.0;
        f64 power = 0.0;
        if (parseF64Token(tokens[1], aim) && parseF64Token(tokens[2], power)) {
          result.demoShot = DemoShot{aim, power};
        }
      }
      continue;
    }
    const std::vector<std::string> tokens = tokenizeLine(line);
    if (tokens.empty() || tokens[0] != "e" || tokens.size() < 2U) continue;

    EntityData entity;
    entity.name = tokens[1];
    EntityHandle wantedId = kNullEntity;  // v2: the id the file asks for
    bool complete = true;
    std::string dropped;  // why the line was thrown away, for the report
    usize i = 2U;
    while (i < tokens.size() && complete) {
      const std::string& keyword = tokens[i];
      if (keyword == "id") {
        if (i + 1U >= tokens.size() || !parseHandle(tokens[i + 1U], wantedId)) {
          complete = false;
          dropped = "id is not a positive whole number";
          break;
        }
        i += 2U;
        continue;
      }
      if (keyword == "mesh" && i + 1U < tokens.size()) {
        const auto kind = meshKind(tokens[i + 1U]);
        if (!kind.has_value()) {
          complete = false;  // unknown mesh kind: ignore the entity line
          dropped = "unknown mesh kind '" + tokens[i + 1U] + "'";
          break;
        }
        entity.mesh = *kind;
        i += 2U;
        continue;
      }
      if (keyword == "meshfile" && i + 1U < tokens.size()) {
        entity.meshFile = tokens[i + 1U];
        i += 2U;
        continue;
      }
      if (keyword == "texture" && i + 1U < tokens.size()) {
        entity.texture = tokens[i + 1U];
        i += 2U;
        continue;
      }
      if (keyword == "tag" && i + 1U < tokens.size()) {
        entity.addTag(tokens[i + 1U]);
        i += 2U;
        continue;
      }
      if (keyword == "body") {
        // body <kind> <mass> <friction> <restitution> <radius> — all of it
        // or none, like every other multi-value line in the project.
        if (i + 5U >= tokens.size()) {
          complete = false;
          break;
        }
        const auto kind = bodyKindFromName(tokens[i + 1U]);
        BodyComponent component;
        f64 mass = 0.0;
        f64 friction = 0.0;
        f64 restitution = 0.0;
        f64 radius = 0.0;
        if (!kind.has_value() || !parseF64Token(tokens[i + 2U], mass) ||
            !parseF64Token(tokens[i + 3U], friction) || !parseF64Token(tokens[i + 4U], restitution) ||
            !parseF64Token(tokens[i + 5U], radius)) {
          complete = false;
          break;
        }
        component.kind = *kind;
        component.mass = mass;
        component.friction = friction;
        component.restitution = restitution;
        component.radius = radius;
        entity.body = component;
        i += 6U;
        continue;
      }
      if (keyword == "density") {
        f64 density = 0.0;
        if (!entity.body.has_value() || i + 1U >= tokens.size() || !parseF64Token(tokens[i + 1U], density) ||
            density <= 0.0 || density > 1000000.0) {
          complete = false;
          break;
        }
        entity.body->density = density;
        i += 2U;
        continue;
      }
      if (keyword == "ai-power") {
        CharacterAiComponent ai;
        if (i + 1U >= tokens.size() || !parseF64Token(tokens[i + 1U], ai.power) ||
            ai.power < 0.0 || ai.power > 1.0) {
          complete = false;
          break;
        }
        entity.ai = ai;
        i += 2U;
        continue;
      }
      if (keyword == "motor") {
        // motor <speed> <accel> <air> <jump> <turn> — character walking.
        if (i + 5U >= tokens.size()) {
          complete = false;
          break;
        }
        CharacterMotorComponent motor;
        if (!parseF64Token(tokens[i + 1U], motor.maxSpeed) ||
            !parseF64Token(tokens[i + 2U], motor.acceleration) ||
            !parseF64Token(tokens[i + 3U], motor.airControl) ||
            !parseF64Token(tokens[i + 4U], motor.jumpSpeed) ||
            !parseF64Token(tokens[i + 5U], motor.turnRate)) {
          complete = false;
          break;
        }
        entity.motor = motor;
        i += 6U;
        continue;
      }
      if (keyword == "anim") {
        if (i + 4U >= tokens.size()) {
          complete = false;
          break;
        }
        AnimationComponent clip;
        f64 speed = 1.0;
        if (!parseF64Token(tokens[i + 4U], speed)) {
          complete = false;
          break;
        }
        clip.clip = tokens[i + 1U];
        clip.trigger = tokens[i + 2U];
        clip.loop = tokens[i + 3U] == "loop";
        clip.speed = speed;
        // Optional fifth field (written since 0.31): the FBX the clip lives
        // in when it is not the entity's own model. Old four-field lines keep
        // their meaning, because a line keyword can never be a file path.
        if (i + 5U < tokens.size() && tokens[i + 5U] != "e" && tokens[i + 5U] != "anim" &&
            tokens[i + 5U] != "bone" && tokens[i + 5U] != "body" && tokens[i + 5U] != "motor" &&
            tokens[i + 5U] != "sound" && tokens[i + 5U] != "say" && tokens[i + 5U] != "tag" &&
            tokens[i + 5U] != "camera" && tokens[i + 5U] != "mesh" && tokens[i + 5U] != "pos" &&
            tokens[i + 5U] != "scale" && tokens[i + 5U] != "color" && tokens[i + 5U] != "rough") {
          if (tokens[i + 5U] != "-") clip.clipFile = tokens[i + 5U];
          i += 6U;
        } else {
          i += 5U;
        }
        entity.animations.push_back(clip);
        continue;
      }
      if (keyword == "bone") {
        // All ten fields or none, like every other multi-value line here.
        if (i + 10U >= tokens.size()) {
          complete = false;
          break;
        }
        RigBone bone;
        f64 fx = 0.0, fy = 0.0, fz = 0.0, tx = 0.0, ty = 0.0, tz = 0.0, thick = 0.0, swing = 0.0;
        if (!parseF64Token(tokens[i + 3U], fx) || !parseF64Token(tokens[i + 4U], fy) ||
            !parseF64Token(tokens[i + 5U], fz) || !parseF64Token(tokens[i + 6U], tx) ||
            !parseF64Token(tokens[i + 7U], ty) || !parseF64Token(tokens[i + 8U], tz) ||
            !parseF64Token(tokens[i + 9U], thick) || !parseF64Token(tokens[i + 10U], swing)) {
          complete = false;
          break;
        }
        bone.name = tokens[i + 1U];
        bone.parent = tokens[i + 2U] == "-" ? std::string() : tokens[i + 2U];
        bone.from = Vec3{fx, fy, fz};
        bone.to = Vec3{tx, ty, tz};
        bone.thickness = thick;
        bone.swing = swing;
        entity.rig.push_back(bone);
        i += 11U;
        continue;
      }
      if (keyword == "sound") {
        if (i + 3U >= tokens.size()) {
          complete = false;
          break;
        }
        SoundComponent sound;
        f64 volume = 1.0;
        if (!parseF64Token(tokens[i + 3U], volume)) {
          complete = false;
          break;
        }
        sound.sound = tokens[i + 1U];
        sound.trigger = tokens[i + 2U];
        sound.volume = volume;
        entity.sounds.push_back(sound);
        i += 4U;
        continue;
      }
      if (keyword == "say") {
        // say <line> <trigger> <volume> <hold> — a dialogue line.
        if (i + 4U >= tokens.size()) {
          complete = false;
          break;
        }
        DialogueComponent spoken;
        f64 volume = 1.0;
        f64 hold = 3.0;
        if (!parseF64Token(tokens[i + 3U], volume) || !parseF64Token(tokens[i + 4U], hold)) {
          complete = false;
          break;
        }
        spoken.line = tokens[i + 1U];
        spoken.trigger = tokens[i + 2U];
        spoken.volume = volume;
        spoken.holdSeconds = hold;
        entity.dialogue.push_back(spoken);
        i += 5U;
        continue;
      }
      if (keyword == "camtarget") {
        // camtarget <weight> play|edit <offset x y z>
        if (i + 5U >= tokens.size()) {
          complete = false;
          break;
        }
        CameraTargetComponent target;
        f64 weight = 1.0;
        f64 ox = 0.0, oy = 0.0, oz = 0.0;
        if (!parseF64Token(tokens[i + 1U], weight) || !parseF64Token(tokens[i + 3U], ox) ||
            !parseF64Token(tokens[i + 4U], oy) || !parseF64Token(tokens[i + 5U], oz)) {
          complete = false;
          break;
        }
        target.weight = weight;
        target.whilePlaying = tokens[i + 2U] == "play";
        target.offset = Vec3{ox, oy, oz};
        entity.cameraTarget = target;
        i += 6U;
        continue;
      }
      if (keyword == "pos") {
        Vec3 value;
        if (!parseVec3(tokens, i, value)) {
          complete = false;
          break;
        }
        entity.transform.position = value;
        continue;
      }
      if (keyword == "scale") {
        Vec3 value;
        if (!parseVec3(tokens, i, value)) {
          complete = false;
          break;
        }
        entity.transform.scale = value;
        continue;
      }
      if (keyword == "rot") {
        if (i + 4U >= tokens.size()) {
          complete = false;
          break;
        }
        f64 x = 0.0, y = 0.0, z = 0.0, w = 1.0;
        if (!parseF64Token(tokens[i + 1U], x) || !parseF64Token(tokens[i + 2U], y) ||
            !parseF64Token(tokens[i + 3U], z) || !parseF64Token(tokens[i + 4U], w)) {
          complete = false;
          break;
        }
        entity.transform.rotation = Quat{x, y, z, w}.normalized();
        i += 5U;
        continue;
      }
      if (keyword == "color") {
        Vec3 value;
        if (!parseVec3(tokens, i, value)) {
          complete = false;
          break;
        }
        entity.color = value;
        continue;
      }
      if (keyword == "rough" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.roughness = value;
        i += 2U;
        continue;
      }
      if (keyword == "metal" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.metallic = value;
        i += 2U;
        continue;
      }
      if (keyword == "emissive") {
        Vec3 value;
        if (!parseVec3(tokens, i, value)) {
          complete = false;
          break;
        }
        entity.emissive = value;
        continue;
      }
      if (keyword == "alpha" && i + 1U < tokens.size()) {
        f64 value = 1.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.alpha = value;
        i += 2U;
        continue;
      }
      if (keyword == "coat" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.clearcoat = value;
        i += 2U;
        continue;
      }
      if (keyword == "wet" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.wetness = value;
        i += 2U;
        continue;
      }
      if (keyword == "refl" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.reflectivity = value;
        i += 2U;
        continue;
      }
      if (keyword == "sss" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.subsurface = value;
        i += 2U;
        continue;
      }
      if (keyword == "sheen" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.sheen = value;
        i += 2U;
        continue;
      }
      if (keyword == "wind" && i + 1U < tokens.size()) {
        f64 value = 0.0;
        if (!parseF64Token(tokens[i + 1U], value)) {
          complete = false;
          break;
        }
        entity.wind = value;
        i += 2U;
        continue;
      }
      // Unknown keyword: skip it (tolerant), but remember it. A file written
      // by a newer engine lands here, and "which words did I not understand"
      // is the first question anybody asks about a scene that came out
      // smaller than it went in.
      //
      // Numbers are not remembered: an unknown keyword is followed by its
      // own values ("glow 3" would otherwise report "3" as a keyword), and
      // the word is what a person can act on.
      f64 unused = 0.0;
      if (!parseF64Token(tokens[i], unused)) ignoredKeywords.push_back(tokens[i]);
      ++i;
    }
    if (!complete) {
      if (dropped.empty() && i < tokens.size()) dropped = "cannot read the value of '" + tokens[i] + "'";
      // Partial line: ignored, exactly as before — but now with a reason, so
      // a broken file can say which line and which entity it lost.
      report.warnings.push_back("line " + std::to_string(lineNumber) + ": entity \"" + entity.name +
                                "\" ignored (" +
                                (dropped.empty() ? std::string("incomplete line") : dropped) + ")");
      continue;
    }
    // The file's own id when there is one (v2): a scene whose handles are not
    // 1..N must come back the way it left, or every later save renumbers it
    // and any reference to an entity becomes a reference to another entity.
    if (wantedId != kNullEntity) {
      if (result.restore(wantedId, entity)) {
        ++report.restoredIds;
      } else {
        report.warnings.push_back("line " + std::to_string(lineNumber) + ": entity \"" + entity.name +
                                  "\" asked for id " + std::to_string(wantedId) +
                                  ", which is already taken; it was given the next free one");
        result.create(entity);
        ++report.assignedIds;
      }
      continue;
    }
    result.create(entity);
    ++report.assignedIds;
  }
  std::sort(ignoredKeywords.begin(), ignoredKeywords.end());
  ignoredKeywords.erase(std::unique(ignoredKeywords.begin(), ignoredKeywords.end()), ignoredKeywords.end());
  report.ignoredKeywords = std::move(ignoredKeywords);
  // "Migrated" means this load had to INVENT something the file did not carry:
  // a v1 file has no ids, so its entities were numbered here, and a file with
  // a duplicate id had one repaired. A v2 file loaded by a v3 build is not a
  // migration — every feature it uses is understood as written, and rewriting
  // it would only renumber a file that was already exact. With a format where
  // each feature has its own version, "older than kVersion" stops being a
  // useful question; "did we have to make anything up" is.
  report.migrated = report.assignedIds > 0U;
  out = std::move(result);
  return true;
}

bool SceneIO::loadFromFile(const std::string& path, Scene& out, std::string& error) {
  LoadReport ignored;
  return loadFromFile(path, out, error, ignored);
}

bool SceneIO::loadFromFile(const std::string& path, Scene& out, std::string& error, LoadReport& report) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "cannot open scene file: " + path;
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  return load(buffer.str(), out, error, report);
}

}  // namespace kimia
