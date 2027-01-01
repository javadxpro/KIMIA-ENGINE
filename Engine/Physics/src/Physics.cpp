#include <kimia/Physics.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kimia {

namespace {

constexpr f64 kEpsilon = 1e-12;

// Sequential-impulse solver tuning: 20 iterations of fresh contact
// resolution per step. Positional correction removes a fraction of the
// penetration per iteration, so stacked bodies converge without jitter;
// 20 iterations propagate the weight of a stack through the chain (each
// iteration halves the transferred residual, ~2^-20 of g*dt at the end).
constexpr u32 kSolverIterations = 20U;
constexpr f64 kPositionCorrection = 0.8;

f64 clampValue(f64 value, f64 lo, f64 hi) { return value < lo ? lo : (value > hi ? hi : value); }

// Closest point of `point` to the AABB(center, halfExtents).
Vec3 closestPointOnBox(const Vec3& point, const Vec3& center, const Vec3& halfExtents) {
  return Vec3{
      clampValue(point.x, center.x - halfExtents.x, center.x + halfExtents.x),
      clampValue(point.y, center.y - halfExtents.y, center.y + halfExtents.y),
      clampValue(point.z, center.z - halfExtents.z, center.z + halfExtents.z),
  };
}

// Sphere-vs-box contact. On success `normal` points from the sphere toward
// the box and `penetration` is the overlap depth. `embedded` is true when the
// sphere CENTER is inside the box (deep overlap): such contacts only correct
// position (exit through the top), never apply a velocity impulse.
bool sphereBoxContact(const Vec3& spherePos, f64 radius, const Vec3& boxPos, const Vec3& half, Vec3& normal,
                      f64& penetration, bool& embedded) {
  const Vec3 closest = closestPointOnBox(spherePos, boxPos, half);
  const Vec3 delta = spherePos - closest;  // points from the box toward the sphere
  const f64 distanceSquared = delta.lengthSquared();
  if (distanceSquared > radius * radius) return false;  // touching (== r^2) counts as contact
  embedded = false;
  if (distanceSquared > kEpsilon) {
    const f64 distance = std::sqrt(distanceSquared);
    normal = (delta / distance) * -1.0;  // flip: from the sphere toward the box
    penetration = radius - distance;
  } else {
    // Sphere center inside the box: exit UP through the top face. Exiting
    // along the nearest face would push the sphere down through the floor
    // plane when a box sits on the ground (the plane and the box then fight
    // and the sphere sinks), so the center-inside case always pops the
    // sphere out on top of the box. The solver moves the sphere along
    // -normal, so normal points back down into the box here.
    normal = Vec3{0.0, -1.0, 0.0};
    penetration = (boxPos.y + half.y - spherePos.y) + radius;
    embedded = true;
  }
  return true;
}

// Axis-aligned box-vs-box contact. On success `normal` points from A toward B.
bool boxBoxContact(const Vec3& posA, const Vec3& halfA, const Vec3& posB, const Vec3& halfB, Vec3& normal,
                   f64& penetration) {
  const f64 dx = halfA.x + halfB.x - std::abs(posB.x - posA.x);
  const f64 dy = halfA.y + halfB.y - std::abs(posB.y - posA.y);
  const f64 dz = halfA.z + halfB.z - std::abs(posB.z - posA.z);
  if (dx <= 0.0 || dy <= 0.0 || dz <= 0.0) return false;
  const Vec3 delta = posB - posA;
  if (dx <= dy && dx <= dz) {
    normal = Vec3{delta.x >= 0.0 ? 1.0 : -1.0, 0.0, 0.0};
    penetration = dx;
  } else if (dy <= dz) {
    normal = Vec3{0.0, delta.y >= 0.0 ? 1.0 : -1.0, 0.0};
    penetration = dy;
  } else {
    normal = Vec3{0.0, 0.0, delta.z >= 0.0 ? 1.0 : -1.0};
    penetration = dz;
  }
  return true;
}

// Constant-force tangential damping: decelerates by factor * g per second,
// never overshooting past zero (the ball/crate friction model).
// Removes `factor * g * dt` of tangential speed and RETURNS the velocity it took
// out, so a caller that integrates before it solves can undo the slip that step
// introduced (see applyPairFriction: static friction on a slope).
Vec3 dampTangential(Vec3& velocity, const Vec3& normal, f64 factor, f64 dt) {
  const Vec3 tangential = velocity - normal * kimia::dot(velocity, normal);
  const f64 speed = tangential.length();
  if (speed <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 deceleration = factor * kGravity * dt;
  const f64 scale = speed > deceleration ? 1.0 - deceleration / speed : 0.0;
  const Vec3 removed = tangential * (1.0 - scale);
  velocity -= removed;
  return removed;
}

// Stage 54 raycast grid: 4 m XZ cells (a football pitch is ~27x17 cells;
// a cover box registers in one or two). A box spanning more than
// kRayGridMaxCellsPerBox cells is "oversized" and tested by every ray —
// the brute-force side list, so a giant floor slab never explodes the
// index. Absurd coordinates (> 1e9 m) also go oversized; brute force
// stays correct there, the grid just declines to index them.
constexpr f64 kRayGridCellSize = 4.0;
constexpr usize kRayGridMaxCellsPerBox = 1024U;

inline i64 rayGridCellOf(f64 coordinate) {
  return static_cast<i64>(std::floor(coordinate / kRayGridCellSize));
}

inline u64 rayGridCellKey(i64 cellX, i64 cellZ) {
  return (static_cast<u64>(static_cast<u32>(cellX)) << 32U) | static_cast<u32>(cellZ);
}

bool rayGridIndexable(const Vec3& center, const Vec3& halfExtents) {
  const f64 sums[6] = {center.x, center.y, center.z, halfExtents.x, halfExtents.y, halfExtents.z};
  for (const f64 value : sums) {
    if (!std::isfinite(value) || std::abs(value) > 1e9) return false;
  }
  return true;
}

}  // namespace

PhysicsWorld::PhysicsWorld(f64 fixedDt, u32 maxStepsPerFrame)
    : fixedDt_(fixedDt), accumulator_(fixedDt, maxStepsPerFrame) {
  addCharacter(CharacterBody{});  // character 1: the player, always present
}

u32 PhysicsWorld::addSphere(const SphereBody& body) {
  const u32 id = nextId_;
  ++nextId_;
  spheres_.emplace(id, body);
  return id;
}

bool PhysicsWorld::removeSphere(u32 id) {
  sphereAttractors_.erase(id);
  return spheres_.erase(id) > 0U;
}

bool PhysicsWorld::setSphereAttractor(u32 id, const SphereAttractor& field) {
  if (spheres_.count(id) == 0U || !isFinite(field.target) || !isFinite(field.velocity) ||
      !std::isfinite(field.range) || !(field.range > 0.0) ||
      !std::isfinite(field.stiffness) || field.stiffness < 0.0 ||
      !std::isfinite(field.damping) || field.damping < 0.0 ||
      !std::isfinite(field.maxForce) || !(field.maxForce > 0.0)) return false;
  sphereAttractors_[id] = field;
  return true;
}

void PhysicsWorld::clearSphereAttractor(u32 id) { sphereAttractors_.erase(id); }

SphereBody* PhysicsWorld::sphere(u32 id) {
  const auto found = spheres_.find(id);
  return found == spheres_.end() ? nullptr : &found->second;
}

const SphereBody* PhysicsWorld::sphere(u32 id) const {
  const auto found = spheres_.find(id);
  return found == spheres_.end() ? nullptr : &found->second;
}

u32 PhysicsWorld::addDynamicBox(const DynamicBox& body) {
  const u32 id = nextId_;
  ++nextId_;
  dynamicBoxes_.emplace(id, body);
  return id;
}

bool PhysicsWorld::removeDynamicBox(u32 id) { return dynamicBoxes_.erase(id) > 0U; }

DynamicBox* PhysicsWorld::dynamicBox(u32 id) {
  const auto found = dynamicBoxes_.find(id);
  return found == dynamicBoxes_.end() ? nullptr : &found->second;
}

const DynamicBox* PhysicsWorld::dynamicBox(u32 id) const {
  const auto found = dynamicBoxes_.find(id);
  return found == dynamicBoxes_.end() ? nullptr : &found->second;
}

u32 PhysicsWorld::addPlane(f64 y) {
  const u32 id = nextId_;
  ++nextId_;
  planes_.emplace(id, StaticPlane{Vec3{0.0, 1.0, 0.0}, y});
  return id;
}

u32 PhysicsWorld::addSlope(const Vec3& normal, f64 offset) {
  const f64 length = normal.length();
  if (!(length > kEpsilon) || !std::isfinite(length)) return 0U;  // degenerate normal: no slope
  const u32 id = nextId_;
  ++nextId_;
  planes_.emplace(id, StaticPlane{normal / length, offset});
  return id;
}

u32 PhysicsWorld::addBox(const Vec3& center, const Vec3& halfExtents) {
  const u32 id = nextId_;
  ++nextId_;
  boxes_.emplace(id, StaticBox{center, halfExtents});
  gridRegisterBox(id, center, halfExtents);
  return id;
}

void PhysicsWorld::gridRegisterBox(u32 id, const Vec3& center, const Vec3& halfExtents) {
  // Every XZ cell the box's AABB overlaps; oversized or unindexable
  // boxes take the side list instead and are tested by every ray.
  if (rayGridIndexable(center, halfExtents)) {
    const i64 minCx = rayGridCellOf(center.x - halfExtents.x);
    const i64 maxCx = rayGridCellOf(center.x + halfExtents.x);
    const i64 minCz = rayGridCellOf(center.z - halfExtents.z);
    const i64 maxCz = rayGridCellOf(center.z + halfExtents.z);
    const f64 cells = (static_cast<f64>(maxCx) - static_cast<f64>(minCx) + 1.0) *
                      (static_cast<f64>(maxCz) - static_cast<f64>(minCz) + 1.0);
    if (cells <= static_cast<f64>(kRayGridMaxCellsPerBox)) {
      for (i64 cx = minCx; cx <= maxCx; ++cx) {
        for (i64 cz = minCz; cz <= maxCz; ++cz) {
          rayGrid_[rayGridCellKey(cx, cz)].push_back(id);
        }
      }
      return;
    }
  }
  oversizedBoxes_.push_back(id);
}

void PhysicsWorld::gridDeregisterBox(u32 id, const Vec3& center, const Vec3& halfExtents) {
  // The exact inverse of gridRegisterBox: the same indexability test and
  // cell range, so removal undoes registration cell for cell.
  if (rayGridIndexable(center, halfExtents)) {
    const i64 minCx = rayGridCellOf(center.x - halfExtents.x);
    const i64 maxCx = rayGridCellOf(center.x + halfExtents.x);
    const i64 minCz = rayGridCellOf(center.z - halfExtents.z);
    const i64 maxCz = rayGridCellOf(center.z + halfExtents.z);
    const f64 cells = (static_cast<f64>(maxCx) - static_cast<f64>(minCx) + 1.0) *
                      (static_cast<f64>(maxCz) - static_cast<f64>(minCz) + 1.0);
    if (cells <= static_cast<f64>(kRayGridMaxCellsPerBox)) {
      for (i64 cx = minCx; cx <= maxCx; ++cx) {
        for (i64 cz = minCz; cz <= maxCz; ++cz) {
          const auto cell = rayGrid_.find(rayGridCellKey(cx, cz));
          if (cell == rayGrid_.end()) continue;
          std::vector<u32>& ids = cell->second;
          const auto at = std::find(ids.begin(), ids.end(), id);
          if (at != ids.end()) ids.erase(at);
          if (ids.empty()) rayGrid_.erase(cell);
        }
      }
      return;
    }
  }
  const auto at = std::find(oversizedBoxes_.begin(), oversizedBoxes_.end(), id);
  if (at != oversizedBoxes_.end()) oversizedBoxes_.erase(at);
}

bool PhysicsWorld::removeBox(u32 id) {
  const auto found = boxes_.find(id);
  if (found == boxes_.end()) return false;
  gridDeregisterBox(id, found->second.center, found->second.halfExtents);
  boxes_.erase(found);
  return true;
}

void PhysicsWorld::clear() {
  disableMeshExperiment();
  spheres_.clear();
  sphereAttractors_.clear();
  dynamicBoxes_.clear();
  planes_.clear();
  boxes_.clear();
  rayGrid_.clear();  // stage 54: the grid dies with the boxes it indexes
  oversizedBoxes_.clear();
  // Characters: the extra players go away, but player 1 is KEPT as it is.
  // clear() rebuilds the level, not the player — the game positions the
  // player itself (resetCharacter) and used to rely on it surviving here.
  const CharacterBody primary =
      characters_.count(kPrimaryCharacter) > 0U ? characters_.at(kPrimaryCharacter) : CharacterBody{};
  characters_.clear();
  nextCharacterId_ = kPrimaryCharacter;
  addCharacter(primary);
  time_ = 0.0;
  steps_ = 0U;
}

bool PhysicsWorld::meshExperimentSceneSupported(u32 sphereId) const {
  if (spheres_.size() != 1U || spheres_.count(sphereId) == 0U || planes_.size() != 1U ||
      dynamicBoxes_.size() > 1U || !characters_.empty() || !sphereAttractors_.empty() ||
      wind_.active() || wetness_ != 0.0 || surface_.grip != 1.0 || surface_.restitution != 1.0 || !ccd_ ||
      !std::isfinite(fixedDt_) || fixedDt_ <= 0.0 || fixedDt_ > 1.0 / 30.0) return false;
  const SphereBody& sphere = spheres_.at(sphereId);
  // The coupled solver intentionally uses physical angular contact rather
  // than legacy rolling drag or Magnus. Refuse instead of dropping forces.
  return sphere.rollingFriction == 0.0 && sphere.magnusFactor == 0.0 &&
         (dynamicBoxes_.empty() || dynamicBoxes_.begin()->second.rollingFriction == 0.0);
}

MeshWorldStatus PhysicsWorld::stepMeshExperiment(MeshExperiment& experiment, bool commit) {
  if (!meshExperimentSceneSupported(experiment.sphereId)) return MeshWorldStatus::UnsupportedScene;
  const SphereBody& sphere = spheres_.at(experiment.sphereId);
  const f64 mass = sphere.massKg();
  const f64 radiusSquared = sphere.radius * sphere.radius;
  if (!std::isfinite(mass) || mass <= 0.0 || !std::isfinite(radiusSquared) || radiusSquared <= 0.0 ||
      !isFinite(sphere.position) || !isFinite(sphere.velocity) || !isFinite(sphere.spin) ||
      !std::isfinite(sphere.restitution) || sphere.restitution < 0.0 || sphere.restitution > 1.0 ||
      !std::isfinite(sphere.friction) || sphere.friction < 0.0) return MeshWorldStatus::Invalid;
  RigidContactBody ball;
  ball.position = sphere.position;
  ball.linearVelocity = sphere.velocity;
  ball.angularVelocity = sphere.spin;
  ball.inverseMass = 1.0 / mass;
  const f64 inverseInertia = (2.5 / radiusSquared) / mass;
  if (!std::isfinite(ball.inverseMass) || !std::isfinite(inverseInertia)) return MeshWorldStatus::Invalid;
  ball.inverseInertia = {inverseInertia, inverseInertia, inverseInertia};
  RigidContactBody body = experiment.body;
  MeshBallGroundSettings settings = experiment.settings;
  settings.ground.planeNormal = planes_.begin()->second.normal;
  settings.ground.planeOffset = planes_.begin()->second.offset;
  settings.ballRestitution = sphere.restitution;
  settings.ballFriction = sphere.friction;
  for (const auto& entry : boxes_) {
    const StaticBox& box = entry.second;
    settings.obstacles.push_back({box.center, box.halfExtents, 1.0, 1.0, true});
  }
  MeshDynamicBox dynamic;
  MeshDynamicBox* dynamicPtr = nullptr;
  if (!dynamicBoxes_.empty()) {
    const DynamicBox& source = dynamicBoxes_.begin()->second;
    const f64 boxMass = source.massKg();
    if (!std::isfinite(boxMass) || boxMass <= 0.0) return MeshWorldStatus::Invalid;
    dynamic.body.position = source.position;
    dynamic.body.linearVelocity = source.velocity;
    dynamic.body.inverseMass = 1.0 / boxMass;
    dynamic.halfExtents = source.halfExtents;
    dynamic.restitution = source.restitution;
    dynamic.friction = source.friction;
    dynamicPtr = &dynamic;
  }
  MeshBallGroundReport result;
  const MeshBallGroundStatus status = advanceMeshBallGround(experiment.shell.collider, body, ball, sphere.radius,
                                                             fixedDt_, settings, result, dynamicPtr);
  if (status == MeshBallGroundStatus::Invalid) return MeshWorldStatus::Invalid;
  if (status == MeshBallGroundStatus::Unresolved) return MeshWorldStatus::Unresolved;
  MeshSphereContact contact;
  const MeshSweepStatus contactStatus = experiment.shell.collider.closestSphereContactAtPose(
      {body.position, body.orientation}, ball.position, sphere.radius, 1e-4, contact);
  if (contactStatus == MeshSweepStatus::Invalid) return MeshWorldStatus::Invalid;
  const StaticPlane& plane = planes_.begin()->second;
  const f64 planeDistance = plane.signedDistance(ball.position) - sphere.radius;
  if (!std::isfinite(planeDistance)) return MeshWorldStatus::Invalid;
  bool ballNearObstacle = false;
  for (const MeshStaticObstacle& obstacle : settings.obstacles) {
    if (!obstacle.ballCollision) continue;
    SphereAabbHit hit;
    const Vec3 finalCenter = obstacle.center + obstacle.velocity * fixedDt_;
    const MeshSweepStatus obstacleStatus = sweepSphereAabb(ball.position, sphere.radius + 1e-4, {},
      finalCenter, obstacle.halfExtents, {}, hit);
    if (obstacleStatus == MeshSweepStatus::Invalid) return MeshWorldStatus::Invalid;
    if (obstacleStatus == MeshSweepStatus::Indeterminate) return MeshWorldStatus::Unresolved;
    ballNearObstacle = ballNearObstacle || obstacleStatus == MeshSweepStatus::Hit;
  }
  bool ballNearDynamic = false, dynamicNearContact = false;
  if (dynamicPtr != nullptr) {
    SphereAabbHit sphereBox;
    const auto sphereBoxStatus = sweepSphereAabb(ball.position,sphere.radius+1e-4,{},dynamic.body.position,
                                                  dynamic.halfExtents,{},sphereBox);
    if (sphereBoxStatus == MeshSweepStatus::Invalid) return MeshWorldStatus::Invalid;
    if (sphereBoxStatus == MeshSweepStatus::Indeterminate) return MeshWorldStatus::Unresolved;
    ballNearDynamic = sphereBoxStatus == MeshSweepStatus::Hit;
    MeshAabbHit meshBox;
    const auto meshBoxStatus = experiment.shell.collider.sweepAabbAtPose({body.position,body.orientation},
      dynamic.body.position,dynamic.halfExtents+Vec3{1e-4,1e-4,1e-4},{},{},meshBox);
    if (meshBoxStatus == MeshSweepStatus::Invalid) return MeshWorldStatus::Invalid;
    const Vec3 half = dynamic.halfExtents;
    const f64 extent = std::abs(plane.normal.x)*half.x + std::abs(plane.normal.y)*half.y +
                       std::abs(plane.normal.z)*half.z;
    const f64 distance = plane.signedDistance(dynamic.body.position)-extent;
    if (!std::isfinite(distance)) return MeshWorldStatus::Invalid;
    dynamicNearContact = ballNearDynamic || meshBoxStatus == MeshSweepStatus::Hit || distance <= 1e-4;
    for (const auto& obstacle : settings.obstacles) {
      AabbAabbHit contactBox;
      const auto boxStatus = sweepAabbAabb(dynamic.body.position,half+Vec3{1e-4,1e-4,1e-4},{},
        obstacle.center+obstacle.velocity*fixedDt_,obstacle.halfExtents,{},contactBox);
      if (boxStatus == MeshSweepStatus::Invalid) return MeshWorldStatus::Invalid;
      dynamicNearContact = dynamicNearContact || boxStatus == MeshSweepStatus::Hit;
    }
  }
  // Explicitly supplied kinematic obstacles persist across fixed steps. Compute
  // their end poses before committing anything, including when ballCollision
  // is disabled, so overflow cannot partially mutate world state.
  for (const MeshKinematicObstacle& obstacle : experiment.settings.obstacles) {
    if (!isFinite(obstacle.center + obstacle.velocity * fixedDt_)) return MeshWorldStatus::Invalid;
  }
  if (commit) {
    for (MeshKinematicObstacle& obstacle : experiment.settings.obstacles)
      obstacle.center += obstacle.velocity * fixedDt_;
    SphereBody& target = spheres_.at(experiment.sphereId);
    target.position = ball.position;
    target.velocity = ball.linearVelocity;
    target.spin = ball.angularVelocity;
    target.collisionCount = result.meshBallImpacts + result.ballGroundImpacts + result.ballObstacleImpacts +
                            result.ballDynamicBoxImpacts +
                            (contactStatus == MeshSweepStatus::Hit || planeDistance <= 1e-4 || ballNearObstacle ||
                             ballNearDynamic ? 1U : 0U);
    if (dynamicPtr != nullptr) {
      DynamicBox& targetBox = dynamicBoxes_.begin()->second;
      targetBox.position = dynamic.body.position;
      targetBox.velocity = dynamic.body.linearVelocity;
      targetBox.collisionCount = result.meshDynamicBoxImpacts + result.ballDynamicBoxImpacts +
        result.dynamicBoxGroundImpacts + result.dynamicBoxObstacleImpacts + (dynamicNearContact ? 1U : 0U);
    }
    experiment.body = body;
    experiment.report = result;
    time_ += fixedDt_;
    ++steps_;
    ++stats_.steps;
  }
  return MeshWorldStatus::Advanced;
}

MeshWorldStatus PhysicsWorld::configureMeshExperiment(u32 sphereId, const PreparedMeshShell& shell,
                                                       const TriangleMeshPose& modelPose,
                                                       const MeshBallGroundSettings& settings) {
  if (!meshExperimentSceneSupported(sphereId)) return MeshWorldStatus::UnsupportedScene;
  MeshExperiment next;
  next.sphereId = sphereId;
  next.shell = shell;
  next.settings = settings;
  if (!meshShellBodyFromModelPose(next.shell, modelPose, next.body)) return MeshWorldStatus::Invalid;
  const MeshWorldStatus trial = stepMeshExperiment(next, false);
  if (trial != MeshWorldStatus::Advanced) return trial;
  meshExperiment_ = std::move(next);
  meshExperimentStatus_ = MeshWorldStatus::Ready;
  return meshExperimentStatus_;
}

void PhysicsWorld::disableMeshExperiment() {
  // A refused fixed step belongs to the experimental world. Do not replay its
  // pending time later through the unrelated legacy solver after disabling it.
  if (meshExperiment_) accumulator_.reset();
  meshExperiment_.reset();
  meshExperimentStatus_ = MeshWorldStatus::Disabled;
}

const RigidContactBody* PhysicsWorld::meshExperimentBody() const {
  return meshExperiment_ ? &meshExperiment_->body : nullptr;
}

bool PhysicsWorld::meshExperimentModelPose(TriangleMeshPose& model) const {
  return meshExperiment_ && meshShellModelPoseFromBody(meshExperiment_->shell, meshExperiment_->body, model);
}

bool PhysicsWorld::setMeshExperimentVelocity(const Vec3& linear, const Vec3& angular) {
  if (!meshExperiment_ || !isFinite(linear) || !isFinite(angular)) return false;
  meshExperiment_->body.linearVelocity = linear;
  meshExperiment_->body.angularVelocity = angular;
  meshExperimentStatus_ = MeshWorldStatus::Ready;
  return true;
}

const MeshBallGroundReport* PhysicsWorld::meshExperimentReport() const {
  return meshExperiment_ ? &meshExperiment_->report : nullptr;
}

const std::vector<MeshKinematicObstacle>* PhysicsWorld::meshExperimentObstacles() const {
  return meshExperiment_ ? &meshExperiment_->settings.obstacles : nullptr;
}

bool PhysicsWorld::setMeshExperimentObstacleVelocity(usize index, const Vec3& velocity) {
  if (!meshExperiment_ || index >= meshExperiment_->settings.obstacles.size() || !isFinite(velocity)) return false;
  meshExperiment_->settings.obstacles[index].velocity = velocity;
  meshExperimentStatus_ = MeshWorldStatus::Ready;
  return true;
}

//
// Sweep and prune along X. The bodies are sorted by the low edge of their AABB
// and swept in that order: while a later body's low X edge is still behind the
// current body's high X edge the two can touch, and a Y/Z check decides whether
// they really can. Only AABB overlaps reach the narrow phase, which has the
// final say — so the contact list is exactly what the linear scan produced.
//
// The first version of this was a uniform grid. It won on a scattered field and
// LOST on a heap of crates (every crate straddles several cells, so the hashing
// cost more than the pair tests it saved); the measurement is in
// Documentation/Physics.md and Tools/src/kimia_bench_physics.cpp. Sweeping needs
// one sort of N and no hashing at all, and it beats the linear scan on both.

void PhysicsWorld::addPair(u32 idA, u32 idB) const {
  // Ascending ids, always: the contact list is built from these pairs in this
  // order, and the sequential-impulse solver is sensitive to it.
  if (idA == idB) return;
  candidates_.push_back(idA < idB ? std::make_pair(idA, idB) : std::make_pair(idB, idA));
}

bool PhysicsWorld::collectDynamicPairs() const {
  candidates_.clear();
  const usize bodyCount = spheres_.size() + dynamicBoxes_.size();
  if (!broadPhaseEnabled_ || bodyCount < kBroadPhaseMinBodies) return false;
  ++stats_.broadPhaseRebuilds;

  // One proxy per dynamic body, in ascending id order (the two maps share one
  // id space, so this is also the order the maps would have produced).
  proxies_.clear();
  proxies_.reserve(bodyCount);
  for (const auto& pair : spheres_) {
    Proxy proxy;
    proxy.id = pair.first;
    proxy.sphere = true;
    proxy.center = pair.second.position;
    proxy.half = Vec3{pair.second.radius, pair.second.radius, pair.second.radius};
    proxies_.push_back(proxy);
  }
  for (const auto& pair : dynamicBoxes_) {
    Proxy proxy;
    proxy.id = pair.first;
    proxy.sphere = false;
    proxy.center = pair.second.position;
    proxy.half = pair.second.halfExtents;
    proxies_.push_back(proxy);
  }
  std::sort(proxies_.begin(), proxies_.end(), [](const Proxy& a, const Proxy& b) { return a.id < b.id; });

  sweepOrder_.resize(proxies_.size());
  for (usize i = 0; i < sweepOrder_.size(); ++i) sweepOrder_[i] = static_cast<u32>(i);
  // Sort by the low X edge. Ties go by proxy index, which is id order: two
  // bodies in the same place must produce the same sweep every single frame, or
  // the simulation stops being reproducible.
  std::sort(sweepOrder_.begin(), sweepOrder_.end(), [this](u32 a, u32 b) {
    const f64 lowA = proxies_[a].center.x - proxies_[a].half.x;
    const f64 lowB = proxies_[b].center.x - proxies_[b].half.x;
    if (lowA != lowB) return lowA < lowB;
    return a < b;
  });

  for (usize slot = 0; slot < sweepOrder_.size(); ++slot) {
    const Proxy& a = proxies_[sweepOrder_[slot]];
    const f64 aHighX = a.center.x + a.half.x;
    const f64 aLowX = a.center.x - a.half.x;
    static_cast<void>(aLowX);
    for (usize ahead = slot + 1U; ahead < sweepOrder_.size(); ++ahead) {
      const Proxy& b = proxies_[sweepOrder_[ahead]];
      if (b.center.x - b.half.x > aHighX) break;  // sorted: nobody further can reach
      // Y, Z, then X exactly: an AABB that overlaps on one axis only is not a
      // candidate, and the narrow phase would have thrown it away.
      if (std::abs(b.center.y - a.center.y) > a.half.y + b.half.y) continue;
      if (std::abs(b.center.z - a.center.z) > a.half.z + b.half.z) continue;
      if (std::abs(b.center.x - a.center.x) > a.half.x + b.half.x) continue;
      addPair(a.id, b.id);
    }
  }
  // The sweep emits every pair once, in X order; the contact list needs them in
  // id order (see addPair), so one sort puts them there. Sorting here is cheap:
  // the list holds the pairs that really can touch, not all N(N-1)/2 of them.
  std::sort(candidates_.begin(), candidates_.end());
  stats_.candidatePairs += static_cast<u64>(candidates_.size());
  return true;
}

void PhysicsWorld::collectContacts(std::vector<Contact>& contacts) const {
  contacts.clear();
  u64 tests = 0U;

  // Sphere vs plane.
  for (const auto& spherePair : spheres_) {
    const SphereBody& sphere = spherePair.second;
    for (const auto& planePair : planes_) {
      ++tests;
      // Distance from the ball's surface to the plane along the plane normal;
      // the contact normal points from the ball INTO the plane, so a tilted
      // plane pushes the ball back along itself instead of straight up.
      const StaticPlane& plane = planePair.second;
      const f64 distance = plane.signedDistance(sphere.position) - sphere.radius;
      // Touching counts, with a slop: see kContactSlop in the header. Without it
      // a body resting on a slope loses the contact on the steps where rounding
      // leaves it a hair above the surface, keeps that step's tangential gravity,
      // and creeps downhill for ever instead of standing still.
      if (distance <= kContactSlop) {
        contacts.push_back(Contact{true, false, true, true, false, spherePair.first, planePair.first,
                                   -plane.normal, std::max(0.0, -distance),
                                   sphere.restitution * surface_.restitution});
      }
    }
  }

  // Sphere vs static box.
  for (const auto& spherePair : spheres_) {
    const SphereBody& sphere = spherePair.second;
    for (const auto& boxPair : boxes_) {
      ++tests;
      Vec3 normal;
      f64 penetration = 0.0;
      bool embedded = false;
      if (sphereBoxContact(sphere.position, sphere.radius, boxPair.second.center, boxPair.second.halfExtents,
                           normal, penetration, embedded)) {
        contacts.push_back(Contact{true, false, true, false, embedded, spherePair.first, boxPair.first,
                                   normal, penetration, sphere.restitution});
      }
    }
  }

  // --- Dynamic vs dynamic ---
  //
  // The broad phase (phase 4) offers the pairs whose AABBs overlap; when it does
  // not run (a small world, or the linear reference path) every pair is tested,
  // which is what this used to do always. Either way the NARROW phase decides,
  // so the contact list is identical — the sweep only skips pairs that could not
  // have touched. The three families are walked in their own passes because the
  // ORDER of contacts decides how sequential impulses settle a stack:
  // sphere-sphere, then box-box, then sphere-box, each ascending by id.
  const bool candidateDriven = collectDynamicPairs();

  // Sphere vs sphere.
  const auto sphereSphereContact = [this, &contacts](u32 idA, u32 idB) {
    const SphereBody* a = sphere(idA);
    const SphereBody* b = sphere(idB);
    if (a == nullptr || b == nullptr) return;
    const Vec3 delta = b->position - a->position;
    const f64 radii = a->radius + b->radius;
    const f64 distanceSquared = delta.lengthSquared();
    if (distanceSquared >= radii * radii) return;
    Vec3 normal{1.0, 0.0, 0.0};
    f64 penetration = radii;
    if (distanceSquared > kEpsilon) {
      const f64 distance = std::sqrt(distanceSquared);
      normal = delta / distance;
      penetration = radii - distance;
    }
    const f64 restitution = std::max(a->restitution, b->restitution);
    contacts.push_back(Contact{true, true, false, false, false, idA, idB, normal, penetration, restitution});
  };
  if (candidateDriven) {
    for (const auto& pair : candidates_) {
      if (!sphere(pair.first) || !sphere(pair.second)) continue;
      ++tests;
      sphereSphereContact(pair.first, pair.second);
    }
  } else {
    for (auto a = spheres_.begin(); a != spheres_.end(); ++a) {
      for (auto b = std::next(a); b != spheres_.end(); ++b) {
        ++tests;
        sphereSphereContact(a->first, b->first);
      }
    }
  }

  // Dynamic box vs plane.
  for (const auto& boxPair : dynamicBoxes_) {
    const DynamicBox& box = boxPair.second;
    for (const auto& planePair : planes_) {
      ++tests;
      // The box stays axis-aligned, so its support along an arbitrary normal is
      // the projected half-extent sum |n.x|hx + |n.y|hy + |n.z|hz.
      const StaticPlane& plane = planePair.second;
      const f64 support = std::abs(plane.normal.x) * box.halfExtents.x +
                          std::abs(plane.normal.y) * box.halfExtents.y +
                          std::abs(plane.normal.z) * box.halfExtents.z;
      const f64 distance = plane.signedDistance(box.position) - support;
      if (distance <= kContactSlop) {  // touching counts: see kContactSlop
        contacts.push_back(Contact{false, false, true, true, false, boxPair.first, planePair.first,
                                   -plane.normal, std::max(0.0, -distance),
                                   box.restitution * surface_.restitution});
      }
    }
  }

  // Dynamic box vs static box.
  for (const auto& boxPair : dynamicBoxes_) {
    const DynamicBox& box = boxPair.second;
    for (const auto& staticPair : boxes_) {
      ++tests;
      Vec3 normal;
      f64 penetration = 0.0;
      if (boxBoxContact(box.position, box.halfExtents, staticPair.second.center,
                        staticPair.second.halfExtents, normal, penetration)) {
        contacts.push_back(Contact{false, false, true, false, false, boxPair.first, staticPair.first, normal,
                                   penetration, box.restitution});
      }
    }
  }

  // Dynamic box vs dynamic box.
  const auto boxBoxDynamicContact = [this, &contacts](u32 idA, u32 idB) {
    const DynamicBox* a = dynamicBox(idA);
    const DynamicBox* b = dynamicBox(idB);
    if (a == nullptr || b == nullptr) return;
    Vec3 normal;
    f64 penetration = 0.0;
    if (!boxBoxContact(a->position, a->halfExtents, b->position, b->halfExtents, normal, penetration)) return;
    const f64 restitution = std::max(a->restitution, b->restitution);
    contacts.push_back(
        Contact{false, false, false, false, false, idA, idB, normal, penetration, restitution});
  };
  if (candidateDriven) {
    for (const auto& pair : candidates_) {
      if (!dynamicBox(pair.first) || !dynamicBox(pair.second)) continue;
      ++tests;
      boxBoxDynamicContact(pair.first, pair.second);
    }
  } else {
    for (auto a = dynamicBoxes_.begin(); a != dynamicBoxes_.end(); ++a) {
      for (auto b = std::next(a); b != dynamicBoxes_.end(); ++b) {
        ++tests;
        boxBoxDynamicContact(a->first, b->first);
      }
    }
  }

  // Sphere vs dynamic box.
  const auto sphereBoxDynamicContact = [this, &contacts](u32 sphereId, u32 boxId) {
    const SphereBody* body = sphere(sphereId);
    const DynamicBox* box = dynamicBox(boxId);
    if (body == nullptr || box == nullptr) return;
    Vec3 normal;
    f64 penetration = 0.0;
    bool embedded = false;
    if (!sphereBoxContact(body->position, body->radius, box->position, box->halfExtents, normal, penetration,
                          embedded)) {
      return;
    }
    const f64 restitution = std::max(body->restitution, box->restitution);
    contacts.push_back(
        Contact{true, false, false, false, embedded, sphereId, boxId, normal, penetration, restitution});
  };
  if (candidateDriven) {
    for (const auto& pair : candidates_) {
      if (!sphere(pair.first) || !dynamicBox(pair.second)) continue;
      ++tests;
      sphereBoxDynamicContact(pair.first, pair.second);
    }
  } else {
    for (const auto& spherePair : spheres_) {
      for (const auto& boxPair : dynamicBoxes_) {
        ++tests;
        sphereBoxDynamicContact(spherePair.first, boxPair.first);
      }
    }
  }

  stats_.pairTests += tests;
}

void PhysicsWorld::resolvePair(const Contact& contact, bool countContacts) {
  Vec3* posA = nullptr;
  Vec3* velA = nullptr;
  f64 invA = 0.0;
  u32* countA = nullptr;
  if (contact.sphereA) {
    SphereBody* body = sphere(contact.idA);
    if (body == nullptr) return;
    posA = &body->position;
    velA = &body->velocity;
    invA = body->massKg() > kEpsilon ? 1.0 / body->massKg() : 0.0;
    countA = &body->collisionCount;
  } else {
    DynamicBox* body = dynamicBox(contact.idA);
    if (body == nullptr) return;
    posA = &body->position;
    velA = &body->velocity;
    invA = body->massKg() > kEpsilon ? 1.0 / body->massKg() : 0.0;
    countA = &body->collisionCount;
  }

  Vec3* posB = nullptr;
  Vec3* velB = nullptr;
  f64 invB = 0.0;
  u32* countB = nullptr;
  if (contact.staticB) {
    // Static: the id is a plane (planes_) or a static box (boxes_).
    if (planes_.find(contact.idB) == planes_.end() && boxes_.find(contact.idB) == boxes_.end()) return;
  } else if (contact.sphereB) {
    SphereBody* body = sphere(contact.idB);
    if (body == nullptr) return;
    posB = &body->position;
    velB = &body->velocity;
    invB = body->massKg() > kEpsilon ? 1.0 / body->massKg() : 0.0;
    countB = &body->collisionCount;
  } else {
    DynamicBox* body = dynamicBox(contact.idB);
    if (body == nullptr) return;
    posB = &body->position;
    velB = &body->velocity;
    invB = body->massKg() > kEpsilon ? 1.0 / body->massKg() : 0.0;
    countB = &body->collisionCount;
  }

  const f64 total = invA + invB;
  if (total <= kEpsilon) return;  // both effectively static: nothing to resolve

  // Positional correction: separate the bodies along the contact normal.
  const f64 correction = contact.penetration * kPositionCorrection;
  if (posA != nullptr) *posA -= contact.normal * (correction * (invA / total));
  if (posB != nullptr) *posB += contact.normal * (correction * (invB / total));

  // Normal impulse: reflect approaching motion with restitution; impacts
  // slower than the threshold settle (no micro-bouncing).
  const Vec3 velocityA = velA != nullptr ? *velA : Vec3{0.0, 0.0, 0.0};
  const Vec3 velocityB = velB != nullptr ? *velB : Vec3{0.0, 0.0, 0.0};
  const f64 approach = kimia::dot(velocityB - velocityA, contact.normal);
  if (approach < 0.0 && !contact.embedded) {
    const f64 impulse =
        (-approach >= kContactRestitutionThreshold ? -(1.0 + contact.restitution) * approach : -approach) /
        total;
    if (velA != nullptr) *velA -= contact.normal * (impulse * invA);
    if (velB != nullptr) *velB += contact.normal * (impulse * invB);
  }

  if (countContacts) {
    if (countA != nullptr) ++*countA;
    if (countB != nullptr) ++*countB;
  }
}

// --- Continuous collision for fast spheres (phase 4) ---

namespace {

// Slab test of the segment `from` + t*`delta` against the box `center`/`half`
// grown by the sphere radius (the Minkowski sum: exact on the faces, a little
// conservative at the corners — which is the safe direction. It can stop a ball
// early near an edge; it can never let one through).
bool sweepSegmentBox(const Vec3& from, const Vec3& delta, const Vec3& center, const Vec3& half, f64 radius,
                     f64& time, Vec3& normal) {
  const Vec3 grow{half.x + radius, half.y + radius, half.z + radius};
  const Vec3 low = center - grow;
  const Vec3 high = center + grow;
  const f64 origin[3] = {from.x, from.y, from.z};
  const f64 move[3] = {delta.x, delta.y, delta.z};
  const f64 boundsLow[3] = {low.x, low.y, low.z};
  const f64 boundsHigh[3] = {high.x, high.y, high.z};

  f64 tNear = 0.0;
  f64 tFar = 1.0;
  i32 axis = -1;
  f64 entrySign = 0.0;
  for (i32 i = 0; i < 3; ++i) {
    if (std::abs(move[i]) <= kEpsilon) {
      if (origin[i] < boundsLow[i] || origin[i] > boundsHigh[i]) return false;  // never inside this slab
      continue;
    }
    const f64 inverse = 1.0 / move[i];
    f64 t0 = (boundsLow[i] - origin[i]) * inverse;
    f64 t1 = (boundsHigh[i] - origin[i]) * inverse;
    f64 sign = -1.0;  // arriving at the low face of this axis
    if (t0 > t1) {
      const f64 swap = t0;
      t0 = t1;
      t1 = swap;
      sign = 1.0;
    }
    if (t0 > tNear) {
      tNear = t0;
      axis = i;
      entrySign = sign;
    }
    tFar = std::min(tFar, t1);
    if (tNear > tFar) return false;
  }
  if (axis < 0 || tNear < 0.0 || tNear > 1.0) return false;  // no entry inside this step
  time = tNear;
  normal = Vec3{0.0, 0.0, 0.0};
  if (axis == 0) normal.x = entrySign;
  if (axis == 1) normal.y = entrySign;
  if (axis == 2) normal.z = entrySign;
  return true;
}

}  // namespace

bool PhysicsWorld::sweepSpherePlane(const Vec3& from, const Vec3& delta, f64 radius, f64& time,
                                    Vec3& normal) const {
  if (delta.y >= -kEpsilon) return false;  // not descending onto the ground
  for (const auto& planePair : planes_) {
    const StaticPlane& plane = planePair.second;
    // Solve dot(n, from + t*delta) == offset + radius for t.
    const f64 approach = kimia::dot(plane.normal, delta);
    if (approach >= -kEpsilon) continue;  // this plane is not being approached
    const f64 gap = plane.signedDistance(from) - radius;
    if (gap <= 0.0) continue;  // already touching it: the discrete solver owns this
    const f64 t = -gap / approach;
    if (t < 0.0 || t > 1.0) continue;
    time = t;
    normal = plane.normal;
    return true;
  }
  return false;
}

bool PhysicsWorld::sweepSphereBoxes(const Vec3& from, const Vec3& delta, f64 radius, f64& time,
                                    Vec3& normal) const {
  bool found = false;
  const auto consider = [&](const Vec3& center, const Vec3& half) {
    f64 t = 0.0;
    Vec3 n{0.0, 0.0, 0.0};
    if (sweepSegmentBox(from, delta, center, half, radius, t, n) && (!found || t < time)) {
      time = t;
      normal = n;
      found = true;
    }
  };
  for (const auto& boxPair : boxes_) consider(boxPair.second.center, boxPair.second.halfExtents);
  // Dynamic bodies are swept at their position when the step began. A crate can
  // still be pushed into a resting ball by the discrete solver; what this
  // prevents is a shot going THROUGH a crate, which is the same tunnelling bug
  // as a shot through a post.
  for (const auto& boxPair : dynamicBoxes_) consider(boxPair.second.position, boxPair.second.halfExtents);
  return found;
}

u32 PhysicsWorld::moveSphereContinuous(SphereBody& body) {
  const Vec3 delta = body.velocity * fixedDt_;
  if (!ccd_ || delta.length() <= kCcdTriggerFraction * body.radius) {
    body.position += delta;  // the discrete path, bit for bit as before
    return 0U;
  }
  ++stats_.ccdSweeps;
  u32 hits = 0U;
  Vec3 from = body.position;
  f64 used = 0.0;  // fraction of this step already spent
  for (u32 bounce = 0U; bounce < kCcdMaxHits; ++bounce) {
    // Whatever is left of the step, at the velocity the ball has NOW — a bounce
    // reverses part of it, so the remainder has to be recomputed rather than
    // reused (reusing it drove the ball back INTO the post it had just hit).
    const Vec3 remaining = body.velocity * (fixedDt_ * (1.0 - used));
    if (remaining.length() <= kEpsilon) break;
    f64 time = 2.0;
    Vec3 normal{0.0, 0.0, 0.0};
    bool hit = sweepSphereBoxes(from, remaining, body.radius, time, normal);
    bool ground = false;
    f64 planeTime = 2.0;
    Vec3 planeNormal{0.0, 0.0, 0.0};
    if (sweepSpherePlane(from, remaining, body.radius, planeTime, planeNormal) && planeTime < time) {
      time = planeTime;
      normal = planeNormal;
      hit = true;
      ground = true;
    }
    if (!hit) {
      from += remaining;  // nothing in the way: the rest of the step is free
      used = 1.0;
      break;
    }
    // Park the ball on the surface it hit, reflect the normal component of the
    // velocity (restitution applies exactly as it does in the contact solver),
    // and carry on with the remaining time. Tangential friction stays the
    // ordinary contact pass's business, so a fast shot and a slow roll are
    // damped by the same code.
    from += remaining * time - normal * kCcdEpsilon;
    used += time * (1.0 - used);
    const f64 approach = kimia::dot(body.velocity, normal);
    if (approach < 0.0) {
      const f64 restitution = approach <= -kContactRestitutionThreshold
                                  ? body.restitution * (ground ? surface_.restitution : 1.0)
                                  : 0.0;
      body.velocity -= normal * ((1.0 + restitution) * approach);
    }
    ++hits;
    // Out of impacts for this step: the time that is left is spent in the next
    // one. Documented rather than hidden — three impacts in 1/120 s is a
    // contrived scene, and dropping the remainder cannot put a ball through
    // anything: the position is always on a surface.
    if (bounce + 1U >= kCcdMaxHits) used = 1.0;
  }
  body.position = from;
  stats_.ccdHits += hits;
  return hits;
}

void PhysicsWorld::setWetness(f64 wetness) {
  wetness_ = wetness < 0.0 ? 0.0 : (wetness > 1.0 ? 1.0 : wetness);
}

// Dry returns exactly 1.0, so a dry world is bit-identical to one with no
// notion of weather at all.
f64 PhysicsWorld::gripFactor() const {
  if (wetness_ == 0.0) return 1.0;
  return 1.0 - (1.0 - kWetMinGrip) * wetness_;
}

void PhysicsWorld::applyPairFriction(const Contact& contact) {
  // Two independent multipliers, in this order: the weather (a wet pitch is
  // slick) and the material (asphalt slips, rubber grabs). Grass is 1.0 for
  // both, so a neutral world is unchanged to the bit.
  const f64 grip = gripFactor() * (contact.ground ? surface_.grip : 1.0);
  // step() integrates BEFORE it solves, so the tangential velocity the friction
  // pass removes has already moved the body by one step. On flat ground that is
  // invisible (the motion is along the surface and the next step's gravity is
  // purely normal), but on a SLOPE it is real slip: a ball that friction holds
  // still would creep downhill a fraction of a millimetre per step, forever.
  // Static friction means "no displacement", so on tilted ground the slip the
  // pass just removed is given back. Horizontal contacts are untouched, which is
  // why every pre-slope scene keeps its exact numbers.
  const bool tilted = std::abs(contact.normal.y) < 1.0 - 1e-9;
  const auto dampAndUndoSlip = [&](Vec3& velocity, Vec3& position, f64 factor) {
    const Vec3 removed = dampTangential(velocity, contact.normal, factor, fixedDt_);
    if (tilted && removed.length() > 0.0) position -= removed * fixedDt_;
  };
  if (contact.sphereA) {
    SphereBody* body = sphere(contact.idA);
    if (body != nullptr) {
      dampAndUndoSlip(body->velocity, body->position, (body->friction + body->rollingFriction) * grip);
    }
  } else {
    DynamicBox* body = dynamicBox(contact.idA);
    if (body != nullptr) {
      dampAndUndoSlip(body->velocity, body->position, (body->friction + body->rollingFriction) * grip);
    }
  }
  if (!contact.staticB) {
    if (contact.sphereB) {
      SphereBody* body = sphere(contact.idB);
      if (body != nullptr) {
        dampAndUndoSlip(body->velocity, body->position, (body->friction + body->rollingFriction) * grip);
      }
    } else {
      DynamicBox* body = dynamicBox(contact.idB);
      if (body != nullptr) {
        dampAndUndoSlip(body->velocity, body->position, (body->friction + body->rollingFriction) * grip);
      }
    }
  }
}

// --- Wind ---

f64 Wind::speed() const {
  return std::sqrt(acceleration.x * acceleration.x + acceleration.z * acceleration.z);
}

f64 Wind::direction() const {
  // Mirror of WorldEditor::aimDirection: yaw 0 points toward -Z, and yaw
  // grows toward -X, so (x, z) = (-sin, -cos) * speed.
  if (!active()) return 0.0;
  return std::atan2(-acceleration.x, -acceleration.z);
}

Wind makeWind(f64 speed, f64 direction) {
  const f64 clamped = std::max(0.0, std::min(speed, kMaxWindAcceleration));
  Wind wind;
  wind.acceleration = Vec3{-std::sin(direction) * clamped, 0.0, -std::cos(direction) * clamped};
  // Kill the denormal residue of sin/cos at the cardinal angles so an
  // "off" wind (speed 0) is exactly inactive and byte-stable.
  if (clamped == 0.0) wind.acceleration = Vec3{0.0, 0.0, 0.0};
  return wind;
}

f64 PhysicsWorld::resolveSpawnHeight(const Vec3& center, f64 radius, f64 maxHeight) const {
  f64 y = center.y;
  for (i32 iteration = 0; iteration < 8; ++iteration) {
    f64 raiseTo = y;
    for (const auto& boxPair : boxes_) {
      const StaticBox& box = boxPair.second;
      if (std::abs(center.x - box.center.x) >= box.halfExtents.x + radius) continue;
      if (std::abs(center.z - box.center.z) >= box.halfExtents.z + radius) continue;
      const f64 top = box.center.y + box.halfExtents.y;
      const f64 bottom = box.center.y - box.halfExtents.y;
      if (y + radius > bottom + 1e-9 && y - radius < top - 1e-9) {
        raiseTo = std::max(raiseTo, top + radius + 1e-4);
      }
    }
    for (const auto& boxPair : dynamicBoxes_) {
      const DynamicBox& box = boxPair.second;
      if (std::abs(center.x - box.position.x) >= box.halfExtents.x + radius) continue;
      if (std::abs(center.z - box.position.z) >= box.halfExtents.z + radius) continue;
      const f64 top = box.position.y + box.halfExtents.y;
      const f64 bottom = box.position.y - box.halfExtents.y;
      if (y + radius > bottom + 1e-9 && y - radius < top - 1e-9) {
        raiseTo = std::max(raiseTo, top + radius + 1e-4);
      }
    }
    if (raiseTo <= y) return y;
    if (raiseTo > maxHeight) return maxHeight;
    y = raiseTo;
  }
  return y;
}

void PhysicsWorld::step() {
  if (meshExperiment_) {
    meshExperimentStatus_ = stepMeshExperiment(*meshExperiment_, true);
    return;
  }
  for (auto& spherePair : spheres_) {
    SphereBody& body = spherePair.second;
    // Wind pushes a MOVING ball, never a resting one (see Wind). The
    // collisionCount still holds the PREVIOUS step's contact count here (it
    // is cleared just below), which is how we know we were on the ground.
    const bool grounded = body.collisionCount != 0U;
    body.collisionCount = 0U;
    // The speed the body ARRIVED with, before this step's gravity: a ball
    // parked on the ground reads exactly zero here (the contact solver
    // zeroed it last step), which is what makes "at rest" detectable.
    const f64 arrivedHorizontal =
        std::sqrt(body.velocity.x * body.velocity.x + body.velocity.z * body.velocity.z);
    body.velocity.y -= kGravity * fixedDt_;
    const auto field = sphereAttractors_.find(spherePair.first);
    if (field != sphereAttractors_.end()) {
      const SphereAttractor& f = field->second;
      const Vec3 delta{f.target.x - body.position.x, 0.0, f.target.z - body.position.z};
      const f64 distance = delta.length();
      const f64 mass = body.massKg();
      if (std::isfinite(distance) && distance < f.range && std::isfinite(mass) && mass > 1e-12) {
        const Vec3 relative{body.velocity.x - f.velocity.x, 0.0, body.velocity.z - f.velocity.z};
        Vec3 force = delta * f.stiffness - relative * f.damping;
        // Smooth falloff avoids a force discontinuity at the edge of the field.
        const f64 falloff = 1.0 - distance / f.range;
        force = force * (falloff * falloff * (3.0 - 2.0 * falloff));
        const f64 magnitude = force.length();
        if (std::isfinite(magnitude) && magnitude > 0.0) {
          if (magnitude > f.maxForce) force = force * (f.maxForce / magnitude);
          const Vec3 dv = force * (fixedDt_ / mass);
          if (isFinite(dv) && isFinite(body.velocity + dv)) body.velocity += dv;
        }
      }
    }
    if (body.windFactor != 0.0 && wind_.active()) {
      // A ball at rest is held by friction: the breeze can never start it
      // moving, which is what stops a still ball creeping across the course
      // forever. On the ground only the HORIZONTAL speed counts (a ball
      // settling under gravity is not "rolling").
      // Only the ground can hold a ball still — in the air there is nothing
      // to grip it, so anything airborne always catches the breeze.
      const bool resting = grounded && arrivedHorizontal <= kWindRestSpeed;
      if (!resting) {
        f64 accel = wind_.speed() * body.windFactor;
        if (grounded) {
          // The turf takes most of the breeze, and it can never supply more
          // push than the friction it is fighting — otherwise a strong
          // enough gale would accelerate a rolling ball for ever.
          // ... and never more than kWindGroundGrip of the friction the turf
          // is already supplying, so a rolling ball always still slows down
          // and stops: wind bends a putt, it never drives it for ever.
          const f64 frictionBudget = (body.friction + body.rollingFriction) * kGravity;
          accel = std::min(accel * kWindGroundFactor, frictionBudget * kWindGroundGrip);
        }
        const f64 windSpeed = wind_.speed();
        if (windSpeed > kEpsilon) {
          const f64 scale = accel * fixedDt_ / windSpeed;
          body.velocity.x += wind_.acceleration.x * scale;
          body.velocity.z += wind_.acceleration.z * scale;
        }
      }
    }
    // Magnus (stage 23): a spinning ball is pushed sideways by the air,
    // which is what bends a free kick. Only in the air — on the turf the
    // contact solver owns the ball. Spin decays as the air drags on it.
    if (body.magnusFactor != 0.0) {
      const f64 spinLength = body.spin.length();
      if (spinLength > kEpsilon) {
        if (!grounded) {
          const Vec3 magnus = cross(body.spin, body.velocity) * (kMagnusCoefficient * body.magnusFactor);
          body.velocity += magnus * fixedDt_;
          body.spin -= body.spin * (kSpinAirDecay * fixedDt_);
        } else {
          // Touching down scrubs the spin off against the ground.
          body.spin = body.spin * kSpinGroundKeep;
        }
      }
    }
    moveSphereContinuous(body);
  }
  for (auto& boxPair : dynamicBoxes_) {
    DynamicBox& body = boxPair.second;
    body.collisionCount = 0U;
    body.velocity.y -= kGravity * fixedDt_;
    body.position += body.velocity * fixedDt_;
  }

  std::vector<Contact> contacts;
  for (u32 iteration = 0U; iteration < kSolverIterations; ++iteration) {
    collectContacts(contacts);
    for (const Contact& contact : contacts) resolvePair(contact, iteration == 0U);
  }

  // One friction pass per contact pair, after the impulses converge.
  collectContacts(contacts);
  for (const Contact& contact : contacts) applyPairFriction(contact);

  // Duel physics (stage 39). Characters are kinematic — they never enter the
  // pair solver above — so they get their own two passes here, once per fixed
  // step and after every character has been handed its intended velocity: first
  // the turf takes the last shove back off them, then they trade shoves with
  // each other. In a world where nobody asked for Physics mode both passes read
  // and write only zeros, which is what keeps the step bit for bit what it was.
  for (auto& pair : characters_) {
    CharacterBody& body = pair.second;
    if (body.stagger > 0.0) body.stagger = std::max(0.0, body.stagger - fixedDt_);
    const f64 shoved = std::sqrt(body.knock.x * body.knock.x + body.knock.z * body.knock.z);
    if (shoved > 0.0) {
      // Coulomb-style: a fixed amount of speed per second, not a proportion, so
      // a nudge dies just as surely as a charge and neither one coasts.
      const f64 lost = kCharacterKnockFriction * fixedDt_;
      const f64 factor = shoved <= lost ? 0.0 : (shoved - lost) / shoved;
      body.knock.x *= factor;
      body.knock.z *= factor;
    }
  }
  resolveCharacterContacts();

  time_ += fixedDt_;
  ++steps_;
  ++stats_.steps;
}

u32 PhysicsWorld::advance(f64 hostSeconds) {
  if (meshExperiment_) {
    return accumulator_.advanceWhile(hostSeconds, [this](f64) {
      step();
      return meshExperimentStatus_ == MeshWorldStatus::Advanced;
    });
  }
  return accumulator_.advance(hostSeconds, [this](f64) { step(); });
}

// --- Character controller ---

namespace {

// True when the two AABBs strictly overlap on all three axes.
bool characterBoxOverlaps(const Vec3& aPosition, const Vec3& aHalf, const Vec3& bPosition,
                          const Vec3& bHalf) {
  return std::abs(aPosition.x - bPosition.x) < aHalf.x + bHalf.x &&
         std::abs(aPosition.y - bPosition.y) < aHalf.y + bHalf.y &&
         std::abs(aPosition.z - bPosition.z) < aHalf.z + bHalf.z;
}

// Stage 48 slope helpers: a tilted plane is character footing only while
// walkable (see kCharacterMaxSlopeCos); its surface height at a column is
// where dot(normal, p) == offset meets that column.
bool characterPlaneWalkable(const StaticPlane& plane) {
  return plane.normal.y >= kCharacterMaxSlopeCos;
}

f64 characterPlaneHeightAt(const StaticPlane& plane, f64 x, f64 z) {
  return (plane.offset - plane.normal.x * x - plane.normal.z * z) / plane.normal.y;
}

// How deep the character's box is inside `box` along one axis. <= 0 means the
// two are apart on that axis.
f64 characterAxisOverlap(const Vec3& position, const Vec3& half, const Vec3& boxCenter, const Vec3& boxHalf,
                         i32 axis) {
  if (axis == 0) return half.x + boxHalf.x - std::abs(position.x - boxCenter.x);
  if (axis == 1) return half.y + boxHalf.y - std::abs(position.y - boxCenter.y);
  return half.z + boxHalf.z - std::abs(position.z - boxCenter.z);
}

// After an axis move, push the character out of a box along that axis and
// kill the velocity on it. axis: 0 = X, 1 = Y, 2 = Z.
//
// `before` is where the character stood on that axis before this move. Only a
// penetration the move itself created is this axis' business. That guard is
// what stops phantom pushes: a character snapped exactly to a face sits a
// floating-point hair inside it (`3.0 - 2.2` is not `0.5 + 0.3`), and while
// that hair divides out of an axis it did not move on, it used to make a
// character standing on a stair tread get shoved sideways out of the next
// riser. Resolving an overlap the move did not create is the bug, not the
// precision.
void characterResolveAxis(CharacterBody& character, const Vec3& boxCenter, const Vec3& boxHalf, i32 axis,
                          f64 before) {
  if (!characterBoxOverlaps(character.position, character.halfExtents, boxCenter, boxHalf)) return;
  if (axis != 1) {
    // Standing on this box's top face is not hitting its side. At the exact
    // floating-point boundary (feet == tread top) strict overlap can still
    // report a hair of penetration, and resolving it shoves a character that
    // just stepped up back off the tread to the riser face — every frame,
    // with step-up then never re-triggering because support reads false at
    // the face (stage 48 riser-pin fix, reproduced with a 0.10 m tread).
    const f64 feet = character.position.y - character.halfExtents.y;
    if (feet >= boxCenter.y + boxHalf.y - 1e-4) return;
  }
  const f64 overlap =
      characterAxisOverlap(character.position, character.halfExtents, boxCenter, boxHalf, axis);
  if (overlap <= 0.0) return;
  if (overlap <=
      characterAxisOverlap(Vec3{before, before, before}, character.halfExtents, boxCenter, boxHalf, axis)) {
    return;  // already there before the move: not this axis' doing
  }
  f64* position = nullptr;
  f64 half = 0.0;
  f64 center = 0.0;
  f64 otherHalf = 0.0;
  f64* velocity = nullptr;
  if (axis == 0) {
    position = &character.position.x;
    half = character.halfExtents.x;
    center = boxCenter.x;
    otherHalf = boxHalf.x;
    velocity = &character.velocity.x;
  } else if (axis == 1) {
    position = &character.position.y;
    half = character.halfExtents.y;
    center = boxCenter.y;
    otherHalf = boxHalf.y;
    velocity = &character.velocity.y;
  } else {
    position = &character.position.z;
    half = character.halfExtents.z;
    center = boxCenter.z;
    otherHalf = boxHalf.z;
    velocity = &character.velocity.z;
  }
  *position = *position < center ? center - otherHalf - half : center + otherHalf + half;
  *velocity = 0.0;
  ++character.collisionCount;
}

// A kick of `speed` m/s costs a body its feet once it is past that body's own
// balance. The cap is what keeps even the worst pile-up to under a second of not
// being able to run, and keeping the LONGER of two timers is what stops a third
// body arriving late from shortening somebody's fall.
void staggerCharacter(CharacterBody& body, f64 speed) {
  if (speed <= body.balance) return;
  const f64 lost = (speed - body.balance) * kCharacterStaggerPerSpeed;
  body.stagger = std::max(body.stagger, std::min(kCharacterStaggerMax, lost));
}

// One pair of bodies in contact. `out` is the unit normal from a to b along the
// axis they meet on, and `depth` how far they overlap on it (<= 0 for the two
// standing exactly touchingly). Everything here is mass-weighted: the heavier
// body gives less way, gains less speed, and is the one that keeps its feet.
void chargeCharacterPair(CharacterBody& a, CharacterBody& b, const Vec3& out, f64 depth) {
  const f64 invA = 1.0 / a.massKg();
  const f64 invB = 1.0 / b.massKg();
  const f64 invSum = invA + invB;

  // Out of each other first, and only when there really is an overlap to undo —
  // a pair that is merely touching must not be nudged apart every step.
  if (depth > 0.0) {
    const f64 push = depth + kCharacterClearance;
    a.position.x -= out.x * push * (invA / invSum);
    a.position.z -= out.z * push * (invA / invSum);
    b.position.x += out.x * push * (invB / invSum);
    b.position.z += out.z * push * (invB / invSum);
  }

  // Then the shove, and only while they are closing: two bodies drifting apart
  // after a charge must not be braked by their own contact. Judged on what each
  // body was asking for plus the shove it is still carrying, because `velocity`
  // has been zeroed on this axis by the slide that stopped them.
  const f64 controlA = a.stagger > 0.0 ? kCharacterStaggerControl : 1.0;
  const f64 controlB = b.stagger > 0.0 ? kCharacterStaggerControl : 1.0;
  const f64 driveAX = a.intended.x * controlA + a.knock.x;
  const f64 driveAZ = a.intended.z * controlA + a.knock.z;
  const f64 driveBX = b.intended.x * controlB + b.knock.x;
  const f64 driveBZ = b.intended.z * controlB + b.knock.z;
  const f64 closing = (driveBX - driveAX) * out.x + (driveBZ - driveAZ) * out.z;
  if (closing >= 0.0) return;
  const f64 impulse = -(1.0 + kCharacterChargeRestitution) * closing / invSum;

  const f64 gainAX = out.x * impulse * invA;
  const f64 gainAZ = out.z * impulse * invA;
  const f64 gainBX = out.x * impulse * invB;
  const f64 gainBZ = out.z * impulse * invB;
  // Contacts write to `knock`, never to `velocity`: velocity is what the caller
  // asked for, rebuilt every moveCharacter, so a shove parked there would be
  // erased by the next frame's intent. `knock` is the part the caller does not
  // own, and it is what carries a player sliding after the shove is over.
  a.knock.x -= gainAX;
  a.knock.z -= gainAZ;
  b.knock.x += gainBX;
  b.knock.z += gainBZ;
  staggerCharacter(a, std::sqrt(gainAX * gainAX + gainAZ * gainAZ));
  staggerCharacter(b, std::sqrt(gainBX * gainBX + gainBZ * gainBZ));
}

}  // namespace

// Feet still resting on a surface? (a plane at the feet height, a box whose
// top face is under the character's center, or ANOTHER character's head —
// standing on a team-mate is legal, it just has to be stable.)
bool PhysicsWorld::characterSupported(const CharacterBody& character, u32 selfId) const {
  f64 top = 0.0;
  return characterSupportAt(character, selfId, character.position, 1e-4, 1e-4, top);
}

bool PhysicsWorld::characterSupportAt(const CharacterBody& character, u32 selfId, const Vec3& position,
                                      f64 maxUp, f64 maxDown, f64& outTop) const {
  const f64 feet = position.y - character.halfExtents.y;
  bool found = false;
  f64 best = 0.0;
  const auto consider = [&](f64 top, f64 centerX, f64 centerZ, f64 halfX, f64 halfZ) {
    if (top < feet - maxDown || top > feet + maxUp) return;
    // Under the foot print: see kCharacterGroundOverlap.
    const f64 reachX = halfX + character.halfExtents.x - kCharacterGroundOverlap;
    const f64 reachZ = halfZ + character.halfExtents.z - kCharacterGroundOverlap;
    if (std::abs(position.x - centerX) > reachX) return;
    if (std::abs(position.z - centerZ) > reachZ) return;
    if (found && top <= best) return;
    best = top;
    found = true;
  };
  for (const auto& pair : planes_) {
    if (pair.second.horizontal()) {
      consider(pair.second.offset, position.x, position.z, 1.0, 1.0);
    } else if (characterPlaneWalkable(pair.second)) {
      // Stage 48: walkable tilted planes support at their surface height
      // under this column; steep planes are not character footing.
      consider(characterPlaneHeightAt(pair.second, position.x, position.z), position.x, position.z, 1.0, 1.0);
    }
  }
  for (const auto& pair : boxes_) {
    consider(pair.second.center.y + pair.second.halfExtents.y, pair.second.center.x, pair.second.center.z,
             pair.second.halfExtents.x, pair.second.halfExtents.z);
  }
  for (const auto& pair : dynamicBoxes_) {
    consider(pair.second.position.y + pair.second.halfExtents.y, pair.second.position.x,
             pair.second.position.z, pair.second.halfExtents.x, pair.second.halfExtents.z);
  }
  for (const auto& pair : characters_) {
    if (pair.first == selfId) continue;
    consider(pair.second.position.y + pair.second.halfExtents.y, pair.second.position.x,
             pair.second.position.z, pair.second.halfExtents.x, pair.second.halfExtents.z);
  }
  outTop = best;
  return found;
}

bool PhysicsWorld::characterPlaneSupportAt(const Vec3& position, f64 feetY, f64 maxUp, f64 maxDown,
                                           f64& outTop) const {
  bool found = false;
  f64 best = 0.0;
  for (const auto& pair : planes_) {
    f64 top = 0.0;
    if (pair.second.horizontal()) {
      top = pair.second.offset;
    } else if (characterPlaneWalkable(pair.second)) {
      top = characterPlaneHeightAt(pair.second, position.x, position.z);
    } else {
      continue;
    }
    if (top < feetY - maxDown || top > feetY + maxUp) continue;
    if (found && top <= best) continue;
    best = top;
    found = true;
  }
  outTop = best;
  return found;
}

// --- Characters ---

u32 PhysicsWorld::addCharacter(const CharacterBody& body) {
  const u32 id = nextCharacterId_++;
  characters_[id] = body;
  // Stage 39: the world's motion, so a spawn site cannot forget the duel. A
  // caller that wants to say something different calls setCharacterMotion right
  // after — that is the one place a character can end up unlike its team.
  characters_[id].motion = characterMotionDefault_;
  return id;
}

bool PhysicsWorld::removeCharacter(u32 id) { return characters_.erase(id) > 0U; }

void PhysicsWorld::setCharacterMotionDefault(CharacterMotion mode) {
  characterMotionDefault_ = mode;
  setCharacterMotionAll(mode);
}

CharacterBody* PhysicsWorld::characterById(u32 id) {
  const auto it = characters_.find(id);
  return it == characters_.end() ? nullptr : &it->second;
}

const CharacterBody* PhysicsWorld::characterById(u32 id) const {
  const auto it = characters_.find(id);
  return it == characters_.end() ? nullptr : &it->second;
}

std::vector<u32> PhysicsWorld::characterIds() const {
  std::vector<u32> ids;
  ids.reserve(characters_.size());
  for (const auto& pair : characters_) ids.push_back(pair.first);  // std::map: ascending
  return ids;
}

void PhysicsWorld::resetCharacter(const Vec3& position) { resetCharacter(kPrimaryCharacter, position); }

void PhysicsWorld::resetCharacter(u32 id, const Vec3& position) {
  CharacterBody* character = characterById(id);
  if (character == nullptr) return;
  character->position = position;
  character->velocity = Vec3{0.0, 0.0, 0.0};
  character->onGround = false;
  character->collisionCount = 0U;
}

bool PhysicsWorld::characterJumpSpeed(f64 takeOffSpeed) {
  return characterJumpSpeed(kPrimaryCharacter, takeOffSpeed);
}

bool PhysicsWorld::characterJumpSpeed(u32 id, f64 takeOffSpeed) {
  CharacterBody* character = characterById(id);
  if (character == nullptr || !character->onGround || takeOffSpeed <= 0.0) return false;
  character->velocity.y = takeOffSpeed;
  character->onGround = false;
  return true;
}

bool PhysicsWorld::characterJump(f64 height) { return characterJump(kPrimaryCharacter, height); }

bool PhysicsWorld::characterJump(u32 id, f64 height) {
  CharacterBody* character = characterById(id);
  if (character == nullptr || !character->onGround) return false;
  character->velocity.y = std::sqrt(2.0 * kGravity * height);
  character->onGround = false;
  return true;
}

void PhysicsWorld::moveCharacter(f64 dt, const Vec3& desiredVelocity) {
  moveCharacter(kPrimaryCharacter, dt, desiredVelocity);
}

void PhysicsWorld::characterCollideAndSlide(CharacterBody& character, u32 selfId, f64 dt) const {
  // One axis at a time, so the character slides along a wall instead of
  // sticking to a corner.
  const f64 beforeX = character.position.x;
  character.position.x += character.velocity.x * dt;
  for (const auto& pair : boxes_) {
    characterResolveAxis(character, pair.second.center, pair.second.halfExtents, 0, beforeX);
  }
  for (const auto& pair : dynamicBoxes_) {
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 0, beforeX);
  }
  for (const auto& pair : characters_) {
    if (pair.first == selfId) continue;  // never collide with yourself
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 0, beforeX);
  }

  const f64 beforeZ = character.position.z;
  character.position.z += character.velocity.z * dt;
  for (const auto& pair : boxes_) {
    characterResolveAxis(character, pair.second.center, pair.second.halfExtents, 2, beforeZ);
  }
  for (const auto& pair : dynamicBoxes_) {
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 2, beforeZ);
  }
  for (const auto& pair : characters_) {
    if (pair.first == selfId) continue;
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 2, beforeZ);
  }
}

