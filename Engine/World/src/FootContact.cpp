#include <kimia/FootContact.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace kimia {
namespace {
// Accept explicitly named feet/toes only, not an arbitrary child of a leg.
bool footBone(const std::string& name) {
  const usize colon = name.find_last_of(":|");
  const std::string suffix = colon == std::string::npos ? name : name.substr(colon + 1U);
  std::string key;
  for (const char c : suffix) {
    if (c >= 'A' && c <= 'Z') key.push_back(static_cast<char>(c - 'A' + 'a'));
    else if (c >= 'a' && c <= 'z') key.push_back(c);
  }
  return key == "leftfoot" || key == "rightfoot" || key == "lefttoebase" || key == "righttoebase" ||
         key == "lefttoe" || key == "righttoe" || key == "footl" || key == "footr" ||
         key == "lfoot" || key == "rfoot";
}

Vec3 closestTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = b - a, ac = c - a, ap = p - a;
  const f64 d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0 && d2 <= 0.0) return a;
  const Vec3 bp = p - b;
  const f64 d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0 && d4 <= d3) return b;
  const f64 vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return a + ab * (d1 / (d1 - d3));
  const Vec3 cp = p - c;
  const f64 d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0 && d5 <= d6) return c;
  const f64 vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return a + ac * (d2 / (d2 - d6));
  const f64 va = d3 * d6 - d5 * d4;
  if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0)
    return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
  const f64 inv = 1.0 / (va + vb + vc);
  return a + ab * (vb * inv) + ac * (vc * inv);
}
}  // namespace

bool FootContactMesh::build(const SkinnedMesh& mesh) {
  if (!mesh.isValid()) return false;
  std::vector<bool> feet(mesh.skeleton.bones.size(), false);
  for (usize i = 0; i < feet.size(); ++i) feet[i] = footBone(mesh.skeleton.bones[i].name);
  std::vector<bool> selected(mesh.skins.size(), false);
  for (usize i = 0; i < mesh.skins.size(); ++i) {
    const VertexSkin& skin = mesh.skins[i];
    f64 footWeight = 0.0;
    for (u32 j = 0; j < kMaxBoneInfluences; ++j) {
      const f64 weight = skin.weights[j];
      if (!std::isfinite(weight) || weight < 0.0) return false;
      if (weight > 0.0 && feet[skin.bones[j]]) footWeight += weight;
    }
    const f64 total = skin.totalWeight();
    if (!std::isfinite(total)) return false;
    selected[i] = total > 0.0 && footWeight >= total * 0.5;
  }
  FootContactMesh next;
  next.meshVertices_ = mesh.skins.size();
  next.meshBones_ = mesh.skeleton.bones.size();
  std::vector<bool> used(mesh.skins.size(), false);
  for (usize i = 0; i < mesh.bindMesh.indices.size(); i += 3U) {
    const u32 a = mesh.bindMesh.indices[i], b = mesh.bindMesh.indices[i + 1U], c = mesh.bindMesh.indices[i + 2U];
    if (a >= selected.size() || b >= selected.size() || c >= selected.size()) return false;
    // A boundary triangle is part of the foot if it has at least one
    // predominantly foot-weighted vertex. Never invent triangles or volume.
    if (!selected[a] && !selected[b] && !selected[c]) continue;
    next.triangles_.push_back({a, b, c});
    used[a] = used[b] = used[c] = true;
  }
  for (usize i = 0; i < used.size(); ++i) if (used[i]) next.vertices_.push_back(static_cast<u32>(i));
  if (next.triangles_.empty()) return false;
  *this = std::move(next);
  return true;
}

bool FootContactMesh::sphereContact(const SkinnedMesh& mesh, const std::vector<Transform3D>& pose,
                                    const Mat4& modelToWorld, const Vec3& center, f64 radius,
                                    FootContactHit& hit) const {
  if (triangles_.empty() || mesh.skins.size() != meshVertices_ || mesh.bindMesh.positions.size() != meshVertices_ ||
      mesh.skeleton.bones.size() != meshBones_ || pose.size() != meshBones_ || !isFinite(center) ||
      !std::isfinite(radius) || !(radius > 0.0) || !std::isfinite(radius * radius)) return false;
  std::vector<Mat4> matrices;
  computeSkinMatrices(mesh.skeleton, pose, matrices);
  std::vector<Vec3> positions(meshVertices_);
  for (const u32 index : vertices_) {
    const VertexSkin& skin = mesh.skins[index];
    const f64 total = skin.totalWeight();
    Vec3 p = mesh.bindMesh.positions[index];
    // Match skinMesh: unweighted vertices remain in bind pose.
    if (total > 1e-12) {
      p = Vec3{};
      for (u32 j = 0; j < kMaxBoneInfluences; ++j) {
        const f64 weight = skin.weights[j];
        if (weight == 0.0) continue;
        if (static_cast<usize>(skin.bones[j]) >= matrices.size()) return false;
        p += (matrices[skin.bones[j]] * mesh.bindMesh.positions[index]) * (weight / total);
      }
    }
    positions[index] = modelToWorld * p;
    if (!isFinite(positions[index])) return false;
  }
  f64 best = std::numeric_limits<f64>::infinity();
  Vec3 bestPoint{};
  for (const Triangle& t : triangles_) {
    const Vec3& a = positions[t.a];
    const Vec3& b = positions[t.b];
    const Vec3& c = positions[t.c];
    const f64 area = cross(b - a, c - a).lengthSquared();
    if (!(area > 1e-20) || !std::isfinite(area)) continue;
    const Vec3 q = closestTriangle(center, a, b, c);
    const f64 distance = (center - q).lengthSquared();
    if (std::isfinite(distance) && distance <= radius * radius && distance < best) {
      best = distance;
      bestPoint = q;
    }
  }
  if (!std::isfinite(best)) return false;
  hit = FootContactHit{bestPoint, std::sqrt(best)};
  return true;
}
}  // namespace kimia
