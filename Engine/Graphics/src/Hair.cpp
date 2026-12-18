#include <kimia/Hair.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace kimia {
namespace {

bool finiteVec(const Vec3& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 normalizedOr(const Vec3& v, const Vec3& fallback) {
  const f64 len2 = v.x * v.x + v.y * v.y + v.z * v.z;
  if (!(len2 > 1e-18) || !std::isfinite(len2)) return fallback;
  const f64 inv = 1.0 / std::sqrt(len2);
  return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

f64 distance(const Vec3& a, const Vec3& b) {
  const f64 dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::string formatG(f64 value) {
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.17g", value);
  return std::string(buffer);
}

bool parseNumber(const std::string& token, f64& out) {
  if (token.empty()) return false;
  char* end = nullptr;
  const f64 value = std::strtod(token.c_str(), &end);
  if (end != token.c_str() + token.size()) return false;
  if (!std::isfinite(value)) return false;
  out = value;
  return true;
}

bool validNameToken(const std::string& token) {
  if (token.empty()) return false;
  for (const char c : token) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    if (!ok) return false;
  }
  return true;
}

// Resolves the attachment bone: explicit index wins; otherwise the name is
// looked up in the skeleton. Returns -1 when nothing resolves.
i32 resolveBone(const HairAsset& asset, const Skeleton* skeleton) {
  if (asset.attachmentBone >= 0) return asset.attachmentBone;
  if (skeleton && !asset.attachmentBoneName.empty()) {
    return skeleton->findBone(asset.attachmentBoneName);
  }
  return -1;
}

}  // namespace

// ============================== Validation ==============================

bool validateHairAsset(const HairAsset& asset, const Skeleton* skeleton,
                       const HairBudget& budget, std::string& error) {
  if (budget.maxStrands == 0 || budget.maxPointsPerStrand < 2 ||
      budget.maxTotalSegments == 0) {
    error = "hair: invalid budget";
    return false;
  }
  if (asset.strands.empty()) {
    error = "hair: asset has no strands";
    return false;
  }
  if (asset.strands.size() > budget.maxStrands) {
    error = "hair: strand count exceeds budget";
    return false;
  }
  if (asset.attachmentBone < 0 && asset.attachmentBoneName.empty()) {
    error = "hair: no attachment bone";
    return false;
  }
  if (skeleton) {
    const i32 bone = resolveBone(asset, skeleton);
    if (bone < 0 || static_cast<usize>(bone) >= skeleton->boneCount()) {
      error = "hair: attachment bone not found";
      return false;
    }
  }
  usize totalSegments = 0;
  for (const HairStrand& strand : asset.strands) {
    if (strand.points.size() < 2) {
      error = "hair: strand needs at least 2 points";
      return false;
    }
    if (strand.points.size() > budget.maxPointsPerStrand) {
      error = "hair: strand point count exceeds budget";
      return false;
    }
    if (!(std::isfinite(strand.thicknessRoot) &&
          std::isfinite(strand.thicknessTip)) ||
        !(strand.thicknessTip > 0.0) ||
        !(strand.thicknessRoot >= strand.thicknessTip)) {
      error = "hair: invalid strand thickness";
      return false;
    }
    if (!finiteVec(strand.color)) {
      error = "hair: non-finite strand color";
      return false;
    }
    for (const Vec3& p : strand.points) {
      if (!finiteVec(p)) {
        error = "hair: non-finite strand point";
        return false;
      }
    }
    totalSegments += strand.points.size() - 1;
  }
  if (totalSegments > budget.maxTotalSegments) {
    error = "hair: total segment count exceeds budget";
    return false;
  }
  return true;
}

// ============================== Attachment ==============================

bool bindHair(const HairAsset& asset, const Skeleton& skeleton,
              HairBinding& out, std::string& error) {
  HairBudget budget;  // structural check with default caps
  if (!validateHairAsset(asset, &skeleton, budget, error)) return false;

  const i32 bone = resolveBone(asset, &skeleton);
  // Bind-pose world matrices (rest pose of every bone).
  std::vector<Transform3D> restLocal(skeleton.boneCount());
  for (usize i = 0; i < skeleton.boneCount(); ++i) {
    restLocal[i] = skeleton.bones[i].restPose;
  }
  std::vector<Mat4> boneWorld;
  computeWorldMatrices(skeleton, restLocal, boneWorld);
  const Mat4 toBoneLocal = boneWorld[static_cast<usize>(bone)].inverse();

  HairBinding built;
  built.bound = true;
  built.boneIndex = bone;
  built.boneLocalPoints.resize(asset.strands.size());
  for (usize s = 0; s < asset.strands.size(); ++s) {
    const auto& points = asset.strands[s].points;
    auto& local = built.boneLocalPoints[s];
    local.resize(points.size());
    for (usize i = 0; i < points.size(); ++i) {
      local[i] = toBoneLocal * points[i];
    }
  }
  out = std::move(built);
  return true;
}

void poseHairRigid(const HairAsset& asset, const HairBinding& binding,
                   const std::vector<Mat4>& boneWorld,
                   std::vector<std::vector<Vec3>>& outWorld) {
  outWorld.clear();
  if (!binding.bound) return;
  if (binding.boneIndex < 0 ||
      static_cast<usize>(binding.boneIndex) >= boneWorld.size()) {
    return;
  }
  const Mat4& world = boneWorld[static_cast<usize>(binding.boneIndex)];
  outWorld.resize(binding.boneLocalPoints.size());
  for (usize s = 0; s < binding.boneLocalPoints.size(); ++s) {
    const auto& local = binding.boneLocalPoints[s];
    auto& outStrand = outWorld[s];
    outStrand.resize(local.size());
    for (usize i = 0; i < local.size(); ++i) {
      outStrand[i] = world * local[i];
    }
  }
  (void)asset;
}

// ============================== Simulation ==============================

void resetHairSim(const std::vector<std::vector<Vec3>>& rigidPoints,
                  const HairAsset& asset, HairSimState& state) {
  state.initialized = true;
  state.points = rigidPoints;
  state.previous = rigidPoints;
  state.restLength.resize(rigidPoints.size());
  state.restThicknessRoot.resize(rigidPoints.size());
  state.restThicknessTip.resize(rigidPoints.size());
  for (usize s = 0; s < rigidPoints.size(); ++s) {
    const auto& pts = rigidPoints[s];
    auto& lengths = state.restLength[s];
    lengths.resize(pts.empty() ? 0 : pts.size() - 1);
    for (usize i = 0; i + 1 < pts.size(); ++i) {
      lengths[i] = std::max(distance(pts[i], pts[i + 1]), 1e-6);
    }
    if (s < asset.strands.size()) {
      state.restThicknessRoot[s] = asset.strands[s].thicknessRoot;
      state.restThicknessTip[s] = asset.strands[s].thicknessTip;
    } else {
      state.restThicknessRoot[s] = 0.006;
      state.restThicknessTip[s] = 0.0015;
    }
  }
}

std::vector<HairCollisionSphere> hairCollisionSpheresWorld(
    const std::vector<HairCollisionSphere>& local,
    const std::vector<Mat4>& boneWorld) {
  std::vector<HairCollisionSphere> world;
  world.reserve(local.size());
  for (const HairCollisionSphere& sphere : local) {
    HairCollisionSphere mapped = sphere;
    if (sphere.boneIndex >= 0 &&
        static_cast<usize>(sphere.boneIndex) < boneWorld.size()) {
      mapped.centerBoneLocal =
          boneWorld[static_cast<usize>(sphere.boneIndex)] * sphere.centerBoneLocal;
    }
    world.push_back(mapped);
  }
  return world;
}

namespace {

void resnapStrand(const std::vector<std::vector<Vec3>>& rigidPoints, usize s,
                  HairSimState& state) {
  if (s < rigidPoints.size()) {
    state.points[s] = rigidPoints[s];
    state.previous[s] = rigidPoints[s];
  }
}

bool strandFinite(const std::vector<Vec3>& points) {
  for (const Vec3& p : points) {
    if (!finiteVec(p)) return false;
  }
  return true;
}

}  // namespace

bool stepHairSim(const std::vector<std::vector<Vec3>>& rigidPoints,
                 f64 dt, const HairSimSettings& settings, HairSimState& state,
                 HairSimReport& report, std::string& error) {
  report = HairSimReport{};
  if (!state.initialized || state.points.size() != rigidPoints.size()) {
    error = "hair: simulation state does not match the strand count";
    resetHairSim(rigidPoints, HairAsset{}, state);
    return false;
  }
  for (usize s = 0; s < rigidPoints.size(); ++s) {
    if (state.points[s].size() != rigidPoints[s].size()) {
      error = "hair: simulation state does not match a strand size";
      resetHairSim(rigidPoints, HairAsset{}, state);
      return false;
    }
  }

  // Non-finite time or non-finite roots: reset instead of propagating NaN.
  if (!std::isfinite(dt)) {
    resetHairSim(rigidPoints, HairAsset{}, state);
    report.anyReset = true;
    report.resetStrands = rigidPoints.size();
    return true;
  }
  for (usize s = 0; s < rigidPoints.size(); ++s) {
    if (!strandFinite(rigidPoints[s])) {
      resetHairSim(rigidPoints, HairAsset{}, state);
      report.anyReset = true;
      report.resetStrands = rigidPoints.size();
      return true;
    }
  }

  // Teleport / recovery: a root jump past the threshold resnaps the strand.
  for (usize s = 0; s < rigidPoints.size(); ++s) {
    const bool jumped =
        distance(state.points[s].empty() ? rigidPoints[s][0] : state.points[s][0],
                 rigidPoints[s][0]) > settings.teleportDistance;
    const bool corrupted = !strandFinite(state.points[s]);
    if (jumped || corrupted) {
      resnapStrand(rigidPoints, s, state);
      report.anyReset = true;
      report.resetStrands += 1;
    }
  }

  const f64 clamped =
      std::min(std::max(dt, settings.minTimestep), settings.maxTimestep);
  const usize substeps = std::max<usize>(settings.substeps, 1);
  const f64 h = clamped / static_cast<f64>(substeps);
  const f64 damping = std::min(std::max(settings.damping, 0.0), 1.0);
  const f64 stiffness = std::min(std::max(settings.stiffness, 0.0), 1.0);
  const f64 maxStretch = std::max(settings.maxStretch, 1.0);
  const std::vector<HairCollisionSphere> spheres = settings.collisions;

  for (usize step = 0; step < substeps; ++step) {
    // Verlet integration with a stiffness pull toward the rigid pose.
    for (usize s = 0; s < rigidPoints.size(); ++s) {
      auto& points = state.points[s];
      auto& previous = state.previous[s];
      const auto& rigid = rigidPoints[s];
      points[0] = rigid[0];  // pinned root
      for (usize i = 1; i < points.size(); ++i) {
        Vec3 velocity{points[i].x - previous[i].x,
                      points[i].y - previous[i].y,
                      points[i].z - previous[i].z};
        velocity.x *= (1.0 - damping);
        velocity.y *= (1.0 - damping);
        velocity.z *= (1.0 - damping);
        previous[i] = points[i];
        points[i].x += velocity.x + settings.gravity.x * h * h;
        points[i].y += velocity.y + settings.gravity.y * h * h;
        points[i].z += velocity.z + settings.gravity.z * h * h;
        points[i].x += (rigid[i].x - points[i].x) * stiffness;
        points[i].y += (rigid[i].y - points[i].y) * stiffness;
        points[i].z += (rigid[i].z - points[i].z) * stiffness;
      }
    }
    // Length constraints (root side is pinned; upper points move).
    for (usize iter = 0; iter < std::max<usize>(settings.constraintIterations, 1);
         ++iter) {
      for (usize s = 0; s < rigidPoints.size(); ++s) {
        auto& points = state.points[s];
        const auto& lengths = state.restLength[s];
        for (usize i = 0; i + 1 < points.size(); ++i) {
          const f64 rest = lengths[i];
          Vec3 delta{points[i + 1].x - points[i].x,
                     points[i + 1].y - points[i].y,
                     points[i + 1].z - points[i].z};
          const f64 len = std::sqrt(delta.x * delta.x + delta.y * delta.y +
                                    delta.z * delta.z);
          const f64 target = rest;  // keep the segment at its rest length
          if (len < 1e-9) continue;
          const f64 excess = len - target;
          if (std::fabs(excess) > rest * (maxStretch - 1.0) &&
              std::fabs(excess) > 1e-5) {
            report.clampedSegments += 1;
          }
          // Full correction on the free end when i == 0 (root pinned),
          // otherwise split the correction between both points.
          const f64 moveTop = (i == 0) ? 1.0 : 0.5;
          const f64 scale = excess / len;
          points[i + 1].x -= delta.x * scale * moveTop;
          points[i + 1].y -= delta.y * scale * moveTop;
          points[i + 1].z -= delta.z * scale * moveTop;
          if (i != 0) {
            points[i].x += delta.x * scale * 0.5;
            points[i].y += delta.y * scale * 0.5;
            points[i].z += delta.z * scale * 0.5;
          }
          const f64 newLen =
              distance(points[i], points[i + 1]) / std::max(rest, 1e-9);
          if (newLen > report.maxStretchObserved) {
            report.maxStretchObserved = newLen;
          }
        }
      }
    }
    // Collision spheres (explicit approximation, per point, no self-collision).
    for (usize s = 0; s < rigidPoints.size(); ++s) {
      auto& points = state.points[s];
      for (usize i = 1; i < points.size(); ++i) {
        for (const HairCollisionSphere& sphere : spheres) {
          const f64 minDist = sphere.radius + 0.0015;
          Vec3 delta{points[i].x - sphere.centerBoneLocal.x,
                     points[i].y - sphere.centerBoneLocal.y,
                     points[i].z - sphere.centerBoneLocal.z};
          const f64 len =
              std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
          if (len < minDist && len > 1e-9) {
            const f64 scale = minDist / len;
            points[i].x = sphere.centerBoneLocal.x + delta.x * scale;
            points[i].y = sphere.centerBoneLocal.y + delta.y * scale;
            points[i].z = sphere.centerBoneLocal.z + delta.z * scale;
          }
        }
      }
    }
    // NaN/inf recovery, strand by strand.
    for (usize s = 0; s < rigidPoints.size(); ++s) {
      if (!strandFinite(state.points[s])) {
        resnapStrand(rigidPoints, s, state);
        report.anyReset = true;
        report.resetStrands += 1;
      }
    }
  }
  return true;
}

// =============================== Rendering ==============================

bool buildHairMesh(const HairAsset& asset,
                   const std::vector<std::vector<Vec3>>& worldPoints,
                   const HairRenderSettings& settings,
                   const HairBudget& budget, MeshData& out,
                   HairRenderStatus& status, std::string& error) {
  status = HairRenderStatus{};
  status.requested = settings.mode;

  if (worldPoints.size() != asset.strands.size()) {
    error = "hair: world point count does not match the asset";
    return false;
  }
  for (usize s = 0; s < asset.strands.size(); ++s) {
    if (worldPoints[s].size() != asset.strands[s].points.size()) {
      error = "hair: world strand size does not match the asset";
      return false;
    }
    for (const Vec3& p : worldPoints[s]) {
      if (!finiteVec(p)) {
        error = "hair: non-finite world point";
        return false;
      }
    }
  }

  MeshData built;

  if (settings.mode == HairRenderMode::Off) {
    status.active = HairRenderMode::Off;
    status.reason = "hair disabled by settings";
    out = std::move(built);
    return true;
  }

  const usize strandCap =
      std::min(settings.maxStrands, budget.maxStrands);
  const usize strandsToBuild = std::min(asset.strands.size(), strandCap);
  const usize dropped = asset.strands.size() - strandsToBuild;

  if (settings.mode == HairRenderMode::Strands) {
    const usize sides = std::max<usize>(settings.radialSides, 3);
    if (settings.thicknessScale <= 0.0 ||
        !std::isfinite(settings.thicknessScale)) {
      error = "hair: invalid thickness scale";
      return false;
    }
    status.active = HairRenderMode::Strands;
    if (dropped > 0) {
      status.reason = "strand budget exceeded; overflow strands dropped";
    }
    usize totalSegments = 0;
    for (usize s = 0; s < strandsToBuild; ++s) {
      totalSegments += asset.strands[s].points.size() - 1;
    }
    if (totalSegments > budget.maxTotalSegments) {
      error = "hair: rendered segment count would exceed budget";
      return false;
    }

    built.positions.reserve(strandsToBuild * 24 * sides);
    built.normals.reserve(strandsToBuild * 24 * sides);
    built.uvs.reserve(strandsToBuild * 24 * sides);
    built.indices.reserve(strandsToBuild * 24 * sides);

    for (usize s = 0; s < strandsToBuild; ++s) {
      const auto& points = worldPoints[s];
      const HairStrand& strand = asset.strands[s];
      const usize ringCount = points.size();
      const u32 base = static_cast<u32>(built.positions.size());
      for (usize i = 0; i < ringCount; ++i) {
        // Stable frame from the strand tangent.
        Vec3 tangent;
        if (i + 1 < ringCount) {
          tangent = normalizedOr(
              Vec3{points[i + 1].x - points[i].x, points[i + 1].y - points[i].y,
                   points[i + 1].z - points[i].z},
              Vec3{0, 1, 0});
        } else {
          tangent = normalizedOr(
              Vec3{points[i].x - points[i - 1].x, points[i].y - points[i - 1].y,
                   points[i].z - points[i - 1].z},
              Vec3{0, 1, 0});
        }
        const Vec3 reference =
            (std::fabs(tangent.y) > 0.9) ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 n1 = normalizedOr(
            Vec3{tangent.y * reference.z - tangent.z * reference.y,
                 tangent.z * reference.x - tangent.x * reference.z,
                 tangent.x * reference.y - tangent.y * reference.x},
            Vec3{1, 0, 0});
        const Vec3 n2{tangent.y * n1.z - tangent.z * n1.y,
                      tangent.z * n1.x - tangent.x * n1.z,
                      tangent.x * n1.y - tangent.y * n1.x};
        const f64 t =
            (ringCount > 1) ? static_cast<f64>(i) / static_cast<f64>(ringCount - 1)
                            : 0.0;
        const f64 radius =
            (strand.thicknessRoot + (strand.thicknessTip - strand.thicknessRoot) * t) *
            settings.thicknessScale;
        for (usize k = 0; k < sides; ++k) {
          const f64 angle =
              6.283185307179586 * static_cast<f64>(k) / static_cast<f64>(sides);
          const f64 c = std::cos(angle), sn = std::sin(angle);
          const Vec3 normal{c * n1.x + sn * n2.x, c * n1.y + sn * n2.y,
                            c * n1.z + sn * n2.z};
          built.positions.push_back(
              Vec3{points[i].x + normal.x * radius, points[i].y + normal.y * radius,
                   points[i].z + normal.z * radius});
          built.normals.push_back(normal);
          built.uvs.push_back(Vec2{static_cast<f64>(k) / static_cast<f64>(sides), t});
        }
      }
      for (usize i = 0; i + 1 < ringCount; ++i) {
        for (usize k = 0; k < sides; ++k) {
          const u32 a = base + static_cast<u32>(i * sides + k);
          const u32 b = base + static_cast<u32>(i * sides + (k + 1) % sides);
          const u32 c = base + static_cast<u32>((i + 1) * sides + k);
          const u32 d = base + static_cast<u32>((i + 1) * sides + (k + 1) % sides);
          built.indices.push_back(a);
          built.indices.push_back(c);
          built.indices.push_back(b);
          built.indices.push_back(b);
          built.indices.push_back(c);
          built.indices.push_back(d);
        }
      }
      status.strandsBuilt += 1;
      status.segmentsBuilt += ringCount - 1;
      status.trianglesBuilt += (ringCount - 1) * sides * 2;
    }
  } else {  // HairRenderMode::CardsFallback
    status.active = HairRenderMode::CardsFallback;
    status.reason =
        "card fallback: flat ribbons per cluster, not strand hair";
    const usize clusters = std::max<usize>(settings.cardClusters, 1);
    const usize segments = std::max<usize>(settings.cardSegments, 1);
    for (usize cluster = 0; cluster < clusters; ++cluster) {
      const usize begin = asset.strands.size() * cluster / clusters;
      const usize end = asset.strands.size() * (cluster + 1) / clusters;
      if (begin >= end || begin >= strandsToBuild) continue;
      const usize endClamped = std::min(end, strandsToBuild);
      // Average the member strands into one center line.
      std::vector<Vec3> center(segments + 1, Vec3{0, 0, 0});
      const usize members = endClamped - begin;
      for (usize s = begin; s < endClamped; ++s) {
        const auto& points = worldPoints[s];
        for (usize j = 0; j <= segments; ++j) {
          const usize idx = (points.size() - 1) * j / segments;
          center[j].x += points[idx].x / static_cast<f64>(members);
          center[j].y += points[idx].y / static_cast<f64>(members);
          center[j].z += points[idx].z / static_cast<f64>(members);
        }
      }
      // Ribbon width from the AVERAGE member spread (a max would turn a
      // loose cluster into one solid cone) plus a visible minimum.
      f64 spreadSum = 0.0;
      usize spreadCount = 0;
      for (usize s = begin; s < endClamped; ++s) {
        const auto& points = worldPoints[s];
        for (usize j = 0; j <= segments; ++j) {
          const usize idx = (points.size() - 1) * j / segments;
          spreadSum += distance(points[idx], center[j]);
          spreadCount += 1;
        }
      }
      const f64 width =
          std::max(0.035,
                   (spreadCount ? spreadSum / static_cast<f64>(spreadCount) : 0.035) *
                       1.25);
      const u32 base = static_cast<u32>(built.positions.size());
      for (usize j = 0; j <= segments; ++j) {
        Vec3 tangent;
        if (j < segments) {
          tangent = normalizedOr(
              Vec3{center[j + 1].x - center[j].x, center[j + 1].y - center[j].y,
                   center[j + 1].z - center[j].z},
              Vec3{0, 1, 0});
        } else {
          tangent = normalizedOr(
              Vec3{center[j].x - center[j - 1].x, center[j].y - center[j - 1].y,
                   center[j].z - center[j - 1].z},
              Vec3{0, 1, 0});
        }
        const Vec3 reference =
            (std::fabs(tangent.y) > 0.9) ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 side = normalizedOr(
            Vec3{tangent.y * reference.z - tangent.z * reference.y,
                 tangent.z * reference.x - tangent.x * reference.z,
                 tangent.x * reference.y - tangent.y * reference.x},
            Vec3{1, 0, 0});
        built.positions.push_back(Vec3{center[j].x - side.x * width,
                                       center[j].y - side.y * width,
                                       center[j].z - side.z * width});
        built.positions.push_back(Vec3{center[j].x + side.x * width,
                                       center[j].y + side.y * width,
                                       center[j].z + side.z * width});
        const Vec3 normal{tangent.y * side.z - tangent.z * side.y,
                          tangent.z * side.x - tangent.x * side.z,
                          tangent.x * side.y - tangent.y * side.x};
        built.normals.push_back(normal);
        built.normals.push_back(normal);
        built.uvs.push_back(Vec2{0, static_cast<f64>(j) / static_cast<f64>(segments)});
        built.uvs.push_back(Vec2{1, static_cast<f64>(j) / static_cast<f64>(segments)});
      }
      for (usize j = 0; j < segments; ++j) {
        const u32 a = base + static_cast<u32>(j * 2);
        const u32 b = base + static_cast<u32>(j * 2 + 1);
        const u32 c = base + static_cast<u32>(j * 2 + 2);
        const u32 d = base + static_cast<u32>(j * 2 + 3);
        built.indices.push_back(a);
        built.indices.push_back(c);
        built.indices.push_back(b);
        built.indices.push_back(b);
        built.indices.push_back(c);
        built.indices.push_back(d);
      }
      status.strandsBuilt += members;
      status.segmentsBuilt += segments;
      status.trianglesBuilt += segments * 2;
    }
    if (dropped > 0) {
      status.reason += "; overflow strands dropped";
    }
  }

  status.trianglesBuilt = built.indices.size() / 3U;
  out = std::move(built);
  return true;
}

// ============================== Capability ==============================

HairCapability hairCapability() noexcept {
  HairCapability capability;
  capability.notes =
      "CPU strand tubes, verlet simulation and card fallback are implemented "
      "and unit-tested in this build. No GPU strand or compute path exists. "
      "No Windows or Android device was available in the testbed, so no "
      "device/driver combination is verified; self-collision is out of scope.";
  return capability;
}

// ====================== Experimental text interchange ===================

bool parseHairText(const std::string& text, HairAsset& out,
                   std::string& error, const Skeleton* skeleton,
                   const HairBudget& budget) {
  HairAsset built;
  std::istringstream stream(text);
  std::string line;
  usize lineNo = 0;
  bool sawHeader = false;
  bool sawEnd = false;
  bool inStrand = false;
  usize strandLine = 0;

  while (std::getline(stream, line)) {
    ++lineNo;
    if (line.size() > 1024) {
      error = "hair: line too long at line " + std::to_string(lineNo);
      return false;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    std::istringstream parts(line);
    std::string keyword;
    parts >> keyword;

    if (!sawHeader) {
      std::string version;
      parts >> version;
      if (keyword != "khair" || version != "1") {
        error = "hair: expected 'khair 1' header";
        return false;
      }
      sawHeader = true;
      continue;
    }
    if (sawEnd) {
      error = "hair: content after 'end'";
      return false;
    }

    if (keyword == "name") {
      std::string name;
      parts >> name;
      std::string extra;
      if (!validNameToken(name) || (parts >> extra)) {
        error = "hair: bad name at line " + std::to_string(lineNo);
        return false;
      }
      built.name = name;
    } else if (keyword == "attach") {
      std::string bone;
      parts >> bone;
      std::string extra;
      if (!validNameToken(bone) || (parts >> extra)) {
        error = "hair: bad attach at line " + std::to_string(lineNo);
        return false;
      }
      built.attachmentBoneName = bone;
    } else if (keyword == "strand") {
      if (inStrand) {
        error = "hair: nested strand at line " + std::to_string(lineNo);
        return false;
      }
      HairStrand strand;
      std::string tr, tt, r, g, b;
      std::string extra;
      if (!(parts >> tr >> tt >> r >> g >> b) || (parts >> extra) ||
          !parseNumber(tr, strand.thicknessRoot) ||
          !parseNumber(tt, strand.thicknessTip) ||
          !parseNumber(r, strand.color.x) || !parseNumber(g, strand.color.y) ||
          !parseNumber(b, strand.color.z)) {
        error = "hair: bad strand header at line " + std::to_string(lineNo);
        return false;
      }
      built.strands.push_back(std::move(strand));
      inStrand = true;
      strandLine = lineNo;
    } else if (keyword == "point") {
      if (!inStrand) {
        error = "hair: point outside strand at line " + std::to_string(lineNo);
        return false;
      }
      Vec3 point;
      std::string x, y, z;
      std::string extra;
      if (!(parts >> x >> y >> z) || (parts >> extra) || !parseNumber(x, point.x) ||
          !parseNumber(y, point.y) || !parseNumber(z, point.z)) {
        error = "hair: bad point at line " + std::to_string(lineNo);
        return false;
      }
      built.strands.back().points.push_back(point);
    } else if (keyword == "endstrand") {
      std::string extra;
      if (!inStrand || (parts >> extra)) {
        error = "hair: bad endstrand at line " + std::to_string(lineNo);
        return false;
      }
      inStrand = false;
    } else if (keyword == "end") {
      std::string extra;
      if (inStrand || (parts >> extra)) {
        error = "hair: bad end at line " + std::to_string(lineNo);
        return false;
      }
      sawEnd = true;
    } else {
      error = "hair: unknown keyword '" + keyword + "' at line " +
              std::to_string(lineNo);
      return false;
    }
  }

  if (!sawHeader) {
    error = "hair: empty input";
    return false;
  }
  if (inStrand) {
    error = "hair: unterminated strand from line " + std::to_string(strandLine);
    return false;
  }
  if (!sawEnd) {
    error = "hair: missing 'end'";
    return false;
  }

  if (skeleton && !built.attachmentBoneName.empty()) {
    const i32 bone = skeleton->findBone(built.attachmentBoneName);
    if (bone < 0) {
      error = "hair: attachment bone '" + built.attachmentBoneName +
              "' not found";
      return false;
    }
    built.attachmentBone = bone;
  }
  std::string validationError;
  if (!validateHairAsset(built, skeleton, budget, validationError)) {
    error = validationError;
    return false;
  }
  out = std::move(built);
  return true;
}

std::string writeHairText(const HairAsset& asset) {
  std::ostringstream stream;
  stream << "khair 1\n";
  if (!asset.name.empty()) stream << "name " << asset.name << "\n";
  if (!asset.attachmentBoneName.empty()) {
    stream << "attach " << asset.attachmentBoneName << "\n";
  }
  for (const HairStrand& strand : asset.strands) {
    stream << "strand " << formatG(strand.thicknessRoot) << " "
           << formatG(strand.thicknessTip) << " " << formatG(strand.color.x)
           << " " << formatG(strand.color.y) << " " << formatG(strand.color.z)
           << "\n";
    for (const Vec3& p : strand.points) {
      stream << "point " << formatG(p.x) << " " << formatG(p.y) << " "
             << formatG(p.z) << "\n";
    }
    stream << "endstrand\n";
  }
  stream << "end\n";
  return stream.str();
}

bool loadHairFile(const std::string& path, HairAsset& out, std::string& error,
                  const Skeleton* skeleton, const HairBudget& budget) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "hair: cannot open '" + path + "'";
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  return parseHairText(buffer.str(), out, error, skeleton, budget);
}

bool saveHairFile(const std::string& path, const HairAsset& asset,
                  std::string& error) {
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    error = "hair: cannot write '" + path + "'";
    return false;
  }
  file << writeHairText(asset);
  if (!file) {
    error = "hair: write failed for '" + path + "'";
    return false;
  }
  return true;
}

}  // namespace kimia
