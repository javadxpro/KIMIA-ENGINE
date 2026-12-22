// Tests for Engine/View: the pieces the frame loop used to do inline —
// input routing, the camera rig, the draw-list builder and the gameplay-event
// table. None of these need a window, a GL context or the software
// rasteriser, which is the whole reason they are in the engine.
#include <kimia/CameraController.h>
#include <kimia/GameplayEvents.h>
#include <kimia/InputRouter.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/SceneIO.h>
#include <kimia/MathUtils.h>
#include <kimia/Sky.h>
#include <kimia_test.h>

#ifndef KIMIA_ASSET_DIR
#error "KIMIA_ASSET_DIR must be defined by CMake"
#endif
#ifndef KIMIA_TEST_TMP
#error "KIMIA_TEST_TMP must be defined by CMake"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using kimia::test::near;
using kimia::test::tmpPath;

using kimia::AssetManager;
using kimia::CameraController;
using kimia::CameraInput;
using kimia::EntityData;
using kimia::GamepadAxis;
using kimia::InputState;
using kimia::Key;
using kimia::RenderScene;
using kimia::RenderSceneBuilder;
using kimia::RoutedInput;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::f64;

// The editor walked into the builder with the empty sandbox world, the same
// way Tests/include/world_test_helpers.h does it.
WorldEditor editorWithWorld() {
  WorldEditor editor;
  editor.choose(0);  // Main -> «کدام بازی؟»
  editor.choose(0);  // ground -> Builder
  return editor;
}

void createWorldFor(WorldEditor& editor, const char* profileName) {
  for (kimia::usize i = 0; i < editor.profileCount(); ++i) {
    if (editor.profileAt(i).name == profileName) {
      editor.createWorld(editor.profileAt(i));
      return;
    }
  }
}

// Every mesh a frame draws, in order. Two frames of an unchanged world must
// produce the same pointers: that is what "the frame copies no geometry"
// means, and it is the property the renderer's own caches rely on.
std::vector<const kimia::MeshData*> meshPointers(const RenderScene& scene) {
  std::vector<const kimia::MeshData*> pointers;
  pointers.reserve(scene.objects.size());
  for (const kimia::RenderObject& object : scene.objects) pointers.push_back(object.mesh);
  return pointers;
}

const std::string kAssets = std::string(KIMIA_ASSET_DIR) + "/";

// Test outputs go into the (gitignored) build directory, never into the
// source tree, wherever the binary is run from.

}  // namespace

// --- Gameplay events ---------------------------------------------------------

KIMIA_TEST(view_gameplay_event_table_covers_every_event) {
  using kimia::WorldEditor;
  const std::vector<kimia::GameplayEventInfo>& table = kimia::gameplayEvents();
  // One row per GameEvent in World.h. A pass and a keeper's save used to be
  // missing, which meant the two most common sounds in a football match were
  // silence; WorldSquadTests walks the enum and fails if a row is ever dropped.
  KIMIA_REQUIRE(table.size() == 10U);

  // Every entry answers both questions, and the two names are never empty —
  // an empty trigger would match every component with an empty trigger field.
  std::vector<std::string> cues;
  for (const kimia::GameplayEventInfo& info : table) {
    KIMIA_REQUIRE(info.trigger != nullptr && info.trigger[0] != '\0');
    KIMIA_REQUIRE(info.cue != nullptr && info.cue[0] != '\0');
    KIMIA_REQUIRE(std::string(kimia::soundCueFor(info.event)) == info.cue);
    KIMIA_REQUIRE(std::string(kimia::triggerFor(info.event)) == info.trigger);
    // The engine's own trigger naming is what the editor shows the user, so
    // the table must not invent a second spelling.
    KIMIA_REQUIRE(std::string(WorldEditor::eventTriggerName(info.event)) == info.trigger);
    cues.push_back(info.cue);
  }
  // Distinct cues: two events playing the same sound would make a goal sound
  // like a kick.
  std::sort(cues.begin(), cues.end());
  KIMIA_REQUIRE(std::adjacent_find(cues.begin(), cues.end()) == cues.end());

  // The sound bank has exactly one entry per event cue (so registering the
  // bank cannot leave an event silent) plus the menu's "click" — the one
  // sound no GameEvent raises.
  const auto bank = kimia::gameplaySoundBank();
  KIMIA_REQUIRE(bank.size() == cues.size() + 1U);
  for (const auto& entry : bank) {
    KIMIA_REQUIRE(!entry.first.empty());
    KIMIA_REQUIRE(!entry.second.empty());  // real WAV bytes
    if (entry.first == "click") continue;
    KIMIA_REQUIRE(std::find(cues.begin(), cues.end(), entry.first) != cues.end());
  }
}

KIMIA_TEST(view_ifs_sound_pack_backs_the_cues_with_commercial_wavs) {
  // Stage 38: the IFS SoundEffects table. Every entry names a cue the game
  // actually raises (plus the menu click) and a real pack file; entries that
  // share a cue are mixed at load, so the goal is the horn over the crowd.
  std::vector<std::string> cues;
  for (const kimia::GameplayEventInfo& info : kimia::gameplayEvents()) cues.push_back(info.cue);
  cues.push_back("click");
  const auto& table = kimia::gameplaySoundFiles();
  KIMIA_REQUIRE(!table.empty());
  std::vector<std::string> goalFiles;
  for (const kimia::GameplaySoundFile& entry : table) {
    KIMIA_REQUIRE(entry.cue != nullptr && entry.cue[0] != '\0');
    KIMIA_REQUIRE(entry.file != nullptr && entry.file[0] != '\0');
    KIMIA_REQUIRE(entry.gain > 0.0);
    const std::string file = entry.file;
    KIMIA_REQUIRE(file.size() > 4U && file.compare(file.size() - 4U, 4U, ".wav") == 0);
    KIMIA_REQUIRE(std::find(cues.begin(), cues.end(), entry.cue) != cues.end());
    if (std::string(entry.cue) == "goal") goalFiles.push_back(entry.file);
  }
  // The goal is the packed crowd moment: at least two sounds, mixed.
  KIMIA_REQUIRE(goalFiles.size() >= 2U);
}

KIMIA_TEST(view_pump_delivers_event_cues_and_fires_component_triggers) {
  // A golf world with a ball, a sound component bound to the "shot" trigger,
  // and one real shot: the pump must hand back the cue AND make the component
  // fire, which is what connects an event to a sound and to an animation with
  // no game code in between.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  KIMIA_REQUIRE(editor.hasWorld());
  KIMIA_REQUIRE(kimia::pumpGameplayEvents(editor).empty());  // nothing happened yet

  editor.choose(0);  // catalog
  editor.choose(1);  // ball -> Place
  editor.setGhostPosition(Vec3{0.0, 0.0, 3.0});
  editor.choose(0);  // place the ball
  editor.choose(1);  // back to the builder
  KIMIA_REQUIRE(editor.addEntitySound("Ground", kimia::SoundComponent{"kick", "shot", 1.0}));

  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.drainTriggeredSounds().empty());

  editor.setShootHeld(true);
  editor.update(0.5);
  editor.setShootHeld(false);
  editor.update(1.0 / 120.0);  // the release fires the shot

  const std::vector<const char*> cues = kimia::pumpGameplayEvents(editor);
  KIMIA_REQUIRE(cues.size() == 1U);
  KIMIA_REQUIRE(std::string(cues[0]) == "shot");
  // The component wired to "shot" fired on its own.
  const std::vector<std::string> triggered = editor.drainTriggeredSounds();
  KIMIA_REQUIRE(triggered.size() == 1U);
  KIMIA_REQUIRE(triggered[0] == "kick");
  // Draining is once: a second pump finds nothing and fires nothing.
  KIMIA_REQUIRE(kimia::pumpGameplayEvents(editor).empty());
  KIMIA_REQUIRE(editor.drainTriggeredSounds().empty());
}

