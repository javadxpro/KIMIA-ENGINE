#include <kimia/Skeleton.h>

#include <kimia/JobSystem.h>
#include <kimia/Mesh.h>

#include <algorithm>
#include <cmath>
#include <future>

namespace kimia {

namespace {

constexpr f64 kEpsilon = 1e-12;

Vec3 lerpVec3(const Vec3& a, const Vec3& b, f64 t) { return a + (b - a) * t; }

// Shortest-arc quaternion interpolation. Falls back to a normalized lerp
// for nearly-identical rotations, where slerp's sine term goes to zero.
Quat slerp(const Quat& a, const Quat& b, f64 t) {
  f64 ax = a.x, ay = a.y, az = a.z, aw = a.w;
  f64 bx = b.x, by = b.y, bz = b.z, bw = b.w;
  f64 dot = ax * bx + ay * by + az * bz + aw * bw;
  // Take the short way round: q and -q are the same rotation.
  if (dot < 0.0) {
    bx = -bx;
    by = -by;
    bz = -bz;
    bw = -bw;
    dot = -dot;
  }
  if (dot > 0.9995) {
    Quat out;
    out.x = ax + (bx - ax) * t;
    out.y = ay + (by - ay) * t;
    out.z = az + (bz - az) * t;
    out.w = aw + (bw - aw) * t;
    return out.normalized();
  }
  const f64 theta = std::acos(dot);
  const f64 sinTheta = std::sin(theta);
  if (std::abs(sinTheta) < kEpsilon) return a;
  const f64 scaleA = std::sin((1.0 - t) * theta) / sinTheta;
  const f64 scaleB = std::sin(t * theta) / sinTheta;
  Quat out;
  out.x = ax * scaleA + bx * scaleB;
  out.y = ay * scaleA + by * scaleB;
  out.z = az * scaleA + bz * scaleB;
  out.w = aw * scaleA + bw * scaleB;
  return out.normalized();
}

Transform3D blend(const Transform3D& a, const Transform3D& b, f64 t) {
  Transform3D out;
  out.position = lerpVec3(a.position, b.position, t);
  out.scale = lerpVec3(a.scale, b.scale, t);
  out.rotation = slerp(a.rotation, b.rotation, t);
  return out;
}

}  // namespace

i32 Skeleton::findBone(const std::string& name) const {
  for (usize i = 0; i < bones.size(); ++i) {
    if (bones[i].name == name) return static_cast<i32>(i);
  }
  return kNoParentBone;
}

bool Skeleton::isValid() const {
  for (usize i = 0; i < bones.size(); ++i) {
    const i32 parent = bones[i].parent;
    if (parent == kNoParentBone) continue;
    if (parent < 0 || static_cast<usize>(parent) >= bones.size()) return false;
    // A parent must come first, which is what lets one forward pass work.
    if (static_cast<usize>(parent) >= i) return false;
  }
  return true;
}

Transform3D blendTransforms(const Transform3D& from, const Transform3D& to, f64 amount) {
  return blend(from, to, amount);
}

f64 VertexSkin::totalWeight() const {
  f64 total = 0.0;
  for (u32 i = 0; i < kMaxBoneInfluences; ++i) total += weights[i];
  return total;
}

void VertexSkin::normalize() {
  const f64 total = totalWeight();
  if (total <= kEpsilon) return;  // no influences: leave it rigid
  for (u32 i = 0; i < kMaxBoneInfluences; ++i) weights[i] /= total;
}

bool SkinnedMesh::isValid() const {
  if (!bindMesh.isValid()) return false;
  if (!skeleton.isValid() || skeleton.isEmpty()) return false;
  if (skins.size() != bindMesh.positions.size()) return false;
  for (const VertexSkin& skin : skins) {
    for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
      if (skin.weights[i] == 0.0) continue;
      if (static_cast<usize>(skin.bones[i]) >= skeleton.bones.size()) return false;
    }
  }
  return true;
}

Transform3D sampleTrack(const BoneTrack& track, f64 time) {
  if (track.keys.empty()) return Transform3D{};
  if (track.keys.size() == 1U) return track.keys.front().pose;
  // Hold the ends rather than extrapolating.
  if (time <= track.keys.front().time) return track.keys.front().pose;
  if (time >= track.keys.back().time) return track.keys.back().pose;
  for (usize i = 1; i < track.keys.size(); ++i) {
    const BoneKey& next = track.keys[i];
    if (time > next.time) continue;
    const BoneKey& previous = track.keys[i - 1U];
    const f64 span = next.time - previous.time;
    if (span <= kEpsilon) return next.pose;
    return blend(previous.pose, next.pose, (time - previous.time) / span);
  }
  return track.keys.back().pose;
}

f64 clipTime(const AnimationClip& clip, f64 time) {
  if (clip.duration <= kEpsilon) return 0.0;
  if (!clip.loop) {
    if (time <= 0.0) return 0.0;
    return time >= clip.duration ? clip.duration : time;
  }
  f64 wrapped = std::fmod(time, clip.duration);
  if (wrapped < 0.0) wrapped += clip.duration;  // running the clip backwards
  return wrapped;
}

void samplePose(const Skeleton& skeleton, const AnimationClip& clip, f64 time,
                std::vector<Transform3D>& out) {
  out.assign(skeleton.bones.size(), Transform3D{});
  // Start from the rest pose, so bones the clip says nothing about simply
  // stay where the artist left them.
  for (usize i = 0; i < skeleton.bones.size(); ++i) out[i] = skeleton.bones[i].restPose;
  const f64 local = clipTime(clip, time);
  for (const BoneTrack& track : clip.tracks) {
    if (track.bone < 0 || static_cast<usize>(track.bone) >= out.size()) continue;
    if (track.keys.empty()) continue;
    out[static_cast<usize>(track.bone)] = sampleTrack(track, local);
  }
}

