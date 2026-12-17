#include <kimia/Scene.h>
#include <kimia/SceneIO.h>
#include <kimia/Vec.h>
#include <kimia_test.h>

#include <cmath>
#include <string>

#ifndef KIMIA_ASSET_DIR
#error "KIMIA_ASSET_DIR must be defined by CMake"
#endif
#ifndef KIMIA_TEST_TMP
#error "KIMIA_TEST_TMP must be defined by CMake"
#endif

namespace {

using kimia::test::near;
using kimia::test::near3;
using kimia::test::tmpPath;
using kimia::DemoShot;
using kimia::EntityData;
using kimia::EntityHandle;
using kimia::MeshKind;
using kimia::Scene;
using kimia::Vec3;
using kimia::f64;
using kimia::usize;

EntityData makeBall() {
  EntityData ball;
  ball.name = "Ball";
  ball.mesh = MeshKind::Sphere;
  ball.color = Vec3{0.95, 0.95, 0.92};
  ball.roughness = 0.3;
  return ball;
}
}  // namespace

KIMIA_TEST(scene_handles_are_1_based_null_is_zero) {
  Scene scene;
  const EntityHandle a = scene.create("A");
  const EntityHandle b = scene.create("B");
  KIMIA_REQUIRE(a == 1U);
  KIMIA_REQUIRE(b == 2U);
  KIMIA_REQUIRE(kimia::kNullEntity == 0U);
  KIMIA_REQUIRE(scene.get(kimia::kNullEntity) == nullptr);
  KIMIA_REQUIRE(!scene.alive(kimia::kNullEntity));
}

KIMIA_TEST(scene_create_get_destroy) {
  Scene scene;
  KIMIA_REQUIRE(scene.count() == 0U);
  const EntityHandle handle = scene.create(makeBall());
  KIMIA_REQUIRE(scene.count() == 1U);
  const EntityData* ball = scene.get(handle);
  KIMIA_REQUIRE(ball != nullptr);
  KIMIA_REQUIRE(ball->name == "Ball");
  KIMIA_REQUIRE(ball->mesh == MeshKind::Sphere);
  KIMIA_REQUIRE(near(ball->roughness, 0.3));
  KIMIA_REQUIRE(near3(ball->color, Vec3{0.95, 0.95, 0.92}));
  KIMIA_REQUIRE(scene.destroy(handle));
  KIMIA_REQUIRE(scene.count() == 0U);
  KIMIA_REQUIRE(scene.get(handle) == nullptr);
  KIMIA_REQUIRE(!scene.alive(handle));
  KIMIA_REQUIRE(!scene.destroy(handle));  // double destroy: false, no-op
}

KIMIA_TEST(scene_handles_never_reused) {
  Scene scene;
  const EntityHandle first = scene.create();
  KIMIA_REQUIRE(scene.destroy(first));
  const EntityHandle second = scene.create();
  KIMIA_REQUIRE(second == first + 1U);
  KIMIA_REQUIRE(scene.get(first) == nullptr);
  KIMIA_REQUIRE(scene.get(second) != nullptr);
}

KIMIA_TEST(scene_foreach_sees_all_and_in_handle_order) {
  Scene scene;
  scene.create("A");
  scene.create("B");
  scene.create("C");
  usize visited = 0;
  EntityHandle previous = 0U;
  bool ordered = true;
  scene.forEach([&](EntityHandle handle, const EntityData&) {
    if (handle <= previous) ordered = false;
    previous = handle;
    ++visited;
  });
  KIMIA_REQUIRE(visited == 3U);
  KIMIA_REQUIRE(ordered);
}