void PhysicsWorld::characterResolveVertical(CharacterBody& character, u32 selfId, f64 dt) const {
  // Land on top faces while falling, bump the head while rising.
  const bool falling = character.velocity.y <= 0.0;
  const f64 beforeY = character.position.y;
  character.position.y += character.velocity.y * dt;
  if (falling) {
    for (const auto& pair : planes_) {
      if (!pair.second.horizontal()) continue;  // tilted planes land below
      if (character.position.y - character.halfExtents.y < pair.second.offset) {
        character.position.y = pair.second.offset + character.halfExtents.y;
        character.velocity.y = 0.0;
        character.onGround = true;
        ++character.collisionCount;
      }
    }
    // Stage 48: land on walkable tilted planes when the feet end the step
    // at-or-below the surface within snap range — covering both a fall
    // crossing the surface and a horizontal move into a rising slope while
    // not yet flagged grounded (the spawn/launch frame). The snap window
    // keeps deep-from-below approaches (jumping up through the plane) from
    // teleporting on top.
    for (const auto& pair : planes_) {
      if (pair.second.horizontal() || !characterPlaneWalkable(pair.second)) continue;
      const f64 top = characterPlaneHeightAt(pair.second, character.position.x, character.position.z);
      const f64 feet = character.position.y - character.halfExtents.y;
      if (feet < top && feet >= top - kCharacterGroundSnap) {
        character.position.y = top + character.halfExtents.y;
        character.velocity.y = 0.0;
        character.onGround = true;
        ++character.collisionCount;
      }
    }
  }
  for (const auto& pair : boxes_) {
    characterResolveAxis(character, pair.second.center, pair.second.halfExtents, 1, beforeY);
  }
  for (const auto& pair : dynamicBoxes_) {
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 1, beforeY);
  }
  for (const auto& pair : characters_) {
    if (pair.first == selfId) continue;
    characterResolveAxis(character, pair.second.position, pair.second.halfExtents, 1, beforeY);
  }
  if (character.velocity.y == 0.0 && falling) character.onGround = true;
}

