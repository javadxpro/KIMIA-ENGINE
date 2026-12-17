#include <kimia/RigidContact.h>

#include <algorithm>
#include <cmath>

namespace kimia {
namespace {

bool normalized(const Quat& q, Quat& out) {
  if (!isFinite(q)) return false;
  const f64 length = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  if (!std::isfinite(length) || length < 1e-12) return false;
  out = Quat{q.x / length, q.y / length, q.z / length, q.w / length};
  return true;
}

bool validBody(const RigidContactBody& body, Quat& rotation) {
  return isFinite(body.position) && isFinite(body.linearVelocity) && isFinite(body.angularVelocity) &&
         std::isfinite(body.inverseMass) && body.inverseMass >= 0.0 && isFinite(body.inverseInertia) &&
         body.inverseInertia.x >= 0.0 && body.inverseInertia.y >= 0.0 && body.inverseInertia.z >= 0.0 &&
         normalized(body.orientation, rotation);
}

Vec3 inverseInertia(const RigidContactBody& body, const Quat& rotation, const Vec3& vector) {
  const Vec3 local = rotation.conjugated().rotate(vector);
  return rotation.rotate({local.x * body.inverseInertia.x, local.y * body.inverseInertia.y,
                          local.z * body.inverseInertia.z});
}

f64 effectiveMass(const RigidContactBody& a, const RigidContactBody& b, const Quat& qa, const Quat& qb,
                  const Vec3& ra, const Vec3& rb, const Vec3& direction) {
  const Vec3 angularA = cross(inverseInertia(a, qa, cross(ra, direction)), ra);
  const Vec3 angularB = cross(inverseInertia(b, qb, cross(rb, direction)), rb);
  return a.inverseMass + b.inverseMass + dot(direction, angularA + angularB);
}

bool applyImpulse(RigidContactBody& a, RigidContactBody& b, const Quat& qa, const Quat& qb,
                  const Vec3& ra, const Vec3& rb, const Vec3& impulse) {
  a.linearVelocity -= impulse * a.inverseMass;
  b.linearVelocity += impulse * b.inverseMass;
  a.angularVelocity -= inverseInertia(a, qa, cross(ra, impulse));
  b.angularVelocity += inverseInertia(b, qb, cross(rb, impulse));
  return isFinite(a.linearVelocity) && isFinite(a.angularVelocity) &&
         isFinite(b.linearVelocity) && isFinite(b.angularVelocity);
}

Vec3 relativeVelocity(const RigidContactBody& a, const RigidContactBody& b, const Vec3& ra, const Vec3& rb) {
  return (b.linearVelocity + cross(b.angularVelocity, rb)) -
         (a.linearVelocity + cross(a.angularVelocity, ra));
}

}  // namespace

RigidImpactStatus resolveRigidImpact(RigidContactBody& a, RigidContactBody& b, const Vec3& point,
                                     const Vec3& normal, f64 restitution, f64 friction,
                                     RigidImpactResult* result) {
  Quat qa, qb;
  if (&a == &b || !validBody(a, qa) || !validBody(b, qb) || !isFinite(point) || !isFinite(normal) ||
      !std::isfinite(restitution) || restitution < 0.0 || restitution > 1.0 ||
      !std::isfinite(friction) || friction < 0.0) return RigidImpactStatus::Invalid;
  const f64 normalLength = std::hypot(normal.x, normal.y, normal.z);
  if (!std::isfinite(normalLength) || normalLength < 1e-12) return RigidImpactStatus::Invalid;
  const Vec3 n = normal / normalLength;
  const Vec3 ra = point - a.position;
  const Vec3 rb = point - b.position;
  if (!isFinite(ra) || !isFinite(rb)) return RigidImpactStatus::Invalid;
  const Vec3 relative = relativeVelocity(a, b, ra, rb);
  const f64 approach = dot(relative, n);
  if (!isFinite(relative) || !std::isfinite(approach)) return RigidImpactStatus::Invalid;
  if (approach >= 0.0) return RigidImpactStatus::Separating;
  const f64 denominator = effectiveMass(a, b, qa, qb, ra, rb, n);
  if (!std::isfinite(denominator) || denominator < 0.0) return RigidImpactStatus::Invalid;
  if (denominator <= 1e-12) return RigidImpactStatus::Immovable;
  const f64 impulseSize = -(1.0 + restitution) * approach / denominator;
  if (!std::isfinite(impulseSize)) return RigidImpactStatus::Invalid;

  // Work on copies: a numerical error must not leave half of an impact applied.
  RigidContactBody nextA = a, nextB = b;
  if (!applyImpulse(nextA, nextB, qa, qb, ra, rb, n * impulseSize)) return RigidImpactStatus::Invalid;
  Vec3 frictionImpulse{};
  if (friction > 0.0) {
    const Vec3 after = relativeVelocity(nextA, nextB, ra, rb);
    const Vec3 tangentVelocity = after - n * dot(after, n);
    const f64 speed = std::hypot(tangentVelocity.x, tangentVelocity.y, tangentVelocity.z);
    if (!isFinite(after) || !std::isfinite(speed)) return RigidImpactStatus::Invalid;
    if (speed > 1e-12) {
      const Vec3 tangent = tangentVelocity / speed;
      const f64 tangentDenominator = effectiveMass(nextA, nextB, qa, qb, ra, rb, tangent);
      const f64 limit = friction * impulseSize;
      if (!std::isfinite(tangentDenominator) || tangentDenominator < 0.0 || !std::isfinite(limit))
        return RigidImpactStatus::Invalid;
      if (tangentDenominator > 1e-12) {
        const f64 magnitude = std::min(speed / tangentDenominator, limit);
        frictionImpulse = tangent * -magnitude;
        if (!isFinite(frictionImpulse) || !applyImpulse(nextA, nextB, qa, qb, ra, rb, frictionImpulse))
          return RigidImpactStatus::Invalid;
      }
    }
  }
  a = nextA;
  b = nextB;
  if (result != nullptr) *result = RigidImpactResult{impulseSize, frictionImpulse};
  return RigidImpactStatus::Applied;
}

}  // namespace kimia