KIMIA_TEST(scene_default_entity_values) {
  Scene scene;
  const EntityHandle handle = scene.create("Default");
  const EntityData* entity = scene.get(handle);
  KIMIA_REQUIRE(entity != nullptr);
  KIMIA_REQUIRE(near3(entity->transform.position, Vec3{0.0, 0.0, 0.0}));
  KIMIA_REQUIRE(near3(entity->transform.scale, Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(entity->mesh == MeshKind::Cube);
  KIMIA_REQUIRE(near(entity->roughness, 0.5));
  KIMIA_REQUIRE(near3(entity->color, Vec3{1.0, 1.0, 1.0}));
}

KIMIA_TEST(sceneio_roundtrip_byte_identical) {
  Scene scene;
  EntityData green;
  green.name = "Green";
  green.mesh = MeshKind::Plane;
  green.color = Vec3{0.22, 0.45, 0.24};
  green.roughness = 0.95;
  scene.create(green);
  EntityData wall;
  wall.name = "Wall \"north\" \\ 1";  // escapes must round-trip
  wall.mesh = MeshKind::Cube;
  wall.transform.position = Vec3{2.4, 0.5, -0.001};
  wall.transform.scale = Vec3{0.5, 1.0, 4.4};
  wall.color = Vec3{0.7, 0.68, 0.62};
  wall.roughness = 0.5;
  scene.create(wall);
  scene.create(makeBall());
  scene.demoShot = DemoShot{0.25, 0.75};

  std::string first;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene, first));
  KIMIA_REQUIRE(first.find("# KIMIA scene v1") == 0U);

  Scene loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(first, loaded, error));
  KIMIA_REQUIRE(loaded.count() == 3U);

  const EntityData* wall2 = loaded.get(2U);
  KIMIA_REQUIRE(wall2 != nullptr);
  KIMIA_REQUIRE(wall2->name == "Wall \"north\" \\ 1");
  KIMIA_REQUIRE(wall2->mesh == MeshKind::Cube);
  KIMIA_REQUIRE(near3(wall2->transform.position, Vec3{2.4, 0.5, -0.001}));
  KIMIA_REQUIRE(near3(wall2->transform.scale, Vec3{0.5, 1.0, 4.4}));
  KIMIA_REQUIRE(near(wall2->roughness, 0.5));
  KIMIA_REQUIRE(near3(wall2->color, Vec3{0.7, 0.68, 0.62}));
  KIMIA_REQUIRE(loaded.demoShot.has_value());
  KIMIA_REQUIRE(near(loaded.demoShot->aim, 0.25) && near(loaded.demoShot->power, 0.75));

  // Save -> load -> save must be byte-identical.
  std::string second;
  KIMIA_REQUIRE(kimia::SceneIO::save(loaded, second));
  KIMIA_REQUIRE(first == second);
}

KIMIA_TEST(sceneio_loads_handoff_example_file) {
  Scene scene;
  std::string error;
  KIMIA_REQUIRE(
      kimia::SceneIO::loadFromFile(std::string(KIMIA_ASSET_DIR) + "/handoff_scene.kimia", scene, error));
  KIMIA_REQUIRE(scene.count() == 7U);

  const EntityData* green = scene.get(1U);
  KIMIA_REQUIRE(green != nullptr);
  KIMIA_REQUIRE(green->name == "Green" && green->mesh == MeshKind::Plane);
  KIMIA_REQUIRE(near3(green->color, Vec3{0.22, 0.45, 0.24}) && near(green->roughness, 0.95));

  const EntityData* pole = scene.get(5U);
  KIMIA_REQUIRE(pole != nullptr);
  KIMIA_REQUIRE(pole->name == "FlagPole" && pole->mesh == MeshKind::Cube);
  KIMIA_REQUIRE(near3(pole->transform.position, Vec3{0.0, 0.9, -7.0}));
  KIMIA_REQUIRE(near3(pole->transform.scale, Vec3{0.03, 1.8, 0.03}));

  const EntityData* ball = scene.get(7U);
  KIMIA_REQUIRE(ball != nullptr);
  KIMIA_REQUIRE(ball->name == "Ball" && ball->mesh == MeshKind::Sphere);
  KIMIA_REQUIRE(near3(ball->color, Vec3{0.95, 0.95, 0.92}) && near(ball->roughness, 0.3));

  KIMIA_REQUIRE(scene.demoShot.has_value());
  KIMIA_REQUIRE(near(scene.demoShot->aim, 0.0));
  KIMIA_REQUIRE(near(scene.demoShot->power, 0.61));
}

