#pragma once

#include <kimia/Quat.h>
#include <kimia/Vec.h>

namespace kimia {

// One body's instantaneous world-space state at the time of impact.
// position is its centre of mass, NOT necessarily the mesh's visual origin.
// Inverse inertia is diagonal in body-local principal axes; orientation maps
// those axes into world space. Zero inverse mass/inertia means immovable in
// the corresponding degree of freedom, but prescribed velocity is allowed.
struct RigidContactBody {
  Vec3 position{};
  Quat orientation{};
  Vec3 linearVelocity{};
  Vec3 angularVelocity{};  // world-space radians/second
  f64 inverseMass = 0.0;
  Vec3 inverseInertia{};
};

enum class RigidImpactStatus { Invalid, Separating, Immovable, Applied };

struct RigidImpactResult {
  f64 normalImpulse = 0.0;
  Vec3 frictionImpulse{}; // impulse applied to B, in world space
};

// Solve one instantaneous point contact. normal points from A toward B;
// restitution is in [0,1] and friction >= 0 (Coulomb impulse bound).
// Both bodies receive equal and opposite impulses and torques. A resting or
// separating contact does not get an impulse. Inputs and result remain
// unchanged on all outcomes except Applied. This resolves velocities only:
// it does not correct penetration, integrate time or solve a contact manifold.
RigidImpactStatus resolveRigidImpact(RigidContactBody& a, RigidContactBody& b, const Vec3& point,
                                     const Vec3& normal, f64 restitution, f64 friction,
                                     RigidImpactResult* result = nullptr);

}  // namespace kimia
