// World suite: the editor's entity API. Components, tags and triggers,
// editing by name, every object kind, transforms, duplicate/rename, pause
// and play mode.
#include <world_test_helpers.h>
#include <kimia/MathUtils.h>
#include <kimia/WorldIO.h>
#include <kimia/SceneMeshBody.h>
#include <kimia/SceneIO.h>

#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;

using kimia::EntityData;
using kimia::Vec3;
using kimia::WorldData;
using kimia::WorldEditor;
using kimia::WorldIO;
using kimia::i32;

}  // namespace

// --- Stage 31: components, tags and triggers ---

KIMIA_TEST(world_import_a_model_and_make_it_solid_with_a_component) {
  // The thing the player asked for and could not do: bring in your own
  // file, give it physics, and have it actually collide.
  WorldEditor editor;
  createWorldFor(editor, "street");
  const kimia::usize before = editor.entityNames().size();

  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 2.0, error);
  KIMIA_REQUIRE(!name.empty());
  KIMIA_REQUIRE(error.empty());
  KIMIA_REQUIRE(editor.entityNames().size() == before + 1U);

  const EntityData* model = editor.entity(name);
  KIMIA_REQUIRE(model != nullptr);
  KIMIA_REQUIRE(model->meshFile == "Tests/assets/spider.obj");
  // Sized to fit: whatever units the file used, it is 2 units across now.
  KIMIA_REQUIRE(model->transform.scale.x > 0.0);

  // With no body component it is scenery — nothing solid was added.
  KIMIA_REQUIRE(!model->body.has_value());
  const kimia::usize bare = editor.physicsBoxCount();

  // Give it one, and the physics world gains a solid immediately: an
  // editor shows you the result rather than asking you to restart.
  kimia::BodyComponent body;
  body.kind = kimia::BodyKind::Static;
  KIMIA_REQUIRE(editor.setEntityBody(name, body));
  KIMIA_REQUIRE(editor.entity(name)->body.has_value());
  KIMIA_REQUIRE(editor.physicsBoxCount() == bare + 1U);

  // Take it away again and the solid goes with it.
  KIMIA_REQUIRE(editor.clearEntityBody(name));
  KIMIA_REQUIRE(editor.physicsBoxCount() == bare);
  // A missing file is refused with a reason rather than half-importing.
  std::string failure;
  KIMIA_REQUIRE(editor.importModel("Tests/assets/nope.obj", 1.0, failure).empty());
  KIMIA_REQUIRE(!failure.empty());
}

KIMIA_TEST(world_a_body_component_beats_the_name_based_rules) {
  // Until now an object's behaviour came from its NAME: "Crate_*" was
  // pushable, everything else was not. A component has to override that,
  // or you can never make your own object behave like anything.
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  // The name says "Model_1", which no rule has ever cared about.
  KIMIA_REQUIRE(kimia::objectKindForName(name) == kimia::ObjectKind::Model);

  const kimia::usize boxes = editor.physicsBoxCount();
  const kimia::usize dynamics = editor.physicsDynamicCount();

  kimia::BodyComponent pushable;
  pushable.kind = kimia::BodyKind::Dynamic;
  pushable.mass = 3.0;
  KIMIA_REQUIRE(editor.setEntityBody(name, pushable));
  // It became a pushable body despite its name, and did NOT become a wall.
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics + 1U);
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes);

  // Switching the component switches the behaviour.
  kimia::BodyComponent wall;
  wall.kind = kimia::BodyKind::Static;
  KIMIA_REQUIRE(editor.setEntityBody(name, wall));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes + 1U);
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics);

  // And BodyKind::None is explicit decoration: drawn, never collided with.
  kimia::BodyComponent decoration;
  decoration.kind = kimia::BodyKind::None;
  KIMIA_REQUIRE(editor.setEntityBody(name, decoration));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes);
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics);
}

KIMIA_TEST(world_tags_group_objects_without_naming_them) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string a = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  const std::string b = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(a != b);  // importing twice gives two distinct objects

  KIMIA_REQUIRE(editor.addEntityTag(a, "enemy"));
  KIMIA_REQUIRE(editor.addEntityTag(b, "enemy"));
  KIMIA_REQUIRE(editor.addEntityTag(a, "destructible"));

  // One tag reaches a GROUP without either name being written down.
  const std::vector<std::string> enemies = editor.entitiesWithTag("enemy");
  KIMIA_REQUIRE(enemies.size() == 2U);
  KIMIA_REQUIRE(editor.entitiesWithTag("destructible").size() == 1U);
  KIMIA_REQUIRE(editor.entitiesWithTag("nothing-has-this").empty());

  // The full tag list is what an editor's dropdown shows: sorted, unique.
  const std::vector<std::string> tags = editor.allTags();
  KIMIA_REQUIRE(tags.size() == 2U);
  KIMIA_REQUIRE(tags[0] == "destructible");
  KIMIA_REQUIRE(tags[1] == "enemy");

  // Adding the same tag twice does not duplicate it.
  KIMIA_REQUIRE(editor.addEntityTag(a, "enemy"));
  KIMIA_REQUIRE(editor.entity(a)->tags.size() == 2U);
  // Removing works, and removing something absent reports so.
  KIMIA_REQUIRE(editor.removeEntityTag(a, "enemy"));
  KIMIA_REQUIRE(editor.entitiesWithTag("enemy").size() == 1U);
  KIMIA_REQUIRE(!editor.removeEntityTag(a, "enemy"));
}

