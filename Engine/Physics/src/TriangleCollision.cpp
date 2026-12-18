#include <kimia/TriangleCollision.h>
#include <kimia/MathUtils.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace kimia {
namespace {
constexpr f64 kDegenerate = 1e-20;

// Call only for a finite nonzero vector. Scaling avoids losing direction or
// unit length when a squared length or a subnormal hypot would round badly.
Vec3 directionOfNonzero(const Vec3& value) {
  const f64 scale = std::max({std::abs(value.x), std::abs(value.y), std::abs(value.z)});
  const Vec3 scaled = value / scale;
  return scaled / std::hypot(scaled.x, scaled.y, scaled.z);
}

// Closest point on a nondegenerate triangle (Voronoi regions of its vertices,
// edges and face). It does not depend on the triangle's winding order.
Vec3 closestPoint(const Vec3& p, const CollisionTriangle& tri) {
  const Vec3 ab = tri.b - tri.a, ac = tri.c - tri.a, ap = p - tri.a;
  const f64 d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0 && d2 <= 0.0) return tri.a;
  const Vec3 bp = p - tri.b;
  const f64 d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0 && d4 <= d3) return tri.b;
  const f64 vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return tri.a + ab * (d1 / (d1 - d3));
  const Vec3 cp = p - tri.c;
  const f64 d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0 && d5 <= d6) return tri.c;
  const f64 vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return tri.a + ac * (d2 / (d2 - d6));
  const f64 va = d3 * d6 - d5 * d4;
  if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0)
    return tri.b + (tri.c - tri.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
  const f64 denom = 1.0 / (va + vb + vc);
  return tri.a + ab * (vb * denom) + ac * (vc * denom);
}

// The lower root of a*t^2 + b*t + c, or infinity if it has no real root.
f64 firstRoot(f64 a, f64 b, f64 c) {
  // This coefficient is squared relative motion, not triangle area. A fixed
  // area threshold would silently discard valid slow or small-scale sweeps.
  if (!(a > 0.0) || !std::isfinite(a)) return std::numeric_limits<f64>::infinity();
  const f64 disc = b * b - 4.0 * a * c;
  if (!(disc >= 0.0) || !std::isfinite(disc)) return std::numeric_limits<f64>::infinity();
  // Avoid cancellation when the near root is much smaller than the far one.
  const f64 q = -0.5 * (b + std::copysign(std::sqrt(disc), b));
  if (q == 0.0) return -b / (2.0 * a);
  return std::min(q / a, c / q);
}
}  // namespace

