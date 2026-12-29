#include <kimia/MotionMatching.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace kimia {

namespace {

constexpr f64 kEpsilon = 1e-12;
constexpr f64 kTraj03 = 0.3;
constexpr f64 kTraj06 = 0.6;

i32 rootBoneOf(const Skeleton& skeleton) {
  for (usize i = 0; i < skeleton.bones.size(); ++i) {
    if (skeleton.bones[i].parent == kNoParentBone) return static_cast<i32>(i);
  }
  return skeleton.bones.empty() ? -1 : 0;
}

i32 findNamed(const Skeleton& skeleton, const char* wanted) {
  const i32 found = skeleton.findBone(wanted);
  if (found >= 0) return found;
  // Case-insensitive fallback for exporter variants (leftfoot, L_Foot...).
  const std::string needle = wanted;
  for (usize i = 0; i < skeleton.bones.size(); ++i) {
    std::string name = skeleton.bones[i].name;
    for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    std::string want = needle;
    for (char& ch : want) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (name.find(want) != std::string::npos) return static_cast<i32>(i);
  }
  return -1;
}

struct FrameInfo {
  Vec3 rootPos{};
  f64 yaw = 0.0;  // facing yaw: forward = (sin yaw, 0, cos yaw)
  bool ok = false;
};

FrameInfo frameInfo(const Skeleton& skeleton, const std::vector<Transform3D>& pose,
                    const std::vector<Mat4>& matrices) {
  FrameInfo info;
  const i32 root = rootBoneOf(skeleton);
  if (root < 0 || static_cast<usize>(root) >= matrices.size() ||
      static_cast<usize>(root) >= pose.size())
    return info;
  const Mat4& m = matrices[static_cast<usize>(root)];
  info.rootPos = m * Vec3{};
  // Forward from the world matrix's +Z column, projected to XZ.
  Vec3 fwd{m.at(0, 2), 0.0, m.at(2, 2)};
  const f64 len = fwd.length();
  if (len > 1e-9) {
    fwd = fwd * (1.0 / len);
    info.yaw = std::atan2(fwd.x, fwd.z);
    info.ok = true;
  }
  return info;
}

// Rotate a world-frame vector into the facing frame of `yaw`:
// forward +Z, right +X (right-handed, matching atan2(x,z) yaw).
Vec3 toFacing(const Vec3& world, f64 yaw) {
  const f64 c = std::cos(yaw), s = std::sin(yaw);
  return Vec3{world.x * c - world.z * s, world.y, world.x * s + world.z * c};
}

Vec3 boneRelFacing(const std::vector<Mat4>& matrices, i32 bone, const Vec3& rootPos, f64 yaw) {
  if (bone < 0 || static_cast<usize>(bone) >= matrices.size()) return Vec3{};
  const Vec3 world = matrices[static_cast<usize>(bone)] * Vec3{};
  return toFacing(world - rootPos, yaw);
}

f64 entryCost(const MotionEntry& entry, const MotionMatchQuery& query, const Vec3& desiredVel) {
  const PoseFeatures& f = entry.features;
  const PoseFeatures& q = query.current;
  const MotionMatchWeights& w = query.weights;
  f64 cost = 0.0;
  const f64 dvx = f.rootVelocity.x - desiredVel.x;
  const f64 dvz = f.rootVelocity.z - desiredVel.z;
  cost += w.velocity * (dvx * dvx + dvz * dvz);
  cost += w.yawRate * f.rootYawRate * f.rootYawRate;
  const f64 dh = f.rootHeight - q.rootHeight;
  cost += w.height * dh * dh;
  if (f.hasFeet && q.hasFeet) {
    const Vec3 d1 = f.leftFoot - q.leftFoot;
    const Vec3 d2 = f.rightFoot - q.rightFoot;
    cost += w.feet * (d1.x * d1.x + d1.y * d1.y + d1.z * d1.z + d2.x * d2.x + d2.y * d2.y +
                      d2.z * d2.z);
  }
  if (f.hasHands && q.hasHands) {
    const Vec3 d1 = f.leftHand - q.leftHand;
    const Vec3 d2 = f.rightHand - q.rightHand;
    cost += w.hands * (d1.x * d1.x + d1.y * d1.y + d1.z * d1.z + d2.x * d2.x + d2.y * d2.y +
                       d2.z * d2.z);
  }
  const Vec3 want03 = desiredVel * kTraj03;
  const Vec3 want06 = desiredVel * kTraj06;
  const Vec3 t1 = entry.traj03 - want03;
  const Vec3 t2 = entry.traj06 - want06;
  cost += w.trajectory * (t1.x * t1.x + t1.z * t1.z + t2.x * t2.x + t2.z * t2.z) * 0.5;
  return cost;
}

}  // namespace