KIMIA_TEST(sceneio_tolerant_load) {
  const char* messy =
      "# KIMIA scene v1\n"
      "garbage line that is not an entity\n"
      "unknown_keyword 1 2 3\n"
      "e \"Broken\" mesh dodecahedron pos 0 0 0\n"  // unknown mesh kind -> ignored
      "e \"Partial\" mesh cube pos 1 2\n"           // partial line -> ignored
      "e \"Good\" mesh plane pos 1 2 3 scale 2 2 2 whatever 42 rough 0.1\n"
      "# demo 1.5\n"  // partial demo -> ignored
      "# demo 0.25 0.75\n"
      "e\n";  // no name -> ignored
  Scene scene;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(messy, scene, error));
  KIMIA_REQUIRE(scene.count() == 1U);
  const EntityData* good = scene.get(1U);
  KIMIA_REQUIRE(good != nullptr);
  KIMIA_REQUIRE(good->name == "Good" && good->mesh == MeshKind::Plane);
  KIMIA_REQUIRE(near3(good->transform.position, Vec3{1.0, 2.0, 3.0}));
  KIMIA_REQUIRE(near3(good->transform.scale, Vec3{2.0, 2.0, 2.0}));
  KIMIA_REQUIRE(near(good->roughness, 0.1));
  KIMIA_REQUIRE(scene.demoShot.has_value());
  KIMIA_REQUIRE(near(scene.demoShot->aim, 0.25) && near(scene.demoShot->power, 0.75));
}

KIMIA_TEST(sceneio_names_with_spaces_roundtrip) {
  Scene scene;
  EntityData entity;
  entity.name = "Green Grass Field";
  entity.mesh = MeshKind::Plane;
  scene.create(entity);
  std::string text;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene, text));
  Scene loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(text, loaded, error));
  const EntityData* read = loaded.get(1U);
  KIMIA_REQUIRE(read != nullptr);
  KIMIA_REQUIRE(read->name == "Green Grass Field");
  std::string again;
  KIMIA_REQUIRE(kimia::SceneIO::save(loaded, again));
  KIMIA_REQUIRE(text == again);
}

KIMIA_TEST(sceneio_empty_and_missing_inputs) {
  Scene scene;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load("", scene, error));
  KIMIA_REQUIRE(scene.count() == 0U);
  KIMIA_REQUIRE(!scene.demoShot.has_value());
  KIMIA_REQUIRE(!kimia::SceneIO::loadFromFile("/nonexistent/scene.kimia", scene, error));
  KIMIA_REQUIRE(!error.empty());
}

KIMIA_TEST(sceneio_file_roundtrip) {
  Scene scene;
  EntityData hole;
  hole.name = "Hole";
  hole.mesh = MeshKind::Cube;
  hole.transform.position = Vec3{0.0, 0.01, -7.0};
  hole.transform.scale = Vec3{0.56, 0.02, 0.56};
  hole.color = Vec3{0.05, 0.05, 0.05};
  hole.roughness = 0.8;
  scene.create(hole);
  const std::string path = tmpPath("scene_roundtrip.kimia");
  KIMIA_REQUIRE(kimia::SceneIO::saveToFile(scene, path));
  Scene loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::loadFromFile(path, loaded, error));
  KIMIA_REQUIRE(loaded.count() == 1U);
  const EntityData* read = loaded.get(1U);
  KIMIA_REQUIRE(read != nullptr);
  KIMIA_REQUIRE(read->name == "Hole");
  KIMIA_REQUIRE(near3(read->transform.position, Vec3{0.0, 0.01, -7.0}));
  KIMIA_REQUIRE(near3(read->transform.scale, Vec3{0.56, 0.02, 0.56}));
  KIMIA_REQUIRE(near(read->roughness, 0.8));
}

KIMIA_TEST(scene_find_by_name) {
  Scene scene;
  // Named fields, not positional: adding a component to EntityData must
  // not break every test that builds one.
  EntityData alpha;
  alpha.name = "Alpha";
  alpha.mesh = MeshKind::Cube;
  const EntityHandle a = scene.create(alpha);
  EntityData beta;
  beta.name = "Beta";
  beta.mesh = MeshKind::Plane;
  scene.create(beta);
  KIMIA_REQUIRE(scene.find("Beta") != kimia::kNullEntity);
  KIMIA_REQUIRE(scene.find("Alpha") == a);
  KIMIA_REQUIRE(scene.find("Missing") == kimia::kNullEntity);
  scene.destroy(a);
  KIMIA_REQUIRE(scene.find("Alpha") == kimia::kNullEntity);  // destroyed -> gone
}

