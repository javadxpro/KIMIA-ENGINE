#include "kimia/CharacterFormats.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace kimia {
namespace assets {
namespace {

constexpr usize kMaxFileBytes = 64U * 1024U * 1024U;
constexpr usize kMaxLineChars = 4096U;
constexpr usize kMaxBones = 1024U;
constexpr usize kMaxMeshes = 64U;
constexpr usize kMaxVertices = 1048576U;
constexpr usize kMaxTriangles = 1048576U;
constexpr usize kMaxMaterials = 256U;
constexpr usize kMaxTracks = 1024U;
constexpr usize kMaxKeys = 1048576U;
constexpr usize kMaxEvents = 1024U;

std::string formatNumber(f64 value) {
  char buffer[40];
  std::snprintf(buffer, sizeof(buffer), "%.17g", value);
  return std::string(buffer);
}

std::string formatFlag(bool value) { return value ? "true" : "false"; }

bool isNameToken(std::string_view token) {
  // Identifiers and FBX node names (which may carry ':' or '@'), but never
  // comment markers, path separators, whitespace or control characters.
  if (token.empty() || token.size() > 128U) return false;
  for (char c : token) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20U || u == 0x7FU) return false;
    if (c == '#' || c == '/' || c == '\\' || c == ';' || c == ' ' || c == '\t') {
      return false;
    }
  }
  return true;
}

bool isAssetPath(std::string_view token) {
  if (token.empty() || token.size() > 512U) return false;
  if (token[0] == '/') return false;
  for (char c : token) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20U || u == 0x7FU) return false;
    if (c == '\\' || c == ':' || c == ';') return false;
  }
  if (token.find("..") != std::string::npos) return false;
  return true;
}

// Span-based tokenizer (phase 45 perf): scans token bounds in place and
// materializes only the token strings, reusing the caller's vector (and its
// capacity) across lines. '#' starts a comment, even mid-token, exactly as
// the original char-by-char version behaved.
void tokenizeInto(std::string_view line, std::vector<std::string_view>& tokens) {
  tokens.clear();
  const usize count = line.size();
  usize i = 0U;
  while (i < count) {
    const char c = line[i];
    if (c == '#') break;
    if (c == ' ' || c == '\t' || c == '\r') {
      ++i;
      continue;
    }
    const usize begin = i;
    while (i < count) {
      const char d = line[i];
      if (d == ' ' || d == '\t' || d == '\r' || d == '#') break;
      ++i;
    }
    tokens.emplace_back(line.substr(begin, i - begin));
  }
}

bool parseFinite(std::string_view token, f64& out) {
  if (token.empty() || token.size() > 32U) return false;
  // std::from_chars: locale-independent and several times faster than
  // strtod. It accepts the decimal/scientific spellings the writers emit
  // (%.17g / generator output); hex-float literals strtod tolerated are
  // not part of the format and are now rejected like any garbled token.
  f64 value = 0.0;
  const char* const first = token.data();
  const char* const last = first + token.size();
  const auto result = std::from_chars(first, last, value);
  if (result.ec != std::errc() || result.ptr != last) return false;
  if (!std::isfinite(value)) return false;
  out = value;
  return true;
}

bool parseInteger(std::string_view token, i64& out) {
  if (token.empty() || token.size() > 20U) return false;
  i64 value = 0;
  const char* const first = token.data();
  const char* const last = first + token.size();
  const auto result = std::from_chars(first, last, value);
  if (result.ec != std::errc() || result.ptr != last) return false;
  out = value;
  return true;
}

bool parseIndex(std::string_view token, usize& out, usize limit) {
  i64 value = 0;
  if (!parseInteger(token, value)) return false;
  if (value < 0 || static_cast<u64>(value) >= static_cast<u64>(limit)) return false;
  out = static_cast<usize>(value);
  return true;
}

bool parseCount(std::string_view token, usize& out, usize limit) {
  i64 value = 0;
  if (!parseInteger(token, value)) return false;
  if (value < 0 || static_cast<u64>(value) > static_cast<u64>(limit)) return false;
  out = static_cast<usize>(value);
  return true;
}

// Whole-file read with a single allocation (phase 45 perf; the old
// ostringstream round-trip copied the file twice). False = cannot open/read.
bool readWholeFile(const std::string& path, std::string& out) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file) return false;
  const std::streampos end = file.tellg();
  if (end < 0) return false;
  const usize size = static_cast<usize>(end);
  out.assign(size, '\0');
  file.seekg(0);
  if (size > 0U && !file.read(out.data(), static_cast<std::streamsize>(size))) return false;
  return true;
}

class LineReader {
 public:
  explicit LineReader(const std::string& text) : text_(text) {}