bool PhysicsWorld::characterBlocked(const CharacterBody& character, u32 selfId, const Vec3& position) const {
  for (const auto& pair : planes_) {
    if (pair.second.horizontal()) {
      if (position.y - character.halfExtents.y < pair.second.offset) return true;
    } else if (characterPlaneWalkable(pair.second)) {
      // Stage 48: inside a walkable slope surface is blocked (headroom).
      // Steep planes are not character solid and never block. The hair of
      // tolerance matters: a snapped position computes feet == top through
      // one division, and round-off must not read as "inside the slope"
      // (that intermittently rejected the grounded snap on descents).
      const f64 top = characterPlaneHeightAt(pair.second, position.x, position.z);
      if (position.y - character.halfExtents.y < top - 1e-4) return true;
    }
  }
  const auto blockedByBox = [&character, &position](const Vec3& center, const Vec3& half) {
    return characterBoxOverlaps(position, character.halfExtents, center, half);
  };
  for (const auto& pair : boxes_) {
    if (blockedByBox(pair.second.center, pair.second.halfExtents)) return true;
  }
  for (const auto& pair : dynamicBoxes_) {
    if (blockedByBox(pair.second.position, pair.second.halfExtents)) return true;
  }
  for (const auto& pair : characters_) {
    if (pair.first == selfId) continue;
    if (blockedByBox(pair.second.position, pair.second.halfExtents)) return true;
  }
  return false;
}

