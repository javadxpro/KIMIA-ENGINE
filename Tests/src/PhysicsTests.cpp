#include <kimia/Physics.h>
#include <kimia/MathUtils.h>
#include <kimia/Vec.h>
#include <kimia_test.h>

#include <cmath>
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

KIMIA_TEST(physics_character_still_ignores_tilted_planes) {
  // Documented limitation (see StaticPlane): walking up a slope needs a slope
  // walk. A character dropped over a tilted plane must behave as if the plane
  // were not there for it - no silent half-support that would ship as a bug.
  PhysicsWorld world;
  world.addSlope(Vec3{std::sin(kimia::kPi / 6.0), std::cos(kimia::kPi / 6.0), 0.0}, 0.0);
  world.resetCharacter(Vec3{0.0, 3.0, 0.0});
  // Characters are driven by moveCharacter(), not by step(): a still character
  // still has to be moved, which is what the game loop does every frame.
  for (u32 i = 0; i < 240; ++i) world.moveCharacter(kDt, Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(world.character() != nullptr);
  KIMIA_REQUIRE(world.character()->position.y < 0.0);  // fell past the slope
  KIMIA_REQUIRE(!world.character()->onGround);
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