  bool next(std::vector<std::string_view>& tokens, usize& lineNumber, std::string& error) {
    while (offset_ <= text_.size()) {
      const usize end = text_.find('\n', offset_);
      const usize length =
          (end == std::string::npos ? text_.size() : end) - offset_;
      if (length > kMaxLineChars) {
        error = "line exceeds 4096 characters";
        return false;
      }
      const std::string_view line(text_.data() + offset_, length);
      offset_ = (end == std::string::npos) ? text_.size() + 1U : end + 1U;
      ++lineNumber_;
      lineNumber = lineNumber_;
      if (offset_ > text_.size() && line.empty()) {
        tokens.clear();
        return false;  // clean EOF
      }
      tokenizeInto(line, tokens);
      if (!tokens.empty()) return true;
      if (offset_ > text_.size()) return false;
    }
    tokens.clear();
    return false;
  }

 private:
  const std::string& text_;
  usize offset_ = 0;
  usize lineNumber_ = 0;
};

bool failAt(std::string& error, usize line, const char* message) {
  error = "line " + std::to_string(line) + ": " + message;
  return false;
}

bool parseHeaderField(const std::vector<std::string_view>& tokens, CharacterHeader& header,
                      bool& seenUnits, bool& seenHandedness, bool& seenUpAxis,
                      usize line, std::string& error) {
  const std::string_view key = std::string(tokens[0]);
  if (key == "name") {
    if (tokens.size() != 2U || !isNameToken(tokens[1])) {
      return failAt(error, line, "bad name");
    }
    header.name = std::string(tokens[1]);
    return true;
  }
  if (key == "units") {
    if (tokens.size() != 2U || seenUnits) return failAt(error, line, "bad units");
    if (tokens[1] == "meters") header.units = CharacterUnits::Meters;
    else if (tokens[1] == "centimeters") header.units = CharacterUnits::Centimeters;
    else return failAt(error, line, "units must be meters|centimeters");
    seenUnits = true;
    return true;
  }
  if (key == "handedness") {
    if (tokens.size() != 2U || seenHandedness) return failAt(error, line, "bad handedness");
    if (tokens[1] == "right") header.handedness = CharacterHandedness::Right;
    else if (tokens[1] == "left") header.handedness = CharacterHandedness::Left;
    else return failAt(error, line, "handedness must be right|left");
    seenHandedness = true;
    return true;
  }
  if (key == "upaxis") {
    if (tokens.size() != 2U || seenUpAxis) return failAt(error, line, "bad upaxis");
    if (tokens[1] == "y") header.upAxis = CharacterUpAxis::Y;
    else if (tokens[1] == "z") header.upAxis = CharacterUpAxis::Z;
    else return failAt(error, line, "upaxis must be y|z");
    seenUpAxis = true;
    return true;
  }
  return false;  // not a header field
}

bool parseTransformTokens(const std::vector<std::string_view>& tokens, usize start,
                          Transform3D& out, usize line, std::string& error) {
  if (tokens.size() != start + 10U) return failAt(error, line, "transform needs 10 numbers");
  f64 values[10];
  for (usize i = 0; i < 10U; ++i) {
    if (!parseFinite(tokens[start + i], values[i])) {
      return failAt(error, line, "nonfinite or malformed number");
    }
  }
  out.position = Vec3{values[0], values[1], values[2]};
  out.rotation = Quat{values[3], values[4], values[5], values[6]};
  out.scale = Vec3{values[7], values[8], values[9]};
  const f64 length = std::sqrt(out.rotation.x * out.rotation.x +
                               out.rotation.y * out.rotation.y +
                               out.rotation.z * out.rotation.z +
                               out.rotation.w * out.rotation.w);
  if (!(length > 0.999 && length < 1.001)) {
    return failAt(error, line, "quaternion is not unit length (1e-3)");
  }
  out.rotation = out.rotation.normalized();
  return true;
}

std::string writeTransformTokens(const Transform3D& t) {
  return formatNumber(t.position.x) + " " + formatNumber(t.position.y) + " " +
         formatNumber(t.position.z) + " " + formatNumber(t.rotation.x) + " " +
         formatNumber(t.rotation.y) + " " + formatNumber(t.rotation.z) + " " +
         formatNumber(t.rotation.w) + " " + formatNumber(t.scale.x) + " " +
         formatNumber(t.scale.y) + " " + formatNumber(t.scale.z);
}

bool skipExtensionSection(LineReader& reader, usize& line, std::string& error) {
  std::vector<std::string_view> tokens;
  while (reader.next(tokens, line, error)) {
    if (tokens.size() == 1U && tokens[0] == "end") return true;
  }
  return failAt(error, line, "x- section without end");
}