// --- Input routing -----------------------------------------------------------

KIMIA_TEST(view_input_router_moves_the_player_and_reports_the_keys) {
  WorldEditor editor = editorWithWorld();
  InputState input;

  // Arrows drive movement intent, and Shift means "fine".
  input.setKeyDown(Key::Right, true);
  input.setKeyDown(Key::Up, true);
  input.setKeyDown(Key::Shift, true);
  RoutedInput routed = kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(near(routed.moveX, 1.0));
  KIMIA_REQUIRE(near(routed.moveZ, -1.0));
  KIMIA_REQUIRE(routed.fine);
  // The frame the keys go down they are an edge: their names reach the logic
  // (so a rule saying "when key right" fires) and the input map.
  KIMIA_REQUIRE(std::find(routed.pressedKeys.begin(), routed.pressedKeys.end(), "right") !=
                routed.pressedKeys.end());
  KIMIA_REQUIRE(std::find(routed.pressedKeys.begin(), routed.pressedKeys.end(), "up") !=
                routed.pressedKeys.end());
  KIMIA_REQUIRE(routed.moveX == 1.0);

  // The next frame the same keys are held, not pressed — and Shift, which is
  // a modifier rather than a key the logic listens for, is not in the list.
  input.endFrame();
  routed = kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(routed.pressedKeys.empty());
  KIMIA_REQUIRE(routed.heldKeys.size() == 2U);
  KIMIA_REQUIRE(std::find(routed.heldKeys.begin(), routed.heldKeys.end(), "right") != routed.heldKeys.end());
  KIMIA_REQUIRE(std::find(routed.heldKeys.begin(), routed.heldKeys.end(), "up") != routed.heldKeys.end());
  KIMIA_REQUIRE(near(routed.moveX, 1.0));  // a held key keeps moving
  KIMIA_REQUIRE(routed.fine);

  // A controller stick pushing further than the keys wins, which is what a
  // player expects when both are live.
  input.endFrame();
  input.setKeyDown(Key::Right, false);
  input.setKeyDown(Key::Up, false);
  input.setGamepadAxis(GamepadAxis::LeftX, -0.75);
  input.setGamepadAxis(GamepadAxis::LeftY, 0.5);
  routed = kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(near(routed.moveX, -0.75));
  KIMIA_REQUIRE(near(routed.moveZ, 0.5));

  // An edge is reported once: the key name in pressedKeys and in the logic.
  input.endFrame();
  input.setGamepadAxis(GamepadAxis::LeftX, 0.0);
  input.setGamepadAxis(GamepadAxis::LeftY, 0.0);
  input.setKeyDown(Key::J, true);
  routed = kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(std::find(routed.pressedKeys.begin(), routed.pressedKeys.end(), "j") !=
                routed.pressedKeys.end());
  input.endFrame();
  routed = kimia::routeEditorInput(editor, input, 1.0 / 60.0);  // still held, not pressed
  KIMIA_REQUIRE(routed.pressedKeys.empty());
}