bool PhysicsWorld::characterGroundBelow(const CharacterBody& character, u32 selfId, const Vec3& position,
                                        f64 maxDrop, f64& outFeet) const {
  // Stage 48: GroundBelow is SupportAt with no upward allowance (a surface
  // above the feet is something to step onto, not ground below it).
  return characterSupportAt(character, selfId, position, 1e-6, maxDrop, outFeet);
}

bool PhysicsWorld::characterStepUp(CharacterBody& character, u32 selfId, f64 dt, const Vec3& desiredVelocity,
                                   const Vec3& startPosition) const {
  CharacterBody trial = character;
  trial.position = startPosition;
  trial.position.y += character.stepHeight;                           // phase one: straight up
  if (characterBlocked(trial, selfId, trial.position)) return false;  // no headroom
  trial.velocity.x = desiredVelocity.x;                               // the wall may have eaten these
  trial.velocity.z = desiredVelocity.z;
  trial.velocity.y = 0.0;
  characterCollideAndSlide(trial, selfId, dt);  // phase two: across
  f64 top = 0.0;
  // Phase three: drop back onto whatever is under the lifted feet. The drop is
  // the step height plus a hair, so a surface the character could not have
  // reached is not a step.
  if (!characterGroundBelow(trial, selfId, trial.position, character.stepHeight + 1e-3, top)) return false;
  trial.position.y = top + trial.halfExtents.y;
  trial.velocity.y = 0.0;
  trial.onGround = true;
  const auto progress = [&startPosition](const Vec3& position) {
    const f64 dx = position.x - startPosition.x;
    const f64 dz = position.z - startPosition.z;
    return dx * dx + dz * dz;
  };
  if (progress(trial.position) <= progress(character.position) + 1e-9) return false;  // no gain, no step
  // The step still touched something on the way; keep counting it so callers
  // that watch collisionCount see the kerb they walked into.
  trial.collisionCount = character.collisionCount;
  character = trial;
  return true;
}