KIMIA_TEST(world_an_animation_can_be_connected_to_a_button) {
  // "Connect an animation to a button" — with no code, from data alone.
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!name.empty());

  kimia::AnimationComponent clip;
  clip.clip = "Bend";
  clip.trigger = "k";
  clip.loop = false;
  KIMIA_REQUIRE(editor.addEntityAnimation(name, clip));
  KIMIA_REQUIRE(editor.playingAnimations().empty());

  // A trigger nothing is bound to does nothing at all.
  KIMIA_REQUIRE(editor.fireTrigger("z") == 0U);
  KIMIA_REQUIRE(editor.playingAnimations().empty());

  // The bound one plays.
  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  const std::vector<std::string> playing = editor.playingAnimations();
  KIMIA_REQUIRE(playing.size() == 1U);
  KIMIA_REQUIRE(playing[0] == name + ":Bend");

  // Pressing again REPLAYS rather than stacking a second copy.
  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  KIMIA_REQUIRE(editor.playingAnimations().size() == 1U);

  // A one-shot clip retires on its own.
  editor.choose(3);  // PLAY, so update() runs the world
  for (i32 f = 0; f < 120; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playingAnimations().empty());
}

KIMIA_TEST(world_a_sound_can_be_connected_to_a_button_and_to_an_event) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);

  kimia::SoundComponent onKey;
  onKey.sound = "kick";
  onKey.trigger = "k";
  KIMIA_REQUIRE(editor.addEntitySound(name, onKey));
  // A built-in game event is a trigger name too, so a component can hang
  // off "goal" with no engine code knowing it exists.
  kimia::SoundComponent onGoal;
  onGoal.sound = "whistle";
  onGoal.trigger = "goal";
  KIMIA_REQUIRE(editor.addEntitySound(name, onGoal));

  KIMIA_REQUIRE(editor.fireTrigger("k") == 1U);
  std::vector<std::string> queued = editor.drainTriggeredSounds();
  KIMIA_REQUIRE(queued.size() == 1U);
  KIMIA_REQUIRE(queued[0] == "kick");
  // Draining empties the queue.
  KIMIA_REQUIRE(editor.drainTriggeredSounds().empty());

  // The event name really is the trigger name.
  KIMIA_REQUIRE(std::string(WorldEditor::eventTriggerName(WorldEditor::GameEvent::Goal)) == "goal");
  KIMIA_REQUIRE(editor.fireTrigger(WorldEditor::eventTriggerName(WorldEditor::GameEvent::Goal)) == 1U);
  queued = editor.drainTriggeredSounds();
  KIMIA_REQUIRE(queued.size() == 1U);
  KIMIA_REQUIRE(queued[0] == "whistle");
}

KIMIA_TEST(world_components_survive_a_save_and_load) {
  // Anything the editor sets has to still be there next time, or the
  // editor is a toy.
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 2.0, error);
  KIMIA_REQUIRE(!name.empty());

  kimia::BodyComponent body;
  body.kind = kimia::BodyKind::Sphere;
  body.mass = 2.5;
  body.friction = 0.33;
  body.restitution = 0.66;
  body.radius = 0.4;
  editor.setEntityBody(name, body);
  editor.addEntityTag(name, "enemy");
  editor.addEntityTag(name, "loud");
  kimia::AnimationComponent clip;
  clip.clip = "Bend";
  clip.trigger = "k";
  clip.loop = true;
  clip.speed = 1.5;
  editor.addEntityAnimation(name, clip);
  kimia::SoundComponent sound;
  sound.sound = "kick";
  sound.trigger = "goal";
  sound.volume = 0.8;
  editor.addEntitySound(name, sound);

  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  WorldData reloaded;
  std::string loadError;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, loadError));

  const EntityData* back = reloaded.scene.get(reloaded.scene.find(name));
  KIMIA_REQUIRE(back != nullptr);
  KIMIA_REQUIRE(back->meshFile == "Tests/assets/spider.obj");
  KIMIA_REQUIRE(back->tags.size() == 2U);
  KIMIA_REQUIRE(back->hasTag("enemy"));
  KIMIA_REQUIRE(back->hasTag("loud"));
  KIMIA_REQUIRE(back->body.has_value());
  KIMIA_REQUIRE(back->body->kind == kimia::BodyKind::Sphere);
  KIMIA_REQUIRE(near(back->body->mass, 2.5));
  KIMIA_REQUIRE(near(back->body->friction, 0.33));
  KIMIA_REQUIRE(near(back->body->restitution, 0.66));
  KIMIA_REQUIRE(near(back->body->radius, 0.4));
  KIMIA_REQUIRE(back->animations.size() == 1U);
  KIMIA_REQUIRE(back->animations[0].clip == "Bend");
  KIMIA_REQUIRE(back->animations[0].trigger == "k");
  KIMIA_REQUIRE(back->animations[0].loop);
  KIMIA_REQUIRE(near(back->animations[0].speed, 1.5));
  KIMIA_REQUIRE(back->sounds.size() == 1U);
  KIMIA_REQUIRE(back->sounds[0].sound == "kick");
  KIMIA_REQUIRE(back->sounds[0].trigger == "goal");

  // A world with no components at all still saves exactly as it used to,
  // so every existing .kimia file is untouched by this.
  WorldEditor plain;
  createWorldFor(plain, "street");
  std::string plainText;
  kimia::WorldIO::save(plain.world(), plainText);
  KIMIA_REQUIRE(plainText.find(" tag ") == std::string::npos);
  KIMIA_REQUIRE(plainText.find(" body ") == std::string::npos);
  KIMIA_REQUIRE(plainText.find(" anim ") == std::string::npos);
}

