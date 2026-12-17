#pragma once

#include <kimia/RigidContact.h>
#include <kimia/TriangleCollision.h>

namespace kimia {

// An experimental single-event time-of-impact step. The caller provides the
// velocities AFTER applying any forces for its fixed step. No gravity, friction
// with other objects, persistent contacts or force integration is done here.
// Hit consumes only the time up to the impact; the caller owns the remainder.
// The mesh's local origin MUST coincide with body's centre of mass; bake an
// offset into its vertices otherwise. Sphere position is its centre of mass.
enum class MeshImpactStepStatus { Invalid, Indeterminate, UnresolvedContact, Advanced, Impact };

struct MeshImpactStepResult {
  f64 consumedSeconds = 0.0;
  Vec3 point{};
  Vec3 normal{}; // mesh toward sphere/box, or plane toward mesh
  RigidImpactResult impulse{};
};

// Mesh and sphere travel together over dt at their supplied linear/angular
// velocities until the first contact. Normal/friction impulses affect both.
// A rotating sweep that did not converge returns Indeterminate, never a miss.
// Invalid, Indeterminate or UnresolvedContact leave both bodies AND result
// unchanged. At a time-zero hit, a BVH nearest-triangle query also checks for
// deeper initial overlap hidden by the selected hit; numerical limitations of
// that query still apply. Penetration greater than min(1e-7 m, radius * 1e-6) reports
// UnresolvedContact; shallower overlap is numerical slop, not a penetration
// solve. The rotating sweep can still report a nearby separated contact early.
// Grazing/separating and immovable contacts also need a manifold/penetration
// solver and report UnresolvedContact.
MeshImpactStepStatus advanceMeshSphereImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                             RigidContactBody& sphere, f64 radius, f64 dt,
                                             f64 restitution, f64 friction, MeshImpactStepResult& result,
                                             u32 maxIterations = 256U);

// Single event against an axis-aligned box translating without rotation. The
// mesh can translate/rotate. This is useful for an AABB character or crate, but
// does not integrate into PhysicsWorld. Box angular velocity and inverse
// inertia must both be zero and box orientation must be identity: impulses may
// translate the box, never rotate it. A zero inverse mass allows a prescribed
// kinematic box. At a time-zero hit, all triangles are checked for penetration
// exceeding min(1e-7 m, smallest half-extent * 1e-6), which returns
// UnresolvedContact; smaller overlaps are slop, not a penetration solve.
// Separating contacts are also UnresolvedContact. The initial check is linear
// in triangle count and uses each triangle's SAT depth, not a contact manifold.
// A conservative rotating sweep may report a nearby separated contact. Failures
// leave both bodies and result untouched. Hit consumes only time to impact;
// caller must coordinate the remainder with all other contacts.
MeshImpactStepStatus advanceMeshAabbImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                           RigidContactBody& box, const Vec3& halfExtents, f64 dt,
                                           f64 restitution, f64 friction, MeshImpactStepResult& result,
                                           u32 maxIterations = 256U);

// The equivalent single event against an infinite static plane. The plane is
// dot(planeNormal, p) = planeOffset, with its normal pointing toward the
// allowed half-space. Only the mesh moves. Initial penetration and resting
// contacts require a manifold solver and report UnresolvedContact.
MeshImpactStepStatus advanceMeshPlaneImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                            const Vec3& planeNormal, f64 planeOffset, f64 dt,
                                            f64 restitution, f64 friction, MeshImpactStepResult& result);

}  // namespace kimia