bool fileExistsUnder(const std::string& root, std::string_view relative) {
  std::string joined = root;
  if (!joined.empty()) joined += '/';
  joined.append(relative);
  std::ifstream file(joined, std::ios::binary);
  return file.good();
}

}  // namespace

bool parseCharacterText(const std::string& text, CharacterAsset& out,
                        std::string& error,
                        const CharacterLoadOptions& options) {
  error.clear();
  if (text.size() > kMaxFileBytes) {
    error = "file exceeds 64 MiB";
    return false;
  }
  CharacterAsset asset;
  LineReader reader(text);
  std::vector<std::string_view> tokens;
  usize line = 0;
  if (!reader.next(tokens, line, error)) {
    error = "empty file";
    return false;
  }
  if (tokens.size() != 2U || tokens[0] != "kchar" || tokens[1] != "1") {
    return failAt(error, line, "expected 'kchar 1' header");
  }

  bool seenUnits = false, seenHandedness = false, seenUpAxis = false;
  bool seenSkeleton = false, seenHair = false;
  std::vector<std::string> meshOrder;
  while (reader.next(tokens, line, error)) {
    const std::string_view key = std::string(tokens[0]);
    if (parseHeaderField(tokens, asset.header, seenUnits, seenHandedness,
                         seenUpAxis, line, error)) {
      continue;
    }
    if (!error.empty()) return false;
    if (key.rfind("x-", 0) == 0) {
      if (!skipExtensionSection(reader, line, error)) return false;
      continue;
    }
    if (key == "skeleton") {
      if (seenSkeleton) return failAt(error, line, "duplicate skeleton");
      seenSkeleton = true;
      if (tokens.size() != 1U) return failAt(error, line, "skeleton takes no arguments");
      for (;;) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "skeleton without end");
        if (tokens.size() == 1U && tokens[0] == "end") break;
        if (tokens.size() != 13U || tokens[0] != "bone") {
          return failAt(error, line, "expected 'bone' line");
        }
        if (asset.skeleton.bones.size() >= kMaxBones) {
          return failAt(error, line, "too many bones");
        }
        if (!isNameToken(tokens[1])) return failAt(error, line, "bad bone name");
        for (const Bone& existing : asset.skeleton.bones) {
          if (existing.name == tokens[1]) return failAt(error, line, "duplicate bone name");
        }
        i64 parent = 0;
        if (!parseInteger(tokens[2], parent)) return failAt(error, line, "bad parent index");
        const i64 index = static_cast<i64>(asset.skeleton.bones.size());
        if (parent != -1 && (parent < 0 || parent >= index)) {
          return failAt(error, line, "parent must be -1 or an earlier bone");
        }
        Bone bone;
        bone.name = std::string(tokens[1]);
        bone.parent = static_cast<i32>(parent);
        if (!parseTransformTokens(tokens, 3U, bone.restPose, line, error)) return false;
        asset.skeleton.bones.push_back(bone);
      }
      continue;
    }
    if (key == "mesh") {
      if (meshOrder.size() >= kMaxMeshes) return failAt(error, line, "too many meshes");
      usize vertexCount = 0, triangleCount = 0;
      if (tokens.size() != 4U || !isNameToken(tokens[1]) ||
          !parseCount(tokens[2], vertexCount, kMaxVertices) ||
          !parseCount(tokens[3], triangleCount, kMaxTriangles)) {
        return failAt(error, line, "mesh needs name vertexCount triangleCount");
      }
      for (const std::string& existing : meshOrder) {
        if (existing == tokens[1]) return failAt(error, line, "duplicate mesh name");
      }
      CharacterPart part;
      part.name = std::string(tokens[1]);
      part.mesh.positions.reserve(vertexCount);
      part.mesh.normals.reserve(vertexCount);
      part.mesh.indices.reserve(triangleCount * 3U);
      usize state = 0;  // 0 = v, 1 = n, 2 = t?, 3 = i
      usize vSeen = 0, nSeen = 0, tSeen = 0, iSeen = 0;
      for (;;) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "mesh without end");
        if (tokens.size() == 1U && tokens[0] == "end") break;
        if (tokens.empty()) continue;
        const std::string_view sub = std::string(tokens[0]);
        f64 a = 0, b = 0, c = 0;
        if (sub == "material") {
          if (state != 0 || tokens.size() != 2U || !isNameToken(tokens[1])) {
            return failAt(error, line, "bad material line");
          }
          part.mesh.materialName = std::string(tokens[1]);
          continue;
        }
        if (sub == "v") {
          if (state > 0) return failAt(error, line, "v out of order");
          if (tokens.size() != 4U) return failAt(error, line, "bad vertex");
          if (!parseFinite(tokens[1], a) || !parseFinite(tokens[2], b) ||
              !parseFinite(tokens[3], c)) {
            return failAt(error, line, "nonfinite or malformed number");
          }
          part.mesh.positions.push_back(Vec3{a, b, c});
          ++vSeen;
          if (vSeen == vertexCount) state = 1;
          continue;
        }
        if (sub == "n") {
          if (state == 0) return failAt(error, line, "vertex/normal count mismatch");
          if (state != 1) return failAt(error, line, "n out of order");
          if (tokens.size() != 4U) return failAt(error, line, "bad normal");
          if (!parseFinite(tokens[1], a) || !parseFinite(tokens[2], b) ||
              !parseFinite(tokens[3], c)) {
            return failAt(error, line, "nonfinite or malformed number");
          }
          part.mesh.normals.push_back(Vec3{a, b, c});
          ++nSeen;
          if (nSeen == vertexCount) state = 2;
          continue;
        }
        if (sub == "t") {
          if (state != 2) return failAt(error, line, "t out of order");
          if (tokens.size() != 3U) return failAt(error, line, "bad uv");
          if (!parseFinite(tokens[1], a) || !parseFinite(tokens[2], b)) {
            return failAt(error, line, "nonfinite or malformed number");
          }
          part.mesh.uvs.push_back(Vec2{a, b});
          ++tSeen;
          if (tSeen == vertexCount) state = 3;
          continue;
        }
        if (sub == "i") {
          if (state != 2 && state != 3) return failAt(error, line, "i out of order");
          if (state == 2 && vertexCount > 0U) state = 3;  // no UVs present
          if (tokens.size() != 4U) return failAt(error, line, "bad triangle");
          u32 indices[3];
          for (usize k = 0; k < 3U; ++k) {
            usize index = 0;
            if (!parseIndex(tokens[1 + k], index, vertexCount)) {
              return failAt(error, line, "index out of range");
            }
            indices[k] = static_cast<u32>(index);
          }
          part.mesh.indices.push_back(indices[0]);
          part.mesh.indices.push_back(indices[1]);
          part.mesh.indices.push_back(indices[2]);
          ++iSeen;
          if (iSeen > triangleCount) return failAt(error, line, "too many triangles");
          continue;
        }
        return failAt(error, line, "unknown mesh keyword");
      }
      if (vSeen != vertexCount || nSeen != vertexCount) {
        return failAt(error, line, "vertex/normal count mismatch");
      }
      if (tSeen != 0U && tSeen != vertexCount) return failAt(error, line, "uv count mismatch");
      if (iSeen != triangleCount) return failAt(error, line, "triangle count mismatch");
      meshOrder.push_back(part.name);
      asset.parts.push_back(std::move(part));
      continue;
    }
    if (key == "skin") {
      if (tokens.size() != 2U || !isNameToken(tokens[1])) {
        return failAt(error, line, "skin needs a mesh name");
      }
      CharacterPart* part = nullptr;
      for (CharacterPart& candidate : asset.parts) {
        if (candidate.name == tokens[1]) part = &candidate;
      }
      if (part == nullptr) return failAt(error, line, "skin for unknown mesh");
      if (!part->skins.empty()) return failAt(error, line, "duplicate skin block");
      const usize vertexCount = part->mesh.positions.size();
      part->skins.resize(vertexCount);
      for (usize v = 0; v < vertexCount; ++v) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "skin without end");
        if (tokens.size() == 1U && tokens[0] == "end") {
          return failAt(error, line, "skin has too few vertices");
        }
        if (tokens.size() < 3U || (tokens.size() % 2U) != 1U || tokens.size() > 9U) {
          return failAt(error, line, "bad skin line");
        }
        usize vertexIndex = 0;
        if (!parseIndex(tokens[0], vertexIndex, vertexCount) || vertexIndex != v) {
          return failAt(error, line, "skin vertices must be in order");
        }
        VertexSkin skin;
        f64 total = 0.0;
        const usize pairs = (tokens.size() - 1U) / 2U;
        for (usize p = 0; p < pairs; ++p) {
          usize boneIndex = 0;
          f64 weight = 0.0;
          if (!parseIndex(tokens[1U + p * 2U], boneIndex, asset.skeleton.bones.size() ? asset.skeleton.bones.size() : 1U) ||
              !parseFinite(tokens[2U + p * 2U], weight) || weight < 0.0) {
            return failAt(error, line, "bad skin influence");
          }
          if (asset.skeleton.bones.empty()) {
            return failAt(error, line, "skin without skeleton");
          }
          skin.bones[p] = static_cast<u32>(boneIndex);
          skin.weights[p] = weight;
          total += weight;
        }
        if (!(total > 0.999999 && total < 1.000001)) {
          return failAt(error, line, "skin weights must sum to 1");
        }
        part->skins[v] = skin;
      }
      if (!reader.next(tokens, line, error) || tokens.size() != 1U || tokens[0] != "end") {
        return failAt(error, line, "skin has too many vertices");
      }
      continue;
    }
    if (key == "material") {
      if (tokens.size() != 2U || !isNameToken(tokens[1])) {
        return failAt(error, line, "material needs a name");
      }
      if (asset.materials.size() >= kMaxMaterials) {
        return failAt(error, line, "too many materials");
      }
      for (const MaterialData& existing : asset.materials) {
        if (existing.name == tokens[1]) return failAt(error, line, "duplicate material");
      }
      MaterialData material;
      material.name = std::string(tokens[1]);
      for (;;) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "material without end");
        if (tokens.size() == 1U && tokens[0] == "end") break;
        if (tokens[0] == "albedo") {
          f64 a = 0, b = 0, c = 0;
          if (tokens.size() != 4U || !parseFinite(tokens[1], a) ||
              !parseFinite(tokens[2], b) || !parseFinite(tokens[3], c)) {
            return failAt(error, line, "bad albedo");
          }
          material.color = Vec3{a, b, c};
        } else if (tokens[0] == "albedo_texture") {
          if (tokens.size() != 2U || !isAssetPath(tokens[1])) {
            return failAt(error, line, "bad albedo_texture path");
          }
          if (options.requireTextureFiles &&
              !fileExistsUnder(options.assetRoot, tokens[1])) {
            return failAt(error, line, "albedo_texture file not found");
          }
          material.texturePath = std::string(tokens[1]);
        } else {
          return failAt(error, line, "unknown material keyword");
        }
      }
      asset.materials.push_back(material);
      continue;
    }
    if (key == "hair") {
      if (seenHair) return failAt(error, line, "duplicate hair line");
      seenHair = true;
      if (tokens.size() != 3U || !isAssetPath(tokens[1]) || !isNameToken(tokens[2])) {
        return failAt(error, line, "hair needs path and bone name");
      }
      asset.hairFile = std::string(tokens[1]);
      asset.hairBone = std::string(tokens[2]);
      continue;
    }
    return failAt(error, line, "unknown keyword");
  }
  if (!error.empty()) return false;
  if (!seenUnits) return failAt(error, line, "missing units");
  if (asset.parts.empty()) return failAt(error, line, "character has no mesh parts");

  // Derived data: inverse bind poses from the rest hierarchy (forward pass).
  for (usize i = 0; i < asset.skeleton.bones.size(); ++i) {
    Bone& bone = asset.skeleton.bones[i];
    const Mat4 world =
        (bone.parent == kNoParentBone)
            ? bone.restPose.toMat4()
            : asset.skeleton.bones[static_cast<usize>(bone.parent)].inverseBindPose.inverse() *
                  bone.restPose.toMat4();
    bone.inverseBindPose = world.inverse();
  }
  for (const CharacterPart& part : asset.parts) {
    if (!part.skins.empty() && part.skins.size() != part.mesh.positions.size()) {
      error = "skin count mismatch";
      return false;
    }
  }
  out = std::move(asset);
  error.clear();
  return true;
}