void PhysicsWorld::moveCharacter(u32 id, f64 dt, const Vec3& desiredVelocity) {
  CharacterBody* self = characterById(id);
  if (self == nullptr) return;
  CharacterBody& character = *self;
  character.collisionCount = 0U;
  character.intended = desiredVelocity;

  // Horizontal control is direct; gravity owns the vertical. In Physics mode the
  // caller's number is an INTENT instead: scaled by whatever control the body
  // has left after the last shove, with the velocity the contacts gave it riding
  // on top. Animated mode keeps the two assignments exactly as they always were,
  // which is why every world that never asks for a duel is untouched.
  if (character.motion == CharacterMotion::Physics) {
    const f64 control = character.stagger > 0.0 ? kCharacterStaggerControl : 1.0;
    character.velocity.x = desiredVelocity.x * control + character.knock.x;
    character.velocity.z = desiredVelocity.z * control + character.knock.z;
  } else {
    character.velocity.x = desiredVelocity.x;
    character.velocity.z = desiredVelocity.z;
  }
  if (!character.onGround) {
    character.velocity.y = std::max(character.velocity.y - kGravity * dt, -kMaxCharacterFallSpeed);
  }

  const bool wasGrounded = character.onGround;
  const Vec3 startPosition = character.position;
  characterCollideAndSlide(character, id, dt);
  characterResolveVertical(character, id, dt);
  // Stage 48 grounded snap: a character that was grounded stays glued to
  // continuous plane support (slope ascent/descent, flat<->slope joins)
  // instead of sinking a frame into the slope or floating off it. Planes
  // only — box stepping below keeps its tested up-across-down path — and
  // the blocked check refuses snaps into ceilings or through treads.
  if (character.onGround) {
    const f64 feet = character.position.y - character.halfExtents.y;
    f64 top = 0.0;
    if (characterPlaneSupportAt(character.position, feet, kCharacterGroundSnap, kCharacterGroundSnap, top)) {
      CharacterBody snapped = character;
      snapped.position.y = top + snapped.halfExtents.y;
      if (!characterBlocked(snapped, id, snapped.position)) {
        character.position.y = snapped.position.y;
        character.velocity.y = 0.0;
      }
    }
  }
  // Stepping (phase 4): something stopped the ground move short — try to walk up
  // over it instead of into it.
  if (wasGrounded && character.stepHeight > 0.0 && character.collisionCount > 0U) {
    characterStepUp(character, id, dt, desiredVelocity, startPosition);
  }
  // Standing still: verify the support is still there (walking off an edge
  // must drop the character).
  if (character.onGround && !characterSupported(character, id)) character.onGround = false;
}