bool sweepSphereTriangle(const Vec3& sphereStart, f64 radius, const Vec3& sphereDelta,
                         const CollisionTriangle& triangle, const Vec3& triangleDelta,
                         SphereTriangleHit& hit) {
  if (!isFinite(sphereStart) || !isFinite(sphereDelta) || !isFinite(triangleDelta) ||
      !isFinite(triangle.a) || !isFinite(triangle.b) || !isFinite(triangle.c) ||
      !std::isfinite(radius) || !(radius > 0.0)) return false;
  const Vec3 surface = cross(triangle.b - triangle.a, triangle.c - triangle.a);
  const f64 surfaceSq = surface.lengthSquared();
  if (!(surfaceSq > kDegenerate) || !std::isfinite(surfaceSq)) return false;
  const Vec3 n = surface / std::sqrt(surfaceSq);
  const Vec3 relativeDelta = sphereDelta - triangleDelta;
  const Vec3 initialPoint = closestPoint(sphereStart, triangle);
  const Vec3 initialGap = sphereStart - initialPoint;
  const f64 gapDistance = std::hypot(initialGap.x, initialGap.y, initialGap.z);
  const f64 radiusSq = radius * radius;
  if (!std::isfinite(gapDistance) || !std::isfinite(radiusSq) || !isFinite(relativeDelta)) return false;
  // Squaring tiny lengths can underflow to zero, turning separation into a
  // false initial overlap and losing which side of the surface the ball is on.
  if (gapDistance <= radius) {
    const Vec3 normal = gapDistance > 0.0 ? directionOfNonzero(initialGap)
                       : (dot(relativeDelta, n) > 0.0 ? -n : n);
    hit = SphereTriangleHit{0.0, initialPoint, normal};
    return true;
  }

  f64 best = std::numeric_limits<f64>::infinity();
  Vec3 bestPoint{};
  const auto consider = [&](f64 t) {
    if (!(t >= 0.0 && t <= 1.0 && t < best)) return;
    const Vec3 center = sphereStart + relativeDelta * t;
    const Vec3 point = closestPoint(center, triangle);
    // Account for cancellation in start + relativeDelta*t separately on each
    // axis, without imposing a fixed world-space distance on tiny spheres.
    // In particular, a large X coordinate must not inflate a Z-plane hit.
    constexpr f64 rounding = 8.0 * std::numeric_limits<f64>::epsilon();
    const auto lowerGap = [t](f64 start, f64 motion, f64 p, f64 actual) {
      const f64 error = rounding * (std::abs(start) + std::abs(motion * t) + std::abs(p));
      const f64 difference = std::abs(actual - p);
      if (!std::isfinite(error) || !std::isfinite(difference)) return std::numeric_limits<f64>::infinity();
      return std::max(0.0, difference - error);
    };
    const Vec3 gap{lowerGap(sphereStart.x, relativeDelta.x, point.x, center.x),
                   lowerGap(sphereStart.y, relativeDelta.y, point.y, center.y),
                   lowerGap(sphereStart.z, relativeDelta.z, point.z, center.z)};
    const f64 distanceSq = gap.lengthSquared();
    // Testing the full triangle also rejects plane/cylinder extensions.
    if (isFinite(center) && isFinite(point) && std::isfinite(distanceSq) &&
        distanceSq <= radiusSq * (1.0 + 1e-10)) {
      best = t;
      bestPoint = point;
    }
  };

  // Both faces: crossing either plane parallel to the triangle at distance r.
  const f64 initialPlane = dot(sphereStart - triangle.a, n);
  const f64 planeSpeed = dot(relativeDelta, n);
  if (planeSpeed != 0.0 && std::isfinite(planeSpeed)) {
    consider((radius - initialPlane) / planeSpeed);
    consider((-radius - initialPlane) / planeSpeed);
  }

  // Each edge's finite cylinder plus its vertices' spheres. The full-triangle
  // check above rejects cylinder roots beyond the ends, and vertices catch them.
  const Vec3 vertices[3] = {triangle.a, triangle.b, triangle.c};
  for (usize i = 0; i < 3U; ++i) {
    const Vec3 fromVertex = sphereStart - vertices[i];
    consider(firstRoot(relativeDelta.lengthSquared(), 2.0 * dot(fromVertex, relativeDelta),
                       fromVertex.lengthSquared() - radiusSq));
    const Vec3 edge = vertices[(i + 1U) % 3U] - vertices[i];
    const f64 edgeSq = edge.lengthSquared();
    if (!(edgeSq > kDegenerate)) continue;
    const Vec3 relativePerp = relativeDelta - edge * (dot(relativeDelta, edge) / edgeSq);
    const Vec3 originPerp = fromVertex - edge * (dot(fromVertex, edge) / edgeSq);
    const f64 t = firstRoot(relativePerp.lengthSquared(), 2.0 * dot(originPerp, relativePerp),
                            originPerp.lengthSquared() - radiusSq);
    if (t >= 0.0 && t <= 1.0) {
      const f64 along = dot(fromVertex + relativeDelta * t, edge) / edgeSq;
      if (along >= 0.0 && along <= 1.0) consider(t);
    }
  }
  if (!std::isfinite(best)) return false;
  const Vec3 center = sphereStart + relativeDelta * best;
  const Vec3 normalDelta = center - bestPoint;
  const f64 normalLength = normalDelta.length();
  if (!(normalLength > 0.0) || !std::isfinite(normalLength)) return false;
  const Vec3 normal = normalDelta / normalLength;
  hit = SphereTriangleHit{best, bestPoint + triangleDelta * best, normal};
  return true;
}
namespace {
f64 component(const Vec3& v, usize axis) { return axis == 0U ? v.x : (axis == 1U ? v.y : v.z); }
Vec3 minimum(const Vec3& a, const Vec3& b) {
  return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
Vec3 maximum(const Vec3& a, const Vec3& b) {
  return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

// Maximum separating-axis gap is a lower bound on Euclidean distance between
// the triangle and box. All 13 triangle-box SAT axes are needed: an AABB-only
// gap would incorrectly fill holes and spaces outside the triangle.
bool triangleAabbGap(const CollisionTriangle& triangle, const Vec3& center, const Vec3& half, f64& gap) {
  const Vec3 relative[3] = {triangle.a-center, triangle.b-center, triangle.c-center};
  const Vec3 edges[3] = {triangle.b-triangle.a, triangle.c-triangle.b, triangle.a-triangle.c};
  const Vec3 normal = cross(edges[0],edges[1]);
  if (!isFinite(relative[0]) || !isFinite(relative[1]) || !isFinite(relative[2]) ||
      !isFinite(normal) || !std::isfinite(normal.lengthSquared()) || normal.lengthSquared() <= kDegenerate)
    return false;
  const Vec3 basis[3] = {{1.0,0.0,0.0},{0.0,1.0,0.0},{0.0,0.0,1.0}};
  std::array<Vec3,13U> axes{basis[0],basis[1],basis[2],normal};
  usize count = 4U;
  for (const Vec3& edge : edges) {
    const f64 length = std::hypot(edge.x, edge.y, edge.z);
    if (!std::isfinite(length) || length <= 0.0) return false;
    const Vec3 direction = edge / length;
    for (const Vec3& b : basis) axes[count++] = cross(direction,b);
  }
  f64 largest = 0.0;
  for (const Vec3& raw : axes) {
    const f64 length = std::hypot(raw.x,raw.y,raw.z);
    if (!std::isfinite(length)) return false;
    if (length <= 1e-12) continue;
    const Vec3 axis = raw / length;
    const f64 a = dot(relative[0],axis), b = dot(relative[1],axis), c = dot(relative[2],axis);
    const f64 extent = std::abs(axis.x)*half.x + std::abs(axis.y)*half.y + std::abs(axis.z)*half.z;
    const f64 separation = std::max(std::min({a,b,c})-extent, -extent-std::max({a,b,c}));
    if (!std::isfinite(separation)) return false;
    largest = std::max(largest,separation);
  }
  gap = largest;
  return true;
}
}  // namespace

MeshSweepStatus sweepAabbTriangle(const Vec3& center, const Vec3& halfExtents, const Vec3& boxDelta,
                                  const CollisionTriangle& triangle, const Vec3& triangleDelta,
                                  MeshAabbHit& hit) {
  if (!isFinite(center) || !isFinite(halfExtents) || halfExtents.x <= 0.0 || halfExtents.y <= 0.0 ||
      halfExtents.z <= 0.0 || !isFinite(boxDelta) || !isFinite(triangleDelta) || !isFinite(triangle.a) ||
      !isFinite(triangle.b) || !isFinite(triangle.c)) return MeshSweepStatus::Invalid;
  const Vec3 edges[3] = {triangle.b - triangle.a, triangle.c - triangle.b, triangle.a - triangle.c};
  const Vec3 triNormal = cross(edges[0], edges[1]);
  const f64 normalSquared = triNormal.lengthSquared();
  if (!std::isfinite(normalSquared) || normalSquared <= kDegenerate) return MeshSweepStatus::Invalid;
  const Vec3 basis[3] = {{1.0,0.0,0.0}, {0.0,1.0,0.0}, {0.0,0.0,1.0}};
  std::array<Vec3,13U> axes{basis[0], basis[1], basis[2], triNormal};
  usize axisCount = 4U;
  for (const Vec3& edge : edges) {
    const f64 edgeLength = std::hypot(edge.x, edge.y, edge.z);
    if (!std::isfinite(edgeLength) || edgeLength <= 0.0) return MeshSweepStatus::Invalid;
    const Vec3 direction = edge / edgeLength;
    for (const Vec3& basisAxis : basis) axes[axisCount++] = cross(direction, basisAxis);
  }
  const Vec3 relative[3] = {triangle.a - center, triangle.b - center, triangle.c - center};
  const Vec3 movement = triangleDelta - boxDelta;
  if (!isFinite(relative[0]) || !isFinite(relative[1]) || !isFinite(relative[2]) || !isFinite(movement))
    return MeshSweepStatus::Invalid;
  f64 enter = 0.0, exit = 1.0;
  f64 minimumDepth = std::numeric_limits<f64>::infinity();
  Vec3 enteringNormal{}, overlapNormal{};
  bool initiallyOverlapping = true;
  for (const Vec3& raw : axes) {
    const f64 length = std::hypot(raw.x, raw.y, raw.z);
    if (!std::isfinite(length)) return MeshSweepStatus::Invalid;
    if (length <= 1e-12) continue; // parallel edges do not define an axis
    const Vec3 axis = raw / length;
    const f64 p0 = dot(relative[0], axis), p1 = dot(relative[1], axis), p2 = dot(relative[2], axis);
    const f64 low = std::min({p0,p1,p2}), high = std::max({p0,p1,p2});
    const f64 radius = std::abs(axis.x)*halfExtents.x + std::abs(axis.y)*halfExtents.y +
                       std::abs(axis.z)*halfExtents.z;
    const f64 speed = dot(movement, axis);
    if (!std::isfinite(low) || !std::isfinite(high) || !std::isfinite(radius) || !std::isfinite(speed))
      return MeshSweepStatus::Invalid;
    if (low > radius || high < -radius) initiallyOverlapping = false;
    const f64 positiveDepth = high + radius, negativeDepth = radius - low;
    const f64 depth = std::min(positiveDepth, negativeDepth);
    if (!std::isfinite(depth)) return MeshSweepStatus::Invalid;
    if (depth < minimumDepth) { minimumDepth = depth; overlapNormal = positiveDepth <= negativeDepth ? axis : -axis; }
    if (speed == 0.0) {
      if (low > radius || high < -radius) return MeshSweepStatus::Miss;
      continue;
    }
    const f64 firstDistance = -radius - high, lastDistance = radius - low;
    if (!std::isfinite(firstDistance) || !std::isfinite(lastDistance)) return MeshSweepStatus::Invalid;
    const f64 a = firstDistance / speed;
    const f64 b = lastDistance / speed;
    if (std::isnan(a) || std::isnan(b)) return MeshSweepStatus::Invalid;
    const f64 first = std::min(a, b), last = std::max(a, b);
    if (first > enter) { enter = first; enteringNormal = speed > 0.0 ? axis : -axis; }
    exit = std::min(exit, last);
    if (enter > exit) return MeshSweepStatus::Miss;
  }
  if (exit < 0.0 || enter > 1.0 || !std::isfinite(enter)) return MeshSweepStatus::Miss;
  const f64 time = initiallyOverlapping ? 0.0 : enter;
  const Vec3 normal = initiallyOverlapping ? overlapNormal : enteringNormal;
  if (!isFinite(normal) || normal.lengthSquared() < 0.5 || !std::isfinite(minimumDepth))
    return MeshSweepStatus::Invalid;
  // Clip the translated triangle to the box. Every resulting point remains
  // on the true triangle, including edge/vertex hits. A tiny clipping margin
  // tolerates roundoff at a mathematically exact instant of first contact.
  std::vector<Vec3> polygon{relative[0] + movement*time, relative[1] + movement*time, relative[2] + movement*time};
  const f64 extent[3] = {halfExtents.x + 1e-9, halfExtents.y + 1e-9, halfExtents.z + 1e-9};
  for (usize axis = 0U; axis < 3U; ++axis) {
    if (!std::isfinite(extent[axis])) return MeshSweepStatus::Invalid;
    for (int side : {-1, 1}) {
      std::vector<Vec3> next;
      if (polygon.empty()) return MeshSweepStatus::Invalid;
      Vec3 previous = polygon.back();
      f64 previousDistance = extent[axis] - static_cast<f64>(side)*component(previous,axis);
      for (const Vec3& current : polygon) {
        const f64 currentDistance = extent[axis] - static_cast<f64>(side)*component(current,axis);
        if (!std::isfinite(previousDistance) || !std::isfinite(currentDistance)) return MeshSweepStatus::Invalid;
        if ((previousDistance >= 0.0) != (currentDistance >= 0.0)) {
          const f64 fraction = previousDistance / (previousDistance - currentDistance);
          const Vec3 crossing = previous + (current - previous) * fraction;
          if (!isFinite(crossing)) return MeshSweepStatus::Invalid;
          next.push_back(crossing);
        }
        if (currentDistance >= 0.0) next.push_back(current);
        previous = current;
        previousDistance = currentDistance;
      }
      polygon = std::move(next);
    }
  }
  if (polygon.empty()) return MeshSweepStatus::Invalid;
  Vec3 point{};
  for (const Vec3& p : polygon) point += p / static_cast<f64>(polygon.size());
  point += center + boxDelta*time;
  const f64 penetration = initiallyOverlapping ? std::max(0.0, minimumDepth) : 0.0;
  if (!isFinite(point) || !std::isfinite(penetration)) return MeshSweepStatus::Invalid;
  hit = MeshAabbHit{time, point, normal, penetration};
  return MeshSweepStatus::Hit;
}

bool TriangleCollisionMesh::build(const std::vector<CollisionTriangle>& triangles) {
  if (triangles.empty() || triangles.size() > kMaxTriangles) return false;
  TriangleCollisionMesh next;
  next.triangles_ = triangles;
  next.bounds_.reserve(triangles.size());
  next.order_.reserve(triangles.size());
  for (usize i = 0; i < triangles.size(); ++i) {
    const auto& tri = triangles[i];
    if (!isFinite(tri.a) || !isFinite(tri.b) || !isFinite(tri.c)) return false;
    const f64 areaSq = cross(tri.b - tri.a, tri.c - tri.a).lengthSquared();
    if (!(areaSq > kDegenerate) || !std::isfinite(areaSq)) return false;
    next.bounds_.push_back({minimum(minimum(tri.a, tri.b), tri.c), maximum(maximum(tri.a, tri.b), tri.c)});
    next.order_.push_back(i);
  }
  next.nodes_.reserve(triangles.size() * 2U);
  next.buildNode(0U, triangles.size());
  *this = std::move(next);
  return true;
}

bool TriangleCollisionMesh::buildIndexed(const std::vector<Vec3>& vertices, const std::vector<u32>& indices,
                                         const Vec3& scale) {
  if (indices.empty() || indices.size() % 3U != 0U || indices.size() / 3U > kMaxTriangles ||
      !isFinite(scale) || scale.x == 0.0 || scale.y == 0.0 || scale.z == 0.0) return false;
  const auto scaled = [&vertices, &scale](u32 index) {
    const Vec3& p = vertices[index];
    return Vec3{p.x * scale.x, p.y * scale.y, p.z * scale.z};
  };
  std::vector<CollisionTriangle> triangles;
  triangles.reserve(indices.size() / 3U);
  for (usize i = 0U; i < indices.size(); i += 3U) {
    if (indices[i] >= vertices.size() || indices[i + 1U] >= vertices.size() ||
        indices[i + 2U] >= vertices.size()) return false;
    triangles.push_back({scaled(indices[i]), scaled(indices[i + 1U]), scaled(indices[i + 2U])});
  }
  return build(triangles);
}

usize TriangleCollisionMesh::buildNode(usize begin, usize end) {
  const usize index = nodes_.size();
  nodes_.push_back(Node{});
  Bounds bounds = bounds_[order_[begin]];
  for (usize i = begin + 1U; i < end; ++i) {
    bounds.low = minimum(bounds.low, bounds_[order_[i]].low);
    bounds.high = maximum(bounds.high, bounds_[order_[i]].high);
  }
  nodes_[index].bounds = bounds;
  nodes_[index].begin = begin;
  nodes_[index].end = end;
  if (end - begin <= 8U) { nodes_[index].leaf = true; return index; }
  const Vec3 span = bounds.high - bounds.low;
  const usize axis = span.x >= span.y && span.x >= span.z ? 0U : (span.y >= span.z ? 1U : 2U);
  std::sort(order_.begin() + static_cast<std::ptrdiff_t>(begin),
            order_.begin() + static_cast<std::ptrdiff_t>(end), [this, axis](usize a, usize b) {
    // Halving before addition avoids overflowing a centroid of finite bounds.
    const f64 ca = component(bounds_[a].low, axis) * 0.5 + component(bounds_[a].high, axis) * 0.5;
    const f64 cb = component(bounds_[b].low, axis) * 0.5 + component(bounds_[b].high, axis) * 0.5;
    return ca < cb || (ca == cb && a < b);
  });
  const usize mid = begin + (end - begin) / 2U;
  const usize left = buildNode(begin, mid);
  const usize right = buildNode(mid, end);
  nodes_[index].left = left;
  nodes_[index].right = right;
  return index;
}

bool TriangleCollisionMesh::sweepSphere(const Vec3& start, f64 radius, const Vec3& sphereDelta,
                                        const Vec3& meshDelta, SphereTriangleHit& hit,
                                        usize* testedTriangles) const {
  if (testedTriangles != nullptr) *testedTriangles = 0U;
  if (nodes_.empty() || !isFinite(start) || !isFinite(sphereDelta) || !isFinite(meshDelta) ||
      !std::isfinite(radius) || !(radius > 0.0)) return false;
  const Vec3 end = start + sphereDelta - meshDelta;
  const Vec3 grow{radius, radius, radius};
  const Vec3 low = minimum(start, end) - grow, high = maximum(start, end) + grow;
  if (!isFinite(end) || !isFinite(low) || !isFinite(high)) return false;
  std::vector<usize> stack{0U};
  bool found = false;
  usize bestIndex = 0U;
  SphereTriangleHit best;
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    const Bounds& bounds = node.bounds;
    if (high.x < bounds.low.x || low.x > bounds.high.x || high.y < bounds.low.y || low.y > bounds.high.y ||
        high.z < bounds.low.z || low.z > bounds.high.z) continue;
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize triangle = order_[i];
      const Bounds& b = bounds_[triangle];
      if (high.x < b.low.x || low.x > b.high.x || high.y < b.low.y || low.y > b.high.y ||
          high.z < b.low.z || low.z > b.high.z) continue;
      if (testedTriangles != nullptr) ++*testedTriangles;
      SphereTriangleHit candidate;
      if (!sweepSphereTriangle(start, radius, sphereDelta, triangles_[triangle], meshDelta, candidate)) continue;
      if (!found || candidate.time < best.time || (candidate.time == best.time && triangle < bestIndex)) {
        found = true; best = candidate; bestIndex = triangle;
      }
    }
  }
  if (found) hit = best;
  return found;
}

