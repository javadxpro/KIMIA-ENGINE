#include <kimia/AssetPipeline.h>
#include <kimia/CharacterValidation.h>
#include <kimia/MathUtils.h>
#include <kimia/SceneIO.h>
#include <kimia/Skeleton.h>
#include <kimia/Sky.h>
#include <kimia/World.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

#include "WorldInternal.h"

namespace kimia {

using namespace worldinternal;  // the World module's own toolbox (see the header)

ObjectKind objectKindForName(const std::string& name) {
  if (name == "Player") return ObjectKind::Player;
  if (name == "Ball") return ObjectKind::Ball;
  if (name.rfind("Wall_", 0) == 0) return ObjectKind::Wall;
  if (name.rfind("Block_", 0) == 0) return ObjectKind::Block;
  if (name.rfind("Goal", 0) == 0) return ObjectKind::Goal;
  if (name.rfind("Crate_", 0) == 0) return ObjectKind::Crate;
  if (name.rfind("Model_", 0) == 0) return ObjectKind::Model;
  if (name.rfind("Hole_", 0) == 0) return ObjectKind::Hole;
  return ObjectKind::Decoration;
}

// Blocks, walls and goals become STATIC colliders; the player, the ball and
// the crates are dynamic (the crates are simulated, the player is kinematic).
bool isPhysicsObject(ObjectKind kind) {
  return kind == ObjectKind::Block || kind == ObjectKind::Wall || kind == ObjectKind::Goal;
}

bool isLegacyGoalPart(const std::string& name) {
  return endsWith(name, "PostLeft") || endsWith(name, "PostRight") || endsWith(name, "Bar");
}

void applyBallType(BallConfig& ball, BallType type) {
  if (type == BallType::Fantasy) {
    ball.type = BallType::Fantasy;
    ball.radius = kWorldFantasyRadius;
    ball.restitution = kWorldFantasyRestitution;
    ball.friction = kWorldFantasyFriction;
    ball.rollingFriction = kWorldFantasyRollingFriction;
    ball.color = Vec3{0.75, 0.25, 0.9};
  } else {
    ball.type = BallType::Accurate;
    ball.radius = kWorldAccurateRadius;
    ball.restitution = kWorldAccurateRestitution;
    ball.friction = kWorldAccurateFriction;
    ball.rollingFriction = kWorldAccurateRollingFriction;
    ball.color = Vec3{0.95, 0.95, 0.92};
  }
}

EnvironmentColors environmentColors(EnvironmentKind kind) {
  switch (kind) {
    case EnvironmentKind::Sand: return EnvironmentColors{Vec3{0.76, 0.70, 0.50}, Vec3{0.78, 0.60, 0.38}};
    case EnvironmentKind::Night: return EnvironmentColors{Vec3{0.16, 0.26, 0.20}, Vec3{0.03, 0.04, 0.10}};
    case EnvironmentKind::Asphalt: return EnvironmentColors{Vec3{0.30, 0.30, 0.32}, Vec3{0.62, 0.70, 0.82}};
    default: return EnvironmentColors{Vec3{0.22, 0.45, 0.24}, Vec3{0.40, 0.62, 0.88}};
  }
}

void applyProfileDefaults(WorldData& world) {
  world.player.speed = world.profile.playerSpeed;
  applyBallType(world.ball, world.profile.ballDefault);
  world.environment = world.profile.environment;
}

void buildEmptyWorldScene(WorldData& world) {
  world.scene.clear();
  EntityData ground;
  ground.name = "Ground";
  ground.mesh = MeshKind::Plane;
  ground.transform.scale = Vec3{world.profile.fieldWidth, 1.0, world.profile.fieldLength};
  ground.color = environmentColors(world.environment).floor;
  ground.roughness = 0.95;
  world.scene.create(ground);
}

Vec3 WorldEditor::ballRest() const {
  const EntityData* ball = world_.scene.get(ballEntity());
  if (ball != nullptr) return ball->transform.position;
  return Vec3{0.0, world_.ball.radius, 0.0};
}

Vec3 WorldEditor::playerRest() const {
  const EntityData* player = world_.scene.get(playerEntity());
  Vec3 rest = player != nullptr ? player->transform.position : Vec3{0.0, 0.5, 4.0};
  // End for end: after the half-time switch the human rests on the 180°-
  // rotated mark — the same turn the camera and the stick take.
  if (sidesSwapped_) {
    rest.x = -rest.x;
    rest.z = -rest.z;
  }
  return rest;
}

WorldEditor::WorldEditor() {
  // The default import folder and model/image loader must agree even when a
  // caller constructs the editor directly (the app may later override it).
  assets_.setProjectRoot(importDir_);
  refreshProfiles();  // built-ins (plus any *.kimiaprofile next to the app)
  rebuildPhysics();
}

std::string WorldEditor::assetPath(const std::string& file) const {
  if (file.empty()) return std::string();
  // Resolution lives in the asset manager (order: the path as stored relative
  // to the working directory, then the project root, with "assets/x" beside a
  // root already named assets). When the file is nowhere, the caller gets its
  // own spelling back so a loader's error message stays readable.
  const std::string resolved = assets_.resolve(file);
  return resolved.empty() ? file : resolved;
}

// Stage 49: world-axis half extents of an entity box rotated by `q` — the
// conservative AABB the axis-aligned physics stores for a rotated
// collider entity (half'_i = sum_j |R_ij| * half_j; R from the column-major
// toMat4, R_ij = at(j, i)). Identity rotation returns the input unchanged,
// so unrotated content collides exactly as before. The baked box always
// covers the rendered rotated box: a solid entity can no longer be walked
// through where it visibly stands (the pre-49 AABB ignored rotation).
static Vec3 rotatedBoxHalf(const Quat& q, const Vec3& half) {
  const Mat4 m = q.normalized().toMat4();
  return Vec3{std::abs(m.at(0, 0)) * half.x + std::abs(m.at(1, 0)) * half.y +
                  std::abs(m.at(2, 0)) * half.z,
              std::abs(m.at(0, 1)) * half.x + std::abs(m.at(1, 1)) * half.y +
                  std::abs(m.at(2, 1)) * half.z,
              std::abs(m.at(0, 2)) * half.x + std::abs(m.at(1, 2)) * half.y +
                  std::abs(m.at(2, 2)) * half.z};
}

void WorldEditor::rebuildPhysicsForProfile() { rebuildPhysics(); }

WorldEditor::EntityPhysicsBodies WorldEditor::buildEntityPhysics(const EntityData& entity) {
  EntityPhysicsBodies bodies;
  bodies.name = entity.name;
  // Pickup visuals never leave a collider behind when collected. Ambiguous
  // tags are not pickups and retain their authored physics.
  if (lootMode() && pickupType(entity,armorMode())!=0) return bodies;
  // A body COMPONENT wins over the name (stage 31). Until now what an
  // object did was decided entirely by what it was called: "Crate_*" was
  // pushable, "Block_*" was solid, and an imported model was scenery you
  // could walk through. A component lets any entity — including one you
  // imported yourself — be solid, pushable or a rolling ball.
  if (entity.body.has_value()) {
    const BodyComponent& body = *entity.body;
    const Vec3 half = entity.transform.scale * 0.5;
    switch (body.kind) {
      case BodyKind::Static:
        bodies.staticBoxes.push_back(
            physics_.addBox(entity.transform.position, rotatedBoxHalf(entity.transform.rotation, half)));
        return bodies;
      case BodyKind::Dynamic: {
        DynamicBox box;
        box.position = entity.transform.position;
        box.halfExtents = rotatedBoxHalf(entity.transform.rotation, half);
        box.mass = body.mass;
        box.density = body.density;
        box.restitution = body.restitution;
        box.friction = body.friction;
        box.rollingFriction = body.friction;
        bodies.dynamicBox = physics_.addDynamicBox(box);
        crateIds_[entity.name] = bodies.dynamicBox;
        crateBodyIds_.push_back(bodies.dynamicBox);
        return bodies;
      }
      case BodyKind::Sphere: {
        SphereBody sphere;
        sphere.position = entity.transform.position;
        // A radius of 0 means "work it out from the transform", so the
        // editor does not have to keep two numbers in step.
        sphere.radius = body.radius > 0.0 ? body.radius : std::max(half.x, std::max(half.y, half.z));
        sphere.mass = body.mass;
        sphere.density = body.density;
        sphere.restitution = body.restitution;
        sphere.friction = body.friction;
        sphere.rollingFriction = body.friction;
        bodies.sphere = physics_.addSphere(sphere);
        return bodies;
      }
      case BodyKind::None: return bodies;  // explicitly decoration: drawn, never collided with
    }
  }
  const ObjectKind kind = objectKindForName(entity.name);
  if (kind == ObjectKind::Block || kind == ObjectKind::Wall) {
    bodies.staticBoxes.push_back(
        physics_.addBox(entity.transform.position, rotatedBoxHalf(entity.transform.rotation, entity.transform.scale * 0.5)));
  } else if (kind == ObjectKind::Goal && !isLegacyGoalPart(entity.name)) {
    // A single-entity goal: two posts + a crossbar.
    const f64 width = entity.transform.scale.x;
    const f64 halfHeight = entity.transform.scale.y * 0.5;
    const Vec3 at = entity.transform.position;
    const Quat& rotQ = entity.transform.rotation;
    const auto part = [&](Vec3 localCenter, Vec3 localHalf) {
      bodies.staticBoxes.push_back(
          physics_.addBox(at + rotQ.normalized().rotate(localCenter), rotatedBoxHalf(rotQ, localHalf)));
    };
    part(Vec3{-width * 0.5 + 0.06, 0.0, 0.0}, Vec3{0.06, halfHeight, 0.06});
    part(Vec3{width * 0.5 - 0.06, 0.0, 0.0}, Vec3{0.06, halfHeight, 0.06});
    part(Vec3{0.0, halfHeight, 0.0}, Vec3{width * 0.5 + 0.06, 0.06, 0.06});
  } else if (kind == ObjectKind::Goal && isLegacyGoalPart(entity.name)) {
    bodies.staticBoxes.push_back(
        physics_.addBox(entity.transform.position, rotatedBoxHalf(entity.transform.rotation, entity.transform.scale * 0.5)));
  } else if (kind == ObjectKind::Crate) {
    DynamicBox crate;
    crate.position = entity.transform.position;
    crate.halfExtents = rotatedBoxHalf(entity.transform.rotation, entity.transform.scale * 0.5);
    crate.density = world_.profile.crateDensity;
    crate.mass = crate.density > 0.0 ? 0.0 : kWorldCrateMass;
    crate.restitution = kWorldCrateRestitution;
    crate.friction = kWorldCrateFriction;
    crate.rollingFriction = kWorldCrateRollingFriction;
    bodies.dynamicBox = physics_.addDynamicBox(crate);
    crateIds_[entity.name] = bodies.dynamicBox;
    crateBodyIds_.push_back(bodies.dynamicBox);
  }
  return bodies;
}

void WorldEditor::removeEntityPhysics(EntityHandle handle) {
  const auto found = entityBodies_.find(handle);
  if (found != entityBodies_.end()) {
    for (const u32 id : found->second.staticBoxes) physics_.removeBox(id);
    if (found->second.dynamicBox != 0U) {
      physics_.removeDynamicBox(found->second.dynamicBox);
      const auto crate = crateIds_.find(found->second.name);
      if (crate != crateIds_.end() && crate->second == found->second.dynamicBox) crateIds_.erase(crate);
      const auto at = std::find(crateBodyIds_.begin(), crateBodyIds_.end(), found->second.dynamicBox);
      if (at != crateBodyIds_.end()) crateBodyIds_.erase(at);
    }
    if (found->second.sphere != 0U) physics_.removeSphere(found->second.sphere);
    entityBodies_.erase(found);
  }
  // The IkIgnore entry, if any (at most one per handle; list sorted).
  const auto volume = std::lower_bound(
      ikIgnoreBoxes_.begin(), ikIgnoreBoxes_.end(), handle,
      [](const IkIgnoreVolume& v, EntityHandle h) { return v.handle < h; });
  if (volume != ikIgnoreBoxes_.end() && volume->handle == handle) ikIgnoreBoxes_.erase(volume);
}

bool WorldEditor::syncEntityPhysics(EntityHandle handle) {
  const EntityData* entity = world_.scene.get(handle);
  const auto tracked = entityBodies_.find(handle);
  const std::string oldName = tracked != entityBodies_.end() ? tracked->second.name : std::string();
  const auto goalish = [](const std::string& name) {
    return !name.empty() &&
           (objectKindForName(name) == ObjectKind::Goal || name.find("Goal") != std::string::npos);
  };
  if (goalish(oldName)) return false;
  if (entity == nullptr) {
    // A deleted Ball also goes through the rebuild: ballRest() reads the
    // entity's presence, so the sphere's home spot is rebuild business.
    if (objectKindForName(oldName) == ObjectKind::Ball) return false;
    removeEntityPhysics(handle);
    return true;
  }
  // The ball check is by NAME, not ballEntity(): in a world with no
  // Ball entity that name lookup misses, and a Scene::find miss pays a
  // full O(N) index rebuild — per localized edit (measured 3.5 ms at
  // 5000 entities before this was a name compare).
  if (objectKindForName(entity->name) == ObjectKind::Ball || goalish(entity->name)) return false;
  removeEntityPhysics(handle);
  entityBodies_[handle] = buildEntityPhysics(*entity);
  if (entity->name.find("IkIgnore") != std::string::npos) {
    const IkIgnoreVolume volume{handle, entity->transform.position,
                                rotatedBoxHalf(entity->transform.rotation, entity->transform.scale * 0.5) +
                                    Vec3{1e-4, 1e-4, 1e-4}};
    const auto at = std::lower_bound(
        ikIgnoreBoxes_.begin(), ikIgnoreBoxes_.end(), handle,
        [](const IkIgnoreVolume& v, EntityHandle h) { return v.handle < h; });
    ikIgnoreBoxes_.insert(at, volume);
  }
  return true;
}

void WorldEditor::rebuildPhysics() {
  physics_.clear();
  physics_.addPlane(0.0);
  // The breeze comes from the world's profile, so a world plays in the same
  // wind it was saved with (calm by default: windSpeed 0).
  physics_.setWind(makeWind(world_.profile.windSpeed, world_.profile.windDirection));
  // Weather (stage 24): rain soaks the pitch, so the surface is as slick as
  // the wetter of «how wet the profile says it is» and «how hard it rains».
  physics_.setWetness(pitchWetness());
  // What the pitch is made of (stage 35). Content names it and supplies the
  // numbers; physics only multiplies them into the ground contact. Grass is
  // {1.0, 1.0}, so a world that never asked for a material is unchanged.
  const SurfaceTuning tuning = surfaceTuning(world_.profile.surface);
  physics_.setSurfaceMaterial(SurfaceMaterial{tuning.grip, tuning.restitution});
  // Contact play (stage 39): whose decision the feet obey. Off is every world in
  // this repo — a profile that never wrote `contact on` walks into an opponent
  // and stops, exactly as it did, because nothing in the solver runs for a body
  // in Animated mode. On, the pair exchange below decides who moves whom.
  physics_.setCharacterMotionDefault(world_.profile.contactPhysics ? CharacterMotion::Physics
                                                                   : CharacterMotion::Animated);
  crateIds_.clear();
  crateBodyIds_.clear();
  ikIgnoreBoxes_.clear();  // stage 54: re-baked below, beside the colliders
  entityBodies_.clear();   // stage 55: re-recorded below, per entity
  std::map<std::string, GoalGroup> goals;
  scanGoals(world_.scene, goals);
  // Where the goals are, so the AI knows whether it has a net to shoot at.
  goalAtPlusEnd_ = false;
  goalAtMinusEnd_ = false;
  for (const auto& entry : goals) {
    if (!entry.second.valid()) continue;
    (entry.second.z() > 0.0 ? goalAtPlusEnd_ : goalAtMinusEnd_) = true;
  }
  world_.scene.forEach([this](EntityHandle handle, const EntityData& entity) {
    // Stage 54: IkIgnore volumes for groundBelow's footing filter, baked
    // with the same rotated-half extents (and containment epsilon) the
    // probe used to recompute by walking the whole scene. Collected for
    // every such entity — pickups included — exactly as the old scan saw
    // them; handle order is preserved (see groundBelow).
    if (entity.name.find("IkIgnore") != std::string::npos) {
      ikIgnoreBoxes_.push_back(IkIgnoreVolume{
          handle, entity.transform.position,
          rotatedBoxHalf(entity.transform.rotation, entity.transform.scale * 0.5) + Vec3{1e-4, 1e-4, 1e-4}});
    }
    entityBodies_[handle] = buildEntityPhysics(entity);
  });
  SphereBody ball;
  ball.position = ballRest();
  ball.radius = world_.ball.radius;
  ball.density = world_.profile.ballDensity;
  ball.mass = ball.density > 0.0 ? 0.0 : kWorldBallMass;
  ball.restitution = world_.ball.restitution;
  ball.friction = world_.ball.friction;
  ball.rollingFriction = world_.ball.rollingFriction;
  // Objects placed on the ball's spawn point must not swallow the ball:
  // raise it on top of the overlapping colliders instead of spawning inside.
  const f64 raised = physics_.resolveSpawnHeight(ball.position, ball.radius,
                                                 std::max(world_.halfLength(), world_.halfWidth()));
  if (raised > ball.position.y) ball.position.y = raised;
  ballId_ = physics_.addSphere(ball);
}

Vec3 WorldEditor::cratePosition(const std::string& name) const {
  if (playing()) {
    const auto found = crateIds_.find(name);
    if (found != crateIds_.end()) {
      const DynamicBox* crate = physics_.dynamicBox(found->second);
      if (crate != nullptr) return crate->position;
    }
  }
  const EntityData* entity = world_.scene.get(world_.scene.find(name));
  return entity != nullptr ? entity->transform.position : Vec3{0.0, 0.0, 0.0};
}

f64 WorldEditor::ballMassKg() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  return ball != nullptr ? ball->massKg() : 0.0;
}

f64 WorldEditor::crateMassKg(const std::string& name) const {
  const auto found = crateIds_.find(name);
  const DynamicBox* crate = found != crateIds_.end() ? physics_.dynamicBox(found->second) : nullptr;
  return crate != nullptr ? crate->massKg() : 0.0;
}

Vec3 WorldEditor::ballPosition() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  return ball != nullptr ? ball->position : ballRest();
}

Vec3 WorldEditor::ballVelocity() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  return ball != nullptr ? ball->velocity : Vec3{0.0, 0.0, 0.0};
}

void WorldEditor::setBallPosition(const Vec3& position) {
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball != nullptr) ball->position = position;
}

void WorldEditor::setBallVelocity(const Vec3& velocity) {
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball != nullptr) ball->velocity = velocity;
}

Vec3 WorldEditor::crateVelocity(const std::string& name) const {
  const auto found = crateIds_.find(name);
  if (found != crateIds_.end()) {
    const DynamicBox* crate = physics_.dynamicBox(found->second);
    if (crate != nullptr) return crate->velocity;
  }
  return Vec3{0.0, 0.0, 0.0};
}

void WorldEditor::setCrateVelocity(const std::string& name, const Vec3& velocity) {
  const auto found = crateIds_.find(name);
  if (found != crateIds_.end()) {
    DynamicBox* crate = physics_.dynamicBox(found->second);
    if (crate != nullptr) crate->velocity = velocity;
  }
}

void WorldEditor::setMoveInput(f64 x, f64 z) {
  moveInput_.x = x;
  moveInput_.z = z;
}

void WorldEditor::resetBallToCenter() {
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return;
  ball->position = ballRest();
  ball->velocity = Vec3{0.0, 0.0, 0.0};
}

void WorldEditor::applyEnvironmentToScene() {
  EntityData* ground = world_.scene.get(world_.scene.find("Ground"));
  if (ground != nullptr) ground->color = environmentColors(world_.environment).floor;
}

void WorldEditor::createWorld() { createWorld(world_.profile); }

void WorldEditor::createWorld(const GameProfile& profile) {
  sceneHistory_.clear();
  modelSetupUndo_.reset();
  aiPower_.clear();
  arenaLootDrops_.clear();
  world_ = WorldData{};
  world_.profile = profile;
  applyProfileDefaults(world_);
  buildEmptyWorldScene(world_);
  // An arena needs COVER. Without it every fighter can see every other
  // fighter from anywhere and the match is decided in seconds — the first
  // build produced 183 kills a minute in an empty box. These blocks are
  // real static bodies, so they stop bullets as well as bodies.
  if (world_.profile.arena) {
    const f64 spanX = world_.halfWidth() * 0.55;
    const f64 spanZ = world_.halfLength() * 0.55;
    const Vec3 spots[] = {
        {0.0, 0.0, 0.0},          {spanX, 0.0, spanZ},     {-spanX, 0.0, spanZ},
        {spanX, 0.0, -spanZ},     {-spanX, 0.0, -spanZ},   {0.0, 0.0, spanZ * 1.4},
        {0.0, 0.0, -spanZ * 1.4}, {spanX * 1.3, 0.0, 0.0}, {-spanX * 1.3, 0.0, 0.0},
    };
    i32 index = 1;
    for (const Vec3& spot : spots) {
      EntityData block;
      block.name = "Block_" + std::to_string(index++);
      block.transform.position = Vec3{spot.x, kWorldBlockMedium * 0.5, spot.z};
      block.transform.scale = Vec3{kWorldBlockMedium * 1.6, kWorldBlockMedium, kWorldBlockMedium * 1.6};
      block.mesh = MeshKind::Cube;
      block.color = Vec3{0.55, 0.48, 0.38};
      world_.scene.create(block);
    }
  }
  hasWorld_ = true;
  lastError_.clear();
  screen_ = Screen::Builder;
  managed_.clear();
  managedIndex_ = 0U;
  rebuildPhysics();
  resetBallToCenter();
}

bool WorldEditor::loadWorld(const std::string& path, std::string& error) {
  WorldData loaded;
  if (!WorldIO::loadFromFile(path, loaded, error)) {
    lastError_ = error;
    return false;
  }
  sceneHistory_.clear();
  modelSetupUndo_.reset();
  aiPower_.clear();
  arenaLootDrops_.clear();
  world_ = std::move(loaded);
  hasWorld_ = true;
  lastError_.clear();
  applyEnvironmentToScene();
  managed_.clear();
  managedIndex_ = 0U;
  screen_ = Screen::Builder;
  rebuildPhysics();
  resetBallToCenter();
  return true;
}

bool WorldEditor::loadWorldText(const std::string& text, std::string& error) {
  if (playing()) {error="stop play before importing";return false;}
  if (text.size()>32U*1024U*1024U || text.find('\0')!=std::string::npos) {
    error="invalid project or project exceeds 32 MB";return false;
  }
  const usize lineEnd=text.find('\n');
  std::string header=text.substr(0,lineEnd);
  if (!header.empty() && header.back()=='\r') header.pop_back();
  bool known=false;
  for (i32 version=1;version<=SceneIO::kVersion;++version)
    if (header=="# KIMIA scene v"+std::to_string(version)) known=true;
  if (!known) {error="not a supported KIMIA project header";return false;}
  WorldData loaded;
  if (!WorldIO::load(text,loaded,error)) return false;
  sceneHistory_.clear();modelSetupUndo_.reset();aiPower_.clear();
  arenaLootDrops_.clear();
  world_=std::move(loaded);hasWorld_=true;lastError_.clear();
  selected_.clear();applyEnvironmentToScene();managed_.clear();managedIndex_=0U;
  screen_=Screen::Builder;rebuildPhysics();resetBallToCenter();
  return true;
}

bool WorldEditor::saveWorld(const std::string& path, std::string& error) {
  if (!hasWorld_) {
    error = "no world to save";
    lastError_ = error;
    return false;
  }
  if (!WorldIO::saveToFile(world_, path, error)) {
    lastError_ = error;
    return false;
  }
  lastError_.clear();
  return true;
}

SceneHistory::Transaction WorldEditor::beginSceneEdit() { return sceneHistory_.begin(world_.scene); }
bool WorldEditor::commitSceneEdit(SceneHistory::Transaction transaction) {
  return hasWorld_ && !playing() && sceneHistory_.commit(std::move(transaction),world_.scene);
}
bool WorldEditor::canUndoSceneEdit() const { return hasWorld_ && !playing() && sceneHistory_.canUndo(world_.scene); }
bool WorldEditor::canRedoSceneEdit() const { return hasWorld_ && !playing() && sceneHistory_.canRedo(world_.scene); }
bool WorldEditor::undoSceneEdit(std::string& error) {
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  if (!sceneHistory_.undo(world_.scene,error)) return false;
  if (entity(selected_)==nullptr) selected_.clear();
  modelSetupUndo_.reset();refreshManaged();rebuildPhysics();return true;
}
bool WorldEditor::redoSceneEdit(std::string& error) {
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  if (!sceneHistory_.redo(world_.scene,error)) return false;
  if (entity(selected_)==nullptr) selected_.clear();
  modelSetupUndo_.reset();refreshManaged();rebuildPhysics();return true;
}

Vec3 WorldEditor::squadPosition(u32 id) const {
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return Vec3{0.0, 0.0, 0.0};
  return body->position;
}

void WorldEditor::setSquadPosition(u32 id, const Vec3& position) {
  CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return;
  body->position = position;
  body->velocity = Vec3{0.0, 0.0, 0.0};
}

f64 WorldEditor::squadSpeed(u32 id) const {
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return 0.0;
  return std::sqrt(body->velocity.x * body->velocity.x + body->velocity.z * body->velocity.z);
}

f64 WorldEditor::squadFacing(u32 id) const {
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return 0.0;
  // Face the way you are running. Standing still, the human keeps its aim
  // and everyone else faces up the pitch, so nobody stares at their feet.
  const f64 speed = std::sqrt(body->velocity.x * body->velocity.x + body->velocity.z * body->velocity.z);
  if (id == kPrimaryCharacter && playerMotor() != nullptr) {
    // The motor turns the body at its own rate, so the heading is state:
    // what the last frames of movement left it at, not what this frame's
    // velocity says. Standing still keeps that heading, which is what a
    // person does.
    return playerFacing_;
  }
  // Yaw convention (renderer RotY, right-handed): model front +Z maps to
  // world (sin(yaw), cos(yaw)) in XZ, so facing the velocity takes
  // atan2(vx, vz). The previous atan2(vx, -vz) faced the Z mirror of the
  // velocity — characters moonwalked whenever they moved mainly along Z
  // (measured phase 45: velocity·facing = -0.93 for a +Z walker), which
  // also pointed every gait cycle's sweep against the body's travel.
  if (speed > 0.15) return std::atan2(body->velocity.x, body->velocity.z);
  if (id == kPrimaryCharacter) return aimYaw_;
  // On the curb, everyone faces the street (team 1 sits on the -x side).
  if (seatOf_.count(id) > 0U) return body->position.x < 0.0 ? 1.5707963267948966 : -1.5707963267948966;
  return body->team == 1U ? 3.14159265358979323846 : 0.0;
}

u32 WorldEditor::addGroundSlope(const Vec3& normal, f64 offset) {
  return physics_.addSlope(normal, offset);
}

WorldEditor::GroundHit WorldEditor::groundBelow(const Vec3& from, f64 maxDistance) const {
  GroundHit out;
  if (!(maxDistance > 0.0) || !std::isfinite(from.x + from.y + from.z)) return out;
  // Phase 47 material filtering: not every struck surface is footing.
  // (1) Slope filter: surfaces steeper than ~63 deg (normal.y < 0.45) are
  // walls, not ground — foot IK/pelvis must not plant on them.
  // (2) Entity exclusion: authored volumes whose name contains "IkIgnore"
  // (e.g. Block_IkIgnoreGlass) are decorative/non-load-bearing: the probe
  // must not report them as footing. Entities are boxes in this engine
  // (centre +- scale/2, rotation baked like the physics boxes).
  // Stage 49 fall-through: a filtered hit does not end the probe — the
  // cast continues below it, so a thin ignored skin (a glass panel over
  // real ground) still reports the footing under it. The fall-through is
  // capped at 0.10 m below the FIRST filtered hit: a deeper hit keeps the
  // phase-47 semantics (a thick ignored slab stood upon reports no
  // footing, and the lower ground is not substituted for it).
  constexpr f64 kFallThroughCap = 0.10;
  Vec3 origin = from;
  f64 remaining = maxDistance;
  f64 traveled = 0.0;
  f64 firstFilteredY = 0.0;
  bool haveFiltered = false;
  for (i32 pass = 0; pass < 8; ++pass) {
    const PhysicsWorld::RayHit hit =
        physics_.raycast(origin, Vec3{0.0, -1.0, 0.0}, remaining, 0U, physics_.characterIds());
    if (!hit.hit) return out;
    traveled += hit.distance;
    bool filtered = hit.normal.y < 0.45;  // (1) slope filter
    // Where the next cast starts if this hit is filtered: just below the
    // hit point. An IkIgnore box instead jumps clear under the whole box —
    // a cast resumed inside it re-hits its own faces and burns the pass
    // budget without ever leaving the volume.
    f64 advanceToY = hit.point.y - 1e-3;
    if (!filtered) {
      // Stage 54: the baked IkIgnore list (rebuildPhysics), in the same
      // handle order the old scene walk used — first containing volume
      // wins, its underside is where the cast resumes.
      for (const auto& volume : ikIgnoreBoxes_) {
        const Vec3& center = volume.center;
        const Vec3& half = volume.half;
        const Vec3 d{hit.point.x - center.x, hit.point.y - center.y, hit.point.z - center.z};
        if (std::abs(d.x) <= half.x && std::abs(d.y) <= half.y && std::abs(d.z) <= half.z) {
          filtered = true;
          advanceToY = center.y - half.y - 1e-3;
          break;
        }
      }
    }
    if (filtered) {
      if (!haveFiltered) {
        firstFilteredY = hit.point.y;
        haveFiltered = true;
      }
      origin = Vec3{hit.point.x, advanceToY, hit.point.z};
      remaining = maxDistance - traveled;
      if (remaining <= 0.0) return out;
      continue;
    }
    if (haveFiltered && firstFilteredY - hit.point.y > kFallThroughCap) return out;
    out.hit = true;
    out.point = hit.point;
    out.normal = hit.normal;
    out.distance = traveled;
    return out;
  }
  return out;
}
void WorldEditor::setArmIkTarget(u32 characterId, usize side, Vec3 worldPos, f64 weight) {
  if (side > 1U) return;
  CharacterAnimation& anim = characterAnims_[characterId];
  anim.armTargetWorld[side] = worldPos;
  anim.armTargetWeight[side] = std::clamp(weight, 0.0, 1.0);
  anim.armTargetSet[side] = true;
}