void computeWorldMatrices(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses,
                          std::vector<Mat4>& out) {
  const usize count = skeleton.bones.size();
  out.assign(count, Mat4{});
  for (usize i = 0; i < count; ++i) {
    const Mat4 local = i < localPoses.size() ? localPoses[i].toMat4() : skeleton.bones[i].restPose.toMat4();
    const i32 parent = skeleton.bones[i].parent;
    // The parent is always earlier in the array (Skeleton::isValid), so its
    // world matrix is already finished.
    if (parent == kNoParentBone || static_cast<usize>(parent) >= i) {
      out[i] = local;
    } else {
      out[i] = out[static_cast<usize>(parent)] * local;
    }
  }
}

std::vector<BoneMarker> boneMarkers(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses) {
  std::vector<Mat4> world;
  computeWorldMatrices(skeleton, localPoses, world);
  std::vector<BoneMarker> markers;
  markers.resize(skeleton.bones.size());
  for (usize i = 0; i < skeleton.bones.size(); ++i) {
    BoneMarker& marker = markers[i];
    marker.name = skeleton.bones[i].name;
    marker.start = world[i] * Vec3{0.0, 0.0, 0.0};
    marker.end = Vec3{0.0, 0.0, 0.0};
    usize childCount = 0U;
    for (usize child = 0; child < skeleton.bones.size(); ++child) {
      if (skeleton.bones[child].parent != static_cast<i32>(i)) continue;
      marker.end += world[child] * Vec3{0.0, 0.0, 0.0};
      ++childCount;
    }
    if (childCount > 0U) {
      marker.end = marker.end * (1.0 / static_cast<f64>(childCount));
    } else {
      marker.end = marker.start;
    }
    marker.center = (marker.start + marker.end) * 0.5;
    marker.localStart = marker.start;
    marker.localEnd = marker.end;
    marker.localCenter = marker.center;
    marker.length = (marker.end - marker.start).length();
  }
  return markers;
}

void computeSkinMatrices(const Skeleton& skeleton, const std::vector<Transform3D>& localPoses,
                         std::vector<Mat4>& out) {
  std::vector<Mat4> world;
  computeWorldMatrices(skeleton, localPoses, world);
  out.assign(world.size(), Mat4{});
  for (usize i = 0; i < world.size(); ++i) {
    out[i] = world[i] * skeleton.bones[i].inverseBindPose;
  }
}

namespace {

// Shortest-arc rotation taking unit vector a to unit vector b.
Quat shortestArcQuat(const Vec3& a, const Vec3& b) {
  const f64 d = std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0, 1.0);
  if (d > 1.0 - 1e-8) return Quat{};
  if (d < -1.0 + 1e-8) {
    const Vec3 ref = std::abs(a.x) < 0.9 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
    const Vec3 axis = cross(a, ref).normalized();
    return Quat::fromAxisAngle(axis, 3.14159265358979323846);
  }
  const Vec3 axis = cross(a, b);
  const f64 s = axis.length();
  return Quat::fromAxisAngle(axis * (1.0 / s), std::atan2(s, d)).normalized();
}

Vec3 matTranslation(const Mat4& m) {
  return Vec3{m.m_[12], m.m_[13], m.m_[14]};
}

// Writes the local rotation that gives `bone` the world rotation
// `worldQuat` under the current pose (`world` = current world matrices).
void setBoneWorldRotation(const Skeleton& skeleton, std::vector<Transform3D>& pose,
                          const std::vector<Mat4>& world, i32 bone, const Quat& worldQuat) {
  const i32 parent = skeleton.bones[static_cast<usize>(bone)].parent;
  const Quat parentWorld =
      parent >= 0 ? Quat::fromMat4(world[static_cast<usize>(parent)]) : Quat{};
  pose[static_cast<usize>(bone)].rotation =
      (parentWorld.normalized().conjugated() * worldQuat).normalized();
}

}  // namespace

