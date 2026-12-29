#include <kimia/Animator.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace kimia {

namespace {

constexpr f64 kEpsilon = 1e-12;

// Phase 46 inertialization helpers: quaternion <-> axis-angle vector.
Vec3 quatToRotVec(const Quat& qIn) {
  Quat q = qIn.normalized();
  if (q.w < 0.0) q = Quat{-q.x, -q.y, -q.z, -q.w};  // shortest arc
  const f64 w = q.w < -1.0 ? -1.0 : (q.w > 1.0 ? 1.0 : q.w);
  const f64 angle = 2.0 * std::acos(w);
  const f64 s = std::sqrt(std::max(0.0, 1.0 - w * w));
  if (s < 1e-6) return Vec3{2.0 * q.x, 2.0 * q.y, 2.0 * q.z};
  const f64 scale = angle / s;
  return Vec3{q.x * scale, q.y * scale, q.z * scale};
}

Quat rotVecToQuat(const Vec3& v) {
  const f64 angle = v.length();
  if (angle < 1e-12) return Quat{};
  return Quat::fromAxisAngle(v * (1.0 / angle), angle);
}

// Critically damped spring response: o(0)=d0, o'(0)=v0, settles as e^-wt.
Vec3 springVec(const Vec3& d0, const Vec3& v0, f64 t, f64 omega) {
  return (d0 + (v0 + d0 * omega) * t) * std::exp(-omega * t);
}

f64 inertialGroupWeight(const Bone& bone) {
  if (bone.parent == kNoParentBone) return 1.0;
  std::string name = bone.name;
  for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  const auto has = [&](const char* needle) { return name.find(needle) != std::string::npos; };
  if (has("leg") || has("foot") || has("hip") || has("thigh") || has("shin") || has("knee"))
    return 1.0;
  if (has("arm") || has("hand") || has("shoulder") || has("elbow")) return 0.7;
  if (has("head") || has("neck")) return 0.4;
  return 0.85;
}

std::string lower(std::string value) {
  for (char& character : value) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

}  // namespace

bool Animator::bindAction(const std::string& action, const AnimatorClip& clip, bool loop, f64 speed,
                          f64 blendSeconds, RootMotionMode rootMode) {
  if (action.empty() || !clip.valid() || target_ == nullptr || !retargetable(*clip.skeleton, *target_))
    return false;
  AnimatorBinding binding;
  binding.action = action;
  binding.clip = clip;
  binding.loop = loop;
  binding.speed = speed > 0.01 ? speed : 0.01;
  binding.blendSeconds = blendSeconds > 0.0 ? blendSeconds : 0.0;
  binding.rootMode = rootMode;
  bindings_[action] = std::move(binding);
  return true;
}

bool Animator::unbindAction(const std::string& action) {
  const auto found = bindings_.find(action);
  if (found == bindings_.end()) return false;
  bindings_.erase(found);
  if (currentAction_ == action) stop();
  return true;
}

bool Animator::sameClip(const AnimatorClip& a, const AnimatorClip& b) {
  return a.skeleton == b.skeleton && a.clip == b.clip && a.sourceAsset == b.sourceAsset;
}

bool Animator::playAction(const std::string& action) {
  const auto found = bindings_.find(action);
  if (found == bindings_.end()) return false;
  const AnimatorBinding& binding = found->second;
  if (!binding.clip.valid() || target_ == nullptr || !retargetable(*binding.clip.skeleton, *target_))
    return false;

  if (current_.valid() && sameClip(current_.clip, binding.clip) && currentAction_ == action) {
    current_.time = 0.0;
    current_.loop = binding.loop;
    current_.speed = binding.speed;
    current_.blendSeconds = binding.blendSeconds;
    current_.rootMode = binding.rootMode;
    previous_ = State{};
    blendTime_ = 0.0;
    inertial_.clear();
    inertialAge_ = 1e9;
    return true;
  }

  if (current_.valid()) {
    previous_ = current_;
    blendTime_ = 0.0;
  } else {
    previous_ = State{};
    blendTime_ = 0.0;
  }
  current_.clip = binding.clip;
  current_.action = action;
  current_.loop = binding.loop;
  current_.speed = binding.speed;
  current_.time = 0.0;
  current_.blendSeconds = binding.blendSeconds;
  current_.rootMode = binding.rootMode;
  currentAction_ = action;
  if (inertialOn_ && previous_.valid()) {
    captureInertial(previous_, current_);
  } else {
    inertial_.clear();
    inertialAge_ = 1e9;
  }
  return true;
}

bool Animator::playClip(const AnimatorClip& clip, bool loop, f64 speed, f64 blendSeconds,
                        RootMotionMode rootMode) {
  if (!bindAction("__direct__", clip, loop, speed, blendSeconds, rootMode)) return false;
  return playAction("__direct__");
}

void Animator::captureInertial(const State& previous, const State& current) {
  inertial_.clear();
  inertialAge_ = 0.0;
  if (target_ == nullptr) return;
  constexpr f64 kEps = 1.0 / 60.0;  // real seconds for velocity differences
  State prevNow = previous;
  State prevThen = previous;
  prevThen.time = std::max(0.0, previous.time - kEps * previous.speed);
  State currNow = current;
  currNow.time = 0.0;
  State currThen = current;
  currThen.time = std::max(0.0, kEps * current.speed);
  std::vector<Transform3D> posePrev, posePrevOld, poseCurr, poseCurrNext;
  if (!sampleState(prevNow, posePrev) || !sampleState(prevThen, posePrevOld) ||
      !sampleState(currNow, poseCurr) || !sampleState(currThen, poseCurrNext)) {
    inertialAge_ = 1e9;
    return;
  }
  const usize count = std::min({posePrev.size(), posePrevOld.size(), poseCurr.size(),
                                poseCurrNext.size(), target_->bones.size()});
  inertial_.assign(count, InertialBone{});
  // Phase 47 budget: process bones in descending group-weight order and
  // stop at the cap; unselected bones keep the zero offset (hard cut for
  // them, which is exactly the Low/Medium trade). The order scratch is a
  // reused member — captures happen per transition, never per frame.
  inertialOrder_.resize(count);
  for (usize i = 0; i < count; ++i) inertialOrder_[i] = i;
  const usize budget = inertialMaxBones_ > 0U ? std::min(count, inertialMaxBones_) : count;
  if (budget < count) {
    std::nth_element(inertialOrder_.begin(),
                     inertialOrder_.begin() + static_cast<std::ptrdiff_t>(budget),
                     inertialOrder_.end(), [&](usize a, usize b) {
                       return inertialGroupWeight(target_->bones[a]) >
                              inertialGroupWeight(target_->bones[b]);
                     });
  }
  for (usize slot = 0; slot < budget; ++slot) {
    const usize i = inertialOrder_[slot];
    const f64 w = inertialGroupWeight(target_->bones[i]);
    InertialBone& bone = inertial_[i];
    bone.dPos = (posePrev[i].position - poseCurr[i].position) * w;
    bone.vPos = ((posePrev[i].position - posePrevOld[i].position) -
                 (poseCurrNext[i].position - poseCurr[i].position)) *
                (w / kEps);
    bone.dRot = quatToRotVec(posePrev[i].rotation * poseCurr[i].rotation.conjugated()) * w;
    const Vec3 velPrev =
        quatToRotVec(posePrev[i].rotation * posePrevOld[i].rotation.conjugated()) * (1.0 / kEps);
    const Vec3 velCurr =
        quatToRotVec(poseCurrNext[i].rotation * poseCurr[i].rotation.conjugated()) * (1.0 / kEps);
    bone.vRot = (velPrev - velCurr) * w;
  }
}

void Animator::update(f64 seconds) {
  if (!(seconds > 0.0) || !std::isfinite(seconds)) return;
  if (!inertial_.empty()) inertialAge_ += seconds;

  if (previous_.valid()) {
    previous_.time += seconds * previous_.speed;
    if (previous_.loop && previous_.clip.clip->duration > kEpsilon) {
      previous_.time = clipTime(*previous_.clip.clip, previous_.time);
    }
    blendTime_ += seconds;
    if (blendTime_ >= std::max(kEpsilon, current_.blendSeconds)) {
      previous_ = State{};
      blendTime_ = 0.0;
    }
  }

  if (!current_.valid()) return;
  current_.time += seconds * current_.speed;
  const f64 duration = current_.clip.clip->duration;
  if (current_.loop) {
    if (duration > kEpsilon) current_.time = clipTime(*current_.clip.clip, current_.time);
    return;
  }
  if (duration > kEpsilon && current_.time >= duration) {
    // One-shots retire at their exact end. The last pose was available for
    // the frame that reached the end, then the next state can take over.
    current_ = State{};
    currentAction_.clear();
    previous_ = State{};
    blendTime_ = 0.0;
  }
}

void Animator::seek(f64 time) {
  if (!current_.valid() || !std::isfinite(time)) return;
  const f64 duration = current_.clip.clip->duration;
  current_.time = current_.loop ? clipTime(*current_.clip.clip, time)
                                : std::clamp(time, 0.0, std::max(0.0, duration));
}

void Animator::seekBlend(f64 time, f64 blendSeconds) {
  if (!current_.valid() || !std::isfinite(time)) return;
  if (blendSeconds > 0.0) {
    previous_ = current_;
    current_.blendSeconds = blendSeconds;
    blendTime_ = 0.0;
  } else {
    previous_ = State{};
    blendTime_ = 0.0;
  }
  seek(time);
  if (inertialOn_ && previous_.valid()) {
    captureInertial(previous_, current_);
  } else {
    inertial_.clear();
    inertialAge_ = 1e9;
  }
}

void Animator::setPlaybackSpeed(f64 speed) {
  if (!(speed > 0.0) || !std::isfinite(speed)) return;
  if (!current_.valid()) return;
  current_.speed = speed;
}

void Animator::stop() {
  current_ = State{};
  previous_ = State{};
  currentAction_.clear();
  blendTime_ = 0.0;
  inertial_.clear();
  inertialAge_ = 1e9;
}

const std::string& Animator::currentClip() const {
  static const std::string empty;
  return current_.valid() ? current_.clip.clip->name : empty;
}

const std::string& Animator::currentSourceAsset() const {
  static const std::string empty;
  return current_.valid() ? current_.clip.sourceAsset : empty;
}

f64 Animator::blendAmount() const {
  f64 amount = 1.0;
  if (previous_.valid() && current_.blendSeconds > 0.0) {
    amount = std::min(1.0, std::max(0.0, blendTime_ / current_.blendSeconds));
  }
  if (inertialOn_ && !inertial_.empty() && inertialOmega_ > 0.0) {
    // Ownership tracks the spring: at age 0 the previous pose owns the
    // output fully; settled when the offset has decayed (5/omega).
    const f64 inertialAmt = std::min(1.0, std::max(0.0, inertialAge_ * inertialOmega_ / 5.0));
    amount = std::min(amount, inertialAmt);
  }
  return amount;
}

std::string Animator::normalizedBoneName(const std::string& name) {
  std::string value = lower(name);
  // Mixamo rigs carry a per-download instance suffix ("mixamorig:", but also
  // "mixamorig6:", "mixamorig12:"), so two files of the same character do not
  // share the literal prefix. Strip the whole "mixamorig<N>:" head, then the
  // other common exporter prefixes.
  if (value.rfind("mixamorig", 0U) == 0U) {
    usize at = 9U;
    while (at < value.size() && (std::isdigit(static_cast<unsigned char>(value[at])) || value[at] == '_'))
      ++at;
    if (at < value.size() && (value[at] == ':' || value[at] == '|')) ++at;
    value.erase(0U, at);
    return value;
  }
  const std::string prefixes[] = {"armature|", "armature:", "rig|", "skeleton|"};
  for (const std::string& prefix : prefixes) {
    if (value.rfind(prefix, 0U) == 0U) {
      value.erase(0U, prefix.size());
      break;
    }
  }
  return value;
}

bool Animator::retargetable(const Skeleton& source, const Skeleton& target) {
  if (source.isEmpty() || target.isEmpty()) return false;
  for (const Bone& sourceBone : source.bones) {
    const std::string sourceName = normalizedBoneName(sourceBone.name);
    for (const Bone& targetBone : target.bones) {
      if (sourceName == normalizedBoneName(targetBone.name)) return true;
    }
  }
  return false;
}

bool Animator::sampleState(const State& state, std::vector<Transform3D>& out) const {
  if (!state.valid() || target_ == nullptr) return false;
  prepareState(state);
  std::vector<Transform3D> sourcePose;
  kimia::samplePose(*state.clip.skeleton, *state.clip.clip, state.time, sourcePose);
  out.resize(target_->bones.size());
  for (usize i = 0; i < target_->bones.size(); ++i) out[i] = target_->bones[i].restPose;

  bool matched = false;
  for (usize sourceIndex = 0; sourceIndex < state.clip.skeleton->bones.size(); ++sourceIndex) {
    const i32 targetIndex = state.boneMap[sourceIndex];
    if (targetIndex < 0 || static_cast<usize>(targetIndex) >= out.size() || sourceIndex >= sourcePose.size())
      continue;
    const usize targetAt = static_cast<usize>(targetIndex);
    const Transform3D& fromRest = state.clip.skeleton->bones[sourceIndex].restPose;
    const Transform3D& toRest = target_->bones[targetAt].restPose;
    const Transform3D& sampled = sourcePose[sourceIndex];
    // Transfer motion relative to the source rest, not the source bone lengths
    // and joint orientation. Copying absolute locals deforms a different rig.
    // (The name matching and rest-relative constants are the prepared cache;
    // see prepareState.)
    Transform3D result = toRest;
    result.position =
        toRest.position + (sampled.position - fromRest.position) * state.translationScales[sourceIndex];
    result.rotation = (state.rotationDeltas[sourceIndex] * sampled.rotation).normalized();
    result.scale.x = std::abs(fromRest.scale.x) > kEpsilon
                         ? toRest.scale.x * sampled.scale.x / fromRest.scale.x
                         : toRest.scale.x;
    result.scale.y = std::abs(fromRest.scale.y) > kEpsilon
                         ? toRest.scale.y * sampled.scale.y / fromRest.scale.y
                         : toRest.scale.y;
    result.scale.z = std::abs(fromRest.scale.z) > kEpsilon
                         ? toRest.scale.z * sampled.scale.z / fromRest.scale.z
                         : toRest.scale.z;
    out[targetAt] = result;
    matched = true;
  }
  if (matched && state.rootMode == RootMotionMode::StripHorizontal && state.targetRoot >= 0) {
    // Pin the root's horizontal local position to rest (vertical bob and
    // rotation untouched). Applied per-state, before any cross-fade blend,
    // so blends between two stripped states stay stripped and a
    // strip<->apply transition slides smoothly instead of popping.
    const usize rootAt = static_cast<usize>(state.targetRoot);
    const Vec3& restPos = target_->bones[rootAt].restPose.position;
    out[rootAt].position.x = restPos.x;
    out[rootAt].position.z = restPos.z;
  }
  return matched;
}

void Animator::prepareState(const State& state) const {
  if (state.prepared || target_ == nullptr || !state.clip.valid()) return;
  const Skeleton& source = *state.clip.skeleton;
  state.boneMap.assign(source.bones.size(), -1);
  state.rotationDeltas.assign(source.bones.size(), Quat{});
  state.translationScales.assign(source.bones.size(), 1.0);
  for (usize sourceIndex = 0; sourceIndex < source.bones.size(); ++sourceIndex) {
    // Same matching order as the original per-sample code: exact name first,
    // then the first normalized-name match.
    i32 targetIndex = target_->findBone(source.bones[sourceIndex].name);
    if (targetIndex < 0) {
      const std::string sourceName = normalizedBoneName(source.bones[sourceIndex].name);
      for (usize candidate = 0; candidate < target_->bones.size(); ++candidate) {
        if (sourceName == normalizedBoneName(target_->bones[candidate].name)) {
          targetIndex = static_cast<i32>(candidate);
          break;
        }
      }
    }
    if (targetIndex < 0) continue;
    state.boneMap[sourceIndex] = targetIndex;
    const Transform3D& fromRest = source.bones[sourceIndex].restPose;
    const Transform3D& toRest = target_->bones[static_cast<usize>(targetIndex)].restPose;
    state.rotationDeltas[sourceIndex] =
        toRest.rotation * fromRest.rotation.normalized().conjugated();
    const f64 sourceLength = fromRest.position.length();
    const f64 targetLength = toRest.position.length();
    state.translationScales[sourceIndex] =
        sourceLength > kEpsilon && targetLength > kEpsilon ? targetLength / sourceLength : 1.0;
  }
  state.targetRoot = -1;
  for (usize i = 0; i < target_->bones.size(); ++i) {
    if (target_->bones[i].parent == kNoParentBone) {
      state.targetRoot = static_cast<i32>(i);
      break;
    }
  }
  state.prepared = true;
}

bool Animator::samplePose(std::vector<Transform3D>& out) const {
  if (!current_.valid() || target_ == nullptr) return false;
  std::vector<Transform3D> targetPose;
  if (!sampleState(current_, targetPose)) return false;
  if (inertialOn_ && !inertial_.empty() && inertialOmega_ > 0.0 &&
      inertialAge_ < 5.0 / inertialOmega_) {
    // Inertialization replaces the cross-fade while the spring settles:
    // the incoming pose plus the decaying momentum offset.
    const f64 t = inertialAge_;
    const usize count = std::min(targetPose.size(), inertial_.size());
    for (usize i = 0; i < count; ++i) {
      const InertialBone& bone = inertial_[i];
      targetPose[i].position = targetPose[i].position + springVec(bone.dPos, bone.vPos, t, inertialOmega_);
      const Vec3 rotOffset = springVec(bone.dRot, bone.vRot, t, inertialOmega_);
      targetPose[i].rotation = (rotVecToQuat(rotOffset) * targetPose[i].rotation).normalized();
    }
  } else if (previous_.valid() && blendAmount() < 1.0) {
    std::vector<Transform3D> previousPose;
    if (sampleState(previous_, previousPose)) {
      const usize count = std::min(targetPose.size(), previousPose.size());
      const f64 raw = blendAmount();
      // Smoothstep profile: derivative zero at both junctions, so pose
      // velocity is continuous entering and leaving the blend (measured
      // against the linear profile's junction pops; phase 46).
      const f64 amount = raw * raw * (3.0 - 2.0 * raw);
      for (usize i = 0; i < count; ++i) {
        targetPose[i] = blendTransforms(previousPose[i], targetPose[i], amount);
      }
    }
  }
  out = std::move(targetPose);
  return true;
}

}  // namespace kimia