void WorldEditor::clearArmIkTarget(u32 characterId, usize side) {
  if (side > 1U) return;
  const auto at = characterAnims_.find(characterId);
  if (at == characterAnims_.end()) return;
  at->second.armTargetSet[side] = false;
  at->second.armTargetWeight[side] = 0.0;
}

bool WorldEditor::animDebugState(u32 id, AnimDebugState& out) const {
  out = AnimDebugState{};
  const auto at = characterAnims_.find(id);
  if (at == characterAnims_.end() || !at->second.valid) return false;
  const CharacterAnimation& anim = at->second;
  out.valid = true;
  out.gait = gaitState(id);
  out.clip = characterClip(id);
  out.bodyPosition = squadPosition(id);
  out.facingYaw = squadFacing(id);
  for (usize f = 0; f < 2U; ++f) {
    out.footAnchorWorld[f] = anim.dbgAnchorWorld[f];
    out.footAnchorValid[f] = anim.dbgAnchorValid[f];
    out.ikTargetWorld[f] = anim.ikTargetWorld[f];
    out.ikEngaged[f] = anim.ikValid[f];
    out.ikWeight[f] = anim.ikWeight[f];
    out.lockPlantWorld[f] = anim.lockPlanted[f];
    out.lockPlantValid[f] = anim.lockPlantedValid[f];
    out.lockGain[f] = anim.lockGain[f];
    out.armTargetWorld[f] = anim.armTargetWorld[f];
    out.armTargetSet[f] = anim.armTargetSet[f];
    out.armWeight[f] = anim.armWeight[f];
    out.armEngaged[f] = anim.armValid[f];
    out.armAnchorWorld[f] = anim.dbgArmAnchorWorld[f];
    out.armAnchorValid[f] = anim.dbgArmAnchorValid[f];
    out.armFlexionDeg[f] = anim.dbgArmFlexionDeg[f];
  }
  out.warpTargetWorld = anim.warpTargetWorld;
  out.warpActive = anim.warpWindow > 0.0;
  out.warpYawOffset = anim.warpYawApplied;
  {  // warp offset back to world XZ for display
    Vec3 scale{1.0, 1.0, 1.0};
    if (const EntityData* role = characterRoleEntity(id)) scale = role->transform.scale;
    const f64 c = std::cos(out.facingYaw), s = std::sin(out.facingYaw);
    const f64 mx = anim.warpOffsetModel.x * scale.x;
    const f64 mz = anim.warpOffsetModel.z * scale.z;
    out.warpOffsetWorld = Vec3{mx * c + mz * s, 0.0, -mx * s + mz * c};
  }
  out.strideScale = anim.strideScale;
  out.rootSpeed = anim.rootSpeed;
  out.playbackSpeed = anim.speed;
  out.strideLength[0] = anim.strideLength[0];
  out.strideLength[1] = anim.strideLength[1];
  out.rootDropY = anim.rootDropY;
  for (usize f = 0; f < 2U; ++f) {
    out.groundNormalWorld[f] = anim.groundNormalWorld[f];
    out.kneeWorld[f] = anim.dbgKneeWorld[f];
    out.poleDirWorld[f] = anim.poleDirWorld[f];
    out.flexionDeg[f] = anim.dbgFlexionDeg[f];
    out.penetration[f] = anim.dbgPenetration[f];
    out.supportValid[f] = anim.supportValid[f];
  }
  out.pelvisTiltRoll = anim.pelvisTiltRoll;
  out.pelvisTiltPitch = anim.pelvisTiltPitch;
  out.stepHeight = anim.stepHeight;
  out.stepAge = anim.stepAge;
  out.rootTrail.clear();
  if (anim.rootTrailCount > 0U) {
    out.rootTrail.reserve(anim.rootTrailCount);
    const usize start = (anim.rootTrailHead + 48U - anim.rootTrailCount) % 48U;
    for (usize i = 0; i < anim.rootTrailCount; ++i) {
      out.rootTrail.push_back(anim.rootTrailBuf[(start + i) % 48U]);
    }
  }
  return true;
}

bool WorldEditor::squadAirborne(u32 id) const {
  const CharacterBody* body = physics_.characterById(id);
  return body != nullptr && !body->onGround;
}

u32 WorldEditor::squadTeam(u32 id) const {
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return 0U;
  return body->team;
}

// Line up the two sides. The player (character 1) always keeps team 1 and
// its own resting spot; the rest are spread evenly across the width of the
// field, team 1 on the player's half (+Z) and team 2 on the far half (-Z),
// one third of the way out from the middle so nobody starts inside a wall.
//
// With «slot» lines the row becomes a shape: each player takes the place the
// profile wrote, measured from their OWN goal, and both sides read the same
// list mirrored. A profile without them gets the row, unchanged, because that
// is what every saved profile expects.
u32 WorldEditor::squadIndexFor(u32 id) const {
  const u32 size = world_.profile.teamSize;
  if (id == kPrimaryCharacter) return size == 0U ? 0U : size - 1U;  // the human: the last slot
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return 0U;
  u32 index = 0U;
  for (const u32 other : physics_.characterIds()) {
    if (other == id) break;
    if (other == kPrimaryCharacter) continue;
    const CharacterBody* mate = physics_.characterById(other);
    if (mate == nullptr || mate->team != body->team) continue;
    ++index;
  }
  return index;
}

const SquadSlot* WorldEditor::squadSlotFor(u32 id) const {
  const std::vector<SquadSlot>& slots = world_.profile.squad;
  // The human has no slot to hold: they go where the stick sends them, and
  // reading a slot for them would make the HUD claim a role nobody plays.
  if (slots.empty() || id == kPrimaryCharacter) return nullptr;
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr || body->team == 0U) return nullptr;
  // More players than lines: the shape restarts. A formation is a tuning
  // number, not a correctness one, so nine lines still line eleven players up.
  return &slots[squadIndexFor(id) % static_cast<u32>(slots.size())];
}

void WorldEditor::spawnSquads() {
  const u32 size = world_.profile.teamSize;
  const bool duel = size == 1U && matchMode();
  physics_.character()->team = (size > 1U || duel) ? 1U : 0U;
  if (size == 0U) return;
  if (size == 1U && !duel) return;  // single-player profile: nothing to spawn

  const CharacterBody shape;  // default half extents
  const f64 rowZ = world_.halfLength() / 3.0;
  const f64 feet = playerRest().y;
  if (duel) {
    // A street duel: just the human and one opponent, each in front of
    // their own goal. The same call runs after every goal, so kickoff
    // after a goal needs no special case.
    CharacterBody foe = shape;
    foe.team = 2U;
    foe.position = Vec3{0.0, feet, -attackDirectionZ(2U, sidesSwapped_) * rowZ};
    physics_.addCharacter(foe);
    return;
  }
  const std::vector<SquadSlot>& slots = world_.profile.squad;
  const f64 span = world_.halfWidth() - kPlayerMargin;
  const f64 limit = world_.halfLength() - kPlayerMargin;
  for (u32 team = 1U; team <= 2U; ++team) {
    // Team 1 is a man short: the human player is already on the pitch.
    const u32 count = team == 1U ? size - 1U : size;
    const f64 forward = attackDirectionZ(team, sidesSwapped_);
    const f64 ownGoalZ = -forward * world_.halfLength();
    for (u32 index = 0U; index < count; ++index) {
      CharacterBody body = shape;
      body.team = team;
      if (!slots.empty()) {
        // depth -1 is on their own line, +1 on the far one. Goals keep their
        // own margin because the wall is where the net hangs. The half-time
        // switch turns the shape end for end (both axes), not a mirror.
        const SquadSlot& slot = slots[index % static_cast<u32>(slots.size())];
        const f64 slotX = sidesSwapped_ ? -slot.x : slot.x;
        body.position.x = std::min(span, std::max(-span, slotX * span));
        body.position.z = ownGoalZ + forward * (0.5 * (slot.depth + 1.0)) * (2.0 * limit);
      } else {
        // Evenly spaced slots: (i + 1) / (count + 1) maps to -span..+span.
        const f64 t = static_cast<f64>(index + 1U) / static_cast<f64>(count + 1U);
        body.position.x = -span + 2.0 * span * t;
        body.position.z = -forward * rowZ;
      }
      body.position.y = feet;
      physics_.addCharacter(body);
    }
  }
}

const char* WorldEditor::gaitStateName(Gait gait) {
  switch (gait) {
    case Gait::Idle: return "idle";
    case Gait::Walk: return "walk";
    case Gait::Run: return "run";
    case Gait::Sprint: return "sprint";
    case Gait::Stopping: return "stopping";
    case Gait::Start: return "start";
    case Gait::Turn: return "turn";
    case Gait::Backward: return "backward";
  }
  return "idle";
}

WorldEditor::Gait WorldEditor::gaitState(u32 id) const {
  const auto at = gait_.find(id);
  return at == gait_.end() ? Gait::Idle : at->second;
}

f64 WorldEditor::gaitBlend(u32 id) const {
  const auto at = gaitBlend_.find(id);
  return at == gaitBlend_.end() ? 1.0 : at->second;
}

// How everybody is moving, from their REAL velocity (phase 5). Input never
// enters this function: a player pinned to a wall at full input is Idle, an
// AI crossing the pitch with no input at all is Sprint. Stopping is a
// deceleration, which is why the previous frame's speed is remembered — a
// sudden stop is a state of its own, and the blend ramp under it is what an
// animation will one day cross-fade.
void WorldEditor::updateGait(f64 seconds) {
  const f64 run = world_.player.speed;
  for (const u32 id : physics_.characterIds()) {
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    // Achieved speed, not asked speed: the body's displacement this frame.
    // A player pinned against a wall at full input has a requested velocity
    // and goes nowhere, and "Run" for a statue would be a lie — the first
    // gait test is exactly that statue.
    f64 speed = 0.0;
    const auto pit = gaitPrevPos_.find(id);
    if (pit != gaitPrevPos_.end()) {
      const f64 mx = body->position.x - pit->second.x;
      const f64 mz = body->position.z - pit->second.z;
      speed = seconds > 0.0 ? std::sqrt(mx * mx + mz * mz) / seconds : 0.0;
    } else {
      speed = std::sqrt(body->velocity.x * body->velocity.x + body->velocity.z * body->velocity.z);
    }
    gaitPrevPos_[id] = body->position;
    const f64 prev = gaitPrevSpeed_.count(id) > 0U ? gaitPrevSpeed_[id] : speed;
    const f64 decel = seconds > 0.0 ? (prev - speed) / seconds : 0.0;
    // Phase 47: signed travel along facing (backward detection) and the
    // yaw rate (turn-in-place at low speed). Facing convention is the
    // engine's atan2(vx, vz) yaw.
    f64 forwardSpeed = speed;
    {
      const f64 yawNow = squadFacing(id);
      const f64 sy = std::sin(yawNow);
      const f64 cy = std::cos(yawNow);
      forwardSpeed = body->velocity.x * sy + body->velocity.z * cy;
    }
    f64 turnRate = 0.0;
    {
      const auto yit = gaitPrevYaw_.find(id);
      if (yit != gaitPrevYaw_.end() && seconds > 0.0) {
        f64 dy = squadFacing(id) - yit->second;
        while (dy > kPi) dy -= 2.0 * kPi;
        while (dy < -kPi) dy += 2.0 * kPi;
        turnRate = dy / seconds;
      }
      gaitPrevYaw_[id] = squadFacing(id);
    }
    Gait next = Gait::Idle;
    const f64 accel = seconds > 0.0 ? (speed - prev) / seconds : 0.0;
    const auto curIt = gait_.find(id);
    const Gait current = curIt != gait_.end() ? curIt->second : Gait::Idle;
    const f64 currentAge = gaitStateAge_.count(id) > 0U ? gaitStateAge_[id] : 0.0;
    if (decel > kGaitStopDecel && prev > run * kGaitWalkFraction) {
      next = Gait::Stopping;
    } else if (current == Gait::Backward && forwardSpeed < -run * 0.05 &&
               speed > run * 0.08) {
      next = Gait::Backward;  // hysteresis: no Walk<->Backward blend churn
    } else if (forwardSpeed < -run * 0.15 && speed > run * 0.10) {
      next = Gait::Backward;
    } else if (current == Gait::Turn && std::abs(turnRate) > 0.6 &&
               speed < run * 0.25) {
      next = Gait::Turn;
    } else if (std::abs(turnRate) > 1.1 && speed < run * 0.20 &&
               (current == Gait::Idle || current == Gait::Turn)) {
      next = Gait::Turn;
    } else if (current == Gait::Start && currentAge < 0.7 &&
               speed < run * kGaitRunFraction) {
      next = Gait::Start;  // sticky launch: accel noise must not flip it
    } else if (accel > 1.5 && prev < run * kGaitWalkFraction &&
               speed < run * kGaitRunFraction &&
               (current == Gait::Idle || current == Gait::Stopping)) {
      next = Gait::Start;  // launch is an exit from rest, not walk noise
    } else if (speed < run * 0.10) {
      next = Gait::Idle;
    } else if (speed < run * kGaitWalkFraction) {
      next = Gait::Walk;
    } else if (speed < run * kGaitRunFraction) {
      next = Gait::Run;
    } else {
      next = Gait::Sprint;
    }
    const auto at = gait_.find(id);
    if (at == gait_.end() || at->second != next) {
      gait_[id] = next;
      gaitBlend_[id] = 0.0;  // a change starts a fresh blend, never a cut
      gaitStateAge_[id] = 0.0;
    } else {
      gaitStateAge_[id] = (gaitStateAge_.count(id) > 0U ? gaitStateAge_[id] : 0.0) +
                          seconds;
      if (gaitBlend_[id] < 1.0) {
        gaitBlend_[id] = std::min(1.0, gaitBlend_[id] + seconds / kGaitBlendTime);
      }
    }
    gaitPrevSpeed_[id] = speed;
  }
}

// The entity a character's locomotion is authored on (see World.h): the human
// reads "Player", a keeper a world may name "Keeper", and everybody else
// "Squad" — the same rule the frame already uses for hand-drawn rigs, so a
// world that re-bones its players can re-skin them the same way.
const EntityData* WorldEditor::characterRoleEntity(u32 id) const {
  if (id == kPrimaryCharacter) return entity("Player");
  const std::string member = "Team" + std::to_string(squadTeam(id)) + "Slot" + std::to_string(squadIndexFor(id));
  if (const EntityData* authored = entity(member)) return authored;
  if (aiActive() && aiKeeper(squadTeam(id)) == id) {
    if (const EntityData* keeper = entity("Keeper")) return keeper;
  }
  return entity("Squad");
}

bool WorldEditor::characterAnimated(u32 id) const {
  const auto at = characterAnims_.find(id);
  return at != characterAnims_.end() && at->second.valid && at->second.animator.playing();
}

const std::string& WorldEditor::characterClip(u32 id) const {
  static const std::string none;
  const auto at = characterAnims_.find(id);
  return at == characterAnims_.end() ? none : at->second.clip;
}

f64 WorldEditor::characterClipSpeed(u32 id) const {
  const auto at = characterAnims_.find(id);
  return at == characterAnims_.end() ? 1.0 : at->second.speed;
}

// Which clip a gait state plays, walking down the chain when the state itself
// has no binding: a sprint with no sprint file runs, a run with no run file
// walks, a walk with no walk file idles, and a braking step borrows the walk
// it is leaving. Idle is the end of the chain — a character with no idle
// binding is simply not animated, which is the old behaviour.
const AnimationComponent* WorldEditor::gaitClipFor(const EntityData& role, Gait state) const {
  const auto bound = [&role](const char* trigger) -> const AnimationComponent* {
    for (const AnimationComponent& candidate : role.animations) {
      if (candidate.trigger == trigger && !candidate.clip.empty()) return &candidate;
    }
    return nullptr;
  };
  const auto chain = [&bound](const char* first, const char* second, const char* third,
                              const char* fourth) -> const AnimationComponent* {
    if (const AnimationComponent* found = bound(first)) return found;
    if (const AnimationComponent* found = bound(second)) return found;
    if (const AnimationComponent* found = bound(third)) return found;
    return bound(fourth);
  };
  switch (state) {
    case Gait::Idle: return bound("idle");
    case Gait::Walk: return chain("walk", "idle", "idle", "idle");
    case Gait::Run: return chain("run", "walk", "idle", "idle");
    case Gait::Sprint: return chain("sprint", "run", "walk", "idle");
    case Gait::Stopping: return chain("stopping", "walk", "idle", "idle");
    case Gait::Start: return chain("start", "walk", "idle", "idle");
    case Gait::Turn: return chain("turn", "turn_in_place", "idle", "idle");
    case Gait::Backward: return chain("backward", "walk", "run", "idle");
  }
  return bound("idle");
}

// The rate a locomotion clip plays at, from the speed the body actually
// reached. Idle and stopping keep the authored rate; the moving bands scale
// with real speed against the profile's run speed, clamped so a band change
// never makes the cycle crawl or race (see kGaitClipSpeedMin/Max).
f64 WorldEditor::gaitClipSpeed(Gait state, f64 achieved, f64 rootSpeed) const {
  if (state == Gait::Idle || state == Gait::Stopping) return 1.0;
  // Phase 45: a clip with extracted root travel rate-matches to the body's
  // actual speed (achieved / clip root speed), so stride length and ground
  // speed agree. In-place clips (rootSpeed ~ 0, incl. the FBX path) keep
  // the legacy run-fraction heuristic unchanged.
  if (rootSpeed > 0.05) {
    return std::clamp(achieved / rootSpeed, kGaitClipSpeedMin, kGaitClipSpeedMax);
  }
  const f64 run = world_.player.speed > 0.01 ? world_.player.speed : 1.0;
  return std::clamp(achieved / run, kGaitClipSpeedMin, kGaitClipSpeedMax);
}

// Locomotion animation (phase 5, second increment): the pose follows the gait
// the body is actually in and the playback rate follows the speed it actually
// reached. Everything heavy — the FBX parse, the retarget map, the cross-fade —
// is the Animator's, the same one triggered clips use; this only decides WHICH
// clip and HOW FAST, and only in play mode (updateGait is the caller's sibling).
void WorldEditor::queueCharacterAction(u32 id, const std::string& trigger) { pendingActions_[id] = trigger; }

const AnimationComponent* WorldEditor::actionClipFor(const EntityData& role,
                                                     const std::string& trigger) const {
  for (const AnimationComponent& clip : role.animations) {
    if (clip.trigger == trigger && !clip.clip.empty()) return &clip;
  }
  return nullptr;
}

bool WorldEditor::bindAnimComponent(CharacterAnimation& anim, const EntityData& role,
                                    const AnimationComponent& binding, bool loop, f64 blend,
                                    bool locomotion) {
  const std::string file = binding.clipFile.empty() ? role.meshFile : binding.clipFile;
  if (isKanimPath(file)) {
    // Native-format clip (stage 43): bound by bone name onto the character
    // animator's target skeleton — the same gait/action machinery, fed by a
    // .kanim instead of an FBX stack. The animator's target is set by
    // updateCharacterAnimation before gait and pending actions are handled;
    // the role entity's skeleton is the fallback when it has not run yet.
    const Skeleton* targetSkeleton = anim.animator.target();
    if (targetSkeleton == nullptr) {
      const assets::SkinnedAsset* roleAsset = skinnedForEntity(role);
      if (roleAsset != nullptr) targetSkeleton = &roleAsset->skinned.skeleton;
    }
    if (targetSkeleton == nullptr) return false;
    std::string error;
    const AnimationClip* bound = boundKanimFor(file, *targetSkeleton, role.name + '\x1f' + file, error);
    if (bound == nullptr) return false;
    const AnimatorClip reference{targetSkeleton, bound, file};
    // Phase 45: a locomotion (gait) binding strips the clip's authored
    // horizontal root travel — the physics body already provides that
    // displacement, and the extracted speed drives the playback rate
    // instead (no double-apply). Action bindings keep authored travel.
    const RootMotionMode rootMode = locomotion ? RootMotionMode::StripHorizontal : RootMotionMode::Apply;
    if (!anim.animator.bindAction(binding.clip, reference, loop, 1.0, blend, rootMode) ||
        !anim.animator.playAction(binding.clip)) {
      return false;
    }
    // Only the gait path owns rootSpeed: an action that ends without a
    // gait rebind must not leave its own (near-zero) speed behind.
    if (locomotion) {
      anim.rootSpeed = assets::measureRootMotion(*bound, *targetSkeleton).averageSpeedXZ;
      setupFootLock(anim, role, *bound);
    }
    anim.clip = binding.clip;
    anim.file = file;
    anim.valid = true;
    return true;
  }
  const assets::SkinnedAsset* source = skinnedFor(file);
  const AnimationClip* clip = nullptr;
  if (source != nullptr) {
    for (const AnimationClip& candidate : source->clips) {
      if (candidate.name == binding.clip) {
        clip = &candidate;
        break;
      }
    }
  }
  if (clip == nullptr || !Animator::retargetable(source->skinned.skeleton, anim.animator.target() == nullptr
                                                                               ? source->skinned.skeleton
                                                                               : *anim.animator.target())) {
    return false;
  }
  const AnimatorClip reference{&source->skinned.skeleton, clip, file};
  if (!anim.animator.bindAction(binding.clip, reference, loop, 1.0, blend) ||
      !anim.animator.playAction(binding.clip)) {
    return false;
  }
  if (locomotion) {
    anim.rootSpeed = 0.0;  // FBX path: legacy rate heuristic (unchanged)
    anim.lockEnabled = false;  // foot lock is kanim-locomotion only (phase 45)
    anim.ikValid[0] = anim.ikValid[1] = false;
    anim.ikWeight[0] = anim.ikWeight[1] = 0.0;
    anim.lockOffsetModel = Vec3{};
    anim.lockRelease = Vec3{};
    anim.lockReleaseAge = 1.0;
  }
  anim.clip = binding.clip;
  anim.file = file;
  anim.valid = true;
  return true;
}

void WorldEditor::setupFootLock(CharacterAnimation& anim, const EntityData& role,
                                const AnimationClip& boundClip) {
  // Any live offset from the previous clip becomes a short release fade so a
  // gait rebind never snaps the root; planted anchors belonged to the old
  // clip and are dropped.
  anim.lockRelease = anim.lockOffsetModel;
  anim.lockReleaseAge = 0.0;
  anim.lockEnabled = false;
  anim.lockOffsetModel = Vec3{};
  anim.lockPlantedValid[0] = anim.lockPlantedValid[1] = false;
  anim.lockGain[0] = anim.lockGain[1] = 0.0;
  anim.lockPrevAnchorValid[0] = anim.lockPrevAnchorValid[1] = false;
  anim.lockCandValid[0] = anim.lockCandValid[1] = false;
  anim.lockCandBestY[0] = anim.lockCandBestY[1] = 1e300;
  anim.lockPrevContact[0] = anim.lockPrevContact[1] = false;
  anim.lockLastValid = false;
  anim.ikWeight[0] = anim.ikWeight[1] = 0.0;
  anim.ikValid[0] = anim.ikValid[1] = false;
  // Phase 48: arm chains are re-discovered below; targets/weights are
  // caller-owned and deliberately survive the rebind.
  anim.armChainRoot[0] = anim.armChainRoot[1] = -1;
  anim.armMidBone[0] = anim.armMidBone[1] = -1;
  anim.armAnchorVert[0] = anim.armAnchorVert[1] = -1;
  anim.armValid[0] = anim.armValid[1] = false;
  anim.rootDropY = 0.0;
  anim.rootDropTarget = 0.0;
  anim.pelvisTiltRoll = anim.pelvisTiltPitch = 0.0;
  anim.stepHeight = 0.0;
  anim.stepAge = 1e9;
  anim.prevSupportValid[0] = anim.prevSupportValid[1] = false;
  // NOTE: stride plant history deliberately survives rebinds — it is a
  // world-space measurement, and same-foot plants are farther apart in
  // time than gait rebinds on this content (resetting here would erase
  // every measurement before the second plant).
  anim.lockWindows[0].clear();
  anim.lockWindows[1].clear();
  anim.lockFootBone[0] = anim.lockFootBone[1] = -1;
  anim.lockAnchorVert[0] = anim.lockAnchorVert[1] = -1;
  anim.lockClipDuration = boundClip.duration;

  const assets::SkinnedAsset* target = skinnedForEntity(role);
  if (target == nullptr || boundClip.duration <= 0.0) return;
  const Skeleton& skeleton = target->skinned.skeleton;
  const SkinnedMesh& mesh = target->skinned;
  if (!skeleton.isValid() || mesh.skins.size() != mesh.bindMesh.positions.size()) return;

  anim.lockRootBone = -1;
  for (usize i = 0; i < skeleton.bones.size(); ++i) {
    if (skeleton.bones[i].parent == kNoParentBone) {
      anim.lockRootBone = static_cast<i32>(i);
      break;
    }
  }
  if (anim.lockRootBone < 0) return;

  // Foot bones by name (case-insensitive "foot"); at most the first two.
  const auto hasFootToken = [](const std::string& name) {
    const auto low = [](char ch) {
      return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
    };
    for (usize i = 0; i + 3 < name.size(); ++i) {
      if (low(name[i]) == 'f' && low(name[i + 1U]) == 'o' && low(name[i + 2U]) == 'o' &&
          low(name[i + 3U]) == 't')
        return true;
    }
    return false;
  };
  usize footCount = 0;
  for (usize i = 0; i < skeleton.bones.size() && footCount < 2U; ++i) {
    if (!hasFootToken(skeleton.bones[i].name)) continue;
    const i32 bone = static_cast<i32>(i);
    // Sole anchor: the dominant-weight vertex of this bone with the lowest
    // bind height (ties toward the mid-sole) — the same fixed material point
    // the foot-slide bench measurement tracks.
    i32 anchor = -1;
    f64 bestY = 1e300, bestZ = 0.0;
    for (usize v = 0; v < mesh.skins.size(); ++v) {
      const VertexSkin& skin = mesh.skins[v];
      f64 best = 0.0;
      i32 dominant = -1;
      for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
        if (skin.weights[k] > best) {
          best = skin.weights[k];
          dominant = static_cast<i32>(skin.bones[k]);
        }
      }
      if (dominant != bone) continue;
      const Vec3& p = mesh.bindMesh.positions[v];
      if (p.y < bestY - 1e-9 || (std::abs(p.y - bestY) <= 1e-9 && std::abs(p.z) < std::abs(bestZ))) {
        bestY = p.y;
        bestZ = p.z;
        anchor = static_cast<i32>(v);
      }
    }
    if (anchor < 0) continue;
    anim.lockFootBone[footCount] = bone;
    anim.lockAnchorVert[footCount] = anchor;
    // Phase 46 foot IK chain: root = the foot bone's parent (hip/shoulder
    // joint), end = the anchor's bind position. No parent -> no IK.
    anim.ikChainRoot[footCount] = skeleton.bones[static_cast<usize>(bone)].parent;
    anim.ikEndRest[footCount] = mesh.bindMesh.positions[static_cast<usize>(anchor)];
    // Phase 47 sole normal in bind-world space: bind world rotation of the
    // foot bone applied to the flat-bind sole normal (0,-1,0).
    {
      std::vector<Transform3D> restLocals;
      restLocals.reserve(skeleton.bones.size());
      for (const Bone& b : skeleton.bones) restLocals.push_back(b.restPose);
      std::vector<Mat4> bindWorld;
      computeWorldMatrices(skeleton, restLocals, bindWorld);
      anim.soleNormalBind[footCount] =
          Quat::fromMat4(bindWorld[static_cast<usize>(bone)]).rotate(Vec3{0.0, -1.0, 0.0});
    }
    anim.poleDirWorld[footCount] = Vec3{};
    ++footCount;
  }
  {
    // Phase 48 arm chains: hand bones by name token ("hand"), mirroring the
    // foot discovery above. Root = the hand bone's parent (upper-arm joint),
    // mid = the hand bone (elbow at its origin), end = the dominant-weight
    // vertex farthest from the elbow joint in bind (the hand tip). Side
    // comes from a left/right name token when present, else order.
    const auto hasToken = [](const std::string& name, const char* token) {
      const std::string tok(token);
      if (tok.empty() || tok.size() > name.size()) return false;
      const auto low = [](char ch) {
        return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
      };
      for (usize i = 0; i + tok.size() <= name.size(); ++i) {
        bool match = true;
        for (usize k = 0; k < tok.size(); ++k) {
          if (low(name[i + k]) != low(tok[k])) { match = false; break; }
        }
        if (match) return true;
      }
      return false;
    };
    std::vector<Transform3D> restLocals;
    restLocals.reserve(skeleton.bones.size());
    for (const Bone& b : skeleton.bones) restLocals.push_back(b.restPose);
    std::vector<Mat4> bindWorld;
    computeWorldMatrices(skeleton, restLocals, bindWorld);
    const auto bindOrigin = [&](i32 bone) {
      const Mat4& m = bindWorld[static_cast<usize>(bone)];
      return Vec3{m.at(3, 0), m.at(3, 1), m.at(3, 2)};
    };
    usize unnamedArm = 0;
    for (usize i = 0; i < skeleton.bones.size(); ++i) {
      const Bone& boneDef = skeleton.bones[i];
      if (!hasToken(boneDef.name, "hand")) continue;
      const i32 mid = static_cast<i32>(i);
      const i32 root = boneDef.parent;
      if (root < 0) continue;
      usize side = 0;
      if (hasToken(boneDef.name, "right")) side = 1;
      else if (hasToken(boneDef.name, "left")) side = 0;
      else side = unnamedArm++;
      if (side > 1U || anim.armMidBone[side] >= 0) continue;
      const Vec3 elbowBind = bindOrigin(mid);
      i32 tip = -1;
      f64 bestD = -1.0;
      for (usize v = 0; v < mesh.skins.size(); ++v) {
        const VertexSkin& skin = mesh.skins[v];
        f64 best = 0.0;
        i32 dominant = -1;
        for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
          if (skin.weights[k] > best) { best = skin.weights[k]; dominant = static_cast<i32>(skin.bones[k]); }
        }
        if (dominant != mid) continue;
        const f64 d = (mesh.bindMesh.positions[v] - elbowBind).length();
        if (d > bestD) { bestD = d; tip = static_cast<i32>(v); }
      }
      if (tip < 0) continue;
      const Vec3 tipBind = mesh.bindMesh.positions[static_cast<usize>(tip)];
      const f64 seg1 = (elbowBind - bindOrigin(root)).length();
      const f64 seg2 = (tipBind - elbowBind).length();
      if (!(seg1 > 1e-9) || !(seg2 > 1e-9)) continue;
      anim.armChainRoot[side] = root;
      anim.armMidBone[side] = mid;
      anim.armAnchorVert[side] = tip;
      anim.armEndRest[side] = tipBind;
      anim.armReach[side] = seg1 + seg2;
      anim.armPoleWorld[side] = Vec3{};
      anim.dbgArmAnchorValid[side] = false;
    }
  }
  if (footCount == 0U) return;

  // Contact windows: sample the bound clip on the target skeleton and track
  // each sole anchor's skinned height; a foot is in contact while its anchor
  // sits within 40 mm of its lowest sampled height over the cycle (the same
  // band rule the validator and the bench use, on the same material point).
  // The foot BONE origin cannot be used for this: on this rig it sits
  // mid-shin and its height barely changes over a stride (measured: the
  // whole cycle fell inside a 45 mm band, which would "plant" the swinging
  // foot too and drag the root metres behind the body).
  constexpr i32 kSamples = 96;
  std::vector<f64> footY[2];
  for (usize f = 0; f < footCount; ++f) footY[f].assign(static_cast<usize>(kSamples), 0.0);
  {
    std::vector<Transform3D> pose;
    std::vector<Mat4> skinMats;
    for (i32 s = 0; s < kSamples; ++s) {
      const f64 t = boundClip.duration * static_cast<f64>(s) / static_cast<f64>(kSamples);
      samplePose(skeleton, boundClip, t, pose);
      computeSkinMatrices(skeleton, pose, skinMats);
      for (usize f = 0; f < footCount; ++f) {
        const usize av = static_cast<usize>(anim.lockAnchorVert[f]);
        const Vec3& bindPos = mesh.bindMesh.positions[av];
        const VertexSkin& skin = mesh.skins[av];
        Vec3 anchorModel{};
        f64 wSum = 0.0;
        for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
          const f64 w = skin.weights[k];
          if (w <= 0.0) continue;
          const i32 b = static_cast<i32>(skin.bones[k]);
          if (b < 0 || static_cast<usize>(b) >= skinMats.size()) continue;
          anchorModel = anchorModel + skinMats[static_cast<usize>(b)] * bindPos * w;
          wSum += w;
        }
        footY[f][static_cast<usize>(s)] = wSum > 1e-12 ? (anchorModel * (1.0 / wSum)).y : 1e300;
      }
    }
  }
  const f64 dt = boundClip.duration / static_cast<f64>(kSamples);
  for (usize f = 0; f < footCount; ++f) {
    f64 minY = 1e300;
    for (const f64 y : footY[f]) minY = std::min(minY, y);
    // Stage 48: true-touchdown height for the plant gate (see World.h).
    anim.lockTouchY[f] = minY + 0.012;
    bool inRun = false;
    f64 runStart = 0.0;
    for (i32 s = 0; s < kSamples; ++s) {
      const bool contact = footY[f][static_cast<usize>(s)] <= minY + 0.04;
      const f64 t = static_cast<f64>(s) * dt;
      if (contact && !inRun) {
        inRun = true;
        runStart = t;
      }
      if (!contact && inRun) {
        inRun = false;
        anim.lockWindows[f].push_back({runStart, t});
      }
    }
    if (inRun) anim.lockWindows[f].push_back({runStart, boundClip.duration});
    if (boundClip.loop && anim.lockWindows[f].size() >= 2U) {
      auto& w = anim.lockWindows[f];
      if (w.front().first <= 0.0 && w.back().second >= boundClip.duration) {
        // One stance straddling the loop seam: store it wrapped (end > dur).
        const std::pair<f64, f64> merged{w.back().first, w.front().second + boundClip.duration};
        w.erase(w.begin());
        w.back() = merged;
      }
    }
  }
  anim.lockEnabled = !anim.lockWindows[0].empty() || !anim.lockWindows[1].empty();
}