bool solveTwoBoneIK(const Skeleton& skeleton, std::vector<Transform3D>& pose,
                    const TwoBoneIKParams& params, Vec3* achievedEnd) {
  const i32 rootBone = params.rootBone;
  const i32 midBone = params.midBone;
  const usize boneCount = skeleton.bones.size();
  if (rootBone < 0 || midBone < 0 || static_cast<usize>(rootBone) >= boneCount ||
      static_cast<usize>(midBone) >= boneCount || pose.size() != boneCount)
    return false;
  if (skeleton.bones[static_cast<usize>(midBone)].parent != rootBone) return false;

  // Bind lengths from the rest pose.
  std::vector<Transform3D> restLocals;
  restLocals.reserve(boneCount);
  for (const Bone& bone : skeleton.bones) restLocals.push_back(bone.restPose);
  std::vector<Mat4> bindWorld;
  computeWorldMatrices(skeleton, restLocals, bindWorld);
  const Vec3 j0Bind = matTranslation(bindWorld[static_cast<usize>(rootBone)]);
  const Vec3 j1Bind = matTranslation(bindWorld[static_cast<usize>(midBone)]);
  const f64 len1 = (j1Bind - j0Bind).length();
  const f64 len2 = (params.endRest - j1Bind).length();
  if (!(len1 > 1e-9) || !(len2 > 1e-9) || !std::isfinite(len1 + len2)) return false;

  std::vector<Mat4> world;
  computeWorldMatrices(skeleton, pose, world);
  const Vec3 j0 = matTranslation(world[static_cast<usize>(rootBone)]);
  const Vec3 j1 = matTranslation(world[static_cast<usize>(midBone)]);

  // Reach window from the flexion limits: interior angle theta at the mid
  // joint obeys dist^2 = L1^2 + L2^2 - 2 L1 L2 cos(theta); flexion = 180-theta.
  const auto distForFlexion = [&](f64 flexionDeg) {
    const f64 theta = (180.0 - std::clamp(flexionDeg, 0.0, 179.0)) * 3.14159265358979323846 / 180.0;
    const f64 d2 = len1 * len1 + len2 * len2 - 2.0 * len1 * len2 * std::cos(theta);
    return std::sqrt(std::max(0.0, d2));
  };
  const f64 distMin = distForFlexion(params.maxFlexionDeg);
  const f64 distMax = std::min(len1 + len2 - 1e-5, distForFlexion(params.minFlexionDeg));
  if (!(distMax > distMin)) return false;

  Vec3 toTarget = params.target - j0;
  f64 dist = toTarget.length();
  if (!(dist > 1e-9) || !std::isfinite(dist)) {
    toTarget = j1 - j0;
    dist = toTarget.length();
    if (!(dist > 1e-9)) return false;
  }
  const Vec3 dir = toTarget * (1.0 / dist);
  dist = std::clamp(dist, distMin, distMax);
  const Vec3 clampedTarget = j0 + dir * dist;

  // Desired mid-joint position via the law of cosines, bent toward the pole.
  Vec3 pole = params.poleDir - dir * (params.poleDir.x * dir.x + params.poleDir.y * dir.y +
                                      params.poleDir.z * dir.z);
  if (pole.length() < 1e-6) {
    const Vec3 ref = std::abs(dir.x) < 0.9 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
    pole = cross(dir, ref);
  }
  pole = pole.normalized();
  const f64 cosA = std::clamp((len1 * len1 + dist * dist - len2 * len2) / (2.0 * len1 * dist), -1.0, 1.0);
  const f64 sinA = std::sqrt(std::max(0.0, 1.0 - cosA * cosA));
  const Vec3 j1Wanted = j0 + (dir * cosA + pole * sinA) * len1;

  // Rotate the root bone so the mid joint lands on j1Wanted.
  const Vec3 curDir0 = (j1 - j0).normalized();
  const Vec3 wantDir0 = (j1Wanted - j0).normalized();
  const Quat q0 = shortestArcQuat(curDir0, wantDir0);
  const Quat rootWorldQuat = Quat::fromMat4(world[static_cast<usize>(rootBone)]);
  setBoneWorldRotation(skeleton, pose, world, rootBone, (q0 * rootWorldQuat).normalized());

  // Rotate the mid bone so the end effector lands on the clamped target.
  computeWorldMatrices(skeleton, pose, world);
  const Vec3 j1Now = matTranslation(world[static_cast<usize>(midBone)]);
  const Vec3 endLocal = skeleton.bones[static_cast<usize>(midBone)].inverseBindPose * params.endRest;
  const Vec3 endNow = world[static_cast<usize>(midBone)] * endLocal;
  if (achievedEnd != nullptr) *achievedEnd = endNow;
  const Vec3 curDir1 = (endNow - j1Now);
  const Vec3 wantDir1 = (clampedTarget - j1Now);
  if (curDir1.length() > 1e-9 && wantDir1.length() > 1e-9) {
    const Quat q1 = shortestArcQuat(curDir1.normalized(), wantDir1.normalized());
    const Quat midWorldQuat = Quat::fromMat4(world[static_cast<usize>(midBone)]);
    setBoneWorldRotation(skeleton, pose, world, midBone, (q1 * midWorldQuat).normalized());
    if (achievedEnd != nullptr) {
      computeWorldMatrices(skeleton, pose, world);
      *achievedEnd = world[static_cast<usize>(midBone)] * endLocal;
    }
  }

  // Phase 47 end orientation: rotate the end bone about the achieved end
  // point until its sole normal matches the desired surface normal. The
  // pivot is the end point itself, so the position solve above is not
  // disturbed (the mid joint swings on the arc around the planted end).
  if (params.endNormal.length() > 1e-9 && params.endNormalWeight > 0.0) {
    computeWorldMatrices(skeleton, pose, world);
    const Quat endWorldQuat = Quat::fromMat4(world[static_cast<usize>(midBone)]);
    Vec3 soleBind = params.soleNormalBind;
    if (soleBind.length() < 1e-9) {
      const Quat bindWorldRot =
          Quat::fromMat4(skeleton.bones[static_cast<usize>(midBone)].inverseBindPose)
              .normalized()
              .conjugated();
      soleBind = bindWorldRot.rotate(Vec3{0.0, -1.0, 0.0});
    }
    if (soleBind.length() > 1e-9) {
      const Vec3 soleNow = endWorldQuat.rotate(soleBind.normalized());
      const Vec3 wantSole = params.endNormal.normalized() * -1.0;
      const Quat dqFull = shortestArcQuat(soleNow, wantSole);
      const Quat dq = Quat::slerp(Quat{}, dqFull, std::clamp(params.endNormalWeight, 0.0, 1.0));
      if (std::abs(dq.w) < 1.0 - 1e-10 || dq.x != 0.0 || dq.y != 0.0 || dq.z != 0.0) {
        const Vec3 pivot = world[static_cast<usize>(midBone)] * endLocal;
        const Vec3 originNow = matTranslation(world[static_cast<usize>(midBone)]);
        const Vec3 originNew = pivot + dq.rotate(originNow - pivot);
        setBoneWorldRotation(skeleton, pose, world, midBone, (dq * endWorldQuat).normalized());
        const i32 parent = skeleton.bones[static_cast<usize>(midBone)].parent;
        const Mat4 parentWorld =
            parent >= 0 ? world[static_cast<usize>(parent)] : Mat4{};
        pose[static_cast<usize>(midBone)].position = parentWorld.inverse() * originNew;
        if (achievedEnd != nullptr) *achievedEnd = pivot;
      }
    }
  }
  return true;
}