namespace {
// Do not silently turn a zero/overflowed quaternion into the identity pose.
bool normalizedRotation(const Quat& input, Quat& output) {
  if (!isFinite(input)) return false;
  const f64 length = std::hypot(std::hypot(input.x, input.y), std::hypot(input.z, input.w));
  if (!std::isfinite(length) || length < 1e-12) return false;
  output = Quat{input.x / length, input.y / length, input.z / length, input.w / length};
  return true;
}
}  // namespace

bool TriangleCollisionMesh::sweepSphereAtPose(const TriangleMeshPose& pose, const Vec3& start, f64 radius,
                                              const Vec3& sphereDelta, const Vec3& meshDelta,
                                              SphereTriangleHit& hit, usize* testedTriangles) const {
  if (testedTriangles != nullptr) *testedTriangles = 0U;
  Quat rotation;
  if (!isFinite(pose.position) || !isFinite(start) || !isFinite(sphereDelta) || !isFinite(meshDelta) ||
      !normalizedRotation(pose.rotation, rotation)) return false;
  const Quat inverse = rotation.conjugated();
  const Vec3 localStart = inverse.rotate(start - pose.position);
  const Vec3 localSphereDelta = inverse.rotate(sphereDelta);
  const Vec3 localMeshDelta = inverse.rotate(meshDelta);
  SphereTriangleHit local;
  if (!sweepSphere(localStart, radius, localSphereDelta, localMeshDelta, local, testedTriangles)) return false;
  const SphereTriangleHit result{local.time, pose.position + rotation.rotate(local.point),
                                 rotation.rotate(local.normal)};
  if (!isFinite(result.point) || !isFinite(result.normal)) return false;
  hit = result;
  return true;
}