KIMIA_TEST(sceneio_rotation_roundtrip_byte_identical) {
  // The rotate tool turns things; the file must remember. A 90-degree yaw
  // is (0, sin45, 0, cos45) and must survive save -> load -> save exactly.
  Scene scene;
  EntityData box;
  box.name = "Turned";
  box.mesh = MeshKind::Cube;
  box.transform.rotation = kimia::Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 1.5707963267948966);
  scene.create(box);
  std::string first;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene, first));
  KIMIA_REQUIRE(first.find(" rot ") != std::string::npos);
  Scene loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(first, loaded, error));
  const EntityData* back = loaded.get(loaded.find("Turned"));
  KIMIA_REQUIRE(back != nullptr);
  KIMIA_REQUIRE(near(back->transform.rotation.x, 0.0));
  KIMIA_REQUIRE(near(back->transform.rotation.y, 0.707106781));
  KIMIA_REQUIRE(near(back->transform.rotation.z, 0.0));
  KIMIA_REQUIRE(near(back->transform.rotation.w, 0.707106781));
  std::string second;
  KIMIA_REQUIRE(kimia::SceneIO::save(loaded, second));
  KIMIA_REQUIRE(first == second);
}

KIMIA_TEST(sceneio_rotation_absent_means_identity) {
  // Every file written before rotation existed has no `rot` token: those
  // entities face forward, and re-saving adds nothing.
  const std::string text =
      "# KIMIA scene v1\n"
      "e \"Plain\" mesh cube pos 1 2 3 scale 1 1 1 color 1 1 1 rough 0.5\n";
  Scene scene;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(text, scene, error));
  const EntityData* entity = scene.get(scene.find("Plain"));
  KIMIA_REQUIRE(entity != nullptr);
  KIMIA_REQUIRE(entity->transform.rotation.x == 0.0);
  KIMIA_REQUIRE(entity->transform.rotation.y == 0.0);
  KIMIA_REQUIRE(entity->transform.rotation.z == 0.0);
  KIMIA_REQUIRE(entity->transform.rotation.w == 1.0);
  std::string saved;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene, saved));
  KIMIA_REQUIRE(saved.find(" rot ") == std::string::npos);
}

KIMIA_TEST(sceneio_rotation_partial_line_ignored) {
  // A `rot` with missing numbers invalidates its line like any other
  // half-written keyword — but the rest of the file still loads.
  const std::string text =
      "# KIMIA scene v1\n"
      "e \"Broken\" mesh cube pos 0 0 0 scale 1 1 1 color 1 1 1 rough 0.5 rot 0 1\n"
      "e \"Fine\" mesh cube pos 0 0 0 scale 1 1 1 color 1 1 1 rough 0.5\n";
  Scene scene;
  std::string error;
  KIMIA_REQUIRE(kimia::SceneIO::load(text, scene, error));
  KIMIA_REQUIRE(scene.find("Broken") == kimia::kNullEntity);
  KIMIA_REQUIRE(scene.find("Fine") != kimia::kNullEntity);
}

// --- Identity: the name index, duplicate names, handle generations ----------
// Documentation/Scene.md states the contract; these tests pin it.

KIMIA_TEST(scene_find_uses_the_name_index_and_stays_exact) {
  Scene scene;
  for (int i = 0; i < 200; ++i) scene.create("Thing_" + std::to_string(i));
  KIMIA_REQUIRE(scene.indexedNameCount() == 200U);

  // A plain lookup answers from the index: no rebuild, ever.
  KIMIA_REQUIRE(scene.find("Thing_137") != kimia::kNullEntity);
  KIMIA_REQUIRE(scene.find("Thing_0") == 1U);
  KIMIA_REQUIRE(scene.nameIndexRebuilds() == 0U);

  // Renaming through the index keeps it exact...
  const kimia::EntityHandle renamed = scene.find("Thing_5");
  KIMIA_REQUIRE(scene.rename(renamed, "Hero"));
  KIMIA_REQUIRE(scene.nameIndexRebuilds() == 0U);
  KIMIA_REQUIRE(scene.find("Hero") == renamed);
  KIMIA_REQUIRE(scene.find("Thing_5") == kimia::kNullEntity);

  // ...and a rename done the old way (writing the field, which a lot of the
  // editor still does) is DETECTED, not answered wrongly.
  scene.get(renamed)->name = "Villain";
  KIMIA_REQUIRE(scene.find("Hero") == kimia::kNullEntity);  // the truth, not a stale hit
  KIMIA_REQUIRE(scene.find("Villain") == renamed);          // repaired on demand
  KIMIA_REQUIRE(scene.nameIndexRebuilds() >= 1U);
}