namespace {
// Affine point/direction transforms reading the column-major storage
// directly (12 mul-adds instead of the full 4x4-by-Vec4 path). Skin
// matrices are affine by construction (world * inverseBind), and the
// generic operator* path dropped the w row without dividing anyway, so
// results are identical for every matrix skinning can produce.
Vec3 affinePoint(const Mat4& m, const Vec3& v) {
  return Vec3{m.m_[0] * v.x + m.m_[4] * v.y + m.m_[8] * v.z + m.m_[12],
              m.m_[1] * v.x + m.m_[5] * v.y + m.m_[9] * v.z + m.m_[13],
              m.m_[2] * v.x + m.m_[6] * v.y + m.m_[10] * v.z + m.m_[14]};
}

Vec3 affineDirection(const Mat4& m, const Vec3& v) {
  return Vec3{m.m_[0] * v.x + m.m_[4] * v.y + m.m_[8] * v.z,
              m.m_[1] * v.x + m.m_[5] * v.y + m.m_[9] * v.z,
              m.m_[2] * v.x + m.m_[6] * v.y + m.m_[10] * v.z};
}

// True when the upper 3x3 is s*R (orthogonal columns of one shared length):
// then inverse-transpose equals (upper 3x3)/s^2 exactly, no inversion
// needed. Mirrored rotations (negative determinant) are included — columns
// stay orthogonal and equal-length and the identity holds regardless.
bool uniformRotationScaleSquared(const Mat4& m, f64& scaleSquared) {
  const f64 c00 = m.m_[0], c10 = m.m_[1], c20 = m.m_[2];
  const f64 c01 = m.m_[4], c11 = m.m_[5], c21 = m.m_[6];
  const f64 c02 = m.m_[8], c12 = m.m_[9], c22 = m.m_[10];
  const f64 l0 = c00 * c00 + c10 * c10 + c20 * c20;
  const f64 l1 = c01 * c01 + c11 * c11 + c21 * c21;
  const f64 l2 = c02 * c02 + c12 * c12 + c22 * c22;
  if (l0 <= kEpsilon || !std::isfinite(l0 + l1 + l2)) return false;
  const f64 tol = l0 * 1e-9;
  if (std::abs(l1 - l0) > tol || std::abs(l2 - l0) > tol) return false;
  if (std::abs(c00 * c01 + c10 * c11 + c20 * c21) > tol) return false;
  if (std::abs(c00 * c02 + c10 * c12 + c20 * c22) > tol) return false;
  if (std::abs(c01 * c02 + c11 * c12 + c21 * c22) > tol) return false;
  scaleSquared = l0;
  return true;
}

Mat4 scaledUpper3x3(const Mat4& m, f64 factor) {
  Mat4 result = m;  // translation/w row are unused for directions
  result.m_[0] *= factor;
  result.m_[1] *= factor;
  result.m_[2] *= factor;
  result.m_[4] *= factor;
  result.m_[5] *= factor;
  result.m_[6] *= factor;
  result.m_[8] *= factor;
  result.m_[9] *= factor;
  result.m_[10] *= factor;
  return result;
}
}  // namespace