// --- Duel physics (stage 39) ---

bool PhysicsWorld::setCharacterMotion(u32 id, CharacterMotion mode) {
  CharacterBody* body = characterById(id);
  if (body == nullptr) return false;
  body->motion = mode;
  if (mode == CharacterMotion::Animated) {
    // Leaving a duel clears what the duel left on the body: an authored
    // character never carries someone else's momentum into its next clip.
    body->knock = Vec3{0.0, 0.0, 0.0};
    body->stagger = 0.0;
  }
  return true;
}

void PhysicsWorld::setCharacterMotionAll(CharacterMotion mode) {
  for (auto& pair : characters_) {
    pair.second.motion = mode;
    if (mode == CharacterMotion::Animated) {
      pair.second.knock = Vec3{0.0, 0.0, 0.0};
      pair.second.stagger = 0.0;
    }
  }
}

CharacterMotion PhysicsWorld::characterMotion(u32 id) const {
  const CharacterBody* body = characterById(id);
  return body != nullptr ? body->motion : CharacterMotion::Animated;
}

f64 PhysicsWorld::nudgeCharacter(u32 id, const Vec3& impulse) {
  CharacterBody* body = characterById(id);
  if (body == nullptr || body->motion != CharacterMotion::Physics) return 0.0;
  const f64 gainedX = impulse.x / body->massKg();
  const f64 gainedZ = impulse.z / body->massKg();
  body->knock.x += gainedX;
  body->knock.z += gainedZ;
  const f64 speed = std::sqrt(gainedX * gainedX + gainedZ * gainedZ);
  staggerCharacter(*body, speed);
  return speed;
}