KIMIA_TEST(scene_duplicate_names_answer_with_the_lowest_handle) {
  Scene scene;
  const EntityHandle first = scene.create("Ghost");
  const EntityHandle second = scene.create("Ghost");
  const EntityHandle third = scene.create("Ghost");
  KIMIA_REQUIRE(first == 1U);
  KIMIA_REQUIRE(scene.find("Ghost") == first);

  // Destroying a duplicate that is not the indexed one does not lose the name.
  KIMIA_REQUIRE(scene.destroy(second));
  KIMIA_REQUIRE(scene.find("Ghost") == first);
  KIMIA_REQUIRE(scene.destroy(first));
  KIMIA_REQUIRE(scene.find("Ghost") == third);

  // A newly created duplicate never steals the answer from an older one.
  const EntityHandle fourth = scene.create("Ghost");
  KIMIA_REQUIRE(scene.find("Ghost") == third);
  KIMIA_REQUIRE(fourth == third + 1U);

  // Renaming one duplicate away leaves the other reachable under the name.
  const EntityHandle other = scene.create("Sprite");
  KIMIA_REQUIRE(scene.rename(other, "Ghost"));
  KIMIA_REQUIRE(scene.find("Ghost") == third);
}

KIMIA_TEST(scene_unnamed_entities_are_not_findable) {
  Scene scene;
  const EntityHandle unnamed = scene.create("");
  KIMIA_REQUIRE(scene.indexedNameCount() == 0U);
  KIMIA_REQUIRE(scene.find("") == kimia::kNullEntity);
  KIMIA_REQUIRE(scene.alive(unnamed));
  scene.rename(unnamed, "NowNamed");
  KIMIA_REQUIRE(scene.indexedNameCount() == 1U);
  KIMIA_REQUIRE(scene.find("NowNamed") == unnamed);
}

KIMIA_TEST(scene_unique_name_hands_out_the_next_free_spelling) {
  Scene scene;
  KIMIA_REQUIRE(scene.uniqueName("Barrel") == "Barrel");
  scene.create("Barrel");
  KIMIA_REQUIRE(scene.uniqueName("Barrel") == "Barrel_2");
  scene.create("Barrel_2");
  scene.create("Barrel_3");
  scene.create("Barrel_5");  // a gap must not be reused
  KIMIA_REQUIRE(scene.uniqueName("Barrel") == "Barrel_4");
  KIMIA_REQUIRE(scene.uniqueName("") == "Entity");
}

KIMIA_TEST(scene_handle_generation_is_the_id_itself) {
  Scene scene;
  const EntityHandle first = scene.create("A");
  KIMIA_REQUIRE(scene.destroy(first));
  // A hundred entities later the old id still addresses nothing: no
  // generation counter is needed because an id is issued once.
  for (int i = 0; i < 100; ++i) scene.create("Filler" + std::to_string(i));
  KIMIA_REQUIRE(scene.find("A") == kimia::kNullEntity);
  KIMIA_REQUIRE(scene.get(first) == nullptr);
  KIMIA_REQUIRE(!scene.alive(first));

  // clear() empties the scene but does not make old ids reusable either.
  scene.clear();
  KIMIA_REQUIRE(scene.count() == 0U);
  KIMIA_REQUIRE(scene.indexedNameCount() == 0U);
  const EntityHandle after = scene.create("B");
  KIMIA_REQUIRE(after > first);
  KIMIA_REQUIRE(scene.get(first) == nullptr);
}

KIMIA_TEST(scene_restore_keeps_file_ids_and_reserves_the_counter) {
  Scene scene;
  EntityData wall;
  wall.name = "Wall";
  KIMIA_REQUIRE(scene.restore(7U, wall));
  KIMIA_REQUIRE(scene.find("Wall") == 7U);
  KIMIA_REQUIRE(!scene.restore(7U, wall));                  // taken
  KIMIA_REQUIRE(!scene.restore(kimia::kNullEntity, wall));  // null is not an entity
  // The next created entity comes after the restored id, and the gap stays a
  // gap: ids are handed out, never recycled.
  const EntityHandle next = scene.create("Post");
  KIMIA_REQUIRE(next == 8U);
  KIMIA_REQUIRE(scene.count() == 2U);
}

