#include <kimia/MeshGroundSimulation.h>
#include "MeshGroundContactInternal.h"
#include <kimia/MathUtils.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace kimia {
namespace detail {
constexpr f64 kSkin = 1e-4;
constexpr f64 kBounceThreshold = 0.5;

bool advance(RigidContactBody& body, f64 dt) {
  const f64 speed = std::hypot(body.angularVelocity.x, body.angularVelocity.y, body.angularVelocity.z);
  const f64 angle = speed * dt;
  if (!std::isfinite(angle) || angle > kPi) return false;
  const Vec3 axis = speed > 0.0 ? body.angularVelocity / speed : Vec3{0.0, 1.0, 0.0};
  body.position += body.linearVelocity * dt;
  body.orientation = (Quat::fromAxisAngle(axis, angle) * body.orientation).normalized();
  return isFinite(body.position) && isFinite(body.orientation);
}

MeshGroundStepStatus settleMeshGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                            const MeshGroundSettings& settings, const Vec3& normal, bool bounce,
                            MeshGroundStepReport& report, bool& touching) {
  std::vector<MeshPlaneContact> contacts;
  TriangleMeshPose pose{body.position, body.orientation};
  MeshSweepStatus status = mesh.planeContactManifold(pose, settings.planeNormal, settings.planeOffset,
                                                      kSkin, contacts);
  if (status == MeshSweepStatus::Invalid) return MeshGroundStepStatus::Invalid;
  touching = status == MeshSweepStatus::Hit;
  if (!touching) return MeshGroundStepStatus::Advanced;
  // Once one vertex is in the skin, keep nearby support points in the
  // manifold too. Otherwise tiny tilts repeatedly drop corners, making a
  // flat object rock forever as it straddles the skin threshold.
  contacts.clear();
  status = mesh.planeContactManifold(pose, settings.planeNormal, settings.planeOffset, kSkin * 2.0, contacts);
  if (status != MeshSweepStatus::Hit) return MeshGroundStepStatus::Invalid;
  f64 penetration = 0.0;
  for (const MeshPlaneContact& contact : contacts) penetration = std::max(penetration, -contact.signedDistance);
  if (penetration > settings.maxCorrection) return MeshGroundStepStatus::Unresolved;
  report.maxPenetration = std::max(report.maxPenetration, penetration);
  if (penetration > 0.0) {
    // This is bounded positional correction, not the source of motion.
    body.position += normal * penetration;
    if (!isFinite(body.position)) return MeshGroundStepStatus::Invalid;
    pose.position = body.position;
    contacts.clear();
    status = mesh.planeContactManifold(pose, settings.planeNormal, settings.planeOffset, kSkin * 2.0, contacts);
    if (status != MeshSweepStatus::Hit) return MeshGroundStepStatus::Invalid;
  }
  // Accumulated projected impulses can decrease as well as increase during
  // iteration. Re-applying only positive independent point impulses over-kicks
  // a flat object and makes it rock indefinitely between its corners.
  struct Constraint { Vec3 r{}; f64 normalImpulse = 0.0, tangentU = 0.0, tangentV = 0.0, target = 0.0; };
  std::vector<Constraint> constraints;
  constraints.reserve(contacts.size());
  const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
  const Vec3 u = cross(normal, helper).normalized();
  const Vec3 v = cross(normal, u);
  const Quat rotation = body.orientation.normalized();
  const auto inverseInertia = [&body, &rotation](const Vec3& vector) {
    const Vec3 local = rotation.conjugated().rotate(vector);
    return rotation.rotate({local.x * body.inverseInertia.x, local.y * body.inverseInertia.y,
                            local.z * body.inverseInertia.z});
  };
  const auto velocity = [&body](const Vec3& r) { return body.linearVelocity + cross(body.angularVelocity, r); };
  const auto effective = [&body, &inverseInertia](const Vec3& r, const Vec3& direction) {
    return body.inverseMass + dot(direction, cross(inverseInertia(cross(r, direction)), r));
  };
  const auto apply = [&body, &inverseInertia](const Vec3& r, const Vec3& impulse) {
    body.linearVelocity += impulse * body.inverseMass;
    body.angularVelocity += inverseInertia(cross(r, impulse));
    return isFinite(body.linearVelocity) && isFinite(body.angularVelocity);
  };
  for (const MeshPlaneContact& contact : contacts) {
    Constraint c;
    c.r = contact.point - body.position;
    const f64 approach = dot(velocity(c.r), normal);
    if (!isFinite(c.r) || !std::isfinite(approach)) return MeshGroundStepStatus::Invalid;
    if (bounce && approach < -kBounceThreshold) {
      c.target = -settings.restitution * approach;
      ++report.impactCount;
    }
    constraints.push_back(c);
  }
  for (u32 iteration = 0U; iteration < settings.contactIterations; ++iteration) {
    for (Constraint& c : constraints) {
      const f64 normalMass = effective(c.r, normal);
      const f64 approach = dot(velocity(c.r), normal);
      if (!std::isfinite(normalMass) || normalMass <= 1e-12 || !std::isfinite(approach))
        return MeshGroundStepStatus::Invalid;
      const f64 nextNormal = std::max(0.0, c.normalImpulse + (c.target - approach) / normalMass);
      const f64 deltaNormal = nextNormal - c.normalImpulse;
      if (!std::isfinite(nextNormal) || !apply(c.r, normal * deltaNormal)) return MeshGroundStepStatus::Invalid;
      c.normalImpulse = nextNormal;
      if (settings.friction > 0.0) {
        const Vec3 relative = velocity(c.r);
        const f64 massU = effective(c.r, u), massV = effective(c.r, v);
        if (!isFinite(relative) || !std::isfinite(massU) || !std::isfinite(massV) ||
            massU <= 1e-12 || massV <= 1e-12) return MeshGroundStepStatus::Invalid;
        f64 nextU = c.tangentU - dot(relative, u) / massU;
        f64 nextV = c.tangentV - dot(relative, v) / massV;
        const f64 magnitude = std::hypot(nextU, nextV);
        const f64 limit = settings.friction * c.normalImpulse;
        if (!std::isfinite(magnitude) || !std::isfinite(limit)) return MeshGroundStepStatus::Invalid;
        if (magnitude > limit && magnitude > 0.0) { nextU *= limit / magnitude; nextV *= limit / magnitude; }
        const Vec3 impulse = u * (nextU - c.tangentU) + v * (nextV - c.tangentV);
        if (!apply(c.r, impulse)) return MeshGroundStepStatus::Invalid;
        c.tangentU = nextU;
        c.tangentV = nextV;
      }
    }
  }
  report.supportCount = static_cast<u32>(contacts.size());
  return MeshGroundStepStatus::Advanced;
}
}  // namespace detail

