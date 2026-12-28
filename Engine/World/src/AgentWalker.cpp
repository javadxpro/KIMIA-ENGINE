#include <kimia/AgentWalker.h>

#include <kimia/World.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kimia {

const char* agentCameraModeName(AgentCameraMode mode) {
  return mode == AgentCameraMode::FirstPerson ? "first" : "follow";
}

bool agentCameraModeFromName(const char* text, AgentCameraMode& mode) {
  if (text == nullptr) return false;
  if (std::strcmp(text, "first") == 0 || std::strcmp(text, "first-person") == 0 ||
      std::strcmp(text, "fp") == 0) {
    mode = AgentCameraMode::FirstPerson;
    return true;
  }
  if (std::strcmp(text, "follow") == 0 || std::strcmp(text, "chase") == 0 ||
      std::strcmp(text, "third") == 0) {
    mode = AgentCameraMode::Follow;
    return true;
  }
  return false;
}

Vec3 AgentWalker::headingVector(f64 yawRad) {
  return Vec3{-std::sin(yawRad), 0.0, -std::cos(yawRad)};
}

Vec3 AgentWalker::rightVector(f64 yawRad) {
  // heading x up: at yaw 0 (facing -Z) the right hand is +X, at yaw
  // +90 degrees (facing -X) it is -Z. A walker strafing right always
  // moves to its own right.
  return Vec3{std::cos(yawRad), 0.0, -std::sin(yawRad)};
}

f64 AgentWalker::wrapAngle(f64 radians) {
  f64 wrapped = std::fmod(radians + kPi, 2.0 * kPi);
  if (wrapped < 0.0) wrapped += 2.0 * kPi;
  return wrapped - kPi;
}

bool AgentWalker::start(WorldEditor& editor, AgentCameraMode mode, f64 yawRad, f64 pitchRad) {
  if (!editor.playing()) return false;
  mode_ = mode;
  yaw_ = wrapAngle(yawRad);
  pitch_ = std::clamp(pitchRad, -kMaxPitch, kMaxPitch);
  targetForward_ = 0.0;
  targetStrafe_ = 0.0;
  smoothForward_ = 0.0;
  smoothStrafe_ = 0.0;
  sprint_ = false;
  jumpPending_ = false;
  basePace_ = editor.playerPace();
  paceBoosted_ = false;
  active_ = true;
  editor.setAimYaw(yaw_);
  return true;
}

void AgentWalker::stop(WorldEditor& editor) {
  if (paceBoosted_ && basePace_ > 0.0) editor.setPlayerPace(basePace_);
  paceBoosted_ = false;
  targetForward_ = 0.0;
  targetStrafe_ = 0.0;
  smoothForward_ = 0.0;
  smoothStrafe_ = 0.0;
  sprint_ = false;
  jumpPending_ = false;
  active_ = false;
  editor.setMoveInput(0.0, 0.0);
}

void AgentWalker::setMove(f64 forward, f64 strafe, bool sprint) {
  // A unit stick: clamp the pair, not each axis, so a diagonal is a
  // direction at full speed instead of sqrt(2) times it.
  const f64 length = std::sqrt(forward * forward + strafe * strafe);
  if (length > 1.0 && length > 0.0) {
    forward /= length;
    strafe /= length;
  }
  targetForward_ = forward;
  targetStrafe_ = strafe;
  sprint_ = sprint;
}

void AgentWalker::look(f64 yawRad, f64 pitchRad) {
  yaw_ = wrapAngle(yawRad);
  pitch_ = std::clamp(pitchRad, -kMaxPitch, kMaxPitch);
}

void AgentWalker::turn(f64 deltaYawRad, f64 deltaPitchRad) {
  look(yaw_ + deltaYawRad, pitch_ + deltaPitchRad);
}

