#include <kimia/MeshImpactStep.h>
#include <kimia/MathUtils.h>

#include <algorithm>
#include <cmath>

namespace kimia {
namespace {

bool prepare(const RigidContactBody& body, f64 dt, RigidContactBody& out, Vec3& axis, f64& angle) {
  if (!isFinite(body.position) || !isFinite(body.linearVelocity) || !isFinite(body.angularVelocity) ||
      !isFinite(body.orientation) || !isFinite(body.inverseInertia) || !std::isfinite(body.inverseMass) ||
      body.inverseMass < 0.0 || body.inverseInertia.x < 0.0 || body.inverseInertia.y < 0.0 ||
      body.inverseInertia.z < 0.0) return false;
  const Quat& q = body.orientation;
  const f64 qLength = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  const f64 speed = std::hypot(body.angularVelocity.x, body.angularVelocity.y, body.angularVelocity.z);
  angle = speed * dt;
  if (!std::isfinite(qLength) || qLength < 1e-12 || !std::isfinite(speed) ||
      !std::isfinite(angle) || angle > kPi || !isFinite(body.linearVelocity * dt)) return false;
  axis = speed > 0.0 ? body.angularVelocity / speed : Vec3{0.0, 1.0, 0.0};
  out = body;
  out.orientation = {q.x / qLength, q.y / qLength, q.z / qLength, q.w / qLength};
  return true;
}

bool advance(RigidContactBody& body, const Vec3& axis, f64 angle, f64 dt, f64 fraction) {
  body.position += body.linearVelocity * (dt * fraction);
  body.orientation = (Quat::fromAxisAngle(axis, angle * fraction) * body.orientation).normalized();
  return isFinite(body.position) && isFinite(body.orientation);
}

bool validParameters(f64 dt, f64 restitution, f64 friction) {
  return std::isfinite(dt) && dt > 0.0 && std::isfinite(restitution) && restitution >= 0.0 &&
         restitution <= 1.0 && std::isfinite(friction) && friction >= 0.0;
}

}  // namespace

MeshImpactStepStatus advanceMeshSphereImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                             RigidContactBody& sphere, f64 radius, f64 dt,
                                             f64 restitution, f64 friction, MeshImpactStepResult& result,
                                             u32 maxIterations) {
  RigidContactBody nextBody, nextSphere;
  Vec3 bodyAxis, sphereAxis;
  f64 bodyAngle = 0.0, sphereAngle = 0.0;
  if (&body == &sphere || mesh.triangleCount() == 0U || !validParameters(dt, restitution, friction) ||
      !std::isfinite(radius) || !(radius > 0.0) || !std::isfinite(radius * radius) ||
      !prepare(body, dt, nextBody, bodyAxis, bodyAngle) ||
      !prepare(sphere, dt, nextSphere, sphereAxis, sphereAngle)) return MeshImpactStepStatus::Invalid;
  const TriangleMeshPose pose{nextBody.position, nextBody.orientation};
  SphereTriangleHit hit;
  const MeshSweepStatus status = mesh.sweepSphereRotating(pose, bodyAxis, bodyAngle, nextSphere.position,
                                                          radius, nextSphere.linearVelocity * dt,
                                                          nextBody.linearVelocity * dt, hit, maxIterations);
  if (status == MeshSweepStatus::Invalid) return MeshImpactStepStatus::Invalid;
  if (status == MeshSweepStatus::Indeterminate) return MeshImpactStepStatus::Indeterminate;
  const f64 fraction = status == MeshSweepStatus::Hit ? hit.time : 1.0;
  if (!advance(nextBody, bodyAxis, bodyAngle, dt, fraction) ||
      !advance(nextSphere, sphereAxis, sphereAngle, dt, fraction)) return MeshImpactStepStatus::Invalid;
  MeshImpactStepResult output;
  output.consumedSeconds = dt * fraction;
  if (status == MeshSweepStatus::Hit) {
    const f64 distance = std::hypot(nextSphere.position.x - hit.point.x,
                                    nextSphere.position.y - hit.point.y,
                                    nextSphere.position.z - hit.point.z);
    if (!std::isfinite(distance)) return MeshImpactStepStatus::Invalid;
    // An absolute slop alone can exceed a small sphere's entire radius.
    // Limit it to one millionth of the radius as well as 0.1 micrometre.
    const f64 overlapSlop = std::min(1e-7, radius * 1e-6);
    if (fraction == 0.0) {
      if (distance < radius - overlapSlop) return MeshImpactStepStatus::UnresolvedContact;
      // A time-zero tie picks one triangle, which can hide deeper penetration
      // into another. Use the nearest actual triangle at the initial pose;
      // the conservative rotating sweep may legitimately find only proximity.
      MeshSphereContact closest;
      const MeshSweepStatus overlap = mesh.closestSphereContactAtPose(
          {nextBody.position, nextBody.orientation}, nextSphere.position, radius, 0.0, closest);
      if (overlap == MeshSweepStatus::Invalid) return MeshImpactStepStatus::Invalid;
      if (overlap == MeshSweepStatus::Indeterminate) return MeshImpactStepStatus::Indeterminate;
      if (overlap == MeshSweepStatus::Hit && closest.signedGap < -overlapSlop)
        return MeshImpactStepStatus::UnresolvedContact;
    }
    const RigidImpactStatus impact = resolveRigidImpact(nextBody, nextSphere, hit.point, hit.normal,
                                                       restitution, friction, &output.impulse);
    if (impact == RigidImpactStatus::Invalid) return MeshImpactStepStatus::Invalid;
    if (impact != RigidImpactStatus::Applied) return MeshImpactStepStatus::UnresolvedContact;
    output.point = hit.point;
    output.normal = hit.normal;
  }
  body = nextBody;
  sphere = nextSphere;
  result = output;
  return status == MeshSweepStatus::Hit ? MeshImpactStepStatus::Impact : MeshImpactStepStatus::Advanced;
}


