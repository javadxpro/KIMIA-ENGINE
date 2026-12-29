#include <kimia/AssetPipeline.h>
#include <kimia/TextFormat.h>

#include <kimia/VendoredWarnings.h>

// Vendored third-party code: keep strict warnings scoped to our own code, using
// the compiler-appropriate spelling (see kimia/VendoredWarnings.h — MSVC treats
// `#pragma GCC ...` as warning C4068 and /WX then fails the build).
KIMIA_VENDORED_WARNINGS_PUSH
#include <ufbx.h>
KIMIA_VENDORED_WARNINGS_POP

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <vector>

namespace kimia {
namespace assets {

namespace {

std::string lowercased(std::string value) {
  for (char& c : value) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return value;
}

std::string extension(const std::string& path) {
  const usize slash = path.find_last_of("/\\");
  const usize dot = path.find_last_of('.');
  if (dot == std::string::npos) return "";
  if (slash != std::string::npos && dot < slash) return "";
  return lowercased(path.substr(dot));
}

// "models/Dribble.fbx" -> "Dribble". Animation-only files lend their own
// name to a nameless animation stack.
std::string stemOf(const std::string& path) {
  const usize slash = path.find_last_of("/\\");
  const std::string file = slash == std::string::npos ? path : path.substr(slash + 1U);
  const usize dot = file.find_last_of('.');
  return dot == std::string::npos ? file : file.substr(0U, dot);
}

std::string directoryOf(const std::string& path) {
  const usize slash = path.find_last_of("/\\");
  if (slash == std::string::npos) return "";
  return path.substr(0, slash);
}

std::string joinPath(const std::string& dir, const std::string& name) {
  if (dir.empty()) return name;
  if (name.empty()) return dir;
  if (dir.back() == '/' || dir.back() == '\\') return dir + name;
  return dir + "/" + name;
}

bool isAbsolute(const std::string& path) {
  if (path.empty()) return false;
  if (path[0] == '/' || path[0] == '\\') return true;
  return path.size() >= 2U && path[1] == ':';  // Windows drive
}

// Normalizes a resolved path: backslashes to slashes, `./` segments dropped.
std::string normalizePath(const std::string& path) {
  std::string out;
  out.reserve(path.size());
  for (usize i = 0; i < path.size(); ++i) {
    const char c = path[i];
    if (c == '\\') {
      out.push_back('/');
      continue;
    }
    if (c == '.' && !out.empty() && out.back() == '/' && i + 1U < path.size() &&
        (path[i + 1U] == '/' || path[i + 1U] == '\\')) {
      continue;  // drop "." path segments
    }
    out.push_back(c);
  }
  return out;
}

bool readTextFile(const std::string& path, std::string& out, std::string& error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "cannot open file: " + path;
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  out = buffer.str();
  return true;
}

// File-name-safe material name for extracted texture files.
std::string sanitizedName(const std::string& name) {
  std::string out;
  for (char c : name) {
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    out.push_back(ok ? c : '_');
  }
  if (out.empty()) out = "material";
  return out;
}

Vec3 transformPoint(const ufbx_matrix& m, const ufbx_vec3& p) {
  return Vec3{
      m.m00 * p.x + m.m01 * p.y + m.m02 * p.z + m.m03,
      m.m10 * p.x + m.m11 * p.y + m.m12 * p.z + m.m13,
      m.m20 * p.x + m.m21 * p.y + m.m22 * p.z + m.m23,
  };
}

Vec3 transformDirection(const ufbx_matrix& m, const ufbx_vec3& d) {
  return Vec3{
      m.m00 * d.x + m.m01 * d.y + m.m02 * d.z,
      m.m10 * d.x + m.m11 * d.y + m.m12 * d.z,
      m.m20 * d.x + m.m21 * d.y + m.m22 * d.z,
  };
}

std::string ufbxString(const ufbx_string& s) { return std::string(s.data, s.length); }

// --- MTL (Wavefront material library) ---

// Tolerant parser for the subset we use: `newmtl`, `Kd` (diffuse color) and
// `map_Kd` (diffuse texture). All other statements are skipped. For
// `map_Kd`, the last token is the file name (option tokens like `-s` are
// ignored) — this matches the common exporters.
bool loadFromMTLText(const std::string& text, std::vector<MaterialData>& out, std::string& error) {
  out.clear();
  std::istringstream stream(text);
  std::string rawLine;
  usize current = 0U;
  bool hasCurrent = false;
  usize lineNumber = 0U;
  while (std::getline(stream, rawLine)) {
    ++lineNumber;
    const std::string line = trimmed(rawLine);
    if (line.empty() || line[0] == '#') continue;
    std::istringstream tokens(line);
    std::string keyword;
    tokens >> keyword;
    if (keyword == "newmtl") {
      std::string name;
      tokens >> name;
      if (name.empty()) continue;
      out.push_back(MaterialData{});
      out.back().name = name;
      current = out.size() - 1U;
      hasCurrent = true;
      continue;
    }
    if (!hasCurrent) continue;  // statements before the first newmtl are ignored
    if (keyword == "Kd") {
      f64 r = 0.0, g = 0.0, b = 0.0;
      std::string token;
      if (!(tokens >> token) || !parseF64Token(token, r)) continue;
      if (!(tokens >> token) || !parseF64Token(token, g)) continue;
      if (!(tokens >> token) || !parseF64Token(token, b)) continue;
      out[current].color = Vec3{r, g, b};
      continue;
    }
    if (keyword == "map_Kd") {
      std::vector<std::string> rest;
      std::string token;
      while (tokens >> token) rest.push_back(token);
      if (rest.empty()) continue;
      out[current].texturePath = rest.back();  // last token is the file name
      continue;
    }
    // Ka, Ks, Ns, d, illum, ...: skipped (tolerant).
  }
  static_cast<void>(lineNumber);
  if (out.empty()) {
    error = "MTL contains no materials";
    return false;
  }
  return true;
}

// --- FBX implementation (geometry + materials) ---

void writeEmbeddedTexture(const ufbx_texture* texture, const std::string& fbxPath, usize index,
                          std::string& outPath) {
  outPath.clear();
  if (texture == nullptr || texture->content.data == nullptr || texture->content.size <= 4U) return;
  const u8* bytes = static_cast<const u8*>(texture->content.data);
  const bool isPng = bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G';
  const bool isJpeg = bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF;
  if (!isPng && !isJpeg) return;  // unknown embedded format: keep only the path

  const usize slash = fbxPath.find_last_of("/\\");
  const usize dot = fbxPath.find_last_of('.');
  const std::string base = dot != std::string::npos && (slash == std::string::npos || dot > slash)
                               ? fbxPath.substr(0, dot)
                               : fbxPath;
  const std::string name = texture->name.length > 0U ? ufbxString(texture->name) : "texture";
  const std::string prefix = base + "_" + sanitizedName(name) + "_" + std::to_string(index);
  const std::string suffix = isPng ? ".png" : ".jpg";
  // Extraction is a side effect of opening an FBX. Never truncate an existing
  // user file: reuse an identical image, otherwise pick a different filename.
  // fopen's C11 x mode creates exclusively, also protecting against races.
  for (usize attempt = 0U; attempt < 1000U; ++attempt) {
    const std::string candidate = prefix + (attempt == 0U ? "" : "_" + std::to_string(attempt)) + suffix;
    std::ifstream existing(candidate, std::ios::binary | std::ios::ate);
    if (existing && existing.tellg() == static_cast<std::streamoff>(texture->content.size)) {
      existing.seekg(0);
      char chunk[4096];
      usize offset = 0U;
      bool matches = true;
      while (offset < texture->content.size) {
        const usize remaining = texture->content.size - offset;
        const usize length = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        existing.read(chunk, static_cast<std::streamsize>(length));
        if (!existing || std::memcmp(chunk, bytes + offset, length) != 0) {
          matches = false;
          break;
        }
        offset += length;
      }
      if (matches) {
        outPath = candidate;
        return;
      }
    }
    existing.close();
    errno = 0;
    std::FILE* file = std::fopen(candidate.c_str(), "wbx");
    if (file == nullptr) {
      if (errno == EEXIST) continue;
      return;
    }
    const usize written = std::fwrite(bytes, 1U, texture->content.size, file);
    const int closeResult = std::fclose(file);
    if (written != texture->content.size || closeResult != 0) {
      std::remove(candidate.c_str());
      return;
    }
    outPath = candidate;
    return;
  }
}

std::optional<MeshAsset> loadFBXImpl(const std::string& path, std::string& error) {
  ufbx_load_opts opts{};
  opts.target_axes = ufbx_axes_right_handed_y_up;
  opts.target_unit_meters = 1.0;
  opts.generate_missing_normals = true;
  ufbx_error fbxError;
  ufbx_scene* scene = ufbx_load_file(path.c_str(), &opts, &fbxError);
  if (scene == nullptr) {
    error = "cannot load FBX '" + path + "'";
    if (fbxError.description.length > 0U) {
      error += ": " + std::string(fbxError.description.data, fbxError.description.length);
    }
    return std::nullopt;
  }

  MeshAsset asset;
  asset.materials.reserve(scene->materials.count);
  for (usize i = 0; i < scene->materials.count; ++i) {
    const ufbx_material* material = scene->materials.data[i];
    MaterialData out;
    out.name = ufbxString(material->name);
    // Color: prefer PBR base color, fall back to the FBX diffuse color.
    const ufbx_material_map* colorMap = nullptr;
    if (material->pbr.base_color.has_value) {
      colorMap = &material->pbr.base_color;
    } else if (material->fbx.diffuse_color.has_value) {
      colorMap = &material->fbx.diffuse_color;
    }
    if (colorMap != nullptr) {
      out.color = Vec3{static_cast<f64>(colorMap->value_vec3.x), static_cast<f64>(colorMap->value_vec3.y),
                       static_cast<f64>(colorMap->value_vec3.z)};
    }
    // Diffuse texture: embedded content wins; otherwise resolve the filename
    // against the FBX file's directory.
    const ufbx_texture* texture = nullptr;
    if (material->pbr.base_color.texture != nullptr) {
      texture = material->pbr.base_color.texture;
    } else if (material->fbx.diffuse_color.texture != nullptr) {
      texture = material->fbx.diffuse_color.texture;
    }
    if (texture != nullptr) {
      writeEmbeddedTexture(texture, path, i, out.texturePath);
      if (out.texturePath.empty() && texture->filename.length > 0U) {
        const std::string filename = ufbxString(texture->filename);
        out.texturePath = isAbsolute(filename) ? filename : joinPath(directoryOf(path), filename);
      }
    }
    asset.materials.push_back(std::move(out));
  }

  asset.subMeshes.reserve(scene->meshes.count);
  std::vector<u32> triangleBuffer(64U);
  for (usize meshIndex = 0; meshIndex < scene->meshes.count; ++meshIndex) {
    const ufbx_mesh* mesh = scene->meshes.data[meshIndex];
    const ufbx_node* node = mesh->instances.count > 0U ? mesh->instances.data[0] : nullptr;
    const ufbx_matrix geometryToWorld = node != nullptr ? node->geometry_to_world : ufbx_identity_matrix;
    const ufbx_matrix normalMatrix = ufbx_matrix_for_normals(&geometryToWorld);

    MeshData out;
    out.name = node != nullptr && node->name.length > 0U
                   ? std::string(node->name.data, node->name.length)
                   : (mesh->name.length > 0U ? std::string(mesh->name.data, mesh->name.length)
                                             : "Mesh" + std::to_string(meshIndex));
    if (mesh->materials.count > 0U) {
      usize materialIndex = 0U;
      if (mesh->face_material.count > 0U) materialIndex = static_cast<usize>(mesh->face_material.data[0]);
      if (materialIndex >= mesh->materials.count) materialIndex = 0U;
      out.materialName = ufbxString(mesh->materials.data[materialIndex]->name);
    }

    out.positions.reserve(mesh->num_indices);
    out.normals.reserve(mesh->num_indices);
    out.uvs.reserve(mesh->num_indices);
    out.indices.reserve(mesh->num_triangles * 3U);

    const u32 maxTris = static_cast<u32>(mesh->max_face_triangles);
    if (triangleBuffer.size() < static_cast<usize>(maxTris) * 3U) {
      triangleBuffer.resize(static_cast<usize>(maxTris) * 3U);
    }

    for (usize faceIndex = 0; faceIndex < mesh->faces.count; ++faceIndex) {
      const ufbx_face face = mesh->faces.data[faceIndex];
      // tri indices are absolute vertex indices; buffer must hold at least
      // mesh->max_face_triangles * 3 entries.
      const u32 numTris = ufbx_triangulate_face(triangleBuffer.data(), triangleBuffer.size(), mesh, face);
      for (u32 t = 0; t < numTris; ++t) {
        for (u32 corner = 0; corner < 3U; ++corner) {
          const u32 vertexIndex = triangleBuffer[static_cast<usize>(t) * 3U + corner];
          if (vertexIndex >= mesh->num_indices) continue;

          const ufbx_vec3 localPos = ufbx_get_vertex_vec3(&mesh->vertex_position, vertexIndex);
          out.positions.push_back(transformPoint(geometryToWorld, localPos));

          Vec3 normal{0.0, 0.0, 0.0};
          if (mesh->vertex_normal.exists && mesh->vertex_normal.values.count > 0U) {
            const ufbx_vec3 localNormal = ufbx_get_vertex_vec3(&mesh->vertex_normal, vertexIndex);
            normal = transformDirection(normalMatrix, localNormal).normalized();
          }
          out.normals.push_back(normal);

          Vec2 uv{0.0, 0.0};
          if (mesh->vertex_uv.exists && mesh->vertex_uv.values.count > 0U) {
            const ufbx_vec2 localUV = ufbx_get_vertex_vec2(&mesh->vertex_uv, vertexIndex);
            uv = Vec2{static_cast<f64>(localUV.x), 1.0 - static_cast<f64>(localUV.y)};
          }
          out.uvs.push_back(uv);

          out.indices.push_back(static_cast<u32>(out.positions.size() - 1U));
        }
      }
    }
    if (!out.positions.empty()) {
      dedupeVertices(out);  // merge identical position+normal+uv tuples (lossless)
      asset.subMeshes.push_back(std::move(out));
    }
  }
  ufbx_free_scene(scene);
  if (asset.subMeshes.empty()) {
    error = "FBX contains no meshes: " + path;
    return std::nullopt;
  }
  asset.mesh = asset.subMeshes.front();
  return asset;
}

// OBJ text scan for the material library file name.
bool findMtlLib(const std::string& objText, std::string& out) {
  std::istringstream stream(objText);
  std::string rawLine;
  while (std::getline(stream, rawLine)) {
    const std::string line = trimmed(rawLine);
    if (line.empty() || line[0] == '#') continue;
    std::istringstream tokens(line);
    std::string keyword;
    tokens >> keyword;
    if (keyword != "mtllib") continue;
    std::string name;
    tokens >> name;
    if (!name.empty()) {
      out = name;
      return true;
    }
  }
  return false;
}

}  // namespace

std::optional<AssetType> detectType(const std::string& path) {
  const std::string ext = extension(path);
  if (ext == ".obj" || ext == ".fbx") return AssetType::Mesh;
  if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") return AssetType::Image;
  if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac") return AssetType::Audio;
  if (ext == ".kchar") return AssetType::Character;
  if (ext == ".kanim") return AssetType::Animation;
  return std::nullopt;  // .mtl (auxiliary), .blend (export path), unknown
}

std::optional<MeshLoadResult> loadMesh(const std::string& path, std::string& error) {
  const std::string ext = extension(path);
  if (ext == ".blend") {
    error =
        "'.blend' files cannot be loaded directly. In Blender use File > Export > "
        "Wavefront (.obj) or FBX (.fbx) and load the exported file instead: " +
        path;
    return std::nullopt;
  }
  if (ext == ".obj") {
    auto asset = loadOBJAsset(path, error);
    if (!asset.has_value()) return std::nullopt;
    MeshLoadResult result;
    result.mesh = std::move(asset->mesh);
    result.sourceFormat = "obj";
    return result;
  }
  if (ext == ".fbx") {
    auto asset = loadFBXImpl(path, error);
    if (!asset.has_value()) return std::nullopt;
    MeshLoadResult result;
    result.mesh = std::move(asset->mesh);
    result.sourceFormat = "fbx";
    return result;
  }
  error = "unsupported mesh format (expected .obj or .fbx): " + path;
  return std::nullopt;
}

// --- Skinned FBX (stage 25) ---

namespace {

Transform3D toTransform3D(const ufbx_transform& t) {
  Transform3D out;
  out.position = Vec3{static_cast<f64>(t.translation.x), static_cast<f64>(t.translation.y),
                      static_cast<f64>(t.translation.z)};
  out.rotation.x = static_cast<f64>(t.rotation.x);
  out.rotation.y = static_cast<f64>(t.rotation.y);
  out.rotation.z = static_cast<f64>(t.rotation.z);
  out.rotation.w = static_cast<f64>(t.rotation.w);
  out.scale = Vec3{static_cast<f64>(t.scale.x), static_cast<f64>(t.scale.y), static_cast<f64>(t.scale.z)};
  return out;
}

Mat4 toMat4(const ufbx_matrix& m) {
  Mat4 out;
  // ufbx keeps three basis columns plus a translation column; ours is
  // column-major too, with the last row 0,0,0,1.
  out.at(0, 0) = static_cast<f64>(m.cols[0].x);
  out.at(0, 1) = static_cast<f64>(m.cols[0].y);
  out.at(0, 2) = static_cast<f64>(m.cols[0].z);
  out.at(0, 3) = 0.0;
  out.at(1, 0) = static_cast<f64>(m.cols[1].x);
  out.at(1, 1) = static_cast<f64>(m.cols[1].y);
  out.at(1, 2) = static_cast<f64>(m.cols[1].z);
  out.at(1, 3) = 0.0;
  out.at(2, 0) = static_cast<f64>(m.cols[2].x);
  out.at(2, 1) = static_cast<f64>(m.cols[2].y);
  out.at(2, 2) = static_cast<f64>(m.cols[2].z);
  out.at(2, 3) = 0.0;
  out.at(3, 0) = static_cast<f64>(m.cols[3].x);
  out.at(3, 1) = static_cast<f64>(m.cols[3].y);
  out.at(3, 2) = static_cast<f64>(m.cols[3].z);
  out.at(3, 3) = 1.0;
  return out;
}

// Collects the bone nodes of a skin, parents first. FBX gives us a node
// tree; the engine wants a flat array where a parent always precedes its
// children, so walk each bone up to its root and add ancestors first.
void collectBones(const ufbx_skin_deformer* skin, std::vector<const ufbx_node*>& order,
                  std::map<const ufbx_node*, i32>& indexOf) {
  const auto contains = [&indexOf](const ufbx_node* node) { return indexOf.find(node) != indexOf.end(); };
  std::function<void(const ufbx_node*)> addWithParents = [&](const ufbx_node* node) {
    if (node == nullptr || contains(node)) return;
    // The scene root is not a bone: it is the implicit parent of everything
    // and would just add a nameless identity bone to every skeleton.
    if (node->is_root) return;
    // A bone's parent must exist first, so recurse upward before adding.
    if (node->parent != nullptr && !contains(node->parent)) {
      // Only pull in ancestors that are part of the skeleton chain, not the
      // whole scene root.
      addWithParents(node->parent);
    }
    indexOf[node] = static_cast<i32>(order.size());
    order.push_back(node);
  };
  for (usize i = 0; i < skin->clusters.count; ++i) {
    const ufbx_skin_cluster* cluster = skin->clusters.data[i];
    if (cluster->bone_node != nullptr) addWithParents(cluster->bone_node);
  }
}

void collectBoneNodes(const ufbx_scene* scene, std::vector<const ufbx_node*>& order,
                      std::map<const ufbx_node*, i32>& indexOf) {
  const auto contains = [&indexOf](const ufbx_node* node) { return indexOf.find(node) != indexOf.end(); };
  std::function<void(const ufbx_node*)> addWithParents = [&](const ufbx_node* node) {
    if (node == nullptr || contains(node)) return;
    if (node->is_root) return;
    if (node->parent != nullptr && !contains(node->parent)) addWithParents(node->parent);
    indexOf[node] = static_cast<i32>(order.size());
    order.push_back(node);
  };
  for (usize i = 0; i < scene->nodes.count; ++i) {
    const ufbx_node* node = scene->nodes.data[i];
    if (node->bone != nullptr) addWithParents(node);
  }
}

}  // namespace

bool splitSkinnedMaterialGroups(const MeshData& pose, const std::vector<SkinnedMaterialGroup>& groups,
                                std::vector<MeshData>& out) {
  out.clear();
  // Two topologies share this split:
  //   * imported FBX geometry emits one unique vertex per triangle corner
  //     (indices are the identity), and each group lists its emitted
  //     vertices in draw order;
  //   * authored indexed geometry (.kchar) shares vertices between
  //     triangles, and each group lists its bind vertices.
  // Both must partition the vertex set exactly once — reject a mismatched
  // or duplicate partition rather than dropping faces. In the indexed case
  // a triangle must also sit wholly inside one group (our merged parts
  // never share faces, so this holds by construction).
  if (!pose.isValid() || groups.empty() || pose.indices.size() % 3U != 0U) return false;
  std::vector<i64> groupOf(pose.positions.size(), -1);
  for (usize g = 0; g < groups.size(); ++g) {
    for (const u32 index : groups[g].vertices) {
      if (static_cast<usize>(index) >= pose.positions.size() || groupOf[index] >= 0) return false;
      groupOf[index] = static_cast<i64>(g);
    }
  }
  for (const i64 assigned : groupOf) {
    if (assigned < 0) return false;  // a vertex no group claimed
  }

  bool identitySoup = pose.indices.size() == pose.positions.size();
  if (identitySoup) {
    for (usize i = 0; i < pose.indices.size(); ++i) {
      if (pose.indices[i] != i) {
        identitySoup = false;
        break;
      }
    }
  }
  out.reserve(groups.size());
  if (identitySoup) {
    // The original FBX emission order, byte-for-byte: group vertices in
    // listed order with sequential indices.
    for (const auto& group : groups) {
      if (group.vertices.empty()) continue;
      if (group.vertices.size() % 3U != 0U) {
        out.clear();
        return false;
      }
      MeshData part;
      part.name = pose.name;
      part.materialName = group.materialName;
      part.positions.reserve(group.vertices.size());
      part.normals.reserve(group.vertices.size());
      if (!pose.uvs.empty()) part.uvs.reserve(group.vertices.size());
      part.indices.reserve(group.vertices.size());
      for (const u32 index : group.vertices) {
        part.indices.push_back(static_cast<u32>(part.positions.size()));
        part.positions.push_back(pose.positions[index]);
        part.normals.push_back(pose.normals[index]);
        if (!pose.uvs.empty()) part.uvs.push_back(pose.uvs[index]);
      }
      out.push_back(std::move(part));
    }
    return !out.empty();
  }

  // Indexed emission: walk triangles in pose order, copying each corner
  // into its group's part (soup per part, like the FBX path produces).
  std::vector<MeshData> parts(groups.size());
  for (usize g = 0; g < groups.size(); ++g) {
    parts[g].name = pose.name;
    parts[g].materialName = groups[g].materialName;
  }
  for (usize t = 0; t < pose.indices.size(); t += 3U) {
    const u32 a = pose.indices[t];
    const u32 b = pose.indices[t + 1U];
    const u32 c = pose.indices[t + 2U];
    if (static_cast<usize>(a) >= pose.positions.size() ||
        static_cast<usize>(b) >= pose.positions.size() ||
        static_cast<usize>(c) >= pose.positions.size()) {
      out.clear();
      return false;
    }
    const i64 g = groupOf[a];
    if (groupOf[b] != g || groupOf[c] != g) {
      out.clear();
      return false;  // a face straddles two materials: refuse, never tear it
    }
    MeshData& part = parts[static_cast<usize>(g)];
    for (const u32 index : {a, b, c}) {
      part.indices.push_back(static_cast<u32>(part.positions.size()));
      part.positions.push_back(pose.positions[index]);
      part.normals.push_back(pose.normals[index]);
      if (!pose.uvs.empty()) part.uvs.push_back(pose.uvs[index]);
    }
  }
  for (MeshData& part : parts) {
    if (!part.positions.empty()) out.push_back(std::move(part));
  }
  return !out.empty();
}

std::optional<SkinnedAsset> loadFBXSkinned(const std::string& path, std::string& error) {
  if (extension(path) != ".fbx") {
    error = "not an FBX file: " + path;
    return std::nullopt;
  }
  ufbx_load_opts opts{};
  opts.target_axes = ufbx_axes_right_handed_y_up;
  opts.target_unit_meters = 1.0;
  // The implicit scene root is not imported into Skeleton. Bake unit/axis
  // conversion into locals and geometry instead of leaving it on that root.
  opts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
  opts.generate_missing_normals = true;
  ufbx_error fbxError;
  ufbx_scene* scene = ufbx_load_file(path.c_str(), &opts, &fbxError);
  if (scene == nullptr) {
    error = "cannot load FBX '" + path + "'";
    if (fbxError.description.length > 0U) {
      error += ": " + std::string(fbxError.description.data, fbxError.description.length);
    }
    return std::nullopt;
  }

  // A character may split skin across body, clothes, shoes and hair.
  // Import every skinned part, sharing one bone table rather than dropping
  // everything except whichever part the exporter happened to list first.
  std::vector<std::pair<const ufbx_mesh*, const ufbx_skin_deformer*>> parts;
  for (usize i = 0; i < scene->meshes.count; ++i) {
    const ufbx_mesh* candidate = scene->meshes.data[i];
    if (candidate->skin_deformers.count > 0U)
      parts.emplace_back(candidate, candidate->skin_deformers.data[0]);
  }
  SkinnedAsset asset;
  std::vector<const ufbx_node*> boneNodes;
  std::map<const ufbx_node*, i32> boneIndex;
  if (!parts.empty()) {
    for (const auto& part : parts) collectBones(part.second, boneNodes, boneIndex);
  } else {
    // An animation-only file (a bare Mixamo-style rig): the skeleton comes
    // from the bone nodes and the bind mesh stays empty.
    collectBoneNodes(scene, boneNodes, boneIndex);
    if (boneNodes.empty()) {
      ufbx_free_scene(scene);
      error = "FBX has neither a skinned mesh nor a skeleton: " + path;
      return std::nullopt;
    }
  }

  asset.skinned.skeleton.bones.reserve(boneNodes.size());
  for (const ufbx_node* node : boneNodes) {
    Bone bone;
    bone.name = ufbxString(node->name);
    const auto parentIt = node->parent != nullptr ? boneIndex.find(node->parent) : boneIndex.end();
    bone.parent = parentIt != boneIndex.end() ? parentIt->second : kNoParentBone;
    bone.restPose = toTransform3D(node->local_transform);
    // Default: the bind pose is wherever the bone rests. A cluster below
    // overrides this with the real bind matrix the exporter recorded.
    bone.inverseBindPose = toMat4(node->node_to_world).inverse();
    asset.skinned.skeleton.bones.push_back(std::move(bone));
  }
  // bindMesh positions below are already in world metres, so the inverse
  // bind must consume world positions too, not local mesh coordinates.
  std::map<std::string, usize> materialGroups;
  for (const auto& part : parts) {
    const ufbx_mesh* mesh = part.first;
    const ufbx_skin_deformer* skin = part.second;
    // --- The mesh itself, with one skin entry per emitted vertex ---
    const ufbx_node* meshNode = mesh->instances.count > 0U ? mesh->instances.data[0] : nullptr;
    const ufbx_matrix geometryToWorld =
        meshNode != nullptr ? meshNode->geometry_to_world : ufbx_identity_matrix;
    const ufbx_matrix normalMatrix = ufbx_matrix_for_normals(&geometryToWorld);

    MeshData& out = asset.skinned.bindMesh;
    out.name = meshNode != nullptr && meshNode->name.length > 0U ? ufbxString(meshNode->name)
                                                                 : ufbxString(mesh->name);

    std::vector<u32> triangleBuffer(static_cast<usize>(mesh->max_face_triangles) * 3U + 3U);
    for (usize faceIndex = 0; faceIndex < mesh->faces.count; ++faceIndex) {
      // Material assignment is per FACE, and node instances can override the
      // mesh table. Keep unnamed faces too, rather than silently dropping them.
      std::string materialName;
      const usize materialIndex = faceIndex < mesh->face_material.count
                                      ? static_cast<usize>(mesh->face_material.data[faceIndex]) : 0U;
      const ufbx_material_list& materials = meshNode != nullptr && meshNode->materials.count > 0U
                                                ? meshNode->materials : mesh->materials;
      if (materialIndex < materials.count && materials.data[materialIndex] != nullptr)
        materialName = ufbxString(materials.data[materialIndex]->name);
      auto group = materialGroups.find(materialName);
      if (group == materialGroups.end()) {
        const usize index = asset.materialGroups.size();
        asset.materialGroups.push_back(SkinnedMaterialGroup{materialName, {}});
        group = materialGroups.emplace(materialName, index).first;
      }
      const ufbx_face face = mesh->faces.data[faceIndex];
      const u32 numTris = ufbx_triangulate_face(triangleBuffer.data(), triangleBuffer.size(), mesh, face);
      for (u32 t = 0; t < numTris; ++t) {
        for (u32 corner = 0; corner < 3U; ++corner) {
          const u32 index = triangleBuffer[static_cast<usize>(t) * 3U + corner];
          if (index >= mesh->num_indices) continue;

          const ufbx_vec3 localPos = ufbx_get_vertex_vec3(&mesh->vertex_position, index);
          out.positions.push_back(transformPoint(geometryToWorld, localPos));

          Vec3 normal{0.0, 0.0, 0.0};
          if (mesh->vertex_normal.exists && mesh->vertex_normal.values.count > 0U) {
            const ufbx_vec3 localNormal = ufbx_get_vertex_vec3(&mesh->vertex_normal, index);
            normal = transformDirection(normalMatrix, localNormal).normalized();
          }
          out.normals.push_back(normal);

          Vec2 uv{0.0, 0.0};
          if (mesh->vertex_uv.exists && mesh->vertex_uv.values.count > 0U) {
            const ufbx_vec2 localUV = ufbx_get_vertex_vec2(&mesh->vertex_uv, index);
            uv = Vec2{static_cast<f64>(localUV.x), 1.0 - static_cast<f64>(localUV.y)};
          }
          out.uvs.push_back(uv);
          const u32 emitted = static_cast<u32>(out.positions.size() - 1U);
          out.indices.push_back(emitted);
          asset.materialGroups[group->second].vertices.push_back(emitted);

          // The weights belong to the CONTROL POINT, which several emitted
          // vertices can share.
          VertexSkin vertexSkin;
          const u32 controlPoint = mesh->vertex_indices.data[index];
          if (controlPoint < skin->vertices.count) {
            const ufbx_skin_vertex& skinVertex = skin->vertices.data[controlPoint];
            // ufbx sorts weights heaviest first, so the first four are the
            // best four to keep.
            const u32 take =
                skinVertex.num_weights < kMaxBoneInfluences ? skinVertex.num_weights : kMaxBoneInfluences;
            for (u32 w = 0; w < take; ++w) {
              const ufbx_skin_weight& weight = skin->weights.data[skinVertex.weight_begin + w];
              if (weight.cluster_index >= skin->clusters.count) continue;
              const ufbx_skin_cluster* cluster = skin->clusters.data[weight.cluster_index];
              if (cluster->bone_node == nullptr) continue;
              const auto found = boneIndex.find(cluster->bone_node);
              if (found == boneIndex.end()) continue;
              vertexSkin.bones[w] = static_cast<u32>(found->second);
              vertexSkin.weights[w] = static_cast<f64>(weight.weight);
            }
            // Dropping the light influences leaves the sum short, so rescale.
            vertexSkin.normalize();
          }
          asset.skinned.skins.push_back(vertexSkin);
        }
      }
    }
  }

  // --- Animation: one clip per stack, sampled on a fixed grid ---
  // FBX curves can be any interpolation; sampling them into plain keys keeps
  // the engine simple and the playback identical everywhere.
  constexpr f64 kSampleRate = 30.0;
  for (usize stackIndex = 0; stackIndex < scene->anim_stacks.count; ++stackIndex) {
    const ufbx_anim_stack* stack = scene->anim_stacks.data[stackIndex];
    AnimationClip clip;
    clip.name = ufbxString(stack->name);
    // Every Mixamo download names its stack "mixamo.com", which would make
    // all 39 clips of the pack indistinguishable. Nameless and
    // exporter-default stacks take the file's own name instead.
    if (clip.name.empty() || clip.name == "mixamo.com") clip.name = stemOf(path);
    const f64 begin = stack->time_begin;
    const f64 end = stack->time_end;
    clip.duration = end > begin ? end - begin : 0.0;
    const i32 frames = clip.duration > 0.0 ? static_cast<i32>(clip.duration * kSampleRate) + 1 : 1;

    for (usize boneSlot = 0; boneSlot < boneNodes.size(); ++boneSlot) {
      const ufbx_node* node = boneNodes[boneSlot];
      BoneTrack track;
      track.bone = static_cast<i32>(boneSlot);
      track.keys.reserve(static_cast<usize>(frames));
      bool moves = false;
      const Transform3D rest = toTransform3D(node->local_transform);
      for (i32 frame = 0; frame < frames; ++frame) {
        const f64 offset = static_cast<f64>(frame) / kSampleRate;
        const f64 time = begin + (offset > clip.duration ? clip.duration : offset);
        BoneKey key;
        key.time = time - begin;
        key.pose = toTransform3D(ufbx_evaluate_transform(stack->anim, node, time));
        // Only keep a track that actually does something.
        if (!moves) {
          const Vec3 dp = key.pose.position - rest.position;
          const Vec3 ds = key.pose.scale - rest.scale;
          const f64 dr = std::abs(key.pose.rotation.x - rest.rotation.x) +
                         std::abs(key.pose.rotation.y - rest.rotation.y) +
                         std::abs(key.pose.rotation.z - rest.rotation.z) +
                         std::abs(key.pose.rotation.w - rest.rotation.w);
          if (dp.length() > 1e-9 || ds.length() > 1e-9 || dr > 1e-9) moves = true;
        }
        track.keys.push_back(key);
      }
      if (moves) clip.tracks.push_back(std::move(track));
    }
    if (!clip.tracks.empty()) asset.clips.push_back(std::move(clip));
  }

  ufbx_free_scene(scene);
  if (asset.skinned.bindMesh.positions.empty() && asset.skinned.skeleton.isEmpty()) {
    error = "skinned FBX produced no geometry and no skeleton: " + path;
    return std::nullopt;
  }
  return asset;
}

std::optional<MeshAsset> loadMeshAsset(const std::string& path, std::string& error) {
  const std::string ext = extension(path);
  // The same advice loadMesh() gives: a .blend is a project file, not a mesh,
  // and saying so beats "unsupported format".
  if (ext == ".blend") {
    error =
        "'.blend' files cannot be loaded directly. In Blender use File > Export > "
        "Wavefront (.obj) or FBX (.fbx) and load the exported file instead: " +
        path;
    return std::nullopt;
  }
  if (ext == ".obj") return loadOBJAsset(path, error);
  if (ext == ".fbx") return loadFBXAsset(path, error);
  error = "unsupported mesh format (expected .obj or .fbx): " + path;
  return std::nullopt;
}

bool splitsByMaterial(const MeshAsset& asset) {
  if (asset.subMeshes.empty()) return false;
  if (!asset.materials.empty()) return true;
  for (const MeshData& sub : asset.subMeshes) {
    if (!sub.materialName.empty()) return true;
  }
  return false;
}

std::optional<std::vector<MeshData>> loadFBXAll(const std::string& path, std::string& error) {
  auto asset = loadFBXImpl(path, error);
  if (!asset.has_value()) return std::nullopt;
  return asset->subMeshes;
}

std::optional<MeshAsset> loadOBJAsset(const std::string& path, std::string& error) {
  MeshAsset asset;
  std::vector<OBJFaceGroup> groups;
  if (!loadFromOBJFile(path, asset.mesh, error, false, &groups)) return std::nullopt;
  if (groups.empty()) return asset;  // no usemtl at all: plain mesh, no materials

  // The mtllib statement lives in the OBJ text (the loader skips it).
  std::string objText;
  if (!readTextFile(path, objText, error)) return std::nullopt;
  std::string mtlName;
  if (findMtlLib(objText, mtlName)) {
    const std::string mtlPath = isAbsolute(mtlName) ? mtlName : joinPath(directoryOf(path), mtlName);
    std::string mtlText;
    std::string mtlError;  // a missing/unreadable MTL is tolerated
    if (readTextFile(mtlPath, mtlText, mtlError) && loadFromMTLText(mtlText, asset.materials, mtlError)) {
      // Resolve texture paths against the MTL file's directory.
      for (MaterialData& material : asset.materials) {
        if (!material.texturePath.empty() && !isAbsolute(material.texturePath)) {
          material.texturePath = normalizePath(joinPath(directoryOf(mtlPath), material.texturePath));
        }
      }
    }
    // MTL missing or broken: the mesh still loads, materials fall back to
    // default-white placeholders (Unity-style tolerance).
  }

  // Every referenced material gets a table entry; unknown names become
  // default-white placeholders (tolerant, like Unity's default material).
  const auto ensureMaterial = [&asset](const std::string& name) -> usize {
    for (usize i = 0; i < asset.materials.size(); ++i) {
      if (asset.materials[i].name == name) return i;
    }
    MaterialData placeholder;
    placeholder.name = name;
    asset.materials.push_back(placeholder);
    return asset.materials.size() - 1U;
  };

  // Split the usemtl runs into sub-meshes (vertex/index ranges are
  // contiguous because the loader appends faces sequentially).
  for (const OBJFaceGroup& group : groups) {
    MeshData sub;
    sub.name = asset.mesh.name;
    sub.materialName = group.material;
    sub.positions.assign(
        asset.mesh.positions.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin),
        asset.mesh.positions.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin + group.vertexCount));
    sub.normals.assign(
        asset.mesh.normals.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin),
        asset.mesh.normals.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin + group.vertexCount));
    if (!asset.mesh.uvs.empty()) {
      sub.uvs.assign(
          asset.mesh.uvs.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin),
          asset.mesh.uvs.begin() + static_cast<std::ptrdiff_t>(group.vertexBegin + group.vertexCount));
    }
    sub.indices.reserve(group.indexCount);
    for (usize i = 0; i < group.indexCount; ++i) {
      sub.indices.push_back(asset.mesh.indices[group.indexBegin + i] - static_cast<u32>(group.vertexBegin));
    }
    dedupeVertices(sub);
    if (!group.material.empty()) {
      const usize materialIndex = ensureMaterial(group.material);
      sub.materialName = asset.materials[materialIndex].name;
    }
    asset.subMeshes.push_back(std::move(sub));
  }
  asset.mesh.materialName = asset.subMeshes.size() == 1U ? asset.subMeshes.front().materialName : "";
  return asset;
}