MeshSweepStatus TriangleCollisionMesh::sweepAabbAtPose(const TriangleMeshPose& pose, const Vec3& center,
                                                           const Vec3& halfExtents, const Vec3& boxDelta,
                                                           const Vec3& meshDelta, MeshAabbHit& hit) const {
  Quat rotation;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(center) || !isFinite(halfExtents) ||
      halfExtents.x <= 0.0 || halfExtents.y <= 0.0 || halfExtents.z <= 0.0 ||
      !isFinite(boxDelta) || !isFinite(meshDelta) || !normalizedRotation(pose.rotation, rotation))
    return MeshSweepStatus::Invalid;
  // BVH traversal: the box sweeps relative to the static t=0 mesh frame by
  // (boxDelta - meshDelta). The swept hull of the world-axis-aligned box is
  // exact for AABB endpoints; mapped into mesh-local space it becomes a
  // conservative AABB around the rotated box. Culling only skips nodes that
  // hull and node bounds separate on a definite finite axis, so every result
  // is identical to a full triangle scan (per-triangle work is unchanged and
  // ties resolve by ascending triangle index).
  const Mat4 rotationMatrix = rotation.toMat4();
  const Vec3 relativeMotion = boxDelta - meshDelta;
  const Vec3 localStart = rotationMatrix.transposed() * (center - pose.position);
  const Vec3 localMotion = rotationMatrix.transposed() * relativeMotion;
  const Vec3 localEnd = localStart + localMotion;
  // AABB half-extents of the world-axis-aligned box in local space:
  // row i of |R^T| times halfExtents.
  const Vec3 boxHalf{std::abs(rotationMatrix.at(0, 0)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 0)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 0)) * halfExtents.z,
                     std::abs(rotationMatrix.at(0, 1)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 1)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 1)) * halfExtents.z,
                     std::abs(rotationMatrix.at(0, 2)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 2)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 2)) * halfExtents.z};
  const Vec3 hullLow{std::min(localStart.x, localEnd.x) - boxHalf.x,
                     std::min(localStart.y, localEnd.y) - boxHalf.y,
                     std::min(localStart.z, localEnd.z) - boxHalf.z};
  const Vec3 hullHigh{std::max(localStart.x, localEnd.x) + boxHalf.x,
                      std::max(localStart.y, localEnd.y) + boxHalf.y,
                      std::max(localStart.z, localEnd.z) + boxHalf.z};
  const bool hullUsable = isFinite(hullLow) && isFinite(hullHigh);

  MeshAabbHit best;
  bool found = false;
  usize bestIndex = 0;
  std::vector<usize> stack{0U};
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    if (hullUsable) {
      const Bounds& bounds = node.bounds;
      if (hullHigh.x < bounds.low.x || hullLow.x > bounds.high.x ||
          hullHigh.y < bounds.low.y || hullLow.y > bounds.high.y ||
          hullHigh.z < bounds.low.z || hullLow.z > bounds.high.z)
        continue;
    }
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize triangleIndex = order_[i];
      const CollisionTriangle& tri = triangles_[triangleIndex];
      const CollisionTriangle world{pose.position + rotation.rotate(tri.a), pose.position + rotation.rotate(tri.b),
                                    pose.position + rotation.rotate(tri.c)};
      MeshAabbHit candidate;
      const MeshSweepStatus status = sweepAabbTriangle(center, halfExtents, boxDelta, world, meshDelta, candidate);
      if (status == MeshSweepStatus::Invalid) return status;
      if (status == MeshSweepStatus::Hit &&
          (!found || candidate.time < best.time ||
           (candidate.time == best.time && triangleIndex < bestIndex))) {
        best = candidate;
        found = true;
        bestIndex = triangleIndex;
      }
    }
  }
  if (!found) return MeshSweepStatus::Miss;
  hit = best;
  return MeshSweepStatus::Hit;
}

namespace {
// Reproduce the leading world-axis SAT rejection for a static query, but only
// after the same upfront validations as sweepAabbTriangle. Fall back to the
// full routine for all unusual numeric inputs and for overlapping bounds.
bool separatedStaticAabbOnWorldAxis(const Vec3& center, const Vec3& half, const CollisionTriangle& tri) {
  if (!isFinite(tri.a) || !isFinite(tri.b) || !isFinite(tri.c)) return false;
  const Vec3 edges[3] = {tri.b-tri.a,tri.c-tri.b,tri.a-tri.c};
  const f64 normalSq = cross(edges[0],edges[1]).lengthSquared();
  if (!std::isfinite(normalSq) || normalSq <= kDegenerate) return false;
  for (const Vec3& edge : edges) {
    const f64 length = std::hypot(edge.x,edge.y,edge.z);
    if (!std::isfinite(length) || length <= 0.0) return false;
  }
  const Vec3 relative[3] = {tri.a-center,tri.b-center,tri.c-center};
  if (!isFinite(relative[0]) || !isFinite(relative[1]) || !isFinite(relative[2])) return false;
  for (usize axis=0; axis<3U; ++axis) {
    const f64 p0=component(relative[0],axis),p1=component(relative[1],axis),p2=component(relative[2],axis);
    const f64 low=std::min({p0,p1,p2}),high=std::max({p0,p1,p2}),extent=component(half,axis);
    // The full routine checks both depth expressions before declaring Miss.
    if (!std::isfinite(high+extent) || !std::isfinite(extent-low)) return false;
    if (low>extent || high < -extent) return true;
  }
  return false;
}
} // namespace

MeshSweepStatus TriangleCollisionMesh::deepestAabbContactAtPose(const TriangleMeshPose& pose, const Vec3& center,
                                                               const Vec3& halfExtents, MeshAabbHit& hit) const {
  Quat rotation;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(center) || !isFinite(halfExtents) ||
      halfExtents.x <= 0.0 || halfExtents.y <= 0.0 || halfExtents.z <= 0.0 ||
      !normalizedRotation(pose.rotation,rotation)) return MeshSweepStatus::Invalid;
  // BVH traversal with the same conservative local-space hull as
  // sweepAabbAtPose (static box: no sweep range). Only definitely separated
  // nodes are skipped, so the deepest-penetration result, the Indeterminate
  // and Invalid propagation and the ascending-index tie-break are exactly
  // those of a full triangle scan.
  const Mat4 rotationMatrix = rotation.toMat4();
  const Vec3 localCenter = rotationMatrix.transposed() * (center - pose.position);
  const Vec3 boxHalf{std::abs(rotationMatrix.at(0, 0)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 0)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 0)) * halfExtents.z,
                     std::abs(rotationMatrix.at(0, 1)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 1)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 1)) * halfExtents.z,
                     std::abs(rotationMatrix.at(0, 2)) * halfExtents.x +
                         std::abs(rotationMatrix.at(1, 2)) * halfExtents.y +
                         std::abs(rotationMatrix.at(2, 2)) * halfExtents.z};
  const Vec3 hullLow{localCenter.x - boxHalf.x, localCenter.y - boxHalf.y,
                     localCenter.z - boxHalf.z};
  const Vec3 hullHigh{localCenter.x + boxHalf.x, localCenter.y + boxHalf.y,
                      localCenter.z + boxHalf.z};
  const bool hullUsable = isFinite(hullLow) && isFinite(hullHigh);

  MeshAabbHit best;
  bool found = false;
  usize bestIndex = 0;
  std::vector<usize> stack{0U};
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    if (hullUsable) {
      const Bounds& bounds = node.bounds;
      if (hullHigh.x < bounds.low.x || hullLow.x > bounds.high.x ||
          hullHigh.y < bounds.low.y || hullLow.y > bounds.high.y ||
          hullHigh.z < bounds.low.z || hullLow.z > bounds.high.z)
        continue;
    }
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize triangleIndex = order_[i];
      const CollisionTriangle& tri = triangles_[triangleIndex];
      const CollisionTriangle world{pose.position + rotation.rotate(tri.a),pose.position + rotation.rotate(tri.b),pose.position + rotation.rotate(tri.c)};
      if (separatedStaticAabbOnWorldAxis(center,halfExtents,world)) continue;
      MeshAabbHit candidate;
      const MeshSweepStatus status = sweepAabbTriangle(center,halfExtents,{},world,{},candidate);
      if (status == MeshSweepStatus::Invalid || status == MeshSweepStatus::Indeterminate) return status;
      if (status == MeshSweepStatus::Hit &&
          (!found || candidate.penetration > best.penetration ||
           (candidate.penetration == best.penetration && triangleIndex < bestIndex))) {
        best = candidate;
        found = true;
        bestIndex = triangleIndex;
      }
    }
  }
  if (!found) return MeshSweepStatus::Miss;
  hit = best;
  return MeshSweepStatus::Hit;
}

