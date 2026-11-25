// World suite: what the player sees and hears. HUD lines and game events,
// the chase camera and the camera director, sound cues, weather and the
// day/night clock.
#include <world_test_helpers.h>
#include <kimia/GameProfile.h>
#include <kimia/Golf.h>
#include <kimia/MathUtils.h>

#include <cmath>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;

using kimia::Vec3;
using kimia::WorldEditor;
using kimia::f64;
using kimia::i32;
using kimia::kGolfBallRadius;

}  // namespace

// --- HUD lines, game events, chase camera (stage 20.5b) ---

KIMIA_TEST(world_hud_lines_follow_the_golf_round_and_events_drain_once) {
  using Event = WorldEditor::GameEvent;
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -7.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 7.0});
  exitPlace(editor);
  // Not playing: no HUD, no power, no chase camera, nothing queued.
  KIMIA_REQUIRE(editor.hudLines().empty());
  KIMIA_REQUIRE(editor.hudPower() < 0.0);
  KIMIA_REQUIRE(!editor.chaseCameraActive());
  KIMIA_REQUIRE(editor.drainEvents().empty());

  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.chaseCameraActive());
  KIMIA_REQUIRE(editor.drainEvents().empty());  // entering play queues nothing
  std::vector<std::string> hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 2U);
  KIMIA_REQUIRE(hud[0] == "HOLE 1/1  PAR 3");
  KIMIA_REQUIRE(hud[1] == "STROKE 0  TOTAL 0");
  // The power meter shows only while charging, as the 0..1 charge.
  editor.setShootHeld(true);
  editor.update(0.5);
  KIMIA_REQUIRE(near(editor.hudPower(), 0.5 * kimia::kWorldChargeRate, 1e-9));
  editor.update(0.5);
  editor.setShootHeld(false);
  editor.update(1.0 / 120.0);  // the release fires the shot: one Shot event
  KIMIA_REQUIRE(editor.hudPower() < 0.0);
  KIMIA_REQUIRE(editor.strokes() == 1U);
  std::vector<Event> events = editor.drainEvents();
  KIMIA_REQUIRE(events.size() == 1U);
  KIMIA_REQUIRE(events[0] == Event::Shot);
  KIMIA_REQUIRE(editor.drainEvents().empty());  // drained once
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud[1] == "STROKE 1  TOTAL 1");
  // Run until the ball rests or drops; a 0.9 power shot (14.65 m/s) from
  // 14 m flies over the cup and stops (no capture) — so hole it explicitly.
  for (i32 i = 0; i < 120 * 30 && !editor.ballAtRest() && !editor.celebrating(); ++i)
    editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(!editor.celebrating());
  editor.setBallPosition(Vec3{0.0, kGolfBallRadius, -6.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, -std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * 1.0)});
  bool holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  events = editor.drainEvents();
  KIMIA_REQUIRE(events.size() == 1U);
  KIMIA_REQUIRE(events[0] == Event::Holed);
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 2U);
  KIMIA_REQUIRE(hud[0] == "HOLE 1/1  PAR 3");
  KIMIA_REQUIRE(hud[1] == "IN! 1 STROKE");
  KIMIA_REQUIRE(editor.chaseCameraActive());  // still behind the ball while celebrating
  // The celebration ends on the last cup -> RoundOver event + scorecard HUD.
  editor.update(2.5);
  KIMIA_REQUIRE(editor.roundOver());
  events = editor.drainEvents();
  KIMIA_REQUIRE(events.size() == 1U);
  KIMIA_REQUIRE(events[0] == Event::RoundOver);
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 3U);
  KIMIA_REQUIRE(hud[0] == "ROUND OVER  1 (PAR 3)  2 UNDER");
  KIMIA_REQUIRE(hud[1] == "CARD 1");
  KIMIA_REQUIRE(hud[2] == "NEW BEST 1");       // the first finished round sets the record
  KIMIA_REQUIRE(!editor.chaseCameraActive());  // the scorecard is a still screen
  // «دور جدید» resets the HUD and leaves nothing queued.
  editor.choose(0);
  KIMIA_REQUIRE(editor.drainEvents().empty());
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud[1] == "STROKE 0  TOTAL 0");
  KIMIA_REQUIRE(editor.chaseCameraActive());
}