std::optional<MeshAsset> loadFBXAsset(const std::string& path, std::string& error) {
  return loadFBXImpl(path, error);
}

// --- KIMIA character/animation formats (.kchar / .kanim) ---
//
// The merge below is the one place a CharacterAsset becomes engine geometry.
// Parts are concatenated in file order with remapped indices; a part with no
// skin lines contributes zero-weight vertices, which skinMesh leaves rigid
// in the bind pose — the same treatment an unskinned FBX node gets.

namespace {

struct CharacterMerge {
  MeshData mesh;
  // One (firstVertex, vertexCount) range per part, in part order.
  std::vector<std::pair<u32, u32>> partRanges;
};

bool mergeCharacterParts(const CharacterAsset& character, CharacterMerge& out, std::string& error) {
  if (character.parts.empty()) {
    error = "character '" + character.header.name + "' has no mesh parts";
    return false;
  }
  // UVs are all-or-nothing in MeshData: if any part carries them, every part
  // is padded to match so the merged mesh stays valid.
  bool anyUvs = false;
  for (const CharacterPart& part : character.parts) {
    if (!part.mesh.isValid()) {
      error = "character part '" + part.name + "' is not a valid mesh";
      return false;
    }
    anyUvs = anyUvs || !part.mesh.uvs.empty();
  }
  CharacterMerge merged;
  merged.mesh.name = character.header.name;
  for (const CharacterPart& part : character.parts) {
    const u32 base = static_cast<u32>(merged.mesh.positions.size());
    const usize count = part.mesh.positions.size();
    merged.mesh.positions.insert(merged.mesh.positions.end(), part.mesh.positions.begin(),
                                 part.mesh.positions.end());
    merged.mesh.normals.insert(merged.mesh.normals.end(), part.mesh.normals.begin(), part.mesh.normals.end());
    if (anyUvs) {
      if (part.mesh.uvs.size() == count) {
        merged.mesh.uvs.insert(merged.mesh.uvs.end(), part.mesh.uvs.begin(), part.mesh.uvs.end());
      } else {
        merged.mesh.uvs.resize(merged.mesh.uvs.size() + count, Vec2{0.0, 0.0});
      }
    }
    for (const u32 index : part.mesh.indices) merged.mesh.indices.push_back(base + index);
    merged.partRanges.push_back({base, static_cast<u32>(count)});
  }
  out = std::move(merged);
  error.clear();
  return true;
}

}  // namespace

