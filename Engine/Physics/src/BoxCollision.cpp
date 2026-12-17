#include <kimia/BoxCollision.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace kimia {
MeshSweepStatus sweepSphereAabb(const Vec3& sphereCenter, f64 radius, const Vec3& sphereDelta,
                                 const Vec3& boxCenter, const Vec3& boxHalf, const Vec3& boxDelta,
                                 SphereAabbHit& hit, u32 maxIterations) {
  if (!isFinite(sphereCenter) || !isFinite(sphereDelta) || !isFinite(boxCenter) || !isFinite(boxDelta) ||
      !isFinite(boxHalf) || boxHalf.x <= 0.0 || boxHalf.y <= 0.0 || boxHalf.z <= 0.0 ||
      !std::isfinite(radius) || radius <= 0.0 || maxIterations == 0U || maxIterations > 4096U)
    return MeshSweepStatus::Invalid;
  const Vec3 start = sphereCenter-boxCenter, delta = sphereDelta-boxDelta;
  const f64 speed = std::hypot(delta.x,delta.y,delta.z) * (1.0 + 1e-12);
  if (!isFinite(start) || !isFinite(delta) || !std::isfinite(speed)) return MeshSweepStatus::Invalid;
  // Keep the proximity margin small relative to a tiny sphere. It remains
  // conservative and may require more iterations near grazing contact.
  const f64 tolerance = std::min(1e-7, radius * 1e-6);
  const f64 acceptedTolerance = tolerance * (1.0 + 1e-6);
  f64 time = 0.0;
  for (u32 iteration = 0U; iteration < maxIterations; ++iteration) {
    const Vec3 p = start+delta*time;
    if (!isFinite(p)) return MeshSweepStatus::Invalid;
    Vec3 point{std::max(-boxHalf.x,std::min(boxHalf.x,p.x)), std::max(-boxHalf.y,std::min(boxHalf.y,p.y)),
               std::max(-boxHalf.z,std::min(boxHalf.z,p.z))};
    const Vec3 difference = p-point;
    const f64 distance = std::hypot(difference.x,difference.y,difference.z);
    if (!std::isfinite(distance)) return MeshSweepStatus::Invalid;
    const f64 surfaceGap = distance - radius;
    if (surfaceGap <= acceptedTolerance) {
      Vec3 normal;
      f64 penetration = 0.0;
      if (distance > 0.0) {
        // A nonzero gap means the centre is outside, even if it is tiny.
        // Scale first to preserve a unit direction for subnormal differences.
        const f64 scale = std::max({std::abs(difference.x),std::abs(difference.y),std::abs(difference.z)});
        const Vec3 scaled = difference / scale;
        normal = scaled / std::hypot(scaled.x,scaled.y,scaled.z);
        penetration = std::max(0.0,radius-distance);
      } else {
        // Centre inside the solid box: nearest face is the shortest escape.
        const f64 dx = boxHalf.x-std::abs(p.x), dy = boxHalf.y-std::abs(p.y), dz = boxHalf.z-std::abs(p.z);
        if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz)) return MeshSweepStatus::Invalid;
        if (dx <= dy && dx <= dz) { normal = {p.x < 0.0 ? -1.0 : 1.0,0.0,0.0}; point.x = normal.x*boxHalf.x; penetration = radius+dx; }
        else if (dy <= dz) { normal = {0.0,p.y < 0.0 ? -1.0 : 1.0,0.0}; point.y = normal.y*boxHalf.y; penetration = radius+dy; }
        else { normal = {0.0,0.0,p.z < 0.0 ? -1.0 : 1.0}; point.z = normal.z*boxHalf.z; penetration = radius+dz; }
      }
      point += boxCenter + boxDelta*time;
      if (!isFinite(point) || !isFinite(normal) || !std::isfinite(penetration)) return MeshSweepStatus::Invalid;
      hit = {time,point,normal,penetration};
      return MeshSweepStatus::Hit;
    }
    const f64 gap = surfaceGap - tolerance;
    if (!std::isfinite(gap)) return MeshSweepStatus::Invalid;
    // Test remaining reach against the acceptance margin, which is slightly
    // larger than the stepping margin. Never prune an accepted endpoint.
    if (time >= 1.0 || speed <= 0.0 || surfaceGap - acceptedTolerance > speed*(1.0-time))
      return MeshSweepStatus::Miss;
    const f64 next = time+gap/speed;
    if (!(next > time)) return MeshSweepStatus::Indeterminate;
    time = std::min(next,1.0);
  }
  return MeshSweepStatus::Indeterminate;
}