KIMIA_TEST(view_input_router_handles_ball_control_and_transport) {
  WorldEditor editor = editorWithWorld();
  editor.createWorld(editor.profileAt(0));
  InputState input;

  // Hold C: the deliberate dribble, a level not an edge.
  input.setKeyDown(Key::C, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(editor.dribbleHeld());
  input.endFrame();
  input.setKeyDown(Key::C, false);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(!editor.dribbleHeld());

  // Curl is a held stick: q is left, e is right, and it survives until the
  // next shot takes it.
  input.endFrame();
  input.setKeyDown(Key::Q, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.curl(), -1.0));
  input.endFrame();
  input.setKeyDown(Key::Q, false);
  input.setKeyDown(Key::E, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.curl(), 1.0));
  input.endFrame();
  input.setKeyDown(Key::E, false);

  // Transport: Return starts play, Tab pauses it, Backspace steps a frame.
  input.setKeyDown(Key::Return, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(editor.playing());
  input.endFrame();
  input.setKeyDown(Key::Return, false);
  input.setKeyDown(Key::Tab, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(editor.paused());
  input.endFrame();
  input.setKeyDown(Key::Tab, false);
  input.setKeyDown(Key::Backspace, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  KIMIA_REQUIRE(editor.paused());  // still paused; one fixed step was taken
}

KIMIA_TEST(view_input_router_hands_the_camera_its_contract) {
  WorldEditor editor = editorWithWorld();
  InputState input;

  // In the editor the arrows orbit the rig, so the distance the user leaves
  // behind is the one to remember.
  KIMIA_REQUIRE(editor.cameraControlled());
  input.setKeyDown(Key::Right, true);
  RoutedInput routed = kimia::routeEditorInput(editor, input, 0.5);
  KIMIA_REQUIRE(routed.camera.handSet);
  KIMIA_REQUIRE(near(routed.camera.yawDelta, 1.1 * 0.5));
  KIMIA_REQUIRE(near(routed.camera.pitchDelta, 0.0));

  // q and e zoom in opposite directions, and they stay separate steps (the
  // order matters at the clamp).
  input.endFrame();
  input.setKeyDown(Key::Right, false);
  input.setKeyDown(Key::Q, true);
  routed = kimia::routeEditorInput(editor, input, 0.5);
  KIMIA_REQUIRE(routed.camera.zoomStepCount == 1);
  KIMIA_REQUIRE(near(routed.camera.zoomSteps[0], 1.0 / 1.2));

  input.endFrame();
  input.setKeyDown(Key::Q, false);
  input.setKeyDown(Key::E, true);
  input.addZoom(-1.0);  // a wheel notch in the same frame
  routed = kimia::routeEditorInput(editor, input, 0.5);
  KIMIA_REQUIRE(routed.camera.zoomStepCount == 2);
  KIMIA_REQUIRE(near(routed.camera.zoomSteps[0], 1.2));
  KIMIA_REQUIRE(near(routed.camera.zoomSteps[1], 1.2));
}

// --- Camera controller -------------------------------------------------------

KIMIA_TEST(view_camera_orbits_zooms_and_remembers_the_hand_set_distance) {
  CameraController camera;
  const f64 startDistance = camera.distance();
  KIMIA_REQUIRE(near(startDistance, kimia::OrbitCamera::kDefaultDistance));

  CameraInput input;
  input.yawDelta = 0.5;
  input.pitchDelta = 0.25;
  input.handSet = true;
  camera.applyInput(input);
  KIMIA_REQUIRE(near(camera.rig().yaw, 0.5));
  KIMIA_REQUIRE(near(camera.rig().pitch, kimia::OrbitCamera::kDefaultPitch + 0.25));
  KIMIA_REQUIRE(near(camera.restingDistance(), startDistance));

  // Zoom, then hand-set: the resting distance follows the rig.
  CameraInput zoom;
  zoom.zoom(2.0);
  zoom.handSet = true;
  camera.applyInput(zoom);
  KIMIA_REQUIRE(near(camera.distance(), startDistance * 2.0));
  KIMIA_REQUIRE(near(camera.restingDistance(), startDistance * 2.0));

  // Zoom steps apply in order and clamp like separate calls would.
  CameraController clamped;
  CameraInput out;
  out.zoom(0.01);  // far below the minimum: lands exactly on it
  out.zoom(1.2);   // ...and then steps back up from the clamp
  clamped.applyInput(out);
  KIMIA_REQUIRE(near(clamped.distance(), kimia::OrbitCamera::kMinDistance * 1.2));

  // Pitch is clamped and reset restores the overview.
  CameraInput tooFar;
  tooFar.pitchDelta = -10.0;
  camera.applyInput(tooFar);
  KIMIA_REQUIRE(near(camera.rig().pitch, kimia::OrbitCamera::kMinPitch));

  CameraInput back;
  back.reset = true;
  camera.applyInput(back);
  KIMIA_REQUIRE(near(camera.rig().yaw, 0.0));
  KIMIA_REQUIRE(near(camera.rig().pitch, kimia::OrbitCamera::kDefaultPitch));
}

KIMIA_TEST(view_camera_eye_stays_in_front_of_the_walls) {
  // The shipped alley demo: boards at x=±4 and z=±9 (inner faces ±3.75 and
  // ±8.75). The classic failure is the ball deep in the player's own half:
  // the orbit wants an eye at z≈+12 — behind Wall_front, wall in the face.
  WorldEditor editor;
  std::string error;
#if defined(KIMIA_SOURCE_DIR)
  const std::string path = std::string(KIMIA_SOURCE_DIR) + "/Worlds/street_kids.kimia";
#else
  const std::string path = "Worlds/street_kids.kimia";
#endif
  KIMIA_REQUIRE(editor.loadWorld(path, error));

  const Vec3 target{2.0, 0.2, 6.0};  // off the goal mouth: only the wall is in the way
  const Vec3 eye = editor.clampCameraEye(target, Vec3{2.0, 3.6, 12.0});
  KIMIA_REQUIRE(eye.z < 8.8);            // pulled in front of Wall_front
  KIMIA_REQUIRE(eye.y >= 0.25 - 1e-9);   // never under the ground

  // Mid-pitch the eye is left exactly where the player put it.
  const Vec3 midEye = editor.clampCameraEye(Vec3{0.0, 0.2, 0.0}, Vec3{0.0, 3.6, 7.0});
  KIMIA_REQUIRE(near(midEye.z, 7.0));
}

KIMIA_TEST(view_camera_walks_home_to_the_goal_after_a_free_look) {
  // A street game in play: the camera contract only exists while playing.
  WorldEditor editor;
  createWorldFor(editor, "street");
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);  // place
  editor.choose(1);  // Place -> «بازگشت»
  editor.choose(3);  // Builder -> PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.cameraHomeYaw().has_value());
  KIMIA_REQUIRE(near(*editor.cameraHomeYaw(), 0.0));

  CameraController camera;
  // The player takes a free look to the side...
  CameraInput look;
  look.yawDelta = 1.2;
  camera.applyInput(look);
  camera.update(editor, 0.5);
  KIMIA_REQUIRE(camera.rig().yaw > 1.0);  // still where they left it

  // ...lets go; after the short pause the camera eases back to the goal.
  for (int i = 0; i < 20; ++i) camera.update(editor, 0.5);
  KIMIA_REQUIRE(std::abs(camera.rig().yaw) < 0.2);
  // Home means behind the +Z end (the player's own goal), looking at −Z.
  KIMIA_REQUIRE(camera.eye().z > 0.0);
}

KIMIA_TEST(view_camera_view_and_pick_ray_come_from_the_same_rig) {
  WorldEditor editor = editorWithWorld();
  CameraController camera;
  CameraInput input;
  input.handSet = true;
  camera.applyInput(input);
  camera.update(editor, 1.0 / 60.0);

  // Pre-seed the lighting with values the world clock would have produced at
  // dusk. The camera must leave them exactly as they are: it owns the camera
  // and nothing else (RenderSceneBuilder sets the sun from kimia/Sky.h). It used
  // to hard-code a key light here, which overrode the world's hour on the way to
  // the renderer and made every night profile a sunny afternoon on screen. The
  // seed is deliberately NOT the RenderScene default, or a camera that quietly
  // wrote "the usual light" would still pass.
  RenderScene scene;
  scene.lightDirection = Vec3{0.2, -0.9, 0.15};
  scene.lightColor = Vec3{0.35, 0.4, 0.5};
  scene.ambient = 0.07;
  camera.applyTo(scene, 640, 480);
  KIMIA_REQUIRE(scene.cameraPosition.x == camera.eye().x);
  KIMIA_REQUIRE(scene.cameraPosition.y == camera.eye().y);
  KIMIA_REQUIRE(scene.cameraPosition.z == camera.eye().z);
  KIMIA_REQUIRE(scene.lightDirection.x == 0.2 && scene.lightDirection.y == -0.9 &&
                scene.lightDirection.z == 0.15);
  KIMIA_REQUIRE(scene.lightColor.x == 0.35 && scene.lightColor.y == 0.4 && scene.lightColor.z == 0.5);
  KIMIA_REQUIRE(scene.ambient == 0.07);

  // A tap on the picture is turned into a world position with the very same
  // matrices the frame was drawn with — otherwise picking would lag the view.
  const kimia::pick::Viewport viewport = camera.viewport(640, 480);
  for (kimia::i32 column = 0; column < 4; ++column) {
    for (kimia::i32 row = 0; row < 4; ++row) {
      KIMIA_REQUIRE(viewport.view.at(column, row) == scene.view.at(column, row));
      KIMIA_REQUIRE(viewport.projection.at(column, row) == scene.projection.at(column, row));
    }
  }
  KIMIA_REQUIRE(viewport.width == 640);
  KIMIA_REQUIRE(viewport.height == 480);
  KIMIA_REQUIRE(near(viewport.eye.x, camera.eye().x));

  // Determinism: the same inputs give bit-identical matrices, which is what
  // makes a replay of a camera move possible at all.
  CameraController again;
  CameraInput same;
  same.handSet = true;
  again.applyInput(same);
  again.update(editor, 1.0 / 60.0);
  RenderScene second;
  again.applyTo(second, 640, 480);
  for (kimia::i32 column = 0; column < 4; ++column) {
    for (kimia::i32 row = 0; row < 4; ++row) {
      KIMIA_REQUIRE(second.view.at(column, row) == scene.view.at(column, row));
      KIMIA_REQUIRE(second.projection.at(column, row) == scene.projection.at(column, row));
    }
  }
}

KIMIA_TEST(view_chase_camera_eases_toward_the_aim) {
  WorldEditor editor = editorWithWorld();
  editor.createWorld(editor.profileAt(0));
  CameraController camera;

  // A world that follows the aim: the rig has to close most of a 90 degree
  // gap in a second, without ever overshooting past the target.
  editor.setAimYaw(kimia::kPi * 0.5);
  const bool follows = editor.cameraFollowsAim();
  for (int frame = 0; frame < 60; ++frame) camera.update(editor, 1.0 / 60.0);
  if (follows) {
    KIMIA_REQUIRE(near(camera.yaw(), kimia::kPi * 0.5, 1e-3));
  } else {
    KIMIA_REQUIRE(near(camera.yaw(), 0.0, 1e-9));  // a broadcast camera stays put
  }
  // The target always tracks the world's own answer.
  const Vec3 wanted = editor.cameraTarget();
  KIMIA_REQUIRE(near(camera.target().x, wanted.x));
  KIMIA_REQUIRE(near(camera.target().y, wanted.y));
  KIMIA_REQUIRE(near(camera.target().z, wanted.z));
}

// --- Scene builder -----------------------------------------------------------

// The locomotion wiring, seen from the frame. The world test proves the pose
// is real; this proves the DRAW LIST uses it: a squad member with a skinned
// model and gait clips is emitted as a posed mesh, and the same world without
// those assets still emits the old jointed figures. Without this the picture
// could be right in the editor and wrong on the pitch.
KIMIA_TEST(view_squad_characters_are_drawn_from_their_gait_pose) {
  const std::string head =
      "# KIMIA scene v1\n"
      "# name GaitView\n"
      "# profile name sandbox\n"
      "# profile team 3\n"
      "# profile ai 0.6\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 12 1 12 color 0.1 0.35 0.12 rough 0.9\n"
      "e \"Player\" mesh cube pos 0 0.5 4 scale 1 1 1 color 0.9 0.9 0.9 rough 0.6\n";
  const std::string squad =
      "e \"Squad\" mesh cube pos 0 0 0 scale 1 1 1 meshfile \"Tests/assets/skinned_bar_gait.fbx\" "
      "color 0.25 0.45 0.95 rough 0.6 anim \"Idle\" \"idle\" loop 1.000000 "
      "anim \"Stride\" \"walk\" loop 1.000000 anim \"Stride\" \"run\" loop 1.000000\n";

  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);

  const auto draw = [&assets](const std::string& text) {
    const std::string path = tmpPath("view_gait_scene.kimia");
    std::FILE* file = std::fopen(path.c_str(), "wb");
    KIMIA_REQUIRE(file != nullptr);
    KIMIA_REQUIRE(std::fwrite(text.data(), 1U, text.size(), file) == text.size());
    std::fclose(file);
    WorldEditor editor;
    editor.setImportDirectory(KIMIA_ASSET_DIR);
    std::string error;
    KIMIA_REQUIRE(editor.loadWorld(path, error));
    KIMIA_REQUIRE(editor.enterPlayMode());
    for (kimia::i32 f = 0; f < 90; ++f) editor.update(1.0 / 60.0);
    RenderSceneBuilder builder(assets);
    RenderScene scene;
    builder.build(editor, scene);
    KIMIA_REQUIRE(!scene.objects.empty());
    return builder.report();
  };

  const kimia::SceneBuildReport plain = draw(head);
  KIMIA_REQUIRE(plain.posedCharacters == 0U);

  const kimia::SceneBuildReport posed = draw(head + squad);
  KIMIA_REQUIRE(posed.posedCharacters > 0U);
}

