#pragma once

#include <kimia/OrbitCamera.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>

namespace kimia {

class WorldEditor;

// Where the agent's camera stands. FollowMe is the human player's view
// (a chase rig behind and above the walker); FirstPerson is the walker's
// own eyes at head height, looking down its aim — the view an exploring
// agent actually wants, because what it sees is what a person at that
// spot would see.
enum class AgentCameraMode { Follow, FirstPerson };

// The name an API or a test reads back ("follow" / "first").
const char* agentCameraModeName(AgentCameraMode mode);

// Parses that name; false leaves the mode untouched.
bool agentCameraModeFromName(const char* text, AgentCameraMode& mode);

// A remote pilot for the primary character: the piece that lets an
// outside agent (a script, an AI, a test) walk around the scene like a
// person instead of teleporting state — held movement relative to where
// the walker is looking, a real jump through the character controller,
// an analog ramp into and out of motion, and a camera rig that follows
// the walk, not the editor's orbit.
//
// Angles use the world's own aim convention everywhere in KIMIA: yaw 0
// faces -Z and a positive yaw turns LEFT (toward -X), the direction
// aimDirection() already uses. Pitch is look elevation: positive looks
// up. Both are stored in radians; the HTTP layer speaks degrees.
//
// The walker owns no simulation: applyTo() hands the editor the same
// intents a keyboard would (setMoveInput, setAimYaw, jumpPressed), so
// gravity, collisions, the field bounds and the gait animation all stay
// the character controller's business, exactly as for a human player.
// Sprint is the one place it touches a setting instead: it raises the
// player pace while held and puts the captured pace back on release,
// because locally there is no sprint wire in the fixed step the way the
// network ledger has one.
class AgentWalker {
 public:
  bool active() const { return active_; }
  AgentCameraMode cameraMode() const { return mode_; }
  void setCameraMode(AgentCameraMode mode) { mode_ = mode; }

  f64 yaw() const { return yaw_; }      // radians, 0 = -Z, + turns left
  f64 pitch() const { return pitch_; }  // look elevation, + looks up
  f64 forwardInput() const { return targetForward_; }
  f64 strafeInput() const { return targetStrafe_; }
  f64 smoothedForward() const { return smoothForward_; }
  f64 smoothedStrafe() const { return smoothStrafe_; }
  bool sprintHeld() const { return sprint_; }
  // How far the held stick can chase a new target per second: the
  // walk-in/walk-out ramp, in stick units. 8/s reaches full speed in
  // about an eighth of a second — brisk, but never a step.
  f64 moveAcceleration() const { return kMoveAcceleration; }

  // Starts a session on a playing editor. The pace is captured here so
  // sprint can restore exactly what the menu had. False (and inactive)
  // when the editor is not in PLAY: a walker needs a body first.
  bool start(WorldEditor& editor, AgentCameraMode mode, f64 yawRad, f64 pitchRad);

  // Ends the session: held input cleared, pace restored, the editor's
  // move stick zeroed so the character stops where it stands.
  void stop(WorldEditor& editor);

  // The held stick, like a gamepad pushed and left there: forward is
  // "walk toward where I look", strafe + is the walker's right hand.
  // Values clamp to a unit stick, so (1, 1) walks diagonally at full
  // speed, not 41% faster.
  void setMove(f64 forward, f64 strafe, bool sprint);

  // Absolute look (the mouse absolute-position twin) and relative look
  // (the mouse drag). Both clamp pitch and wrap yaw.
  void look(f64 yawRad, f64 pitchRad);
  void turn(f64 deltaYawRad, f64 deltaPitchRad);

  // One jump, taken by the next applyTo() — buffered by the character
  // controller the way a pressed Space is, so an airborne walker still
  // jumps on landing if the tap lands first.
  void queueJump() { jumpPending_ = true; }
  bool jumpPending() const { return jumpPending_; }

  // Pushes the walker's intent into the editor for one frame of dt
  // seconds. Returns false when no session is running (nothing done).
  bool applyTo(WorldEditor& editor, f64 dt);

  // The camera rig for this frame, filled into an OrbitCamera the frame
  // loop hands its CameraController. FirstPerson puts the eye at the
  // walker's head looking down viewDirection(); Follow stands behind
  // and above at followDistance, its height following the look pitch.
  OrbitCamera rigFor(const WorldEditor& editor) const;
  Vec3 eyeFor(const WorldEditor& editor) const;
  Vec3 viewDirection() const;

  // Follow-camera distance (metres), on the orbit rig's own scale.
  f64 followDistance() const { return followDistance_; }
  void zoomFollow(f64 factor);

  // The aim convention as vectors: heading(yaw) is where a look of yaw
  // points on the ground; right(yaw) is that heading's right hand.
  static Vec3 headingVector(f64 yawRad);
  static Vec3 rightVector(f64 yawRad);
  // Wraps an angle to (-pi, pi], the short way around.
  static f64 wrapAngle(f64 radians);

  static constexpr f64 kMaxPitch = 1.3962634015954636;  // 80 degrees
  static constexpr f64 kSprintFactor = 1.45;
  static constexpr f64 kMoveAcceleration = 8.0;
  // Eye height above the character body's centre (feet sit half a metre
  // below the centre), roughly the head of the posed figure.
  static constexpr f64 kEyeHeight = 1.05;

 private:
  bool active_ = false;
  AgentCameraMode mode_ = AgentCameraMode::Follow;
  f64 yaw_ = 0.0;
  f64 pitch_ = 0.0;
  f64 targetForward_ = 0.0;
  f64 targetStrafe_ = 0.0;
  f64 smoothForward_ = 0.0;
  f64 smoothStrafe_ = 0.0;
  bool sprint_ = false;
  bool jumpPending_ = false;
  f64 basePace_ = 0.0;
  bool paceBoosted_ = false;
  f64 followDistance_ = OrbitCamera::kDefaultDistance;
};

}  // namespace kimia
