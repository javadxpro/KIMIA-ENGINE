#pragma once

#include <kimia/Skeleton.h>

#include <map>
#include <string>
#include <vector>

namespace kimia {

// A clip can come from a different FBX than the character being animated.
// The animator retargets local tracks by bone name, which is what makes a
// button able to use `kick.fbx` on a player imported from `idle.fbx`.
struct AnimatorClip {
  const Skeleton* skeleton = nullptr;
  const AnimationClip* clip = nullptr;
  std::string sourceAsset;

  bool valid() const { return skeleton != nullptr && clip != nullptr && !clip->isEmpty(); }
};

// How a binding's authored root translation is treated at sample time
// (phase 45). Apply = the root bone's local position plays exactly as
// authored (entity/action playback, the original behaviour). StripHorizontal
// = the root's horizontal local position is pinned to its rest position
// every sample (vertical bob/lean preserved): for physics-driven
// locomotion bodies, whose placement already comes from the body, so the
// clip's travel is used as a rate reference (via measureRootMotion) and
// never applied a second time as displacement.
enum class RootMotionMode { Apply, StripHorizontal };

struct AnimatorBinding {
  std::string action;
  AnimatorClip clip;
  bool loop = true;
  f64 speed = 1.0;
  f64 blendSeconds = 0.15;
  RootMotionMode rootMode = RootMotionMode::Apply;
};

// Small data-driven animation state machine. It owns no skeleton or FBX
// memory; WorldEditor keeps the imported assets cached and gives the animator
// stable pointers into those assets. Bindings are actions such as "jump",
// "kick" or "button_a", and each action may point at a clip in any
// compatible FBX file.
class Animator final {
 public:
  explicit Animator(const Skeleton* target = nullptr) : target_(target) {}

  void setTarget(const Skeleton* target) {
    if (target_ == target) return;
    target_ = target;
    current_.prepared = false;   // the retarget cache is keyed to the target
    previous_.prepared = false;
    inertial_.clear();           // offsets are target-space (phase 46)
    inertialAge_ = 1e9;
  }
  const Skeleton* target() const { return target_; }

  bool bindAction(const std::string& action, const AnimatorClip& clip, bool loop = true, f64 speed = 1.0,
                  f64 blendSeconds = 0.15, RootMotionMode rootMode = RootMotionMode::Apply);
  bool unbindAction(const std::string& action);
  bool hasAction(const std::string& action) const { return bindings_.find(action) != bindings_.end(); }

  // Starts an already-bound action. Switching actions keeps the previous
  // state alive for the requested blend interval and blends local transforms
  // with quaternion slerp.
  bool playAction(const std::string& action);
  // Convenience for a one-off clip. It still goes through the same binding
  // and transition path as a named action.
  bool playClip(const AnimatorClip& clip, bool loop = false, f64 speed = 1.0, f64 blendSeconds = 0.15,
                RootMotionMode rootMode = RootMotionMode::Apply);

  void update(f64 seconds);
  void stop();

  // Changes the playback rate of the RUNNING state without restarting the
  // clip: the pose keeps its place in the cycle while the character speeds up
  // or slows down. Locomotion needs this every frame — restarting the cycle on
  // every speed change is exactly the foot-stutter the gait wiring exists to
  // remove. A non-finite or non-positive rate is ignored (the last good rate
  // stays), and a stopped animator has nothing to retune.
  // Phase 46 pose/motion matching support: jump the running clip to a
  // time (loop-wrapped or clamped) without restarting it. seekBlend first
  // snapshots the current state as the outgoing blend state (with
  // inertialization capture when enabled), so the jump cross-fades instead
  // of popping. No-op when nothing is playing.
  void seek(f64 time);
  void seekBlend(f64 time, f64 blendSeconds);
  void setPlaybackSpeed(f64 speed);
  f64 playbackSpeed() const { return current_.speed; }