std::string writeCharacterText(const CharacterAsset& asset) {
  std::ostringstream text;
  text << "kchar 1\n";
  if (!asset.header.name.empty()) text << "name " << asset.header.name << "\n";
  text << "units "
       << (asset.header.units == CharacterUnits::Meters ? "meters" : "centimeters")
       << "\n";
  text << "handedness "
       << (asset.header.handedness == CharacterHandedness::Right ? "right" : "left")
       << "\n";
  text << "upaxis " << (asset.header.upAxis == CharacterUpAxis::Y ? "y" : "z") << "\n";
  if (!asset.skeleton.bones.empty()) {
    text << "skeleton\n";
    for (const Bone& bone : asset.skeleton.bones) {
      text << "bone " << bone.name << " " << bone.parent << " "
           << writeTransformTokens(bone.restPose) << "\n";
    }
    text << "end\n";
  }
  for (const CharacterPart& part : asset.parts) {
    const usize vertexCount = part.mesh.positions.size();
    const usize triangleCount = part.mesh.indices.size() / 3U;
    text << "mesh " << part.name << " " << vertexCount << " " << triangleCount << "\n";
    if (!part.mesh.materialName.empty()) {
      text << "material " << part.mesh.materialName << "\n";
    }
    for (const Vec3& v : part.mesh.positions) {
      text << "v " << formatNumber(v.x) << " " << formatNumber(v.y) << " "
           << formatNumber(v.z) << "\n";
    }
    for (const Vec3& n : part.mesh.normals) {
      text << "n " << formatNumber(n.x) << " " << formatNumber(n.y) << " "
           << formatNumber(n.z) << "\n";
    }
    if (!part.mesh.uvs.empty()) {
      for (const Vec2& uv : part.mesh.uvs) {
        text << "t " << formatNumber(uv.x) << " " << formatNumber(uv.y) << "\n";
      }
    }
    for (usize i = 0; i + 2U < part.mesh.indices.size() + 1U && i + 2U <= part.mesh.indices.size();
         i += 3U) {
      text << "i " << part.mesh.indices[i] << " " << part.mesh.indices[i + 1U] << " "
           << part.mesh.indices[i + 2U] << "\n";
    }
    text << "end\n";
    if (!part.skins.empty()) {
      text << "skin " << part.name << "\n";
      for (usize v = 0; v < part.skins.size(); ++v) {
        const VertexSkin& skin = part.skins[v];
        text << v;
        for (usize p = 0; p < kMaxBoneInfluences; ++p) {
          if (skin.weights[p] > 0.0) {
            text << " " << skin.bones[p] << " " << formatNumber(skin.weights[p]);
          }
        }
        text << "\n";
      }
      text << "end\n";
    }
  }
  for (const MaterialData& material : asset.materials) {
    text << "material " << material.name << "\n";
    text << "albedo " << formatNumber(material.color.x) << " "
         << formatNumber(material.color.y) << " " << formatNumber(material.color.z)
         << "\n";
    if (!material.texturePath.empty()) {
      text << "albedo_texture " << material.texturePath << "\n";
    }
    text << "end\n";
  }
  if (!asset.hairFile.empty()) {
    text << "hair " << asset.hairFile << " " << asset.hairBone << "\n";
  }
  return text.str();
}