KIMIA_TEST(scene_clone_keeps_handles_and_names) {
  Scene scene;
  scene.create("A");
  const EntityHandle removed = scene.create("B");
  scene.create("C");
  scene.destroy(removed);  // handle 2 is now a hole: the scene is not canonical
  Scene copy = scene.clone();
  KIMIA_REQUIRE(copy.count() == 2U);
  KIMIA_REQUIRE(copy.find("A") == 1U);
  KIMIA_REQUIRE(copy.find("C") == 3U);
  KIMIA_REQUIRE(copy.find("B") == kimia::kNullEntity);
  KIMIA_REQUIRE(copy.get(2U) == nullptr);
}

KIMIA_TEST(scene_restore_duplicate_names_uses_lowest_id_regression) {
  Scene scene;
  kimia::EntityData entity; entity.name = "duplicate";
  KIMIA_REQUIRE(scene.restore(9U, entity));
  KIMIA_REQUIRE(scene.restore(2U, entity));
  KIMIA_REQUIRE(scene.find("duplicate") == 2U);
}

KIMIA_TEST(scene_id_exhaustion_never_reuses_live_handles_regression) {
  Scene scene;
  const auto first = scene.create("old");
  kimia::EntityData entity; entity.name = "last";
  KIMIA_REQUIRE(scene.restore(static_cast<kimia::u32>(~kimia::u32{0}), entity));
  KIMIA_REQUIRE(scene.create("new") == kimia::kNullEntity);
  KIMIA_REQUIRE(scene.get(first)->name == "old");
  scene.clear();
  KIMIA_REQUIRE(scene.create("still exhausted") == kimia::kNullEntity);
}

KIMIA_TEST(scene_clone_preserves_handle_high_water_even_after_deleting_last_entity) {
  Scene scene;scene.create("A");const auto old=scene.create("deleted");KIMIA_REQUIRE(scene.destroy(old));
  Scene copy=scene.clone();
  KIMIA_REQUIRE(copy.create("new") > old);
  scene.clear(); Scene empty=scene.clone();KIMIA_REQUIRE(empty.create("next") > old);
  kimia::EntityData item;item.name="last";
  KIMIA_REQUIRE(scene.restore(static_cast<kimia::u32>(~kimia::u32{0}),item));
  KIMIA_REQUIRE(scene.destroy(static_cast<kimia::u32>(~kimia::u32{0})));
  Scene exhausted=scene.clone();KIMIA_REQUIRE(exhausted.create("no") == kimia::kNullEntity);
}

KIMIA_TEST(scene_restore_snapshot_preserves_handle_high_water) {
  Scene scene;const auto a=scene.create("A");Scene snapshot=scene.clone();
  const auto b=scene.create("B");KIMIA_REQUIRE(b>a);
  scene.restoreSnapshot(snapshot);
  KIMIA_REQUIRE(scene.find("A")==a && scene.find("B")==kimia::kNullEntity);
  KIMIA_REQUIRE(scene.create("C") > b);
}

KIMIA_TEST(scene_precise_serialization_detects_sub_display_precision_edits) {
  Scene scene;auto handle=scene.create("A");std::string before,after,legacy;
  scene.get(handle)->transform.position.x=1;
  KIMIA_REQUIRE(kimia::SceneIO::saveExact(scene,before));
  KIMIA_REQUIRE(kimia::SceneIO::save(scene,legacy));
  scene.get(handle)->transform.position.x=1.000000000001;
  std::string legacyAfter;KIMIA_REQUIRE(kimia::SceneIO::save(scene,legacyAfter) && legacy==legacyAfter);
  KIMIA_REQUIRE(kimia::SceneIO::saveExact(scene,after));KIMIA_REQUIRE(before!=after);
  Scene restored;std::string error;KIMIA_REQUIRE(kimia::SceneIO::load(after,restored,error));
  KIMIA_REQUIRE(restored.get(handle)->transform.position.x==1.000000000001);
}