MeshImpactStepStatus advanceMeshAabbImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                           RigidContactBody& box, const Vec3& halfExtents, f64 dt,
                                           f64 restitution, f64 friction, MeshImpactStepResult& result,
                                           u32 maxIterations) {
  RigidContactBody nextBody, nextBox;
  Vec3 bodyAxis, boxAxis;
  f64 bodyAngle = 0.0, boxAngle = 0.0;
  if (&body == &box || mesh.triangleCount() == 0U || !validParameters(dt,restitution,friction) ||
      !isFinite(halfExtents) || halfExtents.x <= 0.0 || halfExtents.y <= 0.0 || halfExtents.z <= 0.0 ||
      box.angularVelocity.x != 0.0 || box.angularVelocity.y != 0.0 || box.angularVelocity.z != 0.0 ||
      box.inverseInertia.x != 0.0 || box.inverseInertia.y != 0.0 || box.inverseInertia.z != 0.0 ||
      box.orientation.x != 0.0 || box.orientation.y != 0.0 || box.orientation.z != 0.0 ||
      !prepare(body,dt,nextBody,bodyAxis,bodyAngle) || !prepare(box,dt,nextBox,boxAxis,boxAngle))
    return MeshImpactStepStatus::Invalid;
  MeshAabbHit hit;
  const MeshSweepStatus status = mesh.sweepAabbRotating({nextBody.position,nextBody.orientation}, bodyAxis, bodyAngle,
                                                        nextBox.position,halfExtents,nextBox.linearVelocity*dt,
                                                        nextBody.linearVelocity*dt,hit,maxIterations);
  if (status == MeshSweepStatus::Invalid) return MeshImpactStepStatus::Invalid;
  if (status == MeshSweepStatus::Indeterminate) return MeshImpactStepStatus::Indeterminate;
  const f64 fraction = status == MeshSweepStatus::Hit ? hit.time : 1.0;
  if (!advance(nextBody,bodyAxis,bodyAngle,dt,fraction) || !advance(nextBox,boxAxis,boxAngle,dt,fraction))
    return MeshImpactStepStatus::Invalid;
  MeshImpactStepResult output;
  output.consumedSeconds = dt*fraction;
  if (status == MeshSweepStatus::Hit) {
    if (fraction == 0.0) {
      // The first time-zero triangle need not be the deepest. Check all of
      // them before applying an impulse, including on the rotating path.
      // Scale the slop down for small or thin boxes; it is not a solver.
      const f64 slop = std::min(1e-7, std::min({halfExtents.x,halfExtents.y,halfExtents.z}) * 1e-6);
      MeshAabbHit deepest;
      const MeshSweepStatus overlap = mesh.deepestAabbContactAtPose(
          {nextBody.position,nextBody.orientation},nextBox.position,halfExtents,deepest);
      if (overlap == MeshSweepStatus::Invalid) return MeshImpactStepStatus::Invalid;
      if (overlap == MeshSweepStatus::Indeterminate) return MeshImpactStepStatus::Indeterminate;
      if (hit.penetration > slop || (overlap == MeshSweepStatus::Hit && deepest.penetration > slop))
        return MeshImpactStepStatus::UnresolvedContact;
    }
    const RigidImpactStatus impact = resolveRigidImpact(nextBody,nextBox,hit.point,hit.normal,restitution,friction,
                                                        &output.impulse);
    if (impact == RigidImpactStatus::Invalid) return MeshImpactStepStatus::Invalid;
    if (impact != RigidImpactStatus::Applied) return MeshImpactStepStatus::UnresolvedContact;
    output.point = hit.point;
    output.normal = hit.normal;
  }
  body = nextBody;
  box = nextBox;
  result = output;
  return status == MeshSweepStatus::Hit ? MeshImpactStepStatus::Impact : MeshImpactStepStatus::Advanced;
}