bool skinMesh(const SkinnedMesh& mesh, const std::vector<Mat4>& skinMatrices, MeshData& out, JobSystem* jobs) {
  if (!mesh.isValid()) return false;
  if (skinMatrices.size() != mesh.skeleton.bones.size()) return false;
  // Strict input policy: nothing is silently repaired or dropped. Invalid
  // bindings fail the whole call and leave `out` untouched. One fused pass
  // validates and precomputes the per-vertex totals/active counts, so the
  // skins array is streamed twice (here + skinning) instead of three times.
  std::vector<f64> invTotals(mesh.skins.size(), 0.0);
  std::vector<u32> activeCounts(mesh.skins.size(), 0U);
  for (usize v = 0; v < mesh.skins.size(); ++v) {
    const VertexSkin& skin = mesh.skins[v];
    f64 total = 0.0;
    u32 active = 0U;
    for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
      const f64 weight = skin.weights[i];
      if (!std::isfinite(weight) || weight < 0.0) return false;
      if (weight > 0.0) {
        if (static_cast<usize>(skin.bones[i]) >= skinMatrices.size()) return false;
        total += weight;
        ++active;
      }
    }
    invTotals[v] = total > kEpsilon ? 1.0 / total : 0.0;
    activeCounts[v] = active;
  }
  // Per-bone normal matrices: inverse transpose (correct under non-uniform
  // scale). Rotation+uniform-scale bones (the overwhelmingly common case)
  // take the exact algebraic shortcut upper3x3 / s^2 instead of inverting;
  // anything else keeps the general inverse, and a singular or non-finite
  // determinant falls back to the direct matrix (documented approximation).
  std::vector<Mat4> normalMatrices(skinMatrices.size());
  for (usize i = 0; i < skinMatrices.size(); ++i) {
    f64 scaleSquared = 0.0;
    if (uniformRotationScaleSquared(skinMatrices[i], scaleSquared)) {
      normalMatrices[i] = scaledUpper3x3(skinMatrices[i], 1.0 / scaleSquared);
      continue;
    }
    const f64 det = skinMatrices[i].determinant();
    normalMatrices[i] = (det != 0.0 && std::isfinite(det))
                            ? skinMatrices[i].inverse().transposed()
                            : skinMatrices[i];
  }

  out = mesh.bindMesh;  // topology, uvs and names carry over untouched
  const bool hasNormals = mesh.bindMesh.normals.size() == mesh.bindMesh.positions.size();
  const usize vertexCount = mesh.bindMesh.positions.size();
  // Per-vertex work is independent, so a contiguous range is a safe chunk
  // for parallel execution: identical results bit-for-bit, any thread count.
  const auto skinRange = [&](usize begin, usize end) {
    for (usize v = begin; v < end; ++v) {
      const VertexSkin& skin = mesh.skins[v];
      const f64 invTotal = invTotals[v];
      if (invTotal == 0.0) continue;  // unweighted vertex: stays rigid

      const Vec3& bindPosition = mesh.bindMesh.positions[v];
      if (activeCounts[v] == 1U) {
        // Rigid vertex: the single share is exactly 1 (weight/total with one
        // nonzero term), so no accumulation or division is needed.
        usize onlyBone = 0U;
        for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
          if (skin.weights[i] > 0.0) onlyBone = static_cast<usize>(skin.bones[i]);
        }
        out.positions[v] = affinePoint(skinMatrices[onlyBone], bindPosition);
        if (hasNormals) {
          const Vec3 n = affineDirection(normalMatrices[onlyBone], mesh.bindMesh.normals[v]);
          const f64 length = n.length();
          out.normals[v] = length > kEpsilon ? n * (1.0 / length) : mesh.bindMesh.normals[v];
        }
        continue;
      }
      // Scalar accumulation (phase 45 perf): avoids Vec3 temporaries in the
      // hot loop; per-component addition order is unchanged, so results are
      // bit-identical to the Vec3 version.
      f64 px = 0.0, py = 0.0, pz = 0.0, nx = 0.0, ny = 0.0, nz = 0.0;
      if (hasNormals) {
        const Vec3& bindNormal = mesh.bindMesh.normals[v];
        for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
          const f64 weight = skin.weights[i];
          if (weight == 0.0) continue;
          const usize bone = static_cast<usize>(skin.bones[i]);  // validated above
          const f64 share = weight * invTotal;
          const Mat4& m = skinMatrices[bone];
          px += (m.m_[0] * bindPosition.x + m.m_[4] * bindPosition.y + m.m_[8] * bindPosition.z + m.m_[12]) * share;
          py += (m.m_[1] * bindPosition.x + m.m_[5] * bindPosition.y + m.m_[9] * bindPosition.z + m.m_[13]) * share;
          pz += (m.m_[2] * bindPosition.x + m.m_[6] * bindPosition.y + m.m_[10] * bindPosition.z + m.m_[14]) * share;
          const Mat4& nm = normalMatrices[bone];
          nx += (nm.m_[0] * bindNormal.x + nm.m_[4] * bindNormal.y + nm.m_[8] * bindNormal.z) * share;
          ny += (nm.m_[1] * bindNormal.x + nm.m_[5] * bindNormal.y + nm.m_[9] * bindNormal.z) * share;
          nz += (nm.m_[2] * bindNormal.x + nm.m_[6] * bindNormal.y + nm.m_[10] * bindNormal.z) * share;
        }
        out.positions[v] = Vec3{px, py, pz};
        const f64 length = std::sqrt(nx * nx + ny * ny + nz * nz);
        out.normals[v] = length > kEpsilon ? Vec3{nx * (1.0 / length), ny * (1.0 / length), nz * (1.0 / length)}
                                           : mesh.bindMesh.normals[v];
      } else {
        for (u32 i = 0; i < kMaxBoneInfluences; ++i) {
          const f64 weight = skin.weights[i];
          if (weight == 0.0) continue;
          const usize bone = static_cast<usize>(skin.bones[i]);  // validated above
          const f64 share = weight * invTotal;
          const Mat4& m = skinMatrices[bone];
          px += (m.m_[0] * bindPosition.x + m.m_[4] * bindPosition.y + m.m_[8] * bindPosition.z + m.m_[12]) * share;
          py += (m.m_[1] * bindPosition.x + m.m_[5] * bindPosition.y + m.m_[9] * bindPosition.z + m.m_[13]) * share;
          pz += (m.m_[2] * bindPosition.x + m.m_[6] * bindPosition.y + m.m_[10] * bindPosition.z + m.m_[14]) * share;
        }
        out.positions[v] = Vec3{px, py, pz};
      }
    }
  };

  constexpr usize kParallelMinVertices = 16384U;  // measured phase 45: below this, dispatch overhead wins
  if (jobs != nullptr && vertexCount >= kParallelMinVertices && jobs->workerCount() > 1U) {
    const usize chunks = jobs->workerCount();
    const usize chunkSize = (vertexCount + chunks - 1U) / chunks;
    std::vector<std::future<void>> pending;
    pending.reserve(chunks - 1U);
    for (usize c = 1U; c < chunks; ++c) {
      const usize begin = c * chunkSize;
      if (begin >= vertexCount) break;
      const usize end = std::min(vertexCount, begin + chunkSize);
      std::future<void> future;
      if (!jobs->trySubmit([&, begin, end] { skinRange(begin, end); }, future)) break;
      pending.push_back(std::move(future));
    }
    const usize submitted = pending.size();
    skinRange(0U, std::min(vertexCount, (submitted + 1U) * chunkSize));
    for (auto& future : pending) future.get();
    if (submitted + 1U < chunks) {
      // Some chunks were rejected (pool saturated): the tail still needs
      // skinning, on this thread, before returning.
      skinRange((submitted + 1U) * chunkSize, vertexCount);
    }
  } else {
    skinRange(0U, vertexCount);
  }
  return true;
}

bool poseMesh(const SkinnedMesh& mesh, const AnimationClip& clip, f64 time, MeshData& out, JobSystem* jobs) {
  if (!mesh.isValid()) return false;
  std::vector<Transform3D> pose;
  samplePose(mesh.skeleton, clip, time, pose);
  std::vector<Mat4> matrices;
  computeSkinMatrices(mesh.skeleton, pose, matrices);
  return skinMesh(mesh, matrices, out, jobs);
}