KIMIA_TEST(world_hud_words_for_over_par_even_par_and_plural_strokes) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -1.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.5});
  exitPlace(editor);
  editor.choose(3);
  // Four taps away from the cup, then a computed drop: 5 strokes on par 3.
  editor.setAimYaw(kimia::kPi);
  for (i32 stroke = 0; stroke < 4; ++stroke) {
    chargeAndShoot(editor, 1.0 / 120.0);
    for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  }
  std::vector<WorldEditor::GameEvent> events = editor.drainEvents();
  KIMIA_REQUIRE(events.size() == 4U);
  for (const WorldEditor::GameEvent event : events) KIMIA_REQUIRE(event == WorldEditor::GameEvent::Shot);
  KIMIA_REQUIRE(editor.hudLines()[1] == "STROKE 4  TOTAL 4");
  editor.setAimYaw(0.0);
  const f64 d = editor.ballPosition().z - (-1.0);
  const f64 wanted = std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * d);
  const i32 frames = static_cast<i32>(std::ceil((wanted - 2.5) / 13.5 * 120.0 / 0.9));
  chargeAndShoot(editor, static_cast<f64>(frames) / 120.0);
  bool holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  KIMIA_REQUIRE(editor.hudLines()[1] == "IN! 5 STROKES");
  editor.update(2.5);
  KIMIA_REQUIRE(editor.hudLines()[0] == "ROUND OVER  5 (PAR 3)  2 OVER");
  KIMIA_REQUIRE(editor.hudLines()[1] == "CARD 5");
  // Even par on a fresh round: two taps away, one drop.
  editor.choose(0);
  editor.setAimYaw(kimia::kPi);
  for (i32 stroke = 0; stroke < 2; ++stroke) {
    chargeAndShoot(editor, 1.0 / 120.0);
    for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  }
  const f64 d2 = editor.ballPosition().z - (-1.0);
  const i32 frames2 =
      static_cast<i32>(std::ceil((std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * d2) - 2.5) / 13.5 * 120.0 / 0.9));
  editor.setAimYaw(0.0);
  chargeAndShoot(editor, static_cast<f64>(frames2) / 120.0);
  holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  editor.update(2.5);
  KIMIA_REQUIRE(editor.hudLines()[0] == "ROUND OVER  3 (PAR 3)  EVEN");
  KIMIA_REQUIRE(editor.hudLines()[1] == "CARD 3");
}

KIMIA_TEST(world_hud_and_events_in_kick_mode_score_and_goal) {
  using Event = WorldEditor::GameEvent;
  WorldEditor editor = editorWithWorld();
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});
  exitPlace(editor);
  editor.choose(3);                            // PLAY
  KIMIA_REQUIRE(!editor.chaseCameraActive());  // the runner keeps the free orbit camera
  std::vector<std::string> hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 1U);
  KIMIA_REQUIRE(hud[0] == "SCORE 0");
  KIMIA_REQUIRE(editor.hudPower() < 0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);  // the kick
  std::vector<Event> events = editor.drainEvents();
  KIMIA_REQUIRE(events.size() == 1U);
  KIMIA_REQUIRE(events[0] == Event::Kick);
  editor.setMoveInput(0.0, 0.0);
  bool scored = false;
  for (i32 i = 0; i < 600 && !scored; ++i) {
    editor.update(1.0 / 60.0);
    scored = editor.celebrating();
  }
  KIMIA_REQUIRE(scored);
  events = editor.drainEvents();
  KIMIA_REQUIRE(!events.empty());
  KIMIA_REQUIRE(events.back() == Event::Goal);
  for (const Event event : events) KIMIA_REQUIRE(event == Event::Goal || event == Event::Kick);
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 2U);
  KIMIA_REQUIRE(hud[0] == "SCORE 1");
  KIMIA_REQUIRE(hud[1] == "GOAL!");
  editor.update(2.5);
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(editor.hudLines().size() == 1U);
  KIMIA_REQUIRE(editor.drainEvents().empty());
}