MeshSweepStatus sweepAabbAabb(const Vec3& centerA, const Vec3& halfA, const Vec3& deltaA,
                              const Vec3& centerB, const Vec3& halfB, const Vec3& deltaB,
                              AabbAabbHit& hit) {
  if (!isFinite(centerA) || !isFinite(centerB) || !isFinite(halfA) || !isFinite(halfB) ||
      !isFinite(deltaA) || !isFinite(deltaB) || halfA.x <= 0.0 || halfA.y <= 0.0 || halfA.z <= 0.0 ||
      halfB.x <= 0.0 || halfB.y <= 0.0 || halfB.z <= 0.0) return MeshSweepStatus::Invalid;
  const Vec3 displacement = centerB - centerA, velocity = deltaB - deltaA, half = halfA + halfB;
  if (!isFinite(displacement) || !isFinite(velocity) || !isFinite(half)) return MeshSweepStatus::Invalid;
  const f64 p[3] = {displacement.x, displacement.y, displacement.z};
  const f64 v[3] = {velocity.x, velocity.y, velocity.z};
  const f64 h[3] = {half.x, half.y, half.z};
  f64 entry = 0.0, exit = 1.0, depth = std::numeric_limits<f64>::infinity();
  int entryAxis = -1, overlapAxis = 0;
  f64 entrySign = 0.0, overlapSign = 1.0;
  bool initiallyOverlapping = true;
  for (int i = 0; i < 3; ++i) {
    const f64 axisDepth = h[i] - std::abs(p[i]);
    if (!std::isfinite(axisDepth)) return MeshSweepStatus::Invalid;
    if (axisDepth < 0.0) initiallyOverlapping = false;
    if (axisDepth < depth) { depth = axisDepth; overlapAxis = i; overlapSign = p[i] < 0.0 ? -1.0 : 1.0; }
    if (v[i] == 0.0) {
      if (axisDepth < 0.0) return MeshSweepStatus::Miss;
      continue;
    }
    const f64 low = -h[i] - p[i], high = h[i] - p[i];
    if (!std::isfinite(low) || !std::isfinite(high)) return MeshSweepStatus::Invalid;
    const f64 first = std::min(low / v[i], high / v[i]);
    const f64 last = std::max(low / v[i], high / v[i]);
    if (std::isnan(first) || std::isnan(last)) return MeshSweepStatus::Invalid;
    if (first > entry) { entry = first; entryAxis = i; entrySign = v[i] > 0.0 ? -1.0 : 1.0; }
    exit = std::min(exit, last);
    if (entry > exit) return MeshSweepStatus::Miss;
  }
  if (exit < 0.0 || entry > 1.0) return MeshSweepStatus::Miss;
  const f64 time = initiallyOverlapping ? 0.0 : entry;
  const int axis = initiallyOverlapping ? overlapAxis : entryAxis;
  const f64 sign = initiallyOverlapping ? overlapSign : entrySign;
  if (axis < 0 || !std::isfinite(time)) return MeshSweepStatus::Invalid;
  Vec3 normal{};
  if (axis == 0) normal.x = sign;
  else if (axis == 1) normal.y = sign;
  else normal.z = sign;
  const Vec3 a = centerA + deltaA * time, b = centerB + deltaB * time;
  const Vec3 lowA = a - halfA, highA = a + halfA, lowB = b - halfB, highB = b + halfB;
  if (!isFinite(lowA) || !isFinite(highA) || !isFinite(lowB) || !isFinite(highB)) return MeshSweepStatus::Invalid;
  // Compute the midpoint without adding potentially enormous coordinates.
  const f64 lo[3] = {std::max(lowA.x,lowB.x),std::max(lowA.y,lowB.y),std::max(lowA.z,lowB.z)};
  const f64 hi[3] = {std::min(highA.x,highB.x),std::min(highA.y,highB.y),std::min(highA.z,highB.z)};
  const Vec3 point{lo[0]*0.5+hi[0]*0.5,lo[1]*0.5+hi[1]*0.5,lo[2]*0.5+hi[2]*0.5};
  if (!isFinite(point)) return MeshSweepStatus::Invalid;
  hit = {time, point, normal, initiallyOverlapping ? std::max(0.0,depth) : 0.0};
  return MeshSweepStatus::Hit;
}
}  // namespace kimia