bool PhysicsWorld::characterStaggered(u32 id) const {
  const CharacterBody* body = characterById(id);
  return body != nullptr && body->stagger > 0.0;
}

f64 PhysicsWorld::characterMass(u32 id) const {
  const CharacterBody* body = characterById(id);
  return body != nullptr ? body->massKg() : 0.0;
}

void PhysicsWorld::resolveCharacterContacts() {
  // std::map walks in ascending id order, and that is the whole reason a duel
  // replays identically: the same pair, in the same order, every time.
  for (auto first = characters_.begin(); first != characters_.end(); ++first) {
    auto second = first;
    for (++second; second != characters_.end(); ++second) {
      CharacterBody& a = first->second;
      CharacterBody& b = second->second;
      // Both or nothing. An authored body is scenery with legs: it does not get
      // pushed and it does not push, so half a match can never lose ground.
      if (a.motion != CharacterMotion::Physics || b.motion != CharacterMotion::Physics) continue;
      const f64 depthX = characterAxisOverlap(a.position, a.halfExtents, b.position, b.halfExtents, 0);
      const f64 depthZ = characterAxisOverlap(a.position, a.halfExtents, b.position, b.halfExtents, 2);
      const f64 depthY = characterAxisOverlap(a.position, a.halfExtents, b.position, b.halfExtents, 1);
      if (depthY <= 0.0) continue;  // one is clean over the other: a jump past, not a duel
      // The SHALLOWER of the two horizontal depths is the contact axis: it is the
      // shortest way out of a real overlap, and it is the axis that reads ~0 when
      // two bodies are merely touching — which is how the controller leaves them.
      const f64 depth = std::min(depthX, depthZ);
      if (depth <= -kCharacterContactSkin) continue;
      Vec3 shoveOut{0.0, 0.0, 0.0};
      if (depthX <= depthZ) shoveOut.x = b.position.x < a.position.x ? -1.0 : 1.0;
      else shoveOut.z = b.position.z < a.position.z ? -1.0 : 1.0;
      chargeCharacterPair(a, b, shoveOut, depth);
    }
  }
}