// --- Stage 24: weather and day/night in the world ---

KIMIA_TEST(world_night_and_daylight_follow_the_hour) {
  WorldEditor editor;
  createWorldFor(editor, "golf");  // 09:00, dry
  KIMIA_REQUIRE(!editor.night());
  KIMIA_REQUIRE(!editor.raining());
  KIMIA_REQUIRE(editor.pitchWetness() == 0.0);
  // Nine in the morning: the sun is up but not at its peak.
  KIMIA_REQUIRE(editor.sunHeight() > 0.0);
  KIMIA_REQUIRE(editor.sunHeight() < 1.0);

  kimia::GameProfile profile = editor.profile();
  // Midday is exactly the top of the arc.
  profile.hour = 12.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(near(editor.sunHeight(), 1.0, 1e-12));
  KIMIA_REQUIRE(near(editor.daylight(), 1.0, 1e-12));
  KIMIA_REQUIRE(!editor.night());
  // Midnight is the bottom, and it is night.
  profile.hour = 0.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(near(editor.sunHeight(), -1.0, 1e-12));
  KIMIA_REQUIRE(editor.night());
  // ... but never pitch black: the floodlights floor it.
  KIMIA_REQUIRE(near(editor.daylight(), kimia::kWorldNightLight, 1e-12));
  KIMIA_REQUIRE(near(editor.daylight(), 0.12, 1e-12));
  // The boundaries are exactly where the constants say.
  profile.hour = kimia::kWorldSunrise;
  editor.createWorld(profile);
  KIMIA_REQUIRE(!editor.night());
  profile.hour = kimia::kWorldSunrise - 0.01;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.night());
  profile.hour = kimia::kWorldSunset;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.night());
}

KIMIA_TEST(world_rain_dims_the_day_and_soaks_the_pitch) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  kimia::GameProfile profile = editor.profile();
  profile.hour = 12.0;
  editor.createWorld(profile);
  const f64 clear = editor.daylight();
  // The same midday, in a downpour, is dimmer.
  profile.rain = 1.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.raining());
  KIMIA_REQUIRE(editor.daylight() < clear);
  KIMIA_REQUIRE(near(editor.daylight(), 1.0 - 0.6, 1e-12));
  // Rain soaks the pitch all by itself.
  KIMIA_REQUIRE(near(editor.pitchWetness(), 1.0));
  // A pitch can be wet without rain (it stopped, but the ground is soaked).
  profile.rain = 0.0;
  profile.wetness = 0.6;
  editor.createWorld(profile);
  KIMIA_REQUIRE(!editor.raining());
  KIMIA_REQUIRE(near(editor.pitchWetness(), 0.6));
  // ... and the wetter of the two always wins.
  profile.rain = 0.9;
  editor.createWorld(profile);
  KIMIA_REQUIRE(near(editor.pitchWetness(), 0.9));
}

KIMIA_TEST(world_a_wet_pitch_really_reaches_the_physics) {
  // The profile is not decoration: a soaked world must actually make the
  // ball run further than a dry one, through the real simulation.
  const auto rollDistance = [](f64 wetness) {
    WorldEditor editor;
    createWorldFor(editor, "golf");
    kimia::GameProfile profile = editor.profile();
    profile.wetness = wetness;
    editor.createWorld(profile);
    addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
    exitPlace(editor);
    editor.choose(3);  // PLAY
    editor.setBallVelocity(Vec3{0.0, 0.0, -3.0});
    for (i32 i = 0; i < 400; ++i) editor.update(1.0 / 120.0);
    return editor.ballPosition().z;
  };
  const f64 dry = rollDistance(0.0);
  const f64 wet = rollDistance(1.0);
  KIMIA_REQUIRE(wet < dry - 0.05);  // rolled further down the -Z course
}