  // Phase 46 inertialization: at a clip switch, capture the outgoing
  // pose's per-bone offset AND velocity relative to the incoming clip and
  // let a critically-damped spring carry the difference into the new clip,
  // so position and velocity are continuous across the switch (no blend
  // pop, momentum preserved). Replaces the cross-fade while active;
  // `settleSeconds` is the time for the offset to decay to ~4%. Bone
  // groups settle at different rates (legs/root full, arms 0.7, head 0.4).
  // Phase 47: maxBones caps the per-transition capture/apply work for the
  // Low/Medium quality profiles (0 = unlimited). Bones are selected by
  // inertial group weight (root/legs first, then others, arms, head), so a
  // budget cut drops the least visible momentum first.
  void setInertialization(bool enabled, f64 settleSeconds = 0.18, usize maxBones = 0) {
    inertialOn_ = enabled;
    inertialOmega_ = settleSeconds > 0.0 ? 5.0 / settleSeconds : 27.8;
    inertialMaxBones_ = maxBones;
  }
  bool inertializationEnabled() const { return inertialOn_; }

  bool playing() const { return current_.valid(); }
  const std::string& currentAction() const { return currentAction_; }
  const std::string& currentClip() const;
  const std::string& currentSourceAsset() const;
  f64 currentTime() const { return current_.time; }
  f64 blendAmount() const;

  // Samples the current (possibly cross-faded) pose in the TARGET skeleton's
  // bone order. Returns false when there is no playable state or no matching
  // bones between the source clip and target rig.
  bool samplePose(std::vector<Transform3D>& out) const;

  // A source and target rig are retargetable when at least one named bone is
  // shared. Names are compared both literally and after removing common FBX
  // prefixes such as `mixamorig:` and `Armature|`.
  static bool retargetable(const Skeleton& source, const Skeleton& target);

 private:
  struct State {
    AnimatorClip clip;
    std::string action;
    bool loop = true;
    f64 speed = 1.0;
    f64 time = 0.0;
    f64 blendSeconds = 0.15;
    RootMotionMode rootMode = RootMotionMode::Apply;

    bool valid() const { return clip.valid(); }

    // Phase-45 retarget cache: bone-name matching and rest-relative
    // constants are target-dependent but time-invariant, so they are built
    // once per (state, target) instead of re-normalizing every bone name on
    // every sample. `mutable` because sampleState is const; filling the
    // cache changes no observable behaviour. Invalidated by setTarget.
    mutable bool prepared = false;
    mutable std::vector<i32> boneMap;          // source index -> target index (-1: unmatched)
    mutable std::vector<Quat> rotationDeltas;  // toRest.rot * fromRest.rot^-1 per source bone
    mutable std::vector<f64> translationScales;
    mutable i32 targetRoot = -1;  // first parentless target bone (root-motion strip)
  };

  struct InertialBone {
    Vec3 dPos{};  // outgoing - incoming position at the switch
    Vec3 vPos{};  // outgoing - incoming position velocity (per second)
    Vec3 dRot{};  // ditto, as axis-angle vectors
    Vec3 vRot{};
  };

  static bool sameClip(const AnimatorClip& a, const AnimatorClip& b);
  static std::string normalizedBoneName(const std::string& name);
  void prepareState(const State& state) const;
  bool sampleState(const State& state, std::vector<Transform3D>& out) const;

  void captureInertial(const State& previous, const State& current);

  const Skeleton* target_ = nullptr;
  std::map<std::string, AnimatorBinding> bindings_;
  State current_;
  State previous_;
  std::string currentAction_;
  f64 blendTime_ = 0.0;
  std::vector<InertialBone> inertial_;
  f64 inertialAge_ = 1e9;
  bool inertialOn_ = false;
  f64 inertialOmega_ = 27.8;  // 5 / 0.18 s settle
  usize inertialMaxBones_ = 0;  // phase 47 budget (0 = unlimited)
  std::vector<usize> inertialOrder_;  // reused scratch, capacity kept
};

}  // namespace kimia