KIMIA_TEST(world_editor_can_move_recolour_and_delete_by_name) {
  // The rest of what an inspector panel needs.
  WorldEditor editor;
  createWorldFor(editor, "street");
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);

  KIMIA_REQUIRE(editor.setEntityTransform(name, Vec3{1.0, 2.0, 3.0}, Vec3{2.0, 2.0, 2.0}));
  KIMIA_REQUIRE(near3(editor.entity(name)->transform.position, Vec3{1.0, 2.0, 3.0}));
  KIMIA_REQUIRE(near3(editor.entity(name)->transform.scale, Vec3{2.0, 2.0, 2.0}));

  KIMIA_REQUIRE(editor.setEntityColor(name, Vec3{0.2, 0.4, 0.6}));
  KIMIA_REQUIRE(near3(editor.entity(name)->color, Vec3{0.2, 0.4, 0.6}));

  // The hierarchy panel's list.
  const std::vector<std::string> names = editor.entityNames();
  bool found = false;
  for (const std::string& each : names) {
    if (each == name) found = true;
  }
  KIMIA_REQUIRE(found);

  KIMIA_REQUIRE(editor.deleteEntity(name));
  KIMIA_REQUIRE(editor.entity(name) == nullptr);
  // Everything refuses politely when the name is wrong, rather than crashing.
  KIMIA_REQUIRE(!editor.deleteEntity(name));
  KIMIA_REQUIRE(!editor.setEntityColor("no-such-thing", Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(!editor.addEntityTag("no-such-thing", "x"));
  KIMIA_REQUIRE(!editor.setEntityBody("no-such-thing", kimia::BodyComponent{}));
}

KIMIA_TEST(world_create_object_makes_every_kind) {
  // The Hierarchy's Create menu: plain props plus every game object, each
  // sitting on the ground with the builder's own defaults.
  WorldEditor editor = editorWithWorld();
  KIMIA_REQUIRE(editor.createObject("cube", Vec3{1.0, 0.0, 2.0}) == "Cube");
  KIMIA_REQUIRE(editor.createObject("sphere", Vec3{0.0, 0.0, 0.0}) == "Sphere");
  KIMIA_REQUIRE(editor.createObject("plane", Vec3{0.0, 0.0, 0.0}) == "Plane");
  KIMIA_REQUIRE(near3(editor.entity("Cube")->transform.position, Vec3{1.0, 0.5, 2.0}));
  KIMIA_REQUIRE(editor.entity("Sphere")->mesh == kimia::MeshKind::Sphere);
  KIMIA_REQUIRE(near(editor.entity("Plane")->transform.position.y, 0.02));
  // A second cube numbers itself; plain props add no colliders.
  KIMIA_REQUIRE(editor.createObject("cube", Vec3{0.0, 0.0, 0.0}) == "Cube_2");
  KIMIA_REQUIRE(editor.physicsBoxCount() == 0U);

  KIMIA_REQUIRE(editor.createObject("block", Vec3{-3.0, 0.0, 0.0}) == "Block_1");
  KIMIA_REQUIRE(near3(editor.entity("Block_1")->transform.scale, Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(editor.createObject("wall", Vec3{0.0, 0.0, -3.0}) == "Wall_1");
  KIMIA_REQUIRE(near3(editor.entity("Wall_1")->transform.scale, Vec3{0.5, 1.0, 6.0}));
  KIMIA_REQUIRE(editor.createObject("goal", Vec3{0.0, 0.0, 5.0}) == "Goal_1");
  KIMIA_REQUIRE(near(editor.entity("Goal_1")->transform.scale.x, 3.0));
  KIMIA_REQUIRE(editor.createObject("crate", Vec3{2.0, 0.0, 2.0}) == "Crate_1");
  KIMIA_REQUIRE(editor.createObject("hole", Vec3{0.0, 0.0, -5.0}) == "Hole_1");
  KIMIA_REQUIRE(editor.holeCount() == 1U);
  // Block + wall + goal's three boxes; the crate is dynamic, the hole none.
  KIMIA_REQUIRE(editor.physicsBoxCount() == 5U);
  KIMIA_REQUIRE(editor.goalCount() == 1U);

  KIMIA_REQUIRE(editor.createObject("player", Vec3{0.0, 0.0, 4.0}) == "Player");
  KIMIA_REQUIRE(editor.createObject("ball", Vec3{0.0, 0.0, 0.0}) == "Ball");
  // Singletons: creating again just moves them.
  KIMIA_REQUIRE(editor.createObject("player", Vec3{1.0, 0.0, 1.0}) == "Player");
  KIMIA_REQUIRE(near3(editor.entity("Player")->transform.position, Vec3{1.0, 0.5, 1.0}));
  // Unknown kinds and missing worlds make nothing.
  KIMIA_REQUIRE(editor.createObject("dragon", Vec3{0.0, 0.0, 0.0}).empty());
  WorldEditor bare;
  KIMIA_REQUIRE(bare.createObject("cube", Vec3{0.0, 0.0, 0.0}).empty());
}

KIMIA_TEST(world_rotate_scale_euler_roundtrip) {
  WorldEditor editor = editorWithWorld();
  editor.createObject("block", Vec3{0.0, 0.0, 0.0});
  // A quarter turn about Y reads 90 degrees in the Inspector.
  KIMIA_REQUIRE(editor.rotateEntity("Block_1", kimia::kHalfPi, 0.0));
  const Vec3 euler = editor.entityEulerDegrees("Block_1");
  KIMIA_REQUIRE(near(euler.x, 0.0, 1e-6));
  KIMIA_REQUIRE(near(euler.y, 90.0, 1e-6));
  KIMIA_REQUIRE(near(euler.z, 0.0, 1e-6));
  // Writing degrees back turns the model the same way.
  KIMIA_REQUIRE(editor.setEntityEulerDegrees("Block_1", Vec3{0.0, 45.0, 0.0}));
  KIMIA_REQUIRE(near(editor.entityEulerDegrees("Block_1").y, 45.0, 1e-6));
  // Pitch tilts about the model's own X.
  KIMIA_REQUIRE(editor.setEntityEulerDegrees("Block_1", Vec3{0.0, 0.0, 0.0}));
  KIMIA_REQUIRE(editor.rotateEntity("Block_1", 0.0, kimia::kHalfPi));
  KIMIA_REQUIRE(near(editor.entityEulerDegrees("Block_1").x, 90.0, 1e-6));
  // Scaling doubles, then clamps like the Inspector's own nudge.
  KIMIA_REQUIRE(editor.scaleEntity("Block_1", 2.0));
  KIMIA_REQUIRE(near3(editor.entity("Block_1")->transform.scale, Vec3{2.0, 2.0, 2.0}));
  KIMIA_REQUIRE(editor.scaleEntity("Block_1", 100.0));
  KIMIA_REQUIRE(near(editor.entity("Block_1")->transform.scale.x, 10.0));
  KIMIA_REQUIRE(editor.scaleEntity("Block_1", 0.0001));
  KIMIA_REQUIRE(near(editor.entity("Block_1")->transform.scale.x, 0.1));
  // Refusals: unknown names, nonsense factors, cups (one size only).
  KIMIA_REQUIRE(!editor.rotateEntity("nope", 1.0, 0.0));
  KIMIA_REQUIRE(!editor.scaleEntity("nope", 2.0));
  KIMIA_REQUIRE(!editor.scaleEntity("Block_1", 0.0));
  KIMIA_REQUIRE(!editor.setEntityEulerDegrees("nope", Vec3{1.0, 2.0, 3.0}));
  KIMIA_REQUIRE(near3(editor.entityEulerDegrees("nope"), Vec3{0.0, 0.0, 0.0}));
  editor.createObject("hole", Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(!editor.scaleEntity("Hole_1", 2.0));
}

KIMIA_TEST(world_duplicate_and_rename) {
  WorldEditor editor = editorWithWorld();
  editor.createObject("block", Vec3{1.0, 0.0, 2.0});
  editor.setEntityColor("Block_1", Vec3{0.9, 0.1, 0.1});
  std::string copy;
  KIMIA_REQUIRE(editor.duplicateEntity("Block_1", copy));
  KIMIA_REQUIRE(copy == "Block_2");
  // Same shape, same spot, same colour — and the copy is selected.
  KIMIA_REQUIRE(near3(editor.entity("Block_2")->transform.position, Vec3{1.0, 0.5, 2.0}));
  KIMIA_REQUIRE(near3(editor.entity("Block_2")->color, Vec3{0.9, 0.1, 0.1}));
  KIMIA_REQUIRE(editor.selectedName() == "Block_2");
  KIMIA_REQUIRE(editor.physicsBoxCount() == 2U);

  KIMIA_REQUIRE(editor.renameEntity("Block_2", "Tower"));
  KIMIA_REQUIRE(editor.entity("Tower") != nullptr);
  KIMIA_REQUIRE(editor.entity("Block_2") == nullptr);
  KIMIA_REQUIRE(editor.selectedName() == "Tower");  // selection follows the rename
  // A renamed block is a decoration: it stops blocking until renamed back.
  KIMIA_REQUIRE(editor.physicsBoxCount() == 1U);
  KIMIA_REQUIRE(editor.renameEntity("Tower", "Block_2"));
  KIMIA_REQUIRE(editor.physicsBoxCount() == 2U);
  // Refusals: taken names, missing objects, and the structural three.
  KIMIA_REQUIRE(!editor.renameEntity("Block_2", "Block_1"));
  KIMIA_REQUIRE(!editor.renameEntity("nope", "Tower"));
  KIMIA_REQUIRE(!editor.duplicateEntity("nope", copy));
  editor.createObject("player", Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(!editor.renameEntity("Player", "Hero"));
  KIMIA_REQUIRE(!editor.renameEntity("Block_1", "Player"));
  KIMIA_REQUIRE(!editor.renameEntity("Ground", "Floor"));
}

KIMIA_TEST(world_pause_freezes_the_sim_but_not_the_menus) {
  WorldEditor editor = editorWithWorld();
  KIMIA_REQUIRE(editor.enterPlayMode());
  editor.setBallVelocity(Vec3{5.0, 0.0, 0.0});
  for (int i = 0; i < 10; ++i) editor.update(0.02);  // 5 fixed steps max per frame
  const Vec3 rolling = editor.ballPosition();
  KIMIA_REQUIRE(rolling.x > 0.5);  // it really moves
  // Paused: a whole second changes nothing, bit for bit.
  editor.setPaused(true);
  KIMIA_REQUIRE(editor.paused());
  editor.update(1.0);
  const Vec3 frozen = editor.ballPosition();
  KIMIA_REQUIRE(frozen.x == rolling.x && frozen.y == rolling.y && frozen.z == rolling.z);
  // Step advances exactly one frame while staying paused.
  editor.stepOnce(0.1);
  KIMIA_REQUIRE(editor.paused());
  KIMIA_REQUIRE(editor.ballPosition().x > frozen.x);
  editor.setPaused(false);
  editor.update(0.1);
  KIMIA_REQUIRE(editor.ballPosition().x > frozen.x);

  // The builder keeps working under pause: the ghost still moves.
  WorldEditor builder = editorWithWorld();
  builder.setPaused(true);
  builder.choose(0);  // catalog
  builder.choose(2);  // block
  builder.choose(1);  // medium -> Place
  builder.setMoveInput(1.0, 0.0);
  builder.update(0.5);
  KIMIA_REQUIRE(near(builder.ghostPosition().x, 1.0));
}

KIMIA_TEST(world_enter_play_mode_starts_running) {
  WorldEditor bare;
  KIMIA_REQUIRE(!bare.enterPlayMode());  // no world, no game
  WorldEditor editor = editorWithWorld();
  editor.setPaused(true);
  KIMIA_REQUIRE(editor.enterPlayMode());  // Unity's Play button
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.paused());  // Play always starts running
}

KIMIA_TEST(world_profile_density_reaches_live_ball_crates_and_world_file) {
  WorldEditor editor = editorWithWorld();
  addCrate(editor, Vec3{2.0, 0.5, 0.0});
  exitPlace(editor);
  KIMIA_REQUIRE(near(editor.crateMassKg("Crate_1"), 1.0));
  KIMIA_REQUIRE(near(editor.ballMassKg(), kimia::kWorldBallMass));
  editor.profileRef().ballDensity = 28.0;
  editor.profileRef().crateDensity = 600.0;
  editor.rebuildPhysicsForProfile();
  KIMIA_REQUIRE(near(editor.ballMassKg(), kimia::sphereMassFromSize(editor.world().ball.radius, 28.0)));
  KIMIA_REQUIRE(near(editor.crateMassKg("Crate_1"), 600.0));
  std::string text;
  KIMIA_REQUIRE(WorldIO::save(editor.world(), text));
  WorldData loaded;
  std::string error;
  KIMIA_REQUIRE(WorldIO::load(text, loaded, error));
  KIMIA_REQUIRE(text.find("# KIMIA scene v4\n") == 0U);
  KIMIA_REQUIRE(loaded.profile.ballDensity == 28.0);
  KIMIA_REQUIRE(loaded.profile.crateDensity == 600.0);
  kimia::BodyComponent body;
  body.kind = kimia::BodyKind::Dynamic;
  body.mass = 7.0;
  body.density = 500.0;
  KIMIA_REQUIRE(editor.setEntityBody("Crate_1", body));
  KIMIA_REQUIRE(editor.crateMassKg("Crate_1") == 7.0);
  body.mass = 0.0;
  KIMIA_REQUIRE(editor.setEntityBody("Crate_1", body));
  KIMIA_REQUIRE(near(editor.crateMassKg("Crate_1"), 500.0));
}

KIMIA_TEST(world_density_component_reloads_into_the_live_solver) {
  WorldEditor editor = editorWithWorld();
  addCrate(editor, Vec3{2.0, 0.5, 0.0});
  exitPlace(editor);
  kimia::BodyComponent body;
  body.kind = kimia::BodyKind::Dynamic;
  body.mass = 0.0;
  body.density = 500.0;
  KIMIA_REQUIRE(editor.setEntityBody("Crate_1", body));
  const std::string path = kimia::test::tmpPath("volume-mass-world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));
  WorldEditor loaded;
  KIMIA_REQUIRE(loaded.loadWorld(path, error));
  KIMIA_REQUIRE(loaded.crateMassKg("Crate_1") == editor.crateMassKg("Crate_1"));
  KIMIA_REQUIRE(near(loaded.crateMassKg("Crate_1"), 500.0));
  body.density = std::nan("");
  KIMIA_REQUIRE(!loaded.setEntityBody("Crate_1", body));
  KIMIA_REQUIRE(near(loaded.crateMassKg("Crate_1"), 500.0));
}

KIMIA_TEST(world_scene_mesh_body_prepares_same_geometry_as_rendered_saved_model) {
  kimia::AssetManager assets;
  assets.setProjectRoot("assets/street/props");
  const kimia::MeshData* source = assets.mesh("goal_small.obj");
  if (!source) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  EntityData model;
  model.name = "Imported goal"; model.meshFile = "goal_small.obj";
  model.transform.position = {2.0,1.0,-3.0}; model.transform.scale = {1.2,0.8,-1.1};
  model.transform.rotation = kimia::Quat::fromAxisAngle({0.0,1.0,0.0},0.5);
  kimia::Scene scene; scene.create(model);
  std::string text, error; kimia::Scene loaded;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene,text) && kimia::SceneIO::load(text,loaded,error));
  const EntityData* saved = loaded.get(loaded.find(model.name));
  KIMIA_REQUIRE(saved != nullptr);
  kimia::SceneMeshBody prepared;
  KIMIA_REQUIRE(kimia::prepareSceneMeshBody(assets,*saved,10.0,prepared,error));
  KIMIA_REQUIRE(error.empty() && prepared.shell.collider.triangleCount() == source->triangleCount());
  KIMIA_REQUIRE(near3(prepared.renderScale,model.transform.scale,1e-9));
  const Vec3 vertex = source->positions.at(source->indices.at(0));
  const Vec3 scaled{vertex.x*saved->transform.scale.x,vertex.y*saved->transform.scale.y,vertex.z*saved->transform.scale.z};
  const Vec3 expected = saved->transform.position + saved->transform.rotation.rotate(scaled);
  kimia::MeshSphereContact contact;
  KIMIA_REQUIRE(prepared.shell.collider.closestSphereContactAtPose({prepared.body.position,prepared.body.orientation},
                expected,0.001,0.0,contact) == kimia::MeshSweepStatus::Hit);
  KIMIA_REQUIRE((contact.point-expected).length() < 1e-6);
  kimia::TriangleMeshPose recovered;
  KIMIA_REQUIRE(kimia::meshShellModelPoseFromBody(prepared.shell,prepared.body,recovered));
  KIMIA_REQUIRE((recovered.position-saved->transform.position).length() < 1e-8);
}

KIMIA_TEST(world_scene_mesh_body_rejects_unsupported_models_atomically) {
  kimia::AssetManager assets;
  EntityData model; model.meshFile = "Tests/assets/cube.obj";
  kimia::SceneMeshBody result; result.renderScale = {7.0,8.0,9.0};
  std::string error;
  KIMIA_REQUIRE(!kimia::prepareSceneMeshBody(assets,model,0.0,result,error) && !error.empty());
  KIMIA_REQUIRE(result.renderScale.x == 7.0);
  model.meshFile = "Tests/assets/missing-mesh.obj";
  KIMIA_REQUIRE(!kimia::prepareSceneMeshBody(assets,model,1.0,result,error) && !error.empty());
  KIMIA_REQUIRE(result.renderScale.x == 7.0);
  model.meshFile = "Tests/assets/cube.obj";
  model.animations.push_back({});
  KIMIA_REQUIRE(!kimia::prepareSceneMeshBody(assets,model,1.0,result,error) && error.find("animated") != std::string::npos);
  model.animations.clear(); model.transform.rotation = {0.0,0.0,0.0,0.0};
  KIMIA_REQUIRE(!kimia::prepareSceneMeshBody(assets,model,1.0,result,error) && !error.empty());
  model.transform.rotation = {}; model.transform.scale.x = 0.0;
  KIMIA_REQUIRE(!kimia::prepareSceneMeshBody(assets,model,1.0,result,error) && !error.empty());
  KIMIA_REQUIRE(result.renderScale.x == 7.0);
  model.transform.scale = {2.0,2.0,2.0}; model.mesh = kimia::MeshKind::Sphere;
  KIMIA_REQUIRE(kimia::prepareSceneMeshBody(assets,model,1.0,result,error));
  KIMIA_REQUIRE(result.renderScale.x == 1.0 && result.renderScale.y == 1.0 && result.renderScale.z == 1.0);
}

KIMIA_TEST(world_scene_mesh_preparation_saved_model_drives_experimental_world_pose) {
  kimia::AssetManager assets;
  assets.setProjectRoot("assets/street/props");
  if (!assets.mesh("goal_small.obj")) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  EntityData model; model.name = "GoalMesh"; model.meshFile = "goal_small.obj";
  model.transform.position = {0.0,0.7,0.0};
  kimia::Scene scene; scene.create(model);
  std::string text, error; kimia::Scene loaded;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene,text) && kimia::SceneIO::load(text,loaded,error));
  const EntityData* restored = loaded.get(loaded.find(model.name));
  KIMIA_REQUIRE(restored != nullptr);
  kimia::SceneMeshBody prepared;
  KIMIA_REQUIRE(kimia::prepareSceneMeshBody(assets,*restored,10.0,prepared,error));
  kimia::PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter));
  world.addPlane(0.0);
  kimia::SphereBody ball; ball.position = {0.0,1.2,2.0}; ball.velocity.z = -8.0; ball.radius = 0.08;
  ball.rollingFriction = 0.0; ball.magnusFactor = 0.0;
  const kimia::u32 ballId = world.addSphere(ball);
  KIMIA_REQUIRE(world.configureMeshExperiment(ballId,prepared.shell,
    {restored->transform.position,restored->transform.rotation}) == kimia::MeshWorldStatus::Ready);
  KIMIA_REQUIRE(world.setMeshExperimentVelocity({}, {0.0,0.05,0.0}));
  kimia::u32 groundHits = 0U, meshHits = 0U;
  for (int i=0; i<150; ++i) {
    KIMIA_REQUIRE(world.advance(1.0/120.0) == 1U);
    groundHits += world.meshExperimentReport()->meshGroundImpacts;
    meshHits += world.meshExperimentReport()->meshBallImpacts;
  }
  kimia::TriangleMeshPose renderPose;
  KIMIA_REQUIRE(world.meshExperimentModelPose(renderPose));
  KIMIA_REQUIRE(groundHits > 0U && meshHits == 0U && world.sphere(ballId)->position.z < -1.0);
  KIMIA_REQUIRE(renderPose.position.y < restored->transform.position.y);
}

