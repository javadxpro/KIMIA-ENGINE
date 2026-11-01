// A KIMIA game for the web profile: real physics, real renderer, no JS on the
// game side. This file is the whole program — everything the page does is call
// the six exported functions below.
//
// The scene is roadmap step 1.0 made visible: a hill at a chosen angle, a ball
// released on it, and crates stacked along the fall line. One frame therefore
// shows whether the sloped-ground contact model behaves the same in a browser as
// it does in the C++ tests — which is the claim the whole web profile rests on.
//
// Built by Tools/kwg_wasm.sh (Emscripten, or the wasm32-wasi fallback when the
// Emscripten SDK cannot be fetched) and bundled by kimia_kwg bundle.
#include <kimia/GraphicsTypes.h>
#include <kimia/Image.h>
#include <kimia/MathUtils.h>
#include <kimia/Mat4.h>
#include <kimia/Physics.h>
#include <kimia/Renderer.h>
#include <kimia/Vec.h>

#include <cmath>
#include <vector>

namespace {

using namespace kimia;

// The ABI the generated page speaks. KwgBundle.h is the list it checks; these are
// the implementations. `kwg_frame` answers with a byte OFFSET into linear memory,
// and 0 is a legal offset — the page must not treat it as "nothing to draw".
constexpr i32 kEventKeyDown = 1;
constexpr i32 kEventPointerDown = 3;
constexpr i32 kEventWheel = 6;

// The engine rasteriser owns an RGB8 image; the canvas wants RGBA32. The
// expansion happens here rather than in JS so the page memcpy's one buffer and
// never touches a pixel — and so a slow phone is not paying a per-pixel JS loop.
Image gRgb;
std::vector<u8> gRgba;

MeshData gFairwayEven;
MeshData gFairwayOdd;
MeshData gBallMesh;
MeshData gCrateMesh;
PhysicsWorld* gWorld = nullptr;
u32 gBallId = 0;
std::vector<u32> gCrateIds;
f64 gSlopeDegrees = 14.0;
Vec3 gSlopeNormal{0.0, 1.0, 0.0};
f64 gCameraAngle = 0.0;
bool gReady = false;

Mat4 scaled(const Vec3& s) {
  Mat4 m{};
  m.at(0, 0) = s.x;
  m.at(1, 1) = s.y;
  m.at(2, 2) = s.z;
  return m;
}

void appendQuad(MeshData& mesh, const Vec3& origin, const Vec3& edgeA, const Vec3& edgeB) {
  const Vec3 normal = cross(edgeA, edgeB).normalized();
  const u32 base = static_cast<u32>(mesh.positions.size());
  mesh.positions.insert(mesh.positions.end(), {origin, origin + edgeA, origin + edgeA + edgeB, origin + edgeB});
  for (int i = 0; i < 4; ++i) mesh.normals.push_back(normal);
  mesh.uvs.insert(mesh.uvs.end(), {Vec2{0.0, 0.0}, Vec2{1.0, 0.0}, Vec2{1.0, 1.0}, Vec2{0.0, 1.0}});
  mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

MeshData makeBox() {
  MeshData mesh;
  const f64 h = 0.5;
  const Vec3 corners[8] = {{-h, -h, -h}, {h, -h, -h}, {h, h, -h}, {-h, h, -h},
                           {-h, -h, h},  {h, -h, h},  {h, h, h},  {-h, h, h}};
  const u32 faces[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                           {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5}};
  for (const auto& face : faces) {
    const Vec3& a = corners[face[0]];
    const Vec3& b = corners[face[1]];
    const Vec3& c = corners[face[2]];
    const Vec3& d = corners[face[3]];
    const Vec3 n = cross(b - a, c - a).normalized();
    const u32 base = static_cast<u32>(mesh.positions.size());
    mesh.positions.insert(mesh.positions.end(), {a, b, c, d});
    for (int i = 0; i < 4; ++i) mesh.normals.push_back(n);
    mesh.uvs.insert(mesh.uvs.end(), {Vec2{0.0, 0.0}, Vec2{1.0, 0.0}, Vec2{1.0, 1.0}, Vec2{0.0, 1.0}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
  }
  return mesh;
}

// Enough triangles to read as a ball, few enough for a CPU rasteriser at 60 Hz.
MeshData makeSphere(int rings, int segments) {
  MeshData mesh;
  for (int r = 0; r <= rings; ++r) {
    const f64 v = static_cast<f64>(r) / static_cast<f64>(rings);
    const f64 phi = v * kPi;
    for (int s = 0; s <= segments; ++s) {
      const f64 u = static_cast<f64>(s) / static_cast<f64>(segments);
      const f64 theta = u * kTwoPi;
      const Vec3 n{std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta)};
      mesh.positions.push_back(n);
      mesh.normals.push_back(n);
      mesh.uvs.push_back({u, v});
    }
  }
  for (int r = 0; r < rings; ++r) {
    for (int s = 0; s < segments; ++s) {
      const u32 a = static_cast<u32>(r * (segments + 1) + s);
      const u32 b = a + static_cast<u32>(segments) + 1U;
      mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, b, b + 1, a + 1});
    }
  }
  return mesh;
}

// One builder for both a cold start and a slope change, so the two can never
// drift apart. The engine has no "re-tilt a plane" call, and inventing one for a
// demo would be engine drift; rebuilding the world is the honest answer until
// step 1.0's heightfield makes the ground editable in place.
void buildWorld() {
  const f64 rad = gSlopeDegrees * kPi / 180.0;
  gSlopeNormal = Vec3{std::sin(rad), std::cos(rad), 0.0};
  const Vec3 downSlope{std::cos(rad), -std::sin(rad), 0.0};
  const Vec3 across{0.0, 0.0, 1.0};

  gFairwayEven.positions.clear(); gFairwayEven.normals.clear(); gFairwayEven.uvs.clear();
  gFairwayEven.indices.clear();
  gFairwayOdd.positions.clear(); gFairwayOdd.normals.clear(); gFairwayOdd.uvs.clear();
  gFairwayOdd.indices.clear();
  // Alternating bands, the trick a golf map uses to make a slope legible: two
  // meshes, so the stripe costs no shader and no texture.
  constexpr int kBands = 12;
  constexpr f64 kSpan = 28.0;
  const f64 band = kSpan / kBands;
  const Vec3 corner = (downSlope + across) * (kSpan * -0.5);
  for (int i = 0; i < kBands; ++i) {
    MeshData& target = (i % 2) == 0 ? gFairwayEven : gFairwayOdd;
    appendQuad(target, corner + downSlope * (band * static_cast<f64>(i)), across * kSpan, downSlope * band);
  }

  delete gWorld;
  gWorld = new PhysicsWorld();
  gWorld->addSlope(gSlopeNormal, 0.0);

  SphereBody ball;
  ball.radius = 0.45;
  ball.restitution = 0.45;
  ball.friction = 0.08;
  ball.rollingFriction = 0.02;
  ball.position = gSlopeNormal * 1.4 + Vec3{0.0, 0.0, -6.0};
  gBallId = gWorld->addSphere(ball);

  gCrateIds.clear();
  for (int i = 0; i < 4; ++i) {
    DynamicBox box;
    box.halfExtents = Vec3{0.55, 0.55, 0.55};
    box.position = gSlopeNormal * 0.7 + Vec3{4.0 + static_cast<f64>(i) * 1.8, 0.0, 0.0};
    box.friction = 0.45;  // enough that the stack holds on a 14 degree hill
    box.rollingFriction = 0.02;
    gCrateIds.push_back(gWorld->addDynamicBox(box));
  }
  gReady = true;
}

}  // namespace