bool WorldEditor::warpCharacter(u32 id, const Vec3& worldTarget, f64 windowSeconds,
                                f64 holdFadeSeconds) {
  return warpCharacterEx(id, worldTarget, Vec3{}, 0.0, false, windowSeconds, holdFadeSeconds);
}

bool WorldEditor::warpCharacterEx(u32 id, const Vec3& worldTarget, const Vec3& targetVelocity,
                                  f64 desiredYaw, bool hasYaw, f64 windowSeconds,
                                  f64 holdFadeSeconds) {
  if (!motionWarpEnabled_ || !(windowSeconds > 0.0) ||
      !std::isfinite(worldTarget.x + worldTarget.z))
    return false;
  const auto at = characterAnims_.find(id);
  if (at == characterAnims_.end()) return false;
  CharacterAnimation& anim = at->second;
  anim.warpTargetWorld = Vec3{worldTarget.x, 0.0, worldTarget.z};
  anim.warpAge = 0.0;
  anim.warpWindow = windowSeconds;
  anim.warpHoldFade = holdFadeSeconds > 0.0 ? holdFadeSeconds : 0.0;
  anim.warpOffsetModel = Vec3{};
  // Phase 47 moving target: remember the query-time position + velocity;
  // the per-frame update re-predicts the target instead of chasing the
  // stale snapshot (ball-carrier chases, thrown objects, moving pads).
  anim.warpTargetVelWorld = Vec3{targetVelocity.x, 0.0, targetVelocity.z};
  anim.warpMoving = std::abs(targetVelocity.x) + std::abs(targetVelocity.z) > 1e-9;
  if (hasYaw) {
    f64 dy = desiredYaw - squadFacing(id);
    while (dy > kPi) dy -= 2.0 * kPi;
    while (dy < -kPi) dy += 2.0 * kPi;
    anim.warpYawDelta = std::clamp(dy, -0.6, 0.6);  // clamp: warp steers, never spins
    anim.warpYawApplied = 0.0;
  } else {
    anim.warpYawDelta = 0.0;
    anim.warpYawApplied = 0.0;
  }
  return true;
}

WorldEditor::MotionMatchSuggestion WorldEditor::motionMatchSuggest(u32 id,
                                                                      const Vec3& desiredVelocityLocal,
                                                                      f64 poseDeltaSeconds,
                                                                      usize maxEvaluations,
                                                                      f64 budgetMs) {
  MotionMatchSuggestion suggestion;
  const auto at = characterAnims_.find(id);
  if (at == characterAnims_.end() || !at->second.valid) return suggestion;
  CharacterAnimation& anim = at->second;
  if (anim.motionCurrPose.empty() || anim.motionPrevPose.empty()) return suggestion;
  const EntityData* role = characterRoleEntity(id);
  if (role == nullptr) return suggestion;
  const assets::SkinnedAsset* asset = skinnedForEntity(*role);
  const Skeleton* skeleton = anim.animator.target();
  if (skeleton == nullptr && asset != nullptr) skeleton = &asset->skinned.skeleton;
  if (skeleton == nullptr) return suggestion;

  auto cached = motionDbCache_.find(role->name);
  if (cached == motionDbCache_.end()) {
    MotionDatabase db;
    std::vector<const AnimationClip*> clips;
    for (const AnimationComponent& binding : role->animations) {
      if (!binding.loop) continue;  // locomotion database only (phase 46 scope)
      if (isKanimPath(binding.clipFile)) {
        std::string error;
        if (const AnimationClip* clip = boundKanimFor(
                binding.clipFile, *skeleton, role->name + '\x1f' + binding.clipFile, error)) {
          clips.push_back(clip);
        }
      } else if (asset != nullptr) {
        for (const AnimationClip& clip : asset->clips) {
          if (clip.name == binding.clip) {
            clips.push_back(&clip);
            break;
          }
        }
      }
    }
    if (!clips.empty()) db.build(*skeleton, clips);
    cached = motionDbCache_.emplace(role->name, std::move(db)).first;
  }
  if (cached->second.empty()) return suggestion;

  MotionMatchQuery query;
  query.current = MotionDatabase::extractFeatures(*skeleton, anim.motionCurrPose,
                                                  anim.motionPrevPose, poseDeltaSeconds);
  query.desiredVelocity = desiredVelocityLocal;
  query.maxEvaluations = maxEvaluations;
  query.budgetMs = budgetMs;
  const MotionMatchResult result = cached->second.search(query);
  suggestion.found = result.found;
  suggestion.clip = result.clip;
  suggestion.time = result.time;
  suggestion.cost = result.cost;
  suggestion.evaluated = result.evaluated;
  return suggestion;
}

bool WorldEditor::applyMotionMatch(u32 id, const MotionMatchSuggestion& suggestion,
                                   f64 blendSeconds) {
  if (!suggestion.found || suggestion.clip.empty()) return false;
  const auto at = characterAnims_.find(id);
  if (at == characterAnims_.end() || !at->second.valid || !at->second.action.empty())
    return false;
  CharacterAnimation& anim = at->second;
  if (anim.animator.currentClip() == suggestion.clip) {
    anim.animator.seekBlend(suggestion.time, blendSeconds);
    return true;
  }
  const EntityData* role = characterRoleEntity(id);
  if (role == nullptr) return false;
  for (const AnimationComponent& binding : role->animations) {
    if (binding.clip != suggestion.clip) continue;
    if (!bindAnimComponent(anim, *role, binding, binding.loop, blendSeconds, true)) return false;
    anim.animator.seek(suggestion.time);
    anim.state = gaitState(id);  // keep the gait loop from rebinding (restart)
    return true;
  }
  return false;
}

void WorldEditor::updateFootLock(CharacterAnimation& anim, u32 id, const assets::SkinnedAsset& target,
                                 f64 seconds, bool allowContact) {
  // Phase 46 motion warp, updated first so it runs for actions too (this
  // function is their decay path). The offset is the remaining XZ delta to
  // the target, scaled by a smoothstep ramp over the window, then faded
  // out; re-evaluating the delta per frame absorbs body motion inside the
  // window (classic root motion warping) instead of chasing a stale vector.
  if (anim.warpWindow <= 0.0) {
    anim.warpOffsetModel = Vec3{};
    anim.warpYawApplied = 0.0;
  }
  if (anim.warpWindow > 0.0) {
    anim.warpAge += seconds;
    const f64 t = anim.warpAge;
    const auto smooth01 = [](f64 x) {
      x = std::clamp(x, 0.0, 1.0);
      return x * x * (3.0 - 2.0 * x);
    };
    f64 factor = 0.0;
    if (t < anim.warpWindow) {
      factor = smooth01(t / anim.warpWindow);
    } else if (anim.warpHoldFade > 0.0 && t < anim.warpWindow + anim.warpHoldFade) {
      factor = 1.0 - smooth01((t - anim.warpWindow) / anim.warpHoldFade);
    } else {
      anim.warpWindow = 0.0;
      anim.warpOffsetModel = Vec3{};
    }
    if (anim.warpWindow > 0.0) anim.warpYawApplied = anim.warpYawDelta * factor;
    if (anim.warpWindow > 0.0 && factor > 0.0) {
      const Vec3 bodyPos = squadPosition(id);
      // Phase 47 moving target: constant-velocity prediction from the
      // query-time snapshot, age clamped to the active span so the offset
      // cannot run away past the fade.
      Vec3 targetNow = anim.warpTargetWorld;
      if (anim.warpMoving) {
        const f64 span = anim.warpWindow + anim.warpHoldFade;
        const f64 ageC = std::min(t, span);
        targetNow = anim.warpTargetWorld + anim.warpTargetVelWorld * ageC;
      }
      Vec3 deltaW{targetNow.x - bodyPos.x, 0.0, targetNow.z - bodyPos.z};
      const f64 len = deltaW.length();
      constexpr f64 kWarpMaxOffset = 1.5;  // safety bound, metres
      if (len > kWarpMaxOffset) deltaW = deltaW * (kWarpMaxOffset / len);
      const Vec3 offsetW = deltaW * factor;
      const f64 yaw = squadFacing(id);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      Vec3 scale{1.0, 1.0, 1.0};
      if (const EntityData* role = characterRoleEntity(id)) scale = role->transform.scale;
      if (std::abs(scale.x) < 1e-6) scale.x = 1.0;
      if (std::abs(scale.z) < 1e-6) scale.z = 1.0;
      // World -> model with the same RotY/scale the lock path uses.
      anim.warpOffsetModel = Vec3{(offsetW.x * c - offsetW.z * s) / scale.x, 0.0,
                                  (offsetW.x * s + offsetW.z * c) / scale.z};
    }
  }
  anim.lockReleaseAge += seconds;
  const f64 releaseFade = anim.lockReleaseAge < 0.09 ? 1.0 - anim.lockReleaseAge / 0.09 : 0.0;
  if (!anim.lockEnabled) {
    // A stale offset from the previous clip fades over ~90 ms, never snaps.
    anim.lockOffsetModel = anim.lockRelease * releaseFade;
    anim.rootDropY = seconds > 0.0 ? std::max(0.0, anim.rootDropY - seconds / 0.25) : 0.0;
    {  // phase 47: tilt decays with the lock release, never snaps
      const f64 k = seconds > 0.0 ? std::clamp(seconds / 0.25, 0.0, 1.0) : 1.0;
      anim.pelvisTiltRoll *= (1.0 - k);
      anim.pelvisTiltPitch *= (1.0 - k);
      if (anim.stepAge < 1e8) anim.stepAge += seconds;
      anim.prevSupportValid[0] = anim.prevSupportValid[1] = false;
    }
    return;
  }
  const Skeleton& skeleton = target.skinned.skeleton;
  const SkinnedMesh& mesh = target.skinned;
  const Vec3 bodyPos = squadPosition(id);
  const f64 yaw = squadFacing(id);
  const f64 c = std::cos(yaw), s = std::sin(yaw);
  Vec3 scale{1.0, 1.0, 1.0};
  if (const EntityData* role = characterRoleEntity(id)) scale = role->transform.scale;
  if (std::abs(scale.x) < 1e-6) scale.x = 1.0;
  if (std::abs(scale.z) < 1e-6) scale.z = 1.0;

  // Teleports (formation resets, knockdowns) invalidate planted anchors: the
  // foot is somewhere else now and locking to the old spot would drag.
  if (anim.lockLastValid) {
    const f64 dx = bodyPos.x - anim.lockLastBodyPos.x;
    const f64 dz = bodyPos.z - anim.lockLastBodyPos.z;
    f64 dyaw = std::fmod(yaw - anim.lockLastYaw + 3.141592653589793, 6.283185307179586);
    if (dyaw < 0.0) dyaw += 6.283185307179586;
    dyaw -= 3.141592653589793;
    if (dx * dx + dz * dz > 0.25 || std::abs(dyaw) > 0.6) {
      anim.lockPlantedValid[0] = anim.lockPlantedValid[1] = false;
      anim.lockGain[0] = anim.lockGain[1] = 0.0;
      anim.lockPrevAnchorValid[0] = anim.lockPrevAnchorValid[1] = false;
    }
  }
  const Vec3 prevBodyPos = anim.lockLastBodyPos;  // stage 48: for the touchdown velocity gate
  anim.lockLastBodyPos = bodyPos;
  {  // Phase 47 root-motion trail (debug): fixed ring, no allocation.
    anim.rootTrailBuf[anim.rootTrailHead] = bodyPos;
    anim.rootTrailHead = (anim.rootTrailHead + 1U) % 48U;
    if (anim.rootTrailCount < 48U) ++anim.rootTrailCount;
  }
  anim.lockLastYaw = yaw;
  anim.lockLastValid = true;

  std::vector<Transform3D> pose;
  std::vector<Mat4> matrices;
  const bool havePose = anim.animator.samplePose(pose);
  if (havePose) computeSkinMatrices(skeleton, pose, matrices);

  // Clip-phase contact test against the windows captured at bind time. The
  // animator's own clock is the phase source, so rate changes apply at once.
  f64 phase = 0.0;
  if (anim.lockClipDuration > 0.0) {
    phase = std::fmod(anim.animator.currentTime(), anim.lockClipDuration);
    if (phase < 0.0) phase += anim.lockClipDuration;
  }
  // During a cross-fade the sampled pose is a blend of two clips: win-
  // dow timing belongs to the incoming clip alone, so a plant captured
  // mid-blend would anchor to a foot still travelling between poses.
  // The lock releases (gains decay) while blending and re-engages once
  // the incoming clip owns the pose outright.
  const bool settled = anim.animator.blendAmount() >= 0.999;
  const bool lockOn = animQuality_ != AnimQuality::Low;  // phase 46 quality profile
  const auto inContact = [&](usize f) {
    if (!allowContact || !lockOn || !settled) return false;
    for (const auto& w : anim.lockWindows[f]) {
      if (w.second <= anim.lockClipDuration + 1e-9) {
        if (phase >= w.first && phase < w.second) return true;
      } else if (phase >= w.first || phase < w.second - anim.lockClipDuration) {
        return true;  // wrapped interval across the loop seam
      }
    }
    return false;
  };

  Vec3 deltaSum{};
  f64 gainSum = 0.0;
  anim.rootDropTarget = 0.0;  // rebuilt per foot below
  for (usize f = 0; f < 2U; ++f) {
    const i32 bone = anim.lockFootBone[f];
    const i32 anchor = anim.lockAnchorVert[f];
    if (bone < 0 || anchor < 0 || !havePose || mesh.skins.size() != mesh.bindMesh.positions.size() ||
        static_cast<usize>(anchor) >= mesh.bindMesh.positions.size()) {
      anim.lockGain[f] = 0.0;
      anim.lockPlantedValid[f] = false;
      anim.dbgAnchorValid[f] = false;
      continue;
    }
    const Vec3& bindPos = mesh.bindMesh.positions[static_cast<usize>(anchor)];
    const VertexSkin& skin = mesh.skins[static_cast<usize>(anchor)];
    Vec3 anchorModel{};
    f64 wSum = 0.0;
    for (u32 k = 0; k < kMaxBoneInfluences; ++k) {
      const f64 w = skin.weights[k];
      if (w <= 0.0) continue;
      const i32 b = static_cast<i32>(skin.bones[k]);
      if (b < 0 || static_cast<usize>(b) >= matrices.size()) continue;
      anchorModel = anchorModel + matrices[static_cast<usize>(b)] * bindPos * w;
      wSum += w;
    }
    if (wSum <= 1e-12) {
      anim.lockGain[f] = 0.0;
      anim.lockPlantedValid[f] = false;
      continue;
    }
    anchorModel = anchorModel * (1.0 / wSum);
    // Model -> world with the renderer's own transform (T(root)*RotY*S);
    // the render root sits at bodyPos.y - 0.5 (see RenderSceneBuilder).
    const Vec3 anchorWorld{bodyPos.x + (anchorModel.x * scale.x) * c + (anchorModel.z * scale.z) * s,
                           bodyPos.y - 0.5 + anchorModel.y * scale.y,
                           bodyPos.z - (anchorModel.x * scale.x) * s + (anchorModel.z * scale.z) * c};
    anim.dbgAnchorWorld[f] = anchorWorld;
    anim.dbgAnchorValid[f] = true;
    const bool contact = inContact(f);
    // Stage 48 true-touchdown gate: the 40 mm contact band opens well
    // before the foot plants on run/sprint clips (probe-measured clip
    // space: the anchor is still rolling in forward at ~5-6 m/s relative
    // speed when the band opens, up to ~0.6 m short of its planted spot).
    // Capturing the plant at window entry anchored the foot mid-flight;
    // the approach drift then saturated the lock offset clamp and the
    // residual read as ~1 m/s of slide at run/sprint speeds. Capture only
    // once the anchor is at its floor height AND its root-relative forward
    // speed has died (roll-in complete).
    bool touchdown = false;
    if (anim.lockPrevAnchorValid[f] && seconds > 0.0) {
      const Vec3 bodyVel{(bodyPos.x - prevBodyPos.x) / seconds, 0.0,
                         (bodyPos.z - prevBodyPos.z) / seconds};
      const Vec3 relVel{(anchorWorld.x - anim.lockPrevAnchorWorld[f].x) / seconds - bodyVel.x, 0.0,
                        (anchorWorld.z - anim.lockPrevAnchorWorld[f].z) / seconds - bodyVel.z};
      const f64 fwdRel = relVel.x * s + relVel.z * c;
      const bool atFloor = anchorModel.y <= anim.lockTouchY[f] && fwdRel < 0.30;
      touchdown = contact && atFloor;
      // Deferred candidate (stride bookkeeping under gait flicker): the
      // deepest anchor sample since the foot left swing. The velocity
      // gate above starves during unsettled blends on the steps descent
      // (blended poses rarely satisfy it), but the deepest point of each
      // stance is stable — successive deepest points differ by the true
      // stride length even when each sits short of the exact plant.
      if (anchorModel.y <= anim.lockTouchY[f] + 0.04 && anchorModel.y < anim.lockCandBestY[f]) {
        anim.lockCandWorld[f] = anchorWorld;
        anim.lockCandValid[f] = true;
        anim.lockCandBestY[f] = anchorModel.y;
      }
    }
    // Candidate expires once the foot is clearly swinging (well above its
    // floor height) — NOT on window rising edges: settled flicker during
    // gait changes toggles contact mid-stance and would wipe the candidate
    // before the window-end deferred record ever sees it (probe-measured).
    if (anchorModel.y > anim.lockTouchY[f] + 0.15) {
      anim.lockCandValid[f] = false;
      anim.lockCandBestY[f] = 1e300;
    }
    anim.lockPrevAnchorWorld[f] = anchorWorld;
    anim.lockPrevAnchorValid[f] = true;
    if (touchdown && !anim.lockPlantedValid[f]) {
      // Phase 47 stride length: distance from this foot's previous plant
      // (same foot, previous stance) — a measured quantity, not a model.
      if (anim.dbgStridePrevValid[f]) {
        const Vec3 between{anchorWorld.x - anim.dbgStridePrevPlant[f].x, 0.0,
                           anchorWorld.z - anim.dbgStridePrevPlant[f].z};
        const f64 d = between.length();
        if (d > 0.01 && d < 5.0) anim.strideLength[f] = d;
      }
      anim.dbgStridePrevPlant[f] = anchorWorld;
      anim.dbgStridePrevValid[f] = true;
      anim.lockPlanted[f] = anchorWorld;
      anim.lockPlantedValid[f] = true;
    }
    if (contact) {
      // Attack ~35 ms: fast enough for a sprint stance (~250 ms), slow
      // enough that the strike never snaps (the error at capture is ~0 by
      // construction, so the ramp mostly eats the first mismatch).
      anim.lockGain[f] = std::min(1.0, anim.lockGain[f] + (seconds > 0.0 ? seconds / 0.035 : 1.0));
    } else {
      anim.lockGain[f] = std::max(0.0, anim.lockGain[f] - (seconds > 0.0 ? seconds / 0.06 : 1.0));
      if (anim.lockGain[f] <= 0.0) anim.lockPlantedValid[f] = false;
    }
    // Stage 48 deferred stride bookkeeping: the window just ended without
    // a live plant (blend unsettled through touchdown) — record the
    // candidate as the previous plant for stride measurement. No lock
    // force: gain is already decaying and the foot has left the ground.
    if (!contact && anim.lockPrevContact[f] && !anim.lockPlantedValid[f] && anim.lockCandValid[f]) {
      if (anim.dbgStridePrevValid[f]) {
        const Vec3 between{anim.lockCandWorld[f].x - anim.dbgStridePrevPlant[f].x, 0.0,
                           anim.lockCandWorld[f].z - anim.dbgStridePrevPlant[f].z};
        const f64 d = between.length();
        if (d > 0.01 && d < 5.0) anim.strideLength[f] = d;
      }
      anim.dbgStridePrevPlant[f] = anim.lockCandWorld[f];
      anim.dbgStridePrevValid[f] = true;
    }
    anim.lockPrevContact[f] = contact;
    if (anim.lockPlantedValid[f] && anim.lockGain[f] > 0.0) {
      Vec3 delta{anim.lockPlanted[f].x - anchorWorld.x, 0.0, anim.lockPlanted[f].z - anchorWorld.z};
      // Clamp (never reject: rejecting would snap the offset to zero in one
      // frame). Beyond the cap the error is a direction/transition mismatch,
      // not a plant error — partial correction there, full lock below it.
      const f64 dLen = std::sqrt(delta.x * delta.x + delta.z * delta.z);
      if (dLen > kFootLockMaxError) delta = delta * (kFootLockMaxError / dLen);
      deltaSum = deltaSum + delta * anim.lockGain[f];
      gainSum += anim.lockGain[f];
    }

    // Phase 46 foot IK target: ground under the anchor. XZ stays with the
    // lock plant when one is live (the lock owns horizontal placement; IK
    // owns height/alignment), else with the anchor itself. Engaged during
    // authored contact, and during swing only as clearance lift when the
    // anchor would dip under the surface (stair risers). The weight ramps
    // in/out here; the solve itself happens in posedCharacterMesh.
    anim.ikValid[f] = false;
    anim.supportValid[f] = false;
    if (animQuality_ != AnimQuality::Low && anim.ikChainRoot[f] >= 0) {
      const Vec3 probeFrom{anchorWorld.x, anchorWorld.y + 0.6, anchorWorld.z};
      const GroundHit ground = groundBelow(probeFrom, 1.6);
      f64 want = 0.0;
      // Phase 47: support record for this foot (pelvis tilt, step
      // detection, debug viz) from the same single probe — no extra casts.
      if (ground.hit) {
        anim.supportValid[f] = true;
        anim.supportGroundY[f] = ground.point.y;
        anim.groundNormalWorld[f] = ground.normal;
        anim.dbgPenetration[f] = ground.point.y - (anchorWorld.y - anim.rootDropY);
      }
      // Phase 47 pole direction: mostly the travel direction blended with
      // facing (knees track movement through strafes/turns instead of
      // always snapping to body forward), smoothed so the knee plane
      // cannot flip frame-to-frame (joint stability).
      {
        const Vec3 facingDir{s, 0.0, c};
        Vec3 poleWant = facingDir;
        if (const CharacterBody* cbody = physics_.characterById(id)) {
          const Vec3 vel{cbody->velocity.x, 0.0, cbody->velocity.z};
          const f64 speed = vel.length();
          if (speed > 0.3) {
            poleWant = vel * (0.7 / speed) + facingDir * 0.3;
            if (poleWant.length() > 1e-9) poleWant = poleWant.normalized();
            else poleWant = facingDir;
          }
        }
        Vec3& pole = anim.poleDirWorld[f];
        if (pole.length() < 0.5) {
          pole = poleWant;
        } else {
          const f64 rate = seconds > 0.0 ? std::clamp(seconds / 0.10, 0.0, 1.0) : 1.0;
          pole = pole + (poleWant - pole) * rate;
          pole = pole.length() > 1e-9 ? pole.normalized() : facingDir;
        }
      }
      if (ground.hit) {
        // Swing clearance only when the sole would actually penetrate
        // (step risers): engaging on a low swing near touchdown drags the
        // moving foot along the ground and reads as slide.
        const bool clearance = !contact && anchorWorld.y < ground.point.y - 0.002;
        // In contact, engage only for a material height error: on flat
        // authored ground the stance sole stays inside the generator's
        // 40 mm contact band and the lock already owns placement — bending
        // the leg inside that band only adds reach-clamp ripple to the
        // plant. Penetration past 12 mm or float past 45 mm (never reached
        // by authored roll) is the slope/step signal.
        const f64 heightErr = anchorWorld.y - ground.point.y;
        const bool materialError = heightErr < -0.012 || heightErr > 0.045;
        // Pelvis drop: authored penetration past 12 mm is usually beyond
        // leg reach (hip still at the upper level); lowering the root by
        // the excess (capped) brings the surface back inside reach. The
        // rendered anchor is measured pre-drop above, so the target is a
        // direct function of the authored error — no feedback loop.
        if (contact && heightErr < -0.012) {
          anim.rootDropTarget =
              std::max(anim.rootDropTarget, std::clamp(-heightErr - 0.008, 0.0, 0.15));
        }
        if ((contact && materialError) || clearance) {
          Vec3 footTarget = ground.point + ground.normal * 0.004;
          if (anim.lockPlantedValid[f]) {
            footTarget.x = anim.lockPlanted[f].x;
            footTarget.z = anim.lockPlanted[f].z;
          } else {
            footTarget.x = anchorWorld.x;
            footTarget.z = anchorWorld.z;
          }
          anim.ikTargetWorld[f] = footTarget;
          want = 1.0;
        }
      }
      if (seconds > 0.0) {
        const f64 rate = want > anim.ikWeight[f] ? seconds / 0.035 : seconds / 0.09;
        anim.ikWeight[f] =
            std::clamp(anim.ikWeight[f] + (want > anim.ikWeight[f] ? rate : -rate), 0.0, 1.0);
      } else {
        anim.ikWeight[f] = want;
      }
      anim.ikValid[f] = anim.ikWeight[f] > 0.001;
    } else if (seconds > 0.0) {
      anim.ikWeight[f] = std::max(0.0, anim.ikWeight[f] - seconds / 0.09);
      anim.ikValid[f] = anim.ikWeight[f] > 0.001;
    }
  }

  {  // pelvis-drop smoothing: fast attack (tread strike), gentle release
    const f64 rate = anim.rootDropTarget > anim.rootDropY
                         ? (seconds > 0.0 ? seconds / 0.05 : 1.0)
                         : (seconds > 0.0 ? seconds / 0.25 : 1.0);
    anim.rootDropY += (anim.rootDropTarget - anim.rootDropY) * std::clamp(rate, 0.0, 1.0);
    if (anim.rootDropY < 1e-4 && anim.rootDropTarget <= 0.0) anim.rootDropY = 0.0;
  }

  // Phase 47 pelvis tilt + animation-side step detection, from the same
  // per-foot support probes (no extra raycasts). Tilt targets follow the
  // support height line through both feet (roll across, pitch along
  // facing), clamped so the body can never writhe; smoothed with a slow
  // release. Step detection is debounced (0.25 s) and purely diagnostic/
  // shaping — the physics body is untouched (phase boundary).
  {
    if (anim.stepAge < 1e8) anim.stepAge += seconds;
    f64 rollTarget = 0.0, pitchTarget = 0.0;
    if (anim.supportValid[0] && anim.supportValid[1]) {
      for (usize f = 0; f < 2U; ++f) {
        if (anim.prevSupportValid[f] && anim.stepAge > 0.25) {
          const f64 delta = anim.supportGroundY[f] - anim.prevSupportGroundY[f];
          if (std::abs(delta) > 0.05) {
            anim.stepHeight = delta;
            anim.stepAge = 0.0;
          }
        }
        anim.prevSupportGroundY[f] = anim.supportGroundY[f];
        anim.prevSupportValid[f] = true;
      }
      const Vec3& a0 = anim.dbgAnchorWorld[0];
      const Vec3& a1 = anim.dbgAnchorWorld[1];
      if (anim.dbgAnchorValid[0] && anim.dbgAnchorValid[1]) {
        const Vec3 rightVec{c, 0.0, -s};
        const Vec3 fwdVec{s, 0.0, c};
        const Vec3 between{a1.x - a0.x, 0.0, a1.z - a0.z};
        const f64 sepLat = std::abs(between.x * rightVec.x + between.z * rightVec.z);
        const f64 sepFwd = std::abs(between.x * fwdVec.x + between.z * fwdVec.z);
        const f64 dh = anim.supportGroundY[0] - anim.supportGroundY[1];
        if (sepLat > 0.08) {
          // Foot 0 is the +X (left) foot in the shipped rigs: bias the
          // pelvis toward the lower support (sign flips with dh).
          rollTarget = std::clamp(std::atan2(dh, sepLat), -0.10, 0.10);
        }
        if (sepFwd > 0.08) {
          const f64 frontDh = (between.x * fwdVec.x + between.z * fwdVec.z) > 0.0
                                  ? anim.supportGroundY[1] - anim.supportGroundY[0]
                                  : anim.supportGroundY[0] - anim.supportGroundY[1];
          // RotX positive pitches the front down; want that when the front
          // support is the lower one (frontDh < 0).
          pitchTarget = std::clamp(std::atan2(-frontDh, sepFwd), -0.10, 0.10);
        }
      }
    } else {
      anim.prevSupportValid[0] = anim.prevSupportValid[1] = false;
    }
    const f64 tiltRate = seconds > 0.0 ? std::clamp(seconds / 0.12, 0.0, 1.0) : 1.0;
    anim.pelvisTiltRoll += (rollTarget - anim.pelvisTiltRoll) * tiltRate;
    anim.pelvisTiltPitch += (pitchTarget - anim.pelvisTiltPitch) * tiltRate;
  }

  Vec3 offsetModel{};
  if (gainSum > 1e-6) {
    Vec3 deltaWorld = deltaSum * (1.0 / gainSum);
    const f64 deltaLen = std::sqrt(deltaWorld.x * deltaWorld.x + deltaWorld.z * deltaWorld.z);
    if (deltaLen > kFootLockMaxOffset) deltaWorld = deltaWorld * (kFootLockMaxOffset / deltaLen);
    // World -> model: S^-1 * R^T * delta (R is the renderer's RotY(yaw)).
    offsetModel.x = (deltaWorld.x * c - deltaWorld.z * s) / scale.x;
    offsetModel.z = (deltaWorld.x * s + deltaWorld.z * c) / scale.z;
  }
  anim.lockOffsetModel = offsetModel + anim.lockRelease * releaseFade;
}