MeshData skeletonStickMesh(const Skeleton& skeleton, const std::vector<Vec3>& joints, f64 thickness) {
  MeshData out;
  out.name = "stick";
  if (skeleton.bones.size() != joints.size()) return out;
  f64 stick = thickness;
  if (!(stick > 1e-9)) {
    // Auto: 2% of the figure's own span, so the unit the file was
    // authored in (Mixamo ships centimetres) never matters.
    f64 span = 0.0;
    for (const Vec3& a : joints) {
      for (const Vec3& b : joints) {
        const Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
        span = std::max(span, d.length());
      }
    }
    stick = span > 1e-9 ? span * 0.02 : 0.035;
  }
  // Every box is a transformed unit cube, so the winding stays correct.
  const MeshData unit = makeCube(1.0);
  const auto addBox = [&out, &unit](const Mat4& box) {
    const u32 base = static_cast<u32>(out.positions.size());
    for (const Vec3& corner : unit.positions) out.positions.push_back(box * corner);
    for (const Vec3& normal : unit.normals) {
      const Vec3 turned = box.transformDirection(normal);
      const f64 length = turned.length();
      out.normals.push_back(length > kEpsilon ? turned * (1.0 / length) : normal);
    }
    out.uvs.insert(out.uvs.end(), unit.uvs.begin(), unit.uvs.end());
    for (const u32 index : unit.indices) out.indices.push_back(base + index);
  };
  // One stretched box per bone, running from the parent joint to the bone.
  for (usize b = 0; b < skeleton.bones.size(); ++b) {
    const i32 parent = skeleton.bones[b].parent;
    if (parent < 0 || static_cast<usize>(parent) >= joints.size()) continue;
    const Vec3 from = joints[static_cast<usize>(parent)];
    const Vec3 to = joints[b];
    const Vec3 run = to - from;
    const f64 length = run.length();
    if (!(length > 1e-9)) continue;
    const Vec3 axis = run * (1.0 / length);
    const Vec3 helper = std::abs(axis.y) > 0.9 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
    const Vec3 side = cross(helper, axis).normalized();
    const Vec3 up = cross(side, axis);
    Mat4 basis;  // columns: side, axis, up — the box's Y runs along the bone
    basis.at(0, 0) = side.x;
    basis.at(0, 1) = side.y;
    basis.at(0, 2) = side.z;
    basis.at(1, 0) = axis.x;
    basis.at(1, 1) = axis.y;
    basis.at(1, 2) = axis.z;
    basis.at(2, 0) = up.x;
    basis.at(2, 1) = up.y;
    basis.at(2, 2) = up.z;
    const Vec3 mid{(from.x + to.x) * 0.5, (from.y + to.y) * 0.5, (from.z + to.z) * 0.5};
    addBox(Mat4::translation(mid) * basis * Mat4::scaling(Vec3{stick, length, stick}));
  }
  // A cube on every joint so the figure reads at a glance.
  for (const Vec3& joint : joints) {
    addBox(Mat4::translation(joint) * Mat4::scaling(Vec3{stick * 1.6, stick * 1.6, stick * 1.6}));
  }
  return out;
}

std::vector<Vec3> restJointPositions(const Skeleton& skeleton) {
  std::vector<Transform3D> rest;
  rest.reserve(skeleton.bones.size());
  for (const Bone& bone : skeleton.bones) rest.push_back(bone.restPose);
  std::vector<Mat4> world;
  computeWorldMatrices(skeleton, rest, world);
  std::vector<Vec3> joints;
  joints.reserve(world.size());
  for (const Mat4& matrix : world) {
    joints.push_back(Vec3{matrix.at(3, 0), matrix.at(3, 1), matrix.at(3, 2)});
  }
  return joints;
}

// --- Posing a figure without a model (stage 33) ---
//
// A rig, not a character. The engine supplies the joints so a player is
// visibly a figure with limbs; the ART is always the user's to bring.

namespace {

// Proportions as fractions of total height, near enough to a real body
// that the walk reads correctly.
constexpr f64 kHipHeight = 0.53;
constexpr f64 kChestRise = 0.24;
constexpr f64 kHeadRise = 0.16;
constexpr f64 kShoulderHalf = 0.11;
constexpr f64 kHipHalf = 0.055;
constexpr f64 kUpperArm = 0.16;
constexpr f64 kForearm = 0.15;
constexpr f64 kThigh = 0.26;
constexpr f64 kShin = 0.25;

Bone makeBone(const char* name, i32 parent, const Vec3& offset) {
  Bone bone;
  bone.name = name;
  bone.parent = parent;
  bone.restPose.position = offset;
  return bone;
}

}  // namespace