MeshSweepStatus TriangleCollisionMesh::sweepAabbRotating(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                                         const Vec3& center, const Vec3& halfExtents,
                                                         const Vec3& boxDelta, const Vec3& meshDelta,
                                                         MeshAabbHit& hit, u32 maxIterations) const {
  Quat rotation;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(axis) || !isFinite(center) ||
      !isFinite(halfExtents) || halfExtents.x <= 0.0 || halfExtents.y <= 0.0 || halfExtents.z <= 0.0 ||
      !isFinite(boxDelta) || !isFinite(meshDelta) || !std::isfinite(angle) || std::abs(angle) > kPi ||
      maxIterations == 0U || maxIterations > 4096U || !normalizedRotation(pose.rotation,rotation))
    return MeshSweepStatus::Invalid;
  if (angle == 0.0) return sweepAabbAtPose(pose,center,halfExtents,boxDelta,meshDelta,hit);
  const f64 axisLength = std::hypot(axis.x,axis.y,axis.z);
  const Vec3 relativeDelta = meshDelta-boxDelta;
  const f64 linearSpeed = std::hypot(relativeDelta.x,relativeDelta.y,relativeDelta.z);
  if (!std::isfinite(axisLength) || axisLength < 1e-12 || !std::isfinite(linearSpeed))
    return MeshSweepStatus::Invalid;
  const Vec3 unitAxis = axis / axisLength;
  constexpr f64 tolerance = 1e-7;
  // The acceptance test has a tiny roundoff margin; the expanded box must
  // include that margin too, otherwise an accepted gap can still miss.
  constexpr f64 expandedTolerance = tolerance * (1.0 + 1e-5);
  const Vec3 enlarged = halfExtents + Vec3{expandedTolerance,expandedTolerance,expandedTolerance};
  if (!isFinite(enlarged)) return MeshSweepStatus::Invalid;
  bool found = false;
  MeshAabbHit best;
  f64 earliestUncertain = std::numeric_limits<f64>::infinity();
  for (const CollisionTriangle& local : triangles_) {
    const Vec3 vertices[3] = {rotation.rotate(local.a), rotation.rotate(local.b), rotation.rotate(local.c)};
    f64 maxRadius = 0.0;
    for (const Vec3& point : vertices) {
      const Vec3 radial = point - unitAxis * dot(unitAxis,point);
      const f64 distance = std::hypot(radial.x,radial.y,radial.z);
      if (!std::isfinite(distance)) return MeshSweepStatus::Invalid;
      maxRadius = std::max(maxRadius,distance);
    }
    const f64 speedBound = (linearSpeed + std::abs(angle)*maxRadius) * (1.0 + 1e-12);
    if (!std::isfinite(speedBound)) return MeshSweepStatus::Invalid;
    bool resolved = false;
    f64 t = 0.0;
    for (u32 iteration = 0U; iteration < maxIterations; ++iteration) {
      const Quat at = Quat::fromAxisAngle(unitAxis,angle*t) * rotation;
      const Vec3 origin = pose.position + meshDelta*t;
      const CollisionTriangle world{origin + at.rotate(local.a), origin + at.rotate(local.b), origin + at.rotate(local.c)};
      const Vec3 boxCenter = center + boxDelta*t;
      f64 gap = 0.0;
      if (!isFinite(origin) || !isFinite(boxCenter) || !triangleAabbGap(world,boxCenter,halfExtents,gap))
        return MeshSweepStatus::Invalid;
      if (gap <= tolerance * (1.0 + 1e-6)) {
        MeshAabbHit candidate;
        const MeshSweepStatus exact = sweepAabbTriangle(boxCenter,halfExtents,{},world,{},candidate);
        if (exact == MeshSweepStatus::Invalid) return MeshSweepStatus::Invalid;
        if (exact == MeshSweepStatus::Miss) {
          const MeshSweepStatus approximate = sweepAabbTriangle(boxCenter,enlarged,{},world,{},candidate);
          if (approximate != MeshSweepStatus::Hit) return MeshSweepStatus::Invalid;
          candidate.penetration = 0.0;
        }
        candidate.time = t;
        if (!found || t < best.time) { best = candidate; found = true; }
        resolved = true;
        break;
      }
      const f64 remainingGap = gap - tolerance;
      if (t >= 1.0 || speedBound <= 0.0 || remainingGap > speedBound * (1.0-t)) {
        resolved = true;
        break;
      }
      const f64 next = t + remainingGap / speedBound;
      if (!(next > t)) break;
      t = std::min(next,1.0);
    }
    if (!resolved) earliestUncertain = std::min(earliestUncertain,t);
  }
  if (std::isfinite(earliestUncertain) && (!found || earliestUncertain <= best.time))
    return MeshSweepStatus::Indeterminate;
  if (!found) return MeshSweepStatus::Miss;
  hit = best;
  return MeshSweepStatus::Hit;
}