MeshImpactStepStatus advanceMeshPlaneImpact(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                            const Vec3& planeNormal, f64 planeOffset, f64 dt,
                                            f64 restitution, f64 friction, MeshImpactStepResult& result) {
  RigidContactBody nextBody;
  Vec3 axis;
  f64 angle = 0.0;
  if (mesh.triangleCount() == 0U || !validParameters(dt, restitution, friction) ||
      !prepare(body, dt, nextBody, axis, angle)) return MeshImpactStepStatus::Invalid;
  MeshPlaneHit hit;
  const TriangleMeshPose pose{nextBody.position, nextBody.orientation};
  const MeshSweepStatus status = mesh.sweepPlaneRotatingChecked(pose, axis, angle, planeNormal, planeOffset,
                                                                nextBody.linearVelocity * dt, hit);
  if (status == MeshSweepStatus::Invalid) return MeshImpactStepStatus::Invalid;
  if (status == MeshSweepStatus::Indeterminate) return MeshImpactStepStatus::Indeterminate;
  const f64 fraction = status == MeshSweepStatus::Hit ? hit.time : 1.0;
  if (!advance(nextBody, axis, angle, dt, fraction)) return MeshImpactStepStatus::Invalid;
  MeshImpactStepResult output;
  output.consumedSeconds = dt * fraction;
  if (status == MeshSweepStatus::Hit) {
    if (hit.initialDistance < -1e-7) return MeshImpactStepStatus::UnresolvedContact;
    RigidContactBody plane;
    const RigidImpactStatus impact = resolveRigidImpact(plane, nextBody, hit.point, hit.normal,
                                                       restitution, friction, &output.impulse);
    if (impact == RigidImpactStatus::Invalid) return MeshImpactStepStatus::Invalid;
    if (impact != RigidImpactStatus::Applied) return MeshImpactStepStatus::UnresolvedContact;
    output.point = hit.point;
    output.normal = hit.normal;
  }
  body = nextBody;
  result = output;
  return status == MeshSweepStatus::Hit ? MeshImpactStepStatus::Impact : MeshImpactStepStatus::Advanced;
}

}  // namespace kimia