PoseFeatures MotionDatabase::extractFeatures(const Skeleton& skeleton,
                                             const std::vector<Transform3D>& pose,
                                             const std::vector<Transform3D>& previousPose,
                                             f64 dtSeconds) {
  PoseFeatures features;
  if (skeleton.isEmpty() || pose.size() != skeleton.bones.size() || !(dtSeconds > 0.0))
    return features;
  std::vector<Mat4> matrices;
  computeWorldMatrices(skeleton, pose, matrices);
  const FrameInfo now = frameInfo(skeleton, pose, matrices);
  if (!now.ok) return features;
  features.rootHeight = now.rootPos.y;

  f64 yaw = now.yaw;
  Vec3 worldVel{};
  if (previousPose.size() == skeleton.bones.size()) {
    std::vector<Mat4> prevMatrices;
    computeWorldMatrices(skeleton, previousPose, prevMatrices);
    const FrameInfo prev = frameInfo(skeleton, previousPose, prevMatrices);
    if (prev.ok) {
      worldVel = (now.rootPos - prev.rootPos) * (1.0 / dtSeconds);
      // Signed yaw change (wrapped to [-pi, pi]).
      f64 dyaw = now.yaw - prev.yaw;
      while (dyaw > 3.141592653589793) dyaw -= 6.283185307179586;
      while (dyaw < -3.141592653589793) dyaw += 6.283185307179586;
      features.rootYawRate = dyaw / dtSeconds;
      // At real speed the velocity direction is the truer facing.
      const f64 speedXZ = std::sqrt(worldVel.x * worldVel.x + worldVel.z * worldVel.z);
      if (speedXZ > 0.25) yaw = std::atan2(worldVel.x, worldVel.z);
    }
  }
  features.rootVelocity = toFacing(worldVel, yaw);
  features.rootVelocity.y = 0.0;

  const i32 leftFoot = findNamed(skeleton, "LeftFoot");
  const i32 rightFoot = findNamed(skeleton, "RightFoot");
  if (leftFoot >= 0 && rightFoot >= 0) {
    features.hasFeet = true;
    features.leftFoot = boneRelFacing(matrices, leftFoot, now.rootPos, yaw);
    features.rightFoot = boneRelFacing(matrices, rightFoot, now.rootPos, yaw);
  }
  const i32 leftHand = findNamed(skeleton, "LeftHand");
  const i32 rightHand = findNamed(skeleton, "RightHand");
  if (leftHand >= 0 && rightHand >= 0) {
    features.hasHands = true;
    features.leftHand = boneRelFacing(matrices, leftHand, now.rootPos, yaw);
    features.rightHand = boneRelFacing(matrices, rightHand, now.rootPos, yaw);
  }
  return features;
}