Skeleton makeFigureRig(f64 height) {
  if (height <= 0.0) height = 1.7;
  Skeleton rig;
  rig.bones.reserve(static_cast<usize>(FigureBone::Count));

  // Hips are the root: everything else hangs off them, so moving the root
  // moves the whole figure.
  rig.bones.push_back(makeBone("Hips", kNoParentBone, Vec3{0.0, height * kHipHeight, 0.0}));
  rig.bones.push_back(makeBone("Chest", 0, Vec3{0.0, height * kChestRise, 0.0}));
  rig.bones.push_back(makeBone("Head", 1, Vec3{0.0, height * kHeadRise, 0.0}));

  // Arms hang from the chest, legs from the hips. Each limb bone must
  // carry the LENGTH of its segment, not just the offset to one side:
  // rotating a zero-length bone moves nothing, which is exactly what went
  // wrong the first time — the legs refused to swing at all.
  //
  // LeftArm sits at the shoulder and reaches down the upper arm; LeftHand
  // continues down the forearm. Same idea for the legs, so a knee is a
  // real hinge at the bottom of a real thigh.
  rig.bones.push_back(makeBone("LeftArm", 1, Vec3{height * kShoulderHalf, -height * kUpperArm, 0.0}));
  rig.bones.push_back(makeBone("LeftHand", 3, Vec3{0.0, -height * kForearm, 0.0}));
  rig.bones.push_back(makeBone("RightArm", 1, Vec3{-height * kShoulderHalf, -height * kUpperArm, 0.0}));
  rig.bones.push_back(makeBone("RightHand", 5, Vec3{0.0, -height * kForearm, 0.0}));
  rig.bones.push_back(makeBone("LeftLeg", 0, Vec3{height * kHipHalf, -height * kThigh, 0.0}));
  rig.bones.push_back(makeBone("LeftFoot", 7, Vec3{0.0, -height * kShin, 0.0}));
  rig.bones.push_back(makeBone("RightLeg", 0, Vec3{-height * kHipHalf, -height * kThigh, 0.0}));
  rig.bones.push_back(makeBone("RightFoot", 9, Vec3{0.0, -height * kShin, 0.0}));

  // The bind pose is the rest pose, so a figure posed at rest is exactly
  // the shape built here.
  std::vector<Transform3D> rest(rig.bones.size());
  for (usize i = 0; i < rig.bones.size(); ++i) rest[i] = rig.bones[i].restPose;
  std::vector<Mat4> world;
  computeWorldMatrices(rig, rest, world);
  for (usize i = 0; i < rig.bones.size(); ++i) rig.bones[i].inverseBindPose = world[i].inverse();
  return rig;
}

void poseFigure(const Skeleton& rig, const FigureMotion& motion, std::vector<Transform3D>& out) {
  out.assign(rig.bones.size(), Transform3D{});
  for (usize i = 0; i < rig.bones.size(); ++i) out[i] = rig.bones[i].restPose;
  if (rig.bones.size() < static_cast<usize>(FigureBone::Count)) return;

  const auto index = [](FigureBone bone) { return static_cast<usize>(bone); };
  const auto swing = [](f64 radians) { return Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, radians); };

  // Knocked out: fold forward and drop. Nothing else matters.
  if (motion.downed) {
    out[index(FigureBone::Hips)].rotation = Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, -1.4);
    out[index(FigureBone::Hips)].position.y *= 0.25;
    return;
  }

  // Sitting on a curb, the way kids wait for a game: low, knees up, feet on
  // the street, forearms on the knees, a little hunched forward. The bones
  // here are joints with the segment drawn to the parent, so the thighs are
  // posed by MOVING the knees rather than rotating them, and the shins swing
  // from the knee back down to the ground. Lengths come from the rig itself,
  // so a taller figure sits in proportion.
  if (motion.seated) {
    const f64 thigh = -rig.bones[index(FigureBone::LeftLeg)].restPose.position.y;
    const f64 shin = -rig.bones[index(FigureBone::LeftFoot)].restPose.position.y;
    const f64 curb = thigh * 0.42;  // hips this far above the street
    const f64 kneeRise = thigh * 0.42;
    const f64 kneeReach = std::sqrt(std::max(0.0, thigh * thigh - kneeRise * kneeRise));
    out[index(FigureBone::Hips)].position.y = curb;
    out[index(FigureBone::LeftLeg)].position.y = kneeRise;
    out[index(FigureBone::LeftLeg)].position.z = kneeReach;
    out[index(FigureBone::RightLeg)].position.y = kneeRise;
    out[index(FigureBone::RightLeg)].position.z = kneeReach;
    // The shin reaches from the knee down to the street: cos(angle) is the
    // knee's height over the shin's length, and the foot lands behind the
    // knee, tucked in.
    const f64 kneeHeight = curb + kneeRise;
    const f64 shinSwing = std::acos(std::clamp(shin > 0.0 ? kneeHeight / shin : 1.0, -1.0, 1.0));
    out[index(FigureBone::LeftLeg)].rotation = swing(shinSwing);
    out[index(FigureBone::RightLeg)].rotation = swing(shinSwing);
    out[index(FigureBone::Chest)].rotation = swing(0.22);     // hunched a little
    out[index(FigureBone::LeftArm)].rotation = swing(-1.25);  // forearms on the knees
    out[index(FigureBone::RightArm)].rotation = swing(-1.25);
    return;
  }

  // In the air: tuck the legs and lift the arms, so a jump reads as a jump.
  if (motion.airborne) {
    // The knees come up too, or the feet trail on the floor and the figure
    // looks like it is standing rather than jumping.
    out[index(FigureBone::LeftFoot)].rotation = swing(1.1);
    out[index(FigureBone::RightFoot)].rotation = swing(0.9);
    out[index(FigureBone::LeftLeg)].rotation = swing(-0.7);
    out[index(FigureBone::RightLeg)].rotation = swing(-0.5);
    out[index(FigureBone::LeftArm)].rotation = swing(-1.2);
    out[index(FigureBone::RightArm)].rotation = swing(-1.2);
    return;
  }

  // Walking: opposite arm to opposite leg, the way people actually move.
  // Both the stride length and the cadence grow with speed, so a sprint
  // does not look like a stroll played fast.
  const f64 pace = motion.speed < 0.0 ? 0.0 : motion.speed;
  if (pace < 0.05) return;  // standing still: the rest pose is correct
  const f64 reach = std::min(0.85, pace * 0.16);
  const f64 cadence = 2.2 + std::min(pace, 8.0) * 0.55;
  const f64 phase = std::sin(motion.time * cadence);

  out[index(FigureBone::LeftLeg)].rotation = swing(phase * reach);
  out[index(FigureBone::RightLeg)].rotation = swing(-phase * reach);
  // Knees only bend forwards, so the trailing leg bends and the leading
  // one stays straight — a leg that hinges backwards looks broken.
  out[index(FigureBone::LeftFoot)].rotation = swing(std::max(0.0, -phase) * reach * 0.9);
  out[index(FigureBone::RightFoot)].rotation = swing(std::max(0.0, phase) * reach * 0.9);
  out[index(FigureBone::LeftArm)].rotation = swing(-phase * reach * 0.8);
  out[index(FigureBone::RightArm)].rotation = swing(phase * reach * 0.8);
  // A slight bob: the body rises on each step.
  out[index(FigureBone::Hips)].position.y += std::abs(phase) * reach * 0.035;
}