KIMIA_TEST(view_the_draw_list_takes_its_light_from_the_world_clock) {
  // The hour and the rain are in the profile, printed in the HUD, applied to
  // the physics and used by the offline renderer. The frame the player LOOKS
  // at has to agree with all of that, so the builder sets the key light and
  // the ambient fill from the same kimia/Sky.h model.
  AssetManager assets;
  WorldEditor editor;
  createWorldFor(editor, "golf");
  RenderSceneBuilder builder(assets);

  const auto lights = [&](kimia::f64 hour, kimia::f64 rain) {
    kimia::GameProfile profile = editor.profile();
    profile.hour = hour;
    profile.rain = rain;
    editor.createWorld(profile);
    RenderScene scene;
    builder.build(editor, scene);
    return scene;
  };

  // Clear noon: exactly the numbers every scene had before this existed.
  const RenderScene noon = lights(12.0, 0.0);
  KIMIA_REQUIRE(near(noon.lightColor.x, 1.0, 1e-12));
  KIMIA_REQUIRE(near(noon.lightColor.y, 1.0, 1e-12));
  KIMIA_REQUIRE(near(noon.lightColor.z, 1.0, 1e-12));
  KIMIA_REQUIRE(near(noon.ambient, 0.25, 1e-12));
  KIMIA_REQUIRE(noon.lightDirection.y < 0.0);  // the sun's light travels down
  KIMIA_REQUIRE(near(noon.lightDirection.length(), 1.0, 1e-12));

  // Midnight: no sun at all — the floodlit ambient is all there is, and the
  // direction is the one the shared model reports (the sun is below us).
  const RenderScene night = lights(0.0, 0.0);
  KIMIA_REQUIRE(night.lightColor.x == 0.0);
  KIMIA_REQUIRE(night.ambient < noon.ambient);
  KIMIA_REQUIRE(near(night.ambient, 0.25 * kimia::kWorldNightLight / kimia::kSkyPeak, 1e-12));
  KIMIA_REQUIRE(night.lightDirection.y > 0.0);

  // Rain dims the sun by the shared share, and never brightens it.
  const RenderScene wet = lights(12.0, 1.0);
  KIMIA_REQUIRE(near(wet.lightColor.x, 1.0 - kimia::kSkyRainDim, 1e-12));
  KIMIA_REQUIRE(wet.ambient < noon.ambient);

  // Morning and evening put the sun on opposite sides, like the ray tracer.
  const RenderScene morning = lights(8.0, 0.0);
  const RenderScene evening = lights(16.0, 0.0);
  KIMIA_REQUIRE(morning.lightDirection.x * evening.lightDirection.x < 0.0);

  // And the HUD agrees with the light: a night world says NIGHT.
  kimia::GameProfile profile = editor.profile();
  profile.hour = 0.0;
  profile.rain = 0.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.night());
}