void WorldEditor::updateCharacterAnimation(f64 seconds) {
  if (physics_.characterCount() == 0U) return;
  for (const u32 id : physics_.characterIds()) {
    const EntityData* role = characterRoleEntity(id);
    const assets::SkinnedAsset* target = role == nullptr ? nullptr : skinnedForEntity(*role);
    if (target == nullptr) {
      characterAnims_.erase(id);
      continue;
    }

    CharacterAnimation& anim = characterAnims_[id];
    anim.animator.setTarget(&target->skinned.skeleton);
    // Phase 47: inertialization runs in every quality profile, budgeted by
    // bone count (group-weight ordered): Low keeps root/legs momentum
    // only, Medium adds arms/torso-scale bones, High is unlimited. The
    // capture cost is per-transition; the per-frame spring apply only
    // touches selected bones (zero offsets elsewhere cost one skip).
    switch (animQuality_) {
      case AnimQuality::Low:
        anim.animator.setInertialization(true, 0.18, 24);
        break;
      case AnimQuality::Medium:
        anim.animator.setInertialization(true, 0.18, 48);
        break;
      case AnimQuality::High:
        anim.animator.setInertialization(true, 0.18, 0);
        break;
    }

    // Phase 48 arm IK engagement: ramp each arm's weight toward the
    // caller-set desired weight (attack ~90 ms, release ~160 ms, off at
    // Low quality like foot IK) and smooth the elbow pole — backward from
    // facing and slightly down, so elbows never snap around target or
    // facing changes. Self-contained: no target, no chain, no solve.
    {
      const f64 fx = std::sin(squadFacing(id));
      const f64 fz = std::cos(squadFacing(id));
      for (usize side = 0; side < 2U; ++side) {
        const f64 want = (anim.armTargetSet[side] && anim.armChainRoot[side] >= 0 &&
                          animQuality_ != AnimQuality::Low)
                             ? anim.armTargetWeight[side]
                             : 0.0;
        if (seconds > 0.0) {
          // Step clamped at `want`: an unclamped step oscillates around it
          // (full step back on the next frame) and never settles.
          const f64 step = seconds / (want > anim.armWeight[side] ? 0.09 : 0.16);
          anim.armWeight[side] = want > anim.armWeight[side]
                                      ? std::min(want, anim.armWeight[side] + step)
                                      : std::max(want, anim.armWeight[side] - step);
        } else {
          anim.armWeight[side] = want;
        }
        anim.armValid[side] = anim.armWeight[side] > 0.001 && anim.armChainRoot[side] >= 0 &&
                              anim.armMidBone[side] >= 0 && anim.armAnchorVert[side] >= 0 &&
                              anim.armReach[side] > 0.0;
        Vec3 poleWant{-fx, -0.30, -fz};
        if (poleWant.length() > 1e-9) poleWant = poleWant.normalized();
        Vec3& pole = anim.armPoleWorld[side];
        if (pole.length() < 0.5) {
          pole = poleWant;
        } else {
          const f64 rate = seconds > 0.0 ? std::clamp(seconds / 0.10, 0.0, 1.0) : 1.0;
          pole = pole + (poleWant - pole) * rate;
          pole = pole.length() > 1e-9 ? pole.normalized() : poleWant;
        }
      }
    }

    // A finished one-shot hands the body back to locomotion: the animator
    // retires a non-looping clip at its exact end, so "not playing" while an
    // action was up means the action is over.
    if (!anim.action.empty() && !anim.animator.playing()) {
      anim.action.clear();
      anim.valid = false;  // force a fresh gait bind below
    }

    // Event-driven action clips (shoot/pass/tackle/save/victory/defeat) play
    // once, over the gait. Queued by the same code that fires the game event,
    // so the passer visibly passes and the scorer visibly celebrates.
    const auto pending = pendingActions_.find(id);
    if (pending != pendingActions_.end()) {
      const std::string trigger = pending->second;
      pendingActions_.erase(pending);
      const AnimationComponent* binding = actionClipFor(*role, trigger);
      if (binding != nullptr && bindAnimComponent(anim, *role, *binding, false, 0.12)) {
        // Phase 46 motion warp: strikes (shoot/pass/tackle) steer the posed
        // root onto the ball over the wind-up, so the foot meets the ball
        // where it is instead of where the clip was authored. Pose-space
        // only; the physics body keeps its own trajectory.
        if (trigger == "shoot" || trigger == "pass" || trigger == "tackle") {
          // Phase 47: the ball moves — predict it instead of warping to
          // the stale snapshot taken at strike time.
          warpCharacterEx(id, ballPosition(), ballVelocity(), 0.0, false, 0.30, 0.40);
        }
        anim.action = trigger;
        anim.speed = 1.0;
        anim.state = gaitState(id);
        anim.animator.update(seconds);
        updateFootLock(anim, id, *target, seconds, false);  // actions: decay only
        continue;
      }
    }
    if (!anim.action.empty()) {
      // An action is still playing: locomotion waits, the clip runs at its
      // authored rate.
      anim.animator.update(seconds);
      updateFootLock(anim, id, *target, seconds, false);  // actions: decay only
      continue;
    }

    const Gait state = gaitState(id);
    if (!anim.valid || anim.state != state) {
      const AnimationComponent* binding = gaitClipFor(*role, state);
      if (binding != nullptr) bindAnimComponent(anim, *role, *binding, true, kGaitBlendTime, true);
      // The state is recorded even when nothing could be bound: an unbound
      // state must reuse whatever is playing, not retry (and so restart) the
      // same lookup on every frame of a walk.
      anim.state = state;
    }
    if (!anim.valid) continue;

    const auto speedAt = gaitPrevSpeed_.find(id);
    const f64 achieved = speedAt == gaitPrevSpeed_.end() ? 0.0 : speedAt->second;
    anim.speed = gaitClipSpeed(state, achieved, anim.rootSpeed);
    // Phase 46 stride warping: when the rate clamp (gaitClipSpeed) cannot
    // express the body's speed in cadence, carry the residual in stride
    // amplitude instead (applied to leg-chain rotations in
    // posedCharacterMesh). Smoothed so band edges never pop the stride.
    {
      // Phase 47 per-gait stride profiles: cadence (playback rate above)
      // and stride amplitude are tuned per band — walking keeps cadence
      // authoritative (narrow residual, slow settle), sprinting gets the
      // widest amplitude authority (fast settle). Non-travel gaits decay
      // the warp to 1 so a stopped character never keeps a stretched pose.
      f64 profileLo = 1.0, profileHi = 1.0, profileSmooth = 0.25;
      switch (state) {
        case Gait::Walk:
        case Gait::Start:
        case Gait::Backward:
          profileLo = 0.85; profileHi = 1.15; profileSmooth = 0.20;
          break;
        case Gait::Run:
          profileLo = 0.80; profileHi = 1.25; profileSmooth = 0.15;
          break;
        case Gait::Sprint:
          profileLo = 0.75; profileHi = 1.35; profileSmooth = 0.12;
          break;
        case Gait::Idle:
        case Gait::Stopping:
        case Gait::Turn:
          break;  // decay to 1.0
      }
      const f64 desired =
          anim.rootSpeed > 0.05 && achieved > 0.0 ? achieved / anim.rootSpeed : anim.speed;
      const f64 residual =
          anim.speed > 0.01 ? std::clamp(desired / anim.speed, profileLo, profileHi) : 1.0;
      const f64 rate = seconds > 0.0 ? std::clamp(seconds / profileSmooth, 0.0, 1.0) : 1.0;
      anim.strideScale += (residual - anim.strideScale) * rate;
    }
    anim.animator.setPlaybackSpeed(anim.speed);
    anim.animator.update(seconds);
    updateFootLock(anim, id, *target, seconds, true);
  }
}

u32 WorldEditor::teamScore(u32 team) const {
  if (team == 1U) return world_.scoreTeam1;
  if (team == 2U) return world_.scoreTeam2;
  return 0U;
}

namespace {

// The desync alarm's two halves: fold raw bytes (f64 BITS, never values —
// the sim is deterministic, so identical states are bit-identical) into an
// FNV-1a chain. Shared by every arm of stateHash() below.
void mixBytes(u64& hash, const void* data, usize size) {
  const u8* bytes = static_cast<const u8*>(data);
  for (usize i = 0; i < size; ++i) {
    hash ^= static_cast<u64>(bytes[i]);
    hash *= 1099511628211ULL;
  }
}

void mixU64(u64& hash, u64 value) { mixBytes(hash, &value, sizeof(value)); }

void mixF64(u64& hash, f64 value) { mixBytes(hash, &value, sizeof(value)); }

void mixVec3(u64& hash, const Vec3& value) {
  mixF64(hash, value.x);
  mixF64(hash, value.y);
  mixF64(hash, value.z);
}

}  // namespace

u64 WorldEditor::stateHash() const {
  u64 hash = 1469598103934665603ULL;  // FNV-1a offset basis
  // Every scene transform, in the engine's deterministic handle order. If
  // two phones disagree about WHERE anything is, it starts here.
  world_.scene.forEach([&hash](EntityHandle handle, const EntityData& entity) {
    mixU64(hash, handle);
    mixVec3(hash, entity.transform.position);
    mixVec3(hash, entity.transform.scale);
    mixF64(hash, entity.transform.rotation.x);
    mixF64(hash, entity.transform.rotation.y);
    mixF64(hash, entity.transform.rotation.z);
    mixF64(hash, entity.transform.rotation.w);
  });
  // The moving physics state the transforms are drawn from.
  if (const SphereBody* ball = ballId_ != 0U ? physics_.sphere(ballId_) : nullptr) {
    mixU64(hash, 1U);
    mixVec3(hash, ball->position);
    mixVec3(hash, ball->velocity);
  }
  for (u32 id : physics_.characterIds()) {
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    mixU64(hash, id);
    mixVec3(hash, body->position);
    mixVec3(hash, body->velocity);
    mixU64(hash, body->onGround ? 1U : 0U);
  }
  // And the gameplay scalars that decide what happens next.
  mixVec3(hash, playerPos_);
  mixVec3(hash, moveVelocity_);
  mixF64(hash, playerFacing_);
  mixF64(hash, matchClock_);
  mixF64(hash, goalTimer_);
  mixF64(hash, restartTimer_);
  mixF64(hash, stamina_);
  mixF64(hash, aimYaw_);
  mixF64(hash, curl_);
  mixU64(hash, world_.score);
  mixU64(hash, world_.scoreTeam1);
  mixU64(hash, world_.scoreTeam2);
  mixU64(hash, goldenGoalActive_ ? 1U : 0U);
  mixU64(hash, sidesSwapped_ ? 1U : 0U);
  mixU64(hash, halfSwitched_ ? 1U : 0U);
  if (eliminationMode()) {
    mixF64(hash,safeZoneElapsed_);
    for (const auto& item:arenaHealth_) {mixU64(hash,item.first);mixU64(hash,item.second);}
    for (const auto& item:safeZoneDamageRemainder_) {mixU64(hash,item.first);mixF64(hash,item.second);}
  }
  if (lootMode()) {
    for (const auto& item:lootInventories_) {mixU64(hash,item.first);mixU64(hash,item.second.reserve);mixU64(hash,item.second.medkits);}
    for (const auto& item:lootPickups_) {mixU64(hash,item.first);mixU64(hash,static_cast<u64>(item.second.kind));mixU64(hash,item.second.amount);}
    for (const auto& item:arenaAmmo_) {mixU64(hash,item.first);mixU64(hash,item.second);}
    for (const auto& item:arenaReload_) {mixU64(hash,item.first);mixF64(hash,item.second);}
    for (const auto& item:arenaCooldown_) {mixU64(hash,item.first);mixF64(hash,item.second);}
  }
  if (armorMode()) {
    for (const auto& item:armorDurability_) {mixU64(hash,item.first);mixU64(hash,item.second);}
    for (const auto& item:armorPickups_) {mixU64(hash,item.first);mixU64(hash,item.second);}
  }
  if (lootDropsMode()) {
    for (const auto& item:arenaLootDrops_) {
      mixU64(hash,item.first);mixVec3(hash,item.second.position);
      mixU64(hash,item.second.contents.reserve);mixU64(hash,item.second.contents.medkits);
    }
  }
  return hash;
}

u32 WorldEditor::matchWinner() const {
  if (world_.scoreTeam1 > world_.scoreTeam2) return 1U;
  if (world_.scoreTeam2 > world_.scoreTeam1) return 2U;
  return 0U;  // a draw
}

std::string WorldEditor::matchClockText() const {
  // Sudden death wears its name where the minutes were.
  if (goldenGoalActive_) return "GOLDEN";
  // Always mm:ss, rounded UP so the clock only shows 0:00 when time is gone.
  const f64 left = matchClock_ > 0.0 ? matchClock_ : 0.0;
  const i64 total = static_cast<i64>(std::ceil(left - 1e-9));
  const i64 minutes = total / 60;
  const i64 seconds = total % 60;
  std::ostringstream text;
  text << minutes << ':' << std::setfill('0') << std::setw(2) << seconds;
  return text.str();
}

std::string WorldEditor::matchScoreText() const {
  // In a tournament the far side wears the name of the crew in the other
  // dressing room; an ordinary match keeps the street's plain ANHA.
  const char* foe = tournamentActive_ ? tournamentCrewName(tournamentOpponent()) : "ANHA";
  return "MA " + std::to_string(world_.scoreTeam1) + " - " + std::to_string(world_.scoreTeam2) + " " +
         foe;
}

// One goal for a side. «score» stays the plain goal counter every non-match
// world has always used, so nothing about a kickabout changed.
// --- Gamebreaker (stage 38) ---
//
// The meter drinks style; a full meter arms the Gamebreaker. Triggering it
// spends the meter on one powered-up window: the player's kick becomes the
// special shot and a goal by the player's side counts double.
bool WorldEditor::activateGamebreaker() {
  if (!matchMode() || !playing() || matchOver_ || roundOver()) return false;
  if (gamebreakerActive_ || gamebreakerCharge_ < 1.0) return false;
  gamebreakerCharge_ = 0.0;
  gamebreakerActive_ = true;
  gamebreakerTimer_ = kGamebreakerSeconds;
  announce("GAMEBREAKER!");
  return true;
}

std::string WorldEditor::gamebreakerHudText() const {
  if (!world_.profile.tricks || !matchMode()) return std::string();
  if (gamebreakerActive_) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "GAMEBREAKER %.1fS  2X GOALS", gamebreakerTimer_);
    return buf;
  }
  const f64 fill = std::min(1.0, std::max(0.0, gamebreakerCharge_));
  const int cells = static_cast<int>(std::lround(fill * 10.0));
  std::string bar = "GB [";
  for (int i = 0; i < 10; ++i) bar += i < cells ? '#' : '-';
  bar += "]";
  if (fill >= 1.0) bar += " READY";
  return bar;
}

void WorldEditor::creditGoal(u32 team) {
  ++world_.score;
  if (!matchMode()) return;
  // Brazil match FX: the net bulges on its spring, the sideline crowd
  // jumps and the camera takes a kick (all decaying envelopes).
  netVel_ += 3.2;
  netSide_ = attackDirectionZ(team, sidesSwapped_) < 0.0 ? -1.0 : 1.0;
  crowdT_ = 2.4;
  shakeAmt_ = std::min(1.0, shakeAmt_ + 0.55);
  if (team == 1U) ++world_.scoreTeam1;
  if (team == 2U) ++world_.scoreTeam2;
  // A Gamebreaker goal counts double — and the special shot is spent on it.
  if (gamebreakerActive_ && team == 1U) {
    ++world_.scoreTeam1;
    gamebreakerActive_ = false;
    gamebreakerTimer_ = 0.0;
    announce("GAMEBREAKER GOAL! +2");
  }
  // The goal that ends sudden death. The celebration still plays — the
  // Goal screen's timer ends the match afterwards (it already checks
  // matchOver_), so the winner is announced over the cheering.
  if (goldenGoalActive_) matchOver_ = true;
  // Title-mode goal targets: گل‌رَش is a race to 3, پنالتی practice is 5
  // takings. The celebration still plays; its timer ends the match.
  if (!tournamentActive_ && menuMode_ == 2 &&
      (world_.scoreTeam1 >= 3U || world_.scoreTeam2 >= 3U)) {
    matchOver_ = true;
  }
  if (!tournamentActive_ && menuMode_ == 4 && world_.scoreTeam1 >= 5U) {
    matchOver_ = true;
  }
}


// Match surface FX: the living layer between the game and the picture.
// Ball impacts raise dust sized by the hit, sprinting feet puff sand,
// a goal bulges the net on its spring, the sideline crowd jumps and the
// camera takes a decaying kick. Resting transforms are captured on
// first use, so every spring and bob returns exactly home.
void WorldEditor::updateMatchFx(f64 hostSeconds) {
  fxTime_ += hostSeconds;
  if (hostSeconds <= 0.0) return;
  const auto entityNamed = [&](const std::string& name) -> EntityData* {
    const EntityHandle handle = world_.scene.find(name);
    return handle == kNullEntity ? nullptr : world_.scene.get(handle);
  };

  // --- the crowd: sideline figures sway at idle and jump on a goal
  crowdT_ = std::max(0.0, crowdT_ - hostSeconds);
  const f64 crowdAmp = crowdT_ > 0.0 ? crowdT_ / 2.4 : 0.0;
  for (i32 fan = 1; fan <= 6; ++fan) {
    const f64 jump =
        crowdAmp > 0.0
            ? std::abs(std::sin(fxTime_ * 9.0 + static_cast<f64>(fan) * 1.7)) * 0.14 * crowdAmp
            : std::sin(fxTime_ * 1.4 + static_cast<f64>(fan) * 2.1) * 0.012;
    for (const char* suffix : {"Body", "Head"}) {
      const std::string name = "Fan" + std::to_string(fan) + suffix;
      EntityData* entity = entityNamed(name);
      if (entity == nullptr) continue;
      const auto base = fxBasePos_.try_emplace(name, entity->transform.position).first->second;
      entity->transform.position = Vec3{base.x, base.y + jump, base.z};
    }
  }

  // --- the goal shake envelope and the net spring (damped oscillation)
  shakeAmt_ = std::max(0.0, shakeAmt_ * std::exp(-2.1 * hostSeconds));
  if (netVel_ != 0.0 || netDisp_ != 0.0) {
    const f64 accel = -110.0 * netDisp_ - 9.0 * netVel_;
    netVel_ += accel * hostSeconds;
    netDisp_ += netVel_ * hostSeconds;
    if (std::abs(netDisp_) < 0.0005 && std::abs(netVel_) < 0.002) {
      netDisp_ = 0.0;
      netVel_ = 0.0;
    }
    const std::string prefix = netSide_ < 0.0 ? "NetGoalS" : "NetGoalN";
    const std::string names[] = {prefix + "Top", prefix + "V0", prefix + "V1", prefix + "V2",
                                 prefix + "V3",  prefix + "V4", prefix + "H0", prefix + "H1",
                                 prefix + "H2"};
    for (const std::string& name : names) {
      EntityData* entity = entityNamed(name);
      if (entity == nullptr) continue;
      const auto base = fxBasePos_.try_emplace(name, entity->transform.position).first->second;
      entity->transform.position = Vec3{base.x, base.y, base.z + netSide_ * netDisp_};
    }
  }

  const auto dustEmitter = [](u32 count, f64 speed, f64 life, f64 size) {
    Emitter dust;
    dust.name = "dust";
    dust.count = count;
    dust.life = life;
    dust.speed = speed;
    dust.spread = 1.0;
    dust.direction = Vec3{0.0, 1.0, 0.0};
    dust.gravity = -0.85;
    dust.size = size;
    dust.shrink = 0.5;
    dust.colorStart = Vec3{0.80, 0.69, 0.47};
    dust.colorEnd = Vec3{0.90, 0.84, 0.68};
    dust.drag = 1.4;
    return dust;
  };

  // --- ball impact dust: sized by how hard the ball met the ground
  SphereBody* ball = ballId_ != 0U ? physics_.sphere(ballId_) : nullptr;
  if (ball != nullptr) {
    const bool contact = ball->position.y - world_.ball.radius < 0.07;
    if (contact && prevBallVy_ < -2.4 && ball->velocity.y > prevBallVy_ * 0.4) {
      const u32 count =
          static_cast<u32>(std::min(22.0, std::max(6.0, -prevBallVy_ * 2.4)));
      particles_.burst(dustEmitter(count, 1.15, 0.8, 0.17),
                       Vec3{ball->position.x, 0.10, ball->position.z}, effectSeed_++);
    }
    prevBallVy_ = ball->velocity.y;
  }

  // --- sprint dust at the player's feet on the sand
  const f64 hSpeed =
      std::sqrt(moveVelocity_.x * moveVelocity_.x + moveVelocity_.z * moveVelocity_.z);
  if (screen_ == Screen::Play && hSpeed > 4.2 && playerPos_.y <= playerRest().y + 0.09) {
    dustTimer_ -= hostSeconds;
    if (dustTimer_ <= 0.0) {
      particles_.burst(dustEmitter(7U, 0.8, 0.6, 0.17),
                       Vec3{playerPos_.x, 0.06, playerPos_.z}, effectSeed_++);
      dustTimer_ = 0.14;
    }
  } else {
    dustTimer_ = 0.0;
  }
}

// Kick-off: the ball on the center spot, both squads back in formation and
// the human on his resting mark. Used at the start and after every goal.
void WorldEditor::kickOff() {
  // A restart from the centre spot cancels whatever the whistle was for.
  stoppage_ = Stoppage::None;
  restartTimer_ = 0.0;
  restartTeam_ = 0U;
  resetBallToCenter();
  playerPos_ = playerRest();
  physics_.resetCharacter(playerPos_);
  moveVelocity_ = Vec3{0.0, 0.0, 0.0};  // nothing carries over between kick-offs
  // Drop everyone but the player, then lay the formation out again.
  for (const u32 id : physics_.characterIds()) {
    if (id != kPrimaryCharacter) physics_.removeCharacter(id);
  }
  spawnSquads();
  if (menuMode_ == 4 && !tournamentActive_) placePenaltySpot();
  if (world_.profile.aiSeed.has_value()) randomizeCharacterAiPower(*world_.profile.aiSeed);
}

void WorldEditor::enterPlay() {
  applyMenuModeRules();
  sceneHistory_.clear();
  seatOf_.clear();  // the alley lobby, when play starts from one, stands up
  arenaKills1_ = 0U;
  arenaKills2_ = 0U;
  fireHeld_ = false;
  // The menu's tableau stops where it stood: everyone back to their own idle
  // loop, so a cover-shot dribble does not keep running through the match.
  fireTrigger("idle");
  playerPos_ = playerRest();
  physics_.resetCharacter(playerPos_);  // feet on the ground, velocity zero
  jumpQueued_ = false;
  moveInput_ = Vec3{0.0, 0.0, 0.0};
  moveVelocity_ = Vec3{0.0, 0.0, 0.0};
  goalTimer_ = 0.0;
  aimYaw_ = 0.0;
  power_ = 0.0;
  charging_ = false;
  shootHeld_ = false;
  strokes_ = 0U;
  startRound();
  events_.clear();
  aiPassTraces_.clear();
  aiPassTraceDropped_ = 0U;
  ballTouchTraces_.clear();
  ballTouchTraceDropped_ = 0U;
  logicEventCursor_ = 0U;
  // Rebuild the physics world: the ball and every crate reset to their
  // placed spots and velocities.
  rebuildPhysics();
  spawnSquads();
  if (menuMode_ == 4 && !tournamentActive_) placePenaltySpot();
  if (world_.profile.aiSeed.has_value()) randomizeCharacterAiPower(*world_.profile.aiSeed);
  // Everyone starts the round whole and loaded (no-op outside arena mode).
  arenaReset();
  // A match starts 0-0 with a full clock; an endless kickabout has neither.
  matchOver_ = false;
  goldenGoalActive_ = false;
  sidesSwapped_ = false;
  halfSwitched_ = false;
  matchClock_ = world_.profile.matchSeconds;
  // The street book starts clean: no pannas, nobody on the ball yet.
  pannas1_ = 0U;
  pannas2_ = 0U;
  lastToucher_ = 0U;
  lastToucherTeam_ = 0U;
  lastTouchAge_ = 1e9;
  pannaTrickSuppress_ = 0.0;
  pannaCooldown_.clear();
  pannaEntry_.clear();
  pannaEntrySpeed_.clear();
  gamebreakerCharge_ = 0.0;
  gamebreakerActive_ = false;
  gamebreakerTimer_ = 0.0;
  announceTimer_ = 0.0;
  announceText_.clear();
  if (matchMode()) {
    world_.scoreTeam1 = 0U;
    world_.scoreTeam2 = 0U;
    world_.score = 0U;
  }
  lastError_.clear();
  screen_ = Screen::Play;
}

