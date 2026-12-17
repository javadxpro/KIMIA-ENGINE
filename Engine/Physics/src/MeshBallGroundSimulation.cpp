#include <kimia/MeshBallGroundSimulation.h>
#include <kimia/MathUtils.h>
#include "MeshGroundContactInternal.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace kimia {
namespace {
constexpr f64 kSkin = 1e-4;
constexpr f64 kClearance = 1e-6;
constexpr f64 kBounceThreshold = 0.5;

bool validBody(const RigidContactBody& b) {
  const Quat& q = b.orientation;
  const f64 qLength = std::hypot(std::hypot(q.x, q.y), std::hypot(q.z, q.w));
  return isFinite(b.position) && isFinite(b.linearVelocity) && isFinite(b.angularVelocity) &&
         isFinite(q) && std::isfinite(qLength) && qLength >= 1e-12 &&
         std::isfinite(b.inverseMass) && b.inverseMass > 0.0 && isFinite(b.inverseInertia) &&
         b.inverseInertia.x >= 0.0 && b.inverseInertia.y >= 0.0 && b.inverseInertia.z >= 0.0;
}

bool advance(RigidContactBody& body, f64 time) {
  const f64 speed = std::hypot(body.angularVelocity.x, body.angularVelocity.y, body.angularVelocity.z);
  const f64 angle = speed * time;
  if (!std::isfinite(angle) || angle > kPi) return false;
  const Vec3 axis = speed > 0.0 ? body.angularVelocity / speed : Vec3{0.0, 1.0, 0.0};
  body.position += body.linearVelocity * time;
  body.orientation = (Quat::fromAxisAngle(axis, angle) * body.orientation).normalized();
  return isFinite(body.position) && isFinite(body.orientation);
}

// Alternate single-point constraints for one translation-only dynamic box.
// This is deliberately bounded and approximate, like the existing mesh/ball
// support, rather than a full contact manifold.
MeshBallGroundStatus supportDynamicBox(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                        RigidContactBody& ball, f64 radius, MeshDynamicBox& dynamic,
                                        const MeshBallGroundSettings& settings, const Vec3& normal,
                                        f64 offset, f64 elapsed, bool bounce, MeshBallGroundReport& report,
                                        bool& boxTouching) {
  RigidContactBody& box = dynamic.body;
  const Vec3 half = dynamic.halfExtents;
  const f64 planeRadius = std::abs(normal.x)*half.x + std::abs(normal.y)*half.y + std::abs(normal.z)*half.z;
  const f64 distance = dot(normal,box.position) - offset - planeRadius;
  if (!std::isfinite(distance)) return MeshBallGroundStatus::Invalid;
  boxTouching = distance <= kSkin;
  if (boxTouching) {
    if (-distance > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
    report.maxPenetration = std::max(report.maxPenetration,-distance);
    if (distance < 0.0) box.position -= normal*distance;
    RigidContactBody plane;
    const f64 approach = dot(box.linearVelocity,normal);
    const bool impact = bounce && approach < -kBounceThreshold;
    const auto result = resolveRigidImpact(plane,box,box.position-normal*planeRadius,normal,
      impact ? dynamic.restitution : 0.0, dynamic.friction);
    if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
      return MeshBallGroundStatus::Invalid;
    if (impact && result == RigidImpactStatus::Applied) ++report.dynamicBoxGroundImpacts;
  }
  MeshAabbHit meshHit;
  auto meshStatus = mesh.sweepAabbAtPose({body.position,body.orientation},box.position,half,{}, {},meshHit);
  if (meshStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
  const bool overlapping = meshStatus == MeshSweepStatus::Hit;
  if (!overlapping) {
    meshStatus = mesh.sweepAabbAtPose({body.position,body.orientation},box.position,
                                       half+Vec3{kSkin,kSkin,kSkin}, {}, {},meshHit);
    if (meshStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
  }
  if (meshStatus == MeshSweepStatus::Hit) {
    if (overlapping && meshHit.penetration > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
    const Vec3 meshVelocity = body.linearVelocity + cross(body.angularVelocity,meshHit.point-body.position);
    const f64 approach = dot(box.linearVelocity-meshVelocity,meshHit.normal);
    if (!isFinite(meshVelocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
    const bool impact = bounce && approach < -kBounceThreshold;
    const auto result = resolveRigidImpact(body,box,meshHit.point,meshHit.normal,
      impact ? settings.ground.restitution*dynamic.restitution : 0.0, settings.ground.friction*dynamic.friction);
    if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
      return MeshBallGroundStatus::Invalid;
    if (impact && result == RigidImpactStatus::Applied) ++report.meshDynamicBoxImpacts;
    if (overlapping) {
      const f64 total = body.inverseMass + box.inverseMass;
      if (!std::isfinite(total) || total <= 1e-12) return MeshBallGroundStatus::Invalid;
      const f64 correction = meshHit.penetration+kClearance;
      body.position -= meshHit.normal*(correction*body.inverseMass/total);
      box.position += meshHit.normal*(correction*box.inverseMass/total);
      report.maxPenetration = std::max(report.maxPenetration,meshHit.penetration);
    }
  }
  SphereAabbHit sphereHit;
  const auto sphereStatus = sweepSphereAabb(ball.position,radius+kSkin,{},box.position,half,{},sphereHit);
  if (sphereStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
  if (sphereStatus == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
  if (sphereStatus == MeshSweepStatus::Hit) {
    const f64 penetration = std::max(0.0,sphereHit.penetration-kSkin);
    if (penetration > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
    const Vec3 ballVelocity = ball.linearVelocity + cross(ball.angularVelocity,sphereHit.point-ball.position);
    const f64 approach = dot(ballVelocity-box.linearVelocity,sphereHit.normal);
    if (!isFinite(ballVelocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
    const bool impact = bounce && approach < -kBounceThreshold;
    const auto result = resolveRigidImpact(box,ball,sphereHit.point,sphereHit.normal,
      impact ? settings.ballRestitution*dynamic.restitution : 0.0, settings.ballFriction*dynamic.friction);
    if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
      return MeshBallGroundStatus::Invalid;
    if (impact && result == RigidImpactStatus::Applied) ++report.ballDynamicBoxImpacts;
    const f64 correction = sphereHit.penetration-kSkin+kClearance;
    if (correction > 0.0) {
      const f64 total = ball.inverseMass + box.inverseMass;
      if (!std::isfinite(total) || total <= 1e-12) return MeshBallGroundStatus::Invalid;
      box.position -= sphereHit.normal*(correction*box.inverseMass/total);
      ball.position += sphereHit.normal*(correction*ball.inverseMass/total);
      report.maxPenetration = std::max(report.maxPenetration,penetration);
    }
  }
  for (const MeshKinematicObstacle& obstacle : settings.obstacles) {
    const Vec3 center = obstacle.center+obstacle.velocity*elapsed;
    AabbAabbHit boxHit;
    const auto status = sweepAabbAabb(box.position,half+Vec3{kSkin,kSkin,kSkin},{},
                                       center,obstacle.halfExtents,{},boxHit);
    if (status == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
    if (status == MeshSweepStatus::Hit) {
      const f64 penetration = std::max(0.0,boxHit.penetration-kSkin);
      if (penetration > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
      RigidContactBody fixed;
      fixed.position = center; fixed.linearVelocity = obstacle.velocity;
      const f64 approach = dot(fixed.linearVelocity-box.linearVelocity,boxHit.normal);
      if (!std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
      const bool impact = bounce && approach < -kBounceThreshold;
      const auto result = resolveRigidImpact(box,fixed,boxHit.point,boxHit.normal,
        impact ? dynamic.restitution*obstacle.restitution : 0.0, dynamic.friction*obstacle.friction);
      if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
        return MeshBallGroundStatus::Invalid;
      if (impact && result == RigidImpactStatus::Applied) ++report.dynamicBoxObstacleImpacts;
      const f64 correction = boxHit.penetration-kSkin+kClearance;
      if (correction > 0.0) {
        box.position -= boxHit.normal*correction;
        report.maxPenetration = std::max(report.maxPenetration,penetration);
      }
    }
  }
  if (!isFinite(body.position) || !isFinite(ball.position) || !isFinite(box.position)) return MeshBallGroundStatus::Invalid;
  return MeshBallGroundStatus::Advanced;
}

MeshBallGroundStatus supports(const TriangleCollisionMesh& mesh, RigidContactBody& body, RigidContactBody& ball,
                              f64 radius, const MeshBallGroundSettings& settings, const Vec3& normal,
                              f64 offset, f64 elapsed, bool bounce, MeshBallGroundReport& report,
                              bool& meshTouching, bool& ballTouching, MeshDynamicBox* dynamic,
                              bool& boxTouching) {
  for (u32 pass = 0U; pass < settings.supportPasses; ++pass) {
    MeshGroundStepReport groundReport;
    const MeshGroundStepStatus status = detail::settleMeshGround(mesh, body, settings.ground, normal,
                                                                 bounce && pass == 0U, groundReport, meshTouching);
    if (status == MeshGroundStepStatus::Invalid) return MeshBallGroundStatus::Invalid;
    if (status == MeshGroundStepStatus::Unresolved) return MeshBallGroundStatus::Unresolved;
    report.meshGroundImpacts += groundReport.impactCount;
    report.meshSupports = groundReport.supportCount;
    report.maxPenetration = std::max(report.maxPenetration, groundReport.maxPenetration);
    f64 distance = dot(normal, ball.position) - offset - radius;
    if (!std::isfinite(distance)) return MeshBallGroundStatus::Invalid;
    ballTouching = distance <= kSkin;
    if (ballTouching) {
      if (-distance > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
      report.maxPenetration = std::max(report.maxPenetration, -distance);
      if (distance < 0.0) {
        ball.position -= normal * distance;
        if (!isFinite(ball.position)) return MeshBallGroundStatus::Invalid;
      }
      const Vec3 point = ball.position - normal * radius;
      const Vec3 contactVelocity = ball.linearVelocity + cross(ball.angularVelocity, point - ball.position);
      const f64 approach = dot(contactVelocity, normal);
      if (!isFinite(contactVelocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
      const bool impact = bounce && pass == 0U && approach < -kBounceThreshold;
      RigidContactBody plane;
      const RigidImpactStatus result = resolveRigidImpact(plane, ball, point, normal,
                                                          impact ? settings.ballRestitution : 0.0,
                                                          settings.ballFriction);
      if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
        return MeshBallGroundStatus::Invalid;
      if (impact && result == RigidImpactStatus::Applied) ++report.ballGroundImpacts;
    }
    MeshSphereContact sphereContact;
    const MeshSweepStatus sphereStatus = mesh.closestSphereContactAtPose({body.position, body.orientation},
                                                                          ball.position, radius, kSkin, sphereContact);
    if (sphereStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
    if (sphereStatus == MeshSweepStatus::Hit) {
      // A shallow existing contact can be supported; a deep initial overlap
      // has an ambiguous side and must never be silently projected through.
      if (sphereContact.signedGap + radius <= 1e-12 ||
          sphereContact.signedGap < -std::min(settings.ground.maxCorrection, kSkin))
        return MeshBallGroundStatus::Unresolved;
      report.maxPenetration = std::max(report.maxPenetration, -sphereContact.signedGap);
      const Vec3 va = body.linearVelocity + cross(body.angularVelocity, sphereContact.point - body.position);
      const Vec3 vb = ball.linearVelocity + cross(ball.angularVelocity, sphereContact.point - ball.position);
      const f64 approach = dot(vb - va, sphereContact.normal);
      if (!isFinite(va) || !isFinite(vb) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
      const bool impact = bounce && pass == 0U && approach < -kBounceThreshold;
      const RigidImpactStatus result = resolveRigidImpact(body, ball, sphereContact.point, sphereContact.normal,
                                                          impact ? settings.meshBallRestitution : 0.0,
                                                          settings.meshBallFriction);
      if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
        return MeshBallGroundStatus::Invalid;
      if (impact && result == RigidImpactStatus::Applied) ++report.meshBallImpacts;
      if (sphereContact.signedGap < kClearance) {
        const f64 invTotal = body.inverseMass + ball.inverseMass;
        const f64 correction = kClearance - sphereContact.signedGap;
        if (!std::isfinite(invTotal) || invTotal <= 1e-12 || !std::isfinite(correction))
          return MeshBallGroundStatus::Invalid;
        body.position -= sphereContact.normal * (correction * body.inverseMass / invTotal);
        ball.position += sphereContact.normal * (correction * ball.inverseMass / invTotal);
        if (!isFinite(body.position) || !isFinite(ball.position)) return MeshBallGroundStatus::Invalid;
      }
    }
    for (const MeshKinematicObstacle& obstacle : settings.obstacles) {
      const Vec3 center = obstacle.center + obstacle.velocity * elapsed;
      if (!isFinite(center)) return MeshBallGroundStatus::Invalid;
      MeshAabbHit boxContact;
      MeshSweepStatus boxStatus = mesh.sweepAabbAtPose({body.position,body.orientation},center,
                                                       obstacle.halfExtents,{}, {},boxContact);
      if (boxStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
      const bool overlapping = boxStatus == MeshSweepStatus::Hit;
      if (!overlapping) {
        const Vec3 expanded = obstacle.halfExtents + Vec3{kSkin,kSkin,kSkin};
        boxStatus = mesh.sweepAabbAtPose({body.position,body.orientation},center,expanded,{}, {},boxContact);
        if (boxStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
      }
      if (boxStatus == MeshSweepStatus::Hit) {
        if (overlapping && boxContact.penetration > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
        const Vec3 velocity = body.linearVelocity + cross(body.angularVelocity,boxContact.point-body.position);
        const f64 approach = dot(obstacle.velocity-velocity,boxContact.normal);
        if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const bool impact = bounce && pass == 0U && approach < -kBounceThreshold;
        RigidContactBody box;
        box.position = center;
        box.linearVelocity = obstacle.velocity;
        const RigidImpactStatus result = resolveRigidImpact(body,box,boxContact.point,boxContact.normal,
          impact ? settings.ground.restitution*obstacle.restitution : 0.0, settings.ground.friction*obstacle.friction);
        if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
          return MeshBallGroundStatus::Invalid;
        if (impact && result == RigidImpactStatus::Applied) ++report.meshObstacleImpacts;
        if (overlapping) {
          report.maxPenetration = std::max(report.maxPenetration,boxContact.penetration);
          body.position -= boxContact.normal*(boxContact.penetration+kClearance);
          if (!isFinite(body.position)) return MeshBallGroundStatus::Invalid;
        }
      }
      if (obstacle.ballCollision) {
        SphereAabbHit sphereBox;
        const MeshSweepStatus sphereBoxStatus = sweepSphereAabb(ball.position,radius+kSkin,{},center,
                                                                 obstacle.halfExtents,{},sphereBox);
        if (sphereBoxStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (sphereBoxStatus == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
        if (sphereBoxStatus == MeshSweepStatus::Hit) {
          const f64 penetration = std::max(0.0,sphereBox.penetration-kSkin);
          if (penetration > settings.ground.maxCorrection) return MeshBallGroundStatus::Unresolved;
          const Vec3 velocity = ball.linearVelocity + cross(ball.angularVelocity,sphereBox.point-ball.position);
          const f64 approach = dot(velocity-obstacle.velocity,sphereBox.normal);
          if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
          const bool impact = bounce && pass == 0U && approach < -kBounceThreshold;
          RigidContactBody box;
          box.position = center;
          box.linearVelocity = obstacle.velocity;
          const RigidImpactStatus result = resolveRigidImpact(box,ball,sphereBox.point,sphereBox.normal,
            impact ? settings.ballRestitution*obstacle.restitution : 0.0, settings.ballFriction*obstacle.friction);
          if (result == RigidImpactStatus::Invalid || result == RigidImpactStatus::Immovable)
            return MeshBallGroundStatus::Invalid;
          if (impact && result == RigidImpactStatus::Applied) ++report.ballObstacleImpacts;
          const f64 correction = sphereBox.penetration-kSkin+kClearance;
          if (correction > 0.0) {
            report.maxPenetration = std::max(report.maxPenetration,penetration);
            ball.position += sphereBox.normal*correction;
            if (!isFinite(ball.position)) return MeshBallGroundStatus::Invalid;
          }
        }
      }
    }
    if (dynamic != nullptr) {
      const auto boxStatus = supportDynamicBox(mesh,body,ball,radius,*dynamic,settings,normal,offset,
                                                elapsed,bounce && pass == 0U,report,boxTouching);
      if (boxStatus != MeshBallGroundStatus::Advanced) return boxStatus;
    }
  }
  // A later obstacle/contact correction can undo an earlier ground solve in
  // the same pass. Do not publish a state that remains deeply through the
  // ground simply because the bounded alternating iteration has finished.
  constexpr f64 roundingTolerance = 1e-9;
  const f64 allowed = std::min(kSkin, settings.ground.maxCorrection) + roundingTolerance;
  const f64 ballGap = dot(normal, ball.position) - offset - radius;
  if (!std::isfinite(ballGap)) return MeshBallGroundStatus::Invalid;
  if (ballGap < -allowed) return MeshBallGroundStatus::Unresolved;
  MeshPlaneHit meshGround;
  const MeshSweepStatus meshGroundStatus = mesh.sweepPlaneAtPoseChecked({body.position,body.orientation},
      settings.ground.planeNormal,settings.ground.planeOffset,{},meshGround);
  if (meshGroundStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
  if (meshGroundStatus == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
  if (meshGroundStatus == MeshSweepStatus::Hit && meshGround.initialDistance < -allowed)
    return MeshBallGroundStatus::Unresolved;
  if (dynamic != nullptr) {
    const Vec3 half = dynamic->halfExtents;
    const f64 extent = std::abs(normal.x)*half.x + std::abs(normal.y)*half.y + std::abs(normal.z)*half.z;
    const f64 boxGap = dot(normal,dynamic->body.position) - offset - extent;
    if (!std::isfinite(boxGap)) return MeshBallGroundStatus::Invalid;
    if (boxGap < -allowed) return MeshBallGroundStatus::Unresolved;
    // Earlier single-point support can be undone by later corrections or
    // rotation. Check every triangle, not merely the first time-zero hit.
    MeshAabbHit meshBox;
    const auto status = mesh.deepestAabbContactAtPose({body.position,body.orientation},
                                                       dynamic->body.position,half,meshBox);
    if (status == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
    if (status == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
    if (status == MeshSweepStatus::Hit && meshBox.penetration > allowed)
      return MeshBallGroundStatus::Unresolved;
  }
  // The last sequential correction may have pushed the sphere back into an
  // earlier obstacle. Reject residual penetration beyond the permitted skin.
  for (const MeshKinematicObstacle& obstacle : settings.obstacles) {
    if (!obstacle.ballCollision) continue;
    const Vec3 center = obstacle.center + obstacle.velocity * elapsed;
    if (!isFinite(center)) return MeshBallGroundStatus::Invalid;
    SphereAabbHit hit;
    const auto status = sweepSphereAabb(ball.position,radius,{},center,obstacle.halfExtents,{},hit);
    if (status == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
    if (status == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
    if (status == MeshSweepStatus::Hit && hit.penetration > allowed)
      return MeshBallGroundStatus::Unresolved;
  }
  return MeshBallGroundStatus::Advanced;
}
}  // namespace

MeshBallGroundStatus advanceMeshBallGround(const TriangleCollisionMesh& mesh, RigidContactBody& body,
                                            RigidContactBody& ball, f64 radius, f64 dt,
                                            const MeshBallGroundSettings& settings,
                                            MeshBallGroundReport& report, MeshDynamicBox* dynamicBox) {
  const MeshGroundSettings& g = settings.ground;
  const f64 normalLength = std::hypot(g.planeNormal.x, g.planeNormal.y, g.planeNormal.z);
  const auto materialValid = [](f64 restitution, f64 friction) {
    return std::isfinite(restitution) && restitution >= 0.0 && restitution <= 1.0 &&
           std::isfinite(friction) && friction >= 0.0;
  };
  if (&body == &ball || mesh.triangleCount() == 0U || !validBody(body) || !validBody(ball) ||
      !std::isfinite(dt) || dt <= 0.0 || dt > 1.0 / 30.0 || !std::isfinite(radius) || radius <= 0.0 ||
      !std::isfinite(radius * radius) || !isFinite(g.gravity) || !isFinite(g.planeNormal) ||
      !std::isfinite(normalLength) || normalLength < 1e-12 || !std::isfinite(g.planeOffset) ||
      !materialValid(g.restitution, g.friction) || !materialValid(settings.ballRestitution, settings.ballFriction) ||
      !materialValid(settings.meshBallRestitution, settings.meshBallFriction) ||
      g.substeps == 0U || g.substeps > 32U || g.contactIterations == 0U || g.contactIterations > 64U ||
      !std::isfinite(g.maxCorrection) || g.maxCorrection < 0.0 || settings.supportPasses == 0U ||
      settings.supportPasses > 32U || settings.maxEvents == 0U || settings.maxEvents > 256U ||
      settings.maxSubdivisions > 16U || settings.maxSegments == 0U || settings.maxSegments > 4096U ||
      settings.sweepIterations == 0U || settings.sweepIterations > 4096U || settings.obstacles.size() > 128U)
    return MeshBallGroundStatus::Invalid;
  for (const MeshKinematicObstacle& obstacle : settings.obstacles) {
    if (!isFinite(obstacle.center) || !isFinite(obstacle.velocity) || !isFinite(obstacle.halfExtents) || obstacle.halfExtents.x <= 0.0 ||
        obstacle.halfExtents.y <= 0.0 || obstacle.halfExtents.z <= 0.0 ||
        !materialValid(obstacle.restitution,obstacle.friction)) return MeshBallGroundStatus::Invalid;
  }
  if (dynamicBox != nullptr) {
    const RigidContactBody& box = dynamicBox->body;
    const Vec3 half = dynamicBox->halfExtents;
    if (&body == &box || &ball == &box || !validBody(box) || !isFinite(half) ||
        half.x <= 0.0 || half.y <= 0.0 || half.z <= 0.0 ||
        box.angularVelocity.x != 0.0 || box.angularVelocity.y != 0.0 || box.angularVelocity.z != 0.0 ||
        box.inverseInertia.x != 0.0 || box.inverseInertia.y != 0.0 || box.inverseInertia.z != 0.0 ||
        box.orientation.x != 0.0 || box.orientation.y != 0.0 || box.orientation.z != 0.0 ||
        !materialValid(dynamicBox->restitution,dynamicBox->friction)) return MeshBallGroundStatus::Invalid;
  }
  const Vec3 normal = g.planeNormal / normalLength;
  const f64 offset = g.planeOffset / normalLength;
  if (!isFinite(normal) || !std::isfinite(offset)) return MeshBallGroundStatus::Invalid;
  RigidContactBody a = body, b = ball;
  MeshDynamicBox boxCopy;
  if (dynamicBox != nullptr) boxCopy = *dynamicBox;
  MeshDynamicBox* dynamic = dynamicBox != nullptr ? &boxCopy : nullptr;
  a.orientation = a.orientation.normalized();
  b.orientation = b.orientation.normalized();
  MeshBallGroundReport out;
  const f64 h = dt / static_cast<f64>(g.substeps);
  u32 events = 0U;
  u32 segments = 0U;
  f64 elapsed = 0.0;
  for (u32 substep = 0U; substep < g.substeps; ++substep) {
    a.linearVelocity += g.gravity * h;
    b.linearVelocity += g.gravity * h;
    if (dynamic != nullptr) dynamic->body.linearVelocity += g.gravity * h;
    if (dynamic != nullptr && !isFinite(dynamic->body.linearVelocity)) return MeshBallGroundStatus::Invalid;
    if (!isFinite(a.linearVelocity) || !isFinite(b.linearVelocity)) return MeshBallGroundStatus::Invalid;
    f64 remaining = h;
    while (remaining > h * 1e-12) {
      if (++segments > settings.maxSegments) return MeshBallGroundStatus::Unresolved;
      bool meshTouching = false, ballTouching = false, boxTouching = false;
      MeshBallGroundStatus state = supports(mesh, a, b, radius, settings, normal, offset, elapsed, true, out,
                                            meshTouching, ballTouching, dynamic, boxTouching);
      if (state != MeshBallGroundStatus::Advanced) return state;
      const f64 angularSpeed = std::hypot(a.angularVelocity.x, a.angularVelocity.y, a.angularVelocity.z);
      const f64 ballSpeed = std::hypot(b.angularVelocity.x, b.angularVelocity.y, b.angularVelocity.z);
      if (!std::isfinite(angularSpeed) || !std::isfinite(ballSpeed)) return MeshBallGroundStatus::Invalid;
      const Vec3 axis = angularSpeed > 0.0 ? a.angularVelocity / angularSpeed : Vec3{0.0, 1.0, 0.0};
      const TriangleMeshPose pose{a.position, a.orientation};
      SphereTriangleHit ballHit;
      MeshAabbHit meshBoxHit;
      SphereAabbHit ballBoxHit;
      MeshAabbHit meshDynamicHit;
      SphereAabbHit ballDynamicHit;
      AabbAabbHit dynamicObstacleHit;
      bool meshDynamicFound = false, ballDynamicFound = false, dynamicObstacleFound = false;
      usize dynamicObstacleIndex = 0U;
      usize meshBoxIndex = 0U, ballBoxIndex = 0U;
      bool meshBoxFound = false, ballBoxFound = false;
      f64 interval = remaining;
      MeshSweepStatus sphereSweep = MeshSweepStatus::Indeterminate;
      for (u32 depth = 0U;; ++depth) {
        const f64 angle = angularSpeed * interval;
        if (!std::isfinite(angle) || !std::isfinite(ballSpeed * interval)) return MeshBallGroundStatus::Invalid;
        bool uncertain = true;
        if (angle <= kPi && ballSpeed * interval <= kPi) {
          sphereSweep = mesh.sweepSphereRotating(pose, axis, angle, b.position, radius,
                                                  b.linearVelocity * interval, a.linearVelocity * interval,
                                                  ballHit, settings.sweepIterations);
          if (sphereSweep == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
          uncertain = sphereSweep == MeshSweepStatus::Indeterminate;
          meshBoxFound = false;
          ballBoxFound = false;
          for (usize i = 0U; i < settings.obstacles.size(); ++i) {
            const MeshKinematicObstacle& obstacle = settings.obstacles[i];
            const Vec3 center = obstacle.center + obstacle.velocity * elapsed;
            const Vec3 delta = obstacle.velocity * interval;
            if (!isFinite(center) || !isFinite(delta)) return MeshBallGroundStatus::Invalid;
            MeshAabbHit candidate;
            MeshAabbHit proximity;
            const Vec3 expanded = obstacle.halfExtents + Vec3{kSkin,kSkin,kSkin};
            const MeshSweepStatus nearStatus = mesh.sweepAabbAtPose(pose,center,expanded,{}, {},proximity);
            if (nearStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            const Vec3 shrink{std::min(kSkin, obstacle.halfExtents.x*0.5),
                              std::min(kSkin, obstacle.halfExtents.y*0.5),
                              std::min(kSkin, obstacle.halfExtents.z*0.5)};
            const Vec3 sweepHalf = nearStatus == MeshSweepStatus::Hit ? obstacle.halfExtents-shrink : obstacle.halfExtents;
            const MeshSweepStatus meshStatus = mesh.sweepAabbRotating(pose,axis,angle,center,
              sweepHalf,delta,a.linearVelocity*interval,candidate,settings.sweepIterations);
            if (meshStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            if (meshStatus == MeshSweepStatus::Indeterminate) uncertain = true;
            if (meshStatus == MeshSweepStatus::Hit && (!meshBoxFound || candidate.time < meshBoxHit.time)) {
              meshBoxFound = true; meshBoxHit = candidate; meshBoxIndex = i;
            }
            if (obstacle.ballCollision) {
              // For a convex fixed-or-translating AABB, a center outside the
              // box and moving tangent to or away from its closest point
              // cannot approach it on this linear interval. Check already-
              // supported contacts before sweep to avoid t=0 rediscovery and
              // conservative-advancement stalls on long tangential motion.
              SphereAabbHit nearBall;
              const auto nearBallStatus = sweepSphereAabb(b.position,radius+kSkin,{},center,
                                                           obstacle.halfExtents,{},nearBall);
              if (nearBallStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
              if (nearBallStatus == MeshSweepStatus::Indeterminate) uncertain = true;
              bool supportedSeparating = false;
              if (nearBallStatus == MeshSweepStatus::Hit) {
                const Vec3 relativeCenter = b.position - center;
                const Vec3 relativeVelocity = b.linearVelocity - obstacle.velocity;
                const f64 separationSpeed = dot(relativeVelocity,nearBall.normal);
                if (!isFinite(relativeCenter) || !isFinite(relativeVelocity) || !std::isfinite(separationSpeed))
                  return MeshBallGroundStatus::Invalid;
                const Vec3 half = obstacle.halfExtents;
                const bool centerOutside = std::abs(relativeCenter.x) > half.x ||
                                           std::abs(relativeCenter.y) > half.y ||
                                           std::abs(relativeCenter.z) > half.z;
                const f64 allowed = std::min(kSkin,g.maxCorrection) + 1e-9;
                const f64 penetration = std::max(0.0,nearBall.penetration-kSkin);
                supportedSeparating = centerOutside && penetration <= allowed && separationSpeed >= 0.0;
              }
              if (!supportedSeparating) {
                SphereAabbHit candidateBall;
                const MeshSweepStatus ballStatus = sweepSphereAabb(b.position,radius,b.linearVelocity*interval,
                  center,obstacle.halfExtents,delta,candidateBall,settings.sweepIterations);
                if (ballStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
                if (ballStatus == MeshSweepStatus::Indeterminate) uncertain = true;
                if (ballStatus == MeshSweepStatus::Hit && (!ballBoxFound || candidateBall.time < ballBoxHit.time)) {
                  ballBoxFound = true; ballBoxHit = candidateBall; ballBoxIndex = i;
                }
              }
            }
          }
          if (dynamic != nullptr) {
            const RigidContactBody& box = dynamic->body;
            const Vec3 half = dynamic->halfExtents;
            const Vec3 shrink{std::min(kSkin,half.x*0.5),std::min(kSkin,half.y*0.5),std::min(kSkin,half.z*0.5)};
            const Vec3 boxDelta = box.linearVelocity*interval;
            if (!isFinite(boxDelta)) return MeshBallGroundStatus::Invalid;
            MeshAabbHit proximity;
            const auto nearMesh = mesh.sweepAabbAtPose(pose,box.position,half+Vec3{kSkin,kSkin,kSkin}, {}, {},proximity);
            if (nearMesh == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            const auto meshStatus = mesh.sweepAabbRotating(pose,axis,angle,box.position,
              nearMesh == MeshSweepStatus::Hit ? half-shrink : half,boxDelta,a.linearVelocity*interval,
              meshDynamicHit,settings.sweepIterations);
            if (meshStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            if (meshStatus == MeshSweepStatus::Indeterminate) uncertain = true;
            meshDynamicFound = meshStatus == MeshSweepStatus::Hit;
            SphereAabbHit nearBallHit;
            const auto nearBall = sweepSphereAabb(b.position,radius+kSkin,{},box.position,half,{},nearBallHit);
            if (nearBall == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            if (nearBall == MeshSweepStatus::Indeterminate) uncertain = true;
            const f64 sweepRadius = nearBall == MeshSweepStatus::Hit ? radius-std::min(kSkin,radius*0.5) : radius;
            const auto ballStatus = sweepSphereAabb(b.position,sweepRadius,b.linearVelocity*interval,
                                                     box.position,half,boxDelta,ballDynamicHit,settings.sweepIterations);
            if (ballStatus == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
            if (ballStatus == MeshSweepStatus::Indeterminate) uncertain = true;
            ballDynamicFound = ballStatus == MeshSweepStatus::Hit;
            dynamicObstacleFound = false;
            for (usize i=0U; i<settings.obstacles.size(); ++i) {
              const auto& obstacle = settings.obstacles[i];
              const Vec3 center = obstacle.center + obstacle.velocity*elapsed;
              AabbAabbHit nearHit;
              const auto nearBox = sweepAabbAabb(box.position,half+Vec3{kSkin,kSkin,kSkin},{},
                                                  center,obstacle.halfExtents,{},nearHit);
              if (nearBox == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
              AabbAabbHit candidate;
              const auto status = sweepAabbAabb(box.position,nearBox == MeshSweepStatus::Hit ? half-shrink : half,
                boxDelta,center,obstacle.halfExtents,obstacle.velocity*interval,candidate);
              if (status == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
              if (status == MeshSweepStatus::Hit && (!dynamicObstacleFound || candidate.time < dynamicObstacleHit.time)) {
                dynamicObstacleHit = candidate; dynamicObstacleIndex = i; dynamicObstacleFound = true;
              }
            }
          }
          if (!uncertain) break;
        }
        if (depth >= settings.maxSubdivisions) return MeshBallGroundStatus::Unresolved;
        interval *= 0.5;
        ++out.subdivisions;
      }
      const f64 angle = angularSpeed * interval;
      f64 fraction = 1.0;
      enum class Event { None, MeshBall, MeshGround, BallGround, MeshBox, BallBox, MeshDynamic, BallDynamic, DynamicGround, DynamicObstacle } event = Event::None;
      if (sphereSweep == MeshSweepStatus::Hit) { fraction = ballHit.time; event = Event::MeshBall; }
      if (meshBoxFound && meshBoxHit.time < fraction) { fraction = meshBoxHit.time; event = Event::MeshBox; }
      if (ballBoxFound && ballBoxHit.time < fraction) { fraction = ballBoxHit.time; event = Event::BallBox; }
      if (meshDynamicFound && meshDynamicHit.time < fraction) { fraction = meshDynamicHit.time; event = Event::MeshDynamic; }
      if (ballDynamicFound && ballDynamicHit.time < fraction) { fraction = ballDynamicHit.time; event = Event::BallDynamic; }
      if (dynamicObstacleFound && dynamicObstacleHit.time < fraction) { fraction = dynamicObstacleHit.time; event = Event::DynamicObstacle; }
      if (dynamic != nullptr) {
        const Vec3 half = dynamic->halfExtents;
        const f64 extent = std::abs(normal.x)*half.x + std::abs(normal.y)*half.y + std::abs(normal.z)*half.z;
        const f64 gap = dot(normal,dynamic->body.position)-offset-extent+(boxTouching ? kSkin : 0.0);
        const f64 movement = dot(normal,dynamic->body.linearVelocity*interval);
        if (!std::isfinite(gap) || !std::isfinite(movement)) return MeshBallGroundStatus::Invalid;
        if (movement < 0.0 && gap + movement <= 0.0) {
          const f64 time = gap / -movement;
          if (time < fraction) { fraction = time; event = Event::DynamicGround; }
        }
      }
      // When already touching, sweep a plane one skin below the real one.
      // Starting exactly on the real plane would always return t=0 and mask a
      // later arc crossing; the lowered plane bounds missed penetration instead.
      const f64 sweepOffset = g.planeOffset - (meshTouching ? normalLength * kSkin : 0.0);
      if (!std::isfinite(sweepOffset)) return MeshBallGroundStatus::Invalid;
      MeshPlaneHit hit;
      const MeshSweepStatus planeSweep = mesh.sweepPlaneRotatingChecked(pose, axis, angle, g.planeNormal,
                                                                        sweepOffset, a.linearVelocity * interval, hit);
      if (planeSweep == MeshSweepStatus::Invalid) return MeshBallGroundStatus::Invalid;
      if (planeSweep == MeshSweepStatus::Indeterminate) return MeshBallGroundStatus::Unresolved;
      if (planeSweep == MeshSweepStatus::Hit && hit.time < fraction) {
        fraction = hit.time; event = Event::MeshGround;
      }
      const f64 groundDistance = dot(normal, b.position) - offset - radius + (ballTouching ? kSkin : 0.0);
      const f64 change = dot(normal, b.linearVelocity * interval);
      if (!std::isfinite(groundDistance) || !std::isfinite(change)) return MeshBallGroundStatus::Invalid;
      if (change < 0.0 && groundDistance + change <= 0.0) {
        const f64 time = groundDistance / -change;
        if (time < fraction) { fraction = time; event = Event::BallGround; }
      }
      if (!std::isfinite(fraction) || fraction < 0.0 || fraction > 1.0) return MeshBallGroundStatus::Invalid;
      const f64 consumed = interval * fraction;
      if (!advance(a, consumed) || !advance(b, consumed)) return MeshBallGroundStatus::Invalid;
      if (dynamic != nullptr && !advance(dynamic->body,consumed)) return MeshBallGroundStatus::Invalid;
      remaining = std::max(0.0, remaining - consumed);
      elapsed += consumed;
      if (event != Event::None && ++events > settings.maxEvents) return MeshBallGroundStatus::Unresolved;
      if (event == Event::MeshBall) {
        const f64 distance = (b.position - ballHit.point).length();
        if (!std::isfinite(distance)) return MeshBallGroundStatus::Invalid;
        if (fraction == 0.0 && distance < radius - 1e-7) return MeshBallGroundStatus::Unresolved;
        const RigidImpactStatus impact = resolveRigidImpact(a, b, ballHit.point, ballHit.normal,
                                                            settings.meshBallRestitution, settings.meshBallFriction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.meshBallImpacts;
        const f64 invTotal = a.inverseMass + b.inverseMass;
        if (!std::isfinite(invTotal) || invTotal <= 1e-12) return MeshBallGroundStatus::Invalid;
        a.position -= ballHit.normal * (kClearance * a.inverseMass / invTotal);
        b.position += ballHit.normal * (kClearance * b.inverseMass / invTotal);
      } else if (event == Event::MeshBox) {
        const MeshKinematicObstacle& obstacle = settings.obstacles[meshBoxIndex];
        if (fraction == 0.0 && meshBoxHit.penetration > kSkin) return MeshBallGroundStatus::Unresolved;
        RigidContactBody box;
        box.position = obstacle.center + obstacle.velocity*elapsed;
        box.linearVelocity = obstacle.velocity;
        const Vec3 velocity = a.linearVelocity + cross(a.angularVelocity,meshBoxHit.point-a.position);
        const f64 approach = dot(obstacle.velocity-velocity,meshBoxHit.normal);
        if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const RigidImpactStatus impact = resolveRigidImpact(a,box,meshBoxHit.point,meshBoxHit.normal,
          approach < -kBounceThreshold ? g.restitution*obstacle.restitution : 0.0, g.friction*obstacle.friction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.meshObstacleImpacts;
        a.position -= meshBoxHit.normal*kClearance;
      } else if (event == Event::BallBox) {
        const MeshKinematicObstacle& obstacle = settings.obstacles[ballBoxIndex];
        if (fraction == 0.0 && ballBoxHit.penetration > kSkin) return MeshBallGroundStatus::Unresolved;
        RigidContactBody box;
        box.position = obstacle.center + obstacle.velocity*elapsed;
        box.linearVelocity = obstacle.velocity;
        const Vec3 velocity = b.linearVelocity + cross(b.angularVelocity,ballBoxHit.point-b.position);
        const f64 approach = dot(velocity-obstacle.velocity,ballBoxHit.normal);
        if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const RigidImpactStatus impact = resolveRigidImpact(box,b,ballBoxHit.point,ballBoxHit.normal,
          approach < -kBounceThreshold ? settings.ballRestitution*obstacle.restitution : 0.0,
          settings.ballFriction*obstacle.friction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.ballObstacleImpacts;
        b.position += ballBoxHit.normal*kClearance;
      } else if (event == Event::MeshDynamic) {
        RigidContactBody& box = dynamic->body;
        const Vec3 velocity = a.linearVelocity + cross(a.angularVelocity,meshDynamicHit.point-a.position);
        const f64 approach = dot(box.linearVelocity-velocity,meshDynamicHit.normal);
        if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const auto impact = resolveRigidImpact(a,box,meshDynamicHit.point,meshDynamicHit.normal,
          approach < -kBounceThreshold ? g.restitution*dynamic->restitution : 0.0, g.friction*dynamic->friction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.meshDynamicBoxImpacts;
        const f64 total = a.inverseMass + box.inverseMass;
        if (!std::isfinite(total) || total <= 1e-12) return MeshBallGroundStatus::Invalid;
        a.position -= meshDynamicHit.normal*(kClearance*a.inverseMass/total);
        box.position += meshDynamicHit.normal*(kClearance*box.inverseMass/total);
      } else if (event == Event::BallDynamic) {
        RigidContactBody& box = dynamic->body;
        const Vec3 velocity = b.linearVelocity + cross(b.angularVelocity,ballDynamicHit.point-b.position);
        const f64 approach = dot(velocity-box.linearVelocity,ballDynamicHit.normal);
        if (!isFinite(velocity) || !std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const auto impact = resolveRigidImpact(box,b,ballDynamicHit.point,ballDynamicHit.normal,
          approach < -kBounceThreshold ? settings.ballRestitution*dynamic->restitution : 0.0,
          settings.ballFriction*dynamic->friction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.ballDynamicBoxImpacts;
        const f64 total = b.inverseMass + box.inverseMass;
        if (!std::isfinite(total) || total <= 1e-12) return MeshBallGroundStatus::Invalid;
        box.position -= ballDynamicHit.normal*(kClearance*box.inverseMass/total);
        b.position += ballDynamicHit.normal*(kClearance*b.inverseMass/total);
      } else if (event == Event::DynamicObstacle) {
        RigidContactBody& box = dynamic->body;
        const auto& obstacle = settings.obstacles[dynamicObstacleIndex];
        RigidContactBody fixed;
        fixed.position = obstacle.center+obstacle.velocity*elapsed;
        fixed.linearVelocity = obstacle.velocity;
        const f64 approach = dot(fixed.linearVelocity-box.linearVelocity,dynamicObstacleHit.normal);
        if (!std::isfinite(approach)) return MeshBallGroundStatus::Invalid;
        const auto impact = resolveRigidImpact(box,fixed,dynamicObstacleHit.point,dynamicObstacleHit.normal,
          approach < -kBounceThreshold ? dynamic->restitution*obstacle.restitution : 0.0,
          dynamic->friction*obstacle.friction);
        if (impact == RigidImpactStatus::Invalid) return MeshBallGroundStatus::Invalid;
        if (impact != RigidImpactStatus::Applied) return MeshBallGroundStatus::Unresolved;
        ++out.dynamicBoxObstacleImpacts;
        box.position -= dynamicObstacleHit.normal*kClearance;
      }
      state = supports(mesh, a, b, radius, settings, normal, offset, elapsed, true, out, meshTouching, ballTouching, dynamic, boxTouching);
      if (state != MeshBallGroundStatus::Advanced) return state;
    }
    elapsed = static_cast<f64>(substep + 1U) * h;
  }
  body = a;
  ball = b;
  if (dynamicBox != nullptr) *dynamicBox = boxCopy;
  report = out;
  return MeshBallGroundStatus::Advanced;
}
}  // namespace kimia