bool AgentWalker::applyTo(WorldEditor& editor, f64 dt) {
  if (!active_) return false;
  const f64 seconds = std::clamp(dt, 0.0, 0.1);

  // The stick reaches its target at kMoveAcceleration per second (the
  // vector moves straight toward the target, so a reversal ramps
  // through zero like real feet do).
  const f64 dx = targetForward_ - smoothForward_;
  const f64 dz = targetStrafe_ - smoothStrafe_;
  const f64 distance = std::sqrt(dx * dx + dz * dz);
  const f64 step = kMoveAcceleration * seconds;
  if (distance <= step || distance <= 1e-12) {
    smoothForward_ = targetForward_;
    smoothStrafe_ = targetStrafe_;
  } else {
    smoothForward_ += dx / distance * step;
    smoothStrafe_ += dz / distance * step;
  }

  // Sprint: raise the pace while held, put the menu's pace back when it
  // comes up. Captured at start, so a later menu change is not fought.
  if (sprint_ && !paceBoosted_ && basePace_ > 0.0) {
    editor.setPlayerPace(basePace_ * kSprintFactor);
    paceBoosted_ = true;
  } else if (!sprint_ && paceBoosted_) {
    editor.setPlayerPace(basePace_);
    paceBoosted_ = false;
  }

  // Heading-relative, like a person: forward is where the eyes point,
  // right is the walker's own right hand.
  const Vec3 heading = headingVector(yaw_);
  const Vec3 right = rightVector(yaw_);
  Vec3 world{right.x * smoothStrafe_ + heading.x * smoothForward_, 0.0,
             right.z * smoothStrafe_ + heading.z * smoothForward_};
  const f64 worldLength = std::sqrt(world.x * world.x + world.z * world.z);
  if (worldLength > 1.0) {
    world.x /= worldLength;
    world.z /= worldLength;
  }
  editor.setMoveInput(world.x, world.z);
  editor.setAimYaw(yaw_);
  if (jumpPending_) {
    editor.jumpPressed();
    jumpPending_ = false;
  }
  return true;
}

Vec3 AgentWalker::viewDirection() const {
  const f64 horizontal = std::cos(pitch_);
  return Vec3{-std::sin(yaw_) * horizontal, std::sin(pitch_), -std::cos(yaw_) * horizontal};
}

Vec3 AgentWalker::eyeFor(const WorldEditor& editor) const {
  const Vec3 pos = editor.playerPosition();
  if (mode_ == AgentCameraMode::FirstPerson) {
    return Vec3{pos.x, pos.y + kEyeHeight, pos.z};
  }
  return rigFor(editor).eye();
}

OrbitCamera AgentWalker::rigFor(const WorldEditor& editor) const {
  const Vec3 pos = editor.playerPosition();
  OrbitCamera rig;
  if (mode_ == AgentCameraMode::FirstPerson) {
    // The orbit rig places its eye opposite its view direction from the
    // centre, so a centre one metre down the gaze with the rig yawed to
    // the look yaw and pitched by the negated elevation puts the eye
    // exactly at the head. (Orbit pitch is elevation of the EYE above
    // the centre; look pitch is elevation of the GAZE — hence the sign.)
    const Vec3 eye{pos.x, pos.y + kEyeHeight, pos.z};
    rig.center = eye + viewDirection() * 1.0;
    rig.yaw = yaw_;
    rig.pitch = -pitch_;
    rig.distance = 1.0;
    return rig;
  }
  rig.center = Vec3{pos.x, pos.y + 0.6, pos.z};
  rig.yaw = yaw_;
  // Looking up lowers the follow camera toward eye level; looking down
  // raises it toward the overview. Kept inside the rig's own clamps.
  rig.pitch = std::clamp(0.45 - pitch_, OrbitCamera::kMinPitch, OrbitCamera::kMaxPitch);
  rig.distance = followDistance_;
  return rig;
}

void AgentWalker::zoomFollow(f64 factor) {
  if (factor <= 0.0 || !std::isfinite(factor)) return;
  followDistance_ = std::clamp(followDistance_ * factor, OrbitCamera::kMinDistance,
                               OrbitCamera::kMaxDistance);
}

}  // namespace kimia
