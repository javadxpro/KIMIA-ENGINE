#include <kimia/MeshMassProperties.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace kimia {
namespace {
struct WeightedTriangle { Vec3 a, b, c; f64 area; };

f64 component(const Vec3& p, usize axis) { return axis == 0U ? p.x : (axis == 1U ? p.y : p.z); }
}

bool calculateMeshShellMass(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                            const Vec3& scale, f64 mass, MeshShellMassProperties& properties) {
  if (indices.empty() || indices.size() % 3U != 0U || indices.size() / 3U > TriangleCollisionMesh::kMaxTriangles ||
      !isFinite(scale) || scale.x == 0.0 || scale.y == 0.0 || scale.z == 0.0 ||
      !std::isfinite(mass) || mass <= 0.0) return false;
  const auto scaled = [&vertices, &scale](u32 index) {
    const Vec3& p = vertices[index];
    return Vec3{p.x * scale.x, p.y * scale.y, p.z * scale.z};
  };
  std::vector<WeightedTriangle> triangles;
  triangles.reserve(indices.size() / 3U);
  f64 area = 0.0;
  Vec3 center{};
  for (usize i = 0U; i < indices.size(); i += 3U) {
    if (indices[i] >= vertices.size() || indices[i + 1U] >= vertices.size() || indices[i + 2U] >= vertices.size())
      return false;
    const Vec3 a = scaled(indices[i]), b = scaled(indices[i + 1U]), c = scaled(indices[i + 2U]);
    if (!isFinite(a) || !isFinite(b) || !isFinite(c)) return false;
    const Vec3 normal = cross(b - a, c - a);
    const f64 areaSquared = normal.lengthSquared();
    if (!std::isfinite(areaSquared) || areaSquared <= 1e-20) return false;
    const f64 triangleArea = std::sqrt(areaSquared) * 0.5;
    const f64 nextArea = area + triangleArea;
    // Difference form avoids summing large translated coordinates three times.
    const Vec3 triangleCenter = a + (b - a) / 3.0 + (c - a) / 3.0;
    if (!std::isfinite(nextArea) || !isFinite(triangleCenter)) return false;
    center += (triangleCenter - center) * (triangleArea / nextArea);
    if (!isFinite(center)) return false;
    area = nextArea;
    triangles.push_back({a, b, c, triangleArea});
  }
  f64 covariance[3][3]{};
  for (const auto& triangle : triangles) {
    const Vec3 a = triangle.a - center, b = triangle.b - center, c = triangle.c - center;
    const Vec3 sum = a + b + c;
    if (!isFinite(a) || !isFinite(b) || !isFinite(c) || !isFinite(sum)) return false;
    const f64 weight = triangle.area / area / 12.0;
    for (usize i = 0U; i < 3U; ++i) {
      for (usize j = 0U; j < 3U; ++j) {
        covariance[i][j] += weight * (component(sum,i) * component(sum,j) +
          component(a,i) * component(a,j) + component(b,i) * component(b,j) + component(c,i) * component(c,j));
        if (!std::isfinite(covariance[i][j])) return false;
      }
    }
  }
  const f64 trace = covariance[0][0] + covariance[1][1] + covariance[2][2];
  if (!std::isfinite(trace) || trace <= 0.0) return false;
  f64 tensor[3][3];
  f64 axes[3][3] = {{1.0,0.0,0.0}, {0.0,1.0,0.0}, {0.0,0.0,1.0}};
  for (usize i = 0U; i < 3U; ++i) {
    for (usize j = 0U; j < 3U; ++j) {
      tensor[i][j] = mass * ((i == j ? trace : 0.0) - covariance[i][j]);
      if (!std::isfinite(tensor[i][j])) return false;
    }
  }
  bool converged = false;
  for (u32 iteration = 0U; iteration < 64U; ++iteration) {
    usize p = 0U, q = 1U;
    if (std::abs(tensor[0][2]) > std::abs(tensor[p][q])) { p = 0U; q = 2U; }
    if (std::abs(tensor[1][2]) > std::abs(tensor[p][q])) { p = 1U; q = 2U; }
    const f64 scaleTensor = std::max({std::abs(tensor[0][0]), std::abs(tensor[1][1]), std::abs(tensor[2][2])});
    if (std::abs(tensor[p][q]) <= scaleTensor * 1e-14) { converged = true; break; }
    const f64 tau = (tensor[q][q] - tensor[p][p]) / (2.0 * tensor[p][q]);
    if (!std::isfinite(tau)) return false;
    const f64 t = std::copysign(1.0, tau) / (std::abs(tau) + std::hypot(1.0, tau));
    const f64 c = 1.0 / std::hypot(1.0, t), s = t * c;
    const f64 apq = tensor[p][q];
    tensor[p][p] -= t * apq;
    tensor[q][q] += t * apq;
    tensor[p][q] = tensor[q][p] = 0.0;
    for (usize k = 0U; k < 3U; ++k) {
      if (k != p && k != q) {
        const f64 kp = tensor[k][p], kq = tensor[k][q];
        tensor[k][p] = tensor[p][k] = c * kp - s * kq;
        tensor[k][q] = tensor[q][k] = s * kp + c * kq;
      }
      const f64 vp = axes[k][p], vq = axes[k][q];
      axes[k][p] = c * vp - s * vq;
      axes[k][q] = s * vp + c * vq;
    }
  }
  if (!converged) return false;
  const Vec3 principal{tensor[0][0], tensor[1][1], tensor[2][2]};
  const f64 maxInertia = std::max({principal.x, principal.y, principal.z});
  if (!isFinite(principal) || principal.x <= maxInertia * 1e-12 || principal.y <= maxInertia * 1e-12 ||
      principal.z <= maxInertia * 1e-12 || !std::isfinite(1.0 / principal.x) ||
      !std::isfinite(1.0 / principal.y) || !std::isfinite(1.0 / principal.z)) return false;
  Mat4 matrix;
  for (usize col = 0U; col < 3U; ++col)
    for (usize row = 0U; row < 3U; ++row) matrix.at(static_cast<i32>(col), static_cast<i32>(row)) = axes[row][col];
  const Quat orientation = Quat::fromMat4(matrix);
  if (!isFinite(orientation)) return false;
  properties = MeshShellMassProperties{area, center, principal, orientation};
  return true;
}