void WorldEditor::update(f64 hostSeconds) {
  // Lines count down on real time, before the pause check: a caption is HUD
  // text with a lifetime, not simulation state, and a paused game that hides
  // the line it just showed would be a bug of its own. The announcement (a
  // landed trick, a panna, half time) is the same kind of line.
  updateDialogue(hostSeconds);
  announceTimer_ = std::max(0.0, announceTimer_ - hostSeconds);
  // The Gamebreaker window burns down and switches itself off.
  if (gamebreakerActive_) {
    gamebreakerTimer_ = std::max(0.0, gamebreakerTimer_ - hostSeconds);
    if (gamebreakerTimer_ <= 0.0) gamebreakerActive_ = false;
  }
  // Full time books the tournament result — once, whatever ended the match.
  if (tournamentActive_ && matchOver_ && !tournamentScored_) recordTournamentMatch();
  if (paused_ && playing()) return;  // toolbar Pause: the sim freezes, the menus don't
  ageArenaEffects(hostSeconds);
  updateMatchFx(hostSeconds);
  // The ghost and a live-moved object stay inside the field (same margin
  // as the inspector nudges) — on a 5-wide street court this matters.
  const f64 editBoundX = world_.halfWidth() - kEditMargin;
  const f64 editBoundZ = world_.halfLength() - kEditMargin;
  if (screen_ == Screen::Place) {  // move the ghost with the arrows
    const f64 speed = fine_ ? kWorldPlaceSpeedFine : kWorldPlaceSpeed;
    ghost_.x = std::min(editBoundX, std::max(-editBoundX, ghost_.x + moveInput_.x * speed * hostSeconds));
    ghost_.z = std::min(editBoundZ, std::max(-editBoundZ, ghost_.z + moveInput_.z * speed * hostSeconds));
    resetBallToCenter();
    return;
  }
  if (screen_ == Screen::Move) {  // move the selected object live
    if (managedIndex_ < managed_.size()) {
      EntityData* entity = world_.scene.get(managed_[managedIndex_]);
      if (entity != nullptr) {
        const f64 speed = fine_ ? kWorldPlaceSpeedFine : kWorldPlaceSpeed;
        Vec3& at = entity->transform.position;
        at.x = std::min(editBoundX, std::max(-editBoundX, at.x + moveInput_.x * speed * hostSeconds));
        at.z = std::min(editBoundZ, std::max(-editBoundZ, at.z + moveInput_.z * speed * hostSeconds));
      }
    }
    resetBallToCenter();
    return;
  }
  if (screen_ == Screen::Play && shotMode()) {  // shot mode (golf): aim / charge / roll
    SphereBody* ball = physics_.sphere(ballId_);
    const bool resting = ballAtRest();
    if (resting) {
      // Left/right turn the aim; the ball waits exactly where it stopped.
      aimYaw_ -= moveInput_.x * kWorldAimRate * hostSeconds;
      if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
      if (shootHeld_ && !charging_) {
        charging_ = true;
        power_ = 0.0;
      }
      if (charging_) {
        if (shootHeld_) {
          power_ += kWorldChargeRate * hostSeconds;
          while (power_ >= 1.0) power_ -= 1.0;
        } else {
          shoot(power_);
        }
      }
    } else {
      charging_ = false;  // a moving ball cannot be hit; the button is ignored
    }
    const Vec3 previous = ballPosition();
    physics_.advance(hostSeconds);
    ball = physics_.sphere(ballId_);
    if (ball != nullptr) {
      const f64 ballBoundX = world_.halfWidth() - world_.ball.radius;
      const f64 ballBoundZ = world_.halfLength() - world_.ball.radius;
      if (ball->position.x > ballBoundX) {
        ball->position.x = ballBoundX;
        if (ball->velocity.x > 0.0) ball->velocity.x = -ball->velocity.x * kWorldBoardRestitution;
      } else if (ball->position.x < -ballBoundX) {
        ball->position.x = -ballBoundX;
        if (ball->velocity.x < 0.0) ball->velocity.x = -ball->velocity.x * kWorldBoardRestitution;
      }
      if (ball->position.z > ballBoundZ) {
        ball->position.z = ballBoundZ;
        if (ball->velocity.z > 0.0) ball->velocity.z = -ball->velocity.z * kWorldBoardRestitution;
      } else if (ball->position.z < -ballBoundZ) {
        ball->position.z = -ballBoundZ;
        if (ball->velocity.z < 0.0) ball->velocity.z = -ball->velocity.z * kWorldBoardRestitution;
      }
      // Rolling is over below the stop speed: the ball rests for the next shot.
      if (!resting && ball->velocity.length() < kWorldShotStopSpeed &&
          ball->position.y <= world_.ball.radius + 1e-3) {
        ball->velocity = Vec3{0.0, 0.0, 0.0};
      }
    }
    const Vec3 position = ballPosition();
    if (holeScoring()) {
      if (captureHole(position, ballVelocity().length())) {
        ++world_.score;
        screen_ = Screen::Goal;
        goalTimer_ = kGoalCelebration;
        events_.push_back(GameEvent::Holed);
      }
    } else {
      std::map<std::string, GoalGroup> goals;
      scanGoals(world_.scene, goals);
      for (const auto& entry : goals) {
        const GoalGroup& goal = entry.second;
        if (!goal.valid()) continue;
        // A ball crosses a goal line from either side: -Z through a far
        // goal, +Z through the player's own net (an own goal).
        const bool crossedToward = previous.z >= goal.z() && position.z < goal.z();
        const bool crossedBack = matchMode() && previous.z <= goal.z() && position.z > goal.z();
        if ((crossedToward || crossedBack) && std::abs(position.x - goal.x()) < goal.width() * 0.5 &&
            position.y < goal.height()) {
          creditGoal(scoringTeamForGoalZ(goal.z(), sidesSwapped_));
          screen_ = Screen::Goal;
          goalTimer_ = kGoalCelebration;
          events_.push_back(GameEvent::Goal);
          if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
          break;
        }
      }
    }
    return;
  }
  if (screen_ == Screen::Play) {
    // Panna duel (title mode 1): the first nutmeg wins the match on the
    // spot — the street rule the mode is named after.
    if (menuMode_ == 1 && !tournamentActive_ && !matchOver_ &&
        (pannas1_ >= 1U || pannas2_ >= 1U)) {
      matchOver_ = true;
      screen_ = Screen::RoundEnd;
      events_.push_back(GameEvent::Whistle);
      events_.push_back(GameEvent::RoundOver);
      announce(pannas1_ >= 1U ? "PANNA! YOU WIN THE DUEL" : "PANNA! DUEL LOST");
      SphereBody* deadBall = physics_.sphere(ballId_);
      if (deadBall != nullptr) deadBall->velocity = Vec3{0.0, 0.0, 0.0};
      return;
    }
    // Apply the zone over the time that actually remains in the match. Its
    // position sample is the start of this simulation step, before movement.
    if (safeZoneActive()) {
      const f64 zoneStep=matchMode()?std::min(hostSeconds,std::max(0.0,matchClock_)):hostSeconds;
      updateSafeZone(zoneStep);
      if (screen_ == Screen::RoundEnd) return;
    }
    // The match clock. It only runs while the ball is in play, never during
    // the goal celebration, and full time waits for the ball to be dead.
    if (matchMode() && !matchOver_ && !goldenGoalActive_) {
      matchClock_ -= hostSeconds;
      // Half time (the street rule): the clock's midpoint is the break — one
      // whistle, ends switch, kick-off from the centre. The stick and the
      // camera turn with the pitch, so the second half plays the way the
      // first did; the music follows through musicPhaseFor.
      if (!halfSwitched_ && matchClock_ <= world_.profile.matchSeconds * 0.5) {
        halfSwitched_ = true;
        sidesSwapped_ = !sidesSwapped_;
        aimYaw_ += kPi;  // the shot intent turns end for end with everything
        events_.push_back(GameEvent::Whistle);
        announce("HALF TIME - ENDS SWITCHED");
        kickOff();
      }
      if (matchClock_ <= 0.0) {
        matchClock_ = 0.0;
        // گلِ طلایی: a draw at full time is sudden death in the alley — the
        // clock dies, the game does not. A decisive scoreline ends here, as
        // it always has; the golden goal ends in creditGoal.
        if (!eliminationMode() && world_.profile.goldenGoal && world_.scoreTeam1 == world_.scoreTeam2) {
          goldenGoalActive_ = true;
          events_.push_back(GameEvent::Whistle);
          return;
        }
        matchOver_ = true;
        screen_ = Screen::RoundEnd;
        // The final whistle, then the end-of-round cue.
        events_.push_back(GameEvent::Whistle);
        events_.push_back(GameEvent::RoundOver);
        SphereBody* deadBall = physics_.sphere(ballId_);
        if (deadBall != nullptr) deadBall->velocity = Vec3{0.0, 0.0, 0.0};
        return;
      }
    }
    // One shared tick (Street Iran phase 0): the ledger has decided what
    // every human does this frame — seat 0 included, whose drive below is
    // the primary character's exactly as in single player. A seat the frame
    // hands to the AI (a bot, or a human the network took over) simply stays
    // out of netDriven_, and updateAi drives it as it always drove the
    // computer players. Local one-shots that must not leak into the shared
    // sim are sealed here: the jump comes back in the frame's buttons, the
    // curl stick is emptied, and the trick/pass/aim setters refuse work
    // while a networked match is running.
    if (netFrameFresh_) {
      netFrameFresh_ = false;
      netDriven_.clear();
      moveInput_ = Vec3{0.0, 0.0, 0.0};
      curl_ = 0.0;
      netSprint_ = false;
      for (usize seat = 0; seat < netFrame_.players.size(); ++seat) {
        const net::PlayerTick& tick = netFrame_.players[seat];
        if (tick.bot) continue;  // the AI plays this seat this tick
        const u32 id = netCharacterOf(seat);
        if (id == 0U) continue;
        if (id == kPrimaryCharacter) {
          moveInput_ = Vec3{static_cast<f64>(tick.input.moveX), 0.0, static_cast<f64>(tick.input.moveY)};
          dribbleHeld_ = (tick.input.buttons & net::kButtonDribble) != 0U;
          jumpQueued_ = (tick.input.buttons & net::kButtonJump) != 0U;
          netSprint_ = (tick.input.buttons & net::kButtonSprint) != 0U;
        } else {
          netDriven_[id] = tick.input;
        }
      }
    } else if (netPlay_) {
      moveInput_ = Vec3{0.0, 0.0, 0.0};
      netDriven_.clear();
    }
    Vec3 direction = moveInput_;
    // The stick is screen-relative and the camera turned 180° at the switch,
    // so the world direction turns with it: "up" is still up the screen.
    if (sidesSwapped_) {
      direction.x = -direction.x;
      direction.z = -direction.z;
    }
    if (eliminationMode() && downed(kPrimaryCharacter)) {
      direction=Vec3{0.0,0.0,0.0};jumpQueued_=false;moveVelocity_=Vec3{0.0,0.0,0.0};
    }
    const f64 length = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (length > 1.0) {
      direction.x /= length;
      direction.z /= length;
    }
    const bool moving = length > kMoveEpsilon;

    // Character controller: gravity, jumping and collisions live in the
    // physics module; the player shoves and kicks crates/ball as before.
    //
    // A motor, when the driven entity carries one, turns "I want to go that
    // way at this speed" into real acceleration: the desired velocity is
    // approached at `acceleration` (a fraction of it in the air) instead of
    // being set in one frame. Without a motor the old step remains, exactly.
    const CharacterMotorComponent* motor = playerMotor();
    // Tiredness (stage 29) slows the legs; without a stamina profile this
    // is exactly the top speed, so nothing else changes.
    updateStamina(hostSeconds, moving);
    const f64 netPace = currentPlayerSpeed() * (netPlay_ && netSprint_ ? 1.25 : 1.0);
    const Vec3 wanted = direction * netPace;
    if (motor == nullptr || motor->acceleration <= 0.0) {
      moveVelocity_ = wanted;
    } else {
      const CharacterBody* body = physics_.character();
      const bool onGround = body == nullptr || body->onGround;
      const f64 control = onGround ? 1.0 : std::max(0.0, motor->airControl);
      const Vec3 change = wanted - moveVelocity_;
      const f64 changeLength = std::sqrt(change.x * change.x + change.z * change.z);
      const f64 step = motor->acceleration * control * hostSeconds;
      if (changeLength <= step || changeLength <= 1e-9) {
        moveVelocity_ = wanted;  // arrived, or nothing to change
      } else {
        moveVelocity_.x += change.x / changeLength * step;
        moveVelocity_.z += change.z / changeLength * step;
      }
    }
    physics_.moveCharacter(hostSeconds, moveVelocity_);
    playerPos_ = physics_.character()->position;

    // A jump pressed in the air is buffered until the feet touch down. The
    // motor's take-off speed wins when there is one (0 = cannot jump at all);
    // otherwise the profile's jump height decides, as it always did.
    if (jumpQueued_) {
      const bool motorJump = motor != nullptr && motor->jumpSpeed > 0.0;
      const bool profileJump = motor == nullptr && world_.profile.jumpHeight > 0.0;
      if (motorJump ? physics_.characterJumpSpeed(motor->jumpSpeed)
                    : (profileJump && physics_.characterJump(world_.profile.jumpHeight))) {
        jumpQueued_ = false;
      }
    }

    // Which way the body ends up facing. With a motor that turns, the heading
    // follows the movement at `turnRate` instead of snapping to it; without
    // one it snaps, which is what every existing world shows.
    const Vec3 groundVelocity = physics_.character()->velocity;
    if (std::sqrt(groundVelocity.x * groundVelocity.x + groundVelocity.z * groundVelocity.z) > 0.15) {
      const f64 heading = std::atan2(groundVelocity.x, groundVelocity.z);  // see squadFacing
      if (motor != nullptr && motor->turnRate > 0.0) {
        playerFacing_ = turnToward(playerFacing_, heading, motor->turnRate * hostSeconds);
      } else {
        playerFacing_ = heading;
      }
    }
    const f64 boundX = world_.halfWidth() - kPlayerMargin;
    const f64 boundZ = world_.halfLength() - kPlayerMargin;
    playerPos_.x = std::min(boundX, std::max(-boundX, playerPos_.x));
    playerPos_.z = std::min(boundZ, std::max(-boundZ, playerPos_.z));

    const Vec3 previous = ballPosition();
    physics_.advance(hostSeconds);

    // The human stays on the pitch too. The AI clamps itself in updateAi and
    // the sandbox player's alias is clamped above, but in a match the human is
    // a squad body that updateAi skips — so without this, holding a direction
    // walked them clean through the boards and out of the street (a gait test
    // caught them sprinting at z = 25 on a pitch eight metres long).
    if (CharacterBody* human = physics_.characterById(kPrimaryCharacter)) {
      human->position.x = std::min(boundX, std::max(-boundX, human->position.x));
      human->position.z = std::min(boundZ, std::max(-boundZ, human->position.z));
    }
    // The networked match's other humans are held inside the boards the same
    // way — they are squad bodies updateAi skips, exactly like the human.
    for (const auto& driven : netDriven_) {
      if (CharacterBody* body = physics_.characterById(driven.first)) {
        body->position.x = std::min(boundX, std::max(-boundX, body->position.x));
        body->position.z = std::min(boundZ, std::max(-boundZ, body->position.z));
      }
    }

    // The ball stays on the floor: clamp it inside the play area, and let the
    // boards give it back its outward speed as inward speed. Killing the
    // velocity here parks the ball ON the line, and a ball on the line cannot
    // be played: pushing it back into play needs a player between the ball and
    // the boards, and the pitch ends first.
    SphereBody* ball = physics_.sphere(ballId_);
    const f64 ballBoundX = world_.halfWidth() - world_.ball.radius;
    const f64 ballBoundZ = world_.halfLength() - world_.ball.radius;
    if (ball != nullptr) {
      if (ball->position.x > ballBoundX) {
        ball->position.x = ballBoundX;
        if (ball->velocity.x > 0.0) ball->velocity.x = -ball->velocity.x * kWorldBoardRestitution;
      } else if (ball->position.x < -ballBoundX) {
        ball->position.x = -ballBoundX;
        if (ball->velocity.x < 0.0) ball->velocity.x = -ball->velocity.x * kWorldBoardRestitution;
      }
      if (ball->position.z > ballBoundZ) {
        ball->position.z = ballBoundZ;
        if (ball->velocity.z > 0.0) ball->velocity.z = -ball->velocity.z * kWorldBoardRestitution;
      } else if (ball->position.z < -ballBoundZ) {
        ball->position.z = -ballBoundZ;
        if (ball->velocity.z < 0.0) ball->velocity.z = -ball->velocity.z * kWorldBoardRestitution;
      }
    }

    // The player is solid: resolved after physics so the ball is never
    // rendered inside the player. Walking into the ball kicks it; a still
    // player deflects a rolling ball.
    if (ball != nullptr) {
      const f64 dx = ball->position.x - playerPos_.x;
      const f64 dz = ball->position.z - playerPos_.z;
      const f64 distance = std::sqrt(dx * dx + dz * dz);
      const f64 contact = world_.ball.radius + kWorldPlayerRadius;
      if (distance < contact) {
        Vec3 pushNormal{1.0, 0.0, 0.0};
        if (distance > kMoveEpsilon) {
          pushNormal = Vec3{dx / distance, 0.0, dz / distance};
        } else if (moving) {
          pushNormal = Vec3{direction.x, 0.0, direction.z};
        }
        recordBallTouch(BallTouchKind::HumanBody, kPrimaryCharacter);
        ball->position.x = playerPos_.x + pushNormal.x * contact;
        ball->position.z = playerPos_.z + pushNormal.z * contact;
        const f64 velocityNormal = ball->velocity.x * pushNormal.x + ball->velocity.z * pushNormal.z;
        if (velocityNormal < 0.0) {
          ball->velocity.x -= (1.0 + kWorldPlayerRestitution) * velocityNormal * pushNormal.x;
          ball->velocity.z -= (1.0 + kWorldPlayerRestitution) * velocityNormal * pushNormal.z;
        }
      }
      // Dribbling (stage 23): a ball right at the feet of a walking player
      // is carried, not blasted. It is nudged to stay just ahead of the
      // player at no more than the player's own pace, so it stays under
      // control instead of running away on the first touch.
      const f64 dribbleDistance = world_.ball.radius + kWorldDribbleReach;
      const bool slowEnough = ball->velocity.length() < kKickMaxSpeed;
      // While a skill move is running it owns the ball: no ordinary dribble
      // touch and no accidental kick can interrupt the animation.
      dribbling_ = !physics_.characterStaggered(kPrimaryCharacter) && !trickActive() && dribbleHeld_ && moving && slowEnough && distance < dribbleDistance &&
                   ball->position.y <= world_.ball.radius + 1e-3;
      if (dribbling_) {
        const f64 pace = world_.player.speed * kWorldDribbleSpeed;
        const Vec3 ahead{playerPos_.x + direction.x * (contact + kWorldDribbleHold), ball->position.y,
                         playerPos_.z + direction.z * (contact + kWorldDribbleHold)};
        const f64 toX = ahead.x - ball->position.x;
        const f64 toZ = ahead.z - ball->position.z;
        const f64 toLength = std::sqrt(toX * toX + toZ * toZ);
        if (toLength > kMoveEpsilon) {
          const f64 push = std::min(pace, toLength / std::max(hostSeconds, 1e-4));
          recordBallTouch(BallTouchKind::HumanDribble, kPrimaryCharacter);
          ball->velocity.x = toX / toLength * push;
          ball->velocity.z = toZ / toLength * push;
        }
      } else if (!trickActive()) {
        const f64 kickDistance = world_.ball.radius + kWorldKickReach;
        if (moving && distance < kickDistance && slowEnough) {
          recordBallTouch(BallTouchKind::HumanWalkKick, kPrimaryCharacter);
          ball->velocity = direction * kickSpeed() + Vec3{0.0, world_.profile.kickUp, 0.0};
          ball->spin = takeCurlSpin();
          events_.push_back(GameEvent::Kick);
          queueCharacterAction(kPrimaryCharacter, "shoot");
        }
      }
    }

    // The other humans on the pitch walk with the same tick: their seats'
    // inputs from the shared frame, one simple controller, the same kick on
    // contact. Everyone else on the pitch is the AI's business below.
    driveNetSeats(hostSeconds);

    // The walk cycle only runs while the game does.
    figureClock_ += hostSeconds;
    particles_.step(hostSeconds);

    // The rules that make this world a game.
    runLogic(hostSeconds);

    // Triggered clips age out (stage 31).
    updateTriggers(hostSeconds);

    // Arena mode (stage 30): weapons, reloads and respawns. The football
    // rules below still run — the pitch, the walls and the characters are
    // shared — but nothing here depends on the ball.
    updateArena(hostSeconds);
    if (screen_ == Screen::RoundEnd) return;

    // The laws of the game (stage 29), checked against where the ball was
    // BEFORE physics so a ball that shot out and got clamped back is still
    // spotted. While play is stopped this holds the ball on the spot.
    updateRules(hostSeconds);
    if (playStopped()) return;

    // Computer players move before the tricks resolve, so a defender who
    // arrives this frame can take the ball off a show-off in the same frame.
    updateAi(hostSeconds);
    updateGait(hostSeconds);
    // ...and the pose follows it. Same frame, same numbers: the clip is
    // chosen from the gait the body is in NOW, not from the input the
    // player is holding.
    updateCharacterAnimation(hostSeconds);

    // Skill moves run on the same clock as everything else, after the
    // ball has been moved and clamped, so a trick that finishes this frame
    // launches the ball from where it actually is.
    updateTrick(hostSeconds);
    updatePanna(hostSeconds);

    // Dynamic crates: keep them on the floor area; the player can shove
    // them by walking into them and kick them like the ball. Crates collide
    // with the ball through the physics world, so they can push it around.
    const f64 crateHalf = kWorldCrateSize * 0.5;
    const f64 crateBoundX = world_.halfWidth() - crateHalf;
    const f64 crateBoundZ = world_.halfLength() - crateHalf;
    for (const u32 crateId : crateBodyIds_) {
      DynamicBox* crate = physics_.dynamicBox(crateId);
      if (crate == nullptr) continue;
      if (crate->position.x > crateBoundX) {
        crate->position.x = crateBoundX;
        if (crate->velocity.x > 0.0) crate->velocity.x = 0.0;
      } else if (crate->position.x < -crateBoundX) {
        crate->position.x = -crateBoundX;
        if (crate->velocity.x < 0.0) crate->velocity.x = 0.0;
      }
      if (crate->position.z > crateBoundZ) {
        crate->position.z = crateBoundZ;
        if (crate->velocity.z > 0.0) crate->velocity.z = 0.0;
      } else if (crate->position.z < -crateBoundZ) {
        crate->position.z = -crateBoundZ;
        if (crate->velocity.z < 0.0) crate->velocity.z = 0.0;
      }

      const f64 dx = crate->position.x - playerPos_.x;
      const f64 dz = crate->position.z - playerPos_.z;
      const f64 distance = std::sqrt(dx * dx + dz * dz);
      // The shove has to keep up with the walk. Pinning the crate at the bare
      // contact distance puts it inside the character's next step, and the
      // character controller then pushes the player back out of it: shoving a
      // crate cost the player a quarter of its speed. The pin therefore leads
      // by one frame of walking, so the next step lands exactly on the contact
      // and never inside it. Standing still (moveVelocity_ = 0) gives the old
      // bare distance, which is all a stationary player needs.
      const f64 frameReach =
          std::sqrt(moveVelocity_.x * moveVelocity_.x + moveVelocity_.z * moveVelocity_.z) * hostSeconds;
      const f64 contact = crateHalf + kWorldPlayerRadius + frameReach;
      if (distance < contact) {
        Vec3 pushNormal{1.0, 0.0, 0.0};
        if (distance > kMoveEpsilon) {
          pushNormal = Vec3{dx / distance, 0.0, dz / distance};
        } else if (moving) {
          pushNormal = Vec3{direction.x, 0.0, direction.z};
        }
        crate->position.x = playerPos_.x + pushNormal.x * contact;
        crate->position.z = playerPos_.z + pushNormal.z * contact;
        // Walking into the crate shoves it along.
        if (moving) {
          crate->velocity.x = direction.x * world_.player.speed;
          crate->velocity.z = direction.z * world_.player.speed;
        }
      }
      const f64 crateKickDistance = crateHalf + kWorldKickReach;
      if (moving && distance < crateKickDistance && crate->velocity.length() < kKickMaxSpeed) {
        crate->velocity =
            direction * (kickSpeed() * kWorldCrateKickScale) + Vec3{0.0, kWorldCrateKickUp, 0.0};
      }
    }

    const Vec3 position = ballPosition();
    if (holeScoring()) {
      // Hole scoring with a runner: kick the ball slowly into the cup.
      if (captureHole(position, ballVelocity().length())) {
        ++world_.score;
        screen_ = Screen::Goal;
        goalTimer_ = kGoalCelebration;
        events_.push_back(GameEvent::Holed);
      }
      return;
    }
    // Goal capture: the ball crosses a goal plane (either way — the end it
    // crossed decides who is credited), inside the posts and below the bar.
    //
    // Crossing is an EVENT, and an event can be missed: a character's contact
    // push and the end-wall clamp both move the ball without a physics step,
    // and the frame in which it crossed can be swallowed by either. A real goal
    // — two posts and a bar, an open mouth — is therefore also a STATE: a ball
    // behind the plane and inside the mouth is in the net, and the net is a
    // goal however it got there. The solid-box goal keeps the event test alone,
    // because a ball cannot get inside one: a ball past its plane is a ball
    // against its front face, which is not a goal.
    std::map<std::string, GoalGroup> goals;
    scanGoals(world_.scene, goals);
    for (const auto& entry : goals) {
      const GoalGroup& goal = entry.second;
      if (!goal.valid()) continue;
      const bool inMouth = std::abs(position.x - goal.x()) < goal.width() * 0.5 && position.y < goal.height();
      const bool crossedToward = previous.z >= goal.z() && position.z < goal.z();
      const bool crossedBack = matchMode() && previous.z <= goal.z() && position.z > goal.z();
      const bool inNet =
          goal.hasPosts && inMouth && (goal.z() > 0.0 ? position.z > goal.z() : position.z < goal.z());
      if ((crossedToward || crossedBack || inNet) && inMouth) {
        creditGoal(scoringTeamForGoalZ(goal.z(), sidesSwapped_));
        screen_ = Screen::Goal;
        goalTimer_ = kGoalCelebration;
        events_.push_back(GameEvent::Goal);
        if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
        // The scoring side celebrates, the conceding side slumps: one event,
        // two reactions, queued per character so the action layer plays them
        // once over the gait.
        if (matchMode()) {
          const u32 scorer = scoringTeamForGoalZ(goal.z(), sidesSwapped_);
          for (const u32 cid : physics_.characterIds()) {
            const CharacterBody* cb = physics_.characterById(cid);
            if (cb != nullptr) {
              queueCharacterAction(cid, cb->team == scorer ? "victory" : "defeat");
            }
          }
        }
        break;
      }
    }
    return;
  }
  if (screen_ == Screen::Goal) {  // celebration (a goal, or a holed ball)
    if (holeScoring()) {
      // The ball sits in the cup while we celebrate.
      SphereBody* ball = physics_.sphere(ballId_);
      if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
    } else {
      physics_.advance(hostSeconds);
    }
    goalTimer_ -= hostSeconds;
    if (goalTimer_ <= 0.0) {
      charging_ = false;
      power_ = 0.0;
      if (holeScoring()) {
        // The course goes on: the next cup is played from the cup just holed
        // (mini-golf style); after the last cup the round is over.
        scorecard_.push_back(strokes_);
        strokes_ = 0U;
        ++currentHole_;
        if (currentHole_ >= holeCount()) {
          // A complete round: every cup was holed, so the total counts as a
          // record attempt. Lower is better; the first finished round always
          // sets the record.
          const u32 total = totalStrokes();
          bestIsNew_ = total > 0U && (world_.bestRound == 0U || total < world_.bestRound);
          if (bestIsNew_) world_.bestRound = total;
          screen_ = Screen::RoundEnd;
          events_.push_back(GameEvent::RoundOver);
          return;
        }
        SphereBody* ball = physics_.sphere(ballId_);
        if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
        screen_ = Screen::Play;
        return;
      }
      // A match restarts from the center spot with the squads reset; an
      // endless kickabout just puts the ball back.
      if (matchMode()) {
        kickOff();
        if (matchOver_) {
          screen_ = Screen::RoundEnd;
          events_.push_back(GameEvent::RoundOver);
          return;
        }
      } else {
        resetBallToCenter();
      }
      screen_ = Screen::Play;
    }
    return;
  }
  if (screen_ == Screen::RoundEnd) {  // the scorecard waits for «دور جدید» / «منو»
    SphereBody* ball = physics_.sphere(ballId_);
    if (ball != nullptr) ball->velocity = Vec3{0.0, 0.0, 0.0};
    return;
  }
  // All menu screens: the ball waits at its spawn.
  resetBallToCenter();
}

void WorldEditor::resetBall() {
  if (netMode() || netPlay_) return;  // Simulation commands must come from the canonical ledger.
  resetBallToCenter();
  goalTimer_ = 0.0;
  charging_ = false;
  power_ = 0.0;
  if (holeScoring()) {
    // «توپ از نو» on a course restarts the round: back to the tee, cup 1,
    // a clean scorecard (a penalty-free mulligan of the whole round).
    strokes_ = 0U;
    startRound();
  }
  if (matchMode() && !matchOver_) {
    kickOff();
    events_.push_back(GameEvent::Whistle);  // the restart whistle
  }
  if (screen_ == Screen::Goal || (screen_ == Screen::RoundEnd && !matchOver_)) screen_ = Screen::Play;
}

// --- Shot mode ---

void WorldEditor::setShootHeld(bool held) { shootHeld_ = held; }

bool WorldEditor::ballAtRest() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return true;
  return ball->velocity.length() < kWorldShotStopSpeed && ball->position.y <= world_.ball.radius + 1e-3;
}

Vec3 WorldEditor::aimDirection() const { return Vec3{-std::sin(aimYaw_), 0.0, -std::cos(aimYaw_)}; }

f64 WorldEditor::shotSpeed(f64 power) const {
  f64 speed = world_.profile.kickBase + std::min(1.0, std::max(0.0, power)) * world_.profile.kickSpeedScale;
  // The Gamebreaker special shot: the charged shot is powered up too.
  if (gamebreakerActive_) speed *= kGamebreakerShotBoost;
  return speed;
}

void WorldEditor::setCurl(f64 curl) {
  // The curl stick is a single-player toy: it would bend one phone's kick and
  // not the other's. It travels in the ledger's buttons later.
  if (netPlay_) return;
  curl_ = std::min(1.0, std::max(-1.0, curl));
}

Vec3 WorldEditor::ballSpin() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return Vec3{0.0, 0.0, 0.0};
  return ball->spin;
}

// The curl stick becomes spin about the vertical axis: positive curl bends
// the ball to the right of the aim. Taking the shot spends the stick.
Vec3 WorldEditor::takeCurlSpin() {
  const Vec3 spin{0.0, -curl_ * kWorldMaxCurl, 0.0};
  curl_ = 0.0;
  return spin;
}

void WorldEditor::shoot(f64 power) {
  SphereBody* ball = physics_.sphere(ballId_);
  charging_ = false;
  if (ball == nullptr) return;
  recordBallTouch(BallTouchKind::HumanShot, kPrimaryCharacter);
  ball->velocity = aimDirection() * shotSpeed(power) + Vec3{0.0, world_.profile.kickUp, 0.0};
  ball->spin = takeCurlSpin();
  ++strokes_;
  power_ = 0.0;
  events_.push_back(GameEvent::Shot);
}