bool loadCharacterFile(const std::string& path, CharacterAsset& out,
                       std::string& error, const CharacterLoadOptions& options) {
  std::string text;
  if (!readWholeFile(path, text)) {
    error = "cannot open character file";
    return false;
  }
  return parseCharacterText(text, out, error, options);
}

bool saveCharacterFile(const std::string& path, const CharacterAsset& asset,
                       std::string& error) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) {
    error = "cannot write character file";
    return false;
  }
  const std::string text = writeCharacterText(asset);
  file.write(text.data(), static_cast<std::streamsize>(text.size()));
  if (!file.good()) {
    error = "character write failed";
    return false;
  }
  error.clear();
  return true;
}

bool parseAnimationText(const std::string& text, KanimClip& out, std::string& error) {
  error.clear();
  if (text.size() > kMaxFileBytes) {
    error = "file exceeds 64 MiB";
    return false;
  }
  KanimClip clip;
  LineReader reader(text);
  std::vector<std::string_view> tokens;
  usize line = 0;
  if (!reader.next(tokens, line, error)) {
    error = "empty file";
    return false;
  }
  if (tokens.size() != 2U || tokens[0] != "kanim" || tokens[1] != "1") {
    return failAt(error, line, "expected 'kanim 1' header");
  }

  bool seenProfile = false, seenUnits = false, seenHandedness = false;
  bool seenUpAxis = false, seenDuration = false, seenLoop = false;
  while (reader.next(tokens, line, error)) {
    const std::string_view key = std::string(tokens[0]);
    if (key == "profile") {
      if (seenProfile || tokens.size() != 2U) return failAt(error, line, "bad profile");
      if (tokens[1] == "kimia") clip.profile = KanimProfile::Kimia;
      else if (tokens[1] == "fbx") clip.profile = KanimProfile::Fbx;
      else return failAt(error, line, "profile must be kimia|fbx");
      seenProfile = true;
      continue;
    }
    if (key == "name") {
      if (tokens.size() != 2U || !isNameToken(tokens[1])) {
        return failAt(error, line, "bad name");
      }
      clip.name = std::string(tokens[1]);
      continue;
    }
    if (key == "duration") {
      if (seenDuration || tokens.size() != 2U || !parseFinite(tokens[1], clip.duration) ||
          clip.duration < 0.0) {
        return failAt(error, line, "bad duration");
      }
      seenDuration = true;
      continue;
    }
    if (key == "loop") {
      if (seenLoop || tokens.size() != 2U) return failAt(error, line, "bad loop");
      if (tokens[1] == "true") clip.loop = true;
      else if (tokens[1] == "false") clip.loop = false;
      else return failAt(error, line, "loop must be true|false");
      seenLoop = true;
      continue;
    }
    if (key == "units" || key == "handedness" || key == "upaxis") {
      const bool handled = parseHeaderField(tokens, clip.header, seenUnits,
                                            seenHandedness, seenUpAxis, line, error);
      if (!handled && error.empty()) return failAt(error, line, "unknown keyword");
      if (!handled) return false;
      continue;
    }
    if (key.rfind("x-", 0) == 0) {
      if (!skipExtensionSection(reader, line, error)) return false;
      continue;
    }
    if (key == "track") {
      if (clip.tracks.size() >= kMaxTracks) return failAt(error, line, "too many tracks");
      if (tokens.size() != 2U || !isNameToken(tokens[1])) {
        return failAt(error, line, "track needs a bone name");
      }
      for (const KanimNamedTrack& existing : clip.tracks) {
        if (existing.bone == tokens[1]) return failAt(error, line, "duplicate track");
      }
      KanimNamedTrack track;
      track.bone = std::string(tokens[1]);
      f64 previousTime = -1.0;
      for (;;) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "track without end");
        if (tokens.size() == 1U && tokens[0] == "end") break;
        if (track.keys.size() >= kMaxKeys) return failAt(error, line, "too many keys");
        if (tokens.size() != 12U || tokens[0] != "key") {
          return failAt(error, line, "expected 'key' line");
        }
        BoneKey keyframe;
        if (!parseFinite(tokens[1], keyframe.time)) {
          return failAt(error, line, "bad key time");
        }
        if (!(keyframe.time > previousTime)) {
          return failAt(error, line, "key times must strictly increase");
        }
        previousTime = keyframe.time;
        if (!parseTransformTokens(tokens, 2U, keyframe.pose, line, error)) return false;
        track.keys.push_back(keyframe);
      }
      if (track.keys.empty()) return failAt(error, line, "track has no keys");
      clip.tracks.push_back(std::move(track));
      continue;
    }
    if (key == "event") {
      if (clip.events.size() >= kMaxEvents) return failAt(error, line, "too many events");
      if (tokens.size() < 3U || tokens.size() > 4U || !isNameToken(tokens[1])) {
        return failAt(error, line, "event needs name and time");
      }
      KanimEvent event;
      event.name = std::string(tokens[1]);
      if (!parseFinite(tokens[2], event.time)) return failAt(error, line, "bad event time");
      if (tokens.size() == 4U && !isNameToken(tokens[3])) {
        return failAt(error, line, "bad event label");
      }
      if (tokens.size() == 4U) event.label = std::string(tokens[3]);
      clip.events.push_back(event);
      continue;
    }
    if (key == "retarget") {
      if (tokens.size() != 1U) return failAt(error, line, "retarget takes no arguments");
      for (;;) {
        if (!reader.next(tokens, line, error)) return failAt(error, line, "retarget without end");
        if (tokens.size() == 1U && tokens[0] == "end") break;
        if (clip.retarget.size() >= kMaxEvents) return failAt(error, line, "too many map rows");
        if (tokens.size() != 3U || tokens[0] != "map" || !isNameToken(tokens[1]) ||
            !isNameToken(tokens[2])) {
          return failAt(error, line, "expected 'map from to'");
        }
        for (const KanimRetargetEntry& existing : clip.retarget) {
          if (existing.from == tokens[1]) return failAt(error, line, "duplicate map row");
        }
        clip.retarget.push_back(KanimRetargetEntry{std::string(tokens[1]), std::string(tokens[2])});
      }
      continue;
    }
    return failAt(error, line, "unknown keyword");
  }
  if (!error.empty()) return false;
  if (!seenProfile) return failAt(error, line, "missing profile");
  if (!seenDuration) return failAt(error, line, "missing duration");
  if (clip.profile == KanimProfile::Fbx && (!seenUnits || !seenHandedness || !seenUpAxis)) {
    return failAt(error, line, "profile fbx requires units, handedness and upaxis");
  }
  if (clip.tracks.empty()) return failAt(error, line, "clip has no tracks");
  for (const KanimNamedTrack& track : clip.tracks) {
    if (clip.duration == 0.0) {
      if (track.keys.size() != 1U || track.keys[0].time != 0.0) {
        error = "duration 0 requires exactly one key at time 0 per track";
        return false;
      }
    } else {
      for (const BoneKey& keyframe : track.keys) {
        if (keyframe.time < 0.0 || keyframe.time > clip.duration) {
          error = "key time outside 0..duration";
          return false;
        }
      }
    }
  }
  for (const KanimEvent& event : clip.events) {
    if (event.time < 0.0 || event.time > clip.duration) {
      error = "event time outside 0..duration";
      return false;
    }
  }
  out = std::move(clip);
  error.clear();
  return true;
}