std::optional<CharacterAsset> loadCharacterAsset(const std::string& path, std::string& error) {
  CharacterAsset asset;
  if (!loadCharacterFile(path, asset, error)) return std::nullopt;
  // Resolve albedo textures against the character's own directory, mirroring
  // the OBJ loader's MTL rule: a pack that ships textures next to its .kchar
  // loads from any working directory.
  const usize slash = path.find_last_of("/\\");
  if (slash != std::string::npos && slash > 0U) {
    const std::string directory = path.substr(0U, slash);
    for (MaterialData& material : asset.materials) {
      if (!material.texturePath.empty() && material.texturePath.front() != '/' &&
          material.texturePath.find(':') == std::string::npos) {
        material.texturePath = directory + "/" + material.texturePath;
      }
    }
  }
  return asset;
}

std::optional<KanimClip> loadAnimationAsset(const std::string& path, std::string& error) {
  KanimClip clip;
  if (!loadAnimationFile(path, clip, error)) return std::nullopt;
  return clip;
}

bool characterToSkinnedAsset(const CharacterAsset& character, SkinnedAsset& out, std::string& error) {
  CharacterMerge merged;
  if (!mergeCharacterParts(character, merged, error)) return false;
  const usize boneCount = character.skeleton.bones.size();

  SkinnedAsset asset;
  asset.skinned.bindMesh = merged.mesh;
  asset.skinned.skeleton = character.skeleton;
  // NB: SkinnedAsset carries no material table (MeshAsset does); the posed
  // draw path reads materials through meshAsset(), groups through here.
  asset.skinned.skins.assign(merged.mesh.positions.size(), VertexSkin{});
  for (usize p = 0; p < character.parts.size(); ++p) {
    const CharacterPart& part = character.parts[p];
    const u32 base = merged.partRanges[p].first;
    const usize count = part.mesh.positions.size();
    SkinnedMaterialGroup group;
    group.materialName = part.mesh.materialName;
    group.vertices.reserve(count);
    for (usize v = 0; v < count; ++v) {
      group.vertices.push_back(base + static_cast<u32>(v));
      if (part.skins.empty()) continue;
      const VertexSkin& skin = part.skins[v];
      for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
        if (skin.weights[i] <= 0.0) continue;
        if (skin.bones[i] >= boneCount) {
          error = "character part '" + part.name + "' vertex " + std::to_string(v) +
                  " is bound to bone " + std::to_string(skin.bones[i]) + " but the skeleton has " +
                  std::to_string(boneCount) + " bones";
          return false;
        }
      }
      asset.skinned.skins[base + v] = skin;
    }
    asset.materialGroups.push_back(std::move(group));
  }
  out = std::move(asset);
  error.clear();
  return true;
}