// Pick the team-mate a pass should find: on our side, ahead of the aim
// (within a generous cone) and nearest. 0 when there is nobody to pass to.
u32 WorldEditor::passTarget() const {
  const Vec3 aim = aimDirection();
  u32 best = 0U;
  f64 bestDistance = 0.0;
  for (const u32 id : physics_.characterIds()) {
    if (id == kPrimaryCharacter) continue;
    const CharacterBody* mate = physics_.characterById(id);
    if (mate == nullptr || mate->team != 1U) continue;  // only our own side
    const f64 dx = mate->position.x - playerPos_.x;
    const f64 dz = mate->position.z - playerPos_.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (distance < kMoveEpsilon) continue;
    // Ahead of the aim: at least 45 degrees off is behind us.
    if ((dx / distance) * aim.x + (dz / distance) * aim.z < 0.70710678) continue;
    if (best == 0U || distance < bestDistance) {
      best = id;
      bestDistance = distance;
    }
  }
  return best;
}

bool WorldEditor::pass() {
  // A pass is a sim action with no ticket in the ledger yet; in a networked
  // match the boots on the ball do the passing.
  if (netPlay_ || screen_ != Screen::Play || paused_ || matchOver() || playStopped() || trickActive()) return false;
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return false;
  // Like the walking kick, passing needs the ball within the player's reach.
  // Otherwise pressing P can change a ball on the other side of the pitch.
  const f64 ballX = ball->position.x - playerPos_.x;
  const f64 ballZ = ball->position.z - playerPos_.z;
  const f64 reach = world_.ball.radius + kWorldKickReach;
  if (ballX * ballX + ballZ * ballZ >= reach * reach) return false;
  const u32 target = passTarget();
  if (target == 0U) return false;
  const CharacterBody* mate = physics_.characterById(target);
  if (mate == nullptr) return false;
  const f64 dx = mate->position.x - ball->position.x;
  const f64 dz = mate->position.z - ball->position.z;
  const f64 distance = std::sqrt(dx * dx + dz * dz);
  if (distance < kMoveEpsilon) return false;
  // A ground pass weighted to arrive: friction eats v^2 / (2*a) of range,
  // so aim for the speed that dies just past the receiver's feet.
  // The wet pitch is part of the sum: on a slick surface the ball keeps
  // running, so the same pass needs less weight on it.
  const f64 decel = (ball->friction + ball->rollingFriction) * kGravity * physics_.gripFactor();
  const f64 wanted = std::sqrt(std::max(2.0 * decel * distance * 1.15, 1e-6));
  recordBallTouch(BallTouchKind::HumanPass, kPrimaryCharacter, target);
  ball->velocity = Vec3{dx / distance * wanted, 0.0, dz / distance * wanted};
  ball->spin = takeCurlSpin();
  // The linesman only watches balls the player actually plays.
  humanPassedBall_ = true;
  events_.push_back(GameEvent::Pass);
  queueCharacterAction(kPrimaryCharacter, "pass");
  return true;
}

// --- Skill moves (stage 26) ---

const char* WorldEditor::trickName(Trick trick) {
  switch (trick) {
    case Trick::Nutmeg: return "NUTMEG";
    case Trick::Roulette: return "ROULETTE";
    case Trick::Juggle: return "JUGGLE";
    case Trick::None: break;
  }
  return "";
}

f64 WorldEditor::trickDuration(Trick trick) const {
  switch (trick) {
    case Trick::Nutmeg: return kTrickNutmegTime;
    case Trick::Roulette: return kTrickRouletteTime;
    case Trick::Juggle: return kTrickJuggleTime;
    case Trick::None: break;
  }
  return 0.0;
}

u32 WorldEditor::trickPoints(Trick trick) const {
  switch (trick) {
    case Trick::Nutmeg: return kTrickNutmegPoints;
    case Trick::Roulette: return kTrickRoulettePoints;
    case Trick::Juggle: return kTrickJugglePoints;
    case Trick::None: break;
  }
  return 0U;
}

// Is there an opponent close enough, and in front, to nutmeg? Without one
// there are no legs to put the ball through.
bool WorldEditor::opponentInFront(f64 range) const {
  const Vec3 aim = aimDirection();
  for (const u32 id : physics_.characterIds()) {
    if (id == kPrimaryCharacter) continue;
    const CharacterBody* other = physics_.characterById(id);
    if (other == nullptr || other->team == 1U) continue;  // only the other side
    const f64 dx = other->position.x - playerPos_.x;
    const f64 dz = other->position.z - playerPos_.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (distance < kMoveEpsilon || distance > range) continue;
    // Roughly ahead of us: past 45 degrees off the aim they are beside us,
    // and you cannot nutmeg someone you are not facing.
    if ((dx / distance) * aim.x + (dz / distance) * aim.z < 0.70710678) continue;
    return true;
  }
  return false;
}

bool WorldEditor::startTrick(Trick trick) {
  // Skill moves rewrite the ball mid-flight — single-player flair until the
  // ledger carries them.
  if (netPlay_) {
    trickRefusal_ = TrickRefusal::NetPlay;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  if (trick == Trick::None) return false;
  // A serious fixture has no time for showboating.
  if (!world_.profile.tricks) {
    trickRefusal_ = TrickRefusal::NotPlayable;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  if (!playing() || roundOver()) {
    trickRefusal_ = TrickRefusal::NotPlayable;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  // You cannot start a second trick to escape the first: committing is the
  // whole risk.
  if (trick_ != Trick::None) {
    trickRefusal_ = TrickRefusal::Busy;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) {
    trickRefusal_ = TrickRefusal::NoBall;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  // The ball has to be at your feet — you cannot nutmeg thin air. The reach
  // covers the dribble hold too: while carrying, the ball sits up to
  // (contact + kWorldDribbleHold) ahead of the player, and a tap refused at
  // that distance is a button that "does nothing".
  const f64 dx = ball->position.x - playerPos_.x;
  const f64 dz = ball->position.z - playerPos_.z;
  const f64 reach = world_.ball.radius + kWorldDribbleReach + kWorldDribbleHold;
  if (!dribbling_ && std::sqrt(dx * dx + dz * dz) > reach) {
    trickRefusal_ = TrickRefusal::NoBall;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }
  // A nutmeg needs someone to nutmeg.
  if (trick == Trick::Nutmeg && !opponentInFront(kTrickNutmegRange)) {
    trickRefusal_ = TrickRefusal::NoOpponent;
    trickRefusalTimer_ = kTrickRefusalSeconds;
    return false;
  }

  trickRefusal_ = TrickRefusal::None;
  trick_ = trick;
  trickLength_ = trickDuration(trick);
  trickTimer_ = trickLength_;
  return true;
}

std::string WorldEditor::trickRefusalText() const {
  if (trickRefusalTimer_ <= 0.0) return std::string();
  switch (trickRefusal_) {
    case TrickRefusal::NoBall: return "توپ پایت نیست";
    case TrickRefusal::NoOpponent: return "لایی حریف می‌خواهد — کسی جلو نیست";
    case TrickRefusal::Busy: return "یک حرکت نمایشی در حال اجراست";
    case TrickRefusal::NotPlayable: return "حرکت نمایشی در این بازی روشن نیست";
    case TrickRefusal::NetPlay: return "حرکت نمایشی در بازی آنلاین نیست";
    case TrickRefusal::None: break;
  }
  return std::string();
}

std::string WorldEditor::trickRefusalHudLine() const {
  if (trickRefusalTimer_ <= 0.0) return std::string();
  switch (trickRefusal_) {
    case TrickRefusal::NoBall: return "TRICK: NO BALL AT FEET";
    case TrickRefusal::NoOpponent: return "TRICK: NEED AN OPPONENT";
    case TrickRefusal::Busy: return "TRICK: ALREADY RUNNING";
    case TrickRefusal::NotPlayable: return "TRICKS OFF IN THIS GAME";
    case TrickRefusal::NetPlay: return "TRICKS OFF IN ONLINE PLAY";
    case TrickRefusal::None: break;
  }
  return std::string();
}

f64 WorldEditor::trickProgress() const {
  if (trick_ == Trick::None || trickLength_ <= 0.0) return 0.0;
  const f64 done = (trickLength_ - trickTimer_) / trickLength_;
  return done < 0.0 ? 0.0 : (done > 1.0 ? 1.0 : done);
}

// Runs the clock on the trick and pays out when it finishes. The payoff
// happens at the END: start one and lose the ball, and you get nothing.
void WorldEditor::updateTrick(f64 seconds) {
  trickRefusalTimer_ = std::max(0.0, trickRefusalTimer_ - seconds);
  if (trick_ == Trick::None) return;
  SphereBody* ball = physics_.sphere(ballId_);
  // Losing the ball mid-trick cancels it, with no points. This is the risk.
  if (ball != nullptr) {
    const f64 dx = ball->position.x - playerPos_.x;
    const f64 dz = ball->position.z - playerPos_.z;
    const f64 lost = world_.ball.radius + kWorldDribbleReach + kTrickLoseBall;
    if (std::sqrt(dx * dx + dz * dz) > lost) {
      trick_ = Trick::None;
      trickTimer_ = 0.0;
      trickLength_ = 0.0;
      return;
    }
  }

  trickTimer_ -= seconds;
  if (trickTimer_ > 0.0) return;

  // --- The trick lands ---
  const Trick finished = trick_;
  trick_ = Trick::None;
  trickTimer_ = 0.0;
  trickLength_ = 0.0;

  const Vec3 aim = aimDirection();
  if (ball != nullptr) {
    recordBallTouch(BallTouchKind::HumanTrick, kPrimaryCharacter);
    switch (finished) {
      case Trick::Nutmeg:
        // Knock it through and past them, along the aim, staying on the deck.
        ball->velocity = Vec3{aim.x * kTrickNutmegPush, 0.0, aim.z * kTrickNutmegPush};
        break;
      case Trick::Roulette:
        // Spin away: the player turns and takes the ball with them, so the
        // ball leaves along the NEW facing, gently, still under control.
        aimYaw_ += kTrickRouletteTurn;
        {
          const Vec3 turned = aimDirection();
          const f64 pace = world_.player.speed * kWorldDribbleSpeed;
          ball->velocity = Vec3{turned.x * pace, 0.0, turned.z * pace};
        }
        break;
      case Trick::Juggle:
        // Flick it up and keep it there — pure style, no ground gained.
        ball->velocity = Vec3{ball->velocity.x * 0.5, kTrickJuggleLift, ball->velocity.z * 0.5};
        break;
      case Trick::None: break;
    }
  }
  styleScore_ += trickPoints(finished);
  // Style pours into the Gamebreaker meter too.
  gamebreakerCharge_ = std::min(
      1.0, gamebreakerCharge_ + static_cast<f64>(trickPoints(finished)) / static_cast<f64>(kGamebreakerStyle));
  lastTrick_ = finished;
  events_.push_back(GameEvent::Trick);
  // The announcement, and the nutmeg's panna: «لایی» is the whole point of
  // that move, so landing one is a panna of its own — and its push-through
  // must not be counted a second time by the detector below.
  const CharacterBody* self = physics_.character();
  const u32 selfTeam = self != nullptr ? self->team : 0U;
  if (finished == Trick::Nutmeg && selfTeam != 0U) {
    (selfTeam == 2U ? pannas2_ : pannas1_)++;
    pannaTrickSuppress_ = kPannaTrickSuppress;
    announce(std::string(trickName(finished)) + "! PANNA +1 +" +
             std::to_string(trickPoints(finished)) + " STYLE");
  } else {
    announce(std::string(trickName(finished)) + " +" + std::to_string(trickPoints(finished)) +
             " STYLE");
  }
}

// --- Panna («لایی») ---
//
// The nutmeg above is the planned move; this is the unplanned one — the ball
// squeezed through a defender's stance while an opponent had it. The ball is
// a sphere and the defender a capsule (no gap between legs to model), so the
// honest test is geometric and stateful per defender: the ball enters the
// leg zone (just wider than the collision disc) and comes out the other side
// at least a stance-width away — through, not a graze — on the deck, at
// pace. The defender is beaten by it, so they cannot also be the one who
// played it.
void WorldEditor::updatePanna(f64 seconds) {
  lastTouchAge_ += seconds;
  pannaTrickSuppress_ = std::max(0.0, pannaTrickSuppress_ - seconds);
  for (auto& entry : pannaCooldown_) entry.second = std::max(0.0, entry.second - seconds);
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return;
  const f64 speed =
      std::sqrt(ball->velocity.x * ball->velocity.x + ball->velocity.z * ball->velocity.z);
  const bool live = matchMode() && !matchOver_ && pannaTrickSuppress_ <= 0.0 &&
                    lastToucherTeam_ != 0U && lastTouchAge_ <= 6.0;
  for (const u32 id : physics_.characterIds()) {
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    const f64 dx = ball->position.x - body->position.x;
    const f64 dz = ball->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    const auto inside = pannaEntry_.find(id);
    const bool wasInside = inside != pannaEntry_.end();
    if (distance < kPannaLegReach) {
      // Entering the stance: remember where and how fast, once per entry.
      if (!wasInside) {
        pannaEntry_[id] = ball->position;
        pannaEntrySpeed_[id] = speed;
      }
      continue;
    }
    if (!wasInside) continue;
    // Coming out: was it through the stance, or a graze of its rim?
    const Vec3 entry = inside->second;
    pannaEntry_.erase(inside);
    const f64 entrySpeed = pannaEntrySpeed_[id];
    pannaEntrySpeed_.erase(id);
    if (!live || body->team == lastToucherTeam_) continue;
    const auto cooling = pannaCooldown_.find(id);
    if (cooling != pannaCooldown_.end() && cooling->second > 0.0) continue;
    const f64 chordX = ball->position.x - entry.x;
    const f64 chordZ = ball->position.z - entry.z;
    if (std::sqrt(chordX * chordX + chordZ * chordZ) < kPannaChord) continue;
    if (entrySpeed < kPannaMinSpeed) continue;
    if (ball->position.y - world_.ball.radius > 0.7) continue;  // a lob is not through legs
    // The ball slipped through someone beaten by it — a panna to the side
    // that played it. Style points only bank for the player's side.
    (lastToucherTeam_ == 2U ? pannas2_ : pannas1_)++;
    pannaCooldown_[id] = kPannaCooldown;
    if (lastToucherTeam_ == 1U) {
      styleScore_ += kPannaPoints;
      // A panna fills the Gamebreaker meter like any other style.
      gamebreakerCharge_ = std::min(
          1.0, gamebreakerCharge_ + static_cast<f64>(kPannaPoints) / static_cast<f64>(kGamebreakerStyle));
      announce("PANNA! +1 +" + std::to_string(kPannaPoints) + " STYLE");
    } else {
      announce("PANNA! ANHA +1");
    }
    events_.push_back(GameEvent::Trick);
    return;
  }
}

void WorldEditor::announce(const std::string& text) {
  announceText_ = text;
  announceTimer_ = kHudAnnounceSeconds;
}

std::string WorldEditor::hudAnnounceText() const {
  return announceTimer_ > 0.0 ? announceText_ : std::string();
}

// --- Street tournament («تورنومنت») ---
//
// Four crews, a knockout ladder. The player's crew plays their own fixtures
// for real; the fixtures they cannot play are simulated here as LABELLED
// results — deterministic in the crews and their pairing, so the same
// tournament always plays out the same way, and a knockout cannot draw.
namespace {

const char* const kTournamentCrewNames[kTournamentCrews] = {"MA", "ANHA", "BACHEHA", "KOOCH"};

void simFixture(u32 a, u32 b, u32& goalsA, u32& goalsB) {
  const i32 diff = kTournamentStrength[a] - kTournamentStrength[b];
  const u32 seed = a * 7U + b * 13U;
  i32 ga = 1 + static_cast<i32>(seed % 3U) + diff / 2;
  i32 gb = 1 + static_cast<i32>((seed / 3U) % 3U) - diff / 2;
  ga = std::max(0, std::min(4, ga));
  gb = std::max(0, std::min(4, gb));
  if (ga == gb) {
    if (diff > 0 || (diff == 0 && a < b))
      ++ga;
    else
      ++gb;
  }
  goalsA = static_cast<u32>(ga);
  goalsB = static_cast<u32>(gb);
}

}  // namespace

const char* WorldEditor::tournamentCrewName(u32 crew) {
  return crew < kTournamentCrews ? kTournamentCrewNames[crew] : "";
}

const char* WorldEditor::tournamentRoundName() const {
  if (tournamentMatch_ == 0U) return "SEMI";
  return tournamentThirdPlace_ ? "3RD" : "FINAL";
}

u32 WorldEditor::tournamentOpponent() const {
  if (tournamentMatch_ == 0U) return 1U;  // the semi is always MA - ANHA
  const u32 sfWinner = tournamentSimSemiGoals_[0] > tournamentSimSemiGoals_[1] ? 2U : 3U;
  return tournamentThirdPlace_ ? (sfWinner == 2U ? 3U : 2U) : sfWinner;
}

bool WorldEditor::startTournament() {
  if (!matchMode()) return false;
  tournamentActive_ = true;
  tournamentComplete_ = false;
  tournamentThirdPlace_ = false;
  tournamentScored_ = false;
  tournamentMatch_ = 0U;
  tournamentSemiGoals_[0] = tournamentSemiGoals_[1] = 0U;
  tournamentSimSemiGoals_[0] = tournamentSimSemiGoals_[1] = 0U;
  tournamentMatch1Goals_[0] = tournamentMatch1Goals_[1] = 0U;
  tournamentSimFinalGoals_[0] = tournamentSimFinalGoals_[1] = 0U;
  tournamentChampion_ = kTournamentCrews;
  tournamentSavedAi_ = world_.profile.aiSkill;
  setAiSkill(kTournamentOpponentSkill[tournamentOpponent()]);
  enterPlay();
  return true;
}

bool WorldEditor::tournamentNextMatch() {
  if (!tournamentActive_ || tournamentComplete_) return false;
  if (tournamentMatch_ != 0U || !tournamentScored_) return false;
  tournamentMatch_ = 1U;
  tournamentScored_ = false;
  setAiSkill(kTournamentOpponentSkill[tournamentOpponent()]);
  enterPlay();
  return true;
}

void WorldEditor::endTournament() {
  tournamentActive_ = false;
  tournamentComplete_ = false;
  setAiSkill(tournamentSavedAi_);
}

// Full time: the running match goes in the book. Win the semi and the final
// is yours to play; lose it and the third-place play-off is, with the final
// simulated to name a champion.
void WorldEditor::recordTournamentMatch() {
  tournamentScored_ = true;
  const u32 ours = world_.scoreTeam1;
  const u32 theirs = world_.scoreTeam2;
  if (tournamentMatch_ == 0U) {
    tournamentSemiGoals_[0] = ours;
    tournamentSemiGoals_[1] = theirs;
    simFixture(2U, 3U, tournamentSimSemiGoals_[0], tournamentSimSemiGoals_[1]);
    tournamentThirdPlace_ = ours <= theirs;  // only a win goes through
    return;
  }
  tournamentMatch1Goals_[0] = ours;
  tournamentMatch1Goals_[1] = theirs;
  if (tournamentThirdPlace_) {
    // The player's second fixture was the play-off; the final (ANHA against
    // the other semi's winner) is simulated to name the champion.
    const u32 sfWinner = tournamentSimSemiGoals_[0] > tournamentSimSemiGoals_[1] ? 2U : 3U;
    simFixture(1U, sfWinner, tournamentSimFinalGoals_[0], tournamentSimFinalGoals_[1]);
    tournamentChampion_ =
        tournamentSimFinalGoals_[0] > tournamentSimFinalGoals_[1] ? 1U : sfWinner;
  } else {
    // The player was in the final.
    tournamentChampion_ = ours > theirs ? 0U : tournamentOpponent();
  }
  tournamentComplete_ = true;
  setAiSkill(tournamentSavedAi_);  // the ladder is over; the profile goes back
}

std::vector<std::string> WorldEditor::tournamentHudLines() const {
  std::vector<std::string> lines;
  if (!tournamentActive_) return lines;
  lines.push_back(std::string("TOURNAMENT ") + tournamentRoundName());
  const bool semiBooked = tournamentMatch_ > 0U || tournamentScored_;
  if (semiBooked) {
    lines.push_back("SEMI  MA " + std::to_string(tournamentSemiGoals_[0]) + " - " +
                    std::to_string(tournamentSemiGoals_[1]) + " ANHA");
    lines.push_back("SEMI  BACHEHA " + std::to_string(tournamentSimSemiGoals_[0]) + " - " +
                    std::to_string(tournamentSimSemiGoals_[1]) + " KOOCH (SIM)");
  }
  if (tournamentComplete_) {
    lines.push_back(std::string(tournamentThirdPlace_ ? "3RD   " : "FINAL ") + "MA " +
                    std::to_string(tournamentMatch1Goals_[0]) + " - " +
                    std::to_string(tournamentMatch1Goals_[1]) + " " +
                    tournamentCrewName(tournamentOpponent()));
    if (tournamentThirdPlace_) {
      const u32 sfWinner = tournamentSimSemiGoals_[0] > tournamentSimSemiGoals_[1] ? 2U : 3U;
      lines.push_back("FINAL ANHA " + std::to_string(tournamentSimFinalGoals_[0]) + " - " +
                      std::to_string(tournamentSimFinalGoals_[1]) + " " +
                      tournamentCrewName(sfWinner) + " (SIM)");
    }
    lines.push_back(std::string("CHAMPION: ") + tournamentCrewName(tournamentChampion_));
  } else if (semiBooked) {
    // The fixture still to play: the final, or the third-place play-off —
    // against the crew the other semi (simulated) left waiting.
    const u32 sfWinner = tournamentSimSemiGoals_[0] > tournamentSimSemiGoals_[1] ? 2U : 3U;
    const u32 nextFoe = tournamentThirdPlace_ ? (sfWinner == 2U ? 3U : 2U) : sfWinner;
    lines.push_back(std::string("NEXT  ") + (tournamentThirdPlace_ ? "3RD" : "FINAL") + "  MA vs " +
                    tournamentCrewName(nextFoe));
  }
  return lines;
}

// --- Publishing ---

bool WorldEditor::startPublished(const std::string& path, std::string& error) {
  if (!loadWorld(path, error)) return false;
  playOnly_ = true;
  enterPlay();
  return true;
}

std::string WorldEditor::publish(const std::string& folder, std::string& error) {
  if (!hasWorld_) {
    error = "there is no world to publish";
    return std::string();
  }
  const std::string out = folder.empty() ? std::string("published") : folder;
  // The engine only writes files it was asked to write, and only inside
  // the folder it was given.
  std::error_code failed;
  std::filesystem::create_directories(out, failed);
  if (failed) {
    error = "cannot make the folder '" + out + "'";
    return std::string();
  }

  // The world carries EVERYTHING — scene, rules, panels, blueprints of
  // the objects in it — so a published game is one file plus a runner.
  const std::string worldFile = out + "/game.kimia";
  std::string saveError;
  if (!saveWorld(worldFile, saveError)) {
    error = saveError.empty() ? std::string("could not write the world") : saveError;
    return std::string();
  }

  // A player should not have to know any of the engine's options.
  std::ofstream runner(out + "/play.sh", std::ios::binary);
  if (!runner) {
    error = "cannot write the start script";
    return std::string();
  }
  runner << "#!/usr/bin/env bash\n";
  runner << "# " << world_.name << " — made with KIMIA\n";
  runner << "# Start the game, then open http://127.0.0.1:8080 in a browser.\n";
  runner << "cd \"$(dirname \"$0\")\"\n";
  runner << "exec ./kimia_world --play game.kimia --port \"${1:-8080}\"\n";
  runner.close();

  std::ofstream readme(out + "/README.txt", std::ios::binary);
  if (readme) {
    readme << world_.name << "\n\n";
    readme << "To play:\n";
    readme << "  1. copy the kimia_world program into this folder\n";
    readme << "  2. bash play.sh\n";
    readme << "  3. open http://127.0.0.1:8080\n\n";
    readme << "There is no editor in a published game: it opens straight into play.\n";
  }
  return out;
}

// --- Input ---

bool WorldEditor::setControl(const Control& control) {
  if (control.name.empty()) return false;
  world_.input.set(control);
  return true;
}

bool WorldEditor::removeControl(const std::string& name) { return world_.input.remove(name); }

std::string WorldEditor::actionFromControl(Source source, const std::string& code) const {
  return world_.input.actionFor(source, code);
}

bool WorldEditor::fireControl(const std::string& name) {
  const Control* control = world_.input.find(name);
  if (control == nullptr) return false;
  // A control is an event first: rules listen for it by name, so a button
  // works even before anyone has attached a clip to it.
  hudEvents_.push_back(name);
  // Fire any animation component wired to this control's name, which is
  // how a clip attached to an object in the Dossier responds to it.
  fireTrigger(name);
  if (!control->clip.empty()) {
    // And play the clip the control names directly. The source FBX may be a
    // separate one-clip export; Animator retargets it onto the selected
    // character instead of requiring the character mesh and animation to be
    // in the same file.
    playClip(control->clipFile, control->clip, control->target);
  }
  if (!control->sound.empty()) triggeredSounds_.push_back(control->sound);
  return true;
}

// --- Textures on objects ---

bool WorldEditor::setEntityTexture(const std::string& entityName, const std::string& imagePath) {
  EntityData* target = world_.scene.get(world_.scene.find(entityName));
  if (target == nullptr || imagePath.empty()) return false;
  // Refuse a file that is not an image rather than showing a blank object
  // and leaving the person to wonder why. The saved spelling stays relative
  // to the project asset folder; only the loader receives the resolved path.
  if (assets_.texture(imagePath).empty()) return false;
  target->texture = imagePath;
  return true;
}

bool WorldEditor::clearEntityTexture(const std::string& entityName) {
  EntityData* target = world_.scene.get(world_.scene.find(entityName));
  if (target == nullptr || target->texture.empty()) return false;
  target->texture.clear();
  return true;
}

// --- Particles ---

bool WorldEditor::setEmitter(const Emitter& emitter) {
  if (emitter.name.empty()) return false;
  world_.emitters.set(emitter);
  return true;
}

bool WorldEditor::removeEmitter(const std::string& name) { return world_.emitters.remove(name); }

bool WorldEditor::playEffect(const std::string& name, const Vec3& at) {
  const Emitter* emitter = world_.emitters.find(name);
  if (emitter == nullptr) return false;
  // A rising seed makes each burst scatter differently, while a single
  // burst stays repeatable for a given seed.
  particles_.burst(*emitter, at, effectSeed_++);
  return true;
}

// --- The game's own interface ---

bool WorldEditor::setPanel(const Panel& panel) {
  if (panel.name.empty()) return false;
  world_.hud.set(panel);
  return true;
}

bool WorldEditor::removePanel(const std::string& name) { return world_.hud.remove(name); }

std::string WorldEditor::pressHudAt(i32 imageWidth, i32 imageHeight, f64 pixelX, f64 pixelY) {
  const std::string name = buttonAt(world_.hud, imageWidth, imageHeight, pixelX, pixelY);
  if (name.empty()) return name;
  const Panel* panel = world_.hud.find(name);
  // A button with no event still counts as pressed — it swallows the tap
  // rather than letting it fall through and select whatever is behind it.
  if (panel != nullptr && !panel->event.empty()) hudEvents_.push_back(panel->event);
  return name;
}

// --- Blueprints and stages ---

bool WorldEditor::keepBlueprint(const std::string& entityName, const std::string& blueprintName) {
  const EntityData* source = entity(entityName);
  if (source == nullptr || blueprintName.empty()) return false;
  library_.keep(blueprintName, *source);
  return true;
}

bool WorldEditor::forgetBlueprint(const std::string& blueprintName) { return library_.forget(blueprintName); }

std::string WorldEditor::stampBlueprint(const std::string& blueprintName, const Vec3& at) {
  const std::string name = library_.stamp(blueprintName, world_.scene, at);
  if (name.empty()) return name;
  if (!syncEntityPhysics(world_.scene.find(name))) {
    rebuildPhysics();  // a stamped object is solid straight away
  }
  refreshManaged();
  return name;
}

std::vector<std::string> WorldEditor::blueprintNames() const {
  std::vector<std::string> names;
  names.reserve(library_.blueprints.size());
  for (const Blueprint& blueprint : library_.blueprints) names.push_back(blueprint.name);
  return names;
}

std::vector<std::string> WorldEditor::stageNames() const {
  // The stage being edited lives in world_.scene, not in the library, so
  // it is listed here rather than being absent from its own project.
  std::vector<std::string> names;
  names.push_back(currentStage_);
  for (const Stage& stage : library_.stages) {
    if (stage.name != currentStage_) names.push_back(stage.name);
  }
  return names;
}

bool WorldEditor::addStage(const std::string& name) {
  if (name.empty() || name == currentStage_) return false;
  if (library_.findStage(name) != nullptr) return false;
  Stage stage;
  stage.name = name;
  // A new stage starts as an empty room with a floor, the same as a new
  // world does — an editor should never open on nothing at all.
  WorldData scratch;
  scratch.profile = world_.profile;
  buildEmptyWorldScene(scratch);
  stage.scene = std::move(scratch.scene);
  library_.stages.push_back(std::move(stage));
  return true;
}

bool WorldEditor::goToStage(const std::string& name) {
  if (name == currentStage_) return true;
  Stage* target = library_.findStage(name);
  if (target == nullptr) return false;

  // Stash the scene being edited before bringing the other one in, or
  // switching away would throw the work away.
  Stage* here = library_.findStage(currentStage_);
  if (here == nullptr) {
    Stage saved;
    saved.name = currentStage_;
    saved.scene = world_.scene.clone();
    library_.stages.push_back(std::move(saved));
    target = library_.findStage(name);  // the vector may have moved
    if (target == nullptr) return false;
  } else {
    here->scene = world_.scene.clone();
  }

  sceneHistory_.clear();
  world_.scene = target->scene.clone();
  currentStage_ = name;
  selected_.clear();
  rebuildPhysics();
  refreshManaged();
  return true;
}

bool WorldEditor::removeStage(const std::string& name) {
  // The stage you are standing on cannot be deleted: there would be
  // nothing to show.
  if (name == currentStage_) return false;
  for (usize i = 0; i < library_.stages.size(); ++i) {
    if (library_.stages[i].name != name) continue;
    library_.stages.erase(library_.stages.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
  }
  return false;
}

// --- The live viewport ---

std::string WorldEditor::pickEntityAt(f64 pixelX, f64 pixelY) const {
  const pick::Hit hit = pick::pickAt(viewport_, pick::targetsFromScene(world_.scene), pixelX, pixelY);
  return hit.hit ? hit.name : std::string();
}

bool WorldEditor::dragEntity(const std::string& name, f64 fromX, f64 fromY, f64 toX, f64 toY, f64 grid) {
  if (!isFinite(fromX) || !isFinite(fromY) || !isFinite(toX) || !isFinite(toY) || !isFinite(grid)) {
    return false;  // see setEntityTransform
  }
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  Vec3 delta;
  // Drag along the plane at the OBJECT'S OWN height, so something on a
  // table slides across the table rather than jumping to the floor.
  if (!pick::dragDelta(viewport_, fromX, fromY, toX, toY, target->transform.position.y, delta)) {
    return false;
  }
  target->transform.position = pick::snapTo(target->transform.position + delta, grid);
  const EntityHandle handle = world_.scene.find(name);
  if (handle != kNullEntity && !syncEntityPhysics(handle)) {
    rebuildPhysics();  // an editor shows the result now, not after a reload
  }
  return true;
}

// --- Visual logic: the rules that make a scene into a game ---

usize WorldEditor::addRule(const Rule& rule) {
  world_.logic.rules.push_back(rule);
  return world_.logic.rules.size() - 1U;
}

bool WorldEditor::replaceRule(usize index, const Rule& rule) {
  if (index >= world_.logic.rules.size()) return false;
  world_.logic.rules[index] = rule;
  return true;
}

bool WorldEditor::removeRule(usize index) {
  if (index >= world_.logic.rules.size()) return false;
  world_.logic.rules.erase(world_.logic.rules.begin() + static_cast<std::ptrdiff_t>(index));
  return true;
}

bool WorldEditor::enableRule(usize index, bool enabled) {
  if (index >= world_.logic.rules.size()) return false;
  world_.logic.rules[index].enabled = enabled;
  return true;
}

bool WorldEditor::moveRule(usize index, bool up) {
  if (index >= world_.logic.rules.size()) return false;
  if (up && index == 0U) return false;
  if (!up && index + 1U >= world_.logic.rules.size()) return false;
  const usize other = up ? index - 1U : index + 1U;
  const Rule swapped = world_.logic.rules[index];
  world_.logic.rules[index] = world_.logic.rules[other];
  world_.logic.rules[other] = swapped;
  return true;
}

void WorldEditor::setVariable(const std::string& name, f64 value) { world_.logic.setNumber(name, value); }

void WorldEditor::setVariableText(const std::string& name, const std::string& text) {
  world_.logic.setText(name, text);
}

bool WorldEditor::removeVariable(const std::string& name) {
  for (usize i = 0; i < world_.logic.variables.size(); ++i) {
    if (world_.logic.variables[i].name != name) continue;
    world_.logic.variables.erase(world_.logic.variables.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
  }
  return false;
}

void WorldEditor::setLogicKeys(const std::vector<std::string>& pressed,
                               const std::vector<std::string>& held) {
  logicKeysPressed_ = pressed;
  logicKeysHeld_ = held;
}

void WorldEditor::runLogic(f64 seconds) {
  if (world_.logic.rules.empty()) { logicEventCursor_ = events_.size(); return; }

  LogicInput input;
  input.seconds = seconds;
  input.keysPressed = logicKeysPressed_;
  input.keysHeld = logicKeysHeld_;

  // Built-in game events are logic events too, so a rule can listen for
  // "goal" without the engine knowing that rule exists.
  for (usize i = logicEventCursor_; i < events_.size(); ++i)
    input.events.push_back(eventTriggerName(events_[i]));
  logicEventCursor_ = events_.size();
  // So are HUD button presses: tapping a button the user drew is exactly
  // as good a trigger as pressing a key.
  for (const std::string& pressed : hudEvents_) input.events.push_back(pressed);
  hudEvents_.clear();

  // Which characters are standing inside which entity's area. The radius
  // is the rule's own `number`, so "near the goal" is the user's call.
  for (const Rule& rule : world_.logic.rules) {
    if (rule.trigger != Trigger::AreaEnter && rule.trigger != Trigger::AreaExit) continue;
    const EntityData* area = entity(rule.other);
    if (area == nullptr) continue;
    const f64 radius = rule.number > 0.0 ? rule.number : 1.0;
    const Vec3 centre = area->transform.position;
    const EntityData* who = entity(rule.subject);
    // "Player" means the character the person is driving, not a scene
    // entity that happens to share the name.
    const Vec3 at = rule.subject == "Player"
                        ? playerPos_
                        : (who != nullptr ? who->transform.position : Vec3{1e9, 1e9, 1e9});
    const f64 dx = at.x - centre.x;
    const f64 dz = at.z - centre.z;
    if (std::sqrt(dx * dx + dz * dz) <= radius) {
      input.areaPairs.push_back(rule.subject + "|" + rule.other);
    }
  }

  std::vector<Effect> effects;
  logicRuntime_.step(world_.logic, input, effects);
  // "Pressed" lasts one frame. Held keys persist until the app says
  // otherwise, so they are left alone.
  logicKeysPressed_.clear();

  // Carry out what the rules decided. The runtime never touches the world
  // itself, so everything the engine does is in one place.
  for (const Effect& effect : effects) {
    switch (effect.act) {
      case Act::Move: {
        EntityData* target = world_.scene.get(world_.scene.find(effect.target));
        if (target != nullptr) {
          // A nudge per second, so a rule reads in units a person expects.
          target->transform.position += effect.amount * seconds;
        } else if (effect.target == "Player") {
          setPlayerPosition(playerPos_ + effect.amount * seconds);
        }
        break;
      }
      case Act::MoveTo: {
        EntityData* target = world_.scene.get(world_.scene.find(effect.target));
        if (target != nullptr) {
          target->transform.position = effect.amount;
        } else if (effect.target == "Player") {
          setPlayerPosition(effect.amount);
        }
        break;
      }
      case Act::Rotate: {
        EntityData* target = world_.scene.get(world_.scene.find(effect.target));
        if (target != nullptr) {
          const f64 radians = effect.number * seconds * 3.14159265358979323846 / 180.0;
          target->transform.rotation =
              target->transform.rotation * Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, radians);
        }
        break;
      }
      case Act::Spawn: {
        const EntityData* source = entity(effect.target);
        if (source != nullptr) {
          EntityData copy = *source;
          // A unique name, so spawning twice gives two things.
          u32 index = 1U;
          std::string name = source->name + "_" + std::to_string(index);
          while (world_.scene.find(name) != kNullEntity) {
            ++index;
            name = source->name + "_" + std::to_string(index);
          }
          copy.name = name;
          copy.transform.position = effect.amount;
          if (!syncEntityPhysics(world_.scene.create(copy))) rebuildPhysics();
        }
        break;
      }
      case Act::Destroy: deleteEntity(effect.target); break;
      case Act::PlaySound: triggeredSounds_.push_back(effect.text); break;
      case Act::PlayAnimation: fireTrigger(effect.text); break;
      case Act::ShowMessage: logicMessage_ = effect.text; break;
      case Act::Effect_: {
        // At the named object if there is one, otherwise at the spot the
        // rule gave — so "explode at the barrel" and "explode here" both
        // read naturally.
        const EntityData* where = entity(effect.target);
        playEffect(effect.text, where != nullptr ? where->transform.position : effect.amount);
        break;
      }
      case Act::GoToScene:
        // A rule can send the player from a menu to a level, which is
        // what makes several stages worth having.
        goToStage(effect.text);
        break;
      default: break;  // variables and events are the runtime's own business
    }
  }
}

// --- Components, tags and triggers (stage 31) ---
//
// This is the layer the editor talks to. Everything is addressed by entity
// NAME so a user interface can stay stringly-typed and never needs to know
// about handles, physics ids or the scene's internals.

std::vector<std::string> WorldEditor::entityNames() const {
  std::vector<std::string> names;
  world_.scene.forEach([&names](EntityHandle, const EntityData& entity) { names.push_back(entity.name); });
  return names;
}

std::vector<std::string> WorldEditor::entitiesWithTag(const std::string& tag) const {
  std::vector<std::string> names;
  if (tag.empty()) return names;
  world_.scene.forEach([&names, &tag](EntityHandle, const EntityData& entity) {
    if (entity.hasTag(tag)) names.push_back(entity.name);
  });
  return names;
}

std::vector<std::string> WorldEditor::allTags() const {
  std::vector<std::string> tags;
  world_.scene.forEach([&tags](EntityHandle, const EntityData& entity) {
    for (const std::string& tag : entity.tags) {
      bool seen = false;
      for (const std::string& known : tags) {
        if (known == tag) seen = true;
      }
      if (!seen) tags.push_back(tag);
    }
  });
  std::sort(tags.begin(), tags.end());
  return tags;
}

const EntityData* WorldEditor::entity(const std::string& name) const {
  return world_.scene.get(world_.scene.find(name));
}

bool WorldEditor::setEntityTransform(const std::string& name, const Vec3& position, const Vec3& scale) {
  // A NaN or an infinity is refused at the door, not stored: a position that
  // is not a number poisons every physics step that touches it, shows up as
  // an object that vanished, and is written to the file as "nan", which the
  // loader then drops. The editor says no; the object stays where it was.
  if (!isFinite(position) || !isFinite(scale)) return false;
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  const EntityHandle handle = world_.scene.find(name);
  target->transform.position = position;
  target->transform.scale = scale;
  if (!syncEntityPhysics(handle)) {
    // an editor shows you the result, it does not ask you to restart
    rebuildPhysics();
  }
  return true;
}

bool WorldEditor::setEntityMaterial(const std::string& name, f64 roughness, f64 metallic) {
  if (!std::isfinite(roughness) || !std::isfinite(metallic) || roughness < 0 || roughness > 1 ||
      metallic < 0 || metallic > 1) return false;
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->roughness = roughness;
  target->metallic = metallic;
  return true;
}

bool WorldEditor::setEntityColor(const std::string& name, const Vec3& color) {
  if (!isFinite(color)) return false;  // same door as setEntityTransform
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->color = color;
  return true;
}

bool WorldEditor::addEntityTag(const std::string& name, const std::string& tag) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || tag.empty()) return false;
  target->addTag(tag);
  return true;
}

bool WorldEditor::removeEntityTag(const std::string& name, const std::string& tag) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  return target->removeTag(tag);
}

bool WorldEditor::setEntityBody(const std::string& name, const BodyComponent& body) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || !std::isfinite(body.density) || body.density < 0.0 || body.density > 1000000.0)
    return false;
  const EntityHandle handle = world_.scene.find(name);
  target->body = body;
  if (!syncEntityPhysics(handle)) rebuildPhysics();  // solid immediately, not after a reload
  return true;
}