extern "C" {

// Non-zero when the module is usable. This is the ONLY failure the page reads:
// a frame pointer of 0 is a valid answer, so a half-built scene has to surface
// here or the page paints nothing and nobody knows why.
int kwg_init(int width, int height) {
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return 0;
  gRgb.width = width;
  gRgb.height = height;
  gRgb.channels = 3;
  gRgb.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) * 3U, 0U);
  gRgba.assign(static_cast<usize>(width) * static_cast<usize>(height) * 4U, 255U);
  gBallMesh = makeSphere(16, 24);
  gCrateMesh = makeBox();
  buildWorld();
  return gReady ? 1 : 0;
}

int kwg_frame_width() { return gRgb.width; }
int kwg_frame_height() { return gRgb.height; }
int kwg_frame_bytes() { return static_cast<int>(gRgba.size()); }
double kwg_slope_degrees() { return gSlopeDegrees; }

void kwg_step(int steps) {
  if (gWorld == nullptr) return;
  for (int i = 0; i < steps; ++i) gWorld->step();
}

void kwg_reset() {
  if (gWorld == nullptr) return;
  if (SphereBody* ball = gWorld->sphere(gBallId)) {
    ball->position = gSlopeNormal * 1.4 + Vec3{0.0, 0.0, -6.0};
    ball->velocity = Vec3{0.0, 0.0, 0.0};
    ball->spin = Vec3{0.0, 0.0, 0.0};
  }
  buildWorld();
}

