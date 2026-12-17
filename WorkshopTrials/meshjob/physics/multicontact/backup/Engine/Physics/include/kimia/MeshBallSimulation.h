#pragma once

#include <kimia/MeshImpactStep.h>

namespace kimia {

// Isolated experimental system: one rigid triangle mesh and one sphere, both
// in free flight under the same acceleration. No plane, box, player, other
// mesh or other ball participates. The mesh origin is its centre of mass and
// the caller supplies its inverse mass and local principal inverse inertia.
struct MeshBallSettings {
  Vec3 gravity{0.0, -9.81, 0.0};
  f64 restitution = 0.4;
  f64 friction = 0.4;
  u32 maxImpacts = 32U;
  u32 maxSubdivisions = 8U;
  u32 sweepIterations = 256U;
};

enum class MeshBallStepStatus { Advanced, Invalid, Unresolved };

struct MeshBallStepReport {
  u32 impacts = 0U;
  u32 subdivisions = 0U;
};

// Semi-implicit fixed step: gravity is applied once, then events are processed
// chronologically until the full dt is consumed. After an impact a one-micron
// relative positional clearance avoids rediscovering the same contact at t=0;
// that correction does not change velocity. Near-grazing uncertainty is retried
// on smaller intervals up to the configured budget, then returned Unresolved.
// Initial overlap/persistent contacts and multiple simultaneous contacts are
// not solved. On failure both bodies and report are unchanged. dt <= 1/30 s.
// Not connected to PhysicsWorld, scenes or the editor.
MeshBallStepStatus advanceMeshBall(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                    RigidContactBody& ball, f64 radius, f64 dt,
                                    const MeshBallSettings& settings, MeshBallStepReport& report);

}  // namespace kimia