std::string writeAnimationText(const KanimClip& clip) {
  std::ostringstream text;
  text << "kanim 1\n";
  text << "profile " << (clip.profile == KanimProfile::Kimia ? "kimia" : "fbx") << "\n";
  if (!clip.name.empty()) text << "name " << clip.name << "\n";
  text << "units "
       << (clip.header.units == CharacterUnits::Meters ? "meters" : "centimeters")
       << "\n";
  text << "handedness "
       << (clip.header.handedness == CharacterHandedness::Right ? "right" : "left")
       << "\n";
  text << "upaxis " << (clip.header.upAxis == CharacterUpAxis::Y ? "y" : "z") << "\n";
  text << "duration " << formatNumber(clip.duration) << "\n";
  text << "loop " << formatFlag(clip.loop) << "\n";
  for (const KanimNamedTrack& track : clip.tracks) {
    text << "track " << track.bone << "\n";
    for (const BoneKey& keyframe : track.keys) {
      text << "key " << formatNumber(keyframe.time) << " "
           << writeTransformTokens(keyframe.pose) << "\n";
    }
    text << "end\n";
  }
  for (const KanimEvent& event : clip.events) {
    text << "event " << event.name << " " << formatNumber(event.time);
    if (!event.label.empty()) text << " " << event.label;
    text << "\n";
  }
  if (!clip.retarget.empty()) {
    text << "retarget\n";
    for (const KanimRetargetEntry& entry : clip.retarget) {
      text << "map " << entry.from << " " << entry.to << "\n";
    }
    text << "end\n";
  }
  return text.str();
}

