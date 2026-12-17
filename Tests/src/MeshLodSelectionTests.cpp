// Engine wiring tests for automatic mesh LOD selection (`lodsel_`): the
// distance bands, the hysteresis rule, and the render-flow integration.

#include <kimia/MeshLodSelection.h>
#include <kimia/SoftwareQuality.h>
#include <kimia_test.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace {
using kimia::MeshData;
using kimia::MeshLodChain;
using kimia::MeshLodSelector;
using kimia::RenderScene;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::usize;

MeshData triangle(u32 tag) {
  MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  mesh.indices = {tag, 1U, 2U};  // distinct payloads
  return mesh;
}
}  // namespace

KIMIA_TEST(lodsel_distance_bands) {
  const MeshData l0 = triangle(0);
  const MeshData l1 = triangle(1);
  const MeshData l2 = triangle(2);
  MeshLodChain chain;
  chain.levels = {&l0, &l1, &l2};
  chain.switchDistances = {10.0, 20.0};
  MeshLodSelector::Config config;
  config.hysteresis = 0.0;
  MeshLodSelector selector(config);
  const void* key = &l0;
  KIMIA_REQUIRE(selector.select(key, chain, 0.0) == &l0);
  KIMIA_REQUIRE(selector.select(key, chain, 9.99) == &l0);
  KIMIA_REQUIRE(selector.select(key, chain, 10.0) == &l1);
  KIMIA_REQUIRE(selector.select(key, chain, 19.99) == &l1);
  KIMIA_REQUIRE(selector.select(key, chain, 20.0) == &l2);
  KIMIA_REQUIRE(selector.select(key, chain, 1e6) == &l2);
  std::string error;
  KIMIA_REQUIRE(kimia::validateMeshLodChain(chain, error));
}

KIMIA_TEST(lodsel_hysteresis_prevents_popping) {
  const MeshData l0 = triangle(0);
  const MeshData l1 = triangle(1);
  MeshLodChain chain;
  chain.levels = {&l0, &l1};
  chain.switchDistances = {10.0};
  MeshLodSelector::Config config;
  config.hysteresis = 0.1;
  MeshLodSelector selector(config);
  const void* key = &l0;
  KIMIA_REQUIRE(selector.select(key, chain, 11.0) == &l1);  // coarser at once
  KIMIA_REQUIRE(selector.select(key, chain, 9.5) == &l1);   // 9.5 >= 0.9*10: stay
  KIMIA_REQUIRE(selector.select(key, chain, 8.9) == &l0);   // below the band: finer
  KIMIA_REQUIRE(selector.select(key, chain, 9.5) == &l0);   // 9.5 < 10: stays fine
  KIMIA_REQUIRE(selector.select(key, chain, 10.0) == &l1);  // threshold again
  selector.reset();
  KIMIA_REQUIRE(selector.select(key, chain, 9.5) == &l0);   // reset forgets
}

KIMIA_TEST(lodsel_scene_flow_matches_manual_swap_byte_exact) {
  // Wiring proof: rendering through the request's LOD hook must equal
  // rendering the manually pre-swapped scene, byte for byte.
  const MeshData base = triangle(3);
  const MeshData coarse = triangle(9);
  MeshLodChain chain;
  chain.levels = {&base, &coarse};
  chain.switchDistances = {5.0};
  std::unordered_map<const MeshData*, MeshLodChain> chains;
  chains[&base] = chain;

  RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 0.0};
  scene.view = kimia::Mat4::lookAt({0.0, 0.0, 3.0}, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.5707963267948966, 1.0, 0.1, 100.0);
  kimia::RenderObject object;
  object.mesh = &base;
  object.model = kimia::Mat4::translation({0.0, 0.0, 8.0});  // distance 8 -> coarse
  scene.objects.push_back(object);
  kimia::RenderObject other;
  other.mesh = &coarse;  // no chain registered: must keep its mesh
  other.model = kimia::Mat4::translation({1.0, 0.0, 0.0});
  scene.objects.push_back(other);

  MeshLodSelector selector;
  RenderScene swapped;
  usize replacements = 0;
  std::string error;
  KIMIA_REQUIRE(selector.selectForScene(scene, chains, swapped, replacements, error));
  KIMIA_REQUIRE(replacements == 1U);
  KIMIA_REQUIRE(swapped.objects[0].mesh == &coarse);
  KIMIA_REQUIRE(swapped.objects[1].mesh == &coarse);

  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 48U * 48U * 47U;
  request.lodSelector = &selector;
  request.lodChains = &chains;
  kimia::Image wired, manual;
  kimia::SoftwareQualityStatus status;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 48, 48, {0.0, 0.0, 0.0}, request, wired, status));
  KIMIA_REQUIRE(status.lodReplacements == 1U);
  kimia::SoftwareQualityRequest plain;
  plain.maxPixelBufferBytes = 48U * 48U * 47U;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(swapped, 48, 48, {0.0, 0.0, 0.0}, plain, manual, status));
  KIMIA_REQUIRE(wired.pixels == manual.pixels);
  KIMIA_REQUIRE(status.lodReplacements == 0U);  // plain request: no LOD hook
}

KIMIA_TEST(lodsel_validation_is_transactional) {
  const MeshData l0 = triangle(0);
  RenderScene scene;
  kimia::RenderObject object;
  object.mesh = &l0;
  scene.objects.push_back(object);
  MeshLodSelector selector;
  RenderScene out;
  usize replacements = 0;
  std::string error;

  std::unordered_map<const MeshData*, MeshLodChain> emptyChain;
  emptyChain[&l0] = MeshLodChain{};
  KIMIA_REQUIRE(!selector.selectForScene(scene, emptyChain, out, replacements, error));
  KIMIA_REQUIRE(!error.empty());

  MeshLodChain badSizes;
  badSizes.levels = {&l0, &l0};
  badSizes.switchDistances = {};  // needs 1 entry
  std::unordered_map<const MeshData*, MeshLodChain> sized;
  sized[&l0] = badSizes;
  KIMIA_REQUIRE(!selector.selectForScene(scene, sized, out, replacements, error));

  MeshLodChain badOrder;
  badOrder.levels = {&l0, &l0, &l0};
  badOrder.switchDistances = {20.0, 10.0};  // decreasing
  std::unordered_map<const MeshData*, MeshLodChain> ordered;
  ordered[&l0] = badOrder;
  KIMIA_REQUIRE(!selector.selectForScene(scene, ordered, out, replacements, error));

  MeshLodChain badNull;
  badNull.levels = {&l0, nullptr};
  badNull.switchDistances = {10.0};
  std::unordered_map<const MeshData*, MeshLodChain> nulled;
  nulled[&l0] = badNull;
  KIMIA_REQUIRE(!selector.selectForScene(scene, nulled, out, replacements, error));

  MeshLodSelector::Config badConfig;
  badConfig.hysteresis = 0.75;
  MeshLodSelector invalid(badConfig);
  KIMIA_REQUIRE(!invalid.selectForScene(scene, sized, out, replacements, error));
}