KIMIA_TEST(view_per_frame_poses_are_flagged_dynamic_and_props_are_not) {
  // The GPU renderers cache uploads by mesh ADDRESS. A posed character is
  // rebuilt every frame into a map node that the allocator hands back at the
  // same address, so without a flag the GL/D3D11 paths drew the first pose
  // for ever (the software rasteriser, reading vertices directly, animated).
  // The builder is where the knowledge lives, so the builder sets the flag:
  // every posed draw is dynamic, nothing else is.
  const std::string text =
      "# KIMIA scene v1\n"
      "# name DynamicFlags\n"
      "# profile name sandbox\n"
      "# profile team 3\n"
      "# profile ai 0.6\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 12 1 12 color 0.1 0.35 0.12 rough 0.9\n"
      "e \"Player\" mesh cube pos 0 0.5 4 scale 1 1 1 color 0.9 0.9 0.9 rough 0.6\n"
      "e \"Crate_1\" mesh cube pos 2 0.5 2 scale 1 1 1 color 0.6 0.4 0.2 rough 0.8\n"
      "e \"Squad\" mesh cube pos 0 0 0 scale 1 1 1 meshfile \"Tests/assets/skinned_bar_gait.fbx\" "
      "color 0.25 0.45 0.95 rough 0.6 anim \"Idle\" \"idle\" loop 1.000000 "
      "anim \"Stride\" \"walk\" loop 1.000000 anim \"Stride\" \"run\" loop 1.000000\n";
  const std::string path = tmpPath("view_dynamic_flags.kimia");
  std::FILE* file = std::fopen(path.c_str(), "wb");
  KIMIA_REQUIRE(file != nullptr);
  KIMIA_REQUIRE(std::fwrite(text.data(), 1U, text.size(), file) == text.size());
  std::fclose(file);

  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  WorldEditor editor;
  editor.setImportDirectory(KIMIA_ASSET_DIR);
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
  RenderSceneBuilder builder(assets);
  RenderScene scene;

  // In the builder nothing is posed, so nothing is dynamic.
  builder.build(editor, scene);
  for (const kimia::RenderObject& object : scene.objects) KIMIA_REQUIRE(!object.dynamic);

  KIMIA_REQUIRE(editor.enterPlayMode());
  for (kimia::i32 f = 0; f < 90; ++f) editor.update(1.0 / 60.0);
  builder.build(editor, scene);
  const kimia::SceneBuildReport& report = builder.report();
  KIMIA_REQUIRE(report.posedCharacters > 0U);
  kimia::usize dynamicCount = 0U;
  for (const kimia::RenderObject& object : scene.objects) {
    if (object.dynamic) ++dynamicCount;
    // The primitives every frame shares are never dynamic.
    if (object.mesh == &builder.cubeMesh() || object.mesh == &builder.planeMesh() ||
        object.mesh == &builder.sphereMesh()) {
      KIMIA_REQUIRE(!object.dynamic);
    }
  }
  // Exactly the posed draws: one per posed character and posed entity.
  KIMIA_REQUIRE(dynamicCount == report.posedCharacters + report.posedEntities);

  // And the same again next frame: the flag follows the pose, not the frame
  // number. (Whether the rebuilt mesh lands at the same address is the
  // allocator's business — it does with glibc, it does not under ASan — so
  // that is deliberately NOT asserted here; the flag exists so that the
  // renderers never have to know.)
  editor.update(1.0 / 60.0);
  builder.build(editor, scene);
  kimia::usize dynamicAgain = 0U;
  for (const kimia::RenderObject& object : scene.objects) {
    if (object.dynamic) ++dynamicAgain;
  }
  KIMIA_REQUIRE(dynamicAgain == builder.report().posedCharacters + builder.report().posedEntities);
  KIMIA_REQUIRE(dynamicAgain == dynamicCount);
}

KIMIA_TEST(view_role_template_entities_are_hidden_while_the_match_runs) {
  // "Squad" (and "Keeper") are the entities the computer players read their
  // model and clips from. They used to be drawn as well, so every match with
  // a skinned squad had a frozen T-posed figure standing on the centre spot.
  // In the builder the template must stay visible (that is how it is edited);
  // in play it is a template, not a prop.
  const std::string text =
      "# KIMIA scene v1\n"
      "# name TemplateHidden\n"
      "# profile name sandbox\n"
      "# profile team 3\n"
      "# profile ai 0.6\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 12 1 12 color 0.1 0.35 0.12 rough 0.9\n"
      "e \"Player\" mesh cube pos 0 0.5 4 scale 1 1 1 color 0.9 0.9 0.9 rough 0.6\n"
      "e \"Squad\" mesh cube pos 0 0 0 scale 1 1 1 meshfile \"Tests/assets/skinned_bar_gait.fbx\" "
      "color 0.25 0.45 0.95 rough 0.6 anim \"Idle\" \"idle\" loop 1.000000\n";
  const std::string path = tmpPath("view_template_hidden.kimia");
  std::FILE* file = std::fopen(path.c_str(), "wb");
  KIMIA_REQUIRE(file != nullptr);
  KIMIA_REQUIRE(std::fwrite(text.data(), 1U, text.size(), file) == text.size());
  std::fclose(file);

  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  WorldEditor editor;
  editor.setImportDirectory(KIMIA_ASSET_DIR);
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
  RenderSceneBuilder builder(assets);
  RenderScene scene;

  // The template's own bind mesh is what the builder draws for it: the asset
  // manager's copy of the file, at a stable address.
  const kimia::assets::MeshAsset* asset = assets.meshAsset("Tests/assets/skinned_bar_gait.fbx");
  KIMIA_REQUIRE(asset != nullptr);
  const auto drawsBindMesh = [&]() {
    for (const kimia::RenderObject& object : scene.objects) {
      if (object.mesh == &asset->mesh) return true;
    }
    return false;
  };

  builder.build(editor, scene);
  KIMIA_REQUIRE(drawsBindMesh());  // builder: visible and selectable

  KIMIA_REQUIRE(editor.enterPlayMode());
  for (kimia::i32 f = 0; f < 30; ++f) editor.update(1.0 / 60.0);
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().posedCharacters > 0U);  // the squad is drawn from it...
  KIMIA_REQUIRE(!drawsBindMesh());                       // ...and it is not drawn itself
}

KIMIA_TEST(view_scene_builder_uses_the_asset_manager_and_never_reloads) {
  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  RenderSceneBuilder builder(assets);

  WorldEditor editor = editorWithWorld();
  editor.setImportDirectory(KIMIA_ASSET_DIR);
  std::string error;
  const std::string placed = editor.importModel("crate.obj", 1.0, error);
  KIMIA_REQUIRE(!placed.empty());
  KIMIA_REQUIRE(error.empty());

  RenderScene scene;
  builder.build(editor, scene);
  KIMIA_REQUIRE(!scene.objects.empty());
  KIMIA_REQUIRE(builder.report().objects == scene.objects.size());
  // The ground plus the crate.
  KIMIA_REQUIRE(scene.objects.size() >= 2U);
  // Exactly one trip to the disk for the model and its material table, and it
  // is the manager's parse rather than a second cache of the same file.
  KIMIA_REQUIRE(assets.stats().loads >= 1U);
  const kimia::u64 loadsAfterFirstBuild = assets.stats().loads;

  // A hundred frames of the same world: the draw list is rebuilt, but not one
  // file is opened again, and not one mesh is copied. This is the acceptance
  // criterion of phase 2 — the frame loop has no loading in its hot path.
  for (int frame = 0; frame < 100; ++frame) {
    RenderScene frameScene;
    builder.build(editor, frameScene);
    KIMIA_REQUIRE(frameScene.objects.size() == scene.objects.size());
    KIMIA_REQUIRE(meshPointers(frameScene) == meshPointers(scene));
  }
  KIMIA_REQUIRE(assets.stats().loads == loadsAfterFirstBuild);
  KIMIA_REQUIRE(assets.stats().hits > 0U);
  KIMIA_REQUIRE(assets.lastError().empty());
  KIMIA_REQUIRE(builder.failedAssets().empty());  // nothing failed: nothing to explain

  // The crate's geometry comes from the manager's own parse of the file: the
  // merged mesh, or one of the per-material sub-meshes of the same asset.
  const kimia::assets::MeshAsset* asset = assets.meshAsset("crate.obj");
  KIMIA_REQUIRE(asset != nullptr);
  bool foundModelMesh = false;
  for (const kimia::RenderObject& object : scene.objects) {
    if (object.mesh == &asset->mesh) foundModelMesh = true;
    for (const kimia::MeshData& sub : asset->subMeshes) {
      if (object.mesh == &sub) foundModelMesh = true;
    }
  }
  KIMIA_REQUIRE(foundModelMesh);
}