bool prepareMeshShell(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                      const Vec3& scale, f64 mass, PreparedMeshShell& shell) {
  PreparedMeshShell next;
  if (!calculateMeshShellMass(vertices, indices, scale, mass, next.properties)) return false;
  std::vector<Vec3> transformed;
  transformed.reserve(vertices.size());
  const Quat inverse = next.properties.principalToModel.conjugated();
  for (const Vec3& vertex : vertices) {
    const Vec3 scaled{vertex.x * scale.x, vertex.y * scale.y, vertex.z * scale.z};
    const Vec3 point = inverse.rotate(scaled - next.properties.center);
    if (!isFinite(point)) return false;
    transformed.push_back(point);
  }
  if (!next.collider.buildIndexed(transformed, indices)) return false;
  next.mass = mass;
  shell = std::move(next);
  return true;
}

namespace {
bool normalizedQuaternion(const Quat& q, Quat& out) {
  const f64 length = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  if (!isFinite(q) || !std::isfinite(length) || length < 1e-12) return false;
  out = {q.x / length, q.y / length, q.z / length, q.w / length};
  return true;
}

bool validShell(const PreparedMeshShell& shell, Quat& principalRotation) {
  const Vec3& inertia = shell.properties.principalInertia;
  return shell.collider.triangleCount() != 0U && std::isfinite(shell.mass) && shell.mass > 0.0 &&
         std::isfinite(1.0 / shell.mass) && isFinite(shell.properties.center) && isFinite(inertia) &&
         inertia.x > 0.0 && inertia.y > 0.0 && inertia.z > 0.0 &&
         std::isfinite(1.0 / inertia.x) && std::isfinite(1.0 / inertia.y) &&
         std::isfinite(1.0 / inertia.z) && normalizedQuaternion(shell.properties.principalToModel, principalRotation);
}
}  // namespace

bool meshShellBodyFromModelPose(const PreparedMeshShell& shell, const TriangleMeshPose& model,
                                RigidContactBody& body) {
  Quat principal, modelRotation;
  if (!validShell(shell, principal) || !isFinite(model.position) ||
      !normalizedQuaternion(model.rotation, modelRotation)) return false;
  RigidContactBody next;
  next.position = model.position + modelRotation.rotate(shell.properties.center);
  next.orientation = (modelRotation * principal).normalized();
  next.inverseMass = 1.0 / shell.mass;
  const Vec3& inertia = shell.properties.principalInertia;
  next.inverseInertia = {1.0 / inertia.x, 1.0 / inertia.y, 1.0 / inertia.z};
  if (!isFinite(next.position) || !isFinite(next.orientation) || !isFinite(next.inverseInertia)) return false;
  body = next;
  return true;
}

bool meshShellModelPoseFromBody(const PreparedMeshShell& shell, const RigidContactBody& body,
                                 TriangleMeshPose& model) {
  Quat principal, bodyRotation;
  if (!validShell(shell, principal) || !isFinite(body.position) ||
      !normalizedQuaternion(body.orientation, bodyRotation)) return false;
  const Quat modelRotation = (bodyRotation * principal.conjugated()).normalized();
  const Vec3 position = body.position - modelRotation.rotate(shell.properties.center);
  if (!isFinite(position) || !isFinite(modelRotation)) return false;
  model = {position, modelRotation};
  return true;
}
}  // namespace kimia