// Input arrives as raw numbers and means what this file says it means, not what
// the page decided. That is the line the web profile holds: the page forwards,
// the engine interprets.
void kwg_event(int kind, int a, int b, int c) {
  if (gWorld == nullptr) return;
  if (kind == kEventKeyDown) {
    if (a == 82) {  // R
      kwg_reset();
      return;
    }
    if (a == 37) {  // left
      gCameraAngle -= 0.18;
      return;
    }
    if (a == 39) {  // right
      gCameraAngle += 0.18;
      return;
    }
    if (a == 38 || a == 32) {  // up or space: kick downhill
      const f64 rad = gSlopeDegrees * kPi / 180.0;
      if (SphereBody* ball = gWorld->sphere(gBallId)) {
        ball->velocity = ball->velocity + Vec3{std::cos(rad), -std::sin(rad), 0.0} * 6.0;
      }
      return;
    }
    return;
  }
  if (kind == kEventWheel) {
    // Wheel changes the hill itself, so the acceptance number from step 1.0
    // (a 15 degree slope holds a ball when friction wins) can be found by hand.
    double degrees = gSlopeDegrees + (a > 0 ? 2.0 : -2.0);
    if (degrees < -60.0) degrees = -60.0;
    if (degrees > 60.0) degrees = 60.0;
    gSlopeDegrees = degrees;
    buildWorld();
    return;
  }
  if (kind == kEventPointerDown) {
    // The buffer-space coordinates the page measured, used as a kick direction:
    // x pushes along the fall line, y lifts. Nothing about the ball was decided
    // in JS to make this work.
    const f64 rad = gSlopeDegrees * kPi / 180.0;
    if (SphereBody* ball = gWorld->sphere(gBallId)) {
      const f64 nx = static_cast<f64>(b) / static_cast<f64>(gRgb.width > 0 ? gRgb.width : 1);
      const f64 ny = static_cast<f64>(c) / static_cast<f64>(gRgb.height > 0 ? gRgb.height : 1);
      ball->velocity = ball->velocity + Vec3{std::cos(rad), -std::sin(rad), 0.0} * (2.0 + 8.0 * nx) +
                       Vec3{0.0, 1.0, 0.0} * (8.0 * (1.0 - ny));
    }
  }
}

// Draws one frame with the engine's CPU rasteriser and answers with the offset of
// the RGBA8 buffer. Returns 0 (a real offset) when everything is fine.
int kwg_frame() {
  if (!gReady || gRgb.width <= 0 || gRgb.height <= 0) return 0;

  RenderScene scene;
  const f64 dist = 16.0;
  const Vec3 eye{std::cos(gCameraAngle) * dist - 5.0, 6.0, std::sin(gCameraAngle) * dist - 5.0};
  const SphereBody* focus = gWorld != nullptr ? gWorld->sphere(gBallId) : nullptr;
  const Vec3 target = focus != nullptr ? focus->position + Vec3{-1.5, 0.4, 0.0} : Vec3{1.5, 0.3, 0.0};
  scene.view = Mat4::lookAt(eye, target, Vec3{0.0, 1.0, 0.0});
  scene.projection = Mat4::perspective(48.0 * kPi / 180.0, static_cast<f64>(gRgb.width) / static_cast<f64>(gRgb.height),
                                       0.1, 200.0);
  scene.cameraPosition = eye;
  scene.lightDirection = Vec3{0.35, -0.85, 0.4}.normalized();
  scene.ambient = 0.32;
  scene.fogColor = Vec3{0.62, 0.72, 0.82};
  scene.fogDensity = 0.011;

  for (int stripe = 0; stripe < 2; ++stripe) {
    RenderObject ground;
    ground.mesh = stripe == 0 ? &gFairwayEven : &gFairwayOdd;
    ground.color = stripe == 0 ? Vec3{0.28, 0.54, 0.26} : Vec3{0.36, 0.63, 0.33};
    ground.roughness = 0.85;
    scene.objects.push_back(ground);
  }
  if (const SphereBody* ball = gWorld->sphere(gBallId)) {
    RenderObject o;
    o.mesh = &gBallMesh;
    o.model = Mat4::translation(ball->position) * scaled(Vec3{ball->radius, ball->radius, ball->radius});
    o.color = Vec3{0.95, 0.72, 0.13};
    o.roughness = 0.35;
    scene.objects.push_back(o);
  }
  for (u32 id : gCrateIds) {
    const DynamicBox* box = gWorld->dynamicBox(id);
    if (box == nullptr) continue;
    RenderObject o;
    o.mesh = &gCrateMesh;
    o.model = Mat4::translation(box->position) * scaled(box->halfExtents * 2.0);
    o.color = Vec3{0.60, 0.42, 0.25};
    o.roughness = 0.7;
    scene.objects.push_back(o);
  }

  if (!renderSoftware(scene, gRgb.width, gRgb.height, Vec3{0.55, 0.68, 0.82}, gRgb)) return 0;

  const usize count = static_cast<usize>(gRgb.width) * static_cast<usize>(gRgb.height);
  for (usize i = 0; i < count; ++i) {
    gRgba[i * 4U + 0U] = gRgb.pixels[i * 3U + 0U];
    gRgba[i * 4U + 1U] = gRgb.pixels[i * 3U + 1U];
    gRgba[i * 4U + 2U] = gRgb.pixels[i * 3U + 2U];
    gRgba[i * 4U + 3U] = 255U;
  }
  // Pointer → offset. On wasm32 a pointer is 32 bits, so the value survives;
  // uintptr_t is spelled out because a host build of this file (which exists
  // only to keep the compiler honest about types) must not silently truncate.
  return static_cast<int>(static_cast<usize>(reinterpret_cast<std::uintptr_t>(gRgba.data())));
}

}  // extern "C"