KIMIA_TEST(view_scene_builder_reports_a_model_it_cannot_read) {
  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  RenderSceneBuilder builder(assets);

  // A world whose assets did not travel with it. This is the realistic path:
  // a .kimia file saved on another machine, loaded here with its model and its
  // picture missing. (The editor itself refuses to attach a file it cannot
  // read, so this has to arrive from disk.)
  kimia::Scene worldScene;
  const kimia::EntityHandle ground = worldScene.create("Ground");
  kimia::EntityData* groundData = worldScene.get(ground);
  groundData->mesh = kimia::MeshKind::Plane;
  groundData->texture = "textures/ghost.png";
  const kimia::EntityHandle ghost = worldScene.create("Model_Ghost");
  kimia::EntityData* ghostData = worldScene.get(ghost);
  ghostData->meshFile = "models/ghost.fbx";
  KIMIA_REQUIRE(kimia::SceneIO::saveToFile(worldScene, tmpPath("view_missing.kimia")));

  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(tmpPath("view_missing.kimia"), error));

  RenderScene scene;
  builder.build(editor, scene);
  // The model entity is skipped, exactly as it always was, and the frame still
  // draws: an unreadable model is a smaller scene, not a crash and not a
  // stutter. The ground is there, without its picture.
  KIMIA_REQUIRE(scene.objects.size() == 1U);
  KIMIA_REQUIRE(scene.objects[0].texture == nullptr);
  KIMIA_REQUIRE(builder.report().missingAssets == 2U);
  const std::vector<std::string> missing = assets.missingAssets();
  KIMIA_REQUIRE(missing.size() == 2U);
  KIMIA_REQUIRE(missing[0] == "models/ghost.fbx");  // sorted: the model first
  KIMIA_REQUIRE(missing[1] == "textures/ghost.png");

  // The skip is explainable: which file, and what the manager said about it.
  const std::map<std::string, std::string> failed = builder.failedAssets();
  KIMIA_REQUIRE(failed.size() == 1U);
  KIMIA_REQUIRE(failed.count("models/ghost.fbx") == 1U);
  KIMIA_REQUIRE(failed.at("models/ghost.fbx").find("not found") != std::string::npos);

  // Ten more frames: still exactly two failures, still one object, same
  // pointers. A world whose assets moved does not become a world that stutters.
  const std::vector<const kimia::MeshData*> before = meshPointers(scene);
  for (int frame = 0; frame < 10; ++frame) {
    builder.build(editor, scene);
    KIMIA_REQUIRE(scene.objects.size() == 1U);
    KIMIA_REQUIRE(meshPointers(scene) == before);
  }
  KIMIA_REQUIRE(assets.stats().failures == 2U);
}

KIMIA_TEST(view_scene_builder_draws_the_ghost_the_markers_and_the_ball) {
  AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  RenderSceneBuilder builder(assets);

  WorldEditor editor = editorWithWorld();
  editor.createWorld(editor.profileAt(0));
  RenderScene scene;
  builder.build(editor, scene);
  const kimia::usize emptyStage = scene.objects.size();
  KIMIA_REQUIRE(emptyStage >= 1U);  // the ground of an empty project

  // The placement ghost appears while placing, one shape per object kind: it
  // is the only difference between the empty stage and this frame.
  editor.choose(0);  // catalog
  editor.choose(2);  // block
  editor.choose(1);  // size
  KIMIA_REQUIRE(editor.placing());
  editor.setGhostPosition(Vec3{1.0, 0.0, -1.0});
  RenderScene ghostScene;
  builder.build(editor, ghostScene);
  KIMIA_REQUIRE(ghostScene.objects.size() == emptyStage + 1U);

  // Place it, leave the placement screen and work on it: the eight corner
  // markers of the selected object show up on top of the object itself.
  editor.choose(0);  // place
  editor.choose(1);  // back to the builder
  editor.choose(1);  // builder -> manage (the hierarchy list)
  KIMIA_REQUIRE(editor.managedCount() == 1U);
  editor.choose(0);  // pick the placed block -> inspector (now something IS selected)
  KIMIA_REQUIRE(editor.managedName() == "Block_1");
  KIMIA_REQUIRE(editor.selectedEntity() != nullptr);
  RenderScene manageScene;
  builder.build(editor, manageScene);
  KIMIA_REQUIRE(manageScene.objects.size() == emptyStage + 1U + 8U);

  // The ball is drawn as soon as it exists, and follows the physics body
  // during play. A fresh editor: this part must not depend on the menu trail
  // above, and the builder is happy to serve a second world.
  WorldEditor ballEditor = editorWithWorld();
  ballEditor.createWorld(ballEditor.profileAt(0));
  ballEditor.choose(0);  // catalog
  ballEditor.choose(1);  // ball
  ballEditor.choose(0);  // the football
  ballEditor.setGhostPosition(Vec3{0.0, 0.0, 2.0});
  ballEditor.choose(0);  // place
  KIMIA_REQUIRE(ballEditor.world().scene.find("Ball") != 0);
  ballEditor.setBallPosition(Vec3{1.5, 0.2, -0.5});
  RenderScene ballScene;
  builder.build(ballEditor, ballScene);
  const Vec3 ball = ballEditor.ballPosition();
  bool ballDrawn = false;
  for (const kimia::RenderObject& object : ballScene.objects) {
    // The ball is the sphere primitive placed at the ball's own position.
    // Mat4 stores its translation in column 3 (see Mat4::translation).
    if (object.mesh == &builder.sphereMesh() && near(object.model.at(3, 0), ball.x, 1e-6) &&
        near(object.model.at(3, 2), ball.z, 1e-6)) {
      ballDrawn = true;
    }
  }
  KIMIA_REQUIRE(ballDrawn);
}

