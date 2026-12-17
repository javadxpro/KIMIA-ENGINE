#pragma once

#include <kimia/AssetManager.h>
#include <kimia/MeshMassProperties.h>
#include <kimia/Scene.h>

#include <string>

namespace kimia {

// Prepared representation of one unanimated imported scene model. The scale
// is baked into the collider; keep renderScale for the original visual mesh.
struct SceneMeshBody {
  PreparedMeshShell shell;
  RigidContactBody body;
  Vec3 renderScale{};
};

// Uses the same AssetManager merged mesh as RenderSceneBuilder, including the
// scene's sphere-mesh scale convention. This is an offline preparation helper,
// not an editor/body option or a PhysicsWorld integration. Authored animation
// components are refused because a rigid shell cannot follow deformation. A
// caller must also prevent animations triggered by other runtime mechanisms.
// Returns a diagnostic on failure and leaves out unchanged.
bool prepareSceneMeshBody(AssetManager& assets, const EntityData& entity, f64 mass,
                          SceneMeshBody& out, std::string& error);

}  // namespace kimia