MeshSweepStatus TriangleCollisionMesh::sweepSphereRotating(
    const TriangleMeshPose& pose, const Vec3& axis, f64 angle, const Vec3& start, f64 radius,
    const Vec3& sphereDelta, const Vec3& meshDelta, SphereTriangleHit& hit,
    u32 maxIterations, usize* testedTriangles) const {
  if (testedTriangles != nullptr) *testedTriangles = 0U;
  Quat rotation;
  if (nodes_.empty() || !isFinite(pose.position) || !isFinite(start) || !isFinite(sphereDelta) ||
      !isFinite(meshDelta) || !isFinite(axis) || !std::isfinite(radius) || !(radius > 0.0) ||
      !std::isfinite(radius * radius) || radius * radius == 0.0 || !std::isfinite(angle) ||
      std::abs(angle) > kPi || maxIterations == 0U || maxIterations > 4096U ||
      !normalizedRotation(pose.rotation, rotation)) return MeshSweepStatus::Invalid;
  const Vec3 localStart = rotation.conjugated().rotate(start - pose.position);
  const Vec3 localMotion = rotation.conjugated().rotate(sphereDelta - meshDelta);
  const Vec3 end = localStart + localMotion;
  if (!isFinite(localStart) || !isFinite(localMotion) || !isFinite(end)) return MeshSweepStatus::Invalid;
  if (angle == 0.0) {
    // The legacy fixed-orientation query returns bool for both arithmetic
    // failure and a miss. Its quadratic narrow phase has fourth-order terms;
    // reject extreme magnitudes here instead of turning overflow into Miss.
    const f64 safeMagnitude = std::sqrt(std::sqrt(std::numeric_limits<f64>::max())) / 64.0;
    const auto withinRange = [safeMagnitude](const Vec3& v) {
      return isFinite(v) && std::abs(v.x) <= safeMagnitude && std::abs(v.y) <= safeMagnitude &&
             std::abs(v.z) <= safeMagnitude;
    };
    const Vec3 grow{radius, radius, radius};
    if (!withinRange(pose.position) || !withinRange(localStart) || !withinRange(localMotion) ||
        (localMotion.lengthSquared() == 0.0 && (localMotion.x != 0.0 || localMotion.y != 0.0 || localMotion.z != 0.0)) ||
        !withinRange(sphereDelta) || !withinRange(meshDelta) || radius > safeMagnitude ||
        !withinRange(nodes_[0].bounds.low) || !withinRange(nodes_[0].bounds.high) ||
        !isFinite(rotation.conjugated().rotate(sphereDelta)) ||
        !isFinite(rotation.conjugated().rotate(meshDelta)) ||
        !isFinite(minimum(localStart, end) - grow) || !isFinite(maximum(localStart, end) + grow))
      return MeshSweepStatus::Invalid;
    return sweepSphereAtPose(pose, start, radius, sphereDelta, meshDelta, hit, testedTriangles)
               ? MeshSweepStatus::Hit : MeshSweepStatus::Miss;
  }
  const f64 axisLength = std::hypot(axis.x, axis.y, axis.z);
  if (!std::isfinite(axisLength) || axisLength < 1e-12) return MeshSweepStatus::Invalid;
  const Vec3 worldAxis = axis / axisLength;
  const Vec3 localAxis = rotation.conjugated().rotate(worldAxis);
  if (!isFinite(localAxis)) return MeshSweepStatus::Invalid;
  const f64 linearSpeed = std::hypot(localMotion.x, localMotion.y, localMotion.z);
  if (!std::isfinite(linearSpeed)) return MeshSweepStatus::Invalid;
  // Do not let the absolute proximity margin dwarf a small sphere. Tighter
  // tolerance can require more iterations; preserve Indeterminate on exhaustion.
  const f64 tolerance = std::min(1e-7, radius * 1e-6);
  const f64 expandedTolerance = tolerance * (1.0 + 1e-6);
  const Vec3 pathLow = minimum(localStart, end), pathHigh = maximum(localStart, end);
  // In the co-rotating frame the triangle is fixed. The relative center's
  // speed is bounded by |linear motion| + |angle| * max(|start|, |end|).
  // The endpoint maximum bounds the entire linear segment by convexity.
  // Full norms avoid cancellation in a radial projection; if the bound is
  // not representable, retain the original per-triangle bound instead.
  const f64 startNorm = std::hypot(localStart.x, localStart.y, localStart.z);
  const f64 endNorm = std::hypot(end.x, end.y, end.z);
  const f64 centerRadiusBound = std::max(startNorm, endNorm);
  const f64 centerSpeedBound = (linearSpeed + std::abs(angle) * centerRadiusBound) * (1.0 + 1e-12);
  const f64 arcFactor = 2.0 * std::sin(std::abs(angle) * 0.5);
  const auto overlaps = [&](const Bounds& b, bool& valid) {
    // Every point of this AABB has norm <= the farthest corner's norm.
    // Under rotation through <= pi it moves no farther than this chord bound.
    const Vec3 far{std::max(std::abs(b.low.x), std::abs(b.high.x)),
                   std::max(std::abs(b.low.y), std::abs(b.high.y)),
                   std::max(std::abs(b.low.z), std::abs(b.high.z))};
    const f64 extent = std::hypot(far.x, far.y, far.z) * arcFactor + radius + expandedTolerance;
    if (!std::isfinite(extent)) { valid = false; return false; }
    return !(pathHigh.x < b.low.x - extent || pathLow.x > b.high.x + extent ||
             pathHigh.y < b.low.y - extent || pathLow.y > b.high.y + extent ||
             pathHigh.z < b.low.z - extent || pathLow.z > b.high.z + extent);
  };

  std::vector<usize> stack{0U};
  f64 earliestUncertain = std::numeric_limits<f64>::infinity();
  bool found = false;
  usize bestIndex = 0U;
  SphereTriangleHit best;
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    bool valid = true;
    if (!overlaps(node.bounds, valid)) {
      if (!valid) return MeshSweepStatus::Invalid;
      continue;
    }
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize index = order_[i];
      if (!overlaps(bounds_[index], valid)) {
        if (!valid) return MeshSweepStatus::Invalid;
        continue;
      }
      if (testedTriangles != nullptr) ++*testedTriangles;
      const CollisionTriangle& tri = triangles_[index];
      const auto radial = [&localAxis](const Vec3& p) {
        const Vec3 r = p - localAxis * dot(localAxis, p);
        return std::hypot(r.x, r.y, r.z);
      };
      const f64 maxRadius = std::max(radial(tri.a), std::max(radial(tri.b), radial(tri.c)));
      // Round upward slightly so floating-point error does not make this
      // theoretical upper bound smaller than the actual relative speed.
      const f64 triangleSpeedBound = (linearSpeed + std::abs(angle) * maxRadius) * (1.0 + 1e-12);
      if (!std::isfinite(triangleSpeedBound)) return MeshSweepStatus::Invalid;
      // Both are upper bounds on closing speed, so their minimum is also an
      // upper bound. Preserve the old bound when the center bound overflows.
      const f64 speedBound = std::isfinite(centerSpeedBound)
                                 ? std::min(triangleSpeedBound, centerSpeedBound) : triangleSpeedBound;
      f64 t = 0.0;
      bool resolved = false;
      for (u32 iteration = 0U; iteration < maxIterations; ++iteration) {
        const Quat backwards = Quat::fromAxisAngle(localAxis, -angle * t);
        const Vec3 center = backwards.rotate(localStart + localMotion * t);
        const Vec3 point = closestPoint(center, tri);
        const Vec3 gapVector = center - point;
        const f64 distance = std::hypot(gapVector.x, gapVector.y, gapVector.z);
        if (!isFinite(center) || !isFinite(point) || !std::isfinite(distance)) return MeshSweepStatus::Invalid;
        const f64 gap = distance - radius;
        if (gap <= expandedTolerance) {
          const Quat at = rotation * Quat::fromAxisAngle(localAxis, angle * t);
          Vec3 localNormal;
          if (distance > 0.0) {
            localNormal = directionOfNonzero(gapVector);
          } else {
            localNormal = cross(tri.b - tri.a, tri.c - tri.a).normalized();
            const Vec3 worldPointOffset = at.rotate(point);
            const Vec3 relativeVelocity = sphereDelta - meshDelta - cross(worldAxis, worldPointOffset) * angle;
            if (dot(at.rotate(localNormal), relativeVelocity) > 0.0) localNormal = -localNormal;
          }
          const SphereTriangleHit candidate{t, pose.position + meshDelta * t + at.rotate(point),
                                            at.rotate(localNormal)};
          if (!isFinite(candidate.point) || !isFinite(candidate.normal)) return MeshSweepStatus::Invalid;
          if (!found || t < best.time || (t == best.time && index < bestIndex)) {
            found = true; bestIndex = index; best = candidate;
          }
          resolved = true;
          break;
        }
        // The distance cannot close faster than either speed bound above.
        // This makes the advance conservative even when both ends miss,
        // subject to the documented floating-point limitations.
        const f64 remainingGap = gap - tolerance;
        if (t >= 1.0 || speedBound <= 0.0 || remainingGap > speedBound * (1.0 - t)) {
          resolved = true;
          break;
        }
        const f64 next = t + remainingGap / speedBound;
        if (!(next > t)) break;
        t = std::min(next, 1.0);
      }
      if (!resolved) earliestUncertain = std::min(earliestUncertain, t);
    }
  }
  if (std::isfinite(earliestUncertain) && (!found || earliestUncertain <= best.time))
    return MeshSweepStatus::Indeterminate;
  if (!found) return MeshSweepStatus::Miss;
  hit = best;
  return MeshSweepStatus::Hit;
}