KIMIA_TEST(view_animated_materials_follow_player_and_squad_pose) {
  const std::string text =
      "# KIMIA scene v1\n# name SkinMaterials\n# profile name sandbox\n# profile team 3\n# profile ai 0.6\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 12 1 12\n"
      "e \"Player\" mesh cube pos 0 0.5 4 scale 1 1 1 color 1 1 1 "
      "meshfile \"Tests/assets/skinned_materials.fbx\" texture \"Tests/assets/2x3.png\" "
      "anim \"Idle\" \"idle\" loop 1 anim \"Stride\" \"walk\" loop 1 anim \"Stride\" \"run\" loop 1\n"
      "e \"Squad\" mesh cube pos 0 0 0 scale 1 1 1 color 1 1 1 "
      "meshfile \"Tests/assets/skinned_materials.fbx\" anim \"Idle\" \"idle\" loop 1 "
      "anim \"Stride\" \"walk\" loop 1 anim \"Stride\" \"run\" loop 1\n"
      "e \"Team1Slot0\" mesh cube pos 0 0 0 scale 1 1 1 color 1 1 1 "
      "meshfile \"Tests/assets/skinned_materials.fbx\" anim \"Idle\" \"idle\" loop 1 "
      "anim \"Stride\" \"walk\" loop 1 anim \"Stride\" \"run\" loop 1\n";
  const std::string path = tmpPath("view_skinned_materials.kimia");
  std::FILE* file = std::fopen(path.c_str(), "wb");
  KIMIA_REQUIRE(file != nullptr);
  KIMIA_REQUIRE(std::fwrite(text.data(), 1U, text.size(), file) == text.size());
  std::fclose(file);
  WorldEditor editor;
  editor.setImportDirectory(KIMIA_ASSET_DIR);
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
  KIMIA_REQUIRE(editor.enterPlayMode());
  for (kimia::i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  RenderSceneBuilder builder(editor.assetManager());
  RenderScene scene;
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().posedCharacters == editor.squadCount());
  kimia::usize red = 0U, blue = 0U, overrides = 0U, fullRed = 0U, fullBlue = 0U;
  for (const auto& object : scene.objects) {
    if (!object.dynamic) continue;
    KIMIA_REQUIRE(object.mesh != nullptr && object.mesh->isValid());
    if (object.mesh->materialName == "Red") {
      ++red; KIMIA_REQUIRE(object.color.x > 0.0 && object.color.z == 0.0);
      if (near(object.color.x, 1.0)) ++fullRed;
    } else if (object.mesh->materialName == "Blue") {
      ++blue; KIMIA_REQUIRE(object.color.z > 0.0 && object.color.x == 0.0);
      if (near(object.color.z, 1.0)) ++fullBlue;
    }
    else KIMIA_REQUIRE(false);
    if (object.texture != nullptr) ++overrides;
  }
  KIMIA_REQUIRE(red == editor.squadCount() && blue == editor.squadCount());
  KIMIA_REQUIRE(fullRed >= 2U && fullBlue >= 2U);  // human + individually authored slot
  KIMIA_REQUIRE(overrides == 2U);  // explicit texture on the human only, on both parts
  editor.update(1.0 / 60.0);
  builder.build(editor, scene);
  kimia::usize dynamic = 0U;
  for (const auto& object : scene.objects) if (object.dynamic) ++dynamic;
  KIMIA_REQUIRE(dynamic == editor.squadCount() * 2U);
}


KIMIA_TEST(view_ifs_full_pack_animated_materials_optional) {
  const char* game = std::getenv("KIMIA_IFS_GAME_DIR");
  if (game == nullptr || *game == '\0') {
    std::printf("SKIP: set KIMIA_IFS_GAME_DIR to test IFS materials\n");
    return;
  }
  WorldEditor editor;
  editor.setImportDirectory(game);
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(std::string(game) + "/Worlds/ifs_full.kimia", error));
  editor.setAiSkill(0.0);
  editor.update(1.0 / 60.0);
  const auto ids = editor.squadIds();
  KIMIA_REQUIRE(ids.size() == 12U);
  kimia::usize expectedVertices = 0U, expectedDraws = 0U, multiMaterial = 0U;
  for (const auto id : ids) {
    const auto* role = editor.characterRoleEntity(id);
    KIMIA_REQUIRE(role != nullptr);
    const auto* asset = editor.assetManager().skinned(role->meshFile);
    KIMIA_REQUIRE(asset != nullptr);
    kimia::MeshData pose;
    KIMIA_REQUIRE(editor.posedCharacterMesh(id, pose));
    std::vector<kimia::MeshData> parts;
    KIMIA_REQUIRE(kimia::assets::splitSkinnedMaterialGroups(pose, asset->materialGroups, parts));
    if (parts.size() > 1U) ++multiMaterial;
    std::printf("IFS material model %s: %zu groups\n", role->meshFile.c_str(), parts.size());
    expectedVertices += pose.positions.size();
    expectedDraws += parts.size();
  }
  KIMIA_REQUIRE(multiMaterial > 0U);
  RenderSceneBuilder builder(editor.assetManager());
  RenderScene scene;
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().posedCharacters == ids.size());
  KIMIA_REQUIRE(builder.report().reusedMaterialPoses == ids.size() - multiMaterial);
  kimia::usize draws = 0U, vertices = 0U, textures = 0U;
  for (const auto& object : scene.objects) if (object.dynamic) {
    KIMIA_REQUIRE(object.mesh != nullptr && object.mesh->isValid());
    ++draws;
    vertices += object.mesh->positions.size();
    if (object.texture != nullptr) ++textures;
  }
  KIMIA_REQUIRE(draws == expectedDraws);
  KIMIA_REQUIRE(vertices == expectedVertices);
  KIMIA_REQUIRE(textures > 0U);
  std::printf("IFS real-pack: %zu material draws, %zu textured, %zu posed vertices across 12 models\n",
              draws, textures, vertices);
}

KIMIA_TEST(view_animated_prop_uses_materials_and_stays_dynamic) {
  WorldEditor editor = editorWithWorld();
  editor.setImportDirectory(KIMIA_ASSET_DIR);
  std::string error;
  const std::string prop = editor.importModel("Tests/assets/skinned_materials.fbx", 1.0, error);
  KIMIA_REQUIRE(!prop.empty());
  editor.playClip("Tests/assets/skinned_materials.fbx", "Idle", prop);
  RenderSceneBuilder builder(editor.assetManager());
  RenderScene scene;
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().posedEntities == 1U);
  kimia::usize red = 0U, blue = 0U;
  for (const auto& object : scene.objects) if (object.dynamic) {
    if (object.mesh->materialName == "Red") ++red;
    if (object.mesh->materialName == "Blue") ++blue;
  }
  KIMIA_REQUIRE(red == 1U && blue == 1U);
}


KIMIA_TEST(view_one_material_pose_reuses_geometry) {
  // Use the reproducible two-material fixture but assign all faces to Red.
  std::ifstream input("Tests/assets/skinned_materials.fbx");
  KIMIA_REQUIRE(static_cast<bool>(input));
  std::ostringstream buffer;
  buffer << input.rdbuf();
  std::string text = buffer.str();
  const std::string original = "a: 0,1,0,1,0,1";
  const auto where = text.find(original);
  KIMIA_REQUIRE(where != std::string::npos);
  text.replace(where, original.size(), "a: 0,0,0,0,0,0");
  const std::string path = tmpPath("skinned_one_material.fbx");
  { std::ofstream file(path, std::ios::binary); file << text; }
  WorldEditor editor = editorWithWorld();
  std::string error;
  const std::string prop = editor.importModel(path, 1.0, error);
  KIMIA_REQUIRE(!prop.empty());
  editor.playClip(path, "Idle", prop);
  RenderSceneBuilder builder(editor.assetManager());
  RenderScene scene;
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().posedEntities == 1U);
  KIMIA_REQUIRE(builder.report().reusedMaterialPoses == 1U);
  kimia::usize dynamic = 0U;
  for (const auto& object : scene.objects) if (object.dynamic) {
    ++dynamic;
    KIMIA_REQUIRE(object.mesh->materialName == "Red" && object.mesh->isValid());
  }
  KIMIA_REQUIRE(dynamic == 1U);
  builder.build(editor, scene);
  KIMIA_REQUIRE(builder.report().reusedMaterialPoses == 1U);
}