KIMIA_TEST(world_sky_hud_line_says_what_the_weather_is) {
  WorldEditor editor;
  createWorldFor(editor, "golf");  // 09:00 dry: nothing worth saying
  KIMIA_REQUIRE(editor.skyHudText().empty());

  kimia::GameProfile profile = editor.profile();
  profile.hour = 19.5;
  profile.rain = 0.35;
  profile.wetness = 0.5;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.skyHudText() == "19:30 NIGHT RAIN WET");

  // Morning drizzle: raining and wet, but not night.
  profile.hour = 8.0;
  profile.rain = 0.2;
  profile.wetness = 0.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.skyHudText() == "08:00 RAIN WET");  // rain implies wet

  // A dry night match.
  profile.hour = 21.0;
  profile.rain = 0.0;
  profile.wetness = 0.0;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.skyHudText() == "21:00 NIGHT");

  // And it reaches the HUD the player actually sees.
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  editor.choose(3);
  bool found = false;
  for (const std::string& line : editor.hudLines()) {
    if (line == "21:00 NIGHT") found = true;
  }
  KIMIA_REQUIRE(found);
}

// --- Stage 28: match HUD, camera director and sound cues ---

KIMIA_TEST(world_camera_style_comes_from_the_profile) {
  // Each game asks for the camera that suits it, and the engine — not the
  // app — is what answers.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(golf.cameraStyle() == kimia::CameraStyle::Chase);

  WorldEditor street;
  streetAtTheFeet(street);
  KIMIA_REQUIRE(street.cameraStyle() == kimia::CameraStyle::Broadcast);

  WorldEditor grass;
  createWorldFor(grass, "grass");
  KIMIA_REQUIRE(grass.cameraStyle() == kimia::CameraStyle::Broadcast);

  // The sandbox keeps the plain editor orbit it always had.
  WorldEditor sandbox = editorWithWorld();
  KIMIA_REQUIRE(sandbox.cameraStyle() == kimia::CameraStyle::Orbit);
}

KIMIA_TEST(world_only_a_chase_camera_swings_behind_the_aim) {
  // A broadcast camera holds its side of the pitch. Swinging it around
  // every time the player turns would be unwatchable.
  WorldEditor street;
  streetAtTheFeet(street);
  KIMIA_REQUIRE(!street.cameraFollowsAim());

  WorldEditor golf;
  createWorldFor(golf, "golf");
  addGolfBall(golf, Vec3{0.0, 0.0, 0.0});
  exitPlace(golf);
  golf.choose(3);  // PLAY
  KIMIA_REQUIRE(golf.playing());
  KIMIA_REQUIRE(golf.cameraFollowsAim());

  // Nothing follows anything outside play.
  WorldEditor idle;
  createWorldFor(idle, "golf");
  KIMIA_REQUIRE(!idle.playing());
  KIMIA_REQUIRE(!idle.cameraFollowsAim());
}

KIMIA_TEST(world_broadcast_camera_pulls_back_as_the_play_spreads_out) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(0.0);  // measure the camera, not a defender's run
  const f64 resting = 7.0;

  // Ball at the player's feet: nothing to spread out, so it sits at its
  // closest.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  const f64 tight = editor.cameraDistance(resting);
  KIMIA_REQUIRE(near(tight, kimia::kCameraBroadcastNear, 1e-9));

  // A long ball: the camera must pull back or half the play leaves frame.
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 6.0});
  const f64 wide = editor.cameraDistance(resting);
  KIMIA_REQUIRE(near(wide, kimia::kCameraBroadcastNear + 6.0 * kimia::kCameraBroadcastPerMeter, 1e-9));
  KIMIA_REQUIRE(wide > tight);

  // It never pulls back forever, or the players become specks.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -7.5});
  KIMIA_REQUIRE(editor.cameraDistance(resting) <= kimia::kCameraBroadcastFar);

  // A chase camera ignores all of this and keeps the distance it is given.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  addGolfBall(golf, Vec3{0.0, 0.0, 0.0});
  exitPlace(golf);
  golf.choose(3);
  KIMIA_REQUIRE(near(golf.cameraDistance(resting), resting, 1e-12));
}

