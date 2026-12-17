#pragma once

#include <kimia/MeshGroundSimulation.h>
#include <kimia/BoxCollision.h>

namespace kimia {

// A world-axis-aligned kinematic obstacle, prescribed at a constant velocity
// for this step. Its infinite mass means impacts cannot change its trajectory.
// Disabling ballCollision excludes sphere contact. This is NOT a two-way
// character controller or a dynamic box.
struct MeshKinematicObstacle {
  Vec3 center{};
  Vec3 halfExtents{0.5,0.5,0.5};
  f64 restitution = 0.0;
  f64 friction = 0.5;
  bool ballCollision = true;
  Vec3 velocity{}; // world metres per second; center is at the start of the step
};
using MeshStaticObstacle = MeshKinematicObstacle; // source compatibility

// Experimental joint system: one dynamic mesh, one dynamic sphere, one
// infinite plane, optional kinematic AABBs and at most one dynamic AABB. The
// mesh origin must be its centre of mass; provide positive inverse masses and
// principal inertias.
struct MeshBallGroundSettings {
  MeshGroundSettings ground{};
  f64 ballRestitution = 0.4; // sphere versus ground
  f64 ballFriction = 0.4;
  f64 meshBallRestitution = 0.4;
  f64 meshBallFriction = 0.4;
  std::vector<MeshKinematicObstacle> obstacles;
  u32 maxEvents = 64U;          // across the complete fixed step
  u32 sweepIterations = 256U;
  u32 maxSubdivisions = 8U;     // retry uncertain rotating sweeps on shorter intervals
  u32 maxSegments = 2048U;      // bound work even for pathological grazing contacts
  u32 supportPasses = 4U;       // alternating plane constraints after events
};

// Optional dynamic AABB: translates under gravity and contact impulses, but is
// constrained to world axes (no angular velocity or rotational inertia).
struct MeshDynamicBox {
  RigidContactBody body;
  Vec3 halfExtents{0.5,0.5,0.5};
  f64 restitution = 0.0;
  f64 friction = 0.5;
};

enum class MeshBallGroundStatus { Advanced, Invalid, Unresolved };
struct MeshBallGroundReport {
  u32 meshBallImpacts = 0U;
  u32 ballGroundImpacts = 0U;
  u32 meshGroundImpacts = 0U;
  u32 meshObstacleImpacts = 0U;
  u32 ballObstacleImpacts = 0U;
  u32 meshDynamicBoxImpacts = 0U;
  u32 ballDynamicBoxImpacts = 0U;
  u32 dynamicBoxGroundImpacts = 0U;
  u32 dynamicBoxObstacleImpacts = 0U;
  u32 meshSupports = 0U;
  u32 subdivisions = 0U;
  f64 maxPenetration = 0.0;
};

// Gravity is applied per substep; the next mesh/ball, mesh/plane or ball/plane
// impact is chosen by its earliest time, including optional static obstacles,
// then contacts are solved and the remainder is continued. Contacts are
// iterated after every event. Near an existing obstacle the swept obstacle is
// shrunk by up to one 0.1 mm skin per axis; similarly ground is swept below the
// real plane by one skin. This permits bounded shallow overlap, not exact CCD
// at existing contacts. Mesh/obstacle support uses one triangle at a time.
// After each bounded support solve the final mesh, sphere and optional box
// are checked against the ground: penetration beyond min(0.1 mm,
// maxCorrection), plus 1 nm numerical tolerance, returns Unresolved. This
// prevents later contact corrections from silently undoing the ground solve.
// The same bound is checked for the sphere against enabled kinematic boxes
// and for each mesh triangle against the optional dynamic box after support
// passes. The mesh-box check scans all triangles and uses per-triangle SAT
// depth, not a full manifold or a minimum translation for the entire mesh.
// A sphere outside a nearby box and moving tangent
// to or away from its closest point skips that box's sweep for the current
// linear interval; a later event triggers a fresh check. This permits bounded
// resting contact, not exact CCD, and does not prove convergence of other
// contacts. Deep penetration and ambiguous sweeps return Unresolved.
// Simultaneous contacts are sequentially approximated, not a general solver.
// An optional dynamicBox participates in mesh, sphere, plane and kinematic-box
// contacts, exchanging impulses in both directions. Its orientation must have
// zero x/y/z components; angular velocity and inverse inertia must be zero.
// Contacts are sequential single points, not a complete manifold. Kinematic
// obstacle centers are start-of-step inputs and are never changed; callers must
// advance them by velocity * dt after success and not after failure. Prescribed
// trajectories are not blocked by the mesh, plane, or other obstacles. All
// dynamic bodies AND report are unchanged on failure.
// dt must be positive and <= 1/30 s.
MeshBallGroundStatus advanceMeshBallGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                            RigidContactBody& ball, f64 radius, f64 dt,
                                            const MeshBallGroundSettings& settings,
                                            MeshBallGroundReport& report,
                                            MeshDynamicBox* dynamicBox = nullptr);

}  // namespace kimia