// --- Raycasting (stage 30) ---

namespace {
// Slab test: where does a ray enter and leave an axis-aligned box?
// Returns false when it misses or the box is entirely behind the origin.
bool rayBox(const Vec3& origin, const Vec3& direction, const Vec3& center, const Vec3& halfExtents,
            f64 maxDistance, f64& outDistance, Vec3& outNormal) {
  f64 nearest = 0.0;
  f64 farthest = maxDistance;
  i32 nearAxis = 0;
  f64 nearSign = 0.0;

  const f64 o[3] = {origin.x, origin.y, origin.z};
  const f64 d[3] = {direction.x, direction.y, direction.z};
  const f64 c[3] = {center.x, center.y, center.z};
  const f64 h[3] = {halfExtents.x, halfExtents.y, halfExtents.z};

  for (i32 axis = 0; axis < 3; ++axis) {
    const f64 lo = c[axis] - h[axis];
    const f64 hi = c[axis] + h[axis];
    if (std::abs(d[axis]) < 1e-12) {
      // Parallel to this pair of faces: a miss unless we start between them.
      if (o[axis] < lo || o[axis] > hi) return false;
      continue;
    }
    const f64 inverse = 1.0 / d[axis];
    f64 t1 = (lo - o[axis]) * inverse;
    f64 t2 = (hi - o[axis]) * inverse;
    f64 sign = -1.0;
    if (t1 > t2) {
      const f64 swap = t1;
      t1 = t2;
      t2 = swap;
      sign = 1.0;
    }
    if (t1 > nearest) {
      nearest = t1;
      nearAxis = axis;
      nearSign = sign;
    }
    if (t2 < farthest) farthest = t2;
    if (nearest > farthest) return false;
  }
  outDistance = nearest;
  outNormal = Vec3{0.0, 0.0, 0.0};
  if (nearAxis == 0)
    outNormal.x = nearSign;
  else if (nearAxis == 1)
    outNormal.y = nearSign;
  else
    outNormal.z = nearSign;
  return true;
}

}  // namespace

PhysicsWorld::RayHit PhysicsWorld::raycast(const Vec3& origin, const Vec3& direction, f64 maxDistance,
                                           u32 ignoreCharacter, const std::vector<u32>& ignoredCharacters) const {
  RayHit best;
  const f64 length = direction.length();
  if (length < 1e-12 || maxDistance <= 0.0) return best;
  const Vec3 ray = direction * (1.0 / length);

  const auto consider = [&best](f64 distance, const Vec3& point, const Vec3& normal, u32 character, u32 box,
                                bool ground) {
    if (best.hit && distance >= best.distance) return;
    best.hit = true;
    best.distance = distance;
    best.point = point;
    best.normal = normal;
    best.character = character;
    best.box = box;
    best.ground = ground;
  };

  // --- Static boxes: the walls and cover ---
  // Stage 54: the grid narrows the cast to boxes overlapping cells the
  // segment (origin .. origin + ray * maxDistance) passes through. The
  // segment's axis-aligned bounding box over-covers the segment, so cell
  // enumeration over it is conservative: any box the segment can hit
  // overlaps that AABB, hence shares an enumerated cell. Candidates are
  // evaluated in ascending id order — the exact order (and tie-breaking)
  // of the brute-force scan below, which still runs whenever the segment
  // spans more cells than there are boxes to skip (a kilometres-long ray
  // through an empty world) or the coordinates are not indexable.
  // Characters and planes keep their order either way.
  const Vec3 segmentEnd = origin + ray * maxDistance;
  const f64 probe[6] = {origin.x, origin.y, origin.z, segmentEnd.x, segmentEnd.y, segmentEnd.z};
  bool useGrid = true;
  for (const f64 value : probe) {
    useGrid = useGrid && std::isfinite(value) && std::abs(value) <= 1e9;
  }
  if (useGrid) {
    const i64 minCx = rayGridCellOf(std::min(origin.x, segmentEnd.x));
    const i64 maxCx = rayGridCellOf(std::max(origin.x, segmentEnd.x));
    const i64 minCz = rayGridCellOf(std::min(origin.z, segmentEnd.z));
    const i64 maxCz = rayGridCellOf(std::max(origin.z, segmentEnd.z));
    const f64 cells = (static_cast<f64>(maxCx) - static_cast<f64>(minCx) + 1.0) *
                      (static_cast<f64>(maxCz) - static_cast<f64>(minCz) + 1.0);
    useGrid = cells <= static_cast<f64>(boxes_.size()) * 2.0 + 64.0;
    if (useGrid) {
      std::vector<u32> candidates = oversizedBoxes_;
      for (i64 cx = minCx; cx <= maxCx; ++cx) {
        for (i64 cz = minCz; cz <= maxCz; ++cz) {
          const auto cell = rayGrid_.find(rayGridCellKey(cx, cz));
          if (cell != rayGrid_.end()) {
            candidates.insert(candidates.end(), cell->second.begin(), cell->second.end());
          }
        }
      }
      std::sort(candidates.begin(), candidates.end());
      candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
      for (const u32 id : candidates) {
        const auto entry = boxes_.find(id);
        if (entry == boxes_.end()) continue;  // cannot happen: the grid dies with its boxes
        f64 distance = 0.0;
        Vec3 normal{0.0, 0.0, 0.0};
        if (!rayBox(origin, ray, entry->second.center, entry->second.halfExtents, maxDistance, distance,
                    normal)) {
          continue;
        }
        consider(distance, origin + ray * distance, normal, 0U, id, false);
      }
    }
  }
  if (!useGrid) {
    for (const auto& entry : boxes_) {
      f64 distance = 0.0;
      Vec3 normal{0.0, 0.0, 0.0};
      if (!rayBox(origin, ray, entry.second.center, entry.second.halfExtents, maxDistance, distance, normal)) {
        continue;
      }
      consider(distance, origin + ray * distance, normal, 0U, entry.first, false);
    }
  }

  // --- Characters: the targets ---
  // A character is its axis-aligned box proxy, so the same slab test does.
  for (const auto& entry : characters_) {
    if (entry.first == ignoreCharacter ||
        std::find(ignoredCharacters.begin(),ignoredCharacters.end(),entry.first)!=ignoredCharacters.end()) continue;
    f64 distance = 0.0;
    Vec3 normal{0.0, 0.0, 0.0};
    if (!rayBox(origin, ray, entry.second.position, entry.second.halfExtents, maxDistance, distance,
                normal)) {
      continue;
    }
    consider(distance, origin + ray * distance, normal, entry.first, 0U, false);
  }

  // --- Ground planes (horizontal or tilted) ---
  for (const auto& entry : planes_) {
    const StaticPlane& plane = entry.second;
    const f64 approach = kimia::dot(plane.normal, ray);
    if (std::abs(approach) <= 1e-12) continue;  // ray runs parallel to the plane
    const f64 distance = -plane.signedDistance(origin) / approach;
    if (distance < 0.0 || distance > maxDistance) continue;
    consider(distance, origin + ray * distance, plane.normal, 0U, 0U, true);
  }
  return best;
}

}  // namespace kimia