bool WorldEditor::clearEntityBody(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || !target->body.has_value()) return false;
  const EntityHandle handle = world_.scene.find(name);
  target->body.reset();
  if (!syncEntityPhysics(handle)) rebuildPhysics();
  return true;
}

bool WorldEditor::addEntityAnimation(const std::string& name, const AnimationComponent& clip) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || clip.clip.empty()) return false;
  target->animations.push_back(clip);
  return true;
}

bool WorldEditor::addEntitySound(const std::string& name, const SoundComponent& sound) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || sound.sound.empty()) return false;
  target->sounds.push_back(sound);
  return true;
}

bool WorldEditor::addEntityDialogue(const std::string& name, const DialogueComponent& line) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || line.line.empty()) return false;
  target->dialogue.push_back(line);
  return true;
}

std::vector<DialogueComponent> WorldEditor::entityDialogue(const std::string& name) const {
  const EntityData* target = world_.scene.get(world_.scene.find(name));
  return target != nullptr ? target->dialogue : std::vector<DialogueComponent>();
}

bool WorldEditor::clearEntityDialogue(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || target->dialogue.empty()) return false;
  target->dialogue.clear();
  return true;
}

bool WorldEditor::setEntityMotor(const std::string& name, const CharacterMotorComponent& motorValue) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->motor = motorValue;
  // Attaching a motor to the driven entity also makes its top speed the
  // world's pace: kick strength, dribbling and the opponents' closing speed
  // are all tuned against that one number, and a player who walked at half of
  // it while everyone else moved at the old pace would be playing a different
  // game than the one the world was built for. Editing the motor from here on
  // (inspector, the کند/معمولی/تند menu) keeps the two in step.
  if (target->name == "Player") {
    world_.player.speed = motorValue.maxSpeed;
  }
  return true;
}

bool WorldEditor::clearEntityMotor(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || !target->motor.has_value()) return false;
  // Back to the world's own pace: the number the motor had been overriding.
  target->motor.reset();
  return true;
}

const CharacterMotorComponent* WorldEditor::characterMotor(const std::string& name) const {
  const EntityData* target = world_.scene.get(world_.scene.find(name));
  return target != nullptr && target->motor.has_value() ? &(*target->motor) : nullptr;
}

bool WorldEditor::setEntityCameraTarget(const std::string& name, const CameraTargetComponent& targetValue) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->cameraTarget = targetValue;
  return true;
}

bool WorldEditor::clearEntityCameraTarget(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || !target->cameraTarget.has_value()) return false;
  target->cameraTarget.reset();
  return true;
}

bool WorldEditor::setEntityBone(const std::string& name, const RigBone& bone) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr || bone.name.empty()) return false;
  for (RigBone& existing : target->rig) {
    if (existing.name != bone.name) continue;
    existing = bone;  // moving a bone is a replace, not a second bone
    authorRigCache_.erase("@entity-rig:" + name);
    return true;
  }
  target->rig.push_back(bone);
  authorRigCache_.erase("@entity-rig:" + name);
  return true;
}

bool WorldEditor::removeEntityBone(const std::string& name, const std::string& bone) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  for (usize i = 0; i < target->rig.size(); ++i) {
    if (target->rig[i].name != bone) continue;
    // Anything parented to it becomes a root rather than vanishing.
    for (RigBone& child : target->rig) {
      if (child.parent == bone) child.parent.clear();
    }
    target->rig.erase(target->rig.begin() + static_cast<std::ptrdiff_t>(i));
    authorRigCache_.erase("@entity-rig:" + name);
    return true;
  }
  return false;
}

bool WorldEditor::clearEntityRig(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->rig.clear();
  authorRigCache_.erase("@entity-rig:" + name);
  return true;
}

bool WorldEditor::fitDefaultRig(const std::string& name, f64 height) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  if (height <= 0.0) height = 1.7;
  // Build the engine's figure, then write it out as editable bones. The
  // point is to give the user something real to drag, not to hide it.
  const Skeleton figure = makeFigureRig(height);
  std::vector<Transform3D> pose;
  poseFigure(figure, FigureMotion{}, pose);
  std::vector<FigureLimb> limbs;
  figureLimbs(figure, pose, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);

  // Same order as figureLimbs builds them.
  static const char* kNames[] = {"Torso",   "Neck",     "LeftArm",  "LeftHand",  "RightArm", "RightHand",
                                 "LeftLeg", "LeftFoot", "RightLeg", "RightFoot", "Head"};
  static const char* kParents[] = {"", "Torso",   "Torso", "LeftArm",  "Torso", "RightArm",
                                   "", "LeftLeg", "",      "RightLeg", "Neck"};
  // Arms swing against the legs, the body does not swing at all.
  static const f64 kSwing[] = {0.0, 0.0, -0.8, -0.8, 0.8, 0.8, 1.0, 0.9, -1.0, -0.9, 0.0};

  target->rig.clear();
  for (usize i = 0; i < limbs.size() && i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
    RigBone bone;
    bone.name = kNames[i];
    bone.parent = kParents[i];
    bone.from = limbs[i].from;
    bone.to = limbs[i].to;
    bone.thickness = limbs[i].thickness;
    bone.swing = kSwing[i];
    target->rig.push_back(bone);
  }
  authorRigCache_.erase("@entity-rig:" + name);
  return true;
}

bool WorldEditor::clearEntityAnimations(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->animations.clear();
  return true;
}

bool WorldEditor::clearEntitySounds(const std::string& name) {
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  target->sounds.clear();
  return true;
}

std::string WorldEditor::importModel(const std::string& file, f64 size, std::string& error) {
  if (!hasWorld_) {
    error = "no world open";
    return std::string();
  }
  if (file.empty()) {
    error = "no file given";
    return std::string();
  }
  // One parse, through the manager: the imported entity and every frame that
  // draws it then share the same copy of the model.
  const assets::MeshAsset* loadedAsset = assets_.meshAsset(file);
  // A bare rig (an animation-only FBX) has no mesh to load, but its live
  // stick figure still gives the world something to show and to play.
  const assets::SkinnedAsset* riggedAsset = nullptr;
  if (loadedAsset == nullptr) {
    const assets::SkinnedAsset* candidate = assets_.skinned(file);
    if (candidate != nullptr && !candidate->skinned.skeleton.isEmpty() &&
        candidate->skinned.bindMesh.positions.empty()) {
      riggedAsset = candidate;
    }
  }
  if (loadedAsset == nullptr && riggedAsset == nullptr) {
    error = assets_.lastError();
    return std::string();
  }
  const assets::SkinnedAsset rig = riggedAsset != nullptr ? *riggedAsset : assets::SkinnedAsset{};

  EntityData model;
  // A unique name, so importing the same file twice gives two objects.
  u32 index = 1U;
  std::string name = "Model_1";
  while (world_.scene.find(name) != kNullEntity) {
    ++index;
    name = "Model_" + std::to_string(index);
  }
  model.name = name;
  model.meshFile = file;
  model.mesh = MeshKind::Cube;  // fallback shape while the mesh loads
  model.transform.position = Vec3{0.0, 0.0, 0.0};

  // Fit the model's largest dimension to the requested size, so any file
  // becomes a prop of a predictable size whatever units it was authored in.
  // A bare rig measures its rest-pose joints instead of mesh vertices.
  const bool skeletonOnly = riggedAsset != nullptr;
  const std::vector<Vec3> rigJoints =
      skeletonOnly ? restJointPositions(rig.skinned.skeleton) : std::vector<Vec3>();
  const std::vector<Vec3>& fitPoints = skeletonOnly ? rigJoints : loadedAsset->mesh.positions;
  if (!fitPoints.empty()) {
    Vec3 lo = fitPoints[0];
    Vec3 hi = fitPoints[0];
    for (const Vec3& point : fitPoints) {
      lo.x = std::min(lo.x, point.x);
      lo.y = std::min(lo.y, point.y);
      lo.z = std::min(lo.z, point.z);
      hi.x = std::max(hi.x, point.x);
      hi.y = std::max(hi.y, point.y);
      hi.z = std::max(hi.z, point.z);
    }
    const f64 largest = std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z));
    if (largest > 1e-6 && size > 0.0) {
      const f64 fit = size / largest;
      model.transform.scale = Vec3{fit, fit, fit};
    }
  }
  if (!syncEntityPhysics(world_.scene.create(model))) rebuildPhysics();
  return name;
}

bool WorldEditor::autoConfigureCharacterModel(const std::string& targetName, const std::string& modelFile,
                                                    const std::vector<AnimationComponent>& animations,
                                                    std::string& error) {
  constexpr f64 kTargetCharacterHeight = 1.65;
  if (!hasWorld_ || targetName.empty() || modelFile.empty()) {
    error = "choose a world, target entity, and model file";
    return false;
  }
  if (playing()) {
    error = "stop the match before configuring a character";
    return false;
  }
  if (animations.empty() || animations.size() > 16U) {
    error = "no usable animation set was proposed";
    return false;
  }
  EntityData* target = world_.scene.get(world_.scene.find(targetName));
  if (target == nullptr) {
    error = "the target entity does not exist";
    return false;
  }
  const assets::SkinnedAsset* model = assets_.skinned(modelFile);
  if (model == nullptr || !model->hasSkeleton() || !model->skinned.isValid()) {
    error = "the chosen model is not a valid skinned character";
    return false;
  }

  f64 minY = model->skinned.bindMesh.positions.front().y;
  f64 maxY = minY;
  for (const Vec3& point : model->skinned.bindMesh.positions) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
      error = "the model has a non-finite vertex position";
      return false;
    }
    minY = std::min(minY, point.y);
    maxY = std::max(maxY, point.y);
  }
  const f64 sourceHeight = maxY - minY;
  if (!(sourceHeight > 1e-5) || !std::isfinite(sourceHeight)) {
    error = "the model has no measurable height";
    return false;
  }
  const f64 fit = kTargetCharacterHeight / sourceHeight;
  if (!std::isfinite(fit) || fit < 1e-5 || fit > 1e4) {
    error = "the model scale is outside the safe range";
    return false;
  }

  bool hasIdle = false;
  bool hasLocomotion = false;
  std::vector<std::string> triggers;
  for (const AnimationComponent& binding : animations) {
    if (binding.trigger.empty() || binding.clip.empty() || binding.clipFile.empty() ||
        !std::isfinite(binding.speed) || binding.speed < 0.01 || binding.speed > 4.0) {
      error = "an animation suggestion has invalid fields";
      return false;
    }
    if (std::find(triggers.begin(), triggers.end(), binding.trigger) != triggers.end()) {
      error = "the animation suggestions contain a duplicate trigger";
      return false;
    }
    triggers.push_back(binding.trigger);
    hasIdle = hasIdle || binding.trigger == "idle";
    hasLocomotion = hasLocomotion || binding.trigger == "walk" || binding.trigger == "run";

    const assets::SkinnedAsset* source = assets_.skinned(binding.clipFile);
    if (source == nullptr || !Animator::retargetable(source->skinned.skeleton, model->skinned.skeleton)) {
      error = "animation '" + binding.clip + "' cannot be retargeted onto this model";
      return false;
    }
    const bool foundClip = std::any_of(source->clips.begin(), source->clips.end(),
                                       [&binding](const AnimationClip& clip) {
                                         return clip.name == binding.clip;
                                       });
    if (!foundClip) {
      error = "animation clip '" + binding.clip + "' was not found in " + binding.clipFile;
      return false;
    }
  }
  if (!hasIdle || !hasLocomotion) {
    error = "a playable character needs compatible idle and walk/run clips";
    return false;
  }

  ModelSetupUndoState undo;
  undo.target = targetName;
  undo.previousFile = target->meshFile;
  undo.configuredFile = modelFile;
  undo.previousScale = target->transform.scale;
  undo.configuredScale = Vec3{fit, fit, fit};
  undo.previousAnimations = target->animations;
  undo.configuredAnimations = animations;
  target->meshFile = modelFile;
  target->transform.scale = undo.configuredScale;
  target->animations = animations;
  modelSetupUndo_ = std::move(undo);
  if (!syncEntityPhysics(world_.scene.find(targetName))) rebuildPhysics();
  error.clear();
  return true;
}

bool WorldEditor::undoAutoModelSetup() {
  if (!modelSetupUndo_.has_value()) return false;
  const ModelSetupUndoState& undo = *modelSetupUndo_;
  EntityData* target = world_.scene.get(world_.scene.find(undo.target));
  if (target == nullptr || target->meshFile != undo.configuredFile ||
      std::abs(target->transform.scale.x - undo.configuredScale.x) > 1e-12 ||
      std::abs(target->transform.scale.y - undo.configuredScale.y) > 1e-12 ||
      std::abs(target->transform.scale.z - undo.configuredScale.z) > 1e-12 ||
      target->animations.size() != undo.configuredAnimations.size()) {
    return false;  // the user has edited the result; do not stomp their work
  }
  for (usize i = 0; i < target->animations.size(); ++i) {
    const AnimationComponent& current = target->animations[i];
    const AnimationComponent& configured = undo.configuredAnimations[i];
    if (current.clip != configured.clip || current.trigger != configured.trigger ||
        current.loop != configured.loop || current.speed != configured.speed ||
        current.clipFile != configured.clipFile) {
      return false;
    }
  }
  target->meshFile = undo.previousFile;
  target->transform.scale = undo.previousScale;
  target->animations = undo.previousAnimations;
  modelSetupUndo_.reset();
  if (!syncEntityPhysics(world_.scene.find(undo.target))) rebuildPhysics();
  return true;
}

bool WorldEditor::deleteEntity(const std::string& name) {
  const EntityHandle handle = world_.scene.find(name);
  if (handle == kNullEntity) return false;
  world_.scene.destroy(handle);
  if (!syncEntityPhysics(handle)) rebuildPhysics();
  refreshManaged();
  return true;
}

bool WorldEditor::rotateEntity(const std::string& name, f64 dyaw, f64 dpitch) {
  if (!isFinite(dyaw) || !isFinite(dpitch)) return false;  // see setEntityTransform
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  // Turntable yaw about the world Y, tilt about the model's own X — the
  // two drags of the rotate tool. Colliders stay axis-aligned boxes, but
  // rebuildPhysics bakes the new rotation into their extents (stage 49),
  // exactly like a scale edit — the editor shows the result at once.
  const Quat yaw = Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, dyaw);
  const Quat pitch = Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, dpitch);
  const EntityHandle handle = world_.scene.find(name);
  target->transform.rotation = (yaw * target->transform.rotation * pitch).normalized();
  if (!syncEntityPhysics(handle)) rebuildPhysics();
  return true;
}

bool WorldEditor::scaleEntity(const std::string& name, f64 factor) {
  if (!(factor > 0.0) || !isFinite(factor)) return false;  // NaN fails the first test, inf the second
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  if (objectKindForName(target->name) == ObjectKind::Hole) return false;  // cups have one size
  const Vec3& s = target->transform.scale;
  // Same bounds as the Inspector's own scale nudge.
  const EntityHandle handle = world_.scene.find(name);
  target->transform.scale =
      Vec3{clamp(s.x * factor, 0.1, 10.0), clamp(s.y * factor, 0.1, 10.0), clamp(s.z * factor, 0.1, 10.0)};
  if (!syncEntityPhysics(handle)) rebuildPhysics();
  return true;
}

bool WorldEditor::setEntityRotation(const std::string& name, const Quat& rotation) {
  if (!isFinite(rotation)) return false;  // see setEntityTransform
  EntityData* target = world_.scene.get(world_.scene.find(name));
  if (target == nullptr) return false;
  const EntityHandle handle = world_.scene.find(name);
  target->transform.rotation = rotation.normalized();
  if (!syncEntityPhysics(handle)) {
    rebuildPhysics();  // baked extents follow the rotation, like scale edits
  }
  return true;
}

Vec3 WorldEditor::entityEulerDegrees(const std::string& name) const {
  const EntityData* target = entity(name);
  if (target == nullptr) return Vec3{0.0, 0.0, 0.0};
  const Vec3 euler = eulerFromQuat(target->transform.rotation);
  return Vec3{degrees(euler.x), degrees(euler.y), degrees(euler.z)};
}

bool WorldEditor::setEntityEulerDegrees(const std::string& name, const Vec3& degreesValue) {
  // Checked here as well as in setEntityRotation: sin(inf) is NaN, so an
  // infinite angle would otherwise be refused one step later for a reason
  // the caller cannot see.
  if (!isFinite(degreesValue)) return false;
  return setEntityRotation(
      name, quatFromEuler(radians(degreesValue.x), radians(degreesValue.y), radians(degreesValue.z)));
}

std::string WorldEditor::trickHudText() const {
  if (!world_.profile.tricks) return std::string();
  // A trick in progress is the more urgent thing to show. The banked style
  // and panna live on the scoreboard line now, not here.
  if (trick_ != Trick::None) return std::string(trickName(trick_)) + "!";
  return std::string();
}

// Hole capture: within kWorldHoleCapture of a cup centre (horizontally) and
// slower than kWorldHoleCaptureSpeed — a fast ball rolls over the cup. The
// ball is parked in the cup so the render shows it there.
bool WorldEditor::captureHole(const Vec3& position, f64 speed) {
  if (speed >= kWorldHoleCaptureSpeed) return false;
  // Only the cup being played captures: the others are just marks on the
  // course until their turn comes (a ball rolling over Hole_2 while playing
  // Hole_1 keeps rolling).
  const EntityData* hole = world_.scene.get(world_.scene.find(currentHoleName()));
  if (hole == nullptr) return false;
  const f64 dx = position.x - hole->transform.position.x;
  const f64 dz = position.z - hole->transform.position.z;
  if (std::sqrt(dx * dx + dz * dz) >= kWorldHoleCapture) return false;
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball != nullptr) {
    ball->position = Vec3{hole->transform.position.x, world_.ball.radius, hole->transform.position.z};
    ball->velocity = Vec3{0.0, 0.0, 0.0};
  }
  return true;
}

// --- The course: cups in name order ---

std::vector<std::string> WorldEditor::sortedHoleNames() const {
  std::vector<std::pair<u32, std::string>> cups;
  world_.scene.forEach([&cups](EntityHandle, const EntityData& entity) {
    if (objectKindForName(entity.name) != ObjectKind::Hole) return;
    u32 number = 0U;
    for (usize i = 5U; i < entity.name.size(); ++i) {  // after "Hole_"
      const char c = entity.name[i];
      if (c < '0' || c > '9') {
        number = 0U;
        break;
      }
      number = number * 10U + static_cast<u32>(c - '0');
    }
    cups.emplace_back(number, entity.name);
  });
  std::sort(cups.begin(), cups.end());
  std::vector<std::string> names;
  names.reserve(cups.size());
  for (const auto& cup : cups) names.push_back(cup.second);
  return names;
}

std::string WorldEditor::currentHoleName() const {
  const std::vector<std::string> cups = sortedHoleNames();
  return currentHole_ < cups.size() ? cups[currentHole_] : std::string{};
}

void WorldEditor::startRound() {
  currentHole_ = 0U;
  scorecard_.clear();
  bestIsNew_ = false;  // the new round has not beaten anything yet
}

// --- Wind ---

Vec3 WorldEditor::windVector() const {
  if (!windActive()) return Vec3{0.0, 0.0, 0.0};
  return Vec3{-std::sin(world_.profile.windDirection), 0.0, -std::cos(world_.profile.windDirection)};
}

// Rain wets the pitch by itself, but a profile can also start it wet (a
// pitch soaked before kick-off) — so the slickness is whichever is greater.
f64 WorldEditor::pitchWetness() const {
  const f64 fromRain = world_.profile.rain;
  const f64 fromProfile = world_.profile.wetness;
  return fromRain > fromProfile ? fromRain : fromProfile;
}

