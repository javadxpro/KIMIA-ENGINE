#include <kimia/MeshBallSimulation.h>
#include <kimia/MathUtils.h>

#include <cmath>

namespace kimia {
namespace {
constexpr f64 kClearance = 1e-6;

MeshBallStepStatus segment(const TriangleCollisionMesh& mesh, RigidContactBody& body, RigidContactBody& ball,
                           f64 radius, f64 dt, const MeshBallSettings& settings, u32 depth,
                           MeshBallStepReport& report) {
  f64 remaining = dt;
  while (remaining > dt * 1e-12) {
    const f64 aSpeed = std::hypot(body.angularVelocity.x, body.angularVelocity.y, body.angularVelocity.z);
    const f64 bSpeed = std::hypot(ball.angularVelocity.x, ball.angularVelocity.y, ball.angularVelocity.z);
    if (!std::isfinite(aSpeed) || !std::isfinite(bSpeed)) return MeshBallStepStatus::Invalid;
    const bool needsSplit = aSpeed * remaining > kPi || bSpeed * remaining > kPi;
    MeshImpactStepResult result;
    MeshImpactStepStatus status = MeshImpactStepStatus::Indeterminate;
    if (!needsSplit) {
      status = advanceMeshSphereImpact(mesh, body, ball, radius, remaining, settings.restitution,
                                       settings.friction, result, settings.sweepIterations);
    }
    if (status == MeshImpactStepStatus::Invalid) return MeshBallStepStatus::Invalid;
    if (status == MeshImpactStepStatus::Indeterminate) {
      if (depth >= settings.maxSubdivisions) return MeshBallStepStatus::Unresolved;
      ++report.subdivisions;
      const f64 half = remaining * 0.5;
      const MeshBallStepStatus first = segment(mesh, body, ball, radius, half, settings, depth + 1U, report);
      if (first != MeshBallStepStatus::Advanced) return first;
      return segment(mesh, body, ball, radius, remaining - half, settings, depth + 1U, report);
    }
    if (status == MeshImpactStepStatus::UnresolvedContact) return MeshBallStepStatus::Unresolved;
    if (status == MeshImpactStepStatus::Advanced) return MeshBallStepStatus::Advanced;
    if (!std::isfinite(result.consumedSeconds) || result.consumedSeconds < 0.0 ||
        result.consumedSeconds > remaining) return MeshBallStepStatus::Invalid;
    if (++report.impacts > settings.maxImpacts) return MeshBallStepStatus::Unresolved;
    remaining -= result.consumedSeconds;
    // Separate by at most a micron per body in inverse-mass proportion.
    // This is positional contact slop, not a velocity change or attachment.
    const f64 invTotal = body.inverseMass + ball.inverseMass;
    if (!std::isfinite(invTotal) || invTotal <= 1e-12 || !isFinite(result.normal))
      return MeshBallStepStatus::Unresolved;
    body.position -= result.normal * (kClearance * body.inverseMass / invTotal);
    ball.position += result.normal * (kClearance * ball.inverseMass / invTotal);
    if (!isFinite(body.position) || !isFinite(ball.position)) return MeshBallStepStatus::Invalid;
  }
  return MeshBallStepStatus::Advanced;
}
}  // namespace

MeshBallStepStatus advanceMeshBall(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                    RigidContactBody& ball, f64 radius, f64 dt,
                                    const MeshBallSettings& settings, MeshBallStepReport& report) {
  if (&body == &ball || mesh.triangleCount() == 0U || !std::isfinite(dt) || dt <= 0.0 || dt > 1.0 / 30.0 ||
      !std::isfinite(radius) || radius <= 0.0 || !isFinite(settings.gravity) ||
      !std::isfinite(settings.restitution) || settings.restitution < 0.0 || settings.restitution > 1.0 ||
      !std::isfinite(settings.friction) || settings.friction < 0.0 || settings.maxImpacts == 0U ||
      settings.maxImpacts > 256U || settings.maxSubdivisions > 16U || settings.sweepIterations == 0U ||
      settings.sweepIterations > 4096U) return MeshBallStepStatus::Invalid;
  RigidContactBody nextBody = body, nextBall = ball;
  if (nextBody.inverseMass > 0.0) nextBody.linearVelocity += settings.gravity * dt;
  if (nextBall.inverseMass > 0.0) nextBall.linearVelocity += settings.gravity * dt;
  if (!isFinite(nextBody.linearVelocity) || !isFinite(nextBall.linearVelocity)) return MeshBallStepStatus::Invalid;
  MeshBallStepReport nextReport;
  const MeshBallStepStatus status = segment(mesh, nextBody, nextBall, radius, dt, settings, 0U, nextReport);
  if (status != MeshBallStepStatus::Advanced) return status;
  body = nextBody;
  ball = nextBall;
  report = nextReport;
  return MeshBallStepStatus::Advanced;
}
}  // namespace kimia