MeshGroundStepStatus advanceMeshGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                        const MeshGroundSettings& settings, f64 dt, MeshGroundStepReport& report) {
  const f64 normalLength = std::hypot(settings.planeNormal.x, settings.planeNormal.y, settings.planeNormal.z);
  const Quat& q = body.orientation;
  const f64 qLength = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  if (mesh.triangleCount() == 0U || !std::isfinite(dt) || dt <= 0.0 || dt > 1.0 / 30.0 ||
      !isFinite(settings.gravity) || !isFinite(settings.planeNormal) || !std::isfinite(settings.planeOffset) ||
      !std::isfinite(normalLength) || normalLength < 1e-12 || !std::isfinite(settings.restitution) ||
      settings.restitution < 0.0 || settings.restitution > 1.0 || !std::isfinite(settings.friction) ||
      settings.friction < 0.0 || settings.substeps == 0U || settings.substeps > 32U ||
      settings.contactIterations == 0U || settings.contactIterations > 64U ||
      !std::isfinite(settings.maxCorrection) || settings.maxCorrection < 0.0 ||
      !isFinite(body.position) || !isFinite(body.linearVelocity) || !isFinite(body.angularVelocity) ||
      !isFinite(body.orientation) || !std::isfinite(qLength) || qLength < 1e-12 ||
      !std::isfinite(body.inverseMass) || body.inverseMass <= 0.0 || !isFinite(body.inverseInertia) ||
      body.inverseInertia.x < 0.0 || body.inverseInertia.y < 0.0 || body.inverseInertia.z < 0.0)
    return MeshGroundStepStatus::Invalid;
  const Vec3 normal = settings.planeNormal / normalLength;
  const f64 h = dt / static_cast<f64>(settings.substeps);
  RigidContactBody next = body;
  next.orientation = {q.x / qLength, q.y / qLength, q.z / qLength, q.w / qLength};
  MeshGroundStepReport nextReport;
  for (u32 substep = 0U; substep < settings.substeps; ++substep) {
    next.linearVelocity += settings.gravity * h;
    if (!isFinite(next.linearVelocity)) return MeshGroundStepStatus::Invalid;
    bool touching = false;
    // A fast arrival can already be inside the small contact skin at the
    // beginning of a substep; it still deserves impact restitution.
    MeshGroundStepStatus status = detail::settleMeshGround(mesh, next, settings, normal, true, nextReport, touching);
    if (status != MeshGroundStepStatus::Advanced) return status;
    if (!touching) {
      const f64 angularSpeed = std::hypot(next.angularVelocity.x, next.angularVelocity.y, next.angularVelocity.z);
      const f64 angle = angularSpeed * h;
      if (!std::isfinite(angle) || angle > kPi) return MeshGroundStepStatus::Unresolved;
      const Vec3 axis = angularSpeed > 0.0 ? next.angularVelocity / angularSpeed : Vec3{0.0, 1.0, 0.0};
      MeshPlaneHit hit;
      const MeshSweepStatus sweep = mesh.sweepPlaneRotatingChecked({next.position, next.orientation}, axis, angle,
                                                                   settings.planeNormal, settings.planeOffset,
                                                                   next.linearVelocity * h, hit);
      if (sweep == MeshSweepStatus::Invalid) return MeshGroundStepStatus::Invalid;
      if (sweep == MeshSweepStatus::Indeterminate) return MeshGroundStepStatus::Unresolved;
      if (sweep == MeshSweepStatus::Hit) {
        if (!detail::advance(next, h * hit.time)) return MeshGroundStepStatus::Invalid;
        status = detail::settleMeshGround(mesh, next, settings, normal, true, nextReport, touching);
        if (status != MeshGroundStepStatus::Advanced) return status;
        if (!touching) return MeshGroundStepStatus::Unresolved;
        if (!detail::advance(next, h * (1.0 - hit.time))) return MeshGroundStepStatus::Invalid;
      } else if (!detail::advance(next, h)) {
        return MeshGroundStepStatus::Invalid;
      }
    } else if (!detail::advance(next, h)) {
      return MeshGroundStepStatus::Invalid;
    }
    // A substep can enter the skin without reaching the mathematical plane;
    // apply restitution on that first approach too, not one substep later.
    const bool newlyTouching = !touching;
    status = detail::settleMeshGround(mesh, next, settings, normal, newlyTouching, nextReport, touching);
    if (status != MeshGroundStepStatus::Advanced) return status;
    if (!touching) nextReport.supportCount = 0U;
  }
  body = next;
  report = nextReport;
  return MeshGroundStepStatus::Advanced;
}
}  // namespace kimia
