#include <kimia/Physics.h>
#include <kimia/BoxCollision.h>
#include <kimia/RigidContact.h>
#include <kimia/MeshImpactStep.h>
#include <kimia/MeshGroundSimulation.h>
#include <kimia/MeshBallSimulation.h>
#include <kimia/MeshBallGroundSimulation.h>
#include <kimia/MeshMassProperties.h>
#include <kimia/AssetPipeline.h>
#include <kimia/TriangleCollision.h>
#include <kimia/MathUtils.h>
#include <kimia/Vec.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace {

using kimia::test::near;
using kimia::CharacterBody;
using kimia::DynamicBox;
using kimia::PhysicsWorld;
using kimia::SphereBody;
using kimia::Vec3;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::usize;

constexpr f64 kG = kimia::kGravity;
constexpr f64 kDt = 1.0 / 120.0;

}  // namespace

KIMIA_TEST(physics_sphere_falls_with_gravity_exact) {
  PhysicsWorld world;
  SphereBody ball;
  ball.position = Vec3{0.0, 5.0, 0.0};
  ball.restitution = 0.0;
  const u32 id = world.addSphere(ball);
  // No colliders: pure free fall. Semi-implicit Euler after N steps:
  //   y_N = y0 - g * dt^2 * N*(N+1)/2,  v_N = -g * dt * N
  const u32 steps = 10;
  for (u32 n = 0; n < steps; ++n) world.step();
  f64 expectedY = 5.0;
  for (u32 n = 1; n <= steps; ++n) expectedY -= kG * kDt * kDt * static_cast<f64>(n);
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, expectedY, 1e-9));
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.y, -kG * kDt * static_cast<f64>(steps), 1e-9));
  KIMIA_REQUIRE(world.sphere(id)->velocity.x == 0.0);
  KIMIA_REQUIRE(world.sphere(id)->velocity.z == 0.0);
  KIMIA_REQUIRE(world.sphere(id)->position.x == 0.0);
  KIMIA_REQUIRE(near(world.time(), static_cast<f64>(steps) * kDt));
  KIMIA_REQUIRE(world.stepCount() == steps);
}

KIMIA_TEST(physics_restitution_bounce_height) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 5.0, 0.0};
  ball.radius = 0.12;
  ball.restitution = 0.4;
  ball.friction = 0.0;
  ball.rollingFriction = 0.0;
  const u32 id = world.addSphere(ball);

  // Track the apex of the FIRST bounce: rest height is radius (0.12), drop
  // height above rest is 4.88, expected apex ~= rest + e^2 * 4.88 ~= 0.9008.
  bool rising = false;
  bool apexDone = false;
  f64 maxDuringRise = 0.0;
  f64 firstApex = 0.0;
  for (int i = 0; i < 480; ++i) {  // 4 s of 120 Hz
    world.advance(kDt);
    const SphereBody* body = world.sphere(id);
    if (!apexDone) {
      if (body->velocity.y > 0.0) {
        rising = true;
        maxDuringRise = std::max(maxDuringRise, body->position.y);
      } else if (rising) {
        apexDone = true;
        firstApex = maxDuringRise;
      }
    }
  }
  KIMIA_REQUIRE(apexDone);
  KIMIA_REQUIRE(firstApex > 0.87 && firstApex < 0.93);
}

KIMIA_TEST(physics_friction_slows_ball_by_constant_force) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 0.12, 0.0};
  ball.velocity = Vec3{1.0, 0.0, 0.0};
  ball.radius = 0.12;
  ball.friction = 0.05;  // small friction: a measurable loss over 1 s
  ball.rollingFriction = 0.0;
  ball.restitution = 0.0;
  const u32 id = world.addSphere(ball);
  for (int i = 0; i < 120; ++i) world.advance(kDt);  // 1 s
  const Vec3 velocity = world.sphere(id)->velocity;
  // Constant-force friction: v(1s) = v0 - friction * g * 1s = 1 - 0.4905.
  KIMIA_REQUIRE(near(velocity.x, 1.0 - 0.05 * kG, 1e-6));
  KIMIA_REQUIRE(near(velocity.y, 0.0, 1e-6));
  KIMIA_REQUIRE(velocity.z == 0.0);
  // Ball stays on the plane surface.
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 0.12, 1e-6));
}

KIMIA_TEST(physics_strong_friction_stops_ball_exactly) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 0.12, 0.0};
  ball.velocity = Vec3{1.0, 0.0, 0.0};
  ball.radius = 0.12;
  ball.friction = 4.0;  // 39.24 m/s^2: 1 m/s stops in ~25 ms
  ball.rollingFriction = 0.0;
  ball.restitution = 0.0;
  const u32 id = world.addSphere(ball);
  for (int i = 0; i < 120; ++i) world.advance(kDt);  // 1 s
  const Vec3 velocity = world.sphere(id)->velocity;
  KIMIA_REQUIRE(velocity.x == 0.0);  // friction never overshoots below zero
  KIMIA_REQUIRE(near(velocity.y, 0.0, 1e-6));
  KIMIA_REQUIRE(velocity.z == 0.0);
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 0.12, 1e-6));
}

KIMIA_TEST(physics_resting_ball_settles_without_bouncing) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 0.15, 0.0};  // exactly at rest height
  ball.radius = 0.15;
  ball.restitution = 0.85;  // fantasy ball: must still settle
  ball.friction = 0.05;
  ball.rollingFriction = 0.0;
  const u32 id = world.addSphere(ball);
  f64 maxY = 0.15;
  for (int i = 0; i < 600; ++i) {  // 5 s
    world.advance(kDt);
    maxY = std::max(maxY, world.sphere(id)->position.y);
  }
  // No bounce at all: slow impacts (below the threshold) settle instead.
  KIMIA_REQUIRE(near(maxY, 0.15, 1e-9));
  const Vec3 velocity = world.sphere(id)->velocity;
  KIMIA_REQUIRE(velocity.x == 0.0);
  KIMIA_REQUIRE(near(velocity.y, 0.0, 1e-12));
  KIMIA_REQUIRE(velocity.z == 0.0);
}

KIMIA_TEST(physics_box_side_collision) {
  PhysicsWorld world;
  // Tall box: side face at x = 1.5, ball contacts at x = 1.0.
  world.addBox(Vec3{2.0, 0.0, 0.0}, Vec3{0.5, 10.0, 2.0});
  SphereBody ball;
  ball.position = Vec3{0.0, 0.0, 0.0};
  ball.velocity = Vec3{1.0, 0.0, 0.0};
  ball.radius = 0.5;
  ball.restitution = 0.5;
  ball.friction = 0.0;
  const u32 id = world.addSphere(ball);
  f64 maxX = -1e18;
  for (int i = 0; i < 240; ++i) {  // 2 s
    world.advance(kDt);
    maxX = std::max(maxX, world.sphere(id)->position.x);
  }
  // Never penetrates the face (contact plane at x = 1.0).
  KIMIA_REQUIRE(maxX <= 1.0 + 1e-9);
  KIMIA_REQUIRE(maxX >= 1.0 - 1e-6);  // it did reach the face
  // Bounced back with restitution 0.5: velocity now negative.
  KIMIA_REQUIRE(world.sphere(id)->velocity.x < 0.0);
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.x, -0.5, 1e-9));
  KIMIA_REQUIRE(world.sphere(id)->velocity.z == 0.0);
}

KIMIA_TEST(physics_box_miss_passes_untouched) {
  PhysicsWorld world;
  world.addBox(Vec3{2.0, 0.0, 5.0}, Vec3{0.5, 0.5, 0.5});  // far away on z
  SphereBody ball;
  ball.position = Vec3{0.0, 0.0, 0.0};
  ball.velocity = Vec3{1.0, 0.0, 0.0};
  ball.radius = 0.5;
  const u32 id = world.addSphere(ball);
  for (int i = 0; i < 120; ++i) world.advance(kDt);  // 1 s
  KIMIA_REQUIRE(near(world.sphere(id)->position.x, 1.0, 1e-9));
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.x, 1.0, 1e-12));
  KIMIA_REQUIRE(world.sphere(id)->position.z == 0.0);
  KIMIA_REQUIRE(world.sphere(id)->collisionCount == 0U);
}

KIMIA_TEST(physics_stability_60_and_120hz) {
  auto makeWorld = []() {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.addBox(Vec3{2.0, 0.0, 0.0}, Vec3{0.5, 1.0, 2.0});
    SphereBody ball;
    ball.position = Vec3{0.0, 0.12, 0.3};
    ball.velocity = Vec3{0.8, 2.5, 0.1};
    ball.radius = 0.12;
    ball.restitution = 0.4;
    ball.friction = 0.4;
    ball.rollingFriction = 0.22;
    const u32 id = world.addSphere(ball);
    return std::make_pair(std::move(world), id);
  };
  auto pairA = makeWorld();
  auto pairB = makeWorld();
  PhysicsWorld& worldA = pairA.first;
  PhysicsWorld& worldB = pairB.first;
  // 4 seconds of simulation: A advanced at 60 Hz host rate (2 fixed steps
  // per frame), B at 120 Hz (1 per frame). Both must end bit-identical.
  for (int i = 0; i < 240; ++i) worldA.advance(1.0 / 60.0);
  for (int i = 0; i < 480; ++i) worldB.advance(1.0 / 120.0);
  KIMIA_REQUIRE(worldA.time() == worldB.time());
  KIMIA_REQUIRE(worldA.stepCount() == worldB.stepCount());
  const SphereBody* a = worldA.sphere(pairA.second);
  const SphereBody* b = worldB.sphere(pairB.second);
  KIMIA_REQUIRE(a != nullptr && b != nullptr);
  KIMIA_REQUIRE(near(a->position.x, b->position.x, 1e-12));
  KIMIA_REQUIRE(near(a->position.y, b->position.y, 1e-12));
  KIMIA_REQUIRE(near(a->position.z, b->position.z, 1e-12));
  KIMIA_REQUIRE(near(a->velocity.x, b->velocity.x, 1e-12));
  KIMIA_REQUIRE(near(a->velocity.y, b->velocity.y, 1e-12));
  KIMIA_REQUIRE(near(a->velocity.z, b->velocity.z, 1e-12));
}

KIMIA_TEST(physics_accumulator_cap) {
  PhysicsWorld world;  // max 5 steps per frame
  SphereBody ball;
  const u32 id = world.addSphere(ball);
  // A 10-second host frame must run at most 5 fixed steps (then drop).
  const u32 steps = world.advance(10.0);
  KIMIA_REQUIRE(steps == 5U);
  KIMIA_REQUIRE(world.stepCount() == 5U);
  KIMIA_REQUIRE(near(world.time(), 5.0 * kDt, 1e-12));
  // Normal frames resume cleanly after the cap.
  const u32 more = world.advance(kDt);
  KIMIA_REQUIRE(more == 1U);
  KIMIA_REQUIRE(world.stepCount() == 6U);
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.y, -6.0 * kG * kDt, 1e-9));
}

KIMIA_TEST(physics_box_top_collision_lands) {
  PhysicsWorld world;
  // Box top face at y = 0.5; ball dropped from above must land on it and
  // come to rest on the top face (restitution 0 for a clean rest).
  world.addBox(Vec3{0.0, 0.0, 0.0}, Vec3{0.5, 0.5, 0.5});
  SphereBody ball;
  ball.position = Vec3{0.0, 3.0, 0.0};
  ball.radius = 0.25;
  ball.restitution = 0.0;
  ball.friction = 0.0;
  ball.rollingFriction = 0.0;
  const u32 id = world.addSphere(ball);
  for (int i = 0; i < 360; ++i) world.advance(kDt);  // 3 s
  // Resting on top: y = boxTop + radius = 0.5 + 0.25.
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 0.75, 1e-6));
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.y, 0.0, 1e-6));
}

KIMIA_TEST(physics_dynamic_box_falls_and_rests_on_floor) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox crate;
  crate.position = Vec3{1.0, 2.0, -1.0};
  crate.halfExtents = Vec3{0.5, 0.5, 0.5};
  crate.restitution = 0.25;
  const u32 id = world.addDynamicBox(crate);
  for (int i = 0; i < 360; ++i) world.advance(kDt);  // 3 s
  const DynamicBox* body = world.dynamicBox(id);
  KIMIA_REQUIRE(body != nullptr);
  // Rested on the floor: center at halfExtents.y = 0.5, velocity gone.
  KIMIA_REQUIRE(near(body->position.y, 0.5, 1e-6));
  KIMIA_REQUIRE(near(body->position.x, 1.0, 1e-6));
  KIMIA_REQUIRE(near(body->position.z, -1.0, 1e-6));
  KIMIA_REQUIRE(near(body->velocity.length(), 0.0, 1e-6));
  KIMIA_REQUIRE(body->collisionCount > 0U);
}

KIMIA_TEST(physics_dynamic_box_rests_on_static_box) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{0.0, 0.5, 0.0}, Vec3{0.5, 0.5, 0.5});  // top face at y = 1.0
  DynamicBox crate;
  crate.position = Vec3{0.0, 2.5, 0.0};
  crate.halfExtents = Vec3{0.5, 0.5, 0.5};
  crate.restitution = 0.0;
  const u32 id = world.addDynamicBox(crate);
  for (int i = 0; i < 360; ++i) world.advance(kDt);  // 3 s
  // Rests on the block top: y = 1.0 + 0.5.
  KIMIA_REQUIRE(near(world.dynamicBox(id)->position.y, 1.5, 1e-4));
  KIMIA_REQUIRE(near(world.dynamicBox(id)->velocity.length(), 0.0, 1e-6));
}

KIMIA_TEST(physics_dynamic_box_stack_stays_stable) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox bottom;
  bottom.position = Vec3{0.0, 0.5, 0.0};
  const u32 bottomId = world.addDynamicBox(bottom);
  DynamicBox top;
  top.position = Vec3{0.0, 1.5, 0.0};
  const u32 topId = world.addDynamicBox(top);
  for (int i = 0; i < 720; ++i) world.advance(kDt);  // 6 s
  // The stack neither sinks nor slides apart.
  KIMIA_REQUIRE(near(world.dynamicBox(bottomId)->position.y, 0.5, 1e-4));
  KIMIA_REQUIRE(near(world.dynamicBox(topId)->position.y, 1.5, 1e-4));
  KIMIA_REQUIRE(near(world.dynamicBox(bottomId)->position.x, 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(topId)->position.x, 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(bottomId)->velocity.length(), 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(topId)->velocity.length(), 0.0, 1e-6));
}

KIMIA_TEST(physics_ball_knocks_dynamic_box_mass_ratio) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{-1.0, 0.12, 0.0};
  ball.velocity = Vec3{2.0, 0.0, 0.0};
  ball.radius = 0.12;
  ball.mass = 0.4;  // the KIMIA ball is lighter than a crate
  ball.restitution = 0.4;
  ball.friction = 0.0;
  ball.rollingFriction = 0.0;
  const u32 ballId = world.addSphere(ball);
  DynamicBox crate;
  crate.position = Vec3{0.0, 0.5, 0.0};
  crate.mass = 1.0;
  crate.restitution = 0.25;
  crate.friction = 0.0;
  crate.rollingFriction = 0.0;
  const u32 crateId = world.addDynamicBox(crate);

  bool hit = false;
  for (int i = 0; i < 600 && !hit; ++i) {
    world.advance(kDt);
    hit = world.dynamicBox(crateId)->velocity.x > 0.1;
  }
  KIMIA_REQUIRE(hit);
  // Elastic numbers: e = max(0.4, 0.25) = 0.4, m1 = 0.4, m2 = 1.0.
  //   v1' = (m1 - e*m2)/(m1+m2) * v1 = 0            -> the ball stops dead
  //   v2' = m1*(1+e)/(m1+m2) * v1 = 0.4 * v1 = 0.8  -> the crate slides off
  KIMIA_REQUIRE(near(world.sphere(ballId)->velocity.x, 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(crateId)->velocity.x, 0.8, 1e-3));
  KIMIA_REQUIRE(near(world.sphere(ballId)->position.x, -0.62, 1e-3));  // stopped at the face
}

KIMIA_TEST(physics_dynamic_box_knocks_dynamic_box) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox first;
  first.position = Vec3{-1.0, 0.5, 0.0};
  first.velocity = Vec3{2.0, 0.0, 0.0};
  first.restitution = 0.25;
  first.friction = 0.0;
  first.rollingFriction = 0.0;
  const u32 firstId = world.addDynamicBox(first);
  DynamicBox second;
  second.position = Vec3{0.0, 0.5, 0.0};
  second.restitution = 0.25;
  second.friction = 0.0;
  second.rollingFriction = 0.0;
  const u32 secondId = world.addDynamicBox(second);

  bool hit = false;
  for (int i = 0; i < 600 && !hit; ++i) {
    world.advance(kDt);
    hit = world.dynamicBox(secondId)->velocity.x > 0.1;
  }
  KIMIA_REQUIRE(hit);
  // Equal masses, e = 0.25: v1' = (1-e)/2 * v = 0.75, v2' = (1+e)/2 * v = 1.25.
  KIMIA_REQUIRE(near(world.dynamicBox(firstId)->velocity.x, 0.75, 1e-3));
  KIMIA_REQUIRE(near(world.dynamicBox(secondId)->velocity.x, 1.25, 1e-3));
}

KIMIA_TEST(physics_dynamic_box_slides_and_stops) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox crate;
  crate.position = Vec3{0.0, 0.5, 0.0};
  crate.velocity = Vec3{3.0, 0.0, 0.0};
  crate.friction = 0.5;
  crate.rollingFriction = 0.05;
  const u32 id = world.addDynamicBox(crate);
  for (int i = 0; i < 600; ++i) world.advance(kDt);  // 5 s
  const DynamicBox* body = world.dynamicBox(id);
  KIMIA_REQUIRE(near(body->velocity.x, 0.0, 1e-6));  // constant-force friction stops it
  // Slide distance = v^2 / (2 * 0.55 * g) = 9 / 10.791 ~= 0.834 m.
  KIMIA_REQUIRE(body->position.x > 0.7 && body->position.x < 0.95);
  KIMIA_REQUIRE(near(body->position.y, 0.5, 1e-6));  // never sank into the floor
}

KIMIA_TEST(physics_ball_rests_on_dynamic_box) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox crate;
  crate.position = Vec3{0.0, 0.5, 0.0};
  crate.restitution = 0.0;
  const u32 crateId = world.addDynamicBox(crate);
  SphereBody ball;
  ball.position = Vec3{0.0, 1.3, 0.0};
  ball.radius = 0.12;
  ball.restitution = 0.0;
  ball.friction = 0.0;
  ball.rollingFriction = 0.0;
  const u32 ballId = world.addSphere(ball);
  for (int i = 0; i < 360; ++i) world.advance(kDt);  // 3 s
  // The ball comes to rest ON TOP of the crate: y = 1.0 + 0.12.
  KIMIA_REQUIRE(near(world.sphere(ballId)->position.y, 1.12, 1e-4));
  KIMIA_REQUIRE(near(world.sphere(ballId)->velocity.length(), 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(crateId)->position.y, 0.5, 1e-4));
}

KIMIA_TEST(physics_sphere_embedded_in_box_pops_out_on_top) {
  // A sphere spawned INSIDE a grounded box must be ejected through the top,
  // never down through the floor (the old nearest-face heuristic sank it to
  // y = 0 fighting the plane).
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{0.0, 0.5, 0.0}, Vec3{0.5, 0.5, 0.5});  // block on the floor
  SphereBody ball;
  ball.position = Vec3{0.0, 0.12, 0.0};  // inside the block (spawn overlap)
  ball.radius = 0.12;
  ball.restitution = 0.0;
  ball.friction = 0.0;
  ball.rollingFriction = 0.0;
  const u32 id = world.addSphere(ball);
  f64 minY = 0.12;
  for (int i = 0; i < 240; ++i) {
    world.advance(kDt);
    minY = std::min(minY, world.sphere(id)->position.y);
  }
  // Never sank into the floor; rests exactly on the block top (y = 1.12).
  KIMIA_REQUIRE(minY >= 0.11);
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 1.12, 1e-6));
  KIMIA_REQUIRE(near(world.sphere(id)->position.x, 0.0, 1e-6));
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.length(), 0.0, 1e-6));
}

KIMIA_TEST(physics_resolve_spawn_height_raises_above_boxes) {
  PhysicsWorld world;
  world.addBox(Vec3{0.0, 0.5, 0.0}, Vec3{0.5, 0.5, 0.5});  // top at y = 1.0
  // Clear space: unchanged.
  KIMIA_REQUIRE(near(world.resolveSpawnHeight(Vec3{5.0, 0.12, 0.0}, 0.12, 10.0), 0.12, 1e-9));
  // Overlapping the block: raised to top + radius (+ margin).
  const f64 raised = world.resolveSpawnHeight(Vec3{0.0, 0.12, 0.0}, 0.12, 10.0);
  KIMIA_REQUIRE(raised > 1.1 && raised < 1.13);
  // A stack of dynamic crates: raised above the top crate (top at y = 2.0).
  DynamicBox bottom;
  bottom.position = Vec3{2.0, 0.5, 0.0};
  world.addDynamicBox(bottom);
  DynamicBox top;
  top.position = Vec3{2.0, 1.5, 0.0};
  world.addDynamicBox(top);
  const f64 stackRaised = world.resolveSpawnHeight(Vec3{2.0, 0.12, 0.0}, 0.12, 10.0);
  KIMIA_REQUIRE(stackRaised > 2.1 && stackRaised < 2.13);
  // The cap applies.
  KIMIA_REQUIRE(near(world.resolveSpawnHeight(Vec3{0.0, 0.12, 0.0}, 0.12, 1.05), 1.05, 1e-9));
}

KIMIA_TEST(physics_ids_and_removal) {
  PhysicsWorld world;
  const u32 first = world.addSphere(SphereBody{});
  const u32 second = world.addSphere(SphereBody{});
  KIMIA_REQUIRE(first == 1U && second == 2U);
  KIMIA_REQUIRE(world.sphere(0U) == nullptr);
  KIMIA_REQUIRE(world.removeSphere(first));
  KIMIA_REQUIRE(world.sphere(first) == nullptr);
  KIMIA_REQUIRE(world.sphere(second) != nullptr);
  KIMIA_REQUIRE(!world.removeSphere(first));
  const u32 third = world.addSphere(SphereBody{});
  KIMIA_REQUIRE(third == 3U);  // ids are never reused
  world.clear();
  KIMIA_REQUIRE(world.sphereCount() == 0U);
  KIMIA_REQUIRE(world.time() == 0.0);
}

// --- Character controller ---

KIMIA_TEST(physics_character_falls_and_lands_exactly) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{0.0, 1.7, 0.0});  // feet at 1.2 above the floor
  // Semi-implicit Euler free fall, closed form: feet(N) = 1.2 - g dt^2 N(N+1)/2.
  // The landing step is the first N with feet(N) <= 0.
  u32 expected = 0U;
  while (kG * kDt * kDt * static_cast<f64>(expected) * static_cast<f64>(expected + 1U) / 2.0 < 1.2) {
    ++expected;
  }
  u32 steps = 0U;
  while (world.character()->position.y > 0.5) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    ++steps;
    KIMIA_REQUIRE(steps < 1000U);
  }
  KIMIA_REQUIRE(steps == expected);
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5));  // feet exactly on the floor
  KIMIA_REQUIRE(near(world.character()->velocity.y, 0.0));
  KIMIA_REQUIRE(world.character()->onGround);
  world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5));  // stays grounded
}

KIMIA_TEST(physics_character_jump_reaches_apex_height) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  for (u32 i = 0; i < 5; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character()->onGround);
  KIMIA_REQUIRE(world.characterJump(1.2));   // v = sqrt(2 g h)
  KIMIA_REQUIRE(!world.characterJump(1.2));  // airborne: no double jump
  f64 maxFeet = 0.0;
  while (!world.character()->onGround) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    maxFeet = std::max(maxFeet, world.character()->position.y - 0.5);
  }
  // Gravity-first semi-implicit Euler (the engine's ordering), closed form:
  // feet(N) = dt*(N*v0 - g*dt*N*(N+1)/2); the last rising step is
  // N = floor(v0/(g*dt)).
  const f64 v0 = std::sqrt(2.0 * kG * 1.2);
  const u32 nApex = static_cast<u32>(std::floor(v0 / (kG * kDt)));
  const f64 apex = kDt * (static_cast<f64>(nApex) * v0 -
                          kG * kDt * static_cast<f64>(nApex) * static_cast<f64>(nApex + 1U) / 2.0);
  KIMIA_REQUIRE(std::abs(maxFeet - apex) < 1e-9);
  KIMIA_REQUIRE(apex < 1.2 && apex > 1.15);                 // discrete apex sits just under the ask
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5));  // landed back
}

KIMIA_TEST(physics_character_lands_on_a_crate_and_walks_off) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{0.0, 0.5, 0.0}, Vec3{0.5, 0.5, 0.5});  // top face at y = 1.0
  world.resetCharacter(Vec3{0.0, 3.0, 0.0});               // dropped above the crate
  for (u32 i = 0; i < 200; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character()->onGround);
  KIMIA_REQUIRE(near(world.character()->position.y, 1.5));  // feet on the top (1.0)
  // Walking off the edge drops the character to the floor.
  for (u32 i = 0; i < 240; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5));
  KIMIA_REQUIRE(world.character()->onGround);
}

KIMIA_TEST(physics_character_wall_blocks_and_slides) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.5, 0.0}, Vec3{0.25, 0.5, 3.0});  // wall: 0.5 thick in X
  world.resetCharacter(Vec3{0.0, 0.5, -1.0});
  u32 touched = 0U;
  // Walk diagonally into the wall: X stops at the face, Z slides along.
  for (u32 i = 0; i < 240; ++i) {
    world.moveCharacter(kDt, Vec3{1.0, 0.0, 1.0});
    touched = std::max(touched, world.character()->collisionCount);
  }
  KIMIA_REQUIRE(touched > 0U);  // the wall really blocked the character
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0 - 0.25 - 0.3, 1e-6));
  KIMIA_REQUIRE(near(world.character()->position.z, 1.0, 1e-6));  // slid two meters
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5, 1e-6));  // never left the floor
}

KIMIA_TEST(physics_a_character_walks_up_a_kerb) {
  // The street pitch has kerbs. A 25 cm one is stepped over, not walked into:
  // the character ends up standing on the kerb top with its feet on it.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 3.0});  // kerb, top face at y = 0.25
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  KIMIA_REQUIRE(world.character()->stepHeight > 0.25);  // it is a step, not a wall
  for (u32 i = 0; i < 120; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character()->onGround);
  KIMIA_REQUIRE(near(world.character()->position.y, 0.75, 1e-6));  // feet rest on 0.25
  KIMIA_REQUIRE(world.character()->position.x > 1.5);              // and it is on the kerb
  KIMIA_REQUIRE(world.character()->position.x < 2.5);
}

KIMIA_TEST(physics_a_character_is_stopped_by_a_wall_above_its_step_height) {
  // Half a meter: taller than kCharacterStepHeight, so it is a wall. The
  // character stays at the face instead of climbing it.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.25, 0.0}, Vec3{0.5, 0.25, 3.0});  // top face at y = 0.5
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  for (u32 i = 0; i < 240; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0 - 0.5 - 0.3, 1e-6));  // at the face
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5, 1e-6));              // still on the floor
}

KIMIA_TEST(physics_step_height_zero_walks_into_the_kerb_like_before) {
  // The switch that keeps the pre-phase-4 behaviour available: with
  // stepHeight = 0 the same kerb is a wall, which is what every older world
  // and the existing wall-slide tests get.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 3.0});
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  world.character()->stepHeight = 0.0;
  for (u32 i = 0; i < 240; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0 - 0.5 - 0.3, 1e-6));
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5, 1e-6));
}

KIMIA_TEST(physics_a_character_does_not_step_while_airborne) {
  // In mid-air a kerb is a wall: stepping is a grounded move, which is what
  // makes a jump feel like it has weight instead of vacuuming the character
  // over the next obstacle.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 3.0});  // kerb top at 0.25
  world.resetCharacter(Vec3{1.19, 0.6, 0.0});                  // feet at 0.1: in the air
  KIMIA_REQUIRE(!world.character()->onGround);
  world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(!world.character()->onGround);
  KIMIA_REQUIRE(world.character()->position.y <= 0.6 + 1e-9);  // never lifted
  KIMIA_REQUIRE(world.character()->position.y > 0.55);         // only gravity moved it
  KIMIA_REQUIRE(world.character()->position.x <= 1.2 + 1e-6);  // pushed back off the kerb
}

KIMIA_TEST(physics_a_character_does_not_step_without_headroom) {
  // Stepping needs room for the whole body at the raised position. A low beam
  // means the kerb stays a wall.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 3.0});  // kerb top at 0.25
  world.addBox(Vec3{1.0, 1.35, 0.0}, Vec3{1.5, 0.25, 0.5});    // beam: bottom at y = 1.1
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  for (u32 i = 0; i < 240; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0 - 0.5 - 0.3, 1e-6));
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5, 1e-6));
}

KIMIA_TEST(physics_a_character_walks_up_a_staircase) {
  // Static geometry is axis-aligned boxes, so a ramp is a staircase. Three
  // 25 cm steps in a row: the character climbs all three without jumping.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 2.0});  // top 0.25
  world.addBox(Vec3{3.0, 0.25, 0.0}, Vec3{0.5, 0.25, 2.0});    // top 0.50
  world.addBox(Vec3{4.0, 0.375, 0.0}, Vec3{0.5, 0.375, 2.0});  // top 0.75
  world.resetCharacter(Vec3{0.5, 0.5, 0.0});
  // 210 steps at 2 m/s = 3.5 m, which puts the character in the middle of the
  // third tread (it spans 3.5..4.5) without walking off the far end.
  for (u32 i = 0; i < 210; ++i) {
    world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
    KIMIA_REQUIRE(world.character()->onGround);                     // never fell, never flew
    KIMIA_REQUIRE(near(world.character()->position.z, 0.0, 1e-9));  // never shoved sideways
  }
  KIMIA_REQUIRE(near(world.character()->position.x, 4.0, 0.2));  // on the third tread
  KIMIA_REQUIRE(near(world.character()->position.y, 0.75 + 0.5, 1e-6));
}

KIMIA_TEST(physics_character_stops_at_dynamic_crate_face) {
  PhysicsWorld world;
  world.addPlane(0.0);
  DynamicBox crate;
  crate.position = Vec3{2.0, 0.5, 0.0};
  crate.halfExtents = Vec3{0.5, 0.5, 0.5};
  const u32 crateId = world.addDynamicBox(crate);
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  for (u32 i = 0; i < 120; ++i) world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
  // The crate is solid for the character; the game layer shoves it along.
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0 - 0.5 - 0.3, 1e-6));
  KIMIA_REQUIRE(near(world.dynamicBox(crateId)->position.x, 2.0, 1e-9));
  KIMIA_REQUIRE(near(world.character()->position.y, 0.5, 1e-6));
}

KIMIA_TEST(physics_character_high_fall_never_tunnels) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{0.0, 0.25, 0.0}, Vec3{0.5, 0.25, 0.5});  // a 0.5 tall slab below
  world.resetCharacter(Vec3{0.0, 20.0, 0.0});                // a 20 m drop
  f64 minFeet = 20.0;
  for (u32 i = 0; i < 2400; ++i) {  // 20 s: plenty for the capped fall
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    minFeet = std::min(minFeet, world.character()->position.y - 0.5);
  }
  KIMIA_REQUIRE(minFeet >= -1e-9);                          // never below the floor surface
  KIMIA_REQUIRE(near(world.character()->position.y, 1.0));  // resting on the slab (top 0.5)
  KIMIA_REQUIRE(world.character()->onGround);
}

// --- Wind (stage 20.5-b2) ---

KIMIA_TEST(physics_wind_vector_matches_speed_and_direction) {
  using kimia::makeWind;
  using kimia::Wind;
  // Direction 0 blows toward -Z (the aim-yaw convention), +pi/2 toward -X.
  const Wind north = makeWind(3.0, 0.0);
  KIMIA_REQUIRE(near(north.acceleration.x, 0.0));
  KIMIA_REQUIRE(near(north.acceleration.z, -3.0));
  KIMIA_REQUIRE(near(north.speed(), 3.0));
  KIMIA_REQUIRE(near(north.direction(), 0.0));
  const Wind left = makeWind(2.0, kimia::kPi * 0.5);
  KIMIA_REQUIRE(near(left.acceleration.x, -2.0, 1e-12));
  KIMIA_REQUIRE(near(left.acceleration.z, 0.0, 1e-12));
  KIMIA_REQUIRE(near(left.direction(), kimia::kPi * 0.5, 1e-12));
  // Calm is exactly inactive; over-strong wind is clamped, never refused.
  KIMIA_REQUIRE(!makeWind(0.0, 1.234).active());
  KIMIA_REQUIRE(near(makeWind(0.0, 1.234).speed(), 0.0));
  KIMIA_REQUIRE(near(makeWind(999.0, 0.0).speed(), kimia::kMaxWindAcceleration));
  KIMIA_REQUIRE(near(makeWind(-5.0, 0.0).speed(), 0.0));
}

KIMIA_TEST(physics_wind_deflects_an_airborne_ball_by_the_closed_form) {
  // A ball thrown straight up in a sideways wind drifts exactly like a body
  // under constant acceleration: x_N = a * dt^2 * N(N+1)/2 — the same closed
  // form the free-fall test uses, because wind IS gravity turned sideways.
  PhysicsWorld world;
  world.setWind(kimia::makeWind(4.0, kimia::kPi * 0.5));  // 4 m/s^2 toward -X
  SphereBody ball;
  ball.position = Vec3{0.0, 5.0, 0.0};
  ball.radius = 0.12;
  const u32 id = world.addSphere(ball);
  const u32 steps = 60U;  // 0.5 s of pure flight (it starts 5 m up)
  for (u32 i = 0; i < steps; ++i) world.step();
  const f64 n = static_cast<f64>(steps);
  const f64 expected = -4.0 * kDt * kDt * n * (n + 1.0) * 0.5;
  KIMIA_REQUIRE(near(world.sphere(id)->position.x, expected, 1e-9));
  KIMIA_REQUIRE(near(world.sphere(id)->position.z, 0.0, 1e-12));  // no cross-axis leak
  // Gravity is untouched by the wind.
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 5.0 - kG * kDt * kDt * n * (n + 1.0) * 0.5, 1e-9));
}

KIMIA_TEST(physics_wind_bends_a_rolling_putt_within_the_friction_budget) {
  // On the ground the breeze bends a rolling ball, but the push is capped by
  // the friction the turf supplies, so it can never out-run the surface.
  const auto driftOf = [](f64 windAccel, bool onGround) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setWind(kimia::makeWind(windAccel, kimia::kPi * 0.5));  // toward -X
    SphereBody ball;  // default golf tuning: friction 0.40, rolling 0.22
    ball.radius = 0.12;
    ball.position = Vec3{0.0, onGround ? 0.12 : 6.0, 0.0};
    ball.velocity = Vec3{0.0, 0.0, -4.0};
    const u32 id = world.addSphere(ball);
    for (u32 i = 0; i < 60U; ++i) world.step();  // 0.5 s
    return world.sphere(id)->position.x;
  };
  // A gentle 2 m/s^2 breeze: below the friction cap, so the ground push is
  // exactly kWindGroundFactor of the airborne one.
  const f64 rolling = driftOf(2.0, true);
  const f64 flying = driftOf(2.0, false);
  KIMIA_REQUIRE(rolling < -0.001);  // the putt really does bend
  KIMIA_REQUIRE(rolling > flying);  // less than the same shot in the air
  // The ground ball keeps kWindGroundFactor of the push and then loses part
  // of the sideways speed it gained to friction, so the measured ratio sits
  // just under the factor (0.252 with the golf tuning).
  KIMIA_REQUIRE(rolling / flying < kimia::kWindGroundFactor);
  KIMIA_REQUIRE(near(rolling / flying, 0.2522, 0.005));
  // The friction cap: the strongest legal gale cannot push the ball on the
  // ground harder than the surface friction it is fighting.
  const f64 gale = driftOf(kimia::kMaxWindAcceleration, true);
  const f64 cap = (0.40 + 0.22) * kG;  // the golf ball's friction budget
  const f64 n = 60.0;
  const f64 maxDrift = cap * kDt * kDt * n * (n + 1.0) * 0.5;
  KIMIA_REQUIRE(std::abs(gale) <= maxDrift + 1e-9);
}

KIMIA_TEST(physics_wind_never_creeps_a_resting_ball) {
  // The whole point of the airborne rule: a ball sitting on the ground must
  // not be blown across the course for ten minutes.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.setWind(kimia::makeWind(kimia::kMaxWindAcceleration, kimia::kPi * 0.5));  // the strongest legal gale
  SphereBody ball;
  ball.position = Vec3{0.0, 0.12, 0.0};
  ball.radius = 0.12;
  const u32 id = world.addSphere(ball);
  for (u32 i = 0; i < 1200U; ++i) world.step();  // 10 seconds
  KIMIA_REQUIRE(std::abs(world.sphere(id)->position.x) < 0.02);
  KIMIA_REQUIRE(near(world.sphere(id)->position.y, 0.12, 1e-6));
}

KIMIA_TEST(physics_wind_respects_the_body_wind_factor) {
  // windFactor 0 = immune (a heavy ball), 0.5 = half the drift.
  PhysicsWorld world;
  world.setWind(kimia::makeWind(4.0, kimia::kPi * 0.5));
  SphereBody immune;
  immune.position = Vec3{0.0, 5.0, 0.0};
  immune.windFactor = 0.0;
  SphereBody half;
  half.position = Vec3{0.0, 5.0, 10.0};  // far apart: they must not touch each other
  half.windFactor = 0.5;
  const u32 immuneId = world.addSphere(immune);
  const u32 halfId = world.addSphere(half);
  for (u32 i = 0; i < 60U; ++i) world.step();
  const f64 n = 60.0;
  const f64 full = -4.0 * kDt * kDt * n * (n + 1.0) * 0.5;
  KIMIA_REQUIRE(near(world.sphere(immuneId)->position.x, 0.0, 1e-12));
  KIMIA_REQUIRE(near(world.sphere(halfId)->position.x, full * 0.5, 1e-9));
  KIMIA_REQUIRE(near(world.sphere(halfId)->position.z, 10.0, 1e-12));
}

KIMIA_TEST(physics_wind_is_deterministic_across_host_rates) {
  // The same shot in the same wind must land on the same spot whether the
  // host runs at 60 or 120 fps — otherwise a record would be meaningless.
  const auto fly = [](f64 hostDt, u32 frames) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setWind(kimia::makeWind(3.5, 0.7));
    SphereBody ball;
    ball.position = Vec3{0.0, 0.12, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{2.0, 6.0, -1.0};
    const u32 id = world.addSphere(ball);
    for (u32 i = 0; i < frames; ++i) world.advance(hostDt);
    return world.sphere(id)->position;
  };
  const Vec3 at120 = fly(1.0 / 120.0, 240U);  // 2 s
  const Vec3 at60 = fly(1.0 / 60.0, 120U);    // 2 s
  KIMIA_REQUIRE(near(at120.x, at60.x, 1e-12));
  KIMIA_REQUIRE(near(at120.y, at60.y, 1e-12));
  KIMIA_REQUIRE(near(at120.z, at60.z, 1e-12));
}

KIMIA_TEST(physics_calm_world_is_bit_identical_to_no_wind_at_all) {
  // Regression guard: adding wind must not have changed a single number in
  // any existing world (every profile ships calm).
  const auto fly = [](bool setCalmWind) {
    PhysicsWorld world;
    world.addPlane(0.0);
    if (setCalmWind) world.setWind(kimia::makeWind(0.0, 1.1));
    SphereBody ball;
    ball.position = Vec3{0.0, 3.0, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{5.0, 0.0, -2.0};
    const u32 id = world.addSphere(ball);
    for (u32 i = 0; i < 600U; ++i) world.step();
    return world.sphere(id)->position;
  };
  const Vec3 untouched = fly(false);
  const Vec3 calm = fly(true);
  KIMIA_REQUIRE(untouched.x == calm.x);
  KIMIA_REQUIRE(untouched.y == calm.y);
  KIMIA_REQUIRE(untouched.z == calm.z);
}

// --- Stage 21: many characters ---

KIMIA_TEST(physics_characters_have_their_own_ids_and_teams) {
  PhysicsWorld world;
  world.addPlane(0.0);
  // Every world starts with exactly the player, character 1, team 0.
  KIMIA_REQUIRE(world.characterCount() == 1U);
  KIMIA_REQUIRE(world.characterIds().size() == 1U);
  KIMIA_REQUIRE(world.characterIds()[0] == kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(world.characterIds()[0] == 1U);
  KIMIA_REQUIRE(world.character() == world.characterById(1U));
  KIMIA_REQUIRE(world.character()->team == 0U);

  kimia::CharacterBody mate;
  mate.position = Vec3{2.0, 0.5, 0.0};
  mate.team = 1U;
  const u32 mateId = world.addCharacter(mate);
  kimia::CharacterBody foe;
  foe.position = Vec3{-2.0, 0.5, 0.0};
  foe.team = 2U;
  const u32 foeId = world.addCharacter(foe);
  KIMIA_REQUIRE(mateId == 2U);
  KIMIA_REQUIRE(foeId == 3U);
  KIMIA_REQUIRE(world.characterCount() == 3U);
  KIMIA_REQUIRE(world.characterById(mateId)->team == 1U);
  KIMIA_REQUIRE(world.characterById(foeId)->team == 2U);
  KIMIA_REQUIRE(near(world.characterById(foeId)->position.x, -2.0));

  // Characters must NOT eat the sphere/box ids: they are a separate space.
  // The plane above took body id 1, so the first sphere is still 2 — exactly
  // what it was before characters became plural.
  SphereBody ball;
  ball.position = Vec3{0.0, 2.0, 0.0};
  KIMIA_REQUIRE(world.addSphere(ball) == 2U);

  KIMIA_REQUIRE(world.removeCharacter(mateId));
  KIMIA_REQUIRE(!world.removeCharacter(mateId));  // gone already
  KIMIA_REQUIRE(world.characterCount() == 2U);
  KIMIA_REQUIRE(world.characterById(mateId) == nullptr);
  const std::vector<u32> ids = world.characterIds();  // ascending
  KIMIA_REQUIRE(ids.size() == 2U);
  KIMIA_REQUIRE(ids[0] == 1U);
  KIMIA_REQUIRE(ids[1] == 3U);
}

KIMIA_TEST(physics_a_character_cannot_walk_through_another_character) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  kimia::CharacterBody wallOfFlesh;
  wallOfFlesh.position = Vec3{1.2, 0.5, 0.0};  // 0.3 + 0.3 = 0.6 wide gap left
  const u32 blockerId = world.addCharacter(wallOfFlesh);
  // Walk right for a full second at 4 m/s: without a body in the way the
  // player would reach x = 4.0.
  for (u32 i = 0; i < 60U; ++i) world.moveCharacter(1.0 / 60.0, Vec3{4.0, 0.0, 0.0});
  const kimia::CharacterBody* player = world.character();
  // Stopped touching the blocker: centers exactly one full width apart.
  KIMIA_REQUIRE(near(player->position.x, 1.2 - 0.6, 1e-9));
  KIMIA_REQUIRE(player->position.x < 0.61);
  KIMIA_REQUIRE(player->collisionCount > 0U);
  // The blocker never moved — it is not pushed, it is solid.
  KIMIA_REQUIRE(near(world.characterById(blockerId)->position.x, 1.2));
}

KIMIA_TEST(physics_a_character_can_stand_on_another_characters_head) {
  PhysicsWorld world;
  world.addPlane(0.0);
  kimia::CharacterBody base;
  base.position = Vec3{0.0, 0.5, 0.0};  // top of the head at y = 1.0
  world.addCharacter(base);
  // Drop the player from above onto that head.
  world.resetCharacter(Vec3{0.0, 3.0, 0.0});
  for (u32 i = 0; i < 120U; ++i) world.moveCharacter(1.0 / 60.0, Vec3{0.0, 0.0, 0.0});
  const kimia::CharacterBody* player = world.character();
  // Feet on the head: center = head top (1.0) + half height (0.5) = 1.5.
  KIMIA_REQUIRE(near(player->position.y, 1.5, 1e-9));
  KIMIA_REQUIRE(player->onGround);
  KIMIA_REQUIRE(near(player->velocity.y, 0.0, 1e-9));
}

KIMIA_TEST(physics_clear_keeps_the_player_and_drops_the_extra_characters) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{1.0, 0.5, 2.0});
  kimia::CharacterBody mate;
  mate.team = 2U;
  world.addCharacter(mate);
  KIMIA_REQUIRE(world.characterCount() == 2U);
  world.clear();
  // Rebuilding the level keeps player 1 exactly where it stood.
  KIMIA_REQUIRE(world.characterCount() == 1U);
  KIMIA_REQUIRE(near(world.character()->position.x, 1.0));
  KIMIA_REQUIRE(near(world.character()->position.z, 2.0));
  // And the next spawn starts the extra ids over again at 2.
  KIMIA_REQUIRE(world.addCharacter(kimia::CharacterBody{}) == 2U);
}

// --- Stage 23: spin and the Magnus force ---

KIMIA_TEST(physics_side_spin_bends_a_flying_ball_and_no_spin_flies_straight) {
  const auto fly = [](f64 spinY) {
    PhysicsWorld world;
    world.addPlane(0.0);
    SphereBody ball;
    ball.position = Vec3{0.0, 1.0, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{0.0, 2.0, -8.0};  // struck down the pitch, toward -Z
    ball.spin = Vec3{0.0, spinY, 0.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 40U; ++i) world.step();
    return world.sphere(id)->position;
  };
  // No spin: dead straight, x stays exactly zero.
  const Vec3 straight = fly(0.0);
  KIMIA_REQUIRE(straight.x == 0.0);
  KIMIA_REQUIRE(straight.z < -1.0);
  // Spin one way bends one way, the other way bends the other, and by the
  // same amount — the force is symmetric.
  const Vec3 curled = fly(12.0);
  const Vec3 opposite = fly(-12.0);
  KIMIA_REQUIRE(curled.x < -0.05);
  KIMIA_REQUIRE(opposite.x > 0.05);
  KIMIA_REQUIRE(near(curled.x, -opposite.x, 1e-12));
  // The curl is a bend, not a teleport: it stays a fraction of the travel.
  KIMIA_REQUIRE(std::abs(curled.x) < std::abs(curled.z) * 0.5);
}

KIMIA_TEST(physics_spin_decays_in_the_air_and_is_scrubbed_off_by_the_ground) {
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 4.0, 0.0};
  ball.radius = 0.12;
  ball.velocity = Vec3{0.0, 0.0, -4.0};
  ball.spin = Vec3{0.0, 20.0, 0.0};
  const kimia::u32 id = world.addSphere(ball);
  world.step();
  // One step in the air: spin drops by exactly the air decay factor.
  const f64 dt = 1.0 / 120.0;
  KIMIA_REQUIRE(near(world.sphere(id)->spin.y, 20.0 * (1.0 - kimia::kSpinAirDecay * dt), 1e-12));
  KIMIA_REQUIRE(world.sphere(id)->spin.y < 20.0);
  // Land it: the turf takes most of the spin away at the first contact.
  for (kimia::u32 i = 0; i < 240U; ++i) world.step();
  KIMIA_REQUIRE(world.sphere(id)->position.y <= 0.13);
  KIMIA_REQUIRE(std::abs(world.sphere(id)->spin.y) < 1.0);
}

KIMIA_TEST(physics_a_ball_immune_to_magnus_never_curls) {
  // magnusFactor 0 must be bit-identical to having no spin at all: this is
  // the guard that every existing world is untouched by stage 23.
  const auto fly = [](f64 factor, f64 spinY) {
    PhysicsWorld world;
    world.addPlane(0.0);
    SphereBody ball;
    ball.position = Vec3{0.0, 2.0, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{1.0, 1.0, -6.0};
    ball.spin = Vec3{0.0, spinY, 0.0};
    ball.magnusFactor = factor;
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 100U; ++i) world.step();
    return world.sphere(id)->position;
  };
  const Vec3 immune = fly(0.0, 18.0);
  const Vec3 spinless = fly(1.0, 0.0);
  KIMIA_REQUIRE(immune.x == spinless.x);
  KIMIA_REQUIRE(immune.y == spinless.y);
  KIMIA_REQUIRE(immune.z == spinless.z);
}

// --- Stage 24: a wet surface ---

KIMIA_TEST(physics_a_wet_pitch_lets_the_ball_run_further) {
  const auto roll = [](f64 wetness) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setWetness(wetness);
    SphereBody ball;
    ball.position = Vec3{0.0, 0.12, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{4.0, 0.0, 0.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 600U; ++i) world.step();
    return world.sphere(id)->position.x;
  };
  const f64 dry = roll(0.0);
  const f64 damp = roll(0.5);
  const f64 soaked = roll(1.0);
  // Wetter always means further, and it is a real difference, not noise.
  KIMIA_REQUIRE(damp > dry + 0.05);
  KIMIA_REQUIRE(soaked > damp + 0.05);
  // But never frictionless: even soaked, the ball stops inside the range a
  // 4 m/s roll should manage. (kWetMinGrip keeps a third of the grip.)
  KIMIA_REQUIRE(soaked < dry * 4.0);
}

KIMIA_TEST(physics_grip_factor_is_exact_and_dry_is_untouched) {
  PhysicsWorld world;
  // Dry must be EXACTLY 1.0: this is the guard that a dry world behaves
  // bit-identically to the engine before weather existed.
  KIMIA_REQUIRE(world.wetness() == 0.0);
  KIMIA_REQUIRE(world.gripFactor() == 1.0);
  // Soaked keeps exactly kWetMinGrip.
  world.setWetness(1.0);
  KIMIA_REQUIRE(near(world.gripFactor(), kimia::kWetMinGrip, 1e-12));
  KIMIA_REQUIRE(near(world.gripFactor(), 0.35, 1e-12));
  // Half wet is exactly half way between.
  world.setWetness(0.5);
  KIMIA_REQUIRE(near(world.gripFactor(), 1.0 - 0.65 * 0.5, 1e-12));
  KIMIA_REQUIRE(near(world.gripFactor(), 0.675, 1e-12));
  // And it clamps.
  world.setWetness(5.0);
  KIMIA_REQUIRE(world.wetness() == 1.0);
  world.setWetness(-5.0);
  KIMIA_REQUIRE(world.wetness() == 0.0);
  KIMIA_REQUIRE(world.gripFactor() == 1.0);
}

KIMIA_TEST(physics_dry_weather_changes_nothing_at_all) {
  // Two identical rolls, one on a world that never heard of wetness and one
  // explicitly set dry: the positions must match to the last bit.
  const auto roll = [](bool touchWetness) {
    PhysicsWorld world;
    world.addPlane(0.0);
    if (touchWetness) world.setWetness(0.0);
    SphereBody ball;
    ball.position = Vec3{0.0, 0.5, 0.0};
    ball.radius = 0.12;
    ball.velocity = Vec3{3.0, 0.0, -2.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 300U; ++i) world.step();
    return world.sphere(id)->position;
  };
  const Vec3 untouched = roll(false);
  const Vec3 explicitDry = roll(true);
  KIMIA_REQUIRE(untouched.x == explicitDry.x);
  KIMIA_REQUIRE(untouched.y == explicitDry.y);
  KIMIA_REQUIRE(untouched.z == explicitDry.z);
}

// --- Stage 36: continuous collision for fast balls ---

KIMIA_TEST(physics_a_fast_ball_cannot_pass_through_a_thin_post) {
  // The post is 12 cm thick and the ball is 22 cm across, but at 60 m/s the ball
  // travels half a metre per step — so the discrete test only notices the post if
  // a step boundary happens to land inside it. The post sits at x = 5.25 here so
  // that it does NOT: the samples are x = 5.0, 5.5, 6.0 … and the ball used to
  // sail through the wood. Both directions of the same test are below: with CCD
  // it cannot, without CCD it does.
  const auto shoot = [](bool ccd) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setCcdEnabled(ccd);
    world.addBox(Vec3{5.25, 1.0, 0.0}, Vec3{0.06, 1.0, 3.0});  // a goal post
    SphereBody ball;
    ball.position = Vec3{0.0, 0.11, 0.0};
    ball.radius = 0.11;
    ball.velocity = Vec3{60.0, 0.0, 0.0};  // 0.5 m per step
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 40U; ++i) world.step();
    return *world.sphere(id);
  };
  // And it is ON in a world nobody configured: the sweep is the default, not a
  // feature someone has to remember to switch on.
  PhysicsWorld fresh;
  KIMIA_REQUIRE(fresh.ccdEnabled());
  const kimia::SphereBody withCcd = shoot(true);
  KIMIA_REQUIRE(withCcd.position.x < 5.25);  // stopped by the post
  KIMIA_REQUIRE(withCcd.velocity.x < 0.0);   // and sent back
  // What the sweep is worth, measured rather than asserted in a comment.
  const kimia::SphereBody withoutCcd = shoot(false);
  KIMIA_REQUIRE(withoutCcd.position.x > 6.0);  // straight through, on the far side
  KIMIA_REQUIRE(withoutCcd.velocity.x > 0.0);  // never touched anything
}

KIMIA_TEST(physics_ccd_only_engages_for_fast_movement) {
  // The threshold is the compatibility guarantee: a ball that moves less than
  // half its radius in a step takes the old discrete path and produces the old
  // numbers, bit for bit. So slow worlds are untouched and the sweep's cost is
  // paid only when a ball is genuinely fast.
  const auto roll = [](bool ccd) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setCcdEnabled(ccd);
    SphereBody ball;
    ball.position = Vec3{0.0, 0.2, 0.0};
    ball.radius = 0.11;
    ball.velocity = Vec3{1.0, 0.0, -1.0};  // 1.4 m/s: slow
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 300U; ++i) world.step();
    return Vec3{world.sphere(id)->position.x, world.sphere(id)->position.y, world.sphere(id)->position.z};
  };
  const Vec3 swept = roll(true);
  const Vec3 discrete = roll(false);
  KIMIA_REQUIRE(swept.x == discrete.x);  // identical bits, not merely close
  KIMIA_REQUIRE(swept.y == discrete.y);
  KIMIA_REQUIRE(swept.z == discrete.z);

  PhysicsWorld fast;
  fast.addPlane(0.0);
  SphereBody bullet;
  bullet.position = Vec3{0.0, 0.5, 0.0};
  bullet.radius = 0.11;
  bullet.velocity = Vec3{40.0, 0.0, 0.0};
  fast.addSphere(bullet);
  fast.resetStats();
  fast.step();
  KIMIA_REQUIRE(fast.stats().ccdSweeps == 1U);  // the fast ball was swept
  fast.resetStats();
  SphereBody slow;
  slow.position = Vec3{0.0, 0.5, 0.0};
  slow.radius = 0.11;
  slow.velocity = Vec3{0.5, 0.0, 0.0};
  fast.addSphere(slow);
  fast.step();
  KIMIA_REQUIRE(fast.stats().ccdSweeps == 1U);  // still only the fast one
}

KIMIA_TEST(physics_a_fast_ball_hits_the_ground_exactly_on_the_surface) {
  // A ball falling 30 m/s used to be caught only after it was already inside the
  // floor, and shoved back out over the next iterations. Swept, the bounce
  // happens at the surface: the ball never goes under it at all.
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 5.0, 0.0};
  ball.radius = 0.11;
  ball.restitution = 0.5;
  ball.velocity = Vec3{0.0, -30.0, 0.0};
  const kimia::u32 id = world.addSphere(ball);
  f64 lowest = 5.0;
  for (kimia::u32 i = 0; i < 240U; ++i) {
    world.step();
    lowest = std::min(lowest, world.sphere(id)->position.y);
  }
  KIMIA_REQUIRE(lowest >= ball.radius - 1e-9);        // never below the surface
  KIMIA_REQUIRE(world.sphere(id)->position.y > 1.0);  // and it bounced back up
}

KIMIA_TEST(physics_ccd_keeps_a_shot_on_the_same_side_at_60_and_120_hz) {
  // Frame-rate independence is the whole point: at 60 Hz the ball travels a full
  // metre per step, at 120 Hz half of that, and neither may put it through the
  // post. Only the outcome is compared (a bounce happens at a slightly different
  // instant at a different step size), never the intermediate numbers.
  const auto shootAt = [](f64 fixedDt) {
    PhysicsWorld world(fixedDt);
    world.addPlane(0.0);
    world.addBox(Vec3{5.25, 1.0, 0.0}, Vec3{0.06, 1.0, 3.0});
    SphereBody ball;
    ball.position = Vec3{0.0, 0.11, 0.0};
    ball.radius = 0.11;
    ball.velocity = Vec3{60.0, 0.0, 0.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 80U; ++i) world.step();
    return *world.sphere(id);
  };
  const kimia::SphereBody at60 = shootAt(1.0 / 60.0);
  const kimia::SphereBody at120 = shootAt(1.0 / 120.0);
  KIMIA_REQUIRE(at60.position.x < 5.25 && at120.position.x < 5.25);
  KIMIA_REQUIRE(at60.velocity.x < 0.0 && at120.velocity.x < 0.0);
}

KIMIA_TEST(physics_ccd_lets_a_shot_hit_the_post_then_the_ground) {
  // Two impacts inside ONE step is the case a single-resolution sweep gets
  // wrong: the ball would be parked on the first surface with the rest of the
  // step unspent — or worse, left inside the floor. This ball is low and fast
  // and heading down, so the floor and the post are both inside the same step.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{3.0, 0.75, 0.0}, Vec3{0.06, 0.75, 3.0});  // a post, 1.5 m tall
  SphereBody ball;
  ball.position = Vec3{2.7, 0.35, 0.0};
  ball.radius = 0.11;
  ball.velocity = Vec3{40.0, -60.0, 0.0};  // at the post and into the ground
  const kimia::u32 id = world.addSphere(ball);
  world.resetStats();
  world.step();                                // the one step both impacts live in
  KIMIA_REQUIRE(world.stats().ccdHits == 2U);  // both surfaces, one step
  const kimia::SphereBody after = *world.sphere(id);
  KIMIA_REQUIRE(after.position.x < 3.0);                  // stayed on the near side
  KIMIA_REQUIRE(after.position.y >= ball.radius - 1e-9);  // and never sank through the floor
  // It survives the rest of the second too: nothing here may tunnel.
  for (kimia::u32 i = 0; i < 120U; ++i) {
    world.step();
    KIMIA_REQUIRE(world.sphere(id)->position.y >= ball.radius - 1e-9);
    KIMIA_REQUIRE(world.sphere(id)->position.x < 3.0);
  }
}

// --- Stage 35: surface materials ---

KIMIA_TEST(physics_the_default_material_is_the_old_behaviour_exactly) {
  // The whole compatibility promise in one test: a world that never sets a
  // material must be bit-for-bit the world this engine had before materials
  // existed. Setting the neutral material explicitly may not change one bit.
  const auto roll = [](bool touchMaterial) {
    PhysicsWorld world;
    world.addPlane(0.0);
    if (touchMaterial) world.setSurfaceMaterial(kimia::SurfaceMaterial{1.0, 1.0});
    SphereBody ball;
    ball.position = Vec3{0.0, 0.5, 0.0};
    ball.radius = 0.12;
    ball.restitution = 0.6;
    ball.velocity = Vec3{3.0, 2.0, -2.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 400U; ++i) world.step();
    return world.sphere(id)->position;
  };
  const Vec3 untouched = roll(false);
  const Vec3 neutral = roll(true);
  KIMIA_REQUIRE(untouched.x == neutral.x);
  KIMIA_REQUIRE(untouched.y == neutral.y);
  KIMIA_REQUIRE(untouched.z == neutral.z);
}

KIMIA_TEST(physics_a_slick_pitch_lets_the_ball_run_and_a_grippy_one_stops_it) {
  // Same kick, three pitches. This is the point of the material: the pitch
  // decides how far a pass travels, and it does so through the ground contact.
  const auto roll = [](const kimia::SurfaceMaterial& material) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setSurfaceMaterial(material);
    SphereBody ball;
    ball.position = Vec3{0.0, 0.2, 0.0};
    ball.radius = 0.11;
    ball.velocity = Vec3{0.0, 0.0, -6.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < 600U; ++i) world.step();  // five seconds
    return -world.sphere(id)->position.z;                // metres travelled
  };
  const f64 grass = roll(kimia::SurfaceMaterial{1.0, 1.0});
  const f64 asphalt = roll(kimia::SurfaceMaterial{0.62, 1.18});
  const f64 sand = roll(kimia::SurfaceMaterial{2.60, 0.55});
  KIMIA_REQUIRE(grass > 1.0);            // the reference roll really travels
  KIMIA_REQUIRE(sand < grass * 0.75);    // sand kills it
  KIMIA_REQUIRE(asphalt > grass * 1.5);  // asphalt lets it run
}

KIMIA_TEST(physics_a_bouncy_pitch_gives_the_ball_more_back) {
  // Drop the same ball on two pitches and measure the rebound apex.
  const auto apexAfterFirstBounce = [](const kimia::SurfaceMaterial& material) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setSurfaceMaterial(material);
    SphereBody ball;
    ball.position = Vec3{0.0, 3.0, 0.0};
    ball.radius = 0.11;
    ball.restitution = 0.55;
    const kimia::u32 id = world.addSphere(ball);
    bool bounced = false;
    f64 apex = 0.0;
    for (kimia::u32 i = 0; i < 900U; ++i) {
      world.step();
      const f64 y = world.sphere(id)->position.y;
      if (!bounced && world.sphere(id)->velocity.y > 0.0) bounced = true;  // it just left the ground
      if (bounced) apex = std::max(apex, y);
      if (bounced && world.sphere(id)->velocity.y < 0.0) break;  // on the way down again
    }
    return apex;
  };
  const f64 grass = apexAfterFirstBounce(kimia::SurfaceMaterial{1.0, 1.0});
  const f64 metal = apexAfterFirstBounce(kimia::SurfaceMaterial{0.40, 1.45});
  const f64 sand = apexAfterFirstBounce(kimia::SurfaceMaterial{2.60, 0.55});
  KIMIA_REQUIRE(metal > grass * 1.05);  // a drain cover is livelier
  KIMIA_REQUIRE(sand < grass * 0.9);    // a sandlot swallows it
}

KIMIA_TEST(physics_material_and_weather_stack_deterministically) {
  // Both multipliers apply to the same contact, and the pair is still stable
  // across host frame rates: same world at 60 Hz and at 120 Hz ends in the
  // same place. Wet asphalt is slicker than dry asphalt, and both are slicker
  // than wet grass.
  const auto roll = [](const kimia::SurfaceMaterial& material, f64 wetness, u32 steps) {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setSurfaceMaterial(material);
    world.setWetness(wetness);
    SphereBody ball;
    ball.position = Vec3{0.0, 0.2, 0.0};
    ball.radius = 0.11;
    ball.velocity = Vec3{0.0, 0.0, -6.0};
    const kimia::u32 id = world.addSphere(ball);
    for (kimia::u32 i = 0; i < steps; ++i) world.step();
    return world.sphere(id)->position;
  };
  const Vec3 dryAsphalt = roll(kimia::SurfaceMaterial{0.62, 1.18}, 0.0, 600U);
  const Vec3 wetAsphalt = roll(kimia::SurfaceMaterial{0.62, 1.18}, 0.9, 600U);
  const Vec3 wetGrass = roll(kimia::SurfaceMaterial{1.0, 1.0}, 0.9, 600U);
  KIMIA_REQUIRE(wetAsphalt.z < dryAsphalt.z);  // a wet street is slicker
  KIMIA_REQUIRE(wetAsphalt.z < wetGrass.z);    // and asphalt beats grass, wet or not
  const Vec3 twice = roll(kimia::SurfaceMaterial{0.62, 1.18}, 0.9, 1200U);
  KIMIA_REQUIRE(twice.x == wetAsphalt.x && twice.y == wetAsphalt.y && twice.z == wetAsphalt.z);
}

// --- Stage 30: raycasting ---

KIMIA_TEST(physics_raycast_hits_the_nearest_box_with_the_right_normal) {
  PhysicsWorld world;
  // Every PhysicsWorld ships with character 1 (the player) at the origin,
  // so a ray fired from there starts inside a body. Move it out of the way.
  world.character()->position = Vec3{0.0, 50.0, 0.0};
  // Two boxes in a line: a ray must stop at the FIRST one.
  const u32 nearBox = world.addBox(Vec3{0.0, 0.0, 5.0}, Vec3{1.0, 1.0, 1.0});
  world.addBox(Vec3{0.0, 0.0, 12.0}, Vec3{1.0, 1.0, 1.0});

  const PhysicsWorld::RayHit hit = world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(hit.hit);
  KIMIA_REQUIRE(hit.box == nearBox);
  KIMIA_REQUIRE(hit.character == 0U);
  // The near face of the first box is at z = 4.
  KIMIA_REQUIRE(near(hit.distance, 4.0, 1e-9));
  KIMIA_REQUIRE(near(hit.point.z, 4.0, 1e-9));
  // Struck on the face pointing back at the shooter.
  KIMIA_REQUIRE(near(hit.normal.z, -1.0, 1e-9));

  // A ray pointing the other way hits nothing at all.
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, -1.0}, 50.0).hit);
  // Nor does one that stops short.
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 3.0).hit);
  // A ray that misses sideways finds nothing.
  KIMIA_REQUIRE(!world.raycast(Vec3{9.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0).hit);
}

KIMIA_TEST(physics_raycast_finds_characters_and_skips_the_shooter) {
  PhysicsWorld world;
  // Character 1 always exists; make IT the shooter rather than adding a
  // second body on top of it.
  const u32 me = kimia::kPrimaryCharacter;
  world.character()->position = Vec3{0.0, 0.5, 0.0};
  kimia::CharacterBody target;
  target.position = Vec3{0.0, 0.5, 6.0};
  const u32 them = world.addCharacter(target);

  // Firing from inside my own body must not hit me.
  const PhysicsWorld::RayHit hit = world.raycast(Vec3{0.0, 0.5, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0, me);
  KIMIA_REQUIRE(hit.hit);
  KIMIA_REQUIRE(hit.character == them);
  KIMIA_REQUIRE(hit.box == 0U);
  // Default half extents are 0.3 deep, so the near face is at z = 5.7.
  KIMIA_REQUIRE(near(hit.distance, 5.7, 1e-9));

  // Without the ignore, the shooter's own body is the nearest thing.
  const PhysicsWorld::RayHit self = world.raycast(Vec3{0.0, 0.5, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(self.hit);
  KIMIA_REQUIRE(self.character == me);
}

KIMIA_TEST(physics_raycast_stops_at_cover_between_shooter_and_target) {
  // The whole point of cover: a wall in the way means the shot does not
  // reach the man behind it.
  PhysicsWorld world;
  world.character()->position = Vec3{0.0, 50.0, 0.0};  // the built-in player, out of the way
  kimia::CharacterBody target;
  target.position = Vec3{0.0, 0.5, 10.0};
  const u32 them = world.addCharacter(target);
  KIMIA_REQUIRE(world.raycast(Vec3{0.0, 0.5, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0).character == them);

  const u32 wall = world.addBox(Vec3{0.0, 0.5, 5.0}, Vec3{2.0, 2.0, 0.5});
  const PhysicsWorld::RayHit blocked = world.raycast(Vec3{0.0, 0.5, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(blocked.hit);
  KIMIA_REQUIRE(blocked.box == wall);
  KIMIA_REQUIRE(blocked.character == 0U);  // the target is safe behind it
  KIMIA_REQUIRE(blocked.distance < 5.0);
}

KIMIA_TEST(physics_raycast_grid_matches_brute_force_scan) {
  // Stage 54: raycast() indexes static boxes in a uniform XZ grid. The
  // grid is an optimisation ONLY if its answers are identical to the
  // brute-force scan it replaced — same nearest hit, same id, same
  // tie-breaking. This test recomputes the expected answer with an
  // independent slab walk over every box (in id order) plus the ground
  // plane, and compares thousands of deterministic rays against it.
  PhysicsWorld world;
  world.character()->position = Vec3{1e6, 1e6, 1e6};  // the built-in player, out of the way
  world.addPlane(0.0);

  struct BoxSpec {
    u32 id;
    Vec3 center;
    Vec3 half;
  };
  std::vector<BoxSpec> boxes;
  u32 lcg = 0x1234567U;  // deterministic LCG; no <random> state to seed
  const auto nextUnit = [&]() {
    lcg = lcg * 1664525U + 1013904223U;
    return static_cast<f64>(lcg >> 8U) / 16777216.0;  // [0, 1)
  };
  for (int i = 0; i < 600; ++i) {
    const Vec3 center{-120.0 + nextUnit() * 240.0, nextUnit() * 6.0, -120.0 + nextUnit() * 240.0};
    const Vec3 half{0.1 + nextUnit() * 3.0, 0.1 + nextUnit() * 2.0, 0.1 + nextUnit() * 3.0};
    boxes.push_back(BoxSpec{world.addBox(center, half), center, half});
  }
  // Edge shapes: a giant slab (oversized for the grid, so it takes the
  // always-tested side list), a box whose edges lie exactly on 4 m cell
  // borders, and one straddling negative cells.
  boxes.push_back(BoxSpec{world.addBox(Vec3{0.0, -1.0, 0.0}, Vec3{200.0, 1.0, 200.0}), Vec3{0.0, -1.0, 0.0},
                         Vec3{200.0, 1.0, 200.0}});
  boxes.push_back(BoxSpec{world.addBox(Vec3{8.0, 1.0, 8.0}, Vec3{4.0, 1.0, 4.0}), Vec3{8.0, 1.0, 8.0},
                         Vec3{4.0, 1.0, 4.0}});
  boxes.push_back(BoxSpec{world.addBox(Vec3{-9.0, 2.0, -9.0}, Vec3{5.0, 2.0, 5.0}), Vec3{-9.0, 2.0, -9.0},
                         Vec3{5.0, 2.0, 5.0}});

  // Independent reference slab test: the same contract rayBox implements
  // (nearest entry, entry-face normal, origin-inside reports distance 0).
  const auto slabHit = [](const Vec3& o, const Vec3& d, const Vec3& c, const Vec3& h, f64 maxD, f64& outDist,
                          Vec3& outNormal) {
    f64 nearest = 0.0;
    f64 farthest = maxD;
    i32 nearAxis = 0;
    f64 nearSign = 0.0;
    const f64 oa[3] = {o.x, o.y, o.z};
    const f64 da[3] = {d.x, d.y, d.z};
    const f64 ca[3] = {c.x, c.y, c.z};
    const f64 ha[3] = {h.x, h.y, h.z};
    for (i32 axis = 0; axis < 3; ++axis) {
      const f64 lo = ca[axis] - ha[axis];
      const f64 hi = ca[axis] + ha[axis];
      if (std::abs(da[axis]) < 1e-12) {
        if (oa[axis] < lo || oa[axis] > hi) return false;
        continue;
      }
      const f64 inv = 1.0 / da[axis];
      f64 t1 = (lo - oa[axis]) * inv;
      f64 t2 = (hi - oa[axis]) * inv;
      f64 sign = -1.0;
      if (t1 > t2) {
        const f64 tmp = t1;
        t1 = t2;
        t2 = tmp;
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
    outDist = nearest;
    outNormal = Vec3{0.0, 0.0, 0.0};
    if (nearAxis == 0)
      outNormal.x = nearSign;
    else if (nearAxis == 1)
      outNormal.y = nearSign;
    else
      outNormal.z = nearSign;
    return true;
  };

  const f64 maxDistances[] = {0.5, 5.0, 50.0, 500.0};
  for (int rayIndex = 0; rayIndex < 4000; ++rayIndex) {
    const Vec3 origin{-120.0 + nextUnit() * 240.0, nextUnit() * 8.0, -120.0 + nextUnit() * 240.0};
    Vec3 dir{nextUnit() * 2.0 - 1.0, (rayIndex % 3 == 0) ? -1.0 : nextUnit() * 2.0 - 1.0,
             nextUnit() * 2.0 - 1.0};
    if (dir.lengthSquared() < 1e-6) dir = Vec3{0.0, -1.0, 0.0};
    const f64 maxDistance = maxDistances[rayIndex % 4];
    // Mirror raycast()'s own normalization (multiply by the reciprocal,
    // not Vec3::normalized's per-component divide): at ULP level the two
    // differ, and coplanar faces (the slab top == the plane) tie-break on
    // exactly those bits.
    const Vec3 ray = dir * (1.0 / dir.length());

    // Reference answer: boxes in id order (first nearest wins ties),
    // then the ground plane (strictly nearer replaces).
    bool refHit = false;
    f64 refDist = 0.0;
    u32 refBox = 0U;
    bool refGround = false;
    Vec3 refNormal{0.0, 0.0, 0.0};
    for (const BoxSpec& box : boxes) {
      f64 d = 0.0;
      Vec3 n{0.0, 0.0, 0.0};
      if (!slabHit(origin, ray, box.center, box.half, maxDistance, d, n)) continue;
      if (refHit && d >= refDist) continue;
      refHit = true;
      refDist = d;
      refBox = box.id;
      refGround = false;
      refNormal = n;
    }
    if (std::abs(ray.y) > 1e-12) {
      const f64 d = -origin.y / ray.y;  // plane y = 0, normal +Y
      if (d >= 0.0 && d <= maxDistance && !(refHit && d >= refDist)) {
        refHit = true;
        refDist = d;
        refBox = 0U;
        refGround = true;
        refNormal = Vec3{0.0, 1.0, 0.0};
      }
    }

    const PhysicsWorld::RayHit hit = world.raycast(origin, dir, maxDistance);
    KIMIA_REQUIRE(hit.hit == refHit);
    KIMIA_REQUIRE(hit.character == 0U);
    if (refHit) {
      KIMIA_REQUIRE(hit.box == refBox);
      KIMIA_REQUIRE(hit.ground == refGround);
      KIMIA_REQUIRE(near(hit.distance, refDist, 1e-9));
      const Vec3 expectedPoint = origin + ray * refDist;
      KIMIA_REQUIRE(near(hit.point.x, expectedPoint.x, 1e-9));
      KIMIA_REQUIRE(near(hit.point.y, expectedPoint.y, 1e-9));
      KIMIA_REQUIRE(near(hit.point.z, expectedPoint.z, 1e-9));
      KIMIA_REQUIRE(near(hit.normal.x, refNormal.x, 1e-9));
      KIMIA_REQUIRE(near(hit.normal.y, refNormal.y, 1e-9));
      KIMIA_REQUIRE(near(hit.normal.z, refNormal.z, 1e-9));
    }
  }
}

KIMIA_TEST(physics_raycast_grid_survives_clear_and_oversized_boxes) {
  // Stage 54: clear() must take the grid with it (no answering from a
  // dead box's cells), and a box too large to index still answers rays
  // through the always-tested oversized list.
  PhysicsWorld world;
  world.character()->position = Vec3{0.0, 500.0, 0.0};
  world.addBox(Vec3{0.0, 0.0, 5.0}, Vec3{1.0, 1.0, 1.0});
  world.clear();
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0).hit);
  const u32 rebuilt = world.addBox(Vec3{0.0, 0.0, 5.0}, Vec3{1.0, 1.0, 1.0});
  const PhysicsWorld::RayHit hit = world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(hit.hit && hit.box == rebuilt);

  world.clear();
  const u32 slab = world.addBox(Vec3{0.0, -1.0, 0.0}, Vec3{500.0, 1.0, 500.0});
  const PhysicsWorld::RayHit down = world.raycast(Vec3{3.0, 4.0, 3.0}, Vec3{0.0, -1.0, 0.0}, 50.0);
  KIMIA_REQUIRE(down.hit && down.box == slab);
  KIMIA_REQUIRE(near(down.distance, 4.0, 1e-9));  // the slab's top is y = 0
}

KIMIA_TEST(physics_remove_box_unregisters_grid_and_oversized_boxes) {
  // Stage 55: removeBox is the primitive incremental world sync stands
  // on. It must undo registration exactly — an indexed box leaves its
  // cells, an oversized box leaves the side list — and must refuse ids
  // that are not live boxes instead of corrupting either structure. A
  // box added later at the same spot is a new box with a fresh id, so
  // remaining boxes keep their rebuild-relative order.
  PhysicsWorld world;
  world.character()->position = Vec3{0.0, 500.0, 0.0};
  world.addPlane(0.0);
  const u32 nearBox = world.addBox(Vec3{0.0, 0.0, 5.0}, Vec3{1.0, 1.0, 1.0});
  const u32 farBox = world.addBox(Vec3{0.0, 0.0, 12.0}, Vec3{1.0, 1.0, 1.0});
  const u32 slab = world.addBox(Vec3{0.0, 2.0, 0.0}, Vec3{500.0, 1.0, 500.0});

  const PhysicsWorld::RayHit first = world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(first.hit && first.box == nearBox);
  KIMIA_REQUIRE(near(first.distance, 4.0, 1e-9));

  // Removing the near box unregisters it: the same shot now reaches the
  // far box, at exactly the far box's entry distance.
  KIMIA_REQUIRE(world.removeBox(nearBox));
  const PhysicsWorld::RayHit second = world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(second.hit && second.box == farBox);
  KIMIA_REQUIRE(near(second.distance, 11.0, 1e-9));

  // A removed id is dead: removing it again, or an id that never lived,
  // is a refusal, not a corruption.
  KIMIA_REQUIRE(!world.removeBox(nearBox));
  KIMIA_REQUIRE(!world.removeBox(0U));
  KIMIA_REQUIRE(!world.removeBox(999999U));

  // The oversized side list unwinds the same way: the downward shot
  // meets the slab's top at y=3 until removal, then falls to the plane.
  const PhysicsWorld::RayHit down = world.raycast(Vec3{3.0, 6.0, 3.0}, Vec3{0.0, -1.0, 0.0}, 50.0);
  KIMIA_REQUIRE(down.hit && down.box == slab && near(down.point.y, 3.0, 1e-9));
  KIMIA_REQUIRE(world.removeBox(slab));
  const PhysicsWorld::RayHit through = world.raycast(Vec3{3.0, 6.0, 3.0}, Vec3{0.0, -1.0, 0.0}, 50.0);
  KIMIA_REQUIRE(through.hit && through.ground && near(through.point.y, 0.0, 1e-9));

  // A box added at the removed box's old spot is a NEW box: fresh id,
  // hits exactly where the old one did.
  const u32 replacement = world.addBox(Vec3{0.0, 0.0, 5.0}, Vec3{1.0, 1.0, 1.0});
  KIMIA_REQUIRE(replacement != nearBox);
  const PhysicsWorld::RayHit third = world.raycast(Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 50.0);
  KIMIA_REQUIRE(third.hit && third.box == replacement && near(third.distance, 4.0, 1e-9));
}

KIMIA_TEST(physics_raycast_finds_the_ground_and_ignores_a_zero_ray) {
  PhysicsWorld world;
  world.character()->position = Vec3{99.0, 0.5, 99.0};  // the built-in player, far aside
  world.addPlane(0.0);
  // Firing down at 45 degrees from 3 m up meets the floor 3 m along.
  const PhysicsWorld::RayHit down = world.raycast(Vec3{0.0, 3.0, 0.0}, Vec3{0.0, -1.0, 1.0}, 50.0);
  KIMIA_REQUIRE(down.hit);
  KIMIA_REQUIRE(down.ground);
  KIMIA_REQUIRE(near(down.point.y, 0.0, 1e-9));
  KIMIA_REQUIRE(near(down.point.z, 3.0, 1e-9));
  KIMIA_REQUIRE(near(down.normal.y, 1.0, 1e-9));

  // Firing up from above the floor never comes back down to it.
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 3.0, 0.0}, Vec3{0.0, 1.0, 0.0}, 50.0).hit);
  // A direction of zero length is not a ray.
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 3.0, 0.0}, Vec3{0.0, 0.0, 0.0}, 50.0).hit);
  // Neither is a zero range.
  KIMIA_REQUIRE(!world.raycast(Vec3{0.0, 3.0, 0.0}, Vec3{0.0, -1.0, 0.0}, 0.0).hit);
}

// --- Broad phase (phase 4) ---------------------------------------------------
//
// The grid exists to do less work, never to do different work. These tests pin
// both halves of that: the same scene stepped with the grid and with the linear
// scan must produce bit-identical bodies, and the grid must actually cut the
// number of pair tests it pays for. Either claim alone is easy to satisfy
// wrongly — a fast wrong answer, or a correct slow one.

namespace {

// A scene with `loose` scattered balls and `crates` boxes on a 40 x 40 field:
// the same shape of world the pitch produces (a few dozen loose objects on a
// big floor), at a size the tests can afford.
PhysicsWorld crowdedWorld(usize loose, usize crates, f64 spread = 20.0) {
  PhysicsWorld world;
  world.character()->position = Vec3{0.0, 0.5, -39.0};  // the player, out of the way
  world.addPlane(0.0);
  for (usize i = 0; i < loose; ++i) {
    SphereBody ball;
    const f64 t = static_cast<f64>(i);
    // A deterministic scatter: a golden-ratio walk, so no two balls share a spot
    // and the pattern does not depend on the platform's floating-point library.
    ball.position = Vec3{std::fmod(t * 0.6180339887498949, 1.0) * spread - spread * 0.5, 2.0 + t * 0.01,
                         std::fmod(t * 0.7548776662466927, 1.0) * spread - spread * 0.5};
    ball.velocity = Vec3{0.4, 0.0, -0.3};
    world.addSphere(ball);
  }
  for (usize i = 0; i < crates; ++i) {
    DynamicBox box;
    const f64 t = static_cast<f64>(i);
    box.position = Vec3{std::fmod(t * 0.3819660112501051, 1.0) * spread - spread * 0.5, 0.5 + t * 0.5,
                        std::fmod(t * 0.5698402909980532, 1.0) * spread - spread * 0.5};
    world.addDynamicBox(box);
  }
  return world;
}

// Every body's exact position, so two runs can be compared bit for bit.
std::vector<f64> positionsOf(const PhysicsWorld& world) {
  std::vector<f64> out;
  for (u32 id = 1U; id < 4000U; ++id) {
    const kimia::SphereBody* sphere = world.sphere(id);
    if (sphere != nullptr) {
      out.push_back(sphere->position.x);
      out.push_back(sphere->position.y);
      out.push_back(sphere->position.z);
      continue;
    }
    const DynamicBox* box = world.dynamicBox(id);
    if (box != nullptr) {
      out.push_back(box->position.x);
      out.push_back(box->position.y);
      out.push_back(box->position.z);
    }
  }
  return out;
}

}  // namespace

KIMIA_TEST(physics_broad_phase_gives_bit_identical_bodies) {
  // 24 balls and 16 crates: comfortably past the threshold where the sweep
  // runs, and crowded enough that plenty of pairs really do touch.
  std::vector<f64> withGrid;
  std::vector<f64> without;
  {
    PhysicsWorld world = crowdedWorld(24U, 16U);
    world.setBroadPhaseEnabled(true);
    for (u32 i = 0; i < 240U; ++i) world.step();
    KIMIA_REQUIRE(world.stats().broadPhaseRebuilds > 0U);  // it really ran the sweep
    withGrid = positionsOf(world);
  }
  {
    PhysicsWorld world = crowdedWorld(24U, 16U);
    world.setBroadPhaseEnabled(false);
    for (u32 i = 0; i < 240U; ++i) world.step();
    KIMIA_REQUIRE(world.stats().broadPhaseRebuilds == 0U);  // really the linear scan
    without = positionsOf(world);
  }
  KIMIA_REQUIRE(withGrid.size() == without.size());
  KIMIA_REQUIRE(!withGrid.empty());
  for (usize i = 0; i < withGrid.size(); ++i) {
    // Exactly equal: the broad phase may only skip pairs the narrow phase
    // would have rejected, so no position may move by even one bit.
    KIMIA_REQUIRE(withGrid[i] == without[i]);
  }
}

KIMIA_TEST(physics_broad_phase_cuts_the_pair_tests_by_an_order_of_magnitude) {
  // 100 bodies is the benchmark's middle size. All-pairs would be 4950 pairs
  // per collect and the solver collects 21 times per step, so the linear scan
  // pays ~104k tests a step no matter where the bodies are. The sweep pays for
  // the pairs that are actually near each other.
  PhysicsWorld world = crowdedWorld(60U, 40U);
  world.resetStats();
  for (u32 i = 0; i < 120U; ++i) world.step();
  const kimia::u64 tests = world.stats().pairTests;
  const kimia::u64 collects = world.stats().steps * 21U;  // 20 solver iterations + friction
  const kimia::u64 allPairs = 100ULL * 99ULL / 2ULL;
  KIMIA_REQUIRE(world.stats().steps == 120U);
  KIMIA_REQUIRE(tests < allPairs * collects / 10ULL);  // at least 10x less work
  KIMIA_REQUIRE(world.stats().candidatePairs > 0U);    // and it did find neighbours
}

KIMIA_TEST(physics_broad_phase_keeps_a_dense_pile_stable) {
  // The hard case for any broad phase: everything in one place. The sweep must
  // still be correct on it — and the pile must still settle, which is what
  // "correct" means for a stack of crates.
  std::vector<f64> withGrid;
  std::vector<f64> without;
  const auto run = [](bool grid, std::vector<f64>& out) {
    PhysicsWorld world;
    world.character()->position = Vec3{0.0, 0.5, -39.0};
    world.addPlane(0.0);
    for (u32 i = 0; i < 20U; ++i) {
      DynamicBox box;
      // 20 crates in a 2 x 2 x 5 tower of towers: dense in every axis.
      box.position = Vec3{static_cast<f64>(i % 2U) * 1.01 - 0.5, 0.5 + static_cast<f64>((i / 4U) % 5U) * 1.01,
                          static_cast<f64>((i / 2U) % 2U) * 1.01 - 0.5};
      world.addDynamicBox(box);
    }
    world.setBroadPhaseEnabled(grid);
    for (u32 i = 0; i < 600U; ++i) world.step();
    out = positionsOf(world);
  };
  run(true, withGrid);
  run(false, without);
  KIMIA_REQUIRE(withGrid.size() == without.size());
  for (usize i = 0; i < withGrid.size(); ++i) KIMIA_REQUIRE(withGrid[i] == without[i]);
  // The pile did not explode or sink: every crate is still above the floor.
  for (usize i = 1; i < withGrid.size(); i += 3U) KIMIA_REQUIRE(withGrid[i] > 0.4);
}

KIMIA_TEST(physics_a_small_world_never_runs_the_sweep) {
  // Below the threshold the sweep costs more than it saves, so it is not run.
  // A hunch world (a ball and a crate) keeps the code path it had before the
  // grid existed — which is also why every older test still passes unchanged.
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = Vec3{0.0, 1.0, 0.0};
  world.addSphere(ball);
  DynamicBox box;
  box.position = Vec3{0.0, 0.5, 0.0};
  world.addDynamicBox(box);
  for (u32 i = 0; i < 10U; ++i) world.step();
  KIMIA_REQUIRE(world.stats().broadPhaseRebuilds == 0U);
  KIMIA_REQUIRE(world.stats().pairTests > 0U);  // it still looked for contacts
}

// --- Sloped ground (roadmap step 1.0) ---
//
// A slope is `dot(normal, p) == offset`. The friction model is the project's
// constant-force one (see Golf.h): while touching the ground a body loses
// mu_total * g of tangential speed per second, independent of the normal force.
// On an incline that makes the analytic answer exact:
//
//   a_tangential = g * (sin(theta) - mu_total)
//
// These tests hold the engine to that closed form rather than to a video of a
// ball - the point of a slope is that the number can be predicted before it runs.

namespace {

constexpr f64 kSlopeDegrees = 20.0;

Vec3 slopeNormal(f64 degrees) {
  const f64 radians = degrees * kimia::kPi / 180.0;
  return Vec3{std::sin(radians), std::cos(radians), 0.0};
}

}  // namespace

KIMIA_TEST(physics_slope_ball_accelerates_at_the_analytic_rate) {
  const f64 radians = kSlopeDegrees * kimia::kPi / 180.0;
  const f64 mu = 0.10;
  PhysicsWorld world;
  const u32 slope = world.addSlope(slopeNormal(kSlopeDegrees), 0.0);
  KIMIA_REQUIRE(slope != 0U);

  SphereBody ball;
  ball.radius = 0.12;
  ball.restitution = 0.0;
  ball.friction = mu;
  ball.rollingFriction = 0.0;
  ball.position = slopeNormal(kSlopeDegrees) * ball.radius;  // resting exactly ON the surface
  ball.velocity = Vec3{0.0, 0.0, 0.0};
  const u32 id = world.addSphere(ball);

  const u32 steps = 120;  // one second at 1/120 s
  for (u32 i = 0; i < steps; ++i) world.step();

  const f64 expected = kG * (std::sin(radians) - mu) * (static_cast<f64>(steps) * kDt);
  const f64 speed = world.sphere(id)->velocity.length();
  // Exact per-step integration: 1e-6 relative is far looser than the arithmetic
  // error and far tighter than any modelling mistake worth catching.
  KIMIA_REQUIRE(near(speed, expected, 1e-6 * std::max(1.0, expected)));
  // And it really went downhill (+X), not straight down through the plane.
  KIMIA_REQUIRE(world.sphere(id)->velocity.x > 0.0);
  KIMIA_REQUIRE(world.sphere(id)->position.x > 0.5);
}

KIMIA_TEST(physics_slope_holds_a_ball_when_friction_wins) {
  // tan(20 deg) = 0.36 < mu = 0.60: the ball must not creep. A slope that always
  // lets go would turn every green into a funnel.
  PhysicsWorld world;
  world.addSlope(slopeNormal(kSlopeDegrees), 0.0);
  SphereBody ball;
  ball.radius = 0.12;
  ball.restitution = 0.0;
  ball.friction = 0.60;
  ball.rollingFriction = 0.0;
  ball.position = slopeNormal(kSlopeDegrees) * ball.radius;
  const Vec3 start = ball.position;
  const u32 id = world.addSphere(ball);

  for (u32 i = 0; i < 240; ++i) world.step();
  KIMIA_REQUIRE(world.sphere(id)->velocity.length() < 1e-6);
  KIMIA_REQUIRE(kimia::test::near3(world.sphere(id)->position, start, 1e-6));
}

KIMIA_TEST(physics_horizontal_plane_and_a_zero_slope_are_the_same_ground) {
  // addPlane(y) must keep meaning exactly what it meant before slopes existed:
  // addSlope({0,1,0}, y) and addPlane(y) may not differ by one bit.
  const auto drop = [](bool viaSlope) {
    PhysicsWorld world;
    if (viaSlope) {
      world.addSlope(Vec3{0.0, 1.0, 0.0}, 0.5);
    } else {
      world.addPlane(0.5);
    }
    SphereBody ball;
    ball.position = Vec3{0.3, 2.0, -0.2};
    ball.velocity = Vec3{0.4, 0.0, 0.1};
    const u32 id = world.addSphere(ball);
    for (u32 i = 0; i < 200; ++i) world.step();
    const kimia::SphereBody& body = *world.sphere(id);
    return std::pair<kimia::Vec3, kimia::Vec3>{body.position, body.velocity};
  };
  const auto flat = drop(false);
  const auto slope = drop(true);
  KIMIA_REQUIRE(kimia::test::near3(flat.first, slope.first, 0.0));
  KIMIA_REQUIRE(kimia::test::near3(flat.second, slope.second, 0.0));
}

KIMIA_TEST(physics_degenerate_slope_is_refused_not_invented) {
  PhysicsWorld world;
  KIMIA_REQUIRE(world.addSlope(Vec3{0.0, 0.0, 0.0}, 1.0) == 0U);  // no normal, no plane
  SphereBody ball;
  ball.position = Vec3{0.0, 1.0, 0.0};
  const u32 id = world.addSphere(ball);
  for (u32 i = 0; i < 60; ++i) world.step();
  KIMIA_REQUIRE(world.sphere(id)->position.y < 0.9);  // nothing caught it: no phantom ground
}

KIMIA_TEST(physics_character_lands_and_stays_on_tilted_plane) {
  // Stage 48: a walkable tilted plane (30 degrees) is character footing —
  // the character lands on it and stays glued while idle (grounded snap).
  PhysicsWorld world;
  const Vec3 normal = slopeNormal(30.0);
  world.addSlope(normal, 0.0);
  world.resetCharacter(Vec3{0.0, 3.0, 0.0});
  for (u32 i = 0; i < 480; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character() != nullptr);
  KIMIA_REQUIRE(world.character()->onGround);
  const f64 feet = world.character()->position.y - world.character()->halfExtents.y;
  const f64 surface = (0.0 - normal.x * world.character()->position.x) / normal.y;
  KIMIA_REQUIRE(near(feet, surface, 0.01));
}

KIMIA_TEST(physics_character_ignores_steep_plane) {
  // Stage 48 limit: a 70-degree plane (normal.y = cos70 = 0.342 < the 0.5
  // walkable limit) is NOT character footing — the character falls past it,
  // exactly like the pre-48 documented behaviour for tilted planes.
  PhysicsWorld world;
  world.addSlope(slopeNormal(70.0), 0.0);
  world.resetCharacter(Vec3{0.0, 3.0, 0.0});
  for (u32 i = 0; i < 480; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character() != nullptr);
  KIMIA_REQUIRE(world.character()->position.y < 0.0);  // fell past the steep plane
  KIMIA_REQUIRE(!world.character()->onGround);
}

KIMIA_TEST(physics_character_climbs_small_riser) {
  // Stage 48 riser-pin regression: the 0.10 m tread of the animation test
  // stage pinned the character at the face (step-up landed it at the exact
  // FP boundary of tread-top height; the horizontal resolve then shoved it
  // back and support read false at the face). Ascending +Z must now climb
  // onto the tread and stay grounded there.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{0.0, 0.05, -1.0}, Vec3{4.0, 0.05, 1.0});  // top 0.10, z -2..0
  world.resetCharacter(Vec3{0.0, 0.5, -4.0});
  for (u32 i = 0; i < 220; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 2.0});  // stops mid-tread
  const CharacterBody* c = world.character();
  KIMIA_REQUIRE(c != nullptr);
  KIMIA_REQUIRE(c->position.z > -1.2);  // well onto the tread, not pinned at -2.3
  KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, 0.10, 0.02));
  KIMIA_REQUIRE(c->onGround);
}

KIMIA_TEST(physics_character_walks_uphill_and_downhill) {
  // Stage 48 slope locomotion: a 25-degree plane rising toward +X. Walking
  // uphill then back downhill keeps the feet glued to the surface height
  // at the character's column every single frame (no sink, no float).
  PhysicsWorld world;
  const f64 rad = 25.0 * kimia::kPi / 180.0;
  const Vec3 normal{-std::sin(rad), std::cos(rad), 0.0};
  world.addSlope(normal, 0.0);
  const auto heightAt = [&](f64 x) { return x * std::tan(rad); };
  world.resetCharacter(Vec3{-2.0, heightAt(-2.0) + 0.5, 0.0});
  const auto checkGrounded = [&]() {
    const CharacterBody* c = world.character();
    KIMIA_REQUIRE(c != nullptr);
    KIMIA_REQUIRE(c->onGround);
    KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, heightAt(c->position.x), 0.03));
  };
  for (u32 i = 0; i < 240; ++i) {  // 2 s uphill at 2 m/s: x -2 -> +2
    world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
    checkGrounded();
  }
  KIMIA_REQUIRE(near(world.character()->position.x, 2.0, 0.1));
  for (u32 i = 0; i < 480; ++i) {  // 4 s downhill back past the start
    world.moveCharacter(kDt, Vec3{-2.0, 0.0, 0.0});
    checkGrounded();
  }
  KIMIA_REQUIRE(world.character()->position.x < -1.9);
}

KIMIA_TEST(physics_character_flat_to_slope_transition) {
  // Stage 48: flat ground plane meets a 20-degree slope rising toward +X
  // along x = 0. Walking across the join never leaves the ground and the
  // feet track max(flat, slope) height continuously.
  PhysicsWorld world;
  world.addPlane(0.0);
  const f64 rad = 20.0 * kimia::kPi / 180.0;
  world.addSlope(Vec3{-std::sin(rad), std::cos(rad), 0.0}, 0.0);
  const auto supportAt = [&](f64 x) { return std::max(0.0, x * std::tan(rad)); };
  world.resetCharacter(Vec3{-2.0, 0.5, 0.0});
  for (u32 i = 0; i < 480; ++i) {
    world.moveCharacter(kDt, Vec3{2.0, 0.0, 0.0});
    const CharacterBody* c = world.character();
    KIMIA_REQUIRE(c != nullptr);
    KIMIA_REQUIRE(c->onGround);
    KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, supportAt(c->position.x), 0.03));
  }
  const CharacterBody* c = world.character();
  KIMIA_REQUIRE(c->position.x > 1.9);
  KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, supportAt(c->position.x), 0.03));
}

KIMIA_TEST(physics_character_steps_down_staircase) {
  // Stage 48 step-down: from the top tread of a 3-step staircase, walking
  // off each tread edge descends cleanly to the ground plane — never
  // sinking through a tread, never stuck at a lip.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.addBox(Vec3{2.0, 0.125, 0.0}, Vec3{0.5, 0.125, 2.0});  // top 0.25
  world.addBox(Vec3{3.0, 0.25, 0.0}, Vec3{0.5, 0.25, 2.0});    // top 0.50
  world.addBox(Vec3{4.0, 0.375, 0.0}, Vec3{0.5, 0.375, 2.0});  // top 0.75
  world.resetCharacter(Vec3{4.0, 0.75 + 0.5, 0.0});
  const auto supportAt = [](f64 x) {
    if (x > 3.5) return 0.75;
    if (x > 2.5) return 0.50;
    if (x > 1.5) return 0.25;
    return 0.0;
  };
  for (u32 i = 0; i < 600; ++i) {
    world.moveCharacter(kDt, Vec3{-2.0, 0.0, 0.0});
    const CharacterBody* c = world.character();
    KIMIA_REQUIRE(c != nullptr);
    // Never below the surface under the centre (edge columns may rest on
    // the lower tread while the centre is still over the upper one).
    KIMIA_REQUIRE(c->position.y - c->halfExtents.y >= supportAt(c->position.x) - 0.02);
  }
  const CharacterBody* c = world.character();
  KIMIA_REQUIRE(c->position.x < 0.5);
  KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, 0.0, 0.02));
  KIMIA_REQUIRE(c->onGround);
}

KIMIA_TEST(physics_character_high_fall_onto_slope_never_tunnels) {
  // Stage 49 fall-through audit: the tilted-plane landing window is
  // snap-bounded (feet must end the step within kCharacterGroundSnap
  // below the surface). At the capped fall speed (6 m/s) and the fixed
  // 1/120 s step the feet travel 0.05 m per step, so a long fall onto a
  // slope must still land — never pass through the surface.
  PhysicsWorld world;
  const Vec3 normal = slopeNormal(30.0);
  world.addSlope(normal, 0.0);
  world.resetCharacter(Vec3{0.0, 20.0, 0.0});
  f64 minClearance = 1e300;
  for (u32 i = 0; i < 2400; ++i) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    const CharacterBody* c = world.character();
    const f64 surface = (0.0 - normal.x * c->position.x - normal.z * c->position.z) / normal.y;
    minClearance = std::min(minClearance, c->position.y - c->halfExtents.y - surface);
  }
  const CharacterBody* c = world.character();
  KIMIA_REQUIRE(minClearance >= -0.01);  // never tunneled below the slope
  KIMIA_REQUIRE(c->onGround);
  const f64 surface = (0.0 - normal.x * c->position.x - normal.z * c->position.z) / normal.y;
  KIMIA_REQUIRE(near(c->position.y - c->halfExtents.y, surface, 0.01));
}

KIMIA_TEST(physics_character_high_fall_onto_thin_box_never_tunnels) {
  // Stage 49 fall-through audit, box side: a 0.05 m thick slab top must
  // catch a capped-speed fall (0.05 m per fixed step) exactly like the
  // thick slab in physics_character_high_fall_never_tunnels.
  PhysicsWorld world;
  world.addBox(Vec3{0.0, 1.975, 0.0}, Vec3{2.0, 0.025, 2.0});  // top at 2.0
  world.resetCharacter(Vec3{0.0, 20.0, 0.0});
  f64 minFeet = 20.0;
  for (u32 i = 0; i < 2400; ++i) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    minFeet = std::min(minFeet, world.character()->position.y - world.character()->halfExtents.y);
  }
  KIMIA_REQUIRE(minFeet >= 2.0 - 0.01);
  KIMIA_REQUIRE(world.character()->onGround);
  KIMIA_REQUIRE(near(world.character()->position.y - world.character()->halfExtents.y, 2.0, 0.01));
}

KIMIA_TEST(physics_box_slides_down_a_slope_and_stays_on_it) {
  PhysicsWorld world;
  const Vec3 normal = slopeNormal(kSlopeDegrees);
  world.addSlope(normal, 0.0);
  DynamicBox crate;
  crate.position = normal * 0.5;  // resting on the slope
  crate.velocity = Vec3{0.0, 0.0, 0.0};
  crate.friction = 0.05;
  crate.rollingFriction = 0.0;
  const u32 id = world.addDynamicBox(crate);
  for (u32 i = 0; i < 120; ++i) world.step();
  const DynamicBox& body = *world.dynamicBox(id);
  KIMIA_REQUIRE(body.position.x > 0.4);                     // slid downhill
  KIMIA_REQUIRE(std::abs(kimia::dot(normal, body.position)) < 1.0);  // did not sink or take off
}

// --- Duel physics (stage 39) ---

KIMIA_TEST(physics_mass_comes_from_the_body_size) {
  PhysicsWorld world;
  // The stock player box is 60 x 100 x 60 cm. At the engine's body density that
  // is 72 kg: an adult, from the size alone, with nobody typing a number.
  const f64 stock = kimia::characterMassFromSize(Vec3{0.3, 0.5, 0.3});
  KIMIA_REQUIRE(near(stock, 72.0, 1e-9));
  // Twice as wide and twice as deep is four times the volume under the same
  // height, so the size carries the difference a duel needs.
  KIMIA_REQUIRE(near(kimia::characterMassFromSize(Vec3{0.6, 0.5, 0.6}), stock * 4.0, 1e-9));

  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  KIMIA_REQUIRE(near(world.characterMass(kimia::kPrimaryCharacter), stock, 1e-9));
  CharacterBody defender;
  defender.halfExtents = Vec3{0.45, 0.6, 0.45};  // a tower of a man
  const u32 bigId = world.addCharacter(defender);
  KIMIA_REQUIRE(world.characterMass(bigId) > world.characterMass(kimia::kPrimaryCharacter));
  // Content may still say a number, and then the number wins: a world that
  // wants a 40 kg opponent is not argued with.
  CharacterBody urchin;
  urchin.mass = 40.0;
  const u32 smallId = world.addCharacter(urchin);
  KIMIA_REQUIRE(near(world.characterMass(smallId), 40.0, 1e-12));
}

KIMIA_TEST(physics_animated_players_are_still_walls) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{-1.0, 0.5, 0.0});
  CharacterBody foe;
  foe.position = Vec3{0.5, 0.5, 0.0};
  const u32 foeId = world.addCharacter(foe);
  KIMIA_REQUIRE(world.characterMotion(kimia::kPrimaryCharacter) == kimia::CharacterMotion::Animated);
  KIMIA_REQUIRE(world.characterMotion(foeId) == kimia::CharacterMotion::Animated);
  // 60 steps at 6 m/s is three metres of intent. The walker covers all but the
  // last 60 cm and stops exactly touching — which is what every world in the
  // repo did before stage 39 and what one of these two lines exists to keep it.
  for (u32 i = 0; i < 60U; ++i) {
    world.moveCharacter(kDt, Vec3{6.0, 0.0, 0.0});
    world.moveCharacter(foeId, kDt, Vec3{0.0, 0.0, 0.0});
    world.step();
  }
  KIMIA_REQUIRE(near(world.character()->position.x, -0.1, 1e-12));
  KIMIA_REQUIRE(near(world.characterById(foeId)->position.x, 0.5, 1e-12));
  KIMIA_REQUIRE(world.character()->knock.x == 0.0);
  KIMIA_REQUIRE(!world.characterStaggered(kimia::kPrimaryCharacter));
}

KIMIA_TEST(physics_a_duel_moves_the_lighter_player) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.setCharacterMotionDefault(kimia::CharacterMotion::Physics);
  CharacterBody* charger = world.character();
  KIMIA_REQUIRE(charger != nullptr);
  charger->position = Vec3{-1.0, 0.5, 0.0};
  charger->mass = 144.0;  // four times the other one, so the split is checkable
  CharacterBody victim;
  victim.position = Vec3{0.2, 0.5, 0.0};
  victim.mass = 36.0;
  const u32 victimId = world.addCharacter(victim);
  KIMIA_REQUIRE(world.characterMotion(victimId) == kimia::CharacterMotion::Physics);

  // 18 steps to close the gap, 12 more after the hit: enough to see the answer
  // and short enough that the turf has not taken it all back yet.
  for (u32 i = 0; i < 30U; ++i) {
    world.moveCharacter(kDt, Vec3{6.0, 0.0, 0.0});
    world.moveCharacter(victimId, kDt, Vec3{0.0, 0.0, 0.0});
    world.step();
  }
  const CharacterBody* light = world.characterById(victimId);
  KIMIA_REQUIRE(light->position.x > 0.2 + 0.2);   // shoved well past a body width
  KIMIA_REQUIRE(world.character()->knock.x < 0.0);  // and the charger came back off it
  // The turf has been eating the shove for eighteen steps by now (4.5 m/s per
  // second), so this is a floor, not the number itself — physics_a_single_charge_
  // splits_by_mass is where the exact arithmetic is pinned.
  KIMIA_REQUIRE(light->knock.x > 5.0);
  // The little one is still picking himself up 18 steps after the hit (the cap
  // is 0.9 s and the timer has only run 0.15 s of it); the big one only
  // flickered, and has already recovered. Same shove, two answers, from mass.
  KIMIA_REQUIRE(light->stagger > 0.5);
  KIMIA_REQUIRE(light->stagger < kimia::kCharacterStaggerMax);
  KIMIA_REQUIRE(world.character()->stagger < 0.1);  // 0.196 s, most of it spent
  KIMIA_REQUIRE(light->stagger > 5.0 * world.character()->stagger);
}

KIMIA_TEST(physics_a_duel_replays_bit_for_bit) {
  // Replay and netplay both rest on the same inputs giving the same world. A
  // solver that walks a hash table or reads the clock would break that, so the
  // duel is pinned here to exact equality, twice over.
  const auto run = []() {
    PhysicsWorld world;
    world.addPlane(0.0);
    world.setCharacterMotionDefault(kimia::CharacterMotion::Physics);
    CharacterBody* a = world.character();
    a->position = Vec3{-1.0, 0.5, 0.0};
    a->mass = 144.0;
    CharacterBody b;
    b.position = Vec3{0.2, 0.5, 0.0};
    b.mass = 36.0;
    const u32 bid = world.addCharacter(b);
    for (u32 i = 0; i < 90U; ++i) {
      world.moveCharacter(kDt, Vec3{6.0, 0.0, 0.0});
      world.moveCharacter(bid, kDt, Vec3{-1.5, 0.0, 0.5});
      world.step();
    }
    return std::pair<f64, f64>{world.character()->position.x, world.characterById(bid)->position.x};
  };
  const std::pair<f64, f64> first = run();
  const std::pair<f64, f64> second = run();
  KIMIA_REQUIRE(first.first == second.first);
  KIMIA_REQUIRE(first.second == second.second);
  KIMIA_REQUIRE(first.second != 0.2);  // and they actually moved
}

KIMIA_TEST(physics_touching_players_do_not_creep_apart) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.setCharacterMotionDefault(kimia::CharacterMotion::Physics);
  world.resetCharacter(Vec3{-0.3, 0.5, 0.0});  // exactly touching at x = 0
  CharacterBody other;
  other.position = Vec3{0.3, 0.5, 0.0};
  const u32 otherId = world.addCharacter(other);
  for (u32 i = 0; i < 120U; ++i) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    world.moveCharacter(otherId, kDt, Vec3{0.0, 0.0, 0.0});
    world.step();
  }
  // A touch is a contact, not a spring: two players standing shoulder to
  // shoulder stay exactly where the content put them.
  KIMIA_REQUIRE(world.character()->position.x == -0.3);
  KIMIA_REQUIRE(world.characterById(otherId)->position.x == 0.3);
  KIMIA_REQUIRE(world.character()->knock.x == 0.0);
}

KIMIA_TEST(physics_a_staggered_player_falls_then_recovers) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.setCharacterMotionDefault(kimia::CharacterMotion::Physics);
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  const u32 id = kimia::kPrimaryCharacter;
  // A 600 kg*m/s shove on a 72 kg body is 8.3 m/s: far past balance, so the
  // body takes the full cap of lost control and slides on what it was given.
  const f64 gained = world.nudgeCharacter(id, Vec3{600.0, 0.0, 0.0});
  KIMIA_REQUIRE(near(gained, 600.0 / 72.0, 1e-12));
  KIMIA_REQUIRE(world.characterStaggered(id));
  const f64 slid = world.character()->position.x;
  KIMIA_REQUIRE(slid == 0.0);  // the shove is a promise; the step has not run
  f64 movedWhileStaggered = 0.0;
  for (u32 i = 0; i < 60U; ++i) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    world.step();
    movedWhileStaggered = world.character()->position.x;
  }
  KIMIA_REQUIRE(movedWhileStaggered > 0.5);  // carried by the hit, not by intent
  // The turf takes it back: after well over the cap, control is whole again.
  for (u32 i = 0; i < 400U; ++i) {
    world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
    world.step();
  }
  KIMIA_REQUIRE(!world.characterStaggered(id));
  KIMIA_REQUIRE(world.character()->knock.x == 0.0);
  const f64 before = world.character()->position.x;
  for (u32 i = 0; i < 10U; ++i) {
    world.moveCharacter(kDt, Vec3{4.0, 0.0, 0.0});
    world.step();
  }
  // Full control again means the whole intent arrives: 10 steps at 4 m/s.
  KIMIA_REQUIRE(near(world.character()->position.x - before, 10.0 * 4.0 * kDt, 1e-9));
}

KIMIA_TEST(physics_an_authored_body_takes_no_shove) {
  PhysicsWorld world;
  world.addPlane(0.0);
  world.resetCharacter(Vec3{0.0, 0.5, 0.0});
  // Animated mode means the authored plan owns the body. A shove is refused
  // out loud (0 m/s gained) rather than quietly absorbed.
  KIMIA_REQUIRE(world.nudgeCharacter(kimia::kPrimaryCharacter, Vec3{600.0, 0.0, 0.0}) == 0.0);
  KIMIA_REQUIRE(world.character()->knock.x == 0.0);
  // And leaving a duel clears what the duel left behind.
  KIMIA_REQUIRE(world.setCharacterMotion(kimia::kPrimaryCharacter, kimia::CharacterMotion::Physics));
  KIMIA_REQUIRE(world.nudgeCharacter(kimia::kPrimaryCharacter, Vec3{600.0, 0.0, 0.0}) > 0.0);
  KIMIA_REQUIRE(world.character()->knock.x != 0.0);
  KIMIA_REQUIRE(world.setCharacterMotion(kimia::kPrimaryCharacter, kimia::CharacterMotion::Animated));
  KIMIA_REQUIRE(world.character()->knock.x == 0.0);
  KIMIA_REQUIRE(world.character()->stagger == 0.0);
}

KIMIA_TEST(physics_a_single_charge_splits_by_mass) {
  // One pass of the pair solver, driven directly, so the arithmetic can be
  // pinned exactly: a 144 kg body walking into a 36 kg one at 6 m/s gives
  //   j = (1 + restitution) * 6 / (1/144 + 1/36) = 224.64 kg m/s
  //   the light one gains j/36 = 6.24 m/s, the charger loses j/144 = 1.56 m/s
  // and the two add up to zero momentum, which is the whole point.
  PhysicsWorld world;
  world.addPlane(0.0);
  world.setCharacterMotionDefault(kimia::CharacterMotion::Physics);
  world.resetCharacter(Vec3{-0.4, 0.5, 0.0});  // touching the other box at x = -0.1
  CharacterBody victim;
  victim.position = Vec3{0.2, 0.5, 0.0};
  const u32 victimId = world.addCharacter(victim);
  world.character()->mass = 144.0;
  world.characterById(victimId)->mass = 36.0;
  world.character()->intended = Vec3{6.0, 0.0, 0.0};  // what the caller just asked for
  world.resolveCharacterContacts();

  const CharacterBody* light = world.characterById(victimId);
  KIMIA_REQUIRE(near(light->knock.x, 6.24, 1e-9));
  KIMIA_REQUIRE(near(world.character()->knock.x, -1.56, 1e-9));
  KIMIA_REQUIRE(near(144.0 * world.character()->knock.x + 36.0 * light->knock.x, 0.0, 1e-9));
  // And they are no longer inside each other: the same pass clears the overlap.
  KIMIA_REQUIRE(light->position.x - world.character()->position.x >= 0.6);
  // The cap for the one who got hit, a flicker for the one who did the hitting.
  KIMIA_REQUIRE(near(light->stagger, kimia::kCharacterStaggerMax, 1e-12));
  KIMIA_REQUIRE(near(world.character()->stagger, (1.56 - kimia::kCharacterBalance) * kimia::kCharacterStaggerPerSpeed,
                      1e-12));
}

KIMIA_TEST(physics_volume_mass_is_opt_in_and_manual_mass_wins) {
  SphereBody ball;
  DynamicBox box;
  KIMIA_REQUIRE(ball.massKg() == 1.0);
  KIMIA_REQUIRE(box.massKg() == 1.0);
  ball.density = 1000.0;
  box.density = 600.0;
  KIMIA_REQUIRE(ball.massKg() == 1.0);
  KIMIA_REQUIRE(box.massKg() == 1.0);
  ball.mass = 0.0;
  box.mass = 0.0;
  KIMIA_REQUIRE(near(ball.massKg(), (4.0 / 3.0) * kimia::kPi * 0.12 * 0.12 * 0.12 * 1000.0));
  KIMIA_REQUIRE(near(box.massKg(), 600.0));
  const f64 original = ball.massKg();
  ball.radius *= 2.0;
  KIMIA_REQUIRE(near(ball.massKg(), original * 8.0));
  box.halfExtents.x *= 2.0;
  KIMIA_REQUIRE(near(box.massKg(), 1200.0));
  ball.density = 0.0;
  box.density = 0.0;
  KIMIA_REQUIRE(ball.massKg() == 0.0);  // old zero mass remains immovable
  KIMIA_REQUIRE(box.massKg() == 0.0);
}

KIMIA_TEST(physics_volume_mass_rejects_degenerate_or_nonfinite_inputs) {
  KIMIA_REQUIRE(kimia::sphereMassFromSize(-1.0, 1000.0) == 0.0);
  KIMIA_REQUIRE(kimia::sphereMassFromSize(0.0, 1000.0) == 0.0);
  KIMIA_REQUIRE(kimia::sphereMassFromSize(1e308, 1000.0) == 0.0);
  KIMIA_REQUIRE(kimia::sphereMassFromSize(1.0, std::nan("")) == 0.0);
  KIMIA_REQUIRE(kimia::boxMassFromSize(Vec3{1.0, 0.0, 1.0}, 1000.0) == 0.0);
  KIMIA_REQUIRE(kimia::boxMassFromSize(Vec3{1.0, 1.0, 1.0}, -1.0) == 0.0);
  KIMIA_REQUIRE(kimia::boxMassFromSize(Vec3{1e308, 1.0, 1.0}, 1000.0) == 0.0);
}

KIMIA_TEST(physics_volume_mass_smaller_ball_reacts_more_and_conserves_momentum) {
  PhysicsWorld world;
  SphereBody small;
  small.radius = 0.25;
  small.mass = 0.0;
  small.density = 100.0;
  small.position = Vec3{-0.25, 10.0, 0.0};
  small.velocity = Vec3{1.0, 0.0, 0.0};
  small.restitution = 1.0;
  SphereBody big = small;
  big.radius = 0.5;
  big.position.x = 0.5;
  big.velocity.x = -1.0;
  const u32 a = world.addSphere(small);
  const u32 b = world.addSphere(big);
  world.step();
  const f64 av = world.sphere(a)->velocity.x;
  const f64 bv = world.sphere(b)->velocity.x;
  KIMIA_REQUIRE(near(av, -23.0 / 9.0));
  KIMIA_REQUIRE(near(bv, -5.0 / 9.0));
  KIMIA_REQUIRE(std::abs(av - 1.0) > std::abs(bv + 1.0));
  KIMIA_REQUIRE(near(small.massKg() * av + big.massKg() * bv, small.massKg() - big.massKg()));
}

KIMIA_TEST(physics_volume_mass_matches_explicit_mass_in_mixed_contacts) {
  PhysicsWorld automatic;
  PhysicsWorld manual;
  automatic.addPlane(0.0);
  manual.addPlane(0.0);
  SphereBody ball;
  ball.mass = 0.0;
  ball.density = 100.0;
  ball.radius = 0.25;
  ball.position = Vec3{-1.0, 0.25, 0.0};
  ball.velocity.x = 4.0;
  DynamicBox box;
  box.mass = 0.0;
  box.density = 30.0;
  box.position = Vec3{0.0, 0.5, 0.0};
  const u32 a = automatic.addSphere(ball);
  const u32 b = automatic.addDynamicBox(box);
  ball.mass = ball.massKg();
  box.mass = box.massKg();
  const u32 c = manual.addSphere(ball);
  const u32 d = manual.addDynamicBox(box);
  for (u32 i = 0; i < 240U; ++i) {
    automatic.step();
    manual.step();
    KIMIA_REQUIRE(automatic.sphere(a)->position.x == manual.sphere(c)->position.x);
    KIMIA_REQUIRE(automatic.sphere(a)->velocity.x == manual.sphere(c)->velocity.x);
    KIMIA_REQUIRE(automatic.dynamicBox(b)->position.x == manual.dynamicBox(d)->position.x);
    KIMIA_REQUIRE(automatic.dynamicBox(b)->velocity.x == manual.dynamicBox(d)->velocity.x);
  }
  KIMIA_REQUIRE(automatic.dynamicBox(b)->position.x > 0.0);
}

KIMIA_TEST(physics_volume_mass_box_contacts_use_the_derived_ratio) {
  PhysicsWorld world;
  DynamicBox small;
  small.halfExtents = Vec3{0.25, 0.25, 0.25};
  small.position = Vec3{-0.25, 10.0, 0.0};
  small.velocity.x = 1.0;
  small.mass = 0.0;
  small.density = 100.0;
  small.restitution = 1.0;
  DynamicBox big = small;
  big.halfExtents = Vec3{0.5, 0.5, 0.5};
  big.position.x = 0.5;
  big.velocity.x = -1.0;
  const u32 a = world.addDynamicBox(small);
  const u32 b = world.addDynamicBox(big);
  world.step();
  KIMIA_REQUIRE(near(world.dynamicBox(a)->velocity.x, -23.0 / 9.0));
  KIMIA_REQUIRE(near(world.dynamicBox(b)->velocity.x, -5.0 / 9.0));
}

KIMIA_TEST(physics_sphere_triangle_sweep_hits_faces_edges_and_vertices) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::sweepSphereTriangle;
  const CollisionTriangle tri{{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}};
  SphereTriangleHit hit;
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, 2.0}, 0.2, {0.0, 0.0, -4.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9) && near(hit.point.z, 0.0, 1e-9));
  KIMIA_REQUIRE(near(hit.normal.z, 1.0, 1e-9));
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, -2.0}, 0.2, {0.0, 0.0, 4.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9) && near(hit.normal.z, -1.0, 1e-9));
  KIMIA_REQUIRE(sweepSphereTriangle({1.0, -0.1, 2.0}, 0.2, {0.0, 0.0, -4.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, (2.0 - std::sqrt(0.03)) / 4.0, 1e-9));
  KIMIA_REQUIRE(near(hit.point.x, 1.0, 1e-9) && near(hit.point.y, 0.0, 1e-9));
  KIMIA_REQUIRE(sweepSphereTriangle({-0.1, -0.1, 2.0}, 0.2, {0.0, 0.0, -4.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, (2.0 - std::sqrt(0.02)) / 4.0, 1e-9));
  KIMIA_REQUIRE(hit.point.length() < 1e-9);
  // Simultaneous linear translation is tested in relative space; the reported
  // contact point is returned in the world at the impact time.
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, 2.0}, 0.2, {0.0, 0.0, -3.0}, tri, {0.0, 0.0, 1.0}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9) && near(hit.point.z, 0.45, 1e-9));
}

KIMIA_TEST(physics_sphere_triangle_small_radius_does_not_inflate_vertex_contact) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  const CollisionTriangle tri{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({tri}));
  for (const f64 radius : {1e-11, 1e-8, 1e-4, 0.1}) {
    const f64 height = std::max(1e-5, 10.0 * radius);
    const Vec3 travel{0.0, 0.0, -2.0 * height};
    // The path's closest distance to the triangle is sqrt(1.28)*radius.
    // It passes through the triangle's AABB expanded by radius on each axis,
    // but must not collide with the vertex or the plane extension.
    const Vec3 miss{-0.8 * radius, -0.8 * radius, height};
    SphereTriangleHit hit{0.7, {9.0, 8.0, 7.0}, {1.0, 0.0, 0.0}};
    KIMIA_REQUIRE(!kimia::sweepSphereTriangle(miss, radius, travel, tri, {}, hit));
    KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
    KIMIA_REQUIRE(!mesh.sweepSphere(miss, radius, travel, {}, hit));
    KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
    KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, miss, radius, travel, {}, hit) ==
                  kimia::MeshSweepStatus::Miss);
    KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
    // A nearby face hit must still be detected at the analytical TOI.
    const Vec3 face{0.2, 0.2, height};
    KIMIA_REQUIRE(mesh.sweepSphere(face, radius, travel, {}, hit));
    KIMIA_REQUIRE(near(hit.time, (height - radius) / (2.0 * height), 1e-9));
  }
}

KIMIA_TEST(physics_sphere_triangle_small_motion_still_hits_vertex_and_face) {
  const kimia::CollisionTriangle tri{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({tri}));
  for (const f64 radius : {1e-15, 1e-12, 1e-11, 1e-8}) {
    const f64 height = 20.0 * radius;
    const Vec3 motion{0.0, 0.0, -2.0 * height};
    kimia::SphereTriangleHit hit;
    // Closest feature is the vertex. The analytical z at first contact is
    // sqrt(radius^2 - 2*(radius/2)^2).
    const Vec3 vertexPath{-0.5 * radius, -0.5 * radius, height};
    KIMIA_REQUIRE(mesh.sweepSphere(vertexPath, radius, motion, {}, hit));
    KIMIA_REQUIRE(near(hit.time, (20.0 - std::sqrt(0.5)) / 40.0, 1e-9));
    KIMIA_REQUIRE(hit.point.length() < radius * 1e-6);
  }
  // Plane displacement is below the old, dimensionally unrelated 1e-20 cutoff.
  const f64 radius = 1e-22;
  const f64 height = 20.0 * radius;
  kimia::SphereTriangleHit hit;
  KIMIA_REQUIRE(mesh.sweepSphere({0.25, 0.25, height}, radius, {0.0, 0.0, -2.0 * height}, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 19.0 / 40.0, 1e-9));
  KIMIA_REQUIRE(near(hit.normal.z, 1.0, 1e-9));
}

KIMIA_TEST(physics_mesh_checked_sphere_sweep_rejects_numerically_unsafe_motion) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}}));
  kimia::SphereTriangleHit hit{0.7, {9.0, 8.0, 7.0}, {1.0, 0.0, 0.0}};
  // Finite inputs whose squared distances overflow: never silently report Miss.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, {0.25, 0.25, 1e155}, 0.1,
                                         {0.0, 0.0, -2e155}, {}, hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
  // Reject a radius or relative motion whose square underflows to zero.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, {0.25, 0.25, 1.0}, 1e-200,
                                         {}, {}, hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, {0.25, 0.25, 1.0}, 0.1,
                                         {0.0, 0.0, -1e-200}, {}, hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, {0.25, 0.25, 1.0}, 0.1,
                                         {0.0, 0.0, -2.0}, {}, hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9));
}

KIMIA_TEST(physics_sphere_triangle_sweep_preserves_a_goal_opening) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::sweepSphereTriangle;
  // Two upright strips and a crossbar; there is deliberately NO face in the opening.
  const std::vector<CollisionTriangle> goal{
      {{-1.1, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {-1.0, 2.0, 0.0}},
      {{-1.1, 0.0, 0.0}, {-1.0, 2.0, 0.0}, {-1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 0.0, 0.0}, {1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 2.0, 0.0}, {1.0, 2.0, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}, {-1.1, 2.1, 0.0}},
  };
  SphereTriangleHit hit;
  for (const auto& tri : goal)
    KIMIA_REQUIRE(!sweepSphereTriangle({0.0, 1.0, 10.0}, 0.1, {0.0, 0.0, -20.0}, tri, {}, hit));
  bool hitPost = false, hitBar = false;
  for (const auto& tri : goal) {
    hitPost |= sweepSphereTriangle({1.05, 1.0, 10.0}, 0.1, {0.0, 0.0, -20.0}, tri, {}, hit);
    hitBar |= sweepSphereTriangle({0.0, 2.05, 10.0}, 0.1, {0.0, 0.0, -20.0}, tri, {}, hit);
  }
  KIMIA_REQUIRE(hitPost && hitBar);
}

KIMIA_TEST(physics_sphere_triangle_sweep_validates_inputs_and_start_overlap) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::sweepSphereTriangle;
  const CollisionTriangle tri{{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}};
  SphereTriangleHit hit{0.7, {9.0, 9.0, 9.0}, {1.0, 0.0, 0.0}};
  KIMIA_REQUIRE(!sweepSphereTriangle({3.0, 3.0, 2.0}, 0.2, {0.0, 0.0, -4.0}, tri, {}, hit));
  KIMIA_REQUIRE(hit.time == 0.7 && hit.point.x == 9.0);
  KIMIA_REQUIRE(!sweepSphereTriangle({}, 0.0, {}, tri, {}, hit));
  KIMIA_REQUIRE(!sweepSphereTriangle({}, std::numeric_limits<f64>::quiet_NaN(), {}, tri, {}, hit));
  KIMIA_REQUIRE(!sweepSphereTriangle({std::numeric_limits<f64>::infinity(), 0.0, 0.0}, 0.2, {}, tri, {}, hit));
  KIMIA_REQUIRE(!sweepSphereTriangle({}, 0.2, {}, {{}, {}, {}}, {}, hit));
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, 0.1}, 0.2, {0.0, 0.0, 1.0}, tri, {}, hit));
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.normal.z, 1.0, 1e-9));
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, 0.0}, 0.2, {0.0, 0.0, 1.0}, tri, {}, hit));
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.normal.z, -1.0, 1e-9));
}

KIMIA_TEST(physics_sphere_triangle_sweep_handles_tangent_and_relative_motion) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::sweepSphereTriangle;
  const CollisionTriangle tri{{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}};
  SphereTriangleHit hit;
  // A very fast sweep is still bounded to the finite triangle.
  KIMIA_REQUIRE(sweepSphereTriangle({0.4, 0.4, 50.0}, 0.1, {0.0, 0.0, -100.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.499, 1e-9));
  KIMIA_REQUIRE(!sweepSphereTriangle({3.0, 3.0, 50.0}, 0.1, {0.0, 0.0, -100.0}, tri, {}, hit));
  // A triangle translating toward a motionless sphere collides at the same
  // time as the equivalent relative-motion case.
  KIMIA_REQUIRE(sweepSphereTriangle({0.5, 0.5, 2.0}, 0.2, {}, tri, {0.0, 0.0, 4.0}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9) && near(hit.point.z, 1.8, 1e-9));
  KIMIA_REQUIRE(!sweepSphereTriangle({0.5, 0.5, 2.0}, 0.2, {1.0, 0.0, 0.0}, tri, {1.0, 0.0, 0.0}, hit));
  // Grazing an edge counts as a touch; a slightly wider miss does not.
  KIMIA_REQUIRE(sweepSphereTriangle({-1.0, -0.2, 0.0}, 0.2, {2.0, 0.0, 0.0}, tri, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.5, 1e-8));
  KIMIA_REQUIRE(!sweepSphereTriangle({-1.0, -0.2001, 0.0}, 0.2, {2.0, 0.0, 0.0}, tri, {}, hit));
}

KIMIA_TEST(physics_triangle_mesh_bvh_keeps_openings_and_handles_translating_meshes) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  std::vector<CollisionTriangle> geometry{
      {{-1.1, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {-1.0, 2.0, 0.0}},
      {{-1.1, 0.0, 0.0}, {-1.0, 2.0, 0.0}, {-1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 0.0, 0.0}, {1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 2.0, 0.0}, {1.0, 2.0, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}, {-1.1, 2.1, 0.0}},
  };
  // Many distant faces make sure the broad phase filters instead of testing
  // every triangle against this localized shot.
  for (int i = 0; i < 1024; ++i) {
    const f64 x = 10.0 + static_cast<f64>(i) * 2.0;
    geometry.push_back({{x, 0.0, 0.0}, {x + 1.0, 0.0, 0.0}, {x, 1.0, 0.0}});
  }
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(geometry) && mesh.triangleCount() == geometry.size());
  SphereTriangleHit hit{0.7, {9.0, 9.0, 9.0}, {}};
  usize tested = 0U;
  KIMIA_REQUIRE(!mesh.sweepSphere({0.0, 1.0, 10.0}, 0.1, {0.0, 0.0, -20.0}, {}, hit, &tested));
  KIMIA_REQUIRE(hit.time == 0.7 && tested < 30U);
  KIMIA_REQUIRE(mesh.sweepSphere({1.05, 1.0, 10.0}, 0.1, {0.0, 0.0, -20.0}, {}, hit, &tested));
  KIMIA_REQUIRE(near(hit.time, 0.495, 1e-9) && tested < 30U);
  KIMIA_REQUIRE(mesh.sweepSphere({1.05, 1.0, 2.0}, 0.1, {}, {0.0, 0.0, 4.0}, hit, &tested));
  KIMIA_REQUIRE(near(hit.time, 0.475, 1e-9) && near(hit.point.z, 1.9, 1e-9));

  // A failed rebuild leaves the previous mesh available and unchanged.
  KIMIA_REQUIRE(!mesh.build({}) && mesh.triangleCount() == geometry.size());
  KIMIA_REQUIRE(!mesh.build({CollisionTriangle{{}, {}, {}}}));
  KIMIA_REQUIRE(mesh.sweepSphere({1.05, 1.0, 2.0}, 0.1, {}, {0.0, 0.0, 4.0}, hit));
  KIMIA_REQUIRE(!mesh.sweepSphere({0.0, 0.0, 0.0}, std::numeric_limits<f64>::infinity(), {}, {}, hit));
}

KIMIA_TEST(physics_triangle_mesh_bvh_matches_brute_force_sweeps) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  std::vector<CollisionTriangle> geometry;
  for (int x = -8; x <= 8; ++x) {
    for (int y = -8; y <= 8; ++y) {
      const f64 fx = static_cast<f64>(x), fy = static_cast<f64>(y);
      geometry.push_back({{fx, fy, 0.1 * fx}, {fx + 0.7, fy, 0.1 * fx}, {fx, fy + 0.7, 0.1 * fx}});
    }
  }
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(geometry));
  // Reproducible varied sweeps, including both sides and mesh translation.
  unsigned int state = 0x8a3125U;
  const auto random = [&state]() {
    state = state * 1664525U + 1013904223U;
    return static_cast<f64>(state >> 8U) / 16777216.0;
  };
  for (int query = 0; query < 300; ++query) {
    const Vec3 start{random() * 20.0 - 10.0, random() * 20.0 - 10.0, random() * 6.0 - 3.0};
    const Vec3 delta{random() * 4.0 - 2.0, random() * 4.0 - 2.0, random() * 8.0 - 4.0};
    const Vec3 meshDelta{random() - 0.5, random() - 0.5, random() - 0.5};
    const f64 radius = 0.05 + random() * 0.5;
    SphereTriangleHit accelerated, brute, candidate;
    bool found = false;
    for (const auto& tri : geometry) {
      if (kimia::sweepSphereTriangle(start, radius, delta, tri, meshDelta, candidate) &&
          (!found || candidate.time < brute.time)) {
        found = true;
        brute = candidate;
      }
    }
    const bool acceleratedFound = mesh.sweepSphere(start, radius, delta, meshDelta, accelerated);
    KIMIA_REQUIRE(acceleratedFound == found);
    if (found) {
      KIMIA_REQUIRE(near(accelerated.time, brute.time, 1e-10));
      KIMIA_REQUIRE((accelerated.point - brute.point).length() < 1e-8);
    }
  }
}

KIMIA_TEST(physics_sphere_attractor_is_bounded_and_leaves_ball_free) {
  kimia::PhysicsWorld world;
  kimia::SphereBody body;
  body.position = {0.0, 2.0, 0.0};
  body.mass = 0.5;
  body.windFactor = 0.0;
  const u32 id = world.addSphere(body);
  const kimia::SphereAttractor field{{0.5, 2.0, 0.0}, {}, 1.0, 20.0, 2.0, 2.0};
  KIMIA_REQUIRE(world.setSphereAttractor(id, field));
  world.step();
  const auto* ball = world.sphere(id);
  KIMIA_REQUIRE(ball != nullptr && ball->velocity.x > 0.0);
  KIMIA_REQUIRE(ball->velocity.x <= 2.0 / body.mass * world.fixedDt() + 1e-12);
  KIMIA_REQUIRE(near(ball->velocity.y, -kimia::kGravity * world.fixedDt(), 1e-10));
  // Removing the field does not pin, teleport, or erase the acquired velocity.
  const f64 speed = ball->velocity.x;
  world.clearSphereAttractor(id);
  world.step();
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.x, speed, 1e-12));
  KIMIA_REQUIRE(world.sphere(id)->position.x > 0.0);
  // The force has a hard finite range and does not reach a faraway ball.
  world.sphere(id)->position = {4.0, 2.0, 0.0};
  world.sphere(id)->velocity = {};
  KIMIA_REQUIRE(world.setSphereAttractor(id, field));
  world.step();
  KIMIA_REQUIRE(world.sphere(id)->velocity.x == 0.0);
  KIMIA_REQUIRE(world.removeSphere(id));
  KIMIA_REQUIRE(!world.setSphereAttractor(id, field));
}

KIMIA_TEST(physics_sphere_attractor_damps_relative_motion_and_validates_input) {
  kimia::PhysicsWorld world;
  kimia::SphereBody body;
  body.position = {0.0, 3.0, 0.0};
  body.velocity = {2.0, 0.0, 0.0};
  const u32 id = world.addSphere(body);
  kimia::SphereAttractor field{{0.0, 3.0, 0.0}, {}, 2.0, 10.0, 4.0, 10.0};
  KIMIA_REQUIRE(world.setSphereAttractor(id, field));
  kimia::SphereAttractor invalid = field;
  invalid.range = std::numeric_limits<f64>::quiet_NaN();
  KIMIA_REQUIRE(!world.setSphereAttractor(id, invalid));
  world.step();
  KIMIA_REQUIRE(world.sphere(id)->velocity.x < 2.0);  // old valid field remains
  world.clear();
  const u32 second = world.addSphere(body);
  world.step();
  KIMIA_REQUIRE(near(world.sphere(second)->velocity.x, 2.0, 1e-12));
}

KIMIA_TEST(physics_sphere_attractor_respects_static_barrier_and_release) {
  PhysicsWorld world;
  // The target is behind a wall: the field must not teleport the sphere through it.
  world.addBox({1.5, 0.0, 0.0}, {0.1, 100.0, 2.0});
  SphereBody ball;
  ball.position = {0.0, 5.0, 0.0};
  ball.radius = 0.2;
  ball.restitution = 0.0;
  ball.friction = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.setSphereAttractor(id, {{2.5, 5.0, 0.0}, {}, 3.0, 20.0, 4.0, 10.0}));
  f64 furthest = 0.0;
  for (int i = 0; i < 240; ++i) {
    world.step();
    furthest = std::max(furthest, world.sphere(id)->position.x);
  }
  KIMIA_REQUIRE(furthest > 1.0 && furthest <= 1.2 + 1e-9);
  // A kick after clearing the field is not pulled back by a stale force.
  world.clearSphereAttractor(id);
  world.sphere(id)->velocity = {-3.0, 0.0, 0.0};
  world.step();
  KIMIA_REQUIRE(near(world.sphere(id)->velocity.x, -3.0, 1e-12));
}

KIMIA_TEST(physics_sphere_attractor_fixed_target_is_host_rate_independent) {
  const auto simulate = [](int frames, f64 hostDt) {
    PhysicsWorld world;
    SphereBody ball;
    ball.position = {0.0, 20.0, 0.0};
    const u32 id = world.addSphere(ball);
    const kimia::SphereAttractor field{{1.0, 0.0, 0.5}, {0.5, 0.0, 0.0}, 3.0, 12.0, 3.0, 8.0};
    if (!world.setSphereAttractor(id, field)) return SphereBody{};
    for (int i = 0; i < frames; ++i) world.advance(hostDt);
    return *world.sphere(id);
  };
  const SphereBody at30 = simulate(30, 1.0 / 30.0);
  const SphereBody at60 = simulate(60, 1.0 / 60.0);
  const SphereBody at120 = simulate(120, 1.0 / 120.0);
  const SphereBody at240 = simulate(240, 1.0 / 240.0);
  KIMIA_REQUIRE(at120.position.x > 0.0);
  KIMIA_REQUIRE((at30.position - at120.position).length() < 1e-10);
  KIMIA_REQUIRE((at60.position - at120.position).length() < 1e-10);
  KIMIA_REQUIRE((at240.position - at120.position).length() < 1e-10);
  KIMIA_REQUIRE((at30.velocity - at120.velocity).length() < 1e-10);
  KIMIA_REQUIRE((at60.velocity - at120.velocity).length() < 1e-10);
  KIMIA_REQUIRE((at240.velocity - at120.velocity).length() < 1e-10);
}

KIMIA_TEST(physics_triangle_mesh_rigid_pose_matches_world_triangle_sweeps) {
  using kimia::CollisionTriangle;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  using kimia::TriangleMeshPose;
  const std::vector<CollisionTriangle> triangles{
      {{-1.0, 0.0, 0.0}, {-0.8, 0.0, 0.0}, {-0.8, 2.0, 0.0}},
      {{-1.0, 0.0, 0.0}, {-0.8, 2.0, 0.0}, {-1.0, 2.0, 0.0}},
      {{0.8, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 2.0, 0.0}},
      {{0.8, 0.0, 0.0}, {1.0, 2.0, 0.0}, {0.8, 2.0, 0.0}},
      {{-1.0, 2.0, 0.0}, {1.0, 2.0, 0.0}, {1.0, 2.2, 0.0}},
      {{-1.0, 2.0, 0.0}, {1.0, 2.2, 0.0}, {-1.0, 2.2, 0.0}},
  };
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(triangles));
  const TriangleMeshPose pose{{4.0, 2.0, -3.0}, kimia::Quat::fromAxisAngle({0.0, 1.0, 0.0}, kimia::kPi / 2.0)};
  const auto world = [&pose](Vec3 p) { return pose.position + pose.rotation.rotate(p); };
  const Vec3 delta = pose.rotation.rotate({0.0, 0.0, -4.0});
  SphereTriangleHit hit;
  // Even after turning and translating the mesh, the actual opening remains empty.
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose(pose, world({0.0, 1.0, 2.0}), 0.1, delta, {}, hit));
  KIMIA_REQUIRE(mesh.sweepSphereAtPose(pose, world({0.9, 1.0, 2.0}), 0.1, delta, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.475, 1e-9));
  KIMIA_REQUIRE((hit.normal - pose.rotation.rotate({0.0, 0.0, 1.0})).length() < 1e-9);
  KIMIA_REQUIRE((hit.point - world({0.9, 1.0, 0.0})).length() < 1e-9);
  // Compare a range of translated sphere/mesh paths with independent world-space triangles.
  for (int i = 0; i < 100; ++i) {
    const f64 x = -1.3 + static_cast<f64>(i % 25) * 0.11;
    const f64 y = 0.15 + static_cast<f64>(i / 25) * 0.65;
    const Vec3 start = world({x, y, 2.0});
    const Vec3 meshDelta = pose.rotation.rotate({0.1, 0.0, 0.3});
    SphereTriangleHit expected, candidate, actual;
    bool found = false;
    for (const auto& tri : triangles) {
      const CollisionTriangle transformed{world(tri.a), world(tri.b), world(tri.c)};
      if (kimia::sweepSphereTriangle(start, 0.12, delta, transformed, meshDelta, candidate) &&
          (!found || candidate.time < expected.time)) { found = true; expected = candidate; }
    }
    KIMIA_REQUIRE(mesh.sweepSphereAtPose(pose, start, 0.12, delta, meshDelta, actual) == found);
    if (found) {
      KIMIA_REQUIRE(near(actual.time, expected.time, 1e-9));
      KIMIA_REQUIRE((actual.point - expected.point).length() < 1e-8);
    }
  }
  const SphereTriangleHit untouched{0.7, {9.0, 0.0, 0.0}, {}};
  hit = untouched;
  TriangleMeshPose invalid = pose;
  invalid.rotation = {0.0, 0.0, 0.0, 0.0};
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose(invalid, {}, 1.0, {}, {}, hit));
  KIMIA_REQUIRE(hit.time == untouched.time && hit.point.x == untouched.point.x);
}

KIMIA_TEST(physics_triangle_mesh_plane_sweep_uses_rotated_surface_vertices) {
  using kimia::CollisionTriangle;
  using kimia::MeshPlaneHit;
  using kimia::TriangleCollisionMesh;
  using kimia::TriangleMeshPose;
  const std::vector<CollisionTriangle> triangles{
      {{0.0, 1.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 1.0, 0.0}},
      {{2.0, 0.0, 0.0}, {3.0, 0.0, 1.0}, {2.0, 1.0, 0.0}},
  };
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(triangles));
  const TriangleMeshPose pose{{1.0, 5.0, 2.0}, kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, -kimia::kPi / 2.0)};
  MeshPlaneHit hit;
  KIMIA_REQUIRE(mesh.sweepPlaneAtPose(pose, {0.0, 2.0, 0.0}, 0.0, {0.0, -4.0, 0.0}, hit));
  KIMIA_REQUIRE(near(hit.initialDistance, 2.0, 1e-9));
  KIMIA_REQUIRE(near(hit.time, 0.5, 1e-9));
  KIMIA_REQUIRE(near(hit.point.y, 0.0, 1e-9) && near(hit.point.z, 3.0, 1e-9));
  KIMIA_REQUIRE(near(hit.normal.y, 1.0, 1e-12));
  const MeshPlaneHit saved = hit;
  KIMIA_REQUIRE(!mesh.sweepPlaneAtPose(pose, {0.0, 1.0, 0.0}, 0.0, {0.0, 1.0, 0.0}, hit));
  KIMIA_REQUIRE(hit.time == saved.time && hit.point.z == saved.point.z);
  TriangleMeshPose penetrating = pose;
  penetrating.position.y = 2.5;
  KIMIA_REQUIRE(mesh.sweepPlaneAtPose(penetrating, {0.0, 1.0, 0.0}, 0.0, {}, hit));
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.initialDistance, -0.5, 1e-9));
  KIMIA_REQUIRE(!mesh.sweepPlaneAtPose(pose, {}, 0.0, {}, hit));
  KIMIA_REQUIRE(!mesh.sweepPlaneAtPose(pose, {0.0, 1.0, 0.0}, std::numeric_limits<f64>::infinity(), {}, hit));
  // Check BVH support against a brute-force world-space minimum for many orientations.
  for (int i = 0; i < 72; ++i) {
    TriangleMeshPose p{{-1.0, 10.0, 3.0}, kimia::quatFromEuler(0.1 * i, 0.07 * i, -0.04 * i)};
    f64 minimumY = std::numeric_limits<f64>::infinity();
    for (const auto& tri : triangles) {
      for (const Vec3& v : {tri.a, tri.b, tri.c}) minimumY = std::min(minimumY, (p.position + p.rotation.rotate(v)).y);
    }
    KIMIA_REQUIRE(mesh.sweepPlaneAtPose(p, {0.0, 1.0, 0.0}, 0.0, {0.0, -20.0, 0.0}, hit));
    KIMIA_REQUIRE(near(hit.initialDistance, minimumY, 1e-9));
    KIMIA_REQUIRE(near(hit.time, minimumY / 20.0, 1e-9));
    KIMIA_REQUIRE(near(hit.point.y, 0.0, 1e-9));
  }
}

KIMIA_TEST(physics_triangle_mesh_indexed_real_goal_supports_hollow_opening) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) {
    std::printf("SKIP: assets/street not next to the test runner\n");
    return;
  }
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(model->mesh.positions, model->mesh.indices));
  const usize triangles = mesh.triangleCount();
  KIMIA_REQUIRE(triangles == model->mesh.indices.size() / 3U && triangles > 0U);
  kimia::SphereTriangleHit hit;
  const kimia::TriangleMeshPose pose{{2.0, 3.0, -1.0}, kimia::Quat::fromAxisAngle({0.0, 1.0, 0.0}, 0.7)};
  const auto world = [&pose](Vec3 p) { return pose.position + pose.rotation.rotate(p); };
  const Vec3 sweep = pose.rotation.rotate({0.0, 0.0, -0.4});
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose(pose, world({0.0, 0.5, 0.2}), 0.1, sweep, {}, hit));
  KIMIA_REQUIRE(mesh.sweepSphereAtPose(pose, world({0.8, 0.5, 0.2}), 0.1, sweep, {}, hit));
  kimia::MeshPlaneHit plane;
  KIMIA_REQUIRE(mesh.sweepPlaneAtPose(pose, {0.0, 1.0, 0.0}, 0.0, {0.0, -4.0, 0.0}, plane));
  KIMIA_REQUIRE(near(plane.time, 0.75, 1e-9) && near(plane.point.y, 0.0, 1e-9));
  // Failed indexed rebuilds never destroy the existing collider.
  KIMIA_REQUIRE(!mesh.buildIndexed(model->mesh.positions, {0U, 1U, static_cast<u32>(model->mesh.positions.size())}));
  KIMIA_REQUIRE(!mesh.buildIndexed(model->mesh.positions, model->mesh.indices, {1.0, 0.0, 1.0}));
  KIMIA_REQUIRE(mesh.triangleCount() == triangles);
  KIMIA_REQUIRE(mesh.sweepSphereAtPose(pose, world({0.8, 0.5, 0.2}), 0.1, sweep, {}, hit));
}

KIMIA_TEST(physics_triangle_mesh_rotating_plane_sweep_checks_mid_arc_and_tangent) {
  using kimia::TriangleCollisionMesh;
  using kimia::TriangleMeshPose;
  using kimia::MeshPlaneHit;
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{1.0, 0.0, 0.0}, {0.5, 0.0, 0.0}, {0.5, 0.0, 0.2}}}));
  TriangleMeshPose pose{{0.0, 0.6, 0.0}, {}};
  MeshPlaneHit hit;
  // Both endpoints are above the ground: the long vertex dips through it mid-rotation.
  KIMIA_REQUIRE(mesh.sweepPlaneRotating(pose, {0.0, 0.0, 1.0}, -kimia::kPi,
                                       {0.0, 1.0, 0.0}, 0.0, {}, hit));
  KIMIA_REQUIRE(near(hit.time, std::asin(0.6) / kimia::kPi, 1e-8));
  KIMIA_REQUIRE(near(hit.initialDistance, 0.6, 1e-12));
  KIMIA_REQUIRE(std::abs(hit.point.y) < 2e-9 && near(hit.point.x, 0.8, 1e-8));
  // Exact tangency at the middle of the arc is a hit, a clear miss is not.
  pose.position.y = 1.0;
  KIMIA_REQUIRE(mesh.sweepPlaneRotating(pose, {0.0, 0.0, 1.0}, -kimia::kPi,
                                       {0.0, 1.0, 0.0}, 0.0, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.5, 3e-5));
  const MeshPlaneHit saved = hit;
  pose.position.y = 1.0001;
  KIMIA_REQUIRE(!mesh.sweepPlaneRotating(pose, {0.0, 0.0, 1.0}, -kimia::kPi,
                                        {0.0, 1.0, 0.0}, 0.0, {}, hit));
  KIMIA_REQUIRE(hit.time == saved.time);
  KIMIA_REQUIRE(!mesh.sweepPlaneRotating(pose, {}, 1.0, {0.0, 1.0, 0.0}, 0.0, {}, hit));
  KIMIA_REQUIRE(!mesh.sweepPlaneRotating(pose, {0.0, 0.0, 1.0}, 4.0, {0.0, 1.0, 0.0}, 0.0, {}, hit));
  // No rotation delegates to the exact linear sweep.
  KIMIA_REQUIRE(mesh.sweepPlaneRotating(pose, {}, 0.0, {0.0, 1.0, 0.0}, 0.0, {0.0, -2.0, 0.0}, hit));
  KIMIA_REQUIRE(near(hit.time, 1.0001 / 2.0, 1e-9));
}

KIMIA_TEST(physics_triangle_mesh_rotating_plane_sweep_matches_sampled_motion) {
  using kimia::CollisionTriangle;
  using kimia::TriangleCollisionMesh;
  using kimia::TriangleMeshPose;
  using kimia::MeshPlaneHit;
  const std::vector<CollisionTriangle> triangles{
      {{-0.7, -0.4, 0.2}, {1.2, 0.1, -0.2}, {0.0, 0.8, 0.4}},
      {{0.0, 0.8, 0.4}, {-0.7, -0.4, 0.2}, {-0.3, 0.4, -1.0}}};
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(triangles));
  const Vec3 axis = Vec3{0.3, 0.8, -0.5}.normalized();
  for (int i = 0; i < 36; ++i) {
    const TriangleMeshPose pose{{0.0, 1.1 + 0.04 * (i % 5), 0.0},
                                kimia::quatFromEuler(i * 0.1, i * 0.05, i * -0.08)};
    const f64 angle = (i % 2 == 0 ? 1.0 : -1.0) * (0.4 + 0.07 * (i % 20));
    const Vec3 delta{0.2, -0.7 - 0.05 * (i % 7), -0.3};
    MeshPlaneHit hit;
    const bool found = mesh.sweepPlaneRotating(pose, axis, angle, {0.0, 1.0, 0.0}, 0.0, delta, hit);
    f64 sampledTime = -1.0;
    for (int step = 0; step <= 5000; ++step) {
      const f64 t = static_cast<f64>(step) / 5000.0;
      const kimia::Quat q = kimia::Quat::fromAxisAngle(axis, angle * t) * pose.rotation;
      f64 minY = std::numeric_limits<f64>::infinity();
      for (const auto& tri : triangles)
        for (const Vec3& p : {tri.a, tri.b, tri.c}) minY = std::min(minY, (pose.position + delta * t + q.rotate(p)).y);
      if (minY <= 0.0) { sampledTime = t; break; }
    }
    if (sampledTime >= 0.0) {
      KIMIA_REQUIRE(found);
      KIMIA_REQUIRE(hit.time <= sampledTime + 1e-9 && hit.time >= sampledTime - 0.00021);
      KIMIA_REQUIRE(hit.point.y <= 2e-9);
    } else if (found) {
      // A true tangency could fall between samples; confirm the reported point.
      KIMIA_REQUIRE(std::abs(hit.point.y) <= 2e-9);
    }
  }
}

KIMIA_TEST(physics_triangle_mesh_indexed_bakes_nonuniform_mirrored_scale) {
  const std::vector<Vec3> vertices{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
  const std::vector<u32> indices{0U, 1U, 2U};
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(vertices, indices, {-2.0, 3.0, 0.5}));
  kimia::SphereTriangleHit hit;
  KIMIA_REQUIRE(mesh.sweepSphereAtPose({}, {-1.0, 1.0, 1.0}, 0.2, {0.0, 0.0, -2.0}, {}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.4, 1e-9));
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose({}, {1.0, 1.0, 1.0}, 0.2, {0.0, 0.0, -2.0}, {}, hit));
  KIMIA_REQUIRE(!mesh.buildIndexed(vertices, {0U, 0U, 1U})); // degenerate face
  KIMIA_REQUIRE(!mesh.buildIndexed(vertices, {0U, 1U})); // incomplete triangle
  KIMIA_REQUIRE(mesh.triangleCount() == 1U);
}

KIMIA_TEST(physics_triangle_mesh_plane_uses_real_vertex_not_aabb_corner) {
  kimia::TriangleCollisionMesh mesh;
  // The AABB corner (0, 0, 0) is not on this triangle. Using it would report
  // a plane hit too early; the real minimum of x+y is 1.
  KIMIA_REQUIRE(mesh.build({{{0.0, 1.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}}}));
  const kimia::TriangleMeshPose pose{{0.0, 3.0, 0.0}, {}};
  kimia::MeshPlaneHit hit;
  KIMIA_REQUIRE(mesh.sweepPlaneAtPose(pose, {1.0, 1.0, 0.0}, 0.0, {-4.0, -4.0, 0.0}, hit));
  KIMIA_REQUIRE(near(hit.time, 0.5, 1e-10));
  KIMIA_REQUIRE(near(hit.point.x + hit.point.y, 0.0, 1e-10));
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_catches_mid_arc) {
  using kimia::CollisionTriangle;
  using kimia::MeshSweepStatus;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  const CollisionTriangle triangle{{0.8, -0.1, 0.0}, {1.2, -0.1, 0.0}, {1.0, 0.2, 0.0}};
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({triangle}));
  SphereTriangleHit hit;
  const Vec3 ball{0.0, 1.0, 0.0};
  // Both endpoint poses miss. The spinning triangle sweeps across a stationary ball.
  const kimia::TriangleMeshPose end{{}, kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, kimia::kPi)};
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose({}, ball, 0.05, {}, {}, hit));
  KIMIA_REQUIRE(!mesh.sweepSphereAtPose(end, ball, 0.05, {}, {}, hit));
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, kimia::kPi, ball, 0.05, {}, {}, hit) ==
                MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time > 0.35 && hit.time < 0.5);
  KIMIA_REQUIRE(near((hit.point - ball).length(), 0.05, 2e-7));
  KIMIA_REQUIRE(near(hit.normal.length(), 1.0, 1e-9));
  KIMIA_REQUIRE((hit.normal - (ball - hit.point).normalized()).length() < 1e-8);
  // Just one iteration is insufficient and MUST NOT be reported as a miss.
  const SphereTriangleHit saved = hit;
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, kimia::kPi, ball, 0.05, {}, {}, hit, 1U) ==
                MeshSweepStatus::Indeterminate);
  KIMIA_REQUIRE(hit.time == saved.time && hit.point.x == saved.point.x);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 1.0, ball, 0.05, {}, {}, hit) == MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, 4.0, ball, 0.05, {}, {}, hit) ==
                MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, kimia::kPi, ball, -1.0, {}, {}, hit) ==
                MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {}, 0.0, {1.0, 0.0, 1.0}, 0.05, {0.0, 0.0, -2.0}, {}, hit) ==
                MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 0.475, 1e-9));
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_goal_opening_and_post) {
  using kimia::CollisionTriangle;
  using kimia::MeshSweepStatus;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  const std::vector<CollisionTriangle> goal{
      {{-1.1, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {-1.0, 2.0, 0.0}},
      {{-1.1, 0.0, 0.0}, {-1.0, 2.0, 0.0}, {-1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 0.0, 0.0}, {1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 2.0, 0.0}, {1.0, 2.0, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}, {-1.1, 2.1, 0.0}},
  };
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(goal));
  SphereTriangleHit hit;
  const Vec3 axis{0.0, 1.0, 0.0};
  // Crossing the centre does not collide with an imagined bounding-box face.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, axis, 0.3, {0.0, 1.0, 3.0}, 0.1,
                                         {0.0, 0.0, -6.0}, {}, hit) == MeshSweepStatus::Miss);
  // A post itself sweeps around and reaches the resting ball between endpoints.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, axis, kimia::kPi / 2.0, {0.0, 1.0, -1.05}, 0.1,
                                         {}, {}, hit) == MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time > 0.8 && hit.time <= 1.0);
  KIMIA_REQUIRE(near((hit.point - Vec3{0.0, 1.0, -1.05}).length(), 0.1, 2e-7));
  // A moving frame and a fast ball are handled in relative space.
  const kimia::TriangleMeshPose pose{{2.0, 0.0, 1.0}, kimia::Quat::fromAxisAngle(axis, 0.4)};
  const Vec3 localTarget{1.05, 1.0, 0.0};
  const Vec3 centerAtEnd = pose.position + pose.rotation.rotate(localTarget) + Vec3{0.3, 0.0, 0.0};
  const Vec3 start = centerAtEnd + pose.rotation.rotate({0.0, 0.0, 5.0});
  KIMIA_REQUIRE(mesh.sweepSphereRotating(pose, axis, 0.05, start, 0.1,
                                         pose.rotation.rotate({0.0, 0.0, -10.0}),
                                         {0.3, 0.0, 0.0}, hit) == MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time > 0.3 && hit.time < 0.7);
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_matches_dense_samples) {
  using kimia::CollisionTriangle;
  using kimia::MeshSweepStatus;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  using kimia::TriangleMeshPose;
  const CollisionTriangle tri{{-0.5, -0.4, 0.0}, {0.6, -0.3, 0.0}, {0.0, 0.7, 0.0}};
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({tri}));
  unsigned int state = 0x6c13a9U;
  const auto random = [&state]() {
    state = state * 1664525U + 1013904223U;
    return static_cast<f64>(state >> 8U) / 16777216.0;
  };
  int sampledHits = 0;
  for (int sample = 0; sample < 160; ++sample) {
    const TriangleMeshPose pose{{random() - 0.5, random() - 0.5, random() - 0.5},
                                kimia::quatFromEuler(random(), random(), random())};
    const Vec3 axis = Vec3{0.3 + random(), 0.3 + random(), 0.3 + random()}.normalized();
    const f64 angle = (random() - 0.5) * 2.0;
    const Vec3 meshDelta{random() * 0.4 - 0.2, random() * 0.4 - 0.2, random() * 0.4 - 0.2};
    const Vec3 localStart{random() * 1.6 - 0.8, random() * 1.6 - 0.8, 1.0};
    const Vec3 start = pose.position + pose.rotation.rotate(localStart);
    const Vec3 delta = pose.rotation.rotate({random() * 0.4 - 0.2, random() * 0.4 - 0.2, -2.0});
    const f64 radius = 0.05 + random() * 0.15;
    SphereTriangleHit actual;
    const MeshSweepStatus status = mesh.sweepSphereRotating(pose, axis, angle, start, radius,
                                                            delta, meshDelta, actual);
    KIMIA_REQUIRE(status != MeshSweepStatus::Invalid);
    f64 firstSample = -1.0;
    for (int step = 0; step <= 2500; ++step) {
      const f64 t = static_cast<f64>(step) / 2500.0;
      const kimia::Quat q = kimia::Quat::fromAxisAngle(axis, angle * t) * pose.rotation;
      const Vec3 offset = pose.position + meshDelta * t;
      const CollisionTriangle world{offset + q.rotate(tri.a), offset + q.rotate(tri.b), offset + q.rotate(tri.c)};
      SphereTriangleHit atTime;
      if (kimia::sweepSphereTriangle(start + delta * t, radius, {}, world, {}, atTime)) {
        firstSample = t;
        break;
      }
    }
    if (firstSample >= 0.0) {
      ++sampledHits;
      KIMIA_REQUIRE(status != MeshSweepStatus::Miss);
      if (status == MeshSweepStatus::Hit) KIMIA_REQUIRE(actual.time <= firstSample + 1e-8);
    }
    if (status == MeshSweepStatus::Hit) {
      const Vec3 center = start + delta * actual.time;
      KIMIA_REQUIRE((center - actual.point).length() <= radius + 2e-7);
      KIMIA_REQUIRE(near(actual.normal.length(), 1.0, 1e-8));
    }
  }
  KIMIA_REQUIRE(sampledHits > 40);
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_bvh_prunes_far_geometry) {
  using kimia::CollisionTriangle;
  using kimia::MeshSweepStatus;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  std::vector<CollisionTriangle> geometry{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}};
  for (int i = 0; i < 1024; ++i) {
    const f64 x = 30.0 + static_cast<f64>(i) * 2.0;
    geometry.push_back({{x, 0.0, 0.0}, {x + 1.0, 0.0, 0.0}, {x, 1.0, 0.0}});
  }
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(geometry));
  SphereTriangleHit hit;
  usize tested = 0U;
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 1.0, 0.0}, 0.02, {0.2, 0.2, 2.0}, 0.1,
                                         {0.0, 0.0, -4.0}, {}, hit, 256U, &tested) == MeshSweepStatus::Hit);
  KIMIA_REQUIRE(tested < 20U);
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_real_goal) {
  using kimia::MeshSweepStatus;
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) {
    std::printf("SKIP: assets/street not next to the test runner\n");
    return;
  }
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(model->mesh.positions, model->mesh.indices));
  kimia::SphereTriangleHit hit;
  // The ball crosses the front opening while the actual OBJ turns slightly.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 1.0, 0.0}, 0.1, {0.0, 0.5, 0.2}, 0.08,
                                         {0.0, 0.0, -0.4}, {}, hit) == MeshSweepStatus::Miss);
  // A fast shot aimed at the rotating right post cannot pass through it.
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 1.0, 0.0}, 0.05, {0.8, 0.5, 2.0}, 0.08,
                                         {0.0, 0.0, -4.0}, {}, hit) == MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time > 0.25 && hit.time < 0.75);
  KIMIA_REQUIRE(((Vec3{0.8, 0.5, 2.0} + Vec3{0.0, 0.0, -4.0} * hit.time) - hit.point).length() <= 0.0800002);
}

KIMIA_TEST(physics_triangle_mesh_rotating_sphere_overlap_and_grazing) {
  using kimia::MeshSweepStatus;
  using kimia::SphereTriangleHit;
  using kimia::TriangleCollisionMesh;
  TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{1.0, 0.0, 0.0}, {0.5, 0.0, 0.2}, {0.5, 0.0, -0.2}}}));
  SphereTriangleHit hit;
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, 0.4, {0.7, 0.0, 0.0}, 0.1,
                                         {}, {}, hit) == MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.normal.length(), 1.0, 1e-9));
  // Vertex grazes the sphere halfway through the turn. The conservative
  // algorithm may require further subdivision, but must never call it a miss.
  const MeshSweepStatus tangent = mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, kimia::kPi,
                                                           {0.0, 1.1, 0.0}, 0.1, {}, {}, hit);
  KIMIA_REQUIRE(tangent == MeshSweepStatus::Hit || tangent == MeshSweepStatus::Indeterminate);
  if (tangent == MeshSweepStatus::Hit) {
    KIMIA_REQUIRE(near(hit.time, 0.5, 0.001));
    KIMIA_REQUIRE((hit.point - Vec3{0.0, 1.1, 0.0}).length() <= 0.1000002);
  }
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, 0.4, {2.0, 2.0, 2.0}, 0.1,
                                         {}, {}, hit) == MeshSweepStatus::Miss);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, 0.4, {}, 0.1, {}, {}, hit, 0U) ==
                MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0.0, 0.0, 1.0}, 0.4, {},
                                         std::numeric_limits<f64>::max(), {}, {}, hit) == MeshSweepStatus::Invalid);
}

KIMIA_TEST(physics_rigid_impact_conserves_linear_momentum_and_energy) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactResult;
  using kimia::RigidImpactStatus;
  RigidContactBody a, b;
  a.inverseMass = 0.5;  // 2 kg
  b.inverseMass = 1.0;  // 1 kg
  b.linearVelocity = {-3.0, 0.0, 0.0};
  RigidImpactResult result;
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {2.0, 0.0, 0.0}, 1.0, 0.0, &result) ==
                RigidImpactStatus::Applied);
  KIMIA_REQUIRE(near(a.linearVelocity.x, -2.0, 1e-12));
  KIMIA_REQUIRE(near(b.linearVelocity.x, 1.0, 1e-12));
  KIMIA_REQUIRE(near(2.0 * a.linearVelocity.x + b.linearVelocity.x, -3.0, 1e-12));
  KIMIA_REQUIRE(near(a.linearVelocity.lengthSquared() + 0.5 * b.linearVelocity.lengthSquared(), 4.5, 1e-12));
  KIMIA_REQUIRE(near(result.normalImpulse, 4.0, 1e-12));
  KIMIA_REQUIRE(result.frictionImpulse.length() == 0.0);
}

KIMIA_TEST(physics_rigid_impact_on_mesh_surface_produces_angular_response) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactStatus;
  // A real narrow-phase hit on a triangular surface, not an AABB proxy.
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, -1.0, 0.0}, {1.0, -1.0, 0.0}, {0.0, 1.0, 0.0}}}));
  kimia::SphereTriangleHit hit;
  KIMIA_REQUIRE(mesh.sweepSphereAtPose({}, {0.5, 0.0, 1.0}, 0.1, {0.0, 0.0, -2.0}, {}, hit));
  RigidContactBody body, ball;
  body.inverseMass = 0.5;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.inverseMass = 1.0;
  ball.position = Vec3{0.5, 0.0, 1.0} + Vec3{0.0, 0.0, -2.0} * hit.time;
  ball.linearVelocity = {0.0, 0.0, -2.0};
  const Vec3 initialMomentum = ball.linearVelocity;
  const Vec3 initialAngular = kimia::cross(ball.position, ball.linearVelocity);
  KIMIA_REQUIRE(kimia::resolveRigidImpact(body, ball, hit.point, hit.normal, 1.0, 0.0) ==
                RigidImpactStatus::Applied);
  KIMIA_REQUIRE(body.linearVelocity.z < 0.0 && body.angularVelocity.y > 0.0);
  const Vec3 finalMomentum = body.linearVelocity * 2.0 + ball.linearVelocity;
  const Vec3 finalAngular = body.angularVelocity + kimia::cross(ball.position, ball.linearVelocity);
  KIMIA_REQUIRE((finalMomentum - initialMomentum).length() < 1e-10);
  KIMIA_REQUIRE((finalAngular - initialAngular).length() < 1e-10);
  const f64 energy = body.linearVelocity.lengthSquared() + 0.5 * body.angularVelocity.lengthSquared() +
                     0.5 * ball.linearVelocity.lengthSquared();
  KIMIA_REQUIRE(near(energy, 2.0, 1e-9));
}

KIMIA_TEST(physics_rigid_impact_friction_is_coulomb_limited) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactStatus;
  using kimia::RigidImpactResult;
  RigidContactBody plane, ball;
  ball.position = {0.0, 1.0, 0.0};
  ball.linearVelocity = {2.0, -1.0, 0.0};
  ball.inverseMass = 1.0;
  ball.inverseInertia = {2.5, 2.5, 2.5};  // solid unit sphere of unit mass
  RigidImpactResult result;
  KIMIA_REQUIRE(kimia::resolveRigidImpact(plane, ball, {}, {0.0, 1.0, 0.0}, 0.0, 0.5, &result) ==
                RigidImpactStatus::Applied);
  KIMIA_REQUIRE(near(result.normalImpulse, 1.0, 1e-12));
  KIMIA_REQUIRE(near(result.frictionImpulse.x, -0.5, 1e-12));
  KIMIA_REQUIRE(near(ball.linearVelocity.x, 1.5, 1e-12) && near(ball.linearVelocity.y, 0.0, 1e-12));
  KIMIA_REQUIRE(near(ball.angularVelocity.z, -1.25, 1e-12));
  KIMIA_REQUIRE(result.frictionImpulse.length() <= 0.5 * result.normalImpulse + 1e-12);
  // Translation plus rotational energy cannot increase under this impact.
  const f64 energy = 0.5 * ball.linearVelocity.lengthSquared() + 0.2 * ball.angularVelocity.lengthSquared();
  KIMIA_REQUIRE(energy < 2.5);
}

KIMIA_TEST(physics_rigid_impact_rotates_principal_inertia_to_world_space) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactStatus;
  RigidContactBody a, b;
  a.orientation = kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, kimia::kPi / 2.0);
  a.inverseInertia = {2.0, 0.5, 1.0};
  b.position = {0.0, 0.0, 1.0};
  b.linearVelocity = {0.0, 0.0, -2.0};
  b.inverseMass = 1.0;
  // r=(1,0,0), normal +Z: torque is around world Y, which maps to local X.
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 0.0, 0.0) ==
                RigidImpactStatus::Applied);
  KIMIA_REQUIRE(near(a.angularVelocity.y, 4.0 / 3.0, 1e-10));
  KIMIA_REQUIRE(near(b.linearVelocity.z, -4.0 / 3.0, 1e-10));
}

KIMIA_TEST(physics_rigid_impact_rejects_invalid_and_separating_without_mutation) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactStatus;
  using kimia::RigidImpactResult;
  RigidContactBody a, b;
  a.inverseMass = 1.0;
  b.inverseMass = 1.0;
  b.linearVelocity = {1.0, 0.0, 0.0};
  RigidImpactResult result{42.0, {9.0, 0.0, 0.0}};
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {1.0, 0.0, 0.0}, 0.5, 0.1, &result) ==
                RigidImpactStatus::Separating);
  KIMIA_REQUIRE(b.linearVelocity.x == 1.0 && result.normalImpulse == 42.0);
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {}, 0.5, 0.1, &result) == RigidImpactStatus::Invalid);
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {1.0, 0.0, 0.0}, 1.01, 0.1, &result) == RigidImpactStatus::Invalid);
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, a, {}, {1.0, 0.0, 0.0}, 0.5, 0.1, &result) == RigidImpactStatus::Invalid);
  b.orientation = {0.0, 0.0, 0.0, 0.0};
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {1.0, 0.0, 0.0}, 0.5, 0.1, &result) == RigidImpactStatus::Invalid);
  KIMIA_REQUIRE(result.normalImpulse == 42.0 && a.linearVelocity.length() == 0.0 && b.linearVelocity.x == 1.0);
  b.orientation = {};
  a.inverseMass = b.inverseMass = 0.0;
  b.linearVelocity.x = -1.0;
  KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, {}, {1.0, 0.0, 0.0}, 0.0, 0.0, &result) ==
                RigidImpactStatus::Immovable);
  KIMIA_REQUIRE(b.linearVelocity.x == -1.0 && result.normalImpulse == 42.0);
}

KIMIA_TEST(physics_mesh_impact_step_moves_both_to_collision_and_exchanges_impulse) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, -1.0, 0.0}, {1.0, -1.0, 0.0}, {0.0, 1.0, 0.0}}}));
  kimia::RigidContactBody body, ball;
  body.inverseMass = 0.5;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.position = {0.5, 0.0, 1.0};
  ball.linearVelocity = {0.0, 0.0, -2.0};
  ball.inverseMass = 1.0;
  kimia::MeshImpactStepResult step;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.1, 1.0, 1.0, 0.0, step) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(near(step.consumedSeconds, 0.45, 1e-9));
  KIMIA_REQUIRE(near(ball.position.z, 0.1, 1e-9));
  KIMIA_REQUIRE(body.angularVelocity.y > 0.0 && body.linearVelocity.z < 0.0 && ball.linearVelocity.z > 0.0);
  KIMIA_REQUIRE(near(body.linearVelocity.z * 2.0 + ball.linearVelocity.z, -2.0, 1e-9));
  KIMIA_REQUIRE(near(body.linearVelocity.lengthSquared() + 0.5 * body.angularVelocity.lengthSquared() +
                     0.5 * ball.linearVelocity.lengthSquared(), 2.0, 1e-9));
  KIMIA_REQUIRE(near(step.normal.z, 1.0, 1e-9) && step.impulse.normalImpulse > 0.0);
}

KIMIA_TEST(physics_mesh_impact_step_advances_free_bodies_without_teleport) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0, 10.0, 0.0};
  body.linearVelocity = {1.0, -0.5, 0.0};
  body.angularVelocity = {0.0, 1.0, 0.0};
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.position = {20.0, 10.0, 0.0};
  ball.linearVelocity = {-1.0, -0.5, 0.0};
  ball.inverseMass = 1.0;
  // As with a fixed-step force integration, the caller has updated velocities.
  body.linearVelocity.y -= kimia::kGravity * 0.1;
  ball.linearVelocity.y -= kimia::kGravity * 0.1;
  kimia::MeshImpactStepResult step;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.1, 0.1, 0.4, 0.2, step) ==
                kimia::MeshImpactStepStatus::Advanced);
  KIMIA_REQUIRE(near(step.consumedSeconds, 0.1, 1e-12));
  KIMIA_REQUIRE(near(body.position.x, 0.1, 1e-12) && near(ball.position.x, 19.9, 1e-12));
  KIMIA_REQUIRE(near(body.position.y, 10.0 + (-0.5 - kimia::kGravity * 0.1) * 0.1, 1e-12));
  KIMIA_REQUIRE(near(body.orientation.y, std::sin(0.05), 1e-12));
  KIMIA_REQUIRE(step.impulse.normalImpulse == 0.0);
}

KIMIA_TEST(physics_mesh_impact_step_returns_no_mutation_on_uncertain_or_overlap) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.8, -0.1, 0.0}, {1.2, -0.1, 0.0}, {1.0, 0.2, 0.0}}}));
  kimia::RigidContactBody body, ball;
  body.angularVelocity = {0.0, 0.0, kimia::kPi};
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.position = {0.0, 1.0, 0.0};
  ball.inverseMass = 1.0;
  kimia::MeshImpactStepResult result;
  result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.05, 1.0, 0.0, 0.0, result, 1U) ==
                kimia::MeshImpactStepStatus::Indeterminate);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0 && body.position.length() == 0.0 && ball.position.y == 1.0);
  body.angularVelocity = {};
  ball.position = {1.0, 0.0, 0.01}; // deep initial overlap requires a separate position solver
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.1, 0.1, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0 && near(ball.position.z, 0.01, 1e-12));
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.1, -1.0, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Invalid);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0);
}

KIMIA_TEST(physics_mesh_impact_step_falling_mesh_hits_plane) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}}}));
  kimia::RigidContactBody body;
  body.position = {0.0, 1.0, 0.0};
  body.linearVelocity = {0.0, -2.0, 0.0}; // gravity may be applied by the fixed-step caller
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshPlaneImpact(mesh, body, {0.0, 1.0, 0.0}, 0.0, 1.0, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(near(result.consumedSeconds, 0.5, 1e-9));
  KIMIA_REQUIRE(near(body.position.y, 0.0, 1e-9));
  KIMIA_REQUIRE(near(body.linearVelocity.y, 0.0, 1e-9));
  KIMIA_REQUIRE(near(result.impulse.normalImpulse, 2.0, 1e-9));
  KIMIA_REQUIRE(near(result.point.y, 0.0, 1e-9));
}

KIMIA_TEST(physics_mesh_impact_step_rotating_mesh_ground_generates_torque) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{1.0, 0.0, 0.0}, {0.5, 0.0, 0.0}, {0.5, 0.0, 0.2}}}));
  kimia::RigidContactBody body;
  body.position = {0.0, 0.6, 0.0};
  body.angularVelocity = {0.0, 0.0, -kimia::kPi / 2.0};
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshPlaneImpact(mesh, body, {0.0, 1.0, 0.0}, 0.0, 1.0, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(near(result.consumedSeconds, std::asin(0.6) / (kimia::kPi / 2.0), 1e-8));
  KIMIA_REQUIRE(std::abs(result.point.y) < 2e-9);
  KIMIA_REQUIRE(body.linearVelocity.y > 0.0 && body.angularVelocity.z > -kimia::kPi / 2.0);
  KIMIA_REQUIRE(0.5 * (body.linearVelocity.lengthSquared() + body.angularVelocity.lengthSquared()) <
                0.5 * (kimia::kPi / 2.0) * (kimia::kPi / 2.0));
}

KIMIA_TEST(physics_mesh_impact_step_plane_invalid_and_penetrating_are_atomic) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}}}));
  kimia::RigidContactBody body;
  body.position = {0.0, -1.0, 0.0};
  body.linearVelocity = {0.0, -1.0, 0.0};
  body.inverseMass = 1.0;
  kimia::MeshImpactStepResult result;
  result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshPlaneImpact(mesh, body, {0.0, 1.0, 0.0}, 0.0, 0.1, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(body.position.y == -1.0 && body.linearVelocity.y == -1.0 && result.consumedSeconds == 42.0);
  KIMIA_REQUIRE(kimia::advanceMeshPlaneImpact(mesh, body, {}, 0.0, 0.1, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Invalid);
  KIMIA_REQUIRE(body.position.y == -1.0 && result.consumedSeconds == 42.0);
  kimia::MeshPlaneHit hit;
  KIMIA_REQUIRE(mesh.sweepPlaneRotatingChecked({}, {}, 0.0, {}, 0.0, {}, hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.sweepPlaneRotatingChecked({{0.0, 5.0, 0.0}, {}}, {}, 0.0, {0.0, 1.0, 0.0},
                                              0.0, {}, hit) == kimia::MeshSweepStatus::Miss);
}

KIMIA_TEST(physics_mesh_impact_step_rotating_mesh_pushes_stationary_ball) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.8, -0.1, 0.0}, {1.2, -0.1, 0.0}, {1.0, 0.2, 0.0}}}));
  kimia::RigidContactBody body, ball;
  body.inverseMass = 0.5;
  body.inverseInertia = {1.0, 1.0, 1.0};
  body.angularVelocity = {0.0, 0.0, kimia::kPi};
  ball.position = {0.0, 1.0, 0.0};
  ball.inverseMass = 1.0;
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.05, 1.0, 0.5, 0.0, result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(result.consumedSeconds > 0.35 && result.consumedSeconds < 0.5);
  KIMIA_REQUIRE(ball.linearVelocity.length() > 0.01);
  KIMIA_REQUIRE((body.linearVelocity * 2.0 + ball.linearVelocity).length() < 1e-9);
  KIMIA_REQUIRE(near(body.orientation.z, std::sin(kimia::kPi * result.consumedSeconds * 0.5), 1e-9));
}

KIMIA_TEST(physics_mesh_impact_step_ball_crosses_rotating_goal_opening) {
  const std::vector<kimia::CollisionTriangle> goal{
      {{-1.1, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {-1.0, 2.0, 0.0}},
      {{-1.1, 0.0, 0.0}, {-1.0, 2.0, 0.0}, {-1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 0.0, 0.0}, {1.1, 2.0, 0.0}},
      {{1.0, 0.0, 0.0}, {1.1, 2.0, 0.0}, {1.0, 2.0, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}},
      {{-1.1, 2.0, 0.0}, {1.1, 2.1, 0.0}, {-1.1, 2.1, 0.0}},
  };
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(goal));
  kimia::RigidContactBody body, ball;
  body.angularVelocity = {0.0, 0.3, 0.0};
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.position = {0.0, 1.0, 3.0};
  ball.linearVelocity = {0.0, 0.0, -6.0};
  ball.inverseMass = 1.0;
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, body, ball, 0.1, 1.0, 0.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Advanced);
  KIMIA_REQUIRE(near(result.consumedSeconds, 1.0, 1e-12));
  KIMIA_REQUIRE(near(ball.position.z, -3.0, 1e-12) && near(ball.linearVelocity.z, -6.0, 1e-12));
}

KIMIA_TEST(physics_mesh_impact_step_real_obj_goal_post_responds) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) {
    std::printf("SKIP: assets/street not next to the test runner\n");
    return;
  }
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(model->mesh.positions, model->mesh.indices));
  kimia::RigidContactBody goal, ball;
  goal.inverseMass = 0.2;
  goal.inverseInertia = {1.0, 1.0, 1.0};
  goal.angularVelocity = {0.0, 0.05, 0.0};
  ball.position = {0.8, 0.5, 2.0};
  ball.linearVelocity = {0.0, 0.0, -4.0};
  ball.inverseMass = 1.0;
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh, goal, ball, 0.08, 1.0, 0.4, 0.0, result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(result.consumedSeconds > 0.25 && result.consumedSeconds < 0.75);
  KIMIA_REQUIRE(goal.linearVelocity.length() > 0.01);
  KIMIA_REQUIRE((goal.linearVelocity * 5.0 + ball.linearVelocity - Vec3{0.0, 0.0, -4.0}).length() < 1e-9);
  KIMIA_REQUIRE((ball.position - result.point).length() <= 0.0800002);
}

KIMIA_TEST(physics_rigid_impact_anisotropic_random_conserves_momentum) {
  using kimia::RigidContactBody;
  using kimia::RigidImpactStatus;
  unsigned int randomState = 0xc7e312U;
  const auto random = [&randomState]() {
    randomState = randomState * 1664525U + 1013904223U;
    return static_cast<f64>(randomState >> 8U) / 16777216.0;
  };
  const auto momentumAngular = [](const RigidContactBody& b) {
    const kimia::Quat q = b.orientation.normalized();
    const Vec3 local = q.conjugated().rotate(b.angularVelocity);
    return q.rotate({local.x / b.inverseInertia.x, local.y / b.inverseInertia.y,
                     local.z / b.inverseInertia.z});
  };
  const auto totalAngular = [&momentumAngular](const RigidContactBody& a, const RigidContactBody& b) {
    return kimia::cross(a.position, a.linearVelocity / a.inverseMass) + momentumAngular(a) +
           kimia::cross(b.position, b.linearVelocity / b.inverseMass) + momentumAngular(b);
  };
  const auto energy = [&momentumAngular](const RigidContactBody& b) {
    return 0.5 * (b.linearVelocity.lengthSquared() / b.inverseMass +
                  kimia::dot(b.angularVelocity, momentumAngular(b)));
  };
  for (int i = 0; i < 200; ++i) {
    RigidContactBody a, b;
    a.position = {random() - 0.5, random() - 0.5, random() - 0.5};
    b.position = {random() - 0.5, random() - 0.5, random() - 0.5};
    a.orientation = kimia::quatFromEuler(random(), random(), random());
    b.orientation = kimia::quatFromEuler(random(), random(), random());
    a.inverseMass = 0.2 + random();
    b.inverseMass = 0.2 + random();
    a.inverseInertia = {0.3 + random(), 0.3 + random(), 0.3 + random()};
    b.inverseInertia = {0.3 + random(), 0.3 + random(), 0.3 + random()};
    a.linearVelocity = {random(), random(), random()};
    a.angularVelocity = {random(), random(), random()};
    b.angularVelocity = {random(), random(), random()};
    const Vec3 point{random(), random(), random()};
    const Vec3 n = Vec3{0.3 + random(), 0.3 + random(), 0.3 + random()}.normalized();
    // Set the velocity at the contact to approach at exactly 2 m/s.
    b.linearVelocity = a.linearVelocity + kimia::cross(a.angularVelocity, point - a.position) -
                       kimia::cross(b.angularVelocity, point - b.position) - n * 2.0;
    const Vec3 initialP = a.linearVelocity / a.inverseMass + b.linearVelocity / b.inverseMass;
    const Vec3 initialL = totalAngular(a, b);
    const f64 initialE = energy(a) + energy(b);
    KIMIA_REQUIRE(kimia::resolveRigidImpact(a, b, point, n, 1.0, 0.0) == RigidImpactStatus::Applied);
    KIMIA_REQUIRE((a.linearVelocity / a.inverseMass + b.linearVelocity / b.inverseMass - initialP).length() < 1e-9);
    KIMIA_REQUIRE((totalAngular(a, b) - initialL).length() < 1e-9);
    KIMIA_REQUIRE(near(energy(a) + energy(b), initialE, 1e-9));
  }
}

KIMIA_TEST(physics_triangle_mesh_plane_manifold_uses_actual_vertices_and_spreads_support) {
  kimia::TriangleCollisionMesh mesh;
  // A flat open frame footprint, deliberately triangulated with duplicate vertices.
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}},
                            {{-1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}, {-1.0, 0.0, 1.0}}}));
  std::vector<kimia::MeshPlaneContact> contacts;
  const kimia::TriangleMeshPose pose{{3.0, 0.0, -2.0}, kimia::Quat::fromAxisAngle({0.0, 1.0, 0.0}, 0.3)};
  KIMIA_REQUIRE(mesh.planeContactManifold(pose, {0.0, 2.0, 0.0}, 0.0, 1e-5, contacts) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(contacts.size() == 4U);
  for (const auto& c : contacts) KIMIA_REQUIRE(near(c.point.y, 0.0, 1e-10) && near(c.signedDistance, 0.0, 1e-10));
  const auto saved = contacts;
  kimia::TriangleMeshPose above = pose;
  above.position.y = 1.0;
  KIMIA_REQUIRE(mesh.planeContactManifold(above, {0.0, 1.0, 0.0}, 0.0, 1e-5, contacts) == kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(contacts.size() == saved.size() && contacts[0].point.x == saved[0].point.x);
  KIMIA_REQUIRE(mesh.planeContactManifold(pose, {}, 0.0, 1e-5, contacts) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(mesh.planeContactManifold(pose, {0.0, 1.0, 0.0}, 0.0, -1.0, contacts) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(contacts.size() == saved.size());
  kimia::TriangleMeshPose tilted = pose;
  tilted.position.y = 0.2;
  tilted.rotation = kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, 0.4);
  KIMIA_REQUIRE(mesh.planeContactManifold(tilted, {0.0, 1.0, 0.0}, 0.0, 0.0, contacts) == kimia::MeshSweepStatus::Hit);
  bool foundDeep = false;
  for (const auto& c : contacts) foundDeep |= c.signedDistance < -0.18;
  KIMIA_REQUIRE(foundDeep);
}

KIMIA_TEST(physics_mesh_ground_detects_new_arc_contact_while_initially_touching) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,0.0},{-2.0,0.0,-0.1},{-2.0,0.0,0.1}}}));
  kimia::RigidContactBody body;
  body.position.y = 1.0; body.angularVelocity.z = 375.0; body.inverseMass = 1.0;
  body.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshGroundSettings settings;
  settings.gravity = {}; settings.friction = 0.0; settings.substeps = 1U;
  kimia::MeshGroundStepReport report;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report) == kimia::MeshGroundStepStatus::Advanced);
  KIMIA_REQUIRE(report.impactCount > 0U);
  KIMIA_REQUIRE(body.angularVelocity.z < 300.0);
  std::vector<kimia::MeshPlaneContact> contacts;
  const auto ground = mesh.planeContactManifold({body.position,body.orientation},{0.0,1.0,0.0},0.0,0.0,contacts);
  KIMIA_REQUIRE(ground != kimia::MeshSweepStatus::Invalid);
  if (ground == kimia::MeshSweepStatus::Hit)
    for (const auto& contact : contacts) KIMIA_REQUIRE(contact.signedDistance >= -0.00011);
}

KIMIA_TEST(physics_mesh_ground_zero_correction_static_and_tangential_motion) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body; body.position.y = 2.0; body.inverseMass = 1.0;
  body.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshGroundSettings settings; settings.gravity = {}; settings.maxCorrection = 0.0;
  settings.substeps = 1U; settings.planeNormal = {0.0,3.0,0.0}; settings.planeOffset = 6.0;
  kimia::MeshGroundStepReport report;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report) == kimia::MeshGroundStepStatus::Advanced);
  KIMIA_REQUIRE(body.position.y == 2.0 && report.supportCount > 0U);
  body.linearVelocity.x = 2.0;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report) == kimia::MeshGroundStepStatus::Advanced);
  KIMIA_REQUIRE(near(body.position.x,2.0/120.0,1e-12) && body.position.y == 2.0);
}

KIMIA_TEST(physics_mesh_ground_uncertain_arc_preserves_body_and_report) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,0.0},{-2.0,0.0,-0.1},{-2.0,0.0,0.1}}}));
  kimia::RigidContactBody body; body.position.y = 1.0; body.angularVelocity.z = 1000.0;
  body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  const kimia::RigidContactBody prior = body;
  kimia::MeshGroundSettings settings; settings.gravity = {}; settings.friction = 0.0; settings.substeps = 1U;
  kimia::MeshGroundStepReport report; report.impactCount = 77U; report.supportCount = 33U; report.maxPenetration = 0.123;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report) == kimia::MeshGroundStepStatus::Unresolved);
  KIMIA_REQUIRE((body.position-prior.position).length() == 0.0 && (body.linearVelocity-prior.linearVelocity).length() == 0.0);
  KIMIA_REQUIRE((body.angularVelocity-prior.angularVelocity).length() == 0.0 && body.orientation.w == prior.orientation.w);
  KIMIA_REQUIRE(report.impactCount == 77U && report.supportCount == 33U && report.maxPenetration == 0.123);
  // A zero correction budget cannot distinguish an existing t=0 contact
  // from a new rotational contact. Return unresolved without mutation.
  body.angularVelocity.z = 20.0; settings.maxCorrection = 0.0;
  const kimia::RigidContactBody secondPrior = body;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report) == kimia::MeshGroundStepStatus::Unresolved);
  KIMIA_REQUIRE((body.position-secondPrior.position).length() == 0.0 &&
                (body.angularVelocity-secondPrior.angularVelocity).length() == 0.0);
  KIMIA_REQUIRE(report.impactCount == 77U && report.supportCount == 33U && report.maxPenetration == 0.123);
}

KIMIA_TEST(physics_mesh_ground_falls_and_settles_on_actual_four_corner_manifold) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -0.5}, {1.0, 0.0, -0.5}, {1.0, 0.0, 0.5}},
                            {{-1.0, 0.0, -0.5}, {1.0, 0.0, 0.5}, {-1.0, 0.0, 0.5}}}));
  kimia::RigidContactBody body;
  body.position.y = 2.0;
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshGroundSettings settings;
  kimia::MeshGroundStepReport report;
  bool sawImpact = false;
  for (int i = 0; i < 360; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                  kimia::MeshGroundStepStatus::Advanced);
    sawImpact |= report.impactCount > 0U;
    KIMIA_REQUIRE(body.position.y > -0.001);
  }
  KIMIA_REQUIRE(sawImpact && report.supportCount >= 3U);
  KIMIA_REQUIRE(std::abs(body.position.y) < 0.001);
  KIMIA_REQUIRE(body.linearVelocity.length() < 0.001);
  KIMIA_REQUIRE(body.angularVelocity.length() < 0.001);
}

KIMIA_TEST(physics_mesh_ground_friction_slows_a_resting_mesh) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}},
                            {{-1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}, {-1.0, 0.0, 1.0}}}));
  kimia::RigidContactBody body;
  body.linearVelocity.x = 2.0;
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshGroundSettings settings;
  settings.friction = 0.8;
  kimia::MeshGroundStepReport report;
  for (int i = 0; i < 240; ++i)
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                  kimia::MeshGroundStepStatus::Advanced);
  KIMIA_REQUIRE(std::abs(body.linearVelocity.x) < 0.01);
  KIMIA_REQUIRE(body.position.x > 0.05 && body.position.x < 2.0);
  KIMIA_REQUIRE(std::abs(body.position.y) < 0.001);
}

KIMIA_TEST(physics_mesh_ground_sweeps_fast_fall_and_rejects_deep_overlap) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}},
                            {{-1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}, {-1.0, 0.0, 1.0}}}));
  kimia::RigidContactBody body;
  body.position.y = 1.0;
  body.linearVelocity.y = -200.0;
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshGroundSettings settings;
  kimia::MeshGroundStepReport report;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                kimia::MeshGroundStepStatus::Advanced);
  KIMIA_REQUIRE(body.position.y > -0.0001 && body.linearVelocity.y > -0.01 && report.impactCount > 0U);
  body.position.y = -0.5;
  report.impactCount = 999U;
  const Vec3 priorVelocity = body.linearVelocity;
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                kimia::MeshGroundStepStatus::Unresolved);
  KIMIA_REQUIRE(body.position.y == -0.5 && (body.linearVelocity - priorVelocity).length() == 0.0 && report.impactCount == 999U);
  KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0, report) == kimia::MeshGroundStepStatus::Invalid);
  KIMIA_REQUIRE(body.position.y == -0.5 && report.impactCount == 999U);
}

KIMIA_TEST(physics_mesh_ground_freefall_is_deterministic_and_applies_gravity) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0}, {0.0, 0.0, 1.0}}}));
  kimia::RigidContactBody a;
  a.position.y = 20.0;
  a.inverseMass = 0.5;
  a.inverseInertia = {1.0, 1.0, 1.0};
  a.angularVelocity.y = 0.2;
  kimia::RigidContactBody b = a;
  kimia::MeshGroundSettings settings;
  kimia::MeshGroundStepReport ra, rb;
  for (int i = 0; i < 120; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, a, settings, 1.0 / 120.0, ra) == kimia::MeshGroundStepStatus::Advanced);
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, b, settings, 1.0 / 120.0, rb) == kimia::MeshGroundStepStatus::Advanced);
  }
  KIMIA_REQUIRE(near(a.linearVelocity.y, -9.81, 1e-10));
  KIMIA_REQUIRE(a.position.y > 15.0 && a.position.y < 15.2);
  KIMIA_REQUIRE((a.position - b.position).length() == 0.0 && (a.linearVelocity - b.linearVelocity).length() == 0.0);
  KIMIA_REQUIRE(a.orientation.y == b.orientation.y && ra.impactCount == rb.impactCount);
}

KIMIA_TEST(physics_mesh_ground_elastic_bounce_and_repeated_contacts) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}},
                            {{-1.0, 0.0, -1.0}, {1.0, 0.0, 1.0}, {-1.0, 0.0, 1.0}}}));
  kimia::RigidContactBody body;
  body.position.y = 1.0;
  body.linearVelocity.y = -5.0;
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshGroundSettings settings;
  settings.gravity = {};
  settings.restitution = 0.6;
  settings.friction = 0.0;
  kimia::MeshGroundStepReport report;
  bool hit = false;
  for (int i = 0; i < 60 && !hit; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                  kimia::MeshGroundStepStatus::Advanced);
    hit = report.impactCount > 0U;
  }
  KIMIA_REQUIRE(hit && near(body.linearVelocity.y, 3.0, 0.01));
  KIMIA_REQUIRE(body.angularVelocity.length() < 0.01);
  KIMIA_REQUIRE(body.position.y >= -1e-6);
}

KIMIA_TEST(physics_mesh_ground_real_obj_falls_and_turns_without_crossing_plane) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) {
    std::printf("SKIP: assets/street not next to the test runner\n");
    return;
  }
  std::vector<Vec3> centered = model->mesh.positions;
  for (Vec3& v : centered) v.y -= 0.5; // choose an explicit centre of mass for this experiment
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(centered, model->mesh.indices));
  kimia::RigidContactBody body;
  body.position = {0.0, 2.0, 0.0};
  body.orientation = kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, 0.35);
  body.inverseMass = 0.2;
  body.inverseInertia = {0.5, 0.5, 0.5};
  kimia::MeshGroundSettings settings;
  kimia::MeshGroundStepReport report;
  bool hit = false;
  for (int i = 0; i < 600; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                  kimia::MeshGroundStepStatus::Advanced);
    hit |= report.impactCount > 0U;
    std::vector<kimia::MeshPlaneContact> contacts;
    const auto state = mesh.planeContactManifold({body.position, body.orientation}, {0.0, 1.0, 0.0}, 0.0,
                                                 0.0, contacts);
    KIMIA_REQUIRE(state != kimia::MeshSweepStatus::Invalid);
    if (state == kimia::MeshSweepStatus::Hit)
      for (const auto& c : contacts) KIMIA_REQUIRE(c.signedDistance >= -1e-5);
  }
  KIMIA_REQUIRE(hit);
  KIMIA_REQUIRE(std::abs(body.position.y - 2.0) > 0.3);
  KIMIA_REQUIRE(body.position.y < 1.0 && isFinite(body.angularVelocity));
}

KIMIA_TEST(physics_mesh_ball_multiple_impacts_advance_the_full_step) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-2.0,-2.0}, {-1.0,2.0,-2.0}, {-1.0,2.0,2.0}},
                            {{-1.0,-2.0,-2.0}, {-1.0,2.0,2.0}, {-1.0,-2.0,2.0}},
                            {{1.0,-2.0,-2.0}, {1.0,2.0,2.0}, {1.0,2.0,-2.0}},
                            {{1.0,-2.0,-2.0}, {1.0,-2.0,2.0}, {1.0,2.0,2.0}}}));
  kimia::RigidContactBody body, ball;
  ball.inverseMass = 1.0;
  ball.inverseInertia = {1.0, 1.0, 1.0};
  ball.linearVelocity.x = 400.0;
  kimia::MeshBallSettings settings;
  settings.gravity = {};
  settings.restitution = 1.0;
  settings.friction = 0.0;
  kimia::MeshBallStepReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Advanced);
  KIMIA_REQUIRE(report.impacts == 2U);
  KIMIA_REQUIRE(near(ball.linearVelocity.x, 400.0, 1e-5));
  KIMIA_REQUIRE(near(ball.position.x, -0.2666666667, 1e-4));
  KIMIA_REQUIRE(body.position.length() == 0.0);
}

KIMIA_TEST(physics_mesh_ball_gravity_and_recoil_are_applied_to_both_bodies) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0}, {0.0,1.0,-1.0}, {0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.inverseMass = ball.inverseMass = 1.0;
  body.inverseInertia = ball.inverseInertia = {1.0, 1.0, 1.0};
  ball.position.x = 1.0;
  ball.linearVelocity.x = -200.0;
  kimia::MeshBallSettings settings;
  settings.restitution = 1.0;
  settings.friction = 0.0;
  kimia::MeshBallStepReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Advanced);
  KIMIA_REQUIRE(report.impacts == 1U);
  KIMIA_REQUIRE(near(body.linearVelocity.x, -200.0, 1e-5));
  KIMIA_REQUIRE(near(ball.linearVelocity.x, 0.0, 1e-5));
  KIMIA_REQUIRE(near(body.linearVelocity.y, -9.81 / 120.0, 1e-10));
  KIMIA_REQUIRE(near(ball.linearVelocity.y, body.linearVelocity.y, 1e-10));
  KIMIA_REQUIRE(body.position.x < -0.5 && near(ball.position.x, 0.1, 1e-5));
}

KIMIA_TEST(physics_mesh_ball_unresolved_or_invalid_does_not_mutate_state) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0}, {0.0,1.0,-1.0}, {0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  ball.position.x = 0.05;
  ball.inverseMass = 1.0;
  ball.linearVelocity.x = -1.0;
  kimia::MeshBallSettings settings;
  kimia::MeshBallStepReport report;
  report.impacts = 99U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Unresolved);
  KIMIA_REQUIRE(ball.position.x == 0.05 && ball.linearVelocity.y == 0.0 && report.impacts == 99U);
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, -1.0, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Invalid);
  KIMIA_REQUIRE(ball.position.x == 0.05 && report.impacts == 99U);
}

KIMIA_TEST(physics_mesh_ball_real_goal_opening_and_post_over_many_full_steps) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) {
    std::printf("SKIP: assets/street not next to the test runner\n");
    return;
  }
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(model->mesh.positions, model->mesh.indices));
  kimia::MeshBallSettings settings;
  settings.gravity = {};
  settings.friction = 0.0;
  kimia::RigidContactBody goal, ball;
  goal.inverseMass = 0.2;
  goal.inverseInertia = {1.0, 1.0, 1.0};
  goal.angularVelocity.y = 0.05;
  ball.position = {0.0, 0.5, 2.0};
  ball.linearVelocity.z = -4.0;
  ball.inverseMass = 1.0;
  kimia::MeshBallStepReport report;
  u32 impacts = 0U;
  for (int i = 0; i < 120; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, goal, ball, 0.08, 1.0 / 120.0, settings, report) ==
                  kimia::MeshBallStepStatus::Advanced);
    impacts += report.impacts;
  }
  KIMIA_REQUIRE(impacts == 0U && ball.position.z < -1.9);
  goal = {};
  goal.inverseMass = 0.2;
  goal.inverseInertia = {1.0, 1.0, 1.0};
  goal.angularVelocity.y = 0.05;
  ball = {};
  ball.position = {0.8, 0.5, 2.0};
  ball.linearVelocity.z = -4.0;
  ball.inverseMass = 1.0;
  impacts = 0U;
  for (int i = 0; i < 120; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, goal, ball, 0.08, 1.0 / 120.0, settings, report) ==
                  kimia::MeshBallStepStatus::Advanced);
    impacts += report.impacts;
  }
  KIMIA_REQUIRE(impacts >= 1U && goal.linearVelocity.length() > 0.01);
  KIMIA_REQUIRE((goal.linearVelocity * 5.0 + ball.linearVelocity - Vec3{0.0, 0.0, -4.0}).length() < 1e-7);
}

KIMIA_TEST(physics_mesh_ball_budget_exhaustion_is_atomic_after_first_impact) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-2.0,-2.0}, {-1.0,2.0,-2.0}, {-1.0,2.0,2.0}},
                            {{-1.0,-2.0,-2.0}, {-1.0,2.0,2.0}, {-1.0,-2.0,2.0}},
                            {{1.0,-2.0,-2.0}, {1.0,2.0,2.0}, {1.0,2.0,-2.0}},
                            {{1.0,-2.0,-2.0}, {1.0,-2.0,2.0}, {1.0,2.0,2.0}}}));
  kimia::RigidContactBody body, ball;
  ball.inverseMass = 1.0;
  ball.linearVelocity.x = 400.0;
  kimia::MeshBallSettings settings;
  settings.gravity = {};
  settings.restitution = 1.0;
  settings.friction = 0.0;
  settings.maxImpacts = 1U;
  kimia::MeshBallStepReport report;
  report.impacts = 99U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Unresolved);
  KIMIA_REQUIRE(ball.position.length() == 0.0 && ball.linearVelocity.x == 400.0 && report.impacts == 99U);
}

KIMIA_TEST(physics_mesh_ground_tilted_falls_find_support_over_time) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0, 0.0, -0.5}, {1.0, 0.0, -0.5}, {1.0, 0.0, 0.5}},
                            {{-1.0, 0.0, -0.5}, {1.0, 0.0, 0.5}, {-1.0, 0.0, 0.5}}}));
  for (int i = 0; i < 9; ++i) {
    kimia::RigidContactBody body;
    body.position.y = 2.0;
    body.orientation = kimia::Quat::fromAxisAngle({0.0, 0.0, 1.0}, (static_cast<f64>(i) - 4.0) * 0.1);
    body.inverseMass = 1.0;
    body.inverseInertia = {1.0, 1.0, 1.0};
    kimia::MeshGroundSettings settings;
    kimia::MeshGroundStepReport report;
    bool hit = false;
    for (int step = 0; step < 600; ++step) {
      KIMIA_REQUIRE(kimia::advanceMeshGround(mesh, body, settings, 1.0 / 120.0, report) ==
                    kimia::MeshGroundStepStatus::Advanced);
      hit |= report.impactCount > 0U;
    }
    KIMIA_REQUIRE(hit);
    KIMIA_REQUIRE(std::abs(body.position.y) < 0.001 && body.linearVelocity.length() < 0.01);
    KIMIA_REQUIRE(body.angularVelocity.length() < 0.01 && report.supportCount >= 3U);
  }
}

KIMIA_TEST(physics_mesh_ball_subdivides_large_rotation_or_fails_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0}, {0.0,1.0,-1.0}, {0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.angularVelocity = {0.0, 0.0, 500.0};
  ball.position.x = 10.0;
  ball.inverseMass = 1.0;
  kimia::MeshBallSettings settings;
  settings.gravity = {};
  kimia::MeshBallStepReport report;
  settings.maxSubdivisions = 0U;
  report.subdivisions = 77U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Unresolved);
  KIMIA_REQUIRE(body.orientation.w == 1.0 && ball.position.x == 10.0 && report.subdivisions == 77U);
  settings.maxSubdivisions = 8U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh, body, ball, 0.1, 1.0 / 120.0, settings, report) ==
                kimia::MeshBallStepStatus::Advanced);
  KIMIA_REQUIRE(report.subdivisions >= 1U && report.impacts == 0U);
  KIMIA_REQUIRE(near(body.orientation.z, std::sin((500.0 / 120.0) * 0.5), 1e-9));
}

KIMIA_TEST(physics_triangle_mesh_plane_manifold_square_diagonal_rotation_has_four_supports) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0}, {1.0,0.0,-1.0}, {1.0,0.0,1.0}},
                            {{-1.0,0.0,-1.0}, {1.0,0.0,1.0}, {-1.0,0.0,1.0}}}));
  for (int i = 0; i < 16; ++i) {
    std::vector<kimia::MeshPlaneContact> contacts;
    const kimia::TriangleMeshPose pose{{0.0,0.0,0.0}, kimia::Quat::fromAxisAngle({0.0,1.0,0.0},
                                                        static_cast<f64>(i) * kimia::kPi / 8.0)};
    KIMIA_REQUIRE(mesh.planeContactManifold(pose, {0.0,1.0,0.0}, 0.0, 1e-5, contacts) ==
                  kimia::MeshSweepStatus::Hit);
    KIMIA_REQUIRE(contacts.size() == 4U);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_freefall_then_resting_support) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0}},
                            {{-1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 2.0;
  body.inverseMass = 1.0;
  body.inverseInertia = {1.0, 1.0, 1.0};
  ball.position = {5.0, 3.0, 0.0};
  ball.inverseMass = 1.0;
  ball.inverseInertia = {1.0, 1.0, 1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ballRestitution = 0.0;
  kimia::MeshBallGroundReport report;
  bool meshHit = false, ballHit = false;
  for (int i = 0; i < 480; ++i) {
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                  kimia::MeshBallGroundStatus::Advanced);
    meshHit |= report.meshGroundImpacts > 0U;
    ballHit |= report.ballGroundImpacts > 0U;
    KIMIA_REQUIRE(body.position.y > -0.001 && ball.position.y > 0.099);
  }
  KIMIA_REQUIRE(meshHit && ballHit && report.meshSupports >= 3U);
  KIMIA_REQUIRE(std::abs(body.position.y) < 0.001 && std::abs(ball.position.y - 0.1) < 0.001);
  KIMIA_REQUIRE(body.linearVelocity.length() < 0.001 && ball.linearVelocity.length() < 0.001);
}

KIMIA_TEST(physics_mesh_ball_ground_orders_ball_impact_before_ground) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 3.0; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {1.0,3.0,0.0}; ball.linearVelocity.x = -200.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.meshBallRestitution = 1.0; settings.meshBallFriction = 0.0;
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.meshBallImpacts == 1U && report.meshGroundImpacts == 0U && report.ballGroundImpacts == 0U);
  KIMIA_REQUIRE(near(body.linearVelocity.x, -200.0, 1e-5) && near(ball.linearVelocity.x, 0.0, 1e-5));
  KIMIA_REQUIRE(body.position.x < -0.5 && near(ball.position.x, 0.1, 1e-5));
}

KIMIA_TEST(physics_mesh_ball_ground_rejects_initial_overlap_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 3.0; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.05,3.0,0.0}; ball.linearVelocity.x = -1.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  kimia::MeshBallGroundReport report; report.meshBallImpacts = 99U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE(body.position.y == 3.0 && body.linearVelocity.y == 0.0 && ball.position.x == 0.05 &&
                ball.linearVelocity.x == -1.0 && report.meshBallImpacts == 99U);
}

KIMIA_TEST(physics_mesh_ball_ground_real_goal_opening_and_post_with_gravity) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  std::vector<Vec3> centered = model->mesh.positions;
  for (Vec3& v : centered) v.y -= 0.5;
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(centered, model->mesh.indices));
  for (int scenario = 0; scenario < 2; ++scenario) {
    kimia::RigidContactBody goal, ball;
    goal.position.y = 0.5; goal.inverseMass = 0.2; goal.inverseInertia = {0.5,0.5,0.5};
    ball.position = {scenario == 0 ? 0.0 : 0.8, 0.5, 2.0};
    ball.linearVelocity.z = -4.0; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshBallGroundSettings settings;
    kimia::MeshBallGroundReport report;
    u32 meshBallHits = 0U, groundHits = 0U;
    for (int step = 0; step < 150; ++step) {
      const auto state = kimia::advanceMeshBallGround(mesh, goal, ball, 0.08, 1.0/120.0, settings, report);
      if (state != kimia::MeshBallGroundStatus::Advanced)
        std::printf("goal joint diagnostic scenario=%d step=%d status=%d goal_y=%.7f ball=(%.7f %.7f %.7f)\n",
                    scenario, step, static_cast<int>(state), goal.position.y, ball.position.x, ball.position.y, ball.position.z);
      KIMIA_REQUIRE(state == kimia::MeshBallGroundStatus::Advanced);
      meshBallHits += report.meshBallImpacts;
      groundHits += report.ballGroundImpacts;
      KIMIA_REQUIRE(ball.position.y >= 0.0799);
    }
    if (scenario == 0) KIMIA_REQUIRE(meshBallHits == 0U && ball.position.z < -0.2);
    else KIMIA_REQUIRE(meshBallHits > 0U && goal.linearVelocity.length() > 0.001);
    KIMIA_REQUIRE(groundHits > 0U);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_grounded_ball_strikes_a_grounded_frame) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  std::vector<Vec3> centered = model->mesh.positions;
  for (Vec3& v : centered) v.y -= 0.5;
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(centered, model->mesh.indices));
  kimia::RigidContactBody goal, ball;
  goal.position.y = 0.5; goal.inverseMass = 0.2; goal.inverseInertia = {0.5,0.5,0.5};
  ball.position = {0.8, 0.08, 1.0}; ball.linearVelocity.z = -8.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  kimia::MeshBallGroundReport report;
  u32 hits = 0U;
  for (int step = 0; step < 120; ++step) {
    const auto state = kimia::advanceMeshBallGround(mesh, goal, ball, 0.08, 1.0/120.0, settings, report);
    if (state != kimia::MeshBallGroundStatus::Advanced)
      std::printf("ground goal diagnostic step=%d status=%d ball=(%.7f %.7f %.7f)\n", step, static_cast<int>(state),
                  ball.position.x, ball.position.y, ball.position.z);
    KIMIA_REQUIRE(state == kimia::MeshBallGroundStatus::Advanced);
    hits += report.meshBallImpacts;
    KIMIA_REQUIRE(ball.position.y >= 0.0799);
  }
  KIMIA_REQUIRE(hits > 0U && goal.linearVelocity.length() > 0.001);
}

KIMIA_TEST(physics_mesh_ball_ground_earliest_ground_hit_precedes_later_ball_hit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,-1.0,1.0},{0.0,1.0,0.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 1.1; body.linearVelocity.y = -40.0;
  body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.7,1.0,0.0}; ball.linearVelocity.x = -100.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.friction = 0.0; settings.ground.restitution = 0.0;
  settings.ground.substeps = 1U; settings.meshBallRestitution = 0.5; settings.meshBallFriction = 0.0;
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.meshGroundImpacts >= 1U && report.meshBallImpacts >= 1U);
  KIMIA_REQUIRE(body.position.y >= 0.999 && body.position.y < 1.01);
  KIMIA_REQUIRE(body.linearVelocity.y > -0.01 && body.linearVelocity.x < -1.0);
}

KIMIA_TEST(physics_mesh_ball_ground_failure_after_one_event_is_atomic) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-2.0,-2.0},{-1.0,2.0,-2.0},{-1.0,2.0,2.0}},
                            {{-1.0,-2.0,-2.0},{-1.0,2.0,2.0},{-1.0,-2.0,2.0}},
                            {{1.0,-2.0,-2.0},{1.0,2.0,2.0},{1.0,2.0,-2.0}},
                            {{1.0,-2.0,-2.0},{1.0,-2.0,2.0},{1.0,2.0,2.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 5.0; body.inverseMass = 0.01; body.inverseInertia = {};
  ball.position.y = 5.0; ball.inverseMass = 1.0; ball.inverseInertia = {};
  ball.linearVelocity.x = 400.0;
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.substeps = 1U;
  settings.meshBallRestitution = 1.0; settings.meshBallFriction = 0.0; settings.maxEvents = 1U;
  kimia::MeshBallGroundReport report; report.meshBallImpacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE(body.position.y == 5.0 && body.linearVelocity.length() == 0.0 &&
                ball.position.x == 0.0 && ball.linearVelocity.x == 400.0 && report.meshBallImpacts == 42U);
}

KIMIA_TEST(physics_mesh_ball_ground_earliest_ball_ground_hit_precedes_mesh_hit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,1.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,1.0},{0.0,-1.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 1.0; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {1.0,0.2,0.0}; ball.linearVelocity = {-200.0,-40.0,0.0};
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.friction = 0.0; settings.ground.substeps = 1U;
  settings.ballRestitution = 1.0; settings.ballFriction = 0.0;
  settings.meshBallRestitution = 1.0; settings.meshBallFriction = 0.0;
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.ballGroundImpacts == 1U && report.meshBallImpacts == 1U);
  KIMIA_REQUIRE(near(ball.linearVelocity.y, 40.0, 1e-5));
  KIMIA_REQUIRE(ball.position.y > 0.25 && body.linearVelocity.x < -1.0);
}

KIMIA_TEST(physics_triangle_mesh_sphere_contact_finds_closest_triangle_and_preserves_output) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-2.0,-2.0},{0.0,2.0,-2.0},{0.0,0.0,2.0}},
                            {{0.2,-2.0,-2.0},{0.2,2.0,-2.0},{0.2,0.0,2.0}}}));
  const kimia::TriangleMeshPose pose{{2.0,0.0,0.0}, kimia::Quat::fromAxisAngle({0.0,1.0,0.0}, kimia::kPi / 2.0)};
  kimia::MeshSphereContact contact;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose(pose, {2.0,0.0,-0.25}, 0.1, 0.01, contact) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(contact.point.z, -0.2, 1e-9) && near(contact.signedGap, -0.05, 1e-9));
  KIMIA_REQUIRE(near(contact.normal.z, -1.0, 1e-9));
  const auto saved = contact;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose(pose, {2.0,0.0,-2.0}, 0.1, 0.01, contact) ==
                kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose(pose, {}, 0.0, 0.01, contact) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(contact.point.z == saved.point.z && contact.signedGap == saved.signedGap);
}

KIMIA_TEST(physics_mesh_ball_ground_ball_remains_on_falling_and_resting_surface) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0}},
                            {{-1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 1.0; body.inverseMass = 0.2; body.inverseInertia = {1.0,1.0,1.0};
  ball.position.y = 1.1; ball.inverseMass = 1.0; ball.inverseInertia = {10.0,10.0,10.0};
  kimia::MeshBallGroundSettings settings;
  settings.meshBallRestitution = settings.ballRestitution = 0.0;
  kimia::MeshBallGroundReport report;
  for (int i = 0; i < 480; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report);
    if (status != kimia::MeshBallGroundStatus::Advanced)
      std::printf("persistent diagnostic step=%d status=%d body_y=%.9f ball_y=%.9f\n", i,
                  static_cast<int>(status), body.position.y, ball.position.y);
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(ball.position.y >= 0.0999 && body.position.y >= -0.0001);
  }
  KIMIA_REQUIRE(std::abs(body.position.y) < 0.001 && std::abs(ball.position.y - 0.1) < 0.001);
  KIMIA_REQUIRE(body.linearVelocity.length() < 0.01 && ball.linearVelocity.length() < 0.01);
}

KIMIA_TEST(physics_mesh_ball_ground_rejects_ball_pinned_through_ground_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{0.0,0.0,1.0}}}));
  for (const u32 passes : {1U, 4U}) {
    kimia::RigidContactBody body, ball;
    body.position = {10.0,10.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
    ball.position = {0.0,1.1,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    const kimia::RigidContactBody initialBody = body, initialBall = ball;
    kimia::MeshBallGroundSettings settings;
    settings.ground.gravity = {}; settings.ground.substeps = 1U;
    settings.ground.planeNormal = {0.0,2.0,0.0}; settings.ground.planeOffset = 2.0;
    settings.supportPasses = passes;
    kimia::MeshKinematicObstacle upper;
    upper.center = {0.0,1.699,0.0}; upper.halfExtents = {0.5,0.5,0.5};
    settings.obstacles.push_back(upper);
    kimia::MeshBallGroundReport report; report.meshSupports = 919U; report.maxPenetration = 42.0;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) ==
                  kimia::MeshBallGroundStatus::Unresolved);
    KIMIA_REQUIRE((body.position-initialBody.position).length() == 0.0 &&
                  (body.linearVelocity-initialBody.linearVelocity).length() == 0.0 &&
                  (body.angularVelocity-initialBody.angularVelocity).length() == 0.0 && body.orientation.w == initialBody.orientation.w);
    KIMIA_REQUIRE((ball.position-initialBall.position).length() == 0.0 &&
                  (ball.linearVelocity-initialBall.linearVelocity).length() == 0.0 &&
                  (ball.angularVelocity-initialBall.angularVelocity).length() == 0.0 && ball.orientation.w == initialBall.orientation.w);
    KIMIA_REQUIRE(report.meshSupports == 919U && report.maxPenetration == 42.0);
    // A shallow conflict within the documented 0.1 mm skin remains allowed.
    settings.obstacles[0].center.y = 1.69995;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) ==
                  kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(ball.position.y >= 1.1 - 0.000101);
    // With a zero correction budget even the one-micron separation between
    // sphere and obstacle cannot push the ball through the plane.
    body = initialBody; ball = initialBall; settings.ground.maxCorrection = 0.0;
    settings.obstacles[0].center.y = 1.7; report.meshSupports = 919U;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) ==
                  kimia::MeshBallGroundStatus::Unresolved);
    KIMIA_REQUIRE((ball.position-initialBall.position).length() == 0.0 && report.meshSupports == 919U);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_rejects_dynamic_box_pinned_through_ground_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{0.0,0.0,1.0}}}));
  for (const u32 passes : {1U, 4U}) {
    kimia::RigidContactBody body, ball;
    body.position = {10.0,10.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
    ball.position = {10.0,5.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshDynamicBox box;
    box.body.position = {0.0,1.5,0.0}; box.body.inverseMass = 1.0;
    box.halfExtents = {0.5,0.5,0.5};
    const kimia::RigidContactBody initialBody = body, initialBall = ball, initialBox = box.body;
    kimia::MeshBallGroundSettings settings;
    settings.ground.gravity = {}; settings.ground.substeps = 1U;
    settings.ground.planeNormal = {0.0,2.0,0.0}; settings.ground.planeOffset = 2.0;
    settings.supportPasses = passes;
    kimia::MeshKinematicObstacle upper;
    upper.center = {0.0,2.499,0.0}; upper.halfExtents = {0.5,0.5,0.5};
    settings.obstacles.push_back(upper);
    kimia::MeshBallGroundReport report; report.meshSupports = 919U; report.maxPenetration = 42.0;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box) ==
                  kimia::MeshBallGroundStatus::Unresolved);
    KIMIA_REQUIRE((body.position-initialBody.position).length() == 0.0 && (body.linearVelocity-initialBody.linearVelocity).length() == 0.0);
    KIMIA_REQUIRE((ball.position-initialBall.position).length() == 0.0 && (ball.linearVelocity-initialBall.linearVelocity).length() == 0.0);
    KIMIA_REQUIRE((box.body.position-initialBox.position).length() == 0.0 && (box.body.linearVelocity-initialBox.linearVelocity).length() == 0.0);
    KIMIA_REQUIRE(report.meshSupports == 919U && report.maxPenetration == 42.0);
    settings.obstacles[0].center.y = 2.49995;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box) ==
                  kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(box.body.position.y >= 1.5 - 0.000101);
    body = initialBody; ball = initialBall; box.body = initialBox; settings.ground.maxCorrection = 0.0;
    settings.obstacles[0].center.y = 2.5; report.meshSupports = 919U;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box) ==
                  kimia::MeshBallGroundStatus::Unresolved);
    KIMIA_REQUIRE((box.body.position-initialBox.position).length() == 0.0 && report.meshSupports == 919U);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_persistent_ball_on_raised_mesh) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,0.5,-1.0},{1.0,0.5,-1.0},{1.0,0.5,1.0}},
                            {{-1.0,0.5,-1.0},{1.0,0.5,1.0},{-1.0,0.5,1.0}},
                            {{-1.0,-0.5,-1.0},{1.0,-0.5,-1.0},{1.0,-0.5,1.0}},
                            {{-1.0,-0.5,-1.0},{1.0,-0.5,1.0},{-1.0,-0.5,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 0.5; body.inverseMass = 0.2; body.inverseInertia = {1.0,1.0,1.0};
  ball.position.y = 1.1; ball.inverseMass = 1.0; ball.inverseInertia = {10.0,10.0,10.0};
  kimia::MeshBallGroundSettings settings;
  settings.meshBallRestitution = 0.0;
  kimia::MeshBallGroundReport report;
  for (int i = 0; i < 360; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report);
    if (status != kimia::MeshBallGroundStatus::Advanced)
      std::printf("raised persistent diagnostic step=%d status=%d body_y=%.9f ball_y=%.9f\n", i,
                  static_cast<int>(status), body.position.y, ball.position.y);
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(ball.position.y >= 1.099 && body.position.y >= 0.499);
  }
  KIMIA_REQUIRE(std::abs(body.position.y - 0.5) < 0.001 && std::abs(ball.position.y - 1.1) < 0.001);
  KIMIA_REQUIRE(body.linearVelocity.length() < 0.01 && ball.linearVelocity.length() < 0.01);
}

KIMIA_TEST(physics_triangle_mesh_sphere_contact_bvh_matches_per_triangle_queries) {
  unsigned int state = 912031U;
  const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
  std::vector<kimia::CollisionTriangle> triangles;
  for (int i = 0; i < 60; ++i) {
    const Vec3 p{random() * 6.0 - 3.0, random() * 6.0 - 3.0, random() * 6.0 - 3.0};
    triangles.push_back({p, p + Vec3{0.2 + random(), 0.0, 0.0}, p + Vec3{0.0, 0.2 + random(), 0.1}});
  }
  kimia::TriangleCollisionMesh combined;
  KIMIA_REQUIRE(combined.build(triangles));
  for (int trial = 0; trial < 80; ++trial) {
    const kimia::TriangleMeshPose pose{{random()-0.5,random()-0.5,random()-0.5},
      kimia::Quat::fromAxisAngle({0.0,1.0,0.0},random() * kimia::kPi)};
    const Vec3 center{random()*8.0-4.0,random()*8.0-4.0,random()*8.0-4.0};
    kimia::MeshSphereContact result;
    const auto status = combined.closestSphereContactAtPose(pose, center, 0.1, 0.8, result);
    f64 best = 1e30;
    for (const auto& triangle : triangles) {
      kimia::TriangleCollisionMesh single;
      KIMIA_REQUIRE(single.build({triangle}));
      kimia::MeshSphereContact candidate;
      const auto candidateStatus = single.closestSphereContactAtPose(pose, center, 0.1, 0.8, candidate);
      KIMIA_REQUIRE(candidateStatus != kimia::MeshSweepStatus::Invalid);
      if (candidateStatus == kimia::MeshSweepStatus::Hit) best = std::min(best, candidate.signedGap);
    }
    KIMIA_REQUIRE(status == (best < 1e20 ? kimia::MeshSweepStatus::Hit : kimia::MeshSweepStatus::Miss));
    if (status == kimia::MeshSweepStatus::Hit) KIMIA_REQUIRE(near(result.signedGap, best, 1e-10));
  }
}

KIMIA_TEST(physics_mesh_ball_ground_subdivides_fast_rotation_or_fails_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 5.0; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  body.angularVelocity.z = 500.0;
  ball.position = {10.0,5.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.substeps = 1U; settings.maxSubdivisions = 0U;
  kimia::MeshBallGroundReport report; report.subdivisions = 88U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE(body.orientation.w == 1.0 && ball.position.x == 10.0 && report.subdivisions == 88U);
  settings.maxSubdivisions = 8U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.subdivisions >= 1U && report.meshBallImpacts == 0U);
  KIMIA_REQUIRE(near(body.orientation.z, std::sin((500.0 / 120.0) * 0.5), 1e-9));
}

KIMIA_TEST(physics_mesh_shell_mass_rectangular_plate_exact_and_translated) {
  const std::vector<Vec3> vertices{{-2.0,0.0,-1.0},{2.0,0.0,-1.0},{2.0,0.0,1.0},{-2.0,0.0,1.0}};
  const std::vector<u32> indices{0,1,2,0,2,3};
  kimia::MeshShellMassProperties props;
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(vertices, indices, {1.0,1.0,1.0}, 12.0, props));
  KIMIA_REQUIRE(near(props.surfaceArea, 8.0, 1e-10) && props.center.length() < 1e-10);
  const auto inertiaAlong = [&props](const Vec3& axis) {
    const Vec3 local = props.principalToModel.conjugated().rotate(axis);
    return local.x * local.x * props.principalInertia.x + local.y * local.y * props.principalInertia.y +
           local.z * local.z * props.principalInertia.z;
  };
  KIMIA_REQUIRE(near(inertiaAlong({1.0,0.0,0.0}), 4.0, 1e-9));
  KIMIA_REQUIRE(near(inertiaAlong({0.0,1.0,0.0}), 20.0, 1e-9));
  KIMIA_REQUIRE(near(inertiaAlong({0.0,0.0,1.0}), 16.0, 1e-9));
  std::vector<Vec3> translated = vertices;
  for (Vec3& v : translated) v += Vec3{10000.0,-20000.0,30000.0};
  kimia::MeshShellMassProperties other;
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(translated, indices, {1.0,1.0,1.0}, 12.0, other));
  KIMIA_REQUIRE((other.center - Vec3{10000.0,-20000.0,30000.0}).length() < 1e-8);
  KIMIA_REQUIRE((other.principalInertia - props.principalInertia).length() < 1e-8);
}

KIMIA_TEST(physics_mesh_shell_mass_rotated_scaled_plate_has_rotated_principal_inertia) {
  const kimia::Quat rotation = kimia::Quat::fromAxisAngle({0.0,1.0,0.0}, 0.37);
  const std::vector<Vec3> base{{-2.0,0.0,-1.0},{2.0,0.0,-1.0},{2.0,0.0,1.0},{-2.0,0.0,1.0}};
  std::vector<Vec3> vertices;
  for (const Vec3& v : base) vertices.push_back(rotation.rotate(v) + Vec3{3.0,2.0,-1.0});
  kimia::MeshShellMassProperties props;
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 12.0, props));
  KIMIA_REQUIRE((props.center - Vec3{3.0,2.0,-1.0}).length() < 1e-10);
  const auto inertiaAlong = [&props](const Vec3& axis) {
    const Vec3 local = props.principalToModel.conjugated().rotate(axis);
    return local.x * local.x * props.principalInertia.x + local.y * local.y * props.principalInertia.y +
           local.z * local.z * props.principalInertia.z;
  };
  KIMIA_REQUIRE(near(inertiaAlong(rotation.rotate({1.0,0.0,0.0})), 4.0, 1e-8));
  KIMIA_REQUIRE(near(inertiaAlong(rotation.rotate({0.0,0.0,1.0})), 16.0, 1e-8));
  kimia::MeshShellMassProperties mirrored;
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(base, {0,1,2,0,2,3}, {-2.0,1.0,0.5}, 12.0, mirrored));
  KIMIA_REQUIRE(near(mirrored.surfaceArea, 8.0, 1e-9));
  KIMIA_REQUIRE(near(mirrored.principalInertia.x, 1.0, 1e-9));
  KIMIA_REQUIRE(near(mirrored.principalInertia.y, 65.0, 1e-9));
  KIMIA_REQUIRE(near(mirrored.principalInertia.z, 64.0, 1e-9));
}

KIMIA_TEST(physics_mesh_shell_mass_invalid_data_is_atomic) {
  kimia::MeshShellMassProperties props;
  props.surfaceArea = 99.0; props.center = {1.0,2.0,3.0};
  const std::vector<Vec3> vertices{{0.0,0.0,0.0},{1.0,0.0,0.0},{0.0,1.0,0.0}};
  KIMIA_REQUIRE(!kimia::calculateMeshShellMass(vertices, {0,1,4}, {1.0,1.0,1.0}, 1.0, props));
  KIMIA_REQUIRE(!kimia::calculateMeshShellMass(vertices, {0,1,2}, {1.0,0.0,1.0}, 1.0, props));
  KIMIA_REQUIRE(!kimia::calculateMeshShellMass(vertices, {0,1,2}, {1.0,1.0,1.0}, 0.0, props));
  KIMIA_REQUIRE(!kimia::calculateMeshShellMass(vertices, {0,0,0}, {1.0,1.0,1.0}, 1.0, props));
  KIMIA_REQUIRE(props.surfaceArea == 99.0 && props.center.x == 1.0);
}

KIMIA_TEST(physics_mesh_shell_mass_three_axis_rotation_and_obj_body_reconstruction) {
  const std::vector<Vec3> base{{-2.0,0.0,-1.0},{2.0,0.0,-1.0},{2.0,0.0,1.0},{-2.0,0.0,1.0}};
  const kimia::Quat rotation = kimia::quatFromEuler(0.43, -0.71, 0.29);
  std::vector<Vec3> rotated;
  for (const Vec3& v : base) rotated.push_back(rotation.rotate(v) + Vec3{10.0,20.0,30.0});
  kimia::MeshShellMassProperties props;
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(rotated, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 12.0, props));
  const auto applyInertia = [&props](const Vec3& axis) {
    const Vec3 local = props.principalToModel.conjugated().rotate(axis);
    return props.principalToModel.rotate({local.x*props.principalInertia.x, local.y*props.principalInertia.y,
                                          local.z*props.principalInertia.z});
  };
  const Vec3 x = rotation.rotate({1.0,0.0,0.0}), y = rotation.rotate({0.0,1.0,0.0}), z = rotation.rotate({0.0,0.0,1.0});
  KIMIA_REQUIRE((applyInertia(x) - x*4.0).length() < 1e-8);
  KIMIA_REQUIRE((applyInertia(y) - y*20.0).length() < 1e-8);
  KIMIA_REQUIRE((applyInertia(z) - z*16.0).length() < 1e-8);
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  KIMIA_REQUIRE(kimia::calculateMeshShellMass(model->mesh.positions, model->mesh.indices, {1.0,1.0,1.0}, 10.0, props));
  KIMIA_REQUIRE(props.center.y > 0.0 && props.principalInertia.x > 0.0 && props.principalInertia.y > 0.0 &&
                props.principalInertia.z > 0.0);
  const Vec3 position{1.0,2.0,3.0};
  const kimia::Quat bodyOrientation = rotation * props.principalToModel;
  const Vec3 bodyPosition = position + rotation.rotate(props.center);
  for (const Vec3& modelVertex : model->mesh.positions) {
    const Vec3 principalVertex = props.principalToModel.conjugated().rotate(modelVertex - props.center);
    KIMIA_REQUIRE((bodyPosition + bodyOrientation.rotate(principalVertex) -
                   (position + rotation.rotate(modelVertex))).length() < 1e-8);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_obj_uses_calculated_shell_inertia_and_center) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions, model->mesh.indices, {1.0,1.0,1.0}, 10.0, shell));
  for (int scenario = 0; scenario < 2; ++scenario) {
    kimia::RigidContactBody goal, ball;
    KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell, {}, goal));
    ball.position = {scenario == 0 ? 0.0 : 0.8, 0.5, 2.0};
    ball.linearVelocity.z = -4.0; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshBallGroundSettings settings;
    kimia::MeshBallGroundReport report;
    u32 hits = 0U;
    f64 maxGoalSpeed = 0.0;
    for (int i = 0; i < 150; ++i) {
      const auto status = kimia::advanceMeshBallGround(shell.collider, goal, ball, 0.08, 1.0/120.0, settings, report);
      if (status != kimia::MeshBallGroundStatus::Advanced)
        std::printf("shell goal diagnostic scenario=%d step=%d status=%d\n", scenario, i, static_cast<int>(status));
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
      hits += report.meshBallImpacts;
      maxGoalSpeed = std::max(maxGoalSpeed, goal.linearVelocity.length());
    }
    kimia::TriangleMeshPose visual;
    KIMIA_REQUIRE(kimia::meshShellModelPoseFromBody(shell, goal, visual) && isFinite(visual.position));
    if (scenario == 0) KIMIA_REQUIRE(hits == 0U && ball.position.z < -0.2);
    else KIMIA_REQUIRE(hits >= 1U && maxGoalSpeed > 0.0001);
  }
}

KIMIA_TEST(physics_mesh_shell_preparation_roundtrips_model_pose_with_mirrored_scale) {
  const std::vector<Vec3> vertices{{0.0,1.0,0.0},{2.0,1.0,0.0},{2.0,1.0,1.0},{0.0,1.0,1.0}};
  const std::vector<u32> indices{0,1,2,0,2,3};
  const Vec3 scale{-2.0, 3.0, 0.5};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, indices, scale, 5.0, shell));
  KIMIA_REQUIRE(shell.collider.triangleCount() == 2U);
  const kimia::TriangleMeshPose original{{10.0,4.0,-3.0},kimia::quatFromEuler(0.3,-0.8,0.25)};
  kimia::RigidContactBody body;
  KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell, original, body));
  KIMIA_REQUIRE(near(body.inverseMass, 0.2, 1e-12));
  kimia::TriangleMeshPose recovered;
  KIMIA_REQUIRE(kimia::meshShellModelPoseFromBody(shell, body, recovered));
  KIMIA_REQUIRE((recovered.position - original.position).length() < 1e-9);
  for (const Vec3& v : vertices) {
    const Vec3 scaled{v.x*scale.x, v.y*scale.y, v.z*scale.z};
    const Vec3 principal = shell.properties.principalToModel.conjugated().rotate(scaled - shell.properties.center);
    KIMIA_REQUIRE((body.position + body.orientation.rotate(principal) -
                  (original.position + original.rotation.rotate(scaled))).length() < 1e-9);
    KIMIA_REQUIRE((recovered.rotation.rotate(scaled) - original.rotation.rotate(scaled)).length() < 1e-9);
  }
  KIMIA_REQUIRE(!kimia::prepareMeshShell(vertices, {0,1,99}, scale, 5.0, shell));
  KIMIA_REQUIRE(shell.collider.triangleCount() == 2U && near(shell.mass, 5.0, 1e-12));
  recovered.position.x = 44.0;
  body.orientation = {0.0,0.0,0.0,0.0};
  KIMIA_REQUIRE(!kimia::meshShellModelPoseFromBody(shell, body, recovered));
  KIMIA_REQUIRE(recovered.position.x == 44.0);
}

KIMIA_TEST(physics_mesh_ball_ground_airborne_goal_falls_while_ball_uses_opening_or_hits_post) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions, model->mesh.indices, {1.0,1.0,1.0}, 10.0, shell));
  for (int scenario = 0; scenario < 2; ++scenario) {
    kimia::RigidContactBody goal, ball;
    KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell, {{0.0,0.7,0.0},{}}, goal));
    goal.angularVelocity.y = 0.05;
    ball.position = {scenario == 0 ? 0.0 : 0.8,1.2,2.0};
    ball.linearVelocity.z = -8.0; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshBallGroundSettings settings;
    kimia::MeshBallGroundReport report;
    u32 ballHits = 0U, groundHits = 0U;
    for (int i = 0; i < 150; ++i) {
      const auto status = kimia::advanceMeshBallGround(shell.collider, goal, ball, 0.08, 1.0/120.0, settings, report);
      if (status != kimia::MeshBallGroundStatus::Advanced)
        std::printf("falling goal diagnostic scenario=%d step=%d status=%d\n", scenario, i, static_cast<int>(status));
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
      ballHits += report.meshBallImpacts;
      groundHits += report.meshGroundImpacts;
    }
    KIMIA_REQUIRE(groundHits > 0U);
    if (scenario == 0) KIMIA_REQUIRE(ballHits == 0U && ball.position.z < -1.0);
    else KIMIA_REQUIRE(ballHits > 0U);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_contacting_mesh_checks_rotating_arc_for_new_ground_hit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,0.0},{-2.0,0.0,-0.1},{-2.0,0.0,0.1}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 1.0; body.angularVelocity.z = 375.0; body.inverseMass = 1.0;
  body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {10.0,10.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.friction = 0.0; settings.ground.substeps = 1U;
  kimia::MeshBallGroundReport report;
  const auto status = kimia::advanceMeshBallGround(mesh, body, ball, 0.1, 1.0/120.0, settings, report);
  KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.meshGroundImpacts > 0U);
  KIMIA_REQUIRE(body.angularVelocity.z < 300.0);
  std::vector<kimia::MeshPlaneContact> contacts;
  const auto ground = mesh.planeContactManifold({body.position,body.orientation}, {0.0,1.0,0.0},0.0,0.0,contacts);
  KIMIA_REQUIRE(ground != kimia::MeshSweepStatus::Invalid);
  if (ground == kimia::MeshSweepStatus::Hit)
    for (const auto& contact : contacts) KIMIA_REQUIRE(contact.signedDistance >= -0.00011);
}

KIMIA_TEST(physics_mesh_ball_ground_replays_identically_for_fixed_steps) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,1.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,1.0},{0.0,-1.0,1.0}}}));
  kimia::RigidContactBody goal, ball;
  goal.position.y = 1.5; goal.inverseMass = 0.2; goal.inverseInertia = {1.0,1.0,1.0};
  goal.angularVelocity.y = 0.2;
  ball.position = {2.0,1.6,0.0}; ball.linearVelocity.x = -6.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  auto goal2 = goal, ball2 = ball;
  kimia::MeshBallGroundSettings settings;
  for (int i = 0; i < 300; ++i) {
    kimia::MeshBallGroundReport r1, r2;
    const auto s1 = kimia::advanceMeshBallGround(mesh, goal, ball, 0.1, 1.0/120.0, settings, r1);
    const auto s2 = kimia::advanceMeshBallGround(mesh, goal2, ball2, 0.1, 1.0/120.0, settings, r2);
    KIMIA_REQUIRE(s1 == kimia::MeshBallGroundStatus::Advanced && s1 == s2);
    KIMIA_REQUIRE((goal.position - goal2.position).length() == 0.0 &&
                  (goal.linearVelocity - goal2.linearVelocity).length() == 0.0 &&
                  (goal.angularVelocity - goal2.angularVelocity).length() == 0.0 &&
                  goal.orientation.w == goal2.orientation.w && goal.orientation.x == goal2.orientation.x &&
                  goal.orientation.y == goal2.orientation.y && goal.orientation.z == goal2.orientation.z &&
                  (ball.position - ball2.position).length() == 0.0 &&
                  (ball.linearVelocity - ball2.linearVelocity).length() == 0.0 &&
                  r1.meshBallImpacts == r2.meshBallImpacts && r1.subdivisions == r2.subdivisions);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_ambiguous_zero_distance_contact_is_rejected) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position.y = 3.0; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position.y = 3.0; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  kimia::MeshBallGroundReport report; report.meshBallImpacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh, body, ball, 0.00001, 1.0/120.0, settings, report) ==
                kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE(ball.position.y == 3.0 && body.position.y == 3.0 && report.meshBallImpacts == 42U);
}

KIMIA_TEST(physics_mesh_world_integrated_goal_falls_and_ball_crosses_or_hits) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions, model->mesh.indices, {1.0,1.0,1.0}, 10.0, shell));
  for (int scenario = 0; scenario < 2; ++scenario) {
    PhysicsWorld world;
    KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
    world.addPlane(0.0);
    SphereBody ball;
    ball.position = {scenario == 0 ? 0.0 : 0.8,1.2,2.0};
    ball.velocity.z = -8.0; ball.radius = 0.08; ball.mass = 1.0;
    ball.magnusFactor = 0.0; ball.rollingFriction = 0.0;
    const u32 id = world.addSphere(ball);
    KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,0.7,0.0},{}}) == kimia::MeshWorldStatus::Ready);
    KIMIA_REQUIRE(world.setMeshExperimentVelocity({}, {0.0,0.05,0.0}));
    u32 meshHits = 0U, groundHits = 0U;
    for (int i = 0; i < 150; ++i) {
      world.step();
      if (world.meshExperimentStatus() != kimia::MeshWorldStatus::Advanced)
        std::printf("world mesh diagnostic scenario=%d step=%d status=%d\n", scenario, i,
                    static_cast<int>(world.meshExperimentStatus()));
      KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
      KIMIA_REQUIRE(world.meshExperimentReport() != nullptr);
      meshHits += world.meshExperimentReport()->meshBallImpacts;
      groundHits += world.meshExperimentReport()->meshGroundImpacts;
    }
    KIMIA_REQUIRE(world.stepCount() == 150U && near(world.time(), 150.0/120.0, 1e-10));
    KIMIA_REQUIRE(groundHits > 0U);
    if (scenario == 0) KIMIA_REQUIRE(meshHits == 0U && world.sphere(id)->position.z < -1.0);
    else KIMIA_REQUIRE(meshHits > 0U);
    kimia::TriangleMeshPose visual;
    KIMIA_REQUIRE(world.meshExperimentModelPose(visual));
    KIMIA_REQUIRE(visual.position.y < 0.7);
  }
}

KIMIA_TEST(physics_mesh_world_rejects_unsupported_scene_and_failed_configuration_is_atomic) {
  const std::vector<Vec3> vertices{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 1.0, shell));
  PhysicsWorld world;
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::UnsupportedScene);
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  const auto original = *world.meshExperimentBody();
  const kimia::PreparedMeshShell invalid;
  KIMIA_REQUIRE(world.configureMeshExperiment(id, invalid, {}) == kimia::MeshWorldStatus::Invalid);
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Ready &&
                world.meshExperimentBody()->position.y == original.position.y);
  const u32 extra = world.addSphere(ball);
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U);
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene && world.stepCount() == 0U);
  KIMIA_REQUIRE(world.sphere(id)->position.y == 2.0 && world.meshExperimentBody()->position.y == original.position.y);
  KIMIA_REQUIRE(world.removeSphere(extra));
  KIMIA_REQUIRE(world.advance(0.0) == 1U);
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced && world.stepCount() == 1U);
  KIMIA_REQUIRE(world.sphere(id)->position.y < 2.0 && world.meshExperimentBody()->position.y < original.position.y);
  world.disableMeshExperiment();
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Disabled && !world.meshExperimentBody());
  world.clear();
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Disabled);
}

KIMIA_TEST(physics_mesh_world_rejects_other_forces_and_characters_instead_of_ignoring_them) {
  const std::vector<Vec3> vertices{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 1.0, shell));
  PhysicsWorld world;
  world.removeCharacter(kimia::kPrimaryCharacter);
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  world.addCharacter(kimia::CharacterBody{});
  world.step();
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene && world.stepCount() == 0U);
  world.clear();
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Disabled);
  world.removeCharacter(kimia::kPrimaryCharacter);
  world.addPlane(0.0);
  const u32 newId = world.addSphere(ball);
  world.setWind(kimia::makeWind(1.0,0.0));
  KIMIA_REQUIRE(world.configureMeshExperiment(newId, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::UnsupportedScene);
  world.setWind({});
  world.sphere(newId)->rollingFriction = 0.1;
  KIMIA_REQUIRE(world.configureMeshExperiment(newId, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::UnsupportedScene);
}

KIMIA_TEST(physics_mesh_world_unresolved_contact_preserves_fixed_step_for_retry) {
  const std::vector<Vec3> vertices{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 1.0, shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = {5.0,2.0,0.0}; ball.radius = 0.1; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  const auto priorBody = *world.meshExperimentBody();
  world.sphere(id)->position = {0.0,1.0,0.0};
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U);
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Unresolved);
  KIMIA_REQUIRE(world.stepCount() == 0U && world.time() == 0.0 &&
                world.sphere(id)->position.y == 1.0 && world.sphere(id)->velocity.length() == 0.0 &&
                world.meshExperimentBody()->position.y == priorBody.position.y);
  world.sphere(id)->position = ball.position;
  KIMIA_REQUIRE(world.advance(0.0) == 1U);
  KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced && world.stepCount() == 1U);
  KIMIA_REQUIRE(world.sphere(id)->position.y < ball.position.y);
}

KIMIA_TEST(physics_mesh_world_fixed_step_is_host_frame_rate_independent) {
  const std::vector<Vec3> vertices{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,1.0,1.0},{0.0,-1.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 5.0, shell));
  Vec3 referenceMesh{}, referenceBall{}, referenceVelocity{};
  for (int rate : {30, 60, 120, 240}) {
    PhysicsWorld world;
    KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
    world.addPlane(0.0);
    SphereBody ball;
    ball.position = {2.0,1.4,0.0}; ball.velocity.x = -4.0; ball.radius = 0.1;
    ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
    const u32 id = world.addSphere(ball);
    KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.5,0.0},{}}) == kimia::MeshWorldStatus::Ready);
    for (int frame = 0; frame < rate; ++frame) {
      world.advance(1.0 / static_cast<f64>(rate));
      KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Ready ||
                    world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
    }
    KIMIA_REQUIRE(world.stepCount() == 120U);
    if (rate == 30) {
      referenceMesh = world.meshExperimentBody()->position;
      referenceBall = world.sphere(id)->position;
      referenceVelocity = world.sphere(id)->velocity;
    } else {
      KIMIA_REQUIRE((world.meshExperimentBody()->position - referenceMesh).length() == 0.0);
      KIMIA_REQUIRE((world.sphere(id)->position - referenceBall).length() == 0.0);
      KIMIA_REQUIRE((world.sphere(id)->velocity - referenceVelocity).length() == 0.0);
    }
  }
}

KIMIA_TEST(physics_triangle_aabb_sweep_exact_face_time_and_pose) {
  const kimia::CollisionTriangle triangle{{0.0,-2.0,-2.0},{0.0,2.0,-2.0},{0.0,0.0,2.0}};
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({-2.0,0.0,0.0}, {0.1,0.2,0.2}, {4.0,0.0,0.0},
                                         triangle, {}, hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 0.475, 1e-10) && near(hit.point.x, 0.0, 1e-10));
  KIMIA_REQUIRE(near(hit.normal.x, -1.0, 1e-10) && hit.penetration == 0.0);
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({-2.0,0.0,0.0}, {0.1,0.2,0.2}, {4.0,0.0,0.0},
                                         triangle, {1.0,0.0,0.0}, hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 1.9/3.0, 1e-10) && near(hit.point.x, hit.time, 1e-10));
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({triangle}));
  const kimia::TriangleMeshPose pose{{0.0,0.0,2.0},kimia::Quat::fromAxisAngle({0.0,1.0,0.0}, kimia::kPi / 2.0)};
  KIMIA_REQUIRE(mesh.sweepAabbAtPose(pose, {0.0,0.0,0.0}, {0.2,0.2,0.1}, {0.0,0.0,4.0}, {}, hit) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 0.475, 1e-9) && near(hit.normal.z, -1.0, 1e-9));
}

KIMIA_TEST(physics_triangle_aabb_sweep_overlap_miss_and_invalid_are_explicit) {
  const kimia::CollisionTriangle triangle{{0.0,-2.0,-2.0},{0.0,2.0,-2.0},{0.0,0.0,2.0}};
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({0.05,0.0,0.0}, {0.1,0.2,0.2}, {}, triangle, {}, hit) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.penetration, 0.05, 1e-9) && hit.normal.x > 0.99);
  const auto saved = hit;
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({-2.0,5.0,0.0}, {0.1,0.2,0.2}, {4.0,0.0,0.0}, triangle, {}, hit) ==
                kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({}, {0.0,0.2,0.2}, {}, triangle, {}, hit) ==
                kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time == saved.time && hit.penetration == saved.penetration && hit.point.x == saved.point.x);
}

KIMIA_TEST(physics_triangle_mesh_aabb_passes_opening_and_hits_post_without_aabb_filling_hole) {
  const std::vector<kimia::CollisionTriangle> goal{
    {{-1.1,0.0,0.0},{-1.0,0.0,0.0},{-1.0,2.0,0.0}}, {{-1.1,0.0,0.0},{-1.0,2.0,0.0},{-1.1,2.0,0.0}},
    {{1.0,0.0,0.0},{1.1,0.0,0.0},{1.1,2.0,0.0}}, {{1.0,0.0,0.0},{1.1,2.0,0.0},{1.0,2.0,0.0}},
    {{-1.1,2.0,0.0},{1.1,2.0,0.0},{1.1,2.1,0.0}}, {{-1.1,2.0,0.0},{1.1,2.1,0.0},{-1.1,2.1,0.0}}};
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(goal));
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(mesh.sweepAabbAtPose({}, {0.0,1.0,2.0}, {0.2,0.4,0.2}, {0.0,0.0,-4.0}, {}, hit) ==
                kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(mesh.sweepAabbAtPose({}, {1.0,1.0,2.0}, {0.2,0.4,0.2}, {0.0,0.0,-4.0}, {}, hit) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time, 0.45, 1e-9) && near(hit.point.z, 0.0, 1e-9));
  KIMIA_REQUIRE(hit.normal.z > 0.99);
}

KIMIA_TEST(physics_triangle_aabb_does_not_fill_triangle_bounding_box) {
  const kimia::CollisionTriangle triangle{{0.0,0.0,0.0},{2.0,0.0,0.0},{0.0,2.0,0.0}};
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({1.8,1.8,2.0}, {0.1,0.1,0.1}, {0.0,0.0,-4.0}, triangle, {}, hit) ==
                kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(kimia::sweepAabbTriangle({0.5,0.5,2.0}, {0.1,0.1,0.1}, {0.0,0.0,-4.0}, triangle, {}, hit) ==
                kimia::MeshSweepStatus::Hit);
}

KIMIA_TEST(physics_mesh_world_disabling_discards_blocked_experiment_time) {
  const std::vector<Vec3> vertices{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices, {0,1,2,0,2,3}, {1.0,1.0,1.0}, 1.0, shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(id, shell, {{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  const u32 second = world.addSphere(ball);
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene);
  KIMIA_REQUIRE(world.removeSphere(second));
  world.disableMeshExperiment();
  KIMIA_REQUIRE(world.advance(1.0/240.0) == 0U && world.stepCount() == 0U);
  KIMIA_REQUIRE(world.advance(1.0/240.0) == 1U && world.stepCount() == 1U);
}

KIMIA_TEST(physics_triangle_aabb_sweep_matches_independent_sampled_right_triangle_overlap) {
  unsigned int state = 641243U;
  const auto random = [&state]() { state = state*1664525U + 1013904223U; return static_cast<f64>(state >> 8U)/16777216.0; };
  const kimia::CollisionTriangle triangle{{0.0,0.0,0.0},{2.0,0.0,0.0},{0.0,2.0,0.0}};
  for (int trial = 0; trial < 500; ++trial) {
    const Vec3 center{random()*4.0-1.0,random()*4.0-1.0,random()*4.0-2.0};
    const Vec3 half{random()*0.4+0.05,random()*0.4+0.05,random()*0.4+0.05};
    const Vec3 delta{random()*4.0-2.0,random()*4.0-2.0,random()*4.0-2.0};
    kimia::MeshAabbHit hit;
    const auto status = kimia::sweepAabbTriangle(center, half, delta, triangle, {}, hit);
    KIMIA_REQUIRE(status != kimia::MeshSweepStatus::Invalid);
    for (int sample = 0; sample <= 200; ++sample) {
      const f64 t = static_cast<f64>(sample)/200.0;
      const Vec3 p = center + delta*t;
      const bool overlaps = p.x+half.x >= 0.0 && p.y+half.y >= 0.0 &&
          std::max(0.0,p.x-half.x)+std::max(0.0,p.y-half.y) <= 2.0 && std::abs(p.z) <= half.z;
      if (overlaps) KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Hit && hit.time <= t+1e-10);
    }
    if (status == kimia::MeshSweepStatus::Hit) {
      const Vec3 p = center + delta*hit.time;
      KIMIA_REQUIRE(std::abs(hit.point.z) < 1e-8);
      KIMIA_REQUIRE(hit.point.x >= -1e-8 && hit.point.y >= -1e-8 && hit.point.x+hit.point.y <= 2.0+1e-8);
      KIMIA_REQUIRE(std::abs(hit.point.x-p.x) <= half.x+1e-8 &&
                    std::abs(hit.point.y-p.y) <= half.y+1e-8 && std::abs(hit.point.z-p.z) <= half.z+1e-8);
    }
  }
}

KIMIA_TEST(physics_triangle_mesh_rotating_aabb_detects_arc_between_missed_endpoints) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,0.0,-0.1},{1.0,0.0,-0.1},{1.0,0.0,0.1}}}));
  kimia::MeshAabbHit hit;
  hit.time = 44.0;
  KIMIA_REQUIRE(mesh.sweepAabbRotating({}, {0.0,0.0,1.0}, kimia::kPi/2.0, {0.5,0.5,0.0},
                                       {0.05,0.05,0.05}, {}, {}, hit, 1U) == kimia::MeshSweepStatus::Indeterminate);
  KIMIA_REQUIRE(hit.time == 44.0);
  KIMIA_REQUIRE(mesh.sweepAabbRotating({}, {0.0,0.0,1.0}, kimia::kPi/2.0, {0.5,0.5,0.0},
                                       {0.05,0.05,0.05}, {}, {}, hit) == kimia::MeshSweepStatus::Hit);
  const f64 expected = std::atan2(0.45,0.55)/(kimia::kPi/2.0);
  KIMIA_REQUIRE(near(hit.time, expected, 1e-5));
  KIMIA_REQUIRE(hit.time > 0.0 && hit.time < 1.0 && near(hit.normal.length(), 1.0, 1e-9));
  KIMIA_REQUIRE(hit.point.x >= 0.45-1e-6 && hit.point.x <= 0.55+1e-6 &&
                hit.point.y >= 0.45-1e-6 && hit.point.y <= 0.55+1e-6);
}

KIMIA_TEST(physics_triangle_mesh_rotating_aabb_randomized_samples_cannot_hit_after_a_miss) {
  unsigned int randomState = 784123U;
  const auto random = [&randomState]() { randomState = randomState*1664525U+1013904223U; return static_cast<f64>(randomState>>8U)/16777216.0; };
  const kimia::CollisionTriangle triangle{{0.0,0.0,-0.3},{1.0,0.0,-0.3},{1.0,0.0,0.3}};
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({triangle}));
  for (int trial = 0; trial < 180; ++trial) {
    const Vec3 center{random()*2.4-1.2,random()*2.4-1.2,random()*1.4-0.7};
    const Vec3 half{0.05+random()*0.2,0.05+random()*0.2,0.05+random()*0.2};
    const Vec3 boxDelta{random()*0.6-0.3,random()*0.6-0.3,random()*0.6-0.3};
    const Vec3 meshDelta{random()*0.6-0.3,random()*0.6-0.3,random()*0.6-0.3};
    const f64 angle = (random()*2.0-1.0)*kimia::kPi;
    kimia::MeshAabbHit result; result.time = 44.0;
    const auto status = mesh.sweepAabbRotating({}, {0.0,0.0,1.0}, angle, center, half, boxDelta, meshDelta, result);
    KIMIA_REQUIRE(status != kimia::MeshSweepStatus::Invalid);
    if (status == kimia::MeshSweepStatus::Indeterminate) { KIMIA_REQUIRE(result.time == 44.0); continue; }
    for (int sample = 0; sample <= 200; ++sample) {
      const f64 t = static_cast<f64>(sample)/200.0;
      const kimia::Quat q = kimia::Quat::fromAxisAngle({0.0,0.0,1.0},angle*t);
      const kimia::CollisionTriangle at{meshDelta*t+q.rotate(triangle.a), meshDelta*t+q.rotate(triangle.b),
                                        meshDelta*t+q.rotate(triangle.c)};
      kimia::MeshAabbHit sampled;
      const auto sampleStatus = kimia::sweepAabbTriangle(center+boxDelta*t,half,{},at,{},sampled);
      KIMIA_REQUIRE(sampleStatus != kimia::MeshSweepStatus::Invalid);
      if (sampleStatus == kimia::MeshSweepStatus::Hit)
        KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Hit && result.time <= t+1e-8);
    }
  }
}

KIMIA_TEST(physics_triangle_mesh_rotating_aabb_real_goal_opening_and_post) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.buildIndexed(model->mesh.positions, model->mesh.indices));
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(mesh.sweepAabbRotating({}, {0.0,1.0,0.0}, 0.05, {0.0,0.5,2.0}, {0.12,0.2,0.12},
                                       {0.0,0.0,-4.0}, {}, hit) == kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(mesh.sweepAabbRotating({}, {0.0,1.0,0.0}, 0.05, {0.8,0.5,2.0}, {0.12,0.2,0.12},
                                       {0.0,0.0,-4.0}, {}, hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time > 0.25 && hit.time < 0.7);
}

KIMIA_TEST(physics_mesh_impact_step_aabb_transfers_linear_momentum) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-2.0,-2.0},{0.0,2.0,-2.0},{0.0,0.0,2.0}}}));
  kimia::RigidContactBody body, box;
  body.inverseMass = 1.0;
  box.inverseMass = 1.0; box.position = {-2.0,0.0,0.0}; box.linearVelocity = {4.0,0.0,0.0};
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh, body, box, {0.1,0.2,0.2}, 1.0, 1.0, 0.0, result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(near(result.consumedSeconds,0.475,1e-9));
  KIMIA_REQUIRE(near(body.linearVelocity.x,4.0,1e-9) && near(box.linearVelocity.x,0.0,1e-9));
  KIMIA_REQUIRE(near(result.normal.x,-1.0,1e-9) && near(result.point.x,0.0,1e-9));
}

KIMIA_TEST(physics_mesh_impact_step_rotating_mesh_hits_kinematic_aabb) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,0.0,-0.1},{1.0,0.0,-0.1},{1.0,0.0,0.1}}}));
  kimia::RigidContactBody body, box;
  body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  body.angularVelocity.z = kimia::kPi/2.0;
  box.position = {0.5,0.5,0.0};
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{0.05,0.05,0.05},1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(result.consumedSeconds > 0.3 && result.consumedSeconds < 0.6);
  KIMIA_REQUIRE(body.angularVelocity.z < kimia::kPi/2.0 && body.linearVelocity.length() > 0.01);
  KIMIA_REQUIRE(box.position.x == 0.5 && box.linearVelocity.length() == 0.0);
}

KIMIA_TEST(physics_mesh_impact_step_aabb_rejects_overlap_and_rotating_box_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-2.0,-2.0},{0.0,2.0,-2.0},{0.0,0.0,2.0}}}));
  kimia::RigidContactBody body, box;
  body.inverseMass = 1.0; box.inverseMass = 1.0; box.position.x = 0.05; box.linearVelocity.x = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{0.1,0.2,0.2},0.1,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(box.position.x == 0.05 && box.linearVelocity.x == -1.0 && result.consumedSeconds == 42.0);
  box.position.x = 2.0; box.angularVelocity.y = 1.0;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{0.1,0.2,0.2},0.1,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::Invalid);
  KIMIA_REQUIRE(box.position.x == 2.0 && result.consumedSeconds == 42.0);
}

KIMIA_TEST(physics_mesh_world_refuses_added_attractor_and_accepts_static_box) {
  const std::vector<Vec3> vertices{{-1.0,0.0,-1.0},{1.0,0.0,-1.0},{1.0,0.0,1.0},{-1.0,0.0,1.0}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  SphereBody ball;
  ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(id,shell,{{0.0,1.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  kimia::SphereAttractor attractor;
  attractor.target = {5.5,2.0,0.0}; attractor.range = 2.0; attractor.stiffness = 1.0; attractor.maxForce = 1.0;
  KIMIA_REQUIRE(world.setSphereAttractor(id,attractor));
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene);
  KIMIA_REQUIRE(world.sphere(id)->position.y == 2.0);
  world.clearSphereAttractor(id);
  KIMIA_REQUIRE(world.advance(0.0) == 1U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
  world.addBox({10.0,1.0,0.0},{1.0,1.0,1.0});
  const Vec3 before = world.sphere(id)->position;
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 1U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
  KIMIA_REQUIRE(world.sphere(id)->position.y < before.y && world.stepCount() == 2U);
}

KIMIA_TEST(physics_sphere_aabb_sweep_uses_rounded_corner_not_expanded_box) {
  kimia::SphereAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({-2.0,0.0,0.0},0.25,{4.0,0.0,0.0},{},{1.0,1.0,1.0},{},hit) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time,0.1875,1e-6) && hit.normal.x < -0.999 && near(hit.point.x,-1.0,1e-7));
  KIMIA_REQUIRE(kimia::sweepSphereAabb({-2.0,1.23,1.23},0.25,{4.0,0.0,0.0},{},{1.0,1.0,1.0},{},hit) ==
                kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(kimia::sweepSphereAabb({0.0,0.0,0.0},0.25,{},{},{1.0,1.0,1.0},{},hit) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.penetration,1.25,1e-12));
  hit.time = 77.0;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({-2.0,0.0,0.0},0.25,{4.0,0.0,0.0},{},{1.0,1.0,1.0},{},hit,1U) ==
                kimia::MeshSweepStatus::Indeterminate);
  KIMIA_REQUIRE(hit.time == 77.0);
}

KIMIA_TEST(physics_mesh_ball_ground_static_obstacle_sweeps_and_resting_contacts) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {-2.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.0,4.0,3.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  body.linearVelocity.x = 240.0;
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ground.restitution = 0.0;
  settings.obstacles.push_back({{0.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true});
  kimia::MeshBallGroundReport report;
  for (int i = 0; i < 60; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("mesh box failed at %d status=%d x=%g vx=%g\n",i,static_cast<int>(status),body.position.x,body.linearVelocity.x);
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(body.position.x < -0.19);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_sphere_static_obstacle_sweep) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {-5.0,5.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {-2.0,2.0,0.0}; ball.linearVelocity.x = 240.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.ground.gravity = {}; settings.ballRestitution = 0.0;
  settings.obstacles.push_back({{0.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true});
  kimia::MeshBallGroundReport report;
  for (int i = 0; i < 60; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("ball box failed at %d status=%d x=%g vx=%g\n",i,static_cast<int>(status),ball.position.x,ball.linearVelocity.x);
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(ball.position.x < -0.299);
  }
}

KIMIA_TEST(physics_sphere_aabb_sweep_relative_motion_edges_and_validation) {
  kimia::SphereAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({-2.0,1.15,0.0},0.25,{1.0,0.0,0.0},
               {},{1.0,1.0,1.0},{-3.0,0.0,0.0},hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time,0.2,1e-6));
  KIMIA_REQUIRE(near(hit.normal.x,-0.8,1e-5) && near(hit.normal.y,0.6,1e-5));
  KIMIA_REQUIRE(near(hit.point.x,-1.0-3.0*hit.time,1e-8));
  const auto saved = hit;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({},-1.0,{}, {},{1.0,1.0,1.0},{},hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(kimia::sweepSphereAabb({},0.25,{}, {},{0.0,1.0,1.0},{},hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time == saved.time && hit.point.x == saved.point.x);
}

KIMIA_TEST(physics_mesh_ball_ground_obstacle_failure_preserves_state) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {-5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{0.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true});
  kimia::MeshBallGroundReport report; report.ballObstacleImpacts = 42;
  const auto before = body;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) == kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE((before.position-body.position).length() == 0.0 && report.ballObstacleImpacts == 42U);
  settings.obstacles[0].halfExtents.x = -1.0;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) == kimia::MeshBallGroundStatus::Invalid);
  KIMIA_REQUIRE((before.position-body.position).length() == 0.0 && report.ballObstacleImpacts == 42U);
}

KIMIA_TEST(physics_mesh_ball_ground_falls_on_static_obstacle) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.5,0.0,-0.5},{0.5,0.0,-0.5},{0.5,0.0,0.5}},
                            {{-0.5,0.0,-0.5},{0.5,0.0,0.5},{-0.5,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {4.0,1.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings; settings.ground.restitution = 0.0;
  settings.obstacles.push_back({{0.0,0.5,0.0},{1.0,0.5,1.0},0.0,0.5,true});
  kimia::MeshBallGroundReport report; u32 impacts = 0U;
  for (int i = 0; i < 360; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("falling obstacle step=%d status=%d y=%g\n",i,static_cast<int>(status),body.position.y);
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    impacts += report.meshObstacleImpacts;
    KIMIA_REQUIRE(body.position.y > 0.999);
  }
  KIMIA_REQUIRE(impacts > 0U && std::abs(body.position.y-1.0) < 0.01);
}

KIMIA_TEST(physics_mesh_world_falls_on_static_box_and_ball_hits_other_box) {
  const std::vector<Vec3> vertices{{-0.5,0.0,-0.5},{0.5,0.0,-0.5},{0.5,0.0,0.5},{-0.5,0.0,0.5}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  world.addBox({0.0,0.5,0.0},{1.0,0.5,1.0});
  world.addBox({4.0,1.0,0.0},{0.2,1.0,1.0});
  SphereBody ball;
  ball.position = {2.0,1.0,0.0}; ball.velocity = {8.0,0.0,0.0};
  ball.rollingFriction = 0.0; ball.magnusFactor = 0.0; ball.restitution = 0.0;
  const u32 id = world.addSphere(ball);
  kimia::MeshBallGroundSettings settings; settings.ground.restitution = 0.0;
  KIMIA_REQUIRE(world.configureMeshExperiment(id,shell,{{0.0,2.0,0.0},{}},settings) == kimia::MeshWorldStatus::Ready);
  u32 ballHits = 0, meshHits = 0;
  for (int i=0; i<300; ++i) {
    const u32 steps = world.advance(1.0/120.0);
    if (steps != 1U) std::printf("world obstacle step=%d status=%d\n",i,static_cast<int>(world.meshExperimentStatus()));
    KIMIA_REQUIRE(steps == 1U);
    ballHits += world.meshExperimentReport()->ballObstacleImpacts;
    meshHits += world.meshExperimentReport()->meshObstacleImpacts;
    KIMIA_REQUIRE(world.sphere(id)->position.x < 4.0);
  }
  kimia::TriangleMeshPose pose;
  KIMIA_REQUIRE(world.meshExperimentModelPose(pose));
  KIMIA_REQUIRE(ballHits > 0U && meshHits > 0U && std::abs(pose.position.y-1.0) < 0.01);
}

KIMIA_TEST(physics_sphere_aabb_sweep_randomized_sampled_no_false_miss) {
  unsigned int state = 190237U;
  const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
  for (int trial = 0; trial < 500; ++trial) {
    const Vec3 p{random()*6.0-3.0,random()*6.0-3.0,random()*6.0-3.0};
    const Vec3 sphereDelta{random()*6.0-3.0,random()*6.0-3.0,random()*6.0-3.0};
    const Vec3 boxDelta{random()-0.5,random()-0.5,random()-0.5};
    const Vec3 half{0.1+random(),0.1+random(),0.1+random()};
    const f64 radius = 0.1+0.4*random();
    kimia::SphereAabbHit hit; hit.time = 42.0;
    const auto status = kimia::sweepSphereAabb(p,radius,sphereDelta,{},half,boxDelta,hit);
    KIMIA_REQUIRE(status != kimia::MeshSweepStatus::Invalid);
    if (status != kimia::MeshSweepStatus::Hit) KIMIA_REQUIRE(hit.time == 42.0);
    for (int sample = 0; sample <= 300; ++sample) {
      const f64 t = static_cast<f64>(sample)/300.0;
      const Vec3 c = p+(sphereDelta-boxDelta)*t;
      const f64 dx = std::max(0.0,std::abs(c.x)-half.x);
      const f64 dy = std::max(0.0,std::abs(c.y)-half.y);
      const f64 dz = std::max(0.0,std::abs(c.z)-half.z);
      if (dx*dx+dy*dy+dz*dz <= radius*radius && status != kimia::MeshSweepStatus::Indeterminate) {
        KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Hit && hit.time <= t+1e-8);
      }
    }
  }
}

KIMIA_TEST(physics_mesh_ball_ground_real_goal_opening_then_static_wall) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions,model->mesh.indices,{1.0,1.0,1.0},10.0,shell));
  kimia::RigidContactBody goal, ball;
  KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell,{{0.0,0.7,0.0},{}},goal));
  goal.angularVelocity.y = 0.05;
  ball.position = {0.0,1.2,2.0}; ball.linearVelocity.z = -8.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.obstacles.push_back({{0.0,1.0,-1.8},{1.0,1.0,0.1},0.0,0.0,true});
  kimia::MeshBallGroundReport report;
  u32 wallHits = 0U, meshHits = 0U, groundHits = 0U;
  for (int i=0; i<150; ++i) {
    const auto status = kimia::advanceMeshBallGround(shell.collider,goal,ball,0.08,1.0/120.0,settings,report);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("goal and wall step=%d status=%d\n",i,static_cast<int>(status));
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    wallHits += report.ballObstacleImpacts; meshHits += report.meshBallImpacts; groundHits += report.meshGroundImpacts;
    KIMIA_REQUIRE(ball.position.z > -1.621);
  }
  KIMIA_REQUIRE(wallHits > 0U && meshHits == 0U && groundHits > 0U && ball.position.z < -1.0);
}

KIMIA_TEST(physics_mesh_ball_ground_moving_obstacle_transfers_velocity_to_mesh) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {0.0,0.0,0.0};
  ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,false,{120.0,0.0,0.0}});
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.meshObstacleImpacts > 0U && body.linearVelocity.x > 119.9);
  KIMIA_REQUIRE(body.position.x >= 0.199 && body.position.x <= 0.201);
  KIMIA_REQUIRE(ball.position.x == 5.0 && settings.obstacles[0].center.x == -1.0);
}

KIMIA_TEST(physics_mesh_ball_ground_moving_obstacle_transfers_velocity_to_ball) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true,{120.0,0.0,0.0}});
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.ballObstacleImpacts > 0U && ball.linearVelocity.x > 119.9);
  KIMIA_REQUIRE(ball.position.x >= 0.299 && ball.position.x < 0.301);
}

KIMIA_TEST(physics_mesh_ball_ground_moving_obstacle_never_treats_invalid_as_miss) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings; settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,false});
  settings.obstacles[0].velocity.x = std::numeric_limits<f64>::infinity();
  kimia::MeshBallGroundReport report; report.meshObstacleImpacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report) == kimia::MeshBallGroundStatus::Invalid);
  KIMIA_REQUIRE(body.position.x == 0.0 && ball.position.x == 5.0 && report.meshObstacleImpacts == 42U);
}

KIMIA_TEST(physics_mesh_world_advances_configured_kinematic_obstacles_across_fixed_steps) {
  const std::vector<Vec3> vertices{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.5,0.5},{0.0,-0.5,0.5}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  SphereBody ball; ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 id = world.addSphere(ball);
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,false,{20.0,0.0,0.0}});
  KIMIA_REQUIRE(world.configureMeshExperiment(id,shell,{{0.0,2.0,0.0},{}},settings) == kimia::MeshWorldStatus::Ready);
  KIMIA_REQUIRE(world.meshExperimentObstacles() != nullptr && world.meshExperimentObstacles()->at(0).center.x == -1.0);
  KIMIA_REQUIRE(!world.setMeshExperimentObstacleVelocity(1U,{}));
  KIMIA_REQUIRE(!world.setMeshExperimentObstacleVelocity(0U,{std::numeric_limits<f64>::infinity(),0.0,0.0}));
  KIMIA_REQUIRE(world.setMeshExperimentObstacleVelocity(0U,{20.0,0.0,0.0}));
  world.sphere(id)->position = {0.0,2.0,0.0};
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Unresolved);
  KIMIA_REQUIRE(world.meshExperimentObstacles()->at(0).center.x == -1.0 && world.stepCount() == 0U);
  world.sphere(id)->position = ball.position;
  KIMIA_REQUIRE(world.advance(0.0) == 1U);
  KIMIA_REQUIRE(near(world.meshExperimentObstacles()->at(0).center.x,-1.0+20.0/120.0,1e-12));
  u32 hits = 0U;
  for (int i=0; i<7; ++i) {
    KIMIA_REQUIRE(world.advance(1.0/120.0) == 1U);
    hits += world.meshExperimentReport()->meshObstacleImpacts;
  }
  KIMIA_REQUIRE(hits > 0U && world.meshExperimentBody()->linearVelocity.x > 1.0);
  KIMIA_REQUIRE(world.meshExperimentBody()->position.x > 0.45);
}

KIMIA_TEST(physics_mesh_ball_ground_kinematic_box_uses_real_goal_opening) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions,model->mesh.indices,{1.0,1.0,1.0},10.0,shell));
  for (int scenario=0; scenario<2; ++scenario) {
    kimia::RigidContactBody goal, ball;
    KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell,{{0.0,0.3,0.0},{}},goal));
    ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
    settings.obstacles.push_back({{scenario == 0 ? 0.0 : 0.8,0.8,1.0},{0.1,0.2,0.1},0.0,0.0,false,{0.0,0.0,-8.0}});
    kimia::MeshBallGroundReport report; u32 hits = 0U;
    for (int i=0; i<30; ++i) {
      const auto status = kimia::advanceMeshBallGround(shell.collider,goal,ball,0.08,1.0/120.0,settings,report);
      if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("kinematic goal scenario=%d step=%d status=%d\n",scenario,i,static_cast<int>(status));
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
      hits += report.meshObstacleImpacts;
      settings.obstacles[0].center += settings.obstacles[0].velocity * (1.0/120.0);
    }
    if (scenario == 0) KIMIA_REQUIRE(hits == 0U && goal.linearVelocity.length() < 1e-9 && settings.obstacles[0].center.z < -0.9);
    else KIMIA_REQUIRE(hits > 0U && goal.linearVelocity.length() > 0.1);
  }
}

KIMIA_TEST(physics_mesh_world_kinematic_obstacle_is_frame_rate_independent) {
  const std::vector<Vec3> vertices{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.5,0.5},{0.0,-0.5,0.5}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  Vec3 positions[2], velocities[2], boxes[2];
  for (int scenario=0; scenario<2; ++scenario) {
    PhysicsWorld world;
    KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter)); world.addPlane(0.0);
    SphereBody ball; ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
    const u32 id = world.addSphere(ball);
    kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
    settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,false,{20.0,0.0,0.0}});
    KIMIA_REQUIRE(world.configureMeshExperiment(id,shell,{{0.0,2.0,0.0},{}},settings) == kimia::MeshWorldStatus::Ready);
    const int frames = scenario == 0 ? 12 : 48;
    for (int frame=0; frame<frames; ++frame) {
      world.advance(0.4/static_cast<f64>(frames));
      KIMIA_REQUIRE(world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced || world.meshExperimentStatus() == kimia::MeshWorldStatus::Ready);
    }
    KIMIA_REQUIRE(world.stepCount() == 48U);
    positions[scenario] = world.meshExperimentBody()->position;
    velocities[scenario] = world.meshExperimentBody()->linearVelocity;
    boxes[scenario] = world.meshExperimentObstacles()->at(0).center;
  }
  KIMIA_REQUIRE((positions[0]-positions[1]).length() < 1e-10 && (velocities[0]-velocities[1]).length() < 1e-10);
  KIMIA_REQUIRE((boxes[0]-boxes[1]).length() < 1e-10);
}

KIMIA_TEST(physics_mesh_ball_ground_moving_box_contacts_falling_goal_while_ball_crosses) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions,model->mesh.indices,{1.0,1.0,1.0},10.0,shell));
  kimia::RigidContactBody goal, ball;
  KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell,{{0.0,0.7,0.0},{}},goal));
  ball.position = {0.0,1.2,2.0}; ball.linearVelocity.z = -8.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallGroundSettings settings;
  settings.obstacles.push_back({{0.8,1.2,1.0},{0.1,0.2,0.1},0.0,0.0,false,{0.0,0.0,-4.0}});
  kimia::MeshBallGroundReport report; u32 boxHits=0U, ballHits=0U, groundHits=0U;
  for (int i=0; i<150; ++i) {
    const auto status = kimia::advanceMeshBallGround(shell.collider,goal,ball,0.08,1.0/120.0,settings,report);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("falling goal moving box step=%d status=%d\n",i,static_cast<int>(status));
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    boxHits += report.meshObstacleImpacts; ballHits += report.meshBallImpacts; groundHits += report.meshGroundImpacts;
    settings.obstacles[0].center += settings.obstacles[0].velocity*(1.0/120.0);
  }
  KIMIA_REQUIRE(boxHits > 0U && ballHits == 0U && groundHits > 0U && ball.position.z < -1.0);
}

KIMIA_TEST(physics_aabb_aabb_sweep_relative_motion_overlap_and_validation) {
  kimia::AabbAabbHit hit;
  KIMIA_REQUIRE(kimia::sweepAabbAabb({-2.0,0.0,0.0},{0.5,0.5,0.5},{2.0,0.0,0.0},
    {2.0,0.0,0.0},{0.5,0.5,0.5},{-2.0,0.0,0.0},hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(hit.time,0.75,1e-12) && hit.normal.x == 1.0 && near(hit.point.x,0.0,1e-12));
  KIMIA_REQUIRE(kimia::sweepAabbAabb({},{1.0,1.0,1.0},{},{0.5,0.0,0.0},{1.0,1.0,1.0},{},hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time == 0.0 && near(hit.penetration,1.5,1e-12) && hit.normal.x == 1.0);
  hit.time = 42.0;
  KIMIA_REQUIRE(kimia::sweepAabbAabb({},{1.0,1.0,1.0},{}, {3.0,3.0,0.0},{1.0,1.0,1.0},{-4.0,0.0,0.0},hit) == kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(kimia::sweepAabbAabb({},{-1.0,1.0,1.0},{}, {},{1.0,1.0,1.0},{},hit) == kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time == 42.0);
}

KIMIA_TEST(physics_aabb_aabb_sweep_randomized_no_sampled_false_miss) {
  unsigned int state = 71839U;
  const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
  for (int trial = 0; trial < 500; ++trial) {
    const Vec3 a{random()*4.0-2.0,random()*4.0-2.0,random()*4.0-2.0};
    const Vec3 b{random()*4.0-2.0,random()*4.0-2.0,random()*4.0-2.0};
    const Vec3 da{random()*4.0-2.0,random()*4.0-2.0,random()*4.0-2.0};
    const Vec3 db{random()*4.0-2.0,random()*4.0-2.0,random()*4.0-2.0};
    const Vec3 ha{0.1+random(),0.1+random(),0.1+random()}, hb{0.1+random(),0.1+random(),0.1+random()};
    kimia::AabbAabbHit hit;
    const auto result = kimia::sweepAabbAabb(a,ha,da,b,hb,db,hit);
    KIMIA_REQUIRE(result != kimia::MeshSweepStatus::Invalid && result != kimia::MeshSweepStatus::Indeterminate);
    for (int sample = 0; sample <= 200; ++sample) {
      const f64 t = static_cast<f64>(sample)/200.0;
      const Vec3 d = b+db*t-a-da*t;
      if (std::abs(d.x) <= ha.x+hb.x && std::abs(d.y) <= ha.y+hb.y && std::abs(d.z) <= ha.z+hb.z)
        KIMIA_REQUIRE(result == kimia::MeshSweepStatus::Hit && hit.time <= t+1e-9);
    }
  }
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_mesh_impact_conserves_linear_momentum) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0;
  ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {-1.0,2.0,0.0}; box.body.linearVelocity.x = 120.0;
  box.body.inverseMass = 1.0; box.halfExtents = {0.2,0.2,0.2}; box.friction = 0.0;
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {}; settings.ground.friction = 0.0;
  kimia::MeshBallGroundReport report;
  const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
  if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic mesh status=%d\n",static_cast<int>(status));
  KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.meshDynamicBoxImpacts > 0U && near(body.linearVelocity.x,60.0,1e-7) && near(box.body.linearVelocity.x,60.0,1e-7));
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_ball_impact_conserves_linear_momentum) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0;
  ball.position = {-1.0,2.0,0.0}; ball.linearVelocity.x = 120.0; ball.inverseMass = 1.0;
  ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {0.0,2.0,0.0}; box.body.inverseMass = 1.0;
  box.halfExtents = {0.2,0.2,0.2}; box.friction = 0.0;
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {}; settings.ballFriction = 0.0;
  kimia::MeshBallGroundReport report;
  const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
  if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic ball status=%d\n",static_cast<int>(status));
  KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.ballDynamicBoxImpacts > 0U && near(ball.linearVelocity.x,60.0,1e-7) && near(box.body.linearVelocity.x,60.0,1e-7));
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_falls_and_rests_on_plane) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {-5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {0.0,2.0,0.0}; box.body.inverseMass = 1.0;
  box.halfExtents = {0.2,0.2,0.2};
  kimia::MeshBallGroundSettings settings; kimia::MeshBallGroundReport report; u32 impacts = 0U;
  for (int i=0; i<300; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic fall step=%d status=%d\n",i,static_cast<int>(status));
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    impacts += report.dynamicBoxGroundImpacts; KIMIA_REQUIRE(box.body.position.y >= 0.1999);
  }
  KIMIA_REQUIRE(impacts > 0U && near(box.body.position.y,0.2,1e-3) && std::abs(box.body.linearVelocity.y) < 1e-3);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_sweeps_static_obstacle) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0;
  ball.position = {-5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {-1.0,2.0,0.0}; box.body.linearVelocity.x = 120.0;
  box.body.inverseMass = 1.0; box.halfExtents = {0.2,0.2,0.2}; box.friction = 0.0;
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{0.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true});
  kimia::MeshBallGroundReport report;
  const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
  if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic obstacle status=%d\n",static_cast<int>(status));
  KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.dynamicBoxObstacleImpacts > 0U && box.body.position.x < -0.399 && std::abs(box.body.linearVelocity.x) < 1e-8);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_failure_is_atomic) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {0.0,2.0,0.0}; body.inverseMass = 1.0;
  ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {0.0,2.0,0.0}; box.body.inverseMass = 1.0;
  box.halfExtents = {0.2,0.2,0.2};
  kimia::MeshBallGroundSettings settings; kimia::MeshBallGroundReport report; report.meshDynamicBoxImpacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box) == kimia::MeshBallGroundStatus::Unresolved);
  KIMIA_REQUIRE(body.position.y == 2.0 && box.body.position.y == 2.0 && report.meshDynamicBoxImpacts == 42U);
  box.body.angularVelocity.x = 1.0;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box) == kimia::MeshBallGroundStatus::Invalid);
  KIMIA_REQUIRE(body.position.y == 2.0 && box.body.position.y == 2.0 && report.meshDynamicBoxImpacts == 42U);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_supports_ball_while_resting_on_ground) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.0,0.5,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {10.0,10.0,10.0};
  kimia::MeshDynamicBox box; box.body.position = {0.0,0.2,0.0}; box.body.inverseMass = 0.5;
  box.halfExtents = {0.2,0.2,0.2};
  kimia::MeshBallGroundSettings settings; settings.ballRestitution = 0.0; kimia::MeshBallGroundReport report;
  for (int i=0; i<300; ++i) {
    const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("stacked box step=%d status=%d\n",i,static_cast<int>(status));
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    KIMIA_REQUIRE(box.body.position.y > 0.199 && ball.position.y > 0.498);
  }
  KIMIA_REQUIRE(std::abs(ball.position.y-0.5) < 0.002 && std::abs(box.body.position.y-0.2) < 0.002);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_crosses_real_goal_opening_or_moves_post) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj", error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions,model->mesh.indices,{1.0,1.0,1.0},10.0,shell));
  for (int scenario=0; scenario<2; ++scenario) {
    kimia::RigidContactBody goal, ball;
    KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell,{{0.0,0.3,0.0},{}},goal));
    ball.position = {5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshDynamicBox box; box.body.position = {scenario == 0 ? 0.0 : 0.8,0.8,1.0};
    box.body.linearVelocity.z = -8.0; box.body.inverseMass = 1.0; box.halfExtents = {0.1,0.2,0.1};
    kimia::MeshBallGroundSettings settings; settings.ground.gravity = {}; kimia::MeshBallGroundReport report;
    u32 hits = 0U;
    for (int i=0; i<30; ++i) {
      const auto status = kimia::advanceMeshBallGround(shell.collider,goal,ball,0.08,1.0/120.0,settings,report,&box);
      if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic goal scenario=%d step=%d status=%d\n",scenario,i,static_cast<int>(status));
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
      hits += report.meshDynamicBoxImpacts;
    }
    if (scenario == 0) KIMIA_REQUIRE(hits == 0U && goal.linearVelocity.length() < 1e-9 && box.body.position.z < -0.9);
    else KIMIA_REQUIRE(hits > 0U && goal.linearVelocity.length() > 0.1 && box.body.linearVelocity.z > -7.9);
  }
}

KIMIA_TEST(physics_mesh_world_dynamic_box_transfers_impulse_and_rejects_unsupported_scenes) {
  const std::vector<Vec3> vertices{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.5,0.5},{0.0,-0.5,0.5}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter)); world.addPlane(0.0);
  SphereBody ball; ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 ballId = world.addSphere(ball);
  DynamicBox box; box.position = {-1.0,2.0,0.0}; box.velocity = {120.0,0.0,0.0};
  box.halfExtents = {0.2,0.2,0.2}; box.rollingFriction = 0.0; box.friction = 0.0;
  const u32 boxId = world.addDynamicBox(box);
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {}; settings.ground.friction = 0.0;
  KIMIA_REQUIRE(world.configureMeshExperiment(ballId,shell,{{0.0,2.0,0.0},{}},settings) == kimia::MeshWorldStatus::Ready);
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 1U);
  KIMIA_REQUIRE(world.meshExperimentReport()->meshDynamicBoxImpacts > 0U);
  KIMIA_REQUIRE(world.meshExperimentBody()->linearVelocity.x > 1.0 && world.dynamicBox(boxId)->velocity.x < 119.0);
  KIMIA_REQUIRE(near(2.0*world.meshExperimentBody()->linearVelocity.x + world.dynamicBox(boxId)->velocity.x,120.0,1e-6));
  const auto before = *world.dynamicBox(boxId);
  const auto beforeMesh = *world.meshExperimentBody();
  const u32 another = world.addDynamicBox(box);
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene);
  KIMIA_REQUIRE(world.dynamicBox(boxId)->position.x == before.position.x && world.meshExperimentBody()->position.x == beforeMesh.position.x);
  KIMIA_REQUIRE(world.removeDynamicBox(another));
  world.dynamicBox(boxId)->rollingFriction = 0.05;
  KIMIA_REQUIRE(world.advance(0.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::UnsupportedScene);
  world.dynamicBox(boxId)->rollingFriction = 0.0;
  KIMIA_REQUIRE(world.advance(0.0) == 1U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_hits_falling_goal_while_ball_uses_opening) {
  std::string error;
  const auto model = kimia::assets::loadMesh("assets/street/props/goal_small.obj",error);
  if (!model) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(model->mesh.positions,model->mesh.indices,{1.0,1.0,1.0},10.0,shell));
  kimia::RigidContactBody goal, ball;
  KIMIA_REQUIRE(kimia::meshShellBodyFromModelPose(shell,{{0.0,0.7,0.0},{}},goal));
  ball.position = {0.0,1.2,2.0}; ball.linearVelocity.z = -8.0;
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {0.8,1.2,1.0}; box.body.linearVelocity.z = -4.0;
  box.body.inverseMass = 1.0; box.halfExtents = {0.1,0.2,0.1}; box.friction = 0.0;
  kimia::MeshBallGroundSettings settings;
  settings.obstacles.push_back({{4.0,0.5,0.0},{0.2,0.5,1.0},0.0,0.0,true});
  kimia::MeshBallGroundReport report; u32 boxHits=0U, ballHits=0U, groundHits=0U;
  for (int i=0; i<150; ++i) {
    const auto status = kimia::advanceMeshBallGround(shell.collider,goal,ball,0.08,1.0/120.0,settings,report,&box);
    if (status != kimia::MeshBallGroundStatus::Advanced) std::printf("dynamic falling goal step=%d status=%d\n",i,static_cast<int>(status));
    KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
    boxHits += report.meshDynamicBoxImpacts; ballHits += report.meshBallImpacts; groundHits += report.meshGroundImpacts;
  }
  KIMIA_REQUIRE(boxHits > 0U && ballHits == 0U && groundHits > 0U && ball.position.z < -1.0);
}

KIMIA_TEST(physics_mesh_ball_ground_dynamic_box_hit_by_moving_kinematic_obstacle) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.0,0.5}}}));
  kimia::RigidContactBody body, ball;
  body.position = {5.0,2.0,0.0}; body.inverseMass = 1.0;
  ball.position = {-5.0,2.0,0.0}; ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshDynamicBox box; box.body.position = {0.0,2.0,0.0}; box.body.inverseMass = 1.0;
  box.halfExtents = {0.2,0.2,0.2}; box.friction = 0.0;
  kimia::MeshBallGroundSettings settings; settings.ground.gravity = {};
  settings.obstacles.push_back({{-1.0,2.0,0.0},{0.2,1.0,1.0},0.0,0.0,true,{120.0,0.0,0.0}});
  kimia::MeshBallGroundReport report;
  const auto status = kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120.0,settings,report,&box);
  KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.dynamicBoxObstacleImpacts > 0U && near(box.body.linearVelocity.x,120.0,1e-7));
  KIMIA_REQUIRE(box.body.position.x > 0.399 && box.body.position.x < 0.401);
}

KIMIA_TEST(physics_mesh_world_dynamic_box_unresolved_step_keeps_all_positions_and_retries) {
  const std::vector<Vec3> vertices{{0.0,-0.5,-0.5},{0.0,0.5,-0.5},{0.0,0.5,0.5},{0.0,-0.5,0.5}};
  kimia::PreparedMeshShell shell;
  KIMIA_REQUIRE(kimia::prepareMeshShell(vertices,{0,1,2,0,2,3},{1.0,1.0,1.0},2.0,shell));
  PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter)); world.addPlane(0.0);
  SphereBody ball; ball.position = {5.0,2.0,0.0}; ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const u32 ballId = world.addSphere(ball);
  DynamicBox box; box.position = {-3.0,2.0,0.0}; box.halfExtents = {0.2,0.2,0.2}; box.rollingFriction = 0.0;
  const u32 boxId = world.addDynamicBox(box);
  KIMIA_REQUIRE(world.configureMeshExperiment(ballId,shell,{{0.0,2.0,0.0},{}}) == kimia::MeshWorldStatus::Ready);
  world.dynamicBox(boxId)->position = {0.0,2.0,0.0};
  const auto bodyBefore = *world.meshExperimentBody(); const auto ballBefore = *world.sphere(ballId);
  KIMIA_REQUIRE(world.advance(1.0/120.0) == 0U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Unresolved);
  KIMIA_REQUIRE(world.dynamicBox(boxId)->position.y == 2.0 && world.sphere(ballId)->position.y == ballBefore.position.y);
  KIMIA_REQUIRE(world.meshExperimentBody()->position.y == bodyBefore.position.y && world.stepCount() == 0U);
  world.dynamicBox(boxId)->position = box.position;
  KIMIA_REQUIRE(world.advance(0.0) == 1U && world.meshExperimentStatus() == kimia::MeshWorldStatus::Advanced);
  KIMIA_REQUIRE(world.dynamicBox(boxId)->position.y < 2.0 && world.stepCount() == 1U);
}

KIMIA_TEST(physics_mesh_impact_step_rejects_deep_relative_overlap_at_small_radii) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-1.0,0.0},{1.0,-1.0,0.0},{0.0,1.0,0.0}}}));
  for (const double radius : {0.1, 1e-6, 1e-7, 1e-8, 1e-11}) {
    kimia::RigidContactBody body, ball;
    body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
    ball.position = {0.0,0.0,0.1*radius}; ball.linearVelocity = {0.0,0.0,-1.0};
    ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
    const auto status = kimia::advanceMeshSphereImpact(mesh,body,ball,radius,1.0/120.0,0.5,0.0,result);
    KIMIA_REQUIRE(status == kimia::MeshImpactStepStatus::UnresolvedContact);
    KIMIA_REQUIRE(body.position.z == 0.0 && body.linearVelocity.z == 0.0 &&
                  ball.position.z == 0.1*radius && ball.linearVelocity.z == -1.0 && result.consumedSeconds == 42.0);
  }
}

KIMIA_TEST(physics_mesh_ball_rejects_deep_relative_overlap_atomically_at_small_radius) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-1.0,0.0},{1.0,-1.0,0.0},{0.0,1.0,0.0}}}));
  kimia::RigidContactBody body, ball;
  body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
  ball.position = {0.0,0.0,1e-8}; ball.linearVelocity = {0.0,0.0,-1.0};
  ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
  kimia::MeshBallSettings settings; settings.gravity = {};
  kimia::MeshBallStepReport report; report.impacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh,body,ball,1e-7,1.0/120.0,settings,report) ==
                kimia::MeshBallStepStatus::Unresolved);
  KIMIA_REQUIRE(body.position.z == 0.0 && body.linearVelocity.z == 0.0 &&
                ball.position.z == 1e-8 && ball.linearVelocity.z == -1.0 && report.impacts == 42U);
}

KIMIA_TEST(physics_mesh_impact_step_preserves_approaching_exact_contact_at_small_radii) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-1.0,0.0},{1.0,-1.0,0.0},{0.0,1.0,0.0}}}));
  for (const double radius : {0.1, 1e-6, 1e-7, 1e-8, 1e-11}) {
    kimia::RigidContactBody body, ball;
    body.inverseMass = 1.0; body.inverseInertia = {1.0,1.0,1.0};
    ball.position = {0.0,0.0,radius}; ball.linearVelocity = {0.0,0.0,-1.0};
    ball.inverseMass = 1.0; ball.inverseInertia = {1.0,1.0,1.0};
    kimia::MeshImpactStepResult result;
    KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,radius,1.0/120.0,0.5,0.0,result) ==
                  kimia::MeshImpactStepStatus::Impact);
    KIMIA_REQUIRE(result.consumedSeconds == 0.0 && ball.linearVelocity.z > -1.0);
  }
}

KIMIA_TEST(physics_mesh_closest_sphere_contact_normal_points_toward_tiny_nonzero_offsets) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-1.0,0.0},{1.0,-1.0,0.0},{0.0,1.0,0.0}}}));
  for (double z : {-2e-12, -1e-12, -5e-13, -1e-20, -1e-200, 1e-200, 1e-20, 5e-13, 1e-12, 2e-12}) {
    kimia::MeshSphereContact contact;
    KIMIA_REQUIRE(mesh.closestSphereContactAtPose({}, {0.0,0.0,z}, 3e-12, 0.0, contact) ==
                  kimia::MeshSweepStatus::Hit);
    KIMIA_REQUIRE(contact.point.x == 0.0 && contact.point.y == 0.0 && contact.point.z == 0.0);
    KIMIA_REQUIRE(contact.normal.x == 0.0 && contact.normal.y == 0.0 && contact.normal.z == (z < 0.0 ? -1.0 : 1.0));
  }
  kimia::MeshSphereContact zero;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose({}, {}, 3e-12, 0.0, zero) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(zero.normal.z == 1.0); // At exact coincidence use winding.
}

KIMIA_TEST(physics_mesh_closest_sphere_contact_small_normal_respects_winding_and_pose) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1.0,-1.0,0.0},{0.0,1.0,0.0},{1.0,-1.0,0.0}}}));
  kimia::MeshSphereContact contact;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose({}, {0.0,0.0,5e-13}, 1e-12, 0.0, contact) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(contact.normal.z == 1.0); // Opposite to the reversed winding.
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose({}, {}, 1e-12, 0.0, contact) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(contact.normal.z == -1.0); // Exact coincidence still uses winding.
  const kimia::TriangleMeshPose pose{{2.0,0.0,0.0}, {1.0,0.0,0.0,0.0}}; // half-turn around x
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose(pose, {2.0,0.0,-5e-13}, 1e-12, 0.0, contact) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(contact.point.x == 2.0 && contact.normal.z == -1.0);
}

KIMIA_TEST(physics_mesh_closest_sphere_contact_tiny_diagonal_vertex_normal_is_unit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,0.0,0.0},{1.0,0.0,0.0},{0.0,1.0,0.0}}}));
  kimia::MeshSphereContact contact;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose({}, {-1e-200,0.0,-1e-200}, 1e-12, 0.0, contact) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(contact.normal.x, -std::sqrt(0.5), 1e-15));
  KIMIA_REQUIRE(contact.normal.y == 0.0 && near(contact.normal.z, -std::sqrt(0.5), 1e-15));
  KIMIA_REQUIRE(near(std::hypot(contact.normal.x,contact.normal.y,contact.normal.z), 1.0, 1e-15));
}

KIMIA_TEST(physics_sphere_aabb_tiny_corner_gap_has_diagonal_normal_and_nonnegative_penetration) {
  const double p = 1.0 + 5e-13;
  const double gap = std::hypot(p-1.0,p-1.0);
  for (const double radius : {1e-13,1e-12,1e-7}) {
    for (const double sign : {-1.0,1.0}) {
      kimia::SphereAabbHit hit; hit.time = 42.0;
      const auto status = kimia::sweepSphereAabb({sign*p,sign*p,0},radius,{}, {},{1,1,1},{},hit);
      if (radius < gap) {
        KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Miss && hit.time == 42.0);
        continue;
      }
      KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Hit);
      KIMIA_REQUIRE(hit.time == 0.0 && near(hit.normal.x,sign*std::sqrt(0.5),1e-15) &&
                    near(hit.normal.y,sign*std::sqrt(0.5),1e-15) && hit.normal.z == 0.0);
      KIMIA_REQUIRE(near(hit.point.x,sign,1e-15) && near(hit.point.y,sign,1e-15));
      KIMIA_REQUIRE(hit.penetration >= 0.0 && near(hit.penetration,std::max(0.0,radius-gap),1e-20));
    }
  }
  kimia::SphereAabbHit inside;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({},0.25,{}, {},{1,1,1},{},inside) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(inside.normal.x == 1.0 && inside.penetration == 1.25);
}

KIMIA_TEST(physics_rotating_mesh_sphere_sweep_tiny_gap_normal_follows_geometry_not_velocity) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}));
  // Keep the nonzero signed normal test within the radius-scaled proximity margin.
  for (const double z : {-1.0000005e-13,1.0000005e-13}) for (const double velocity : {-1.0,1.0}) {
    kimia::SphereTriangleHit hit;
    KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0,0,1},0.01,{0,0,z},1e-13,
                                          {0,0,velocity*0.01},{},hit) == kimia::MeshSweepStatus::Hit);
    KIMIA_REQUIRE(hit.time == 0.0 && hit.normal.z == (z<0 ? -1.0 : 1.0));
  }
}

KIMIA_TEST(physics_rotating_mesh_sphere_impact_does_not_impulse_separating_tiny_sphere) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}));
  for (const double sign : {-1.0,1.0}) {
    kimia::RigidContactBody body,ball;
    body.inverseMass=1; body.inverseInertia={1,1,1}; body.angularVelocity={0,0,1};
    ball.position={0,0,sign*1.0000005e-13}; ball.inverseMass=1; ball.inverseInertia={1,1,1};
    ball.linearVelocity={0,0,sign};
    kimia::MeshImpactStepResult result; result.consumedSeconds=42;
    KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,1e-13,0.01,0.5,0,result) ==
                  kimia::MeshImpactStepStatus::UnresolvedContact);
    KIMIA_REQUIRE(body.linearVelocity.z == 0.0 && body.angularVelocity.z == 1.0 &&
                  ball.linearVelocity.z == sign && ball.position.z == sign*1.0000005e-13 && result.consumedSeconds == 42);
  }
}

KIMIA_TEST(physics_sphere_triangle_stationary_subnormal_squares_do_not_create_false_overlap) {
  const kimia::CollisionTriangle tri{{-1,-1,0},{1,-1,0},{0,1,0}};
  for (double sign : {-1.0,1.0}) {
    kimia::SphereTriangleHit hit; hit.time=42.0; hit.normal={9,8,7};
    KIMIA_REQUIRE(!kimia::sweepSphereTriangle({0,0,sign*2e-200},1e-200,{},tri,{},hit));
    KIMIA_REQUIRE(hit.time == 42.0 && hit.normal.x == 9.0);
    KIMIA_REQUIRE(kimia::sweepSphereTriangle({0,0,sign*0.5e-200},1e-200,{},tri,{},hit));
    KIMIA_REQUIRE(hit.time == 0.0 && hit.normal.z == sign);
  }
}

KIMIA_TEST(physics_sphere_triangle_tiny_nonzero_overlap_normal_follows_center_not_velocity) {
  const kimia::CollisionTriangle tri{{-1,-1,0},{1,-1,0},{0,1,0}};
  for (double sign : {-1.0,1.0}) for (double velocity : {-1.0,1.0}) {
    kimia::SphereTriangleHit hit;
    KIMIA_REQUIRE(kimia::sweepSphereTriangle({0,0,sign*1e-170},1e-160,{0,0,velocity},tri,{},hit));
    KIMIA_REQUIRE(hit.time == 0.0 && hit.normal.z == sign);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_pinch_resting_ball_advances_within_skin) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  for (const u32 passes : {1U,4U}) for (double overlap : {0.0,0.00002}) {
    kimia::RigidContactBody body,ball;
    body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
    ball.position={0,2,0}; ball.inverseMass=1; ball.inverseInertia={1,1,1};
    kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
    settings.supportPasses=passes;
    settings.obstacles.push_back({{-0.6+overlap,2,0},{0.5,0.5,0.5},0,0,true});
    settings.obstacles.push_back({{0.6-overlap,2,0},{0.5,0.5,0.5},0,0,true});
    kimia::MeshBallGroundReport report;
    for (int step=0;step<60;++step) {
      KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report) ==
                    kimia::MeshBallGroundStatus::Advanced);
      const double leftDepth=overlap-ball.position.x, rightDepth=overlap+ball.position.x;
      KIMIA_REQUIRE(leftDepth <= 0.000100001 && rightDepth <= 0.000100001);
      KIMIA_REQUIRE(ball.linearVelocity.x == 0.0 && ball.position.y == 2.0);
    }
  }
}

KIMIA_TEST(physics_mesh_ball_ground_pinch_incompatible_constraints_fail_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  for (int scenario : {0,1,2}) {
    kimia::RigidContactBody body,ball;
    body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
    ball.position={0,2,0}; ball.inverseMass=1; ball.inverseInertia={1,1,1};
    kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
    settings.supportPasses=4;
    const double overlap=scenario==0 ? 0.001 : scenario==1 ? 0.00005 : 0.0;
    if (scenario==2) settings.ground.maxCorrection=0.0;
    settings.obstacles.push_back({{-0.6+overlap,2,0},{0.5,0.5,0.5},0,0,true});
    settings.obstacles.push_back({{0.6-overlap,2,0},{0.5,0.5,0.5},0,0,true});
    kimia::MeshBallGroundReport report; report.meshSupports=42;
    KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report) ==
                  kimia::MeshBallGroundStatus::Unresolved);
    KIMIA_REQUIRE(ball.position.x==0.0 && ball.linearVelocity.x==0.0 && body.position.x==5.0 && report.meshSupports==42);
  }
}

KIMIA_TEST(physics_mesh_ball_ground_leaving_one_wall_still_sweeps_the_next) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  kimia::RigidContactBody body,ball;
  body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
  ball.position={0.100001,2,0}; ball.linearVelocity.x=120;
  ball.inverseMass=1; ball.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
  settings.ballRestitution=0; settings.ballFriction=0;
  settings.obstacles.push_back({{-0.5,2,0},{0.5,0.5,0.5},0,0,true});
  settings.obstacles.push_back({{1,2,0},{0.2,0.5,0.5},0,0,true});
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.ballObstacleImpacts>0 && ball.position.x<0.7001 && std::abs(ball.linearVelocity.x)<1e-8);
}

KIMIA_TEST(physics_mesh_ball_ground_sphere_can_slide_tangentially_past_obstacle) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  kimia::RigidContactBody body,ball;
  body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
  ball.position={0.100001,2,0}; ball.linearVelocity.y=60;
  ball.inverseMass=1; ball.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
  settings.ballFriction=0;
  settings.obstacles.push_back({{-0.5,2,0},{0.5,0.5,0.5},0,0,true});
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(near(ball.position.y,2.5,1e-10) && ball.position.x >= 0.1 &&
                near(ball.linearVelocity.y,60.0,1e-10) && report.ballObstacleImpacts == 0U);
}

KIMIA_TEST(physics_mesh_ball_ground_supported_contact_does_not_hide_repeated_impacts) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  kimia::RigidContactBody body,ball;
  body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
  ball.position={0.100001,2,0}; ball.linearVelocity.x=240;
  ball.inverseMass=1; ball.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
  settings.ballFriction=0; settings.ballRestitution=1;
  settings.obstacles.push_back({{-0.5,2,0},{0.5,0.5,0.5},1,0,true});
  settings.obstacles.push_back({{0.8,2,0},{0.2,0.5,0.5},1,0,true});
  kimia::MeshBallGroundReport report;
  KIMIA_REQUIRE(kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report) ==
                kimia::MeshBallGroundStatus::Advanced);
  KIMIA_REQUIRE(report.ballObstacleImpacts >= 2U && ball.position.x >= 0.0999 && ball.position.x <= 0.5001);
  KIMIA_REQUIRE(near(std::abs(ball.linearVelocity.x),240.0,1e-7));
}

KIMIA_TEST(physics_mesh_ball_ground_moving_obstacle_pushes_and_incompatible_pinch_is_atomic) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}}));
  for (int pinched : {0,1}) {
    kimia::RigidContactBody body,ball;
    body.position={5,2,0}; body.inverseMass=1; body.inverseInertia={1,1,1};
    ball.position={0.100001,2,0}; ball.inverseMass=1; ball.inverseInertia={1,1,1};
    kimia::MeshBallGroundSettings settings; settings.ground.gravity={}; settings.ground.substeps=1;
    settings.ballFriction=0; settings.ballRestitution=0;
    settings.obstacles.push_back({{-0.5,2,0},{0.5,0.5,0.5},0,0,true,{2,0,0}});
    if (pinched) settings.obstacles.push_back({{0.400001,2,0},{0.2,0.5,0.5},0,0,true});
    kimia::MeshBallGroundReport report; report.meshSupports=42;
    const auto status=kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,settings,report);
    if (pinched) {
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Unresolved);
      KIMIA_REQUIRE(ball.position.x == 0.100001 && ball.linearVelocity.x == 0.0 &&
                    body.position.x == 5.0 && report.meshSupports == 42U);
    } else {
      KIMIA_REQUIRE(status == kimia::MeshBallGroundStatus::Advanced);
      KIMIA_REQUIRE(report.ballObstacleImpacts > 0U && near(ball.linearVelocity.x,2.0,1e-9));
      KIMIA_REQUIRE(ball.position.x > 0.116 && ball.position.x < 0.117);
    }
  }
}

KIMIA_TEST(physics_mesh_ball_ground_final_mesh_dynamic_penetration_obeys_correction_limit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}));
  for (double limit : {0.00001,0.0001}) {
    kimia::RigidContactBody m,b;
    m.position={0,3,0};m.inverseMass=0.012922301710159;m.inverseInertia={1,1,1};m.linearVelocity.x=0.0943971698500509;
    b.position={1.10382019160308,3,0};b.inverseMass=0.0261331466069077;b.inverseInertia={1,1,1};b.linearVelocity.x=-0.0511536384294201;
    kimia::MeshDynamicBox box;box.body.position={0.499993319437385,3,0};box.body.inverseMass=5.25050362274715;
    box.body.linearVelocity.x=0.0389019027795062;box.halfExtents={.5,.5,.5};
    kimia::MeshBallGroundSettings settings;settings.ground.gravity={};settings.ground.substeps=1;settings.supportPasses=1;
    settings.ground.maxCorrection=limit;settings.obstacles.push_back({{-1.09721660155837,3,0},{.5,.5,.5},0,0,false});
    kimia::MeshBallGroundReport report;report.meshSupports=42;
    const auto status=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,settings,report,&box);
    if(limit==0.00001){
      KIMIA_REQUIRE(status==kimia::MeshBallGroundStatus::Unresolved);
      KIMIA_REQUIRE(m.position.x==0 && m.linearVelocity.x==0.0943971698500509 &&
                    b.position.x==1.10382019160308 && b.linearVelocity.x==-0.0511536384294201 &&
                    box.body.position.x==0.499993319437385 && box.body.linearVelocity.x==0.0389019027795062 &&
                    report.meshSupports==42);
    } else {
      KIMIA_REQUIRE(status==kimia::MeshBallGroundStatus::Advanced);
      kimia::MeshAabbHit hit;
      KIMIA_REQUIRE(mesh.sweepAabbAtPose({m.position,m.orientation},box.body.position,box.halfExtents,{}, {},hit)==
                    kimia::MeshSweepStatus::Hit);
      KIMIA_REQUIRE(hit.penetration>0.00001 && hit.penetration<0.0001);
    }
  }
}

KIMIA_TEST(physics_mesh_deepest_aabb_contact_checks_all_triangles_and_preserves_output) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}},{{0.1,-1,-1},{0.1,1,-1},{0.1,0,1}}}));
  kimia::MeshAabbHit first,deep;
  KIMIA_REQUIRE(mesh.sweepAabbAtPose({}, {0.5,0,0}, {0.5,0.5,0.5},{},{},first)==kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(first.penetration<1e-12);
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose({}, {0.5,0,0}, {0.5,0.5,0.5},deep)==kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(near(deep.penetration,0.1,1e-12) && near(deep.point.x,0.1,1e-12));
  deep.time=42; deep.penetration=77;
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose({}, {5,0,0}, {0.5,0.5,0.5},deep)==kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(deep.time==42 && deep.penetration==77);
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose({}, {}, {0,0.5,0.5},deep)==kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(deep.time==42 && deep.penetration==77);
}

KIMIA_TEST(physics_mesh_deepest_aabb_matches_exhaustive_triangle_query_across_axes_and_poses) {
  const std::vector<kimia::CollisionTriangle> triangles{
    {{0,-1,-1},{0,1,-1},{0,0,1}},{{0.1,-1,-1},{0.1,1,-1},{0.1,0,1}},
    {{3,-1,-1},{3,1,-1},{3,0,1}},{{-3,-1,-1},{-3,1,-1},{-3,0,1}}};
  kimia::TriangleCollisionMesh mesh;KIMIA_REQUIRE(mesh.build(triangles));
  for(const kimia::TriangleMeshPose pose : {kimia::TriangleMeshPose{},kimia::TriangleMeshPose{{2,3,4},{0,0,1,0}}}) {
    for(const Vec3 center : {Vec3{0.5,0,0},Vec3{0,10,0},Vec3{0,0,10},Vec3{-10,0,0},
                             Vec3{2,3,4},Vec3{1.9,3,4},Vec3{20,30,40}}) {
      kimia::MeshAabbHit expected;expected.time=42;expected.penetration=77;bool found=false;
      for(const auto& t:triangles){
        const kimia::CollisionTriangle world{pose.position+pose.rotation.rotate(t.a),pose.position+pose.rotation.rotate(t.b),pose.position+pose.rotation.rotate(t.c)};
        kimia::MeshAabbHit h;const auto s=kimia::sweepAabbTriangle(center,{0.5,0.5,0.5},{},world,{},h);
        KIMIA_REQUIRE(s!=kimia::MeshSweepStatus::Invalid);
        if(s==kimia::MeshSweepStatus::Hit&&(!found||h.penetration>expected.penetration)){expected=h;found=true;}
      }
      kimia::MeshAabbHit got;got.time=42;got.penetration=77;
      const auto status=mesh.deepestAabbContactAtPose(pose,center,{0.5,0.5,0.5},got);
      KIMIA_REQUIRE(status==(found?kimia::MeshSweepStatus::Hit:kimia::MeshSweepStatus::Miss));
      KIMIA_REQUIRE(got.time==expected.time && got.penetration==expected.penetration);
      if(found) KIMIA_REQUIRE(got.point.x==expected.point.x && got.point.y==expected.point.y && got.point.z==expected.point.z &&
                              got.normal.x==expected.normal.x && got.normal.y==expected.normal.y && got.normal.z==expected.normal.z);
    }
  }
}

KIMIA_TEST(physics_mesh_deepest_aabb_extreme_transforms_report_invalid_atomically) {
  kimia::TriangleCollisionMesh mesh;KIMIA_REQUIRE(mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}}}));
  kimia::MeshAabbHit hit;hit.time=42;hit.penetration=77;
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose({{1e17,1e17,1e17},{}},{1e17,1e17,1e17},{.5,.5,.5},hit)==
                kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time==42 && hit.penetration==77);
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose({{1e308,0,0},{}},{-1e308,0,0},{.5,.5,.5},hit)==
                kimia::MeshSweepStatus::Invalid);
  KIMIA_REQUIRE(hit.time==42 && hit.penetration==77);
}

KIMIA_TEST(physics_mesh_aabb_impact_rejects_small_scale_overlap_atomically) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  for (const double half : {1e-2, 1e-5, 1e-8}) {
    kimia::RigidContactBody body, box;
    box.position.x = -0.5*half; box.linearVelocity.x = 1.0; box.inverseMass = 1.0;
    kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0; result.point = {3.0,4.0,5.0};
    KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{half,half,half},1.0,0.0,0.0,result) ==
                  kimia::MeshImpactStepStatus::UnresolvedContact);
    KIMIA_REQUIRE(box.position.x == -0.5*half && box.linearVelocity.x == 1.0 && body.linearVelocity.x == 0.0);
    KIMIA_REQUIRE(result.consumedSeconds == 42.0 && result.point.x == 3.0 && result.point.y == 4.0);
  }
}

KIMIA_TEST(physics_mesh_aabb_impact_rejects_hidden_initial_penetration) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, box;
  box.inverseMass = 1.0; box.linearVelocity.x = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{0.1,0.1,0.1},1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(box.position.x == 0.0 && box.linearVelocity.x == -1.0 && body.linearVelocity.x == 0.0);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0);
}
KIMIA_TEST(physics_mesh_aabb_impact_small_shallow_contact_remains_a_single_event) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  const double half = 1e-8;
  for (const double depth : {0.0, half*0.5e-6, half*2.0e-6}) {
    kimia::RigidContactBody body, box;
    box.position.x = -half+depth; box.linearVelocity.x = 1.0; box.inverseMass = 1.0;
    kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
    const auto status = kimia::advanceMeshAabbImpact(mesh,body,box,{half,half,half},1.0,0.0,0.0,result);
    if (depth <= half*1e-6) {
      KIMIA_REQUIRE(status == kimia::MeshImpactStepStatus::Impact);
      KIMIA_REQUIRE(result.consumedSeconds == 0.0 && box.linearVelocity.x == 0.0);
    } else {
      KIMIA_REQUIRE(status == kimia::MeshImpactStepStatus::UnresolvedContact);
      KIMIA_REQUIRE(result.consumedSeconds == 42.0 && box.linearVelocity.x == 1.0);
    }
  }
}

KIMIA_TEST(physics_mesh_aabb_impact_rotating_mesh_rejects_hidden_overlap) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, box;
  body.angularVelocity.x = 0.1;
  box.inverseMass = 1.0; box.linearVelocity.x = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshAabbImpact(mesh,body,box,{0.1,0.1,0.1},1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(box.position.x == 0.0 && box.linearVelocity.x == -1.0 && body.angularVelocity.x == 0.1);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0);
}

KIMIA_TEST(physics_mesh_sphere_impact_rejects_hidden_initial_overlap) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  ball.inverseMass = 1.0; ball.linearVelocity.x = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0; result.point = {3.0,4.0,5.0};
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,0.1,1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(ball.position.x == 0.0 && ball.linearVelocity.x == -1.0 && body.linearVelocity.x == 0.0);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0 && result.point.x == 3.0 && result.point.y == 4.0);
}

KIMIA_TEST(physics_mesh_sphere_impact_rotating_mesh_rejects_hidden_initial_overlap) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.angularVelocity.x = 0.1; ball.inverseMass = 1.0; ball.linearVelocity.x = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,0.1,1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(ball.position.x == 0.0 && ball.linearVelocity.x == -1.0 && body.angularVelocity.x == 0.1);
  KIMIA_REQUIRE(result.consumedSeconds == 42.0);
}

KIMIA_TEST(physics_mesh_ball_simulation_keeps_hidden_overlap_atomic) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  ball.inverseMass = 1.0; ball.linearVelocity.x = -1.0;
  kimia::MeshBallSettings settings; settings.gravity = {};
  kimia::MeshBallStepReport report; report.impacts = 42U;
  KIMIA_REQUIRE(kimia::advanceMeshBall(mesh,body,ball,0.1,1.0/120.0,settings,report) ==
                kimia::MeshBallStepStatus::Unresolved);
  KIMIA_REQUIRE(ball.position.x == 0.0 && ball.linearVelocity.x == -1.0 && report.impacts == 42U);
}
KIMIA_TEST(physics_mesh_sphere_impact_hidden_overlap_at_transformed_pose) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-0.1,-1.0,-1.0},{-0.1,1.0,-1.0},{-0.1,0.0,1.0}},
                            {{0.02,-1.0,-1.0},{0.02,1.0,-1.0},{0.02,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.position = {2.0,3.0,4.0}; body.orientation = kimia::Quat::fromAxisAngle({0.0,0.0,1.0},kimia::kPi/2.0);
  ball.position = body.position; ball.inverseMass = 1.0; ball.linearVelocity.y = -1.0;
  kimia::MeshImpactStepResult result; result.consumedSeconds = 42.0;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,0.1,1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::UnresolvedContact);
  KIMIA_REQUIRE(ball.position.y == 3.0 && ball.linearVelocity.y == -1.0 && result.consumedSeconds == 42.0);
}

KIMIA_TEST(physics_mesh_sphere_impact_preserves_rotating_near_contact) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0.0,-1.0,-1.0},{0.0,1.0,-1.0},{0.0,0.0,1.0}}}));
  kimia::RigidContactBody body, ball;
  body.angularVelocity.x = 0.1; ball.position.x = -0.10000005; ball.linearVelocity.x = 1.0; ball.inverseMass = 1.0;
  kimia::MeshSphereContact closest;
  KIMIA_REQUIRE(mesh.closestSphereContactAtPose({},ball.position,0.1,0.0,closest) == kimia::MeshSweepStatus::Miss);
  kimia::MeshImpactStepResult result;
  KIMIA_REQUIRE(kimia::advanceMeshSphereImpact(mesh,body,ball,0.1,1.0,0.0,0.0,result) ==
                kimia::MeshImpactStepStatus::Impact);
  KIMIA_REQUIRE(result.consumedSeconds == 0.0 && ball.linearVelocity.x == 0.0);
}

KIMIA_TEST(physics_rotating_sphere_tiny_separated_no_premature_zero_time_hit) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}}}));
  for (const double radius : {1e-8,1e-10}) for (const double speed : {0.0,radius}) {
    kimia::SphereTriangleHit hit; hit.time = 42.0;
    const auto status = mesh.sweepSphereRotating({}, {1,0,0},0.1,{-3*radius,0,0},radius,{speed,0,0},{},hit);
    // The conservative speed bound can run out of iterations; this must not
    // turn a sphere still two radii from the surface into a zero-time hit.
    KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Miss || status == kimia::MeshSweepStatus::Indeterminate);
    KIMIA_REQUIRE(hit.time == 42.0);
    kimia::RigidContactBody body,ball; body.angularVelocity.x=0.1; ball.inverseMass=1.0;
    ball.position.x=-3*radius; ball.linearVelocity.x=speed;
    kimia::MeshImpactStepResult result; result.consumedSeconds=42.0;
    const auto step = kimia::advanceMeshSphereImpact(mesh,body,ball,radius,1.0,0.0,0.0,result);
    KIMIA_REQUIRE(step == kimia::MeshImpactStepStatus::Indeterminate || step == kimia::MeshImpactStepStatus::Advanced);
    if (step == kimia::MeshImpactStepStatus::Indeterminate)
      KIMIA_REQUIRE(ball.position.x == -3*radius && ball.linearVelocity.x == speed && result.consumedSeconds == 42.0);
  }
}
KIMIA_TEST(physics_rotating_sphere_sweep_actual_rotation_against_analytic_plane) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-3,-3},{0,3,-3},{0,0,3}}}));
  for (const double radius : {0.01,0.05,0.1}) {
    kimia::SphereTriangleHit hit;
    const auto status=mesh.sweepSphereRotating({}, {0,0,1},kimia::kPi/2.0,{1,0,0},radius,{},{},hit);
    KIMIA_REQUIRE(status == kimia::MeshSweepStatus::Hit);
    const double expected=std::acos(radius)/(kimia::kPi/2.0);
    KIMIA_REQUIRE(hit.time <= expected+1e-9 && expected-hit.time < 1e-6);
  }
  kimia::SphereTriangleHit hit; hit.time=42.0;
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0,0,1},kimia::kPi/2.0,{1,0,0},0.01,{},{},hit,1U) ==
                kimia::MeshSweepStatus::Indeterminate);
  KIMIA_REQUIRE(hit.time == 42.0);
}

KIMIA_TEST(physics_rotating_sphere_axis_motion_no_longer_stalls) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{-2,-2,0},{2,-2,0},{0,2,0}}}));
  for (const double radius : {1e-8,1e-6,1e-3}) {
    kimia::SphereTriangleHit hit; hit.time = 42.0;
    const auto miss=mesh.sweepSphereRotating({}, {0,0,1},0.1,{0,0,3*radius},radius,{},{},hit);
    KIMIA_REQUIRE(miss == kimia::MeshSweepStatus::Miss && hit.time == 42.0);
    const auto impact=mesh.sweepSphereRotating({}, {0,0,1},0.1,{0,0,3*radius},radius,{0,0,-4*radius},{},hit);
    KIMIA_REQUIRE(impact == kimia::MeshSweepStatus::Hit);
    KIMIA_REQUIRE(hit.time <= 0.5 && hit.time > 0.49999 && hit.normal.z > 0.999999);
  }
}

KIMIA_TEST(physics_rotating_sphere_center_bound_preserves_rotation_impact) {
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build({{{0,-3,-3},{0,3,-3},{0,0,3}}}));
  kimia::SphereTriangleHit hit;
  const double radius=0.0001;
  KIMIA_REQUIRE(mesh.sweepSphereRotating({}, {0,0,1},kimia::kPi/2,{1,0,0},radius,{},{},hit) ==
                kimia::MeshSweepStatus::Hit);
  const double t=std::acos(radius)/(kimia::kPi/2);
  KIMIA_REQUIRE(hit.time <= t+1e-9 && t-hit.time < 1e-6);
}

KIMIA_TEST(physics_sphere_aabb_small_scale_separation_and_face_sweep) {
  for (const double radius : {1e-3,1e-8,1e-10}) {
    const Vec3 half{radius,radius,radius};
    kimia::SphereAabbHit hit; hit.time=42.0; hit.normal={4,5,6};
    KIMIA_REQUIRE(kimia::sweepSphereAabb({4*radius,0,0},radius,{}, {},half,{},hit) == kimia::MeshSweepStatus::Miss);
    KIMIA_REQUIRE(hit.time==42.0 && hit.normal.x==4);
    KIMIA_REQUIRE(kimia::sweepSphereAabb({4*radius,0,0},radius,{-radius,0,0}, {},half,{},hit) == kimia::MeshSweepStatus::Miss);
    KIMIA_REQUIRE(hit.time==42.0);
    KIMIA_REQUIRE(kimia::sweepSphereAabb({4*radius,0,0},radius,{-4*radius,0,0}, {},half,{},hit) == kimia::MeshSweepStatus::Hit);
    KIMIA_REQUIRE(hit.time > 0.49999 && hit.time <= 0.500000001 && hit.normal.x==1.0);
  }
}

KIMIA_TEST(physics_sphere_aabb_small_edge_corner_distance_and_outputs) {
  const double r=1e-8; const Vec3 half{r,r,r};
  kimia::SphereAabbHit hit;hit.time=42.0;
  KIMIA_REQUIRE(kimia::sweepSphereAabb({2*r,2*r,0},r,{}, {},half,{},hit)==kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(hit.time==42.0);
  KIMIA_REQUIRE(kimia::sweepSphereAabb({2*r,2*r,2*r},r,{}, {},half,{},hit)==kimia::MeshSweepStatus::Miss);
  KIMIA_REQUIRE(hit.time==42.0);
  KIMIA_REQUIRE(kimia::sweepSphereAabb({1.5*r,1.5*r,0},r,{}, {},half,{},hit)==kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time==0.0 && near(hit.normal.x,std::sqrt(0.5),1e-12) && hit.penetration>0.0);
}

KIMIA_TEST(physics_sphere_aabb_reaches_accepted_endpoint_margin) {
  const double radius=0.1, tolerance=1e-7, start=1.0+radius+2.0*tolerance;
  for (const double factor : {1.00000025,1.0000005,1.00000075,1.000002}) {
    const double delta=-(2.0-factor)*tolerance;
    kimia::SphereAabbHit hit;hit.time=42.0;
    const auto status=kimia::sweepSphereAabb({start,0,0},radius,{delta,0,0},{},{1,1,1},{},hit);
    if (factor<1.000001) {
      KIMIA_REQUIRE(status==kimia::MeshSweepStatus::Hit && hit.time==1.0);
    } else {
      KIMIA_REQUIRE(status==kimia::MeshSweepStatus::Miss && hit.time==42.0);
    }
  }
}

KIMIA_TEST(physics_mesh_aabb_queries_match_exhaustive_triangle_scan_randomized) {
  // Cross-check the BVH paths of sweepAabbAtPose and deepestAabbContactAtPose
  // against a brute-force loop over the same triangles via the public
  // per-triangle sweepAabbTriangle, replicating the ascending-index tie-break.
  std::vector<kimia::CollisionTriangle> triangles;
  unsigned int state = 771231U;
  const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
  // A deterministic 5x5 quad grid (50 triangles) around the origin.
  for (int z = 0; z < 5; ++z) {
    for (int x = 0; x < 5; ++x) {
      const Vec3 a{static_cast<f64>(x) - 2.5, 0.0, static_cast<f64>(z) - 2.5};
      const Vec3 b{a.x + 1.0, 0.0, a.z};
      const Vec3 c{a.x + 1.0, 0.0, a.z + 1.0};
      const Vec3 d{a.x, 0.0, a.z + 1.0};
      const f64 liftA = 0.15 * random(), liftB = 0.15 * random();
      const f64 liftC = 0.15 * random(), liftD = 0.15 * random();
      triangles.push_back(kimia::CollisionTriangle{Vec3{a.x, a.y + liftA, a.z}, Vec3{b.x, b.y + liftB, b.z}, Vec3{c.x, c.y + liftC, c.z}});
      triangles.push_back(kimia::CollisionTriangle{Vec3{a.x, a.y + liftA, a.z}, Vec3{c.x, c.y + liftC, c.z}, Vec3{d.x, d.y + liftD, d.z}});
    }
  }
  kimia::TriangleCollisionMesh mesh;
  std::string error;
  KIMIA_REQUIRE(mesh.build(triangles));

  for (int trial = 0; trial < 400; ++trial) {
    const Vec3 center{random() * 4.0 - 2.0, random() * 3.0 - 1.5, random() * 4.0 - 2.0};
    const Vec3 half{0.05 + random() * 0.6, 0.05 + random() * 0.6, 0.05 + random() * 0.6};
    const Vec3 boxDelta{random() * 2.0 - 1.0, random() * 2.0 - 1.0, random() * 2.0 - 1.0};
    const Vec3 meshDelta{random() - 0.5, random() - 0.5, random() - 0.5};
    kimia::TriangleMeshPose pose;
    pose.position = Vec3{random() * 1.2 - 0.6, random() * 1.2 - 0.6, random() * 1.2 - 0.6};
    const f64 angle = (random() - 0.5) * 1.2;
    const Vec3 axisRaw{random() - 0.5, random() - 0.5, random() - 0.5};
    const f64 axisLen = std::hypot(axisRaw.x, axisRaw.y, axisRaw.z) + 1e-9;
    const Vec3 axis{axisRaw.x / axisLen, axisRaw.y / axisLen, axisRaw.z / axisLen};
    pose.rotation = kimia::Quat::fromAxisAngle(axis, angle);

    // Brute force reference: same transform and per-triangle query, with the
    // same ascending-index tie-break the mesh queries use.
    kimia::Quat rotation = pose.rotation;
    // Same length computation as the engine's normalizedRotation so the
    // reference rotation is bit-identical to the mesh queries'.
    const f64 quatLen = std::hypot(std::hypot(rotation.x, rotation.y),
                                   std::hypot(rotation.z, rotation.w));
    KIMIA_REQUIRE(quatLen > 0.0);
    rotation = kimia::Quat{rotation.x / quatLen, rotation.y / quatLen,
                           rotation.z / quatLen, rotation.w / quatLen};
    kimia::MeshAabbHit refSweep;
    bool foundSweep = false;
    usize bestSweepIndex = 0;
    kimia::MeshAabbHit refDeepest;
    bool foundDeepest = false;
    usize bestDeepestIndex = 0;
    for (usize i = 0; i < triangles.size(); ++i) {
      const kimia::CollisionTriangle& tri = triangles[i];
      const kimia::CollisionTriangle world{pose.position + rotation.rotate(tri.a),
                                           pose.position + rotation.rotate(tri.b),
                                           pose.position + rotation.rotate(tri.c)};
      kimia::MeshAabbHit candidate;
      const auto status = kimia::sweepAabbTriangle(center, half, boxDelta, world, meshDelta, candidate);
      KIMIA_REQUIRE(status != kimia::MeshSweepStatus::Invalid);
      if (status == kimia::MeshSweepStatus::Hit &&
          (!foundSweep || candidate.time < refSweep.time ||
           (candidate.time == refSweep.time && i < bestSweepIndex))) {
        refSweep = candidate;
        foundSweep = true;
        bestSweepIndex = i;
      }
      kimia::MeshAabbHit deep;
      const auto deepStatus = kimia::sweepAabbTriangle(center, half, {}, world, {}, deep);
      KIMIA_REQUIRE(deepStatus != kimia::MeshSweepStatus::Invalid);
      if (deepStatus == kimia::MeshSweepStatus::Hit &&
          (!foundDeepest || deep.penetration > refDeepest.penetration ||
           (deep.penetration == refDeepest.penetration && i < bestDeepestIndex))) {
        refDeepest = deep;
        foundDeepest = true;
        bestDeepestIndex = i;
      }
    }

    kimia::MeshAabbHit sweepHit;
    sweepHit.time = 42.0;
    const auto sweepStatus = mesh.sweepAabbAtPose(pose, center, half, boxDelta, meshDelta, sweepHit);
    KIMIA_REQUIRE(sweepStatus != kimia::MeshSweepStatus::Invalid);
    KIMIA_REQUIRE((sweepStatus == kimia::MeshSweepStatus::Hit) == foundSweep);
    if (foundSweep) {
      KIMIA_REQUIRE(sweepHit.time == refSweep.time);
      KIMIA_REQUIRE(sweepHit.point.x == refSweep.point.x && sweepHit.point.y == refSweep.point.y &&
                    sweepHit.point.z == refSweep.point.z);
      KIMIA_REQUIRE(sweepHit.normal.x == refSweep.normal.x && sweepHit.normal.y == refSweep.normal.y &&
                    sweepHit.normal.z == refSweep.normal.z);
    } else {
      KIMIA_REQUIRE(sweepHit.time == 42.0);  // untouched on miss
    }

    kimia::MeshAabbHit deepHit;
    deepHit.penetration = -7.0;
    const auto deepStatusOut = mesh.deepestAabbContactAtPose(pose, center, half, deepHit);
    KIMIA_REQUIRE(deepStatusOut != kimia::MeshSweepStatus::Invalid);
    KIMIA_REQUIRE((deepStatusOut == kimia::MeshSweepStatus::Hit) == foundDeepest);
    if (foundDeepest) {
      KIMIA_REQUIRE(deepHit.penetration == refDeepest.penetration);
      KIMIA_REQUIRE(deepHit.normal.x == refDeepest.normal.x && deepHit.normal.y == refDeepest.normal.y &&
                    deepHit.normal.z == refDeepest.normal.z);
    } else {
      KIMIA_REQUIRE(deepHit.penetration == -7.0);
    }
  }
}

KIMIA_TEST(physics_mesh_aabb_queries_are_deterministic_and_ordered) {
  // Two parallel triangles at different depths: the earliest sweep event and
  // the deepest contact must be selected, and repeated runs are bit-exact.
  std::vector<kimia::CollisionTriangle> triangles = {
      kimia::CollisionTriangle{Vec3{-1.0, 1.0, -1.0}, Vec3{1.0, 1.0, -1.0}, Vec3{0.0, 1.0, 1.0}},
      kimia::CollisionTriangle{Vec3{-1.0, 0.0, -1.0}, Vec3{1.0, 0.0, -1.0}, Vec3{0.0, 0.0, 1.0}},
  };
  kimia::TriangleCollisionMesh mesh;
  KIMIA_REQUIRE(mesh.build(triangles));
  kimia::TriangleMeshPose pose;

  // A box below the triangles moving up: it reaches y=0 first.
  const Vec3 center{0.0, -1.0, 0.0};
  const Vec3 half{0.1, 0.1, 0.1};
  const Vec3 delta{0.0, 3.0, 0.0};
  kimia::MeshAabbHit hit;
  KIMIA_REQUIRE(mesh.sweepAabbAtPose(pose, center, half, delta, {}, hit) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hit.time < 0.5);  // hits the y=0 triangle first, not y=1
  kimia::MeshAabbHit hitAgain;
  KIMIA_REQUIRE(mesh.sweepAabbAtPose(pose, center, half, delta, {}, hitAgain) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(hitAgain.time == hit.time && hitAgain.point.y == hit.point.y &&
                hitAgain.normal.x == hit.normal.x);

  // A box overlapping both: the deepest contact is with the lower triangle.
  kimia::MeshAabbHit deep;
  KIMIA_REQUIRE(mesh.deepestAabbContactAtPose(pose, Vec3{0.0, 0.5, 0.0}, Vec3{0.2, 0.6, 0.2}, deep) ==
                kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE(std::abs(deep.normal.y) > 0.9);
}

