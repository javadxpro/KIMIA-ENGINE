#pragma once

#include <kimia/Skeleton.h>
#include <string>
#include <vector>

namespace kimia {

// Phase 46 motion-matching infrastructure (gradual): a sampled animation
// database with per-entry pose features and short-horizon root
// trajectories, plus a budgeted nearest-neighbour search. This is the
// data/search layer only — World decides when (and whether) a suggestion
// is applied, so the existing gait system stays the authority and the
// search cost is bounded for weak hardware (evaluation budget + optional
// wall-clock budget; see MotionMatchQuery).
//
// Feature conventions: velocities and end-effector offsets live in the
// character's facing frame (+Z forward, metres / metres-per-second),
// positions relative to the root bone's world position. Feature fields
// for absent bones (no foot/hand named bones) stay zero and are masked
// by hasFeet/hasHands.

// One sampled database frame.
struct PoseFeatures {
  Vec3 rootVelocity{};   // facing-frame XZ velocity (y ~ 0)
  f64 rootYawRate = 0.0; // signed rad/s about +Y
  f64 rootHeight = 0.0;  // root world Y (skeleton space)
  Vec3 leftFoot{};       // relative to root, facing frame (0 if absent)
  Vec3 rightFoot{};
  Vec3 leftHand{};
  Vec3 rightHand{};
  bool hasFeet = false;
  bool hasHands = false;
};

struct MotionEntry {
  std::string clip;
  f64 time = 0.0;
  PoseFeatures features;
  Vec3 traj03{};  // facing-frame root offset at +0.3 s (loop-wrapped)
  Vec3 traj06{};  // facing-frame root offset at +0.6 s
};

struct MotionMatchWeights {
  f64 velocity = 1.0;    // |entry rootVel - query desiredVel|^2 (XZ)
  f64 yawRate = 0.5;     // entry yaw rate^2 (penalises mid-turn poses)
  f64 height = 0.5;      // (entry rootHeight - query rootHeight)^2
  f64 feet = 1.0;        // squared end-effector offsets vs query pose
  f64 hands = 0.5;
  f64 trajectory = 1.0;  // entry future root path vs desired velocity path
};

struct MotionMatchQuery {
  PoseFeatures current;
  Vec3 desiredVelocity{};  // facing-frame XZ, m/s (y ignored)
  MotionMatchWeights weights;
  usize maxEvaluations = 0;  // 0 = unlimited
  f64 budgetMs = 0.0;        // 0 = unlimited; checked every 512 entries
};

struct MotionMatchResult {
  bool found = false;
  usize entry = 0;
  std::string clip;
  f64 time = 0.0;
  f64 cost = 0.0;
  usize evaluated = 0;
};

class MotionDatabase final {
 public:
  // Sample each clip at `stepSeconds` (loop-wrapped for looping clips,
  // clamped tail otherwise) and extract features + trajectories.
  // `skeleton` must be the clips' source skeleton. Returns entries added.
  usize build(const Skeleton& skeleton, const std::vector<const AnimationClip*>& clips,
              f64 stepSeconds = 1.0 / 30.0);
  void clear() { entries_.clear(); }
  bool empty() const { return entries_.empty(); }
  usize size() const { return entries_.size(); }
  const MotionEntry& entry(usize index) const { return entries_.at(index); }

  MotionMatchResult search(const MotionMatchQuery& query) const;
  std::vector<MotionMatchResult> searchK(const MotionMatchQuery& query, usize k) const;

  // Features of one pose pair (current vs previous, dt apart). Facing
  // comes from the root world matrix, falling back to the velocity
  // direction when the character is moving fast enough to read it.
  static PoseFeatures extractFeatures(const Skeleton& skeleton,
                                      const std::vector<Transform3D>& pose,
                                      const std::vector<Transform3D>& previousPose, f64 dtSeconds);

 private:
  std::vector<MotionEntry> entries_;
};

}  // namespace kimia
