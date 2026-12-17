#include <kimia/SceneMeshBody.h>

#include <cmath>
#include <utility>

namespace kimia {

bool prepareSceneMeshBody(AssetManager& assets, const EntityData& entity, f64 mass,
                          SceneMeshBody& out, std::string& error) {
  if (entity.meshFile.empty()) {
    error = "a mesh body needs an imported model file";
    return false;
  }
  if (!entity.animations.empty()) {
    error = "an animated model cannot use a rigid mesh collision shell";
    return false;
  }
  if (!std::isfinite(mass) || mass <= 0.0) {
    error = "mesh body mass must be finite and positive";
    return false;
  }
  const Quat& q = entity.transform.rotation;
  const f64 qLength = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  // The renderer directly converts this quaternion to a matrix, while the
  // rigid-body functions normalize it. Reject malformed scene data rather
  // than silently preparing collision geometry at a different pose.
  if (!isFinite(entity.transform.position) || !isFinite(entity.transform.scale) || !isFinite(q) ||
      !std::isfinite(qLength) || std::abs(qLength - 1.0) > 1e-6) {
    error = "mesh transform must have finite position and scale and a unit rotation";
    return false;
  }
  const MeshData* mesh = assets.mesh(entity.meshFile);
  if (mesh == nullptr) {
    error = "cannot load mesh '" + entity.meshFile + "': " + assets.lastError();
    return false;
  }
  SceneMeshBody next;
  next.renderScale = entity.mesh == MeshKind::Sphere ? entity.transform.scale * 0.5 : entity.transform.scale;
  if (!prepareMeshShell(mesh->positions, mesh->indices, next.renderScale, mass, next.shell)) {
    error = "mesh has invalid or degenerate geometry, scale, or shell inertia";
    return false;
  }
  if (!meshShellBodyFromModelPose(next.shell, {entity.transform.position, q}, next.body)) {
    error = "mesh body pose or mass properties are invalid";
    return false;
  }
  out = std::move(next);
  error.clear();
  return true;
}

}  // namespace kimia