KIMIA_TEST(world_scene_mesh_saved_model_with_dynamic_box_in_experimental_world) {
  kimia::AssetManager assets; assets.setProjectRoot("assets/street/props");
  if (!assets.mesh("goal_small.obj")) { std::printf("SKIP: assets/street not next to the test runner\n"); return; }
  EntityData model; model.name = "GoalMesh"; model.meshFile = "goal_small.obj"; model.transform.position = {0.0,0.7,0.0};
  kimia::Scene scene; scene.create(model);
  std::string text, error; kimia::Scene loaded;
  KIMIA_REQUIRE(kimia::SceneIO::save(scene,text) && kimia::SceneIO::load(text,loaded,error));
  const EntityData* restored = loaded.get(loaded.find(model.name));
  KIMIA_REQUIRE(restored != nullptr);
  kimia::SceneMeshBody prepared;
  KIMIA_REQUIRE(kimia::prepareSceneMeshBody(assets,*restored,10.0,prepared,error));
  kimia::PhysicsWorld world;
  KIMIA_REQUIRE(world.removeCharacter(kimia::kPrimaryCharacter)); world.addPlane(0.0);
  kimia::SphereBody ball; ball.position = {0.0,1.2,2.0}; ball.velocity.z = -8.0; ball.radius = 0.08;
  ball.rollingFriction = 0.0; ball.magnusFactor = 0.0; const kimia::u32 ballId = world.addSphere(ball);
  kimia::DynamicBox box; box.position = {0.8,1.2,1.0}; box.velocity.z = -4.0;
  box.halfExtents = {0.1,0.2,0.1}; box.friction = 0.0; box.rollingFriction = 0.0;
  const kimia::u32 boxId = world.addDynamicBox(box);
  KIMIA_REQUIRE(world.configureMeshExperiment(ballId,prepared.shell,
    {restored->transform.position,restored->transform.rotation}) == kimia::MeshWorldStatus::Ready);
  kimia::u32 boxHits = 0U, ballHits = 0U, groundHits = 0U;
  for (int i=0; i<150; ++i) {
    const auto steps = world.advance(1.0/120.0);
    if (steps != 1U) std::printf("scene dynamic goal step=%d status=%d\n",i,static_cast<int>(world.meshExperimentStatus()));
    KIMIA_REQUIRE(steps == 1U);
    boxHits += world.meshExperimentReport()->meshDynamicBoxImpacts;
    ballHits += world.meshExperimentReport()->meshBallImpacts;
    groundHits += world.meshExperimentReport()->meshGroundImpacts;
  }
  kimia::TriangleMeshPose pose;
  KIMIA_REQUIRE(world.meshExperimentModelPose(pose));
  KIMIA_REQUIRE(boxHits > 0U && ballHits == 0U && groundHits > 0U && world.sphere(ballId)->position.z < -1.0);
  KIMIA_REQUIRE(world.dynamicBox(boxId)->velocity.z > -4.0 && pose.position.y < restored->transform.position.y);
}