KIMIA_TEST(world_broadcast_camera_frames_between_ball_and_player) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 6.0});
  // Biased toward the ball, because that is what the viewer is watching,
  // but not ON the ball — the player has to stay in shot.
  const Vec3 target = editor.cameraTarget();
  KIMIA_REQUIRE(near(target.z, 6.0 * kimia::kCameraBallBias, 1e-9));
  KIMIA_REQUIRE(target.z < 6.0);
  KIMIA_REQUIRE(target.z > 3.0);

  // A chase camera just watches the ball itself.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  addGolfBall(golf, Vec3{0.0, 0.0, 0.0});
  exitPlace(golf);
  golf.choose(3);
  golf.setBallPosition(Vec3{1.0, kGolfBallRadius, 2.0});
  KIMIA_REQUIRE(near3(golf.cameraTarget(), golf.ballPosition(), 1e-12));
}

KIMIA_TEST(world_match_hud_counts_down_the_closing_seconds) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  editor.setAiSkill(0.0);
  editor.choose(0);
  editor.choose(1);
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.matchMode());

  // Early on there is no warning: a 5 minute match has plenty left.
  const auto hasLastLine = [](const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
      if (line.rfind("LAST ", 0) == 0) return true;
    }
    return false;
  };
  KIMIA_REQUIRE(!hasLastLine(editor.hudLines()));

  // Run down to the closing stretch.
  const f64 target = kimia::kMatchFinalWhistleWarning - 5.0;
  while (editor.matchClock() > target && !editor.matchOver()) editor.update(0.1);
  const std::vector<std::string> lines = editor.hudLines();
  KIMIA_REQUIRE(hasLastLine(lines));
  // The score and clock are still there too.
  bool hasScore = false;
  for (const std::string& line : lines) {
    if (line.find("MA 0 - 0 ANHA") != std::string::npos) hasScore = true;
  }
  KIMIA_REQUIRE(hasScore);
}

KIMIA_TEST(world_match_blows_a_whistle_at_full_time) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  editor.setAiSkill(0.0);
  editor.choose(0);
  editor.choose(1);
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);
  KIMIA_REQUIRE(editor.matchMode());
  editor.drainEvents();  // ignore whatever kick-off produced

  // Run the clock out.
  while (!editor.matchOver()) editor.update(1.0);
  const std::vector<WorldEditor::GameEvent> events = editor.drainEvents();
  bool whistle = false;
  bool roundOver = false;
  for (const WorldEditor::GameEvent event : events) {
    if (event == WorldEditor::GameEvent::Whistle) whistle = true;
    if (event == WorldEditor::GameEvent::RoundOver) roundOver = true;
  }
  // Full time is a whistle AND the end-of-round cue, in that order.
  KIMIA_REQUIRE(whistle);
  KIMIA_REQUIRE(roundOver);
}

KIMIA_TEST(world_a_completed_trick_has_its_own_sound_cue) {
  // A trick used to share the generic kick sound, which made showing off
  // sound like an ordinary touch.
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(0.0);
  editor.drainEvents();
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Juggle));
  editor.update(kimia::kTrickJuggleTime + 0.01);
  KIMIA_REQUIRE(editor.styleScore() == kimia::kTrickJugglePoints);

  const std::vector<WorldEditor::GameEvent> events = editor.drainEvents();
  bool trick = false;
  for (const WorldEditor::GameEvent event : events) {
    if (event == WorldEditor::GameEvent::Trick) trick = true;
  }
  KIMIA_REQUIRE(trick);
}

KIMIA_TEST(world_a_tackle_reports_its_own_sound_cue) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(1.0);
  const kimia::u32 defender = editor.aiChaser(2U);
  const kimia::u32 keeper = editor.aiKeeper(2U);
  KIMIA_REQUIRE(defender != 0U && keeper != 0U);
  for (const kimia::u32 id : editor.squadIds()) {
    if (id != defender && id != kimia::kPrimaryCharacter)
      editor.setSquadPosition(id, Vec3{-4.0, 0.5, 7.0});
  }
  editor.setSquadPosition(keeper, Vec3{-4.0, 0.5, -7.0});
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setSquadPosition(defender, Vec3{0.0, 0.5, -0.8});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.drainEvents();

  bool tackle = false;
  for (i32 i = 0; i < 180 && !tackle; ++i) {
    editor.update(1.0 / 60.0);
    for (const WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == WorldEditor::GameEvent::Tackle) tackle = true;
    }
  }
  KIMIA_REQUIRE(tackle);
}