bool characterToMeshAsset(const CharacterAsset& character, MeshAsset& out, std::string& error) {
  CharacterMerge merged;
  if (!mergeCharacterParts(character, merged, error)) return false;
  MeshAsset asset;
  asset.mesh = merged.mesh;
  asset.materials = character.materials;
  if (!character.materials.empty()) {
    for (usize p = 0; p < character.parts.size(); ++p) {
      const CharacterPart& part = character.parts[p];
      MeshData sub;
      sub.name = part.name;
      sub.materialName = part.mesh.materialName;
      sub.positions = part.mesh.positions;
      sub.normals = part.mesh.normals;
      sub.uvs = part.mesh.uvs;
      sub.indices = part.mesh.indices;
      asset.subMeshes.push_back(std::move(sub));
    }
    asset.mesh.materialName =
        asset.subMeshes.size() == 1U ? asset.subMeshes.front().materialName : std::string();
  }
  out = std::move(asset);
  error.clear();
  return true;
}

std::optional<SkinnedAsset> loadCharacterSkinned(const std::string& path, std::string& error) {
  const std::optional<CharacterAsset> character = loadCharacterAsset(path, error);
  if (!character.has_value()) return std::nullopt;
  SkinnedAsset asset;
  if (!characterToSkinnedAsset(*character, asset, error)) return std::nullopt;
  return asset;
}

bool loadBoundKanim(const std::string& path, const Skeleton& target, AnimationClip& out,
                    KanimApplyReport& report, std::string& error) {
  const std::optional<KanimClip> clip = loadAnimationAsset(path, error);
  if (!clip.has_value()) return false;
  return bindKanimToSkeleton(*clip, target, out, report, error);
}

std::optional<Image> loadImage(const std::string& path, std::string& error) {
  return Image::load(path, error);
}

std::optional<AudioBuffer> loadAudio(const std::string& path, std::string& error) {
  return AudioBuffer::load(path, error);
}

}  // namespace assets
}  // namespace kimia