bool WorldEditor::raining() const { return world_.profile.rain > 0.0; }

// Night is before sunrise or after sunset. The hours are deliberately plain
// numbers rather than a solar model: this is a game, not an almanac. The rule
// itself lives in kimia/Sky.h, because the offline renderer has to agree with
// this editor about what "night" means (see that header).
bool WorldEditor::night() const { return isNightAt(world_.profile.hour); }

// How high the sun sits, -1 (deep night) .. 1 (noon). It follows a simple
// cosine over the day so dawn and dusk are gentle rather than a switch.
f64 WorldEditor::sunHeight() const { return sunHeightAt(world_.profile.hour); }

// Daylight, 0 (pitch dark) .. 1 (full noon sun). Floodlights mean a night
// match is never truly black, so it floors at kWorldNightLight. The rain
// attenuation is the shared one, so a still renders as dim as the pitch plays.
f64 WorldEditor::daylight() const { return daylightAt(world_.profile.hour, world_.profile.rain); }

std::string WorldEditor::skyHudText() const {
  // Only worth a line when the weather or the hour is actually notable.
  const bool wet = pitchWetness() > 0.0;
  if (!raining() && !wet && !night()) return std::string{};
  std::ostringstream out;
  out << clockTextAt(world_.profile.hour);
  if (night()) out << " NIGHT";
  if (raining()) out << " RAIN";
  if (wet) out << " WET";
  return out.str();
}

std::string WorldEditor::windHudText() const {
  if (!windActive()) return std::string{};
  // Turn the wind into the player's frame: the camera looks along the aim,
  // so a wind blowing across the aim reads as left/right and one blowing
  // along it reads as head/tail.
  const f64 relative = world_.profile.windDirection - aimYaw_;
  const f64 forward = std::cos(relative);  // +1 = blowing where I aim (tail)
  const f64 side = std::sin(relative);     // +1 = blowing to my left
  const char* arrow = "^";                 // tailwind: pushes the ball on
  if (std::abs(side) > std::abs(forward)) {
    arrow = side > 0.0 ? "<-" : "->";
  } else if (forward < 0.0) {
    arrow = "v";  // headwind: holds the ball back
  }
  // The strength is shown rounded to the nearest whole m/s^2 — the player
  // needs "how much", not six decimals.
  const i64 strength = static_cast<i64>(std::llround(world_.profile.windSpeed));
  return "WIND " + std::to_string(strength) + " " + arrow;
}

u32 WorldEditor::totalStrokes() const {
  u32 total = 0U;
  for (const u32 strokes : scorecard_) total += strokes;
  return total;
}

i32 WorldEditor::scoreToPar() const {
  return static_cast<i32>(totalStrokes()) - static_cast<i32>(par() * static_cast<u32>(scorecard_.size()));
}

usize WorldEditor::holeCount() const {
  usize count = 0U;
  world_.scene.forEach([&count](EntityHandle, const EntityData& entity) {
    if (objectKindForName(entity.name) == ObjectKind::Hole) ++count;
  });
  return count;
}

void WorldEditor::backToMenu() {
  if (playOnly_ || netMode() || netPlay_) return;
  if (playing()) {
    resetBallToCenter();
    goalTimer_ = 0.0;
    arenaLootDrops_.clear();
    screen_ = Screen::Builder;
  }
}

usize WorldEditor::goalCount() const {
  std::map<std::string, GoalGroup> goals;
  scanGoals(world_.scene, goals);
  usize count = 0U;
  for (const auto& entry : goals) {
    if (entry.second.valid()) ++count;
  }
  return count;
}

usize WorldEditor::objectCount() const {
  usize count = 0U;
  world_.scene.forEach([&count](EntityHandle, const EntityData& entity) {
    if (entity.name != "Ground") ++count;
  });
  return count;
}

f64 WorldEditor::kickSpeed() const {
  f64 speed = world_.profile.kickBase + world_.player.speed * world_.profile.kickSpeedScale;
  // The Gamebreaker special shot: the same kick, powered up.
  if (gamebreakerActive_) speed *= kGamebreakerShotBoost;
  return speed;
}

// --- HUD / events / camera ---

std::vector<std::string> WorldEditor::hudLines() const {
  std::vector<std::string> lines;
  // A spoken line is on screen whenever it is live, playing or not: a
  // tutorial line while the editor builds a scene is exactly as useful as one
  // during a match.
  for (const std::string& line : dialogueLines()) lines.push_back(line);
  if (!playing()) return lines;
  // Whatever the user's rules asked to say goes FIRST, on every kind of
  // game. Putting it inside one branch meant a win message was invisible
  // in a match, which is exactly where somebody would use it.
  if (!logicMessage_.empty()) lines.push_back(logicMessage_);
  if (holeScoring()) {
    const usize cups = holeCount();
    if (screen_ == Screen::RoundEnd) {
      const u32 coursePar = par() * static_cast<u32>(scorecard_.size());
      const i32 diff = scoreToPar();
      std::string verdict = "EVEN";
      if (diff < 0) verdict = std::to_string(-diff) + " UNDER";
      if (diff > 0) verdict = std::to_string(diff) + " OVER";
      lines.push_back("ROUND OVER  " + std::to_string(totalStrokes()) + " (PAR " + std::to_string(coursePar) +
                      ")  " + verdict);
      std::string card = "CARD";
      for (const u32 strokes : scorecard_) card += " " + std::to_string(strokes);
      lines.push_back(card);
      // The personal record: shouted when this round just set it, quiet
      // otherwise. Nothing at all until a round has ever been finished.
      if (bestIsNew_) {
        lines.push_back("NEW BEST " + std::to_string(world_.bestRound));
      } else if (world_.bestRound > 0U) {
        lines.push_back("BEST " + std::to_string(world_.bestRound));
      }
      return lines;
    }
    lines.push_back("HOLE " + std::to_string(std::min(currentHole_ + 1U, cups)) + "/" + std::to_string(cups) +
                    "  PAR " + std::to_string(par()));
    if (screen_ == Screen::Goal) {
      lines.push_back("IN! " + std::to_string(strokes_) + (strokes_ == 1U ? " STROKE" : " STROKES"));
    } else {
      lines.push_back("STROKE " + std::to_string(strokes_) + "  TOTAL " +
                      std::to_string(totalStrokes() + strokes_));
    }
    const std::string wind = windHudText();
    if (!wind.empty()) lines.push_back(wind);
    {
      const std::string sky = skyHudText();
      if (!sky.empty()) lines.push_back(sky);
      const std::string trick = trickHudText();
      if (!trick.empty()) lines.push_back(trick);
      const std::string refused = trickRefusalHudLine();
      if (!refused.empty()) lines.push_back(refused);
    }
    return lines;
  }
  if (arenaMode()) {
    // A shooter's HUD is health and ammo, not a football score.
    if (eliminationMode()) {
      lines.push_back("ALIVE  " + std::to_string(arenaAlive(1U)) + " - " + std::to_string(arenaAlive(2U)) +
                      "  " + matchClockText());
    } else {
      lines.push_back("MA " + std::to_string(arenaKills1_) + " - " + std::to_string(arenaKills2_) + " ANHA  " +
                      matchClockText());
    }
    const std::string arena = arenaHudText();
    if (!arena.empty()) lines.push_back(arena);
    const std::string hit = hitFeedbackText();
    if (!hit.empty()) lines.push_back(hit);
    if (safeZoneActive()) {
      std::string zone="ZONE " + std::to_string(static_cast<i32>(std::ceil(safeZoneRadius()))) + "M";
      if (outsideSafeZone(kPrimaryCharacter)) zone+="  OUTSIDE";
      lines.push_back(zone);
    }
    if (screen_ == Screen::RoundEnd) {
      const u32 winner = eliminationMode() ? arenaWinner() :
          (arenaKills1_ > arenaKills2_ ? 1U : (arenaKills2_ > arenaKills1_ ? 2U : 0U));
      lines.push_back(winner == 0U ? "DRAW" : (winner == 1U ? "MA BORDIM" : "ANHA BORDAND"));
    }
    const std::string sky = skyHudText();
    if (!sky.empty()) lines.push_back(sky);
    return lines;
  }
  if (matchMode()) {
    if (screen_ == Screen::RoundEnd) {
      const u32 winner = matchWinner();
      lines.push_back("FULL TIME  " + matchScoreText());
      const std::string foeWon =
          std::string(tournamentActive_ ? tournamentCrewName(tournamentOpponent()) : "ANHA") +
          " BORDAND";
      lines.push_back(winner == 0U ? "DRAW" : (winner == 1U ? "MA BORDIM" : foeWon));
      // The tournament ladder — booked results, (SIM) fixtures, the next
      // tie and the champion — waits on this screen between matches.
      for (const std::string& line : tournamentHudLines()) lines.push_back(line);
      return lines;
    }
    // The stadium board: score, clock and which half.
    std::string board = matchScoreText() + "  " + matchClockText();
    if (!goldenGoalActive_) board += halfSwitched_ ? "  | 2ND HALF" : "  | 1ST HALF";
    if (tournamentActive_) board += std::string(" | ") + tournamentRoundName();
    lines.push_back(board);
    // "GOAL!" owns the screen while it is up; the rest of the time the
    // announcement (a landed trick, a panna, half time) is the loud line.
    if (screen_ == Screen::Goal)
      lines.push_back("GOAL!");
    else if (!hudAnnounceText().empty())
      lines.push_back(hudAnnounceText());
    // A stoppage is the most urgent thing on the screen: the player needs
    // to know why the ball has stopped.
    const std::string rules = rulesHudText();
    if (!rules.empty()) lines.push_back(rules);
    // The closing stretch: tell the player the clock is nearly gone, the
    // way a stadium clock turns red.
    if (!matchOver_ && matchClock_ > 0.0 && matchClock_ <= kMatchFinalWhistleWarning) {
      lines.push_back("LAST " + std::to_string(static_cast<i64>(std::ceil(matchClock_ - 1e-9))) + "S");
    }
    const std::string matchWind = windHudText();
    if (!matchWind.empty()) lines.push_back(matchWind);
    {
      const std::string sky = skyHudText();
      if (!sky.empty()) lines.push_back(sky);
      const std::string trick = trickHudText();
      if (!trick.empty()) lines.push_back(trick);
      const std::string refused = trickRefusalHudLine();
      if (!refused.empty()) lines.push_back(refused);
    }
    // The street book: banked style and panna counts, one line, once
    // anything has been scored (team 1 first, like the score above).
    if (styleScore_ > 0U || pannas1_ + pannas2_ > 0U) {
      lines.push_back("STYLE " + std::to_string(styleScore_) + "   PANNA " +
                      std::to_string(pannas1_) + " - " + std::to_string(pannas2_));
    }
    // The Gamebreaker meter: the bar, or the live countdown while it burns.
    {
      const std::string gb = gamebreakerHudText();
      if (!gb.empty()) lines.push_back(gb);
    }
    return lines;
  }
  lines.push_back("SCORE " + std::to_string(world_.score));
  if (screen_ == Screen::Goal) lines.push_back("GOAL!");
  const std::string wind = windHudText();
  if (!wind.empty()) lines.push_back(wind);
  {
    const std::string sky = skyHudText();
    if (!sky.empty()) lines.push_back(sky);
    const std::string trick = trickHudText();
    if (!trick.empty()) lines.push_back(trick);
    const std::string refused = trickRefusalHudLine();
    if (!refused.empty()) lines.push_back(refused);
  }
  return lines;
}

// Built-in events are trigger names too (stage 31): attach an animation to
// "goal" in the editor and it plays when a goal is scored, with no code.
const char* WorldEditor::eventTriggerName(GameEvent event) {
  switch (event) {
    case GameEvent::Shot: return "shot";
    case GameEvent::Kick: return "kick";
    case GameEvent::Pass: return "pass";
    case GameEvent::Save: return "save";
    case GameEvent::Holed: return "holed";
    case GameEvent::Goal: return "goal";
    case GameEvent::RoundOver: return "roundover";
    case GameEvent::Whistle: return "whistle";
    case GameEvent::Tackle: return "tackle";
    case GameEvent::Trick: return "trick";
  }
  return "";
}

std::vector<WorldEditor::GameEvent> WorldEditor::drainEvents() {
  std::vector<GameEvent> drained;
  drained.swap(events_);
  logicEventCursor_ = 0U;
  return drained;
}

void WorldEditor::recordBallTouch(BallTouchKind kind, u32 actor, u32 intendedReceiver) {
  // Who touched it last is game state, not trace state: the panna detector
  // credits the team that played the ball through the legs.
  const CharacterBody* toucher = physics_.characterById(actor);
  if (toucher != nullptr) {
    lastToucher_ = actor;
    lastToucherTeam_ = toucher->team;
    lastTouchAge_ = 0.0;
  }
  if (!ballTouchTraceEnabled_) return;
  constexpr usize maxTouches = 4096U;
  if (ballTouchTraces_.size() >= maxTouches) {
    if (ballTouchTraceDropped_ < std::numeric_limits<u32>::max()) ++ballTouchTraceDropped_;
    return;
  }
  const CharacterBody* body = physics_.characterById(actor);
  const SphereBody* ball = physics_.sphere(ballId_);
  if (body != nullptr && ball != nullptr)
    ballTouchTraces_.push_back(BallTouchTrace{kind, actor, body->team, intendedReceiver, ball->position});
}

std::vector<WorldEditor::BallTouchTrace> WorldEditor::drainBallTouchTraces() {
  std::vector<BallTouchTrace> drained;
  drained.swap(ballTouchTraces_);
  return drained;
}

std::vector<WorldEditor::AiPassTrace> WorldEditor::drainAiPassTraces() {
  std::vector<AiPassTrace> drained;
  drained.swap(aiPassTraces_);
  return drained;
}

const char* WorldEditor::screenName(Screen screen) {
  switch (screen) {
    case Screen::Main: return "MAIN";
    case Screen::Builder: return "BUILDER";
    case Screen::Catalog: return "CATALOG";
    case Screen::AskPlayer: return "PLAYER";
    case Screen::AskBall: return "BALL";
    case Screen::AskBlock: return "BLOCK";
    case Screen::AskWallLen: return "WALLLEN";
    case Screen::AskWallAxis: return "WALLAXIS";
    case Screen::AskGoal: return "GOALQ";
    case Screen::Place: return "PLACE";
    case Screen::Manage: return "MANAGE";
    case Screen::Move: return "MOVE";
    case Screen::ConfirmDelete: return "DELETE";
    case Screen::AskColor: return "COLOR";
    case Screen::AskEnvironment: return "ENV";
    case Screen::Play: return "PLAY";
    case Screen::Goal: return "GOAL";
    case Screen::AskModelFile: return "MODELFILE";
    case Screen::AskModelSize: return "MODELSIZE";
    case Screen::Inspector: return "INSPECTOR";
    case Screen::AskProfile: return "PROFILE";
    case Screen::RoundEnd: return "ROUNDEND";
    case Screen::Lobby: return "LOBBY";
    case Screen::Title: return "TITLE";
    case Screen::ModeSelect: return "MODE";
    case Screen::Controls: return "CONTROLS";
    case Screen::Paused: return "PAUSED";
  }
  return "ROUNDEND";
}

// --- The published game's menu ----------------------------------------------

// The game modes the title screen offers; enterPlay applies each one's
// rules (applyMenuModeRules): the duel's clock and team size, the goal
// targets in creditGoal, the panna win in update, the penalty spot.
const char* WorldEditor::menuModeName(i32 mode) {
  switch (mode) {
    case 1: return "پنای ۱v۱";
    case 2: return "گل‌رَش — تا ۳ گل";
    case 3: return "تمرین آزاد";
    case 4: return "پنالتی — تا ۵ گل";
    default: return "مسابقهٔ ۵v۵";
  }
}

// The districts (منطقه) the title screen offers, each a real playable world
// of the neighborhood: the crossroads (چهارراه محله, the big 50x60 pitch),
// the narrow alley (کوچهٔ باریک — the league's home map1H scan, and the
// default), and the little central square (میدانچهٔ محله). Walking between
// districts inside one scene is the free-roam milestone; arriving by the
// menu is honest travel until then (StreetIranRoadmap phase 1).
const char* WorldEditor::menuRegionName(i32 region) {
  switch (region) {
    case 0: return "چهارراه محله";
    case 2: return "میدانچهٔ محله";
    case 3: return "ساحل برزیل";
    default: return "کوچهٔ باریک";
  }
}

namespace {

const char* const kMenuRegionWorlds[4] = {
    "Worlds/kooche_abuzar.kimia",  // چهارراه محله (the Blender crossroads, mosque side 60 m)
    "Worlds/street_league.kimia",  // کوچهٔ باریک (the default pitch)
    "Worlds/street_kids.kimia",    // میدانچهٔ محله
    "Worlds/brazil_street.kimia",  // ساحل برزیل (the Copacabana beach court)
};

}  // namespace

bool WorldEditor::chooseRegion(i32 region) {
  if (region < 0 || region > 3) return false;
  std::string error;
  if (!loadWorld(kMenuRegionWorlds[region], error)) return false;
  menuRegion_ = region;
  menuProfileSaved_ = false;  // the new world's own profile, snapshotted fresh
  playOnly_ = true;
  showTitle();
  return true;
}

// The title mode's match setup. The loaded profile is snapshotted once per
// world and restored first, so modes never stack: each match starts from the
// file's own team size and clock, then this mode's override lands. A
// tournament match always plays the loaded profile, whatever the title says.
void WorldEditor::applyMenuModeRules() {
  if (!menuProfileSaved_ || menuProfileWorld_ != world_.name) {
    savedTeamSize_ = world_.profile.teamSize;
    savedMatchSeconds_ = world_.profile.matchSeconds;
    menuProfileWorld_ = world_.name;
    menuProfileSaved_ = true;
  }
  world_.profile.teamSize = savedTeamSize_;
  world_.profile.matchSeconds = savedMatchSeconds_;
  if (tournamentActive_) return;
  switch (menuMode_) {
    case 1:  // پنای ۱v۱: the duel spawn (teamSize 1 + match clock), 2 minutes.
      world_.profile.teamSize = 1U;
      world_.profile.matchSeconds = 120.0;
      break;
    case 2:  // گل‌رَش: full squads, short clock — first to 3 goals wins.
      world_.profile.matchSeconds = 120.0;
      break;
    case 3:  // تمرین آزاد: solo kickabout — no opponents, no clock, no end.
      world_.profile.teamSize = 0U;
      world_.profile.matchSeconds = 0.0;
      break;
    case 4:  // پنالتی: duel spawn (the foe is the keeper the AI minds), long
             // clock; the shooter resets to the spot (placePenaltySpot).
      world_.profile.teamSize = 1U;
      world_.profile.matchSeconds = 300.0;
      break;
    default: break;  // مسابقهٔ ۵v۵: the loaded profile as it stands
  }
}

// Penalty practice: the ball on the spot, 3 m in front of the goal the
// player attacks, the shooter a step behind it. Runs at the start and after
// every goal (kickOff), like a real taker resetting for the next kick.
void WorldEditor::placePenaltySpot() {
  const f64 forward = attackDirectionZ(1U, sidesSwapped_);
  const f64 spotZ = forward * (world_.halfLength() - 3.0);
  SphereBody* ball = physics_.sphere(ballId_);
  if (ball != nullptr) {
    ball->position = Vec3{0.0, world_.ball.radius, spotZ};
    ball->velocity = Vec3{0.0, 0.0, 0.0};
  }
  playerPos_ = Vec3{0.0, playerRest().y, spotZ - forward * 1.2};
  physics_.resetCharacter(playerPos_);
  moveVelocity_ = Vec3{0.0, 0.0, 0.0};
  aimYaw_ = forward < 0.0 ? 0.0 : kPi;
}

void WorldEditor::showTitle() {
  if (!hasWorld_) return;
  playOnly_ = true;
  screen_ = Screen::Title;
  // The tableau comes alive: the hero dribbles on the ball, a teammate
  // shapes a pass, two defenders close down — the street is already playing
  // before anyone presses the button. These are the scene's own menu-*
  // trigger names, wired per entity in the world file.
  fireTrigger("menu-hero");
  fireTrigger("menu-pass");
  fireTrigger("menu-run");
}

void WorldEditor::pauseGame() {
  if (screen_ != Screen::Play) return;
  screen_ = Screen::Paused;
}

void WorldEditor::resumeGame() {
  if (screen_ != Screen::Paused) return;
  screen_ = Screen::Play;
}

bool WorldEditor::menuCinematic() const {
  return screen_ == Screen::Title || screen_ == Screen::ModeSelect || screen_ == Screen::Controls;
}

// --- The alley lobby ---------------------------------------------------------

Vec3 WorldEditor::lobbySeatPosition(usize index) const {
  const usize size =
      std::max<usize>(1U, lobbyRoster_.teamSize == 0U ? world_.profile.teamSize : lobbyRoster_.teamSize);
  const bool left = index < size;
  const usize slot = left ? index : index - size;
  // The curb: just outside the touchline, where a street's walls leave a
  // strip to sit on. The row is centred on the halfway line.
  const f64 x = (world_.halfWidth() + kLobbyCurbInset) * (left ? -1.0 : 1.0);
  const f64 z =
      -0.5 * kLobbySeatSpacing * static_cast<f64>(size - 1U) + kLobbySeatSpacing * static_cast<f64>(slot);
  return Vec3{x, playerRest().y, z};
}

void WorldEditor::showLobby(const net::Roster& roster, const std::string& myClientId, bool host) {
  if (screen_ != Screen::Lobby) {
    // Walking in: a clean street, the ball on the spot, nobody on it yet.
    rebuildPhysics();
    resetBallToCenter();
    lobbyWishes_.clear();
  }
  lobbyRoster_ = roster;
  lobbyClientId_ = myClientId;
  lobbyHost_ = host;
  // Everyone sits down again from the new roster. The bodies are cheap and
  // the roster is small, so re-seating is simpler than diffing, and a body
  // that moved seats (a team change) is placed right by construction.
  for (const auto& seated : seatOf_) physics_.removeCharacter(seated.first);
  seatOf_.clear();
  for (usize index = 0; index < roster.seats.size(); ++index) {
    const net::Seat& seat = roster.seats[index];
    if (seat.kind == net::SeatKind::Empty) continue;
    CharacterBody body;  // default half extents, like a squad member
    body.team = seat.team;
    body.position = lobbySeatPosition(index);
    body.onGround = true;  // nothing drops them: physics is idle in the lobby
    seatOf_[physics_.addCharacter(body)] = index;
  }
  // My own figure is one of them; the controllable character waits at its
  // rest spot, out of the picture, until the match starts.
  playerPos_ = playerRest();
  physics_.resetCharacter(playerPos_);
  screen_ = Screen::Lobby;
}

void WorldEditor::leaveLobby() {
  if (screen_ != Screen::Lobby) return;
  for (const auto& seated : seatOf_) physics_.removeCharacter(seated.first);
  seatOf_.clear();
  lobbyRoster_ = net::Roster{};
  // The wishes stay: «خروج» is itself one, and the transport has not read
  // it yet.
  rebuildPhysics();
  resetBallToCenter();
  screen_ = hasWorld_ ? Screen::Builder : Screen::Main;
}

bool WorldEditor::startLobbyMatch() {
  if (screen_ != Screen::Lobby) return false;
  lobbyWishes_.clear();
  enterPlay();  // clears the seats itself
  return true;
}

const net::Seat* WorldEditor::squadSeat(u32 id) const {
  const auto at = seatOf_.find(id);
  if (at == seatOf_.end() || at->second >= lobbyRoster_.seats.size()) return nullptr;
  return &lobbyRoster_.seats[at->second];
}

bool WorldEditor::squadSeated(u32 id) const {
  // Ready means standing: the seat is the same, the figure is on its feet.
  const net::Seat* seat = squadSeat(id);
  return seat != nullptr && !(seat->kind == net::SeatKind::Human && seat->ready);
}

Vec3 WorldEditor::playerPosition() const {
  if (!netMode()) return playerPos_;
  const CharacterBody* body = physics_.characterById(localCharacter());
  return body == nullptr ? playerPos_ : body->position;
}

u32 WorldEditor::netCharacterOf(usize seat) const {
  // Positional and identical on every phone: the characters in creation
  // order (primary first, then the squads spawnSquads added team by team) BE
  // the roster's seats in order. A seat beyond the world's players has no
  // character — the ledger still carries it, nobody moves.
  const std::vector<u32> ids = physics_.characterIds();
  return seat < ids.size() ? ids[seat] : 0U;
}

u32 WorldEditor::localCharacter() const {
  return netMode() ? netCharacterOf(static_cast<usize>(netSeat_)) : kPrimaryCharacter;
}

void WorldEditor::applyNetTick(const net::TickFrame& frame) {
  netFrame_ = frame;
  netFrameFresh_ = true;
  netPlay_ = true;
}

// The other humans' controller: the wanted velocity is the velocity (no
// motor — the same treatment everywhere is the point), and walking into the
// ball kicks it exactly like the primary player's touch above. Dribble and
// jump for these seats come with the input polish later; a street kickabout
// is playable with the boot alone.
void WorldEditor::driveNetSeats(f64 seconds) {
  if (netDriven_.empty() || seconds <= 0.0) return;
  SphereBody* ball = physics_.sphere(ballId_);
  for (const auto& driven : netDriven_) {
    CharacterBody* body = physics_.characterById(driven.first);
    if (body == nullptr) continue;
    Vec3 direction{static_cast<f64>(driven.second.moveX), 0.0, static_cast<f64>(driven.second.moveY)};
    const f64 length = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (length > 1.0) {
      direction.x /= length;
      direction.z /= length;
    }
    const bool moving = length > kMoveEpsilon;
    const bool sprint = (driven.second.buttons & net::kButtonSprint) != 0U;
    physics_.moveCharacter(driven.first, seconds, direction * currentPlayerSpeed() * (sprint ? 1.25 : 1.0));
    if ((driven.second.buttons & net::kButtonJump) != 0U) {
      physics_.characterJump(driven.first, world_.profile.jumpHeight);
    }
    if (ball == nullptr || trickActive()) continue;
    const f64 dx = ball->position.x - body->position.x;
    const f64 dz = ball->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    const f64 kickDistance = world_.ball.radius + kWorldKickReach;
    const bool slowEnough = ball->velocity.length() < kKickMaxSpeed;
    const bool dribble = (driven.second.buttons & net::kButtonDribble) != 0U;
    if (moving && distance < kickDistance && slowEnough && dribble) {
      const Vec3 ahead{body->position.x + direction.x * (kickDistance + 0.18), ball->position.y,
                       body->position.z + direction.z * (kickDistance + 0.18)};
      const f64 dxAhead = ahead.x - ball->position.x;
      const f64 dzAhead = ahead.z - ball->position.z;
      const f64 aheadLength = std::sqrt(dxAhead * dxAhead + dzAhead * dzAhead);
      if (aheadLength > kMoveEpsilon) {
        recordBallTouch(BallTouchKind::NetworkDribble, driven.first);
        ball->velocity.x = dxAhead / aheadLength * currentPlayerSpeed();
        ball->velocity.z = dzAhead / aheadLength * currentPlayerSpeed();
      }
    } else if (moving && distance < kickDistance && slowEnough) {
      recordBallTouch(BallTouchKind::NetworkKick, driven.first);
      ball->velocity = direction * kickSpeed() + Vec3{0.0, world_.profile.kickUp, 0.0};
      events_.push_back(GameEvent::Kick);
      queueCharacterAction(driven.first, "shoot");
    }
  }
}

std::vector<WorldEditor::LobbyWish> WorldEditor::drainLobbyWishes() {
  std::vector<LobbyWish> wishes;
  wishes.swap(lobbyWishes_);
  return wishes;
}

std::string WorldEditor::statsLine() const {
  std::ostringstream line;
  line << "KIMIA WORLD | " << screenName(screen_) << " | world " << world_.name << " | game "
       << world_.profile.name << " | player " << playerSpeedName(world_.player.speed) << " | ball "
       << ballTypeName(world_.ball.type) << " | env " << environmentName(world_.environment) << " | score "
       << world_.score << " | objects " << objectCount();
  {
    // The ball's live spot and whether the whistle has play held: the two
    // numbers every "it went in but was not counted" report needs.
    const Vec3 bp = ballPosition();
    const Vec3 pp = playerPosition();
    char bbuf[96];
    std::snprintf(bbuf, sizeof(bbuf), " | ballpos %.5f,%.5f,%.5f | playerpos %.3f,%.3f,%.3f | whistle %s",
                  bp.x, bp.y, bp.z, pp.x, pp.y, pp.z, playStopped() ? "held" : "live");
    line << bbuf;
  }
  if (shotMode()) {
    line << " | stroke " << strokes_ << " | power " << static_cast<i32>(power_ * 100.0) << "%";
  }
  if (holeScoring()) {
    const usize cups = holeCount();
    line << " | hole " << std::min(currentHole_ + 1U, cups) << "/" << cups << " | total " << totalStrokes()
         << " | par " << par() << " | best " << world_.bestRound;
  }
  if (arenaMode()) {
    line << " | " << arenaHudText();
    if (!hitFeedbackText().empty()) line << " | " << hitFeedbackText();
    if (eliminationMode()) line << " | alive " << arenaAlive(1U) << "-" << arenaAlive(2U);
    if (safeZoneActive()) line << " | zone " << safeZoneRadius() << "m" <<
        (outsideSafeZone(kPrimaryCharacter)?" OUTSIDE":" SAFE");
    if (matchMode()) line << " | clock " << matchClockText();
  } else if (matchMode()) {
    line << " | match " << world_.scoreTeam1 << "-" << world_.scoreTeam2 << " | clock " << matchClockText();
    // The shape, so a player can see the formation is actually driving the
    // match. A profile with no `slot` lines has no shape to report, and says
    // so by staying out of the line entirely.
    if (!world_.profile.squad.empty()) line << " | shape on";
  }
  if (windActive()) {
    line << " | wind " << static_cast<i32>(std::llround(world_.profile.windSpeed));
  }
  if (!lastError_.empty()) line << " | note " << lastError_;
  return line.str();
}

}  // namespace kimia
