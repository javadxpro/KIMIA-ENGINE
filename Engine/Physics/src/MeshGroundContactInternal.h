#pragma once

#include <kimia/MeshGroundSimulation.h>

namespace kimia::detail {
// Resolve the mesh's current plane manifold without advancing time or applying
// gravity. This internal helper assumes settings/body have been validated.
MeshGroundStepStatus settleMeshGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                      const MeshGroundSettings& settings, const Vec3& unitNormal,
                                      bool bounce, MeshGroundStepReport& report, bool& touching);
}