MeshSweepStatus TriangleCollisionMesh::closestSphereContactAtPose(const TriangleMeshPose& pose, const Vec3& center,
                                                                   f64 radius, f64 maxDistance,
                                                                   MeshSphereContact& contact) const {
  Quat rotation;
  const f64 threshold = radius + maxDistance;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(center) ||
      !std::isfinite(radius) || radius <= 0.0 || !std::isfinite(maxDistance) || maxDistance < 0.0 ||
      !std::isfinite(threshold) || !normalizedRotation(pose.rotation, rotation)) return MeshSweepStatus::Invalid;
  const Vec3 localCenter = rotation.conjugated().rotate(center - pose.position);
  if (!isFinite(localCenter)) return MeshSweepStatus::Invalid;
  f64 nearest = std::numeric_limits<f64>::infinity();
  Vec3 nearestPoint{}, nearestNormal{};
  bool found = false;
  usize bestIndex = 0U;
  std::vector<usize> stack{0U};
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    const f64 limit = found ? nearest : threshold;
    const auto gap = [](f64 p, f64 lo, f64 hi) { return p < lo ? lo - p : (p > hi ? p - hi : 0.0); };
    const f64 bound = std::hypot(gap(localCenter.x, node.bounds.low.x, node.bounds.high.x),
                                 gap(localCenter.y, node.bounds.low.y, node.bounds.high.y),
                                 gap(localCenter.z, node.bounds.low.z, node.bounds.high.z));
    if (!std::isfinite(bound)) return MeshSweepStatus::Invalid;
    if (bound > limit) continue;
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize index = order_[i];
      const CollisionTriangle& tri = triangles_[index];
      const Vec3 point = closestPoint(localCenter, tri);
      const Vec3 delta = localCenter - point;
      const f64 distance = std::hypot(delta.x, delta.y, delta.z);
      if (!isFinite(point) || !std::isfinite(distance)) return MeshSweepStatus::Invalid;
      if (distance <= threshold && (!found || distance < nearest || (distance == nearest && index < bestIndex))) {
        nearest = distance;
        nearestPoint = point;
        if (distance > 0.0) {
          nearestNormal = directionOfNonzero(delta);
        } else {
          nearestNormal = cross(tri.b - tri.a, tri.c - tri.a).normalized();
        }
        if (!isFinite(nearestNormal)) return MeshSweepStatus::Invalid;
        bestIndex = index;
        found = true;
      }
    }
  }
  if (!found) return MeshSweepStatus::Miss;
  const MeshSphereContact result{pose.position + rotation.rotate(nearestPoint), rotation.rotate(nearestNormal),
                                 nearest - radius};
  if (!isFinite(result.point) || !isFinite(result.normal) || !std::isfinite(result.signedGap))
    return MeshSweepStatus::Invalid;
  contact = result;
  return MeshSweepStatus::Hit;
}

MeshSweepStatus TriangleCollisionMesh::sweepPlaneAtPoseChecked(const TriangleMeshPose& pose, const Vec3& planeNormal,
                                             f64 planeOffset, const Vec3& meshDelta, MeshPlaneHit& hit,
                                             usize* testedTriangles) const {
  if (testedTriangles != nullptr) *testedTriangles = 0U;
  Quat rotation;
  if (nodes_.empty() || !isFinite(pose.position) || !isFinite(planeNormal) || !isFinite(planeOffset) ||
      !isFinite(meshDelta) || !normalizedRotation(pose.rotation, rotation)) return MeshSweepStatus::Invalid;
  const f64 length = std::hypot(planeNormal.x, planeNormal.y, planeNormal.z);
  if (!std::isfinite(length) || length < 1e-12) return MeshSweepStatus::Invalid;
  const Vec3 normal = planeNormal / length;
  const f64 offset = planeOffset / length;
  const Vec3 localNormal = rotation.conjugated().rotate(normal);
  const f64 originDistance = dot(normal, pose.position) - offset;
  if (!std::isfinite(originDistance) || !isFinite(localNormal)) return MeshSweepStatus::Invalid;

  // The minimum projection of each BVH AABB bounds every vertex it contains.
  // The leaf scan finds an actual vertex, not a point on the mesh's AABB.
  const auto lowerBound = [&localNormal](const Bounds& b) {
    return localNormal.x * (localNormal.x >= 0.0 ? b.low.x : b.high.x) +
           localNormal.y * (localNormal.y >= 0.0 ? b.low.y : b.high.y) +
           localNormal.z * (localNormal.z >= 0.0 ? b.low.z : b.high.z);
  };
  std::vector<usize> stack{0U};
  f64 best = std::numeric_limits<f64>::infinity();
  Vec3 vertex{};
  usize bestIndex = 0U, bestVertex = 0U;
  bool found = false;
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    const f64 bound = lowerBound(node.bounds);
    if (!std::isfinite(bound)) return MeshSweepStatus::Invalid;
    // A little roundoff tolerance protects against pruning a true equal support.
    if (found && bound > best + 1e-12 * (1.0 + std::abs(best))) continue;
    if (!node.leaf) { stack.push_back(node.right); stack.push_back(node.left); continue; }
    for (usize i = node.begin; i < node.end; ++i) {
      const usize index = order_[i];
      if (testedTriangles != nullptr) ++*testedTriangles;
      const CollisionTriangle& tri = triangles_[index];
      const Vec3 points[3] = {tri.a, tri.b, tri.c};
      for (usize j = 0U; j < 3U; ++j) {
        const f64 projection = dot(localNormal, points[j]);
        if (!std::isfinite(projection)) return MeshSweepStatus::Invalid;
        if (!found || projection < best ||
            (projection == best && (index < bestIndex || (index == bestIndex && j < bestVertex)))) {
          found = true; best = projection; vertex = points[j]; bestIndex = index; bestVertex = j;
        }
      }
    }
  }
  if (!found) return MeshSweepStatus::Invalid;
  const f64 distance = originDistance + best;
  const f64 approach = dot(normal, meshDelta);
  if (!std::isfinite(distance) || !std::isfinite(approach)) return MeshSweepStatus::Invalid;
  f64 time = 0.0;
  if (distance > 0.0) {
    if (!(approach < 0.0)) return MeshSweepStatus::Miss;
    time = -distance / approach;
    if (!(time >= 0.0 && time <= 1.0)) return MeshSweepStatus::Miss;
  }
  const Vec3 point = pose.position + rotation.rotate(vertex) + meshDelta * time;
  if (!isFinite(point)) return MeshSweepStatus::Invalid;
  hit = MeshPlaneHit{time, point, normal, distance};
  return MeshSweepStatus::Hit;
}