usize MotionDatabase::build(const Skeleton& skeleton,
                            const std::vector<const AnimationClip*>& clips, f64 stepSeconds) {
  entries_.clear();
  if (skeleton.isEmpty() || !(stepSeconds > 0.0)) return 0;
  std::vector<Transform3D> pose, prevPose, futurePose;
  for (const AnimationClip* clip : clips) {
    if (clip == nullptr || clip->isEmpty() || !(clip->duration > kEpsilon)) continue;
    const f64 duration = clip->duration;
    const auto sampleRoot = [&](f64 time, Vec3& rootPos, f64& yawOut) {
      samplePose(skeleton, *clip, time, futurePose);
      std::vector<Mat4> matrices;
      computeWorldMatrices(skeleton, futurePose, matrices);
      const FrameInfo info = frameInfo(skeleton, futurePose, matrices);
      if (!info.ok) return false;
      rootPos = info.rootPos;
      yawOut = info.yaw;
      return true;
    };
    for (f64 t = 0.0; t < duration - 1e-9; t += stepSeconds) {
      samplePose(skeleton, *clip, t, pose);
      const f64 prevT = clip->loop ? t - stepSeconds : std::max(0.0, t - stepSeconds);
      samplePose(skeleton, *clip, prevT, prevPose);
      MotionEntry entry;
      entry.clip = clip->name;
      entry.time = t;
      entry.features = extractFeatures(skeleton, pose, prevPose, stepSeconds);
      Vec3 rootNow{};
      f64 yawNow = 0.0;
      if (!sampleRoot(t, rootNow, yawNow)) continue;
      Vec3 root03{}, root06{};
      f64 yawTmp = 0.0;
      const f64 t03 = clip->loop ? t + kTraj03 : std::min(duration, t + kTraj03);
      const f64 t06 = clip->loop ? t + kTraj06 : std::min(duration, t + kTraj06);
      if (sampleRoot(t03, root03, yawTmp)) entry.traj03 = toFacing(root03 - rootNow, yawNow);
      if (sampleRoot(t06, root06, yawTmp)) entry.traj06 = toFacing(root06 - rootNow, yawNow);
      entries_.push_back(std::move(entry));
    }
  }
  return entries_.size();
}

MotionMatchResult MotionDatabase::search(const MotionMatchQuery& query) const {
  MotionMatchResult best;
  if (entries_.empty()) return best;
  const Vec3 desiredVel{query.desiredVelocity.x, 0.0, query.desiredVelocity.z};
  const auto started = std::chrono::steady_clock::now();
  f64 bestCost = 1e300;
  for (usize i = 0; i < entries_.size(); ++i) {
    if (query.maxEvaluations > 0 && best.evaluated >= query.maxEvaluations) break;
    if (query.budgetMs > 0.0 && (i & 511U) == 0U && i > 0) {
      const f64 elapsed =
          std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - started)
              .count();
      if (elapsed > query.budgetMs) break;
    }
    const f64 cost = entryCost(entries_[i], query, desiredVel);
    ++best.evaluated;
    if (cost < bestCost) {
      bestCost = cost;
      best.found = true;
      best.entry = i;
      best.clip = entries_[i].clip;
      best.time = entries_[i].time;
      best.cost = cost;
    }
  }
  return best;
}

std::vector<MotionMatchResult> MotionDatabase::searchK(const MotionMatchQuery& query,
                                                       usize k) const {
  std::vector<MotionMatchResult> results;
  if (entries_.empty() || k == 0) return results;
  const Vec3 desiredVel{query.desiredVelocity.x, 0.0, query.desiredVelocity.z};
  const auto started = std::chrono::steady_clock::now();
  usize evaluated = 0;
  for (usize i = 0; i < entries_.size(); ++i) {
    if (query.maxEvaluations > 0 && evaluated >= query.maxEvaluations) break;
    if (query.budgetMs > 0.0 && (i & 511U) == 0U && i > 0) {
      const f64 elapsed =
          std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - started)
              .count();
      if (elapsed > query.budgetMs) break;
    }
    const f64 cost = entryCost(entries_[i], query, desiredVel);
    ++evaluated;
    if (results.size() < k || cost < results.back().cost) {
      MotionMatchResult result;
      result.found = true;
      result.entry = i;
      result.clip = entries_[i].clip;
      result.time = entries_[i].time;
      result.cost = cost;
      result.evaluated = 0;
      results.push_back(std::move(result));
      std::sort(results.begin(), results.end(),
                [](const MotionMatchResult& a, const MotionMatchResult& b) {
                  return a.cost < b.cost;
                });
      if (results.size() > k) results.resize(k);
    }
  }
  for (MotionMatchResult& result : results) result.evaluated = evaluated;
  return results;
}

}  // namespace kimia