KIMIA_TEST(view_arena_reload_does_not_reset_fighters_and_aim_keys_turn) {
  WorldEditor editor;createWorldFor(editor,"battleground");editor.setAiSkill(0);editor.choose(3);
  kimia::u32 enemy=0;
  for (const auto id:editor.squadIds()) if(editor.squadTeam(id)==2U) {enemy=id;break;}
  KIMIA_REQUIRE(enemy!=0U);
  editor.setSquadPosition(enemy,Vec3{6,0.5,1});editor.setPlayerPosition(Vec3{4,0.5,6});
  KIMIA_REQUIRE(editor.fire());const auto before=editor.squadPosition(enemy);
  InputState reload;reload.tap(Key::R);kimia::routeEditorInput(editor,reload,1.0/60.0);
  KIMIA_REQUIRE(editor.reloading(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(near(editor.squadPosition(enemy).x,before.x) && near(editor.squadPosition(enemy).z,before.z));
  const f64 yaw=editor.aimYaw();InputState aim;aim.setKeyDown(Key::Q,true);
  kimia::routeEditorInput(editor,aim,0.2);KIMIA_REQUIRE(editor.aimYaw()>yaw);
}

KIMIA_TEST(view_arena_camera_follows_the_player_not_the_ball) {
  WorldEditor editor;createWorldFor(editor,"battleground");editor.setAiSkill(0);editor.choose(3);
  editor.setPlayerPosition(Vec3{4,0.5,10});editor.setBallPosition(Vec3{-3,0.5,-7});
  const Vec3 target=editor.cameraTarget(),player=editor.playerPosition();
  KIMIA_REQUIRE(near(target.x,player.x) && near(target.z,player.z));
}

KIMIA_TEST(view_arena_touch_fire_tap_consumes_one_round) {
  WorldEditor editor;createWorldFor(editor,"battleground");editor.setAiSkill(0);editor.choose(3);
  const auto count=editor.ammo(kimia::kPrimaryCharacter);
  InputState input;input.tap(Key::F);kimia::routeEditorInput(editor,input,1.0/60.0);
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter)==count-1U);
}

KIMIA_TEST(view_safe_zone_draws_one_cached_ring_and_scales_with_radius) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=180;
  profile.safeZone={true,20,10,0,20,0};editor.createWorld(profile);editor.choose(3);
  AssetManager assets;RenderSceneBuilder builder(assets);RenderScene first;
  builder.build(editor,first);const kimia::RenderObject* ring=nullptr;
  for (const auto& object:first.objects) if(object.mesh && object.mesh->name=="SafeZoneRing") {
    KIMIA_REQUIRE(ring==nullptr);ring=&object;
  }
  KIMIA_REQUIRE(ring!=nullptr && ring->mesh->isValid() && ring->mesh->triangleCount()==128);
  KIMIA_REQUIRE(near(ring->model.at(0,0),20) && near(ring->model.at(2,2),20));
  const kimia::MeshData* geometry=ring->mesh;editor.update(10);RenderScene second;builder.build(editor,second);
  ring=nullptr;for(const auto& object:second.objects)if(object.mesh && object.mesh->name=="SafeZoneRing")ring=&object;
  KIMIA_REQUIRE(ring && ring->mesh==geometry && near(ring->model.at(0,0),15));
}

KIMIA_TEST(view_loot_pickup_hides_in_play_and_returns_to_builder) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const std::string item=editor.createObject("cube",Vec3{0,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));editor.choose(3);
  AssetManager assets;RenderSceneBuilder builder(assets);RenderScene before,after,restored;
  builder.build(editor,before);editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.01);builder.build(editor,after);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
  KIMIA_REQUIRE(before.objects.size()==after.objects.size()+1U);
  editor.backToMenu();builder.build(editor,restored);
  KIMIA_REQUIRE(editor.world().scene.find(item)!=kimia::kNullEntity);
  KIMIA_REQUIRE(!restored.objects.empty());
}

KIMIA_TEST(view_loot_medkit_tap_routes_only_when_unpaused) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,20};editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{0,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  editor.choose(3);kimia::u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setSquadPosition(enemy,Vec3{0,0.5,-2});editor.setPlayerPosition(Vec3{10,0.5,0});editor.update(1);
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.01);KIMIA_REQUIRE(editor.health(kimia::kPrimaryCharacter)==80U);
  InputState input;input.tap(Key::H);editor.setPaused(true);kimia::routeEditorInput(editor,input,0.01);
  KIMIA_REQUIRE(editor.health(kimia::kPrimaryCharacter)==80U);
  editor.setPaused(false);kimia::routeEditorInput(editor,input,0.01);
  KIMIA_REQUIRE(editor.health(kimia::kPrimaryCharacter)==100U && editor.lootInventory(kimia::kPrimaryCharacter).medkits==0U);
}

KIMIA_TEST(view_armor_pickup_disappears_only_after_collection) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));
  editor.choose(3);AssetManager assets;RenderSceneBuilder builder(assets);RenderScene before,after;
  builder.build(editor,before);editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);builder.build(editor,after);
  KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==50U && before.objects.size()==after.objects.size()+1U);
}

KIMIA_TEST(view_loot_drop_crate_appears_on_death_and_disappears_on_collection) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.lootDrops=true;profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;
  profile.damage=100;profile.matchSeconds=100;editor.createWorld(profile);editor.choose(3);
  kimia::u32 enemy=0;
  for(auto id:editor.squadIds())if(id!=kimia::kPrimaryCharacter){editor.setSquadPosition(id,Vec3{16,0.5,16});if(editor.squadTeam(id)==2U && !enemy)enemy=id;}
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.setAimYaw(0);
  KIMIA_REQUIRE(editor.fire());AssetManager assets;RenderSceneBuilder builder(assets);RenderScene first,second;
  builder.build(editor,first);
  auto crates=[](const RenderScene& scene) {
    kimia::usize count=0;
    for (const auto& obj:scene.objects) {
      if (near(obj.color.x,0.85) && near(obj.color.y,0.42) && near(obj.color.z,0.08)) ++count;
    }
    return count;
  };
  KIMIA_REQUIRE(crates(first)==1U);editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);builder.build(editor,second);
  KIMIA_REQUIRE(crates(second)==0U);
}

KIMIA_TEST(view_arena_tracer_is_transient_not_a_permanent_beam) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);editor.choose(3);
  KIMIA_REQUIRE(editor.fire());AssetManager assets;RenderSceneBuilder builder(assets);RenderScene first,second;
  builder.build(editor,first);editor.update(0.2);builder.build(editor,second);
  auto tracer=[](const RenderScene& scene){kimia::usize count=0;for(const auto& obj:scene.objects){
    if(near(obj.color.x,1.0) && near(obj.color.y,0.9) && near(obj.color.z,0.4))++count;}return count;};
  KIMIA_REQUIRE(tracer(first)==12U && tracer(second)==0U);
}
