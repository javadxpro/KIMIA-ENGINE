#pragma once

#include <kimia/RigidContact.h>
#include <kimia/TriangleCollision.h>

namespace kimia {

// Isolated experimental simulation of ONE rigid triangle mesh against ONE
// infinite plane. No spheres, boxes, characters, other meshes, or integration
// with PhysicsWorld. The mesh's origin must coincide with its centre of mass;
// the caller supplies mass and principal inverse inertia explicitly.
struct MeshGroundSettings {
  Vec3 gravity{0.0, -9.81, 0.0};
  Vec3 planeNormal{0.0, 1.0, 0.0};
  f64 planeOffset = 0.0;
  f64 restitution = 0.0;
  f64 friction = 0.5;
  u32 substeps = 4U;
  u32 contactIterations = 20U;
  f64 maxCorrection = 0.05;  // refuse observed penetrations larger than this
};

enum class MeshGroundStepStatus { Advanced, Invalid, Unresolved };

struct MeshGroundStepReport {
  u32 impactCount = 0U;
  u32 supportCount = 0U;
  f64 maxPenetration = 0.0;
};

// Semi-implicit gravity with a small fixed number of substeps, swept plane
// impacts when initially separate, then iterative point contacts, friction and
// bounded position correction. Between impacts angular velocity is held fixed;
// gyroscopic torque is not integrated. Contacts initially touching use small
// discrete substeps rather than guaranteed rotational CCD. On Invalid or
// Unresolved, body and report are unchanged. dt is limited to 1/30 second.
// This is NOT a general-purpose solver or a gameplay/editor feature.
MeshGroundStepStatus advanceMeshGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                        const MeshGroundSettings& settings, f64 dt,
                                        MeshGroundStepReport& report);

}  // namespace kimia
