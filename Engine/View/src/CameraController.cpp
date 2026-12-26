#include <kimia/CameraController.h>

#include <kimia/MathUtils.h>
#include <kimia/World.h>

#include <algorithm>
#include <cmath>

namespace kimia {

namespace {

// Shortest signed angle from `from` to `to` (radians).
f64 angleDelta(f64 from, f64 to) {
  f64 delta = std::fmod(to - from + kPi, 2.0 * kPi);
  if (delta < 0.0) delta += 2.0 * kPi;
  return delta - kPi;
}

// How long the player must leave the view alone before the play camera
// walks back to its home direction (the goal).
constexpr f64 kCameraHomeDelay = 1.2;

}  // namespace

void CameraController::applyInput(const CameraInput& input) {
  if (input.reset) orbit_.reset();
  if (input.yawDelta != 0.0 || input.pitchDelta != 0.0) {
    orbit_.orbit(input.yawDelta, input.pitchDelta);
    userOrbitIdle_ = 0.0;
  }
  for (i32 i = 0; i < input.zoomStepCount; ++i) {
    const f64 factor = input.zoomSteps[i];
    if (factor > 0.0) orbit_.zoom(factor);
  }
  // An editor screen owns the arrows, so whatever distance it left behind is
  // the distance the user chose. In play the last hand-set value stands.
  if (input.handSet) restingDistance_ = orbit_.distance;
}

void CameraController::update(const WorldEditor& editor, f64 dt) {
  if (editor.menuCinematic()) {
    // The menu's cover shot: the scene slowly orbits behind the options,
    // LOW and CLOSE on the hero the way a street-football cover frames them.
    // A hand on the view wins — the drift resumes once it is let go.
    userOrbitIdle_ += dt;
    if (userOrbitIdle_ >= kCameraHomeDelay) orbit_.yaw += 0.12 * dt;
    orbit_.center = editor.cameraTarget();
    orbit_.pitch += (kMenuCameraPitch - orbit_.pitch) * std::min(1.0, kCameraFollowRate * dt);
    const f64 wantedDistance = editor.cameraDistance(restingDistance_);
    orbit_.distance += (wantedDistance - orbit_.distance) * std::min(1.0, kCameraFollowRate * dt);
    // Same wall promise as the match: the eye never sits behind the boards.
    const Vec3 wantedEye = orbit_.eye();
    const Vec3 clampedEye = editor.clampCameraEye(orbit_.center, wantedEye);
    const f64 wantedLength = (wantedEye - orbit_.center).length();
    const f64 clampedLength = (clampedEye - orbit_.center).length();
    if (wantedLength > 1e-4 && clampedLength + 1e-4 < wantedLength) {
      orbit_.distance *= clampedLength / wantedLength;
    }
    return;
  }
  if (editor.cameraFollowsAim()) {
    // Chase camera: ease around behind the aim. A look drag still peeks
    // around; the camera settles back on its own.
    orbit_.yaw += angleDelta(orbit_.yaw, editor.aimYaw()) * std::min(1.0, kCameraFollowRate * dt);
    userOrbitIdle_ = 0.0;
  } else if (const std::optional<f64> home = editor.cameraHomeYaw()) {
    // The play camera finds the goal again: once the player has left the
    // view alone for a moment, ease the yaw back to the goal direction. A
    // free look stays free while the finger is on it.
    userOrbitIdle_ += dt;
    if (userOrbitIdle_ >= kCameraHomeDelay) {
      orbit_.yaw += angleDelta(orbit_.yaw, *home) * std::min(1.0, kCameraFollowRate * dt);
      // The pitch finds its home too: a street camera settles low where the
      // walls frame the play, while the editor keeps whatever pitch it had.
      orbit_.pitch += (kCameraHomePitch - orbit_.pitch) * std::min(1.0, kCameraFollowRate * dt);
    }
  } else {
    userOrbitIdle_ = 0.0;
  }
  orbit_.center = editor.cameraTarget();
  // The Gamebreaker shakes the whole street: remember the state for applyTo.
  shakeScale_ = std::max(editor.gamebreakerActive() ? 1.0 : 0.0, editor.cameraShakeAmount());
  shakeOn_ = shakeScale_ > 0.02;
  shakeTime_ += dt;
  // A broadcast camera pulls back as the play spreads out; ease toward it so
  // the zoom never snaps.
  const f64 wantedDistance = editor.cameraDistance(restingDistance_);
  orbit_.distance += (wantedDistance - orbit_.distance) * std::min(1.0, kCameraFollowRate * dt);

  // Wall collision: the eye may never sit behind the boards. Shrink the
  // orbit so the eye lands in front of the wall instead; the distance ease
  // above grows it back the moment the view is clear again.
  const Vec3 wantedEye = orbit_.eye();
  const Vec3 clampedEye = editor.clampCameraEye(orbit_.center, wantedEye);
  const f64 wantedLength = (wantedEye - orbit_.center).length();
  const f64 clampedLength = (clampedEye - orbit_.center).length();
  if (wantedLength > 1e-4 && clampedLength + 1e-4 < wantedLength) {
    orbit_.distance *= clampedLength / wantedLength;
  }
}

void CameraController::applyTo(RenderScene& scene, i32 width, i32 height) const {
  Vec3 eyeNow = orbit_.eye();
  // The Gamebreaker shake: a small, quick jitter on the eye, deterministic
  // in the shake clock so every frame is reproducible.
  if (shakeOn_) {
    eyeNow = Vec3{eyeNow.x + std::sin(shakeTime_ * 37.0) * 0.06 * shakeScale_,
                  eyeNow.y + std::sin(shakeTime_ * 53.0) * 0.04 * shakeScale_,
                  eyeNow.z + std::sin(shakeTime_ * 41.0) * 0.06 * shakeScale_};
  }
  scene.cameraPosition = eyeNow;
  scene.view = Mat4::lookAt(eyeNow, orbit_.target(), Vec3{0.0, 1.0, 0.0});
  const f64 aspect = height > 0 ? static_cast<f64>(width) / static_cast<f64>(height) : 1.0;
  scene.projection = Mat4::perspective(radians(60.0), aspect, 0.1, 100.0);
  // Lighting is NOT the camera's business: the sun comes from the world's
  // clock, set by RenderSceneBuilder from kimia/Sky.h. A hard-coded key light
  // here is what used to overwrite it on the way to the renderer.
}

pick::Viewport CameraController::viewport(i32 width, i32 height) const {
  pick::Viewport out;
  out.view = Mat4::lookAt(orbit_.eye(), orbit_.target(), Vec3{0.0, 1.0, 0.0});
  const f64 aspect = height > 0 ? static_cast<f64>(width) / static_cast<f64>(height) : 1.0;
  out.projection = Mat4::perspective(radians(60.0), aspect, 0.1, 100.0);
  out.eye = orbit_.eye();
  out.width = width;
  out.height = height;
  return out;
}

void CameraController::reset() {
  orbit_.reset();
  restingDistance_ = orbit_.distance;
}

}  // namespace kimia