// --- Stage 55: incremental physics sync ---

KIMIA_TEST(world_localized_edits_keep_physics_counts_and_ground_truth) {
  // A one-entity edit syncs that entity's bodies instead of rebuilding
  // the world (measured 18.5 ms per full rebuild at ~5000 entities;
  // a localized sync is microseconds). The observable contract is
  // unchanged: counts move exactly with the edit, and the ground probe
  // follows the collider through moves across ray-grid cells, resizes,
  // duplicates, deletes and renames across the name rules.
  WorldEditor editor = editorWithWorld();
  const kimia::usize boxes0 = editor.physicsBoxCount();
  const kimia::usize crates0 = editor.physicsDynamicCount();
  const auto probeTop = [&](kimia::f64 x, kimia::f64 z) {
    const WorldEditor::GroundHit hit = editor.groundBelow(Vec3{x, 10.0, z}, 20.0);
    return hit.hit ? hit.point.y : -1.0;
  };

  const std::string block = editor.createObject("block", Vec3{-6.0, 0.0, -6.0});
  KIMIA_REQUIRE(!block.empty());
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);
  KIMIA_REQUIRE(near(probeTop(-6.0, -6.0), 1.0, 1e-6));  // a 1 m block on the ground

  // Move it across the field: the old spot is bare plane again, the new
  // spot carries the block — in the destination ray-grid cells too.
  KIMIA_REQUIRE(editor.setEntityTransform(block, Vec3{6.0, 0.5, 6.0}, Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);
  KIMIA_REQUIRE(near(probeTop(-6.0, -6.0), 0.0, 1e-6));
  KIMIA_REQUIRE(near(probeTop(6.0, 6.0), 1.0, 1e-6));

  // Resize: the baked top follows the new scale.
  KIMIA_REQUIRE(editor.setEntityTransform(block, Vec3{6.0, 1.0, 6.0}, Vec3{2.0, 2.0, 2.0}));
  KIMIA_REQUIRE(near(probeTop(6.0, 6.0), 2.0, 1e-6));

  // Duplicate adds exactly one box; deleting the copy removes it.
  std::string dup;
  KIMIA_REQUIRE(editor.duplicateEntity(block, dup));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 2U);
  KIMIA_REQUIRE(editor.deleteEntity(dup));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);

  // A crate is a dynamic body: create/delete move the dynamic count,
  // never the static one.
  const std::string crate = editor.createObject("crate", Vec3{0.0, 0.0, -6.0});
  KIMIA_REQUIRE(!crate.empty());
  KIMIA_REQUIRE(editor.physicsDynamicCount() == crates0 + 1U);
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);
  KIMIA_REQUIRE(editor.deleteEntity(crate));
  KIMIA_REQUIRE(editor.physicsDynamicCount() == crates0);

  // Renaming across the name rules moves the collider with the name:
  // a block renamed to a decoration stops blocking; renamed back, it blocks.
  KIMIA_REQUIRE(editor.renameEntity(block, "Decor_1"));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0);
  KIMIA_REQUIRE(near(probeTop(6.0, 6.0), 0.0, 1e-6));
  KIMIA_REQUIRE(editor.renameEntity("Decor_1", "Block_7"));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);
  KIMIA_REQUIRE(near(probeTop(6.0, 6.0), 2.0, 1e-6));

  // Deleting the last block leaves no ghost collider behind.
  KIMIA_REQUIRE(editor.deleteEntity("Block_7"));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0);
  KIMIA_REQUIRE(near(probeTop(6.0, 6.0), 0.0, 1e-6));

  // A body component on a decoration makes exactly one solid, and
  // clearing it takes the solid away — through the same localized sync.
  const std::string cube = editor.createObject("cube", Vec3{0.0, 0.0, 3.0});
  KIMIA_REQUIRE(!cube.empty());
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0);
  kimia::BodyComponent solid;
  solid.kind = kimia::BodyKind::Static;
  KIMIA_REQUIRE(editor.setEntityBody(cube, solid));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0 + 1U);
  KIMIA_REQUIRE(editor.clearEntityBody(cube));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes0);
}