MeshSweepStatus TriangleCollisionMesh::sweepPlaneRotatingChecked(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                               const Vec3& planeNormal, f64 planeOffset, const Vec3& meshDelta,
                                               MeshPlaneHit& hit) const {
  if (!std::isfinite(angle) || std::abs(angle) > kPi) return MeshSweepStatus::Invalid;
  if (angle == 0.0) return sweepPlaneAtPoseChecked(pose, planeNormal, planeOffset, meshDelta, hit);
  Quat rotation;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(axis) || !isFinite(planeNormal) ||
      !isFinite(planeOffset) || !isFinite(meshDelta) || !normalizedRotation(pose.rotation, rotation)) return MeshSweepStatus::Invalid;
  const f64 axisLength = std::hypot(axis.x, axis.y, axis.z);
  const f64 normalLength = std::hypot(planeNormal.x, planeNormal.y, planeNormal.z);
  if (!std::isfinite(axisLength) || axisLength < 1e-12 || !std::isfinite(normalLength) || normalLength < 1e-12)
    return MeshSweepStatus::Invalid;
  const Vec3 unitAxis = axis / axisLength;
  const Vec3 normal = planeNormal / normalLength;
  const f64 originDistance = dot(normal, pose.position) - planeOffset / normalLength;
  const f64 translation = dot(normal, meshDelta);
  if (!std::isfinite(originDistance) || !std::isfinite(translation)) return MeshSweepStatus::Invalid;

  f64 earliest = std::numeric_limits<f64>::infinity();
  f64 initialMinimum = std::numeric_limits<f64>::infinity();
  f64 earliestInitial = std::numeric_limits<f64>::infinity();
  Vec3 earliestPoint{};
  // Up to 1 nm of distance is treated as contact, including a tangency. This
  // tolerance also keeps rounding at an analytically found minimum safe.
  constexpr f64 tolerance = 1e-9;
  for (const CollisionTriangle& triangle : triangles_) {
    const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
    for (const Vec3& local : points) {
      const Vec3 v = rotation.rotate(local);
      const Vec3 parallel = unitAxis * dot(unitAxis, v);
      const Vec3 perp = v - parallel;
      const Vec3 sideways = cross(unitAxis, v);
      const f64 a = originDistance + dot(normal, parallel);
      const f64 b = dot(normal, perp);
      const f64 c = dot(normal, sideways);
      if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c)) return MeshSweepStatus::Invalid;
      const auto distance = [=](f64 t) {
        return a + translation * t + b * std::cos(angle * t) + c * std::sin(angle * t);
      };
      const f64 initial = distance(0.0);
      if (!std::isfinite(initial)) return MeshSweepStatus::Invalid;
      initialMinimum = std::min(initialMinimum, initial);
      f64 candidate = std::numeric_limits<f64>::infinity();
      if (initial <= 0.0) {
        candidate = 0.0;
      } else {
        // Between successive extrema the distance is monotonic. Test each
        // extremum, not just endpoints: a rotating post may dip into ground
        // and come out again in the same step.
        std::array<f64, 12U> times{};
        times[0] = 0.0;
        times[1] = 1.0;
        usize timeCount = 2U;
        const f64 amplitude = std::hypot(b, c);
        if (!std::isfinite(amplitude)) return MeshSweepStatus::Invalid;
        if (amplitude > 0.0) {
          const f64 ratio = -translation / (angle * amplitude);
          if (std::isfinite(ratio) && ratio >= -1.0 && ratio <= 1.0) {
            const f64 alpha = std::acos(ratio);
            const f64 phase = std::atan2(b, c);
            for (int k = -2; k <= 2; ++k) {
              const f64 turn = static_cast<f64>(k) * (2.0 * kPi);
              const f64 options[2] = {alpha - phase + turn, -alpha - phase + turn};
              for (const f64 u : options) {
                const f64 t = u / angle;
                if (t > 0.0 && t < 1.0) times[timeCount++] = t;
              }
            }
          }
        }
        std::sort(times.begin(), times.begin() + static_cast<std::ptrdiff_t>(timeCount));
        for (usize i = 1U; i < timeCount; ++i) {
          const f64 endpoint = distance(times[i]);
          if (!std::isfinite(endpoint)) return MeshSweepStatus::Invalid;
          if (endpoint <= tolerance) {
            f64 low = times[i - 1U], high = times[i];
            // Stop at the first contact within the stated distance tolerance.
            for (int iteration = 0; iteration < 60; ++iteration) {
              const f64 mid = (low + high) * 0.5;
              if (distance(mid) <= tolerance) high = mid; else low = mid;
            }
            candidate = high;
            break;
          }
        }
      }
      if (candidate < earliest || (candidate == 0.0 && earliest == 0.0 && initial < earliestInitial)) {
        const f64 u = angle * candidate;
        const Vec3 point = pose.position + meshDelta * candidate + parallel +
                           perp * std::cos(u) + sideways * std::sin(u);
        if (!isFinite(point)) return MeshSweepStatus::Invalid;
        earliest = candidate;
        earliestInitial = initial;
        earliestPoint = point;
      }
    }
  }
  if (!std::isfinite(initialMinimum)) return MeshSweepStatus::Invalid;
  if (!std::isfinite(earliest)) return MeshSweepStatus::Miss;
  hit = MeshPlaneHit{earliest, earliestPoint, normal, initialMinimum};
  return MeshSweepStatus::Hit;
}
bool TriangleCollisionMesh::sweepPlaneAtPose(const TriangleMeshPose& pose, const Vec3& planeNormal,
                                             f64 planeOffset, const Vec3& meshDelta, MeshPlaneHit& hit,
                                             usize* testedTriangles) const {
  return sweepPlaneAtPoseChecked(pose, planeNormal, planeOffset, meshDelta, hit, testedTriangles) ==
         MeshSweepStatus::Hit;
}

bool TriangleCollisionMesh::sweepPlaneRotating(const TriangleMeshPose& pose, const Vec3& axis, f64 angle,
                                               const Vec3& planeNormal, f64 planeOffset, const Vec3& meshDelta,
                                               MeshPlaneHit& hit) const {
  return sweepPlaneRotatingChecked(pose, axis, angle, planeNormal, planeOffset, meshDelta, hit) ==
         MeshSweepStatus::Hit;
}


MeshSweepStatus TriangleCollisionMesh::planeContactManifold(const TriangleMeshPose& pose, const Vec3& planeNormal,
                                                            f64 planeOffset, f64 maxDistance,
                                                            std::vector<MeshPlaneContact>& contacts) const {
  Quat rotation;
  if (triangles_.empty() || !isFinite(pose.position) || !isFinite(planeNormal) || !std::isfinite(planeOffset) ||
      !std::isfinite(maxDistance) || maxDistance < 0.0 || !normalizedRotation(pose.rotation, rotation))
    return MeshSweepStatus::Invalid;
  const f64 length = std::hypot(planeNormal.x, planeNormal.y, planeNormal.z);
  if (!std::isfinite(length) || length < 1e-12) return MeshSweepStatus::Invalid;
  const Vec3 n = planeNormal / length;
  const f64 offset = planeOffset / length;
  const Vec3 helper = std::abs(n.x) < 0.9 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
  const Vec3 u = cross(n, helper).normalized();
  const Vec3 v = cross(n, u);
  const Vec3 directions[5] = {-n, u + v, u - v, -u + v, -u - v};
  // Break face-aligned extrema ties in a consistent cyclic direction. Without
  // this, several directions can select the same corner of a rotated square.
  const Vec3 tieDirections[5] = {{}, u - v, -u - v, u + v, -u + v};
  MeshPlaneContact selected[5];
  f64 scores[5]{};
  f64 tieScores[5]{};
  bool selectedAny = false;
  for (const CollisionTriangle& triangle : triangles_) {
    const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
    for (const Vec3& local : points) {
      const Vec3 relative = rotation.rotate(local);
      const Vec3 point = pose.position + relative;
      const f64 distance = dot(n, point) - offset;
      if (!isFinite(point) || !std::isfinite(distance)) return MeshSweepStatus::Invalid;
      if (distance > maxDistance) continue;
      for (usize i = 0U; i < 5U; ++i) {
        // Projection relative to the mesh origin avoids large world offsets
        // disturbing the tie-breaking of a small footprint.
        const f64 score = i == 0U ? -distance : dot(directions[i], relative);
        const f64 tieScore = dot(tieDirections[i], relative);
        if (!std::isfinite(score) || !std::isfinite(tieScore)) return MeshSweepStatus::Invalid;
        const f64 tolerance = i == 0U ? 0.0 : 1e-12 * std::max({1.0, std::abs(score), std::abs(scores[i])});
        if (!selectedAny || score > scores[i] + tolerance ||
            (i != 0U && std::abs(score - scores[i]) <= tolerance && tieScore > tieScores[i])) {
          scores[i] = score;
          tieScores[i] = tieScore;
          selected[i] = MeshPlaneContact{point, distance};
        }
      }
      selectedAny = true;
    }
  }
  if (!selectedAny) return MeshSweepStatus::Miss;
  std::vector<MeshPlaneContact> output;
  output.reserve(5U);
  for (const MeshPlaneContact& contact : selected) {
    bool duplicate = false;
    for (const MeshPlaneContact& existing : output) {
      const Vec3 delta = contact.point - existing.point;
      if (std::hypot(delta.x, delta.y, delta.z) <= 1e-9) { duplicate = true; break; }
    }
    if (!duplicate) output.push_back(contact);
  }
  contacts = std::move(output);
  return MeshSweepStatus::Hit;
}
}  // namespace kimia
