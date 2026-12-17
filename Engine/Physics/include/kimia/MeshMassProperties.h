#pragma once

#include <kimia/TriangleCollision.h>
#include <kimia/RigidContact.h>

namespace kimia {

// Surface-mass model for a thin shell, NOT a solid filled volume. Each input
// triangle contributes mass proportional to its area; duplicated/overlapping
// faces count more than once. The total mass is authored by the caller.
struct MeshShellMassProperties {
  f64 surfaceArea = 0.0;
  Vec3 center{};               // centre of mass in scaled model coordinates
  Vec3 principalInertia{};     // kg*m^2, axes are in principalToModel
  Quat principalToModel{};     // rotates principal-frame directions to model space
};

// Computes the exact triangle-surface second moments (uniform area density),
// then diagonalizes the inertia tensor. Scale is baked into model coordinates,
// including mirrored scale. Degenerate/invalid/oversized inputs, nonpositive
// mass, singular inertia or numerical failure return false without mutation.
// The result is not a physical guarantee for textured/nonuniform/solid assets.
// To use in RigidContactBody: convert each scaled model vertex to principal
// coordinates with principalToModel.conjugated().rotate(vertex - center); set
// body.position to modelPosition + modelRotation.rotate(center), orientation
// to modelRotation * principalToModel, inverseMass to 1/mass and inverseInertia
// to the component-wise reciprocal of principalInertia.
bool calculateMeshShellMass(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                            const Vec3& scale, f64 mass, MeshShellMassProperties& properties);

struct PreparedMeshShell {
  TriangleCollisionMesh collider; // vertices in principal axes, centred on COM
  MeshShellMassProperties properties;
  f64 mass = 0.0;
};

// Prepare collider and mass properties together, atomically. Scale is baked
// into the collider and properties; retain the original scale for rendering.
bool prepareMeshShell(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                      const Vec3& scale, f64 mass, PreparedMeshShell& shell);
// Model pose is the visual origin and rotation with the scale already accounted
// for by the prepared collider. Velocities start at zero. Output is unchanged
// if the input is invalid.
bool meshShellBodyFromModelPose(const PreparedMeshShell& shell, const TriangleMeshPose& model,
                                RigidContactBody& body);
// Recover the visual origin and rotation from the simulated centre-of-mass
// body. Apply the original scale separately to the visual mesh.
bool meshShellModelPoseFromBody(const PreparedMeshShell& shell, const RigidContactBody& body,
                                 TriangleMeshPose& model);

}  // namespace kimia
