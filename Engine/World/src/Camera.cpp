// What the camera looks at, and the distance it sits at.
//
// Split out of World.cpp with no behaviour change. Two families of answers
// live here, and the difference between them is deliberate:
//
//   * cameraTarget()/cameraTargetEntity()/aliveCameraTarget() choose the
//     SUBJECT: the entity a CameraTargetComponent names wins, otherwise the
//     ball while playing and the selected object while editing.
//   * cameraDistance()/cameraFollowsAim() are the shape of the rig the view
//     layer builds from that subject.
//
// The camera rig itself (position, orbit, smoothing) is Engine/View's
// CameraController — this file answers questions, it does not move anything.
#include "WorldInternal.h"

#include <kimia/World.h>

#include <algorithm>
#include <cmath>

namespace kimia {

using namespace worldinternal;  // the World module's own toolbox (see the header)

Vec3 WorldEditor::cameraTarget() const {
  if (placing() || movingObject()) return Vec3{ghost_.x, 0.2, ghost_.z};
  if (menuCinematic()) {
    // The menu's cover shot: low and close on the street's hero — the player
    // on the ball — framed the way a street-football cover frames them, not
    // the wide view a match needs. The authored "Player"/"Ball" entities are
    // the tableau (kick-off lays the squads out again), so this reads their
    // positions and splits the difference between hero and ball.
    const EntityData* hero = entity("Player");
    const EntityData* ball = entity("Ball");
    if (hero != nullptr) {
      Vec3 focus{hero->transform.position.x, 0.55, hero->transform.position.z};
      if (ball != nullptr) {
        focus.x = hero->transform.position.x * 0.6 + ball->transform.position.x * 0.4;
        focus.z = hero->transform.position.z * 0.6 + ball->transform.position.z * 0.4;
      }
      return focus;
    }
  }
  // A world may say what the camera should watch (CameraTargetComponent): the
  // highest weight wins, ties go to the lowest handle, the same rule the name
  // index follows. While the person is working on an object (selection
  // screens) their own hands win — an authored target must not fight the
  // editor.
  if (!selectingObject()) {
    const EntityHandle wanted = cameraTargetEntity();
    if (aliveCameraTarget(wanted)) {
      const EntityData* target = world_.scene.get(wanted);
      return target->transform.position + target->cameraTarget->offset;
    }
  }
  if (!playing()) {
    const EntityData* selected = selectedEntity();
    if (selectingObject() && selected != nullptr) return selected->transform.position;
    return Vec3{0.0, 0.2, 0.0};
  }
  if (arenaMode()) {
    const Vec3 player=playerPosition();
    return Vec3{player.x,player.y+0.5,player.z};
  }
  const Vec3 ball = ballPosition();
  if (world_.profile.camera != CameraStyle::Broadcast) return ball;
  // Broadcast: frame the play between the ball and the player, weighted
  // toward the ball because that is what the viewer is actually watching.
  return Vec3{ball.x * kCameraBallBias + playerPosition().x * (1.0 - kCameraBallBias), ball.y,
              ball.z * kCameraBallBias + playerPosition().z * (1.0 - kCameraBallBias)};
}

EntityHandle WorldEditor::cameraTargetEntity() const {
  EntityHandle best = kNullEntity;
  f64 bestWeight = 0.0;
  world_.scene.forEach([&](EntityHandle handle, const EntityData& entity) {
    if (!entity.cameraTarget.has_value()) return;
    // An edit-only target does not steer the camera during play.
    if (playing() && !entity.cameraTarget->whilePlaying) return;
    const f64 weight = entity.cameraTarget->weight;
    if (weight <= bestWeight) return;  // ties keep the lower handle
    best = handle;
    bestWeight = weight;
  });
  return best;
}

bool WorldEditor::aliveCameraTarget(EntityHandle handle) const {
  if (handle == kNullEntity) return false;
  const EntityData* entity = world_.scene.get(handle);
  return entity != nullptr && entity->cameraTarget.has_value();
}

f64 WorldEditor::cameraDistance(f64 restingDistance) const {
  if (menuCinematic()) return kMenuCameraDistance;  // close: the hero fills the frame
  if (!playing() || world_.profile.camera != CameraStyle::Broadcast) return restingDistance;
  // Pull back as the ball and the player separate, so a long ball never
  // leaves half the play off screen.
  const Vec3 ball = ballPosition();
  const f64 dx = ball.x - playerPos_.x;
  const f64 dz = ball.z - playerPos_.z;
  const f64 spread = std::sqrt(dx * dx + dz * dz);
  const f64 wanted = kCameraBroadcastNear + spread * kCameraBroadcastPerMeter;
  return std::min(kCameraBroadcastFar, std::max(kCameraBroadcastNear, wanted));
}

bool WorldEditor::cameraFollowsAim() const {
  if (!playing() || roundOver()) return false;
  // Only a chase camera swings around behind the aim. A broadcast camera
  // holds its side of the pitch, like a real touchline camera: swinging it
  // around behind the player every time they turn would be unwatchable.
  return world_.profile.camera == CameraStyle::Chase;
}

std::optional<f64> WorldEditor::cameraHomeYaw() const {
  if (!playing() || roundOver()) return std::nullopt;
  // A chase camera already has its direction (the aim); the shooter and the
  // golf swing own their cameras outright.
  if (cameraFollowsAim() || arenaMode() || shotMode()) return std::nullopt;
  // The scene format puts the goals on ±Z: team 1 (the player) defends +Z
  // and attacks −Z. Yaw 0 stands the eye on +Z behind the player's own goal
  // looking down the pitch at the goal they attack — both goals in frame.
  // Half time turned the pitch end for end, so the touchline camera walks to
  // the other end with it (yaw π) and the frame looks the same again.
  return sidesSwapped_ ? kPi : 0.0;
}

Vec3 WorldEditor::clampCameraEye(const Vec3& target, const Vec3& wanted) const {
  Vec3 delta = wanted - target;
  const f64 wantedLength = delta.length();
  if (wantedLength < 1e-4) return wanted;
  const Vec3 direction = delta / wantedLength;
  // Characters and the ball never block the camera — only the world's own
  // geometry does (walls, boards, posts).
  const PhysicsWorld::RayHit hit =
      physics_.raycast(target, direction, wantedLength, 0U, physics_.characterIds());
  f64 allowed = wantedLength;
  if (hit.hit && hit.distance < wantedLength) {
    allowed = std::max(kCameraMinClearance, hit.distance - kCameraWallGap);
  }
  Vec3 out = target + direction * allowed;
  if (out.y < kCameraMinHeight) out.y = kCameraMinHeight;
  // The up-angled ray can sail clean OVER the boards and leave the eye
  // outside the box, so the bottom of the frame becomes a wall edge. A
  // second ray at shoulder height keeps the eye's horizontal stand inside
  // the walls whatever the pitch angle: the camera may rise as high as it
  // likes, but it never stands past a board. Only during play — in the
  // editor the user may orbit anywhere.
  if (playing()) {
    Vec3 flat{out.x - target.x, 0.0, out.z - target.z};
    const f64 flatLength = flat.length();
    if (flatLength > 1e-4) {
      const Vec3 flatDir = flat / flatLength;
      const Vec3 shoulder{target.x, 2.2, target.z};
      const PhysicsWorld::RayHit wall =
          physics_.raycast(shoulder, flatDir, flatLength, 0U, physics_.characterIds());
      if (wall.hit && wall.distance < flatLength) {
        const f64 allowedFlat = std::max(kCameraMinClearance, wall.distance - kCameraWallGap);
        out.x = target.x + flatDir.x * allowedFlat;
        out.z = target.z + flatDir.z * allowedFlat;
      }
    }
  }
  return out;
}

}  // namespace kimia