KIMIA_TEST(world_localized_sync_matches_a_fresh_full_rebuild) {
  // Stage 55 equivalence: after a flurry of localized edits — moves,
  // a resize, a rotation, a duplicate+delete, a crate move, an
  // IkIgnore panel, a body-component cube and a goal (which by design
  // takes the full-rebuild fallback) — the incrementally synced
  // physics must answer exactly like a freshly loaded world, which
  // rebuilds everything from scratch. Compared on body counts and a
  // grid of ground probes, so a stale or duplicated collider anywhere
  // (or a lost IkIgnore filter) shows up as a mismatch.
  WorldEditor editor = editorWithWorld();
  const std::string a = editor.createObject("block", Vec3{-6.0, 0.0, -6.0});
  const std::string b = editor.createObject("block", Vec3{-3.0, 0.0, -6.0});
  const std::string wall = editor.createObject("wall", Vec3{6.0, 0.0, -6.0});
  const std::string crate = editor.createObject("crate", Vec3{0.0, 0.0, 6.0});
  const std::string goal = editor.createObject("goal", Vec3{0.0, 0.0, -9.0});
  const std::string cube = editor.createObject("cube", Vec3{0.0, 0.0, 3.0});
  const std::string panel = editor.createObject("block", Vec3{0.0, 0.0, -3.0});
  KIMIA_REQUIRE(!a.empty() && !b.empty() && !wall.empty() && !crate.empty() && !goal.empty() &&
                !cube.empty() && !panel.empty());

  KIMIA_REQUIRE(editor.setEntityTransform(a, Vec3{3.0, 0.5, 3.0}, Vec3{1.0, 1.0, 1.0}));
  const EntityData* wallNow = editor.entity(wall);
  KIMIA_REQUIRE(wallNow != nullptr);
  KIMIA_REQUIRE(editor.setEntityTransform(wall, Vec3{-6.0, 0.5, 6.0}, wallNow->transform.scale));
  KIMIA_REQUIRE(editor.scaleEntity(b, 2.0));
  KIMIA_REQUIRE(editor.rotateEntity(b, 0.7, 0.0));
  KIMIA_REQUIRE(editor.setEntityTransform(crate, Vec3{-3.0, 0.3, 3.0}, editor.entity(crate)->transform.scale));
  std::string crateDup;
  KIMIA_REQUIRE(editor.duplicateEntity(crate, crateDup));
  KIMIA_REQUIRE(editor.deleteEntity(crateDup));
  const EntityData* goalNow = editor.entity(goal);
  KIMIA_REQUIRE(goalNow != nullptr);
  KIMIA_REQUIRE(editor.setEntityTransform(goal, Vec3{6.0, goalNow->transform.position.y, 9.0},
                                          goalNow->transform.scale));
  kimia::BodyComponent solid;
  solid.kind = kimia::BodyKind::Static;
  KIMIA_REQUIRE(editor.setEntityBody(cube, solid));
  KIMIA_REQUIRE(editor.setEntityTransform(cube, Vec3{3.0, 0.5, -3.0}, Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(editor.renameEntity(panel, "Block_IkIgnorePanel"));
  KIMIA_REQUIRE(editor.setEntityTransform("Block_IkIgnorePanel", Vec3{-3.0, 2.0, 3.0}, Vec3{2.0, 0.2, 2.0}));

  std::string text;
  KIMIA_REQUIRE(WorldIO::save(editor.world(), text));
  WorldEditor fresh;
  std::string error;
  KIMIA_REQUIRE(fresh.loadWorldText(text, error));

  KIMIA_REQUIRE(fresh.physicsBoxCount() == editor.physicsBoxCount());
  KIMIA_REQUIRE(fresh.physicsDynamicCount() == editor.physicsDynamicCount());
  for (kimia::f64 x = -9.0; x <= 9.0; x += 3.0) {
    for (kimia::f64 z = -9.0; z <= 9.0; z += 3.0) {
      const WorldEditor::GroundHit synced = editor.groundBelow(Vec3{x, 12.0, z}, 25.0);
      const WorldEditor::GroundHit rebuilt = fresh.groundBelow(Vec3{x, 12.0, z}, 25.0);
      KIMIA_REQUIRE(synced.hit == rebuilt.hit);
      if (synced.hit) {
        KIMIA_REQUIRE(near(synced.point.y, rebuilt.point.y, 1e-4));
        KIMIA_REQUIRE(near(synced.normal.y, rebuilt.normal.y, 1e-4));
      }
    }
  }
}

KIMIA_TEST(world_localized_edit_during_play_keeps_every_character) {
  // Stage 55: a full rebuild CLEARS the physics world, dropping every
  // character but the primary player; play re-spawns squads only on
  // the paths that remember to (kickoff/enterPlay). A localized edit
  // during play therefore syncs in place — the squad the AI is
  // steering keeps the very same character ids, while the edit itself
  // still lands (the probe follows the moved block).
  std::string error;
  WorldEditor editor;
  KIMIA_REQUIRE(editor.loadWorld("Worlds/street_iran.kimia", error));
  const std::string block = editor.createObject("block", Vec3{-6.0, 0.0, -6.0});
  KIMIA_REQUIRE(!block.empty());

  KIMIA_REQUIRE(editor.enterPlayMode());
  const kimia::usize before = editor.characterCount();
  KIMIA_REQUIRE(before > 1U);  // street football fields both squads
  const std::vector<kimia::u32> idsBefore = editor.characterIds();

  KIMIA_REQUIRE(editor.setEntityTransform(block, Vec3{6.0, 0.5, 6.0}, Vec3{1.0, 1.0, 1.0}));
  const std::string extra = editor.createObject("block", Vec3{0.0, 0.0, -6.0});
  KIMIA_REQUIRE(!extra.empty());
  KIMIA_REQUIRE(editor.deleteEntity(extra));

  KIMIA_REQUIRE(editor.characterCount() == before);
  KIMIA_REQUIRE(editor.characterIds() == idsBefore);
  const WorldEditor::GroundHit moved = editor.groundBelow(Vec3{6.0, 10.0, 6.0}, 20.0);
  KIMIA_REQUIRE(moved.hit && near(moved.point.y, 1.0, 1e-4));
}