bool loadAnimationFile(const std::string& path, KanimClip& out, std::string& error) {
  std::string text;
  if (!readWholeFile(path, text)) {
    error = "cannot open animation file";
    return false;
  }
  return parseAnimationText(text, out, error);
}

bool saveAnimationFile(const std::string& path, const KanimClip& clip,
                       std::string& error) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) {
    error = "cannot write animation file";
    return false;
  }
  const std::string text = writeAnimationText(clip);
  file.write(text.data(), static_cast<std::streamsize>(text.size()));
  if (!file.good()) {
    error = "animation write failed";
    return false;
  }
  error.clear();
  return true;
}

bool bindKanimToSkeleton(const KanimClip& clip, const Skeleton& target,
                         AnimationClip& out, KanimApplyReport& report,
                         std::string& error) {
  if (!target.isValid()) {
    error = "target skeleton is invalid";
    return false;
  }
  AnimationClip bound;
  bound.name = clip.name;
  bound.duration = clip.duration;
  bound.loop = clip.loop;
  KanimApplyReport applied;
  for (const KanimNamedTrack& track : clip.tracks) {
    std::string resolved = track.bone;
    for (const KanimRetargetEntry& entry : clip.retarget) {
      if (entry.from == track.bone) {
        resolved = entry.to;
        break;
      }
    }
    const i32 index = target.findBone(resolved);
    if (index < 0) {
      applied.unmatchedTracks.push_back(track.bone);
      continue;
    }
    BoneTrack boneTrack;
    boneTrack.bone = index;
    boneTrack.keys = track.keys;
    bound.tracks.push_back(std::move(boneTrack));
    ++applied.matchedTracks;
  }
  if (applied.matchedTracks == 0U) {
    // The report still describes what was tried: callers diagnosing a bad
    // clip need the unmatched names precisely when the bind fails.
    report = std::move(applied);
    error = "no track matches the target skeleton";
    return false;
  }
  out = std::move(bound);
  report = std::move(applied);
  error.clear();
  return true;
}

bool animateToKanim(const AnimationClip& clip, const Skeleton& skeleton,
                    KanimProfile profile, const CharacterHeader& header,
                    KanimClip& out, std::string& error) {
  if (!skeleton.isValid()) {
    error = "skeleton is invalid";
    return false;
  }
  KanimClip converted;
  converted.header = header;
  converted.profile = profile;
  converted.name = clip.name;
  converted.duration = clip.duration;
  converted.loop = clip.loop;
  for (const BoneTrack& track : clip.tracks) {
    if (track.bone < 0 ||
        static_cast<usize>(track.bone) >= skeleton.bones.size()) {
      error = "track references a missing bone";
      return false;
    }
    if (track.keys.empty()) {
      error = "track has no keys";
      return false;
    }
    KanimNamedTrack named;
    named.bone = skeleton.bones[static_cast<usize>(track.bone)].name;
    named.keys = track.keys;
    converted.tracks.push_back(std::move(named));
  }
  if (converted.tracks.empty()) {
    error = "clip has no tracks";
    return false;
  }
  out = std::move(converted);
  error.clear();
  return true;
}

}  // namespace assets
}  // namespace kimia