void figureLimbs(const Skeleton& rig, const std::vector<Transform3D>& pose, const Vec3& position, f64 yaw,
                 std::vector<FigureLimb>& out) {
  out.clear();
  if (rig.bones.size() < static_cast<usize>(FigureBone::Count)) return;

  std::vector<Mat4> world;
  computeWorldMatrices(rig, pose, world);

  // Turn the figure to face its heading, then stand it where it belongs.
  const f64 sinYaw = std::sin(yaw);
  const f64 cosYaw = std::cos(yaw);
  const auto place = [&](const Vec3& local) {
    return Vec3{position.x + local.x * cosYaw + local.z * sinYaw, position.y + local.y,
                position.z - local.x * sinYaw + local.z * cosYaw};
  };
  const auto jointAt = [&](FigureBone bone) {
    return place(world[static_cast<usize>(bone)] * Vec3{0.0, 0.0, 0.0});
  };

  const auto limb = [&](FigureBone a, FigureBone b, f64 thickness) {
    FigureLimb segment;
    segment.from = jointAt(a);
    segment.to = jointAt(b);
    segment.thickness = thickness;
    out.push_back(segment);
  };

  limb(FigureBone::Hips, FigureBone::Chest, 0.13);  // torso
  limb(FigureBone::Chest, FigureBone::Head, 0.09);  // neck
  limb(FigureBone::Chest, FigureBone::LeftArm, 0.06);
  limb(FigureBone::LeftArm, FigureBone::LeftHand, 0.055);
  limb(FigureBone::Chest, FigureBone::RightArm, 0.06);
  limb(FigureBone::RightArm, FigureBone::RightHand, 0.055);
  limb(FigureBone::Hips, FigureBone::LeftLeg, 0.075);
  limb(FigureBone::LeftLeg, FigureBone::LeftFoot, 0.07);
  limb(FigureBone::Hips, FigureBone::RightLeg, 0.075);
  limb(FigureBone::RightLeg, FigureBone::RightFoot, 0.07);

  // The head itself, as a short stub above the neck joint.
  FigureLimb head;
  head.from = jointAt(FigureBone::Head);
  head.to = head.from + Vec3{0.0, 0.13, 0.0};
  head.thickness = 0.11;
  out.push_back(head);
}

// --- Hand-authored rigs (stage 35) ---

void customFigureLimbs(const std::vector<CustomBone>& bones, const FigureMotion& motion, const Vec3& position,
                       f64 yaw, std::vector<FigureLimb>& out) {
  out.clear();
  if (bones.empty()) return;

  // How far this frame is through the walk cycle. Identical maths to the
  // built-in figure, so a hand-made rig moves in the same rhythm.
  f64 phase = 0.0;
  f64 reach = 0.0;
  if (!motion.downed && !motion.airborne && motion.speed >= 0.05) {
    reach = std::min(0.85, motion.speed * 0.16);
    phase = std::sin(motion.time * (2.2 + std::min(motion.speed, 8.0) * 0.55));
  }

  // Each bone's own rotation about its start point.
  const usize count = bones.size();
  std::vector<Mat4> local(count);
  for (usize i = 0; i < count; ++i) {
    f64 angle = phase * reach * bones[i].swing;
    if (motion.airborne) angle = -0.7 * std::abs(bones[i].swing);  // tuck
    if (motion.downed) angle = 0.0;
    local[i] = Mat4::translation(bones[i].from) * Mat4::rotationX(angle) *
               Mat4::translation(Vec3{-bones[i].from.x, -bones[i].from.y, -bones[i].from.z});
  }

  // Resolve each bone's parent chain. Bones may be listed in any order —
  // the user is dragging them around, not maintaining a sorted array — so
  // walk up by name each time and stop if the chain loops.
  std::vector<Mat4> world(count);
  for (usize i = 0; i < count; ++i) {
    Mat4 accumulated = local[i];
    std::string parent = bones[i].parent;
    for (usize guard = 0; guard < count && !parent.empty(); ++guard) {
      bool found = false;
      for (usize j = 0; j < count; ++j) {
        if (bones[j].name != parent) continue;
        accumulated = local[j] * accumulated;
        parent = bones[j].parent;
        found = true;
        break;
      }
      if (!found) break;  // dangling parent: draw it where it was authored
    }
    world[i] = accumulated;
  }

  // Turn to face the heading, then stand the character where it belongs.
  const f64 sinYaw = std::sin(yaw);
  const f64 cosYaw = std::cos(yaw);
  const auto place = [&](const Vec3& p) {
    return Vec3{position.x + p.x * cosYaw + p.z * sinYaw, position.y + p.y,
                position.z - p.x * sinYaw + p.z * cosYaw};
  };

  // A downed character folds forward onto the ground.
  const Mat4 fall = motion.downed ? Mat4::rotationX(-1.4) : Mat4{};

  out.reserve(count);
  for (usize i = 0; i < count; ++i) {
    FigureLimb limb;
    limb.from = place(fall * (world[i] * bones[i].from));
    limb.to = place(fall * (world[i] * bones[i].to));
    limb.thickness = bones[i].thickness;
    out.push_back(limb);
  }
}

}  // namespace kimia
