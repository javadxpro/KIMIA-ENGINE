// World suite: golf on KIMIA World. Shot mode and hole scoring under the
// «golf» profile, the wind, and the best-round record.
#include <world_test_helpers.h>
#include <kimia/GameProfile.h>
#include <kimia/Golf.h>
#include <kimia/MathUtils.h>
#include <kimia/WorldIO.h>

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;
using kimia::test::tmpPath;

using kimia::BallType;
using kimia::EntityData;
using kimia::Vec3;
using kimia::WorldData;
using kimia::WorldEditor;
using kimia::WorldIO;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::kGolfBallRadius;
using kimia::kGolfBallRollingFriction;

}  // namespace

// ---------------------------------------------------------------------------
// Golf on KIMIA World: shot mode + hole scoring (profile «golf»).
// ---------------------------------------------------------------------------

KIMIA_TEST(world_golf_profile_builds_a_shot_mode_world) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  KIMIA_REQUIRE(editor.hasWorld());
  KIMIA_REQUIRE(editor.shotMode());
  KIMIA_REQUIRE(editor.holeScoring());
  KIMIA_REQUIRE(editor.menuTitle() == "MyWorld (گلف کیمیا) — سازنده");
  KIMIA_REQUIRE(near(editor.world().halfLength(), 12.0));
  KIMIA_REQUIRE(near(editor.world().halfWidth(), 5.0));
  KIMIA_REQUIRE(editor.world().ball.type == BallType::Accurate);
  KIMIA_REQUIRE(near(editor.world().ball.radius, kGolfBallRadius));
  KIMIA_REQUIRE(near(editor.world().ball.rollingFriction, kGolfBallRollingFriction));
  // The catalog now offers the cup; golf never asks which ball.
  editor.choose(0);
  const std::vector<std::string> catalog = editor.optionLabels();
  KIMIA_REQUIRE(catalog.size() == 9U);
  KIMIA_REQUIRE(catalog[7] == "سوراخ");
  KIMIA_REQUIRE(catalog[8] == "بازگشت");
  editor.choose(8);  // back to the builder
  addHole(editor, Vec3{0.0, 0.0, -7.0});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.holeCount() == 1U);
  const EntityData* hole = editor.world().scene.get(editor.world().scene.find("Hole_1"));
  KIMIA_REQUIRE(hole != nullptr);
  KIMIA_REQUIRE(near3(hole->transform.position, Vec3{0.0, kimia::kWorldHoleDepth * 0.5, -7.0}));
  KIMIA_REQUIRE(near(hole->transform.scale.x, kimia::kWorldHoleRadius * 2.0));
  KIMIA_REQUIRE(kimia::objectKindForName("Hole_1") == kimia::ObjectKind::Hole);
  KIMIA_REQUIRE(!kimia::isPhysicsObject(kimia::ObjectKind::Hole));  // the ball rolls over it
  KIMIA_REQUIRE(editor.physicsBoxCount() == 0U);
  // Shot-mode pads: aim left/right + hold-to-shoot; no jump.
  addGolfBall(editor, Vec3{0.0, 0.0, 7.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.playing());
  // Aim left/right, charge, and the two curl sticks (stage 23).
  const auto holds = editor.holdPad();
  KIMIA_REQUIRE(holds.size() == 5U);
  KIMIA_REQUIRE(holds[2].second == "space");
  const auto taps = editor.tapPad();
  KIMIA_REQUIRE(taps.size() == 2U);
  KIMIA_REQUIRE(taps[0].second == "r");
  KIMIA_REQUIRE(editor.menuTitle() == "نشانه بگیر (← →) و «شوت» را نگه دار");
  KIMIA_REQUIRE(editor.statsLine().find("| stroke 0 | power 0%") != std::string::npos);
}

KIMIA_TEST(world_golf_aim_charge_and_shot_use_the_profile_numbers) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addGolfBall(editor, Vec3{0.0, 0.0, 7.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.ballAtRest());
  KIMIA_REQUIRE(near(editor.aimYaw(), 0.0));
  KIMIA_REQUIRE(near3(editor.aimDirection(), Vec3{0.0, 0.0, -1.0}));
  // Holding «→» turns the aim clockwise at kWorldAimRate; the ball waits.
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 60; ++i) editor.update(1.0 / 120.0);  // 0.5 s
  editor.setMoveInput(0.0, 0.0);
  KIMIA_REQUIRE(near(editor.aimYaw(), -0.5 * kimia::kWorldAimRate, 1e-9));
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, 7.0}, 1e-6));
  editor.setAimYaw(0.0);
  // Charging: power climbs at kWorldChargeRate and wraps at 1.
  editor.setShootHeld(true);
  editor.update(0.5);
  KIMIA_REQUIRE(editor.charging());
  KIMIA_REQUIRE(near(editor.power(), 0.5 * kimia::kWorldChargeRate));
  KIMIA_REQUIRE(editor.menuTitle().rfind("شوت: رها کن تا بزنی — قدرت ", 0) == 0);
  editor.update(1.0);  // 0.45 + 0.9 = 1.35 -> wraps to 0.35
  KIMIA_REQUIRE(near(editor.power(), 1.35 - 1.0, 1e-9));
  // Release: the ball leaves at kickBase + power * kickSpeedScale along the aim.
  const f64 power = editor.power();
  editor.setShootHeld(false);
  editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(!editor.charging());
  KIMIA_REQUIRE(editor.strokes() == 1U);
  KIMIA_REQUIRE(!editor.ballAtRest());
  const f64 expected = 2.5 + power * 13.5;
  KIMIA_REQUIRE(near(editor.shotSpeed(power), expected));
  KIMIA_REQUIRE(editor.ballVelocity().z < 0.0);
  KIMIA_REQUIRE(near(editor.ballVelocity().x, 0.0, 1e-9));
  // One physics frame of rolling friction has already acted: speed is just under the launch speed.
  KIMIA_REQUIRE(editor.ballVelocity().length() < expected);
  KIMIA_REQUIRE(editor.ballVelocity().length() > expected - 0.1);
  // A rolling ball cannot be hit again: holding the button does nothing.
  editor.setShootHeld(true);
  editor.update(0.2);
  KIMIA_REQUIRE(!editor.charging());
  KIMIA_REQUIRE(editor.strokes() == 1U);
  editor.setShootHeld(false);
  KIMIA_REQUIRE(editor.statsLine().find("| stroke 1 |") != std::string::npos);
  // The ball comes to rest and the next shot starts from THERE (not the tee).
  for (i32 i = 0; i < 120 * 10 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.ballAtRest());
  const Vec3 rest = editor.ballPosition();
  KIMIA_REQUIRE(rest.z < 6.0);  // it moved a real distance down the fairway
  chargeAndShoot(editor, 0.2);  // a tap: power 0.18 -> ~4.9 m/s
  KIMIA_REQUIRE(editor.strokes() == 2U);
  editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.ballPosition().z < rest.z);  // continues from the rest spot
}

KIMIA_TEST(world_golf_reference_shot_holes_out_and_resets_strokes) {
  // The reference golf's proof shot: aim 0, power 0.61, tee 14 m from the cup.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -7.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 7.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setShootHeld(true);
  // 0.61 / 0.9 s of charging, in exact 1/120 steps (power accumulates per frame).
  f64 power = 0.0;
  while (power + kimia::kWorldChargeRate / 120.0 <= 0.61) {
    editor.update(1.0 / 120.0);
    power += kimia::kWorldChargeRate / 120.0;
  }
  KIMIA_REQUIRE(near(editor.power(), power, 1e-9));
  editor.setShootHeld(false);
  editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.strokes() == 1U);
  bool holed = false;
  for (i32 i = 0; i < 120 * 60; ++i) {
    editor.update(1.0 / 120.0);
    if (editor.celebrating()) {
      holed = true;
      break;
    }
    if (editor.ballAtRest()) break;  // stopped short: no capture
  }
  KIMIA_REQUIRE(holed);
  KIMIA_REQUIRE(editor.score() == 1U);
  KIMIA_REQUIRE(editor.menuTitle() == "رفت تو سوراخ! ضربه‌ها: 1");
  KIMIA_REQUIRE(editor.statsLine().find("| GOAL |") != std::string::npos);
  // While celebrating the ball sits in the cup.
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, -7.0}, 1e-9));
  editor.update(0.5);
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, -7.0}, 1e-9));
  // After the celebration on a one-cup course the round is over: the
  // scorecard screen (1 stroke on a par-3 cup = 2 under par), no pads.
  editor.update(2.0);
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(editor.roundOver());
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.strokes() == 0U);
  KIMIA_REQUIRE(editor.scorecard().size() == 1U);
  KIMIA_REQUIRE(editor.scorecard()[0] == 1U);
  KIMIA_REQUIRE(editor.totalStrokes() == 1U);
  KIMIA_REQUIRE(editor.par() == 3U);
  KIMIA_REQUIRE(editor.scoreToPar() == -2);
  KIMIA_REQUIRE(editor.menuTitle() == "پایان دور! 1 | جمع 1 | پار 3 | 2 زیر پار");
  const std::vector<std::string> endOptions = editor.optionLabels();
  KIMIA_REQUIRE(endOptions.size() == 2U);
  KIMIA_REQUIRE(endOptions[0] == "دور جدید");
  KIMIA_REQUIRE(endOptions[1] == "منو");
  KIMIA_REQUIRE(editor.holdPad().empty());
  KIMIA_REQUIRE(editor.tapPad().empty());
  KIMIA_REQUIRE(editor.statsLine().find("| ROUNDEND |") != std::string::npos);
  KIMIA_REQUIRE(editor.statsLine().find("| hole 1/1 | total 1 | par 3") != std::string::npos);
  // The ball stays in the cup while the scorecard is shown.
  editor.update(1.0);
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, -7.0}, 1e-9));
  // «دور جدید»: back to the tee, cup 1, a clean scorecard, zero strokes.
  editor.choose(0);
  KIMIA_REQUIRE(!editor.roundOver());
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.currentHole() == 0U);
  KIMIA_REQUIRE(editor.scorecard().empty());
  KIMIA_REQUIRE(editor.strokes() == 0U);
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, 7.0}, 1e-9));
  KIMIA_REQUIRE(editor.ballAtRest());
  KIMIA_REQUIRE(editor.statsLine().find("| hole 1/1 | total 0 | par 3") != std::string::npos);
}

KIMIA_TEST(world_golf_cup_needs_a_slow_ball) {
  // Constant-force rolling friction: a = (0.25 + 0.15) * g = 3.924 m/s^2, so a
  // ball launched at v from d metres reaches the cup at sqrt(v^2 - 2 a d).
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -7.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, -6.5});  // 0.5 m from the cup
  exitPlace(editor);
  editor.choose(3);  // PLAY
  // Too fast: 8 m/s arrives at ~7.75 m/s and rolls over (capture needs < 5 m/s).
  editor.setBallVelocity(Vec3{0.0, 0.0, -8.0});
  bool captured = false;
  for (i32 i = 0; i < 120 && !captured; ++i) {
    editor.update(1.0 / 120.0);
    captured = editor.celebrating();
  }
  KIMIA_REQUIRE(!captured);
  KIMIA_REQUIRE(editor.ballPosition().z < -7.3);  // it went past
  KIMIA_REQUIRE(editor.score() == 0U);
  // Gentle: 3 m/s arrives at ~2.26 m/s and drops in.
  editor.resetBall();
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, -6.5}, 1e-9));
  editor.setBallVelocity(Vec3{0.0, 0.0, -3.0});
  for (i32 i = 0; i < 240 && !captured; ++i) {
    editor.update(1.0 / 120.0);
    captured = editor.celebrating();
  }
  KIMIA_REQUIRE(captured);
  KIMIA_REQUIRE(editor.score() == 1U);
  // Too weak: 1 m/s stops after v^2 / (2a) = 0.127 m — short of the cup.
  WorldEditor weak;
  createWorldFor(weak, "golf");
  addHole(weak, Vec3{0.0, 0.0, -7.0});
  exitPlace(weak);
  addGolfBall(weak, Vec3{0.0, 0.0, -6.5});
  exitPlace(weak);
  weak.choose(3);
  weak.setBallVelocity(Vec3{0.0, 0.0, -1.0});
  for (i32 i = 0; i < 240; ++i) weak.update(1.0 / 120.0);
  KIMIA_REQUIRE(!weak.celebrating());
  KIMIA_REQUIRE(weak.ballAtRest());
  KIMIA_REQUIRE(near(weak.ballPosition().z, -6.5 - 1.0 / (2.0 * 0.40 * 9.81), 0.02));
  // Distance rule: passing 0.3 m beside the cup is not in (0.28 capture radius).
  WorldEditor beside;
  createWorldFor(beside, "golf");
  addHole(beside, Vec3{0.0, 0.0, -7.0});
  exitPlace(beside);
  addGolfBall(beside, Vec3{0.3, 0.0, -6.5});
  exitPlace(beside);
  beside.choose(3);
  beside.setBallVelocity(Vec3{0.0, 0.0, -3.0});
  bool besideCaptured = false;
  for (i32 i = 0; i < 480 && !besideCaptured; ++i) {
    beside.update(1.0 / 120.0);
    besideCaptured = beside.celebrating();
  }
  KIMIA_REQUIRE(!besideCaptured);
  KIMIA_REQUIRE(beside.ballPosition().z < -7.3);  // rolled past, beside the cup
  KIMIA_REQUIRE(beside.score() == 0U);
}

KIMIA_TEST(world_golf_world_file_keeps_mode_scoring_and_holes) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{1.5, 0.0, -5.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  const std::string path = tmpPath("golf_world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));
  std::string text;
  {
    std::ifstream file(path, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    text = buffer.str();
  }
  KIMIA_REQUIRE(text.find("# profile mode shot\n") != std::string::npos);
  KIMIA_REQUIRE(text.find("# profile scoring hole\n") != std::string::npos);
  KIMIA_REQUIRE(text.find("# profile par 3\n") != std::string::npos);
  KIMIA_REQUIRE(text.find("e \"Hole_1\" mesh sphere pos 1.5 0.01 -5") != std::string::npos);
  // Reload (no profile directory needed): still golf, still shot mode, cup intact.
  WorldEditor reloaded;
  reloaded.setProfileDirectory(tmpPath("no_such_profiles"));
  KIMIA_REQUIRE(reloaded.loadWorld(path, error));
  KIMIA_REQUIRE(reloaded.profile().name == "golf");
  KIMIA_REQUIRE(reloaded.shotMode());
  KIMIA_REQUIRE(reloaded.holeScoring());
  KIMIA_REQUIRE(reloaded.holeCount() == 1U);
  KIMIA_REQUIRE(reloaded.managedCount() == 0U);  // (manage list is built on demand)
  // Byte-identical save of the reload.
  std::string again;
  KIMIA_REQUIRE(WorldIO::save(reloaded.world(), again));
  KIMIA_REQUIRE(again == text);
  // A pre-stage-20 world file (no mode/scoring lines) is a kick/gate world.
  WorldEditor old;
  const std::string oldPath = tmpPath("old_kick_world.kimia");
  {
    std::ofstream file(oldPath, std::ios::binary);
    file << "# KIMIA scene v1\n# world name Old\n# profile name street\n"
         << "e \"Ground\" mesh plane pos 0 0 0 scale 5 1 16 color 0.3 0.3 0.32 rough 0.95\n";
  }
  KIMIA_REQUIRE(old.loadWorld(oldPath, error));
  KIMIA_REQUIRE(!old.shotMode());
  KIMIA_REQUIRE(!old.holeScoring());
  KIMIA_REQUIRE(old.par() == 3U);  // default rating when the file predates `par`
}

KIMIA_TEST(world_golf_course_plays_the_cups_in_order_and_ends_with_a_scorecard) {
  // Three cups placed out of order (Hole_2's spot first) — the course order
  // is by NAME NUMBER, not by placement order or position.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -4.0});  // Hole_1
  exitPlace(editor);
  addHole(editor, Vec3{2.0, 0.0, -4.0});  // Hole_2
  exitPlace(editor);
  addHole(editor, Vec3{2.0, 0.0, 4.0});  // Hole_3
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.holeCount() == 3U);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.currentHole() == 0U);
  KIMIA_REQUIRE(editor.currentHoleName() == "Hole_1");
  KIMIA_REQUIRE(editor.menuTitle() == "سوراخ 1 از 3 — نشانه بگیر (← →) و «شوت» را نگه دار");
  KIMIA_REQUIRE(editor.statsLine().find("| hole 1/3 | total 0 | par 3") != std::string::npos);

  // Cup 1: a gentle roll straight down -Z from 6 -> -4 (10 m). Hole_2 is
  // never on this line, so nothing else can capture. Two strokes: the first
  // stops short, the second drops.
  editor.setBallVelocity(Vec3{0.0, 0.0, -6.0});  // stops after 36 / (2 * 3.924) = 4.59 m
  for (i32 i = 0; i < 120 * 10 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.ballAtRest());
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(near(editor.ballPosition().z, 6.0 - 36.0 / (2.0 * 0.40 * 9.81), 0.05));
  // (setBallVelocity is a test hook, not a stroke; count real strokes via shots)
  editor.setAimYaw(0.0);
  chargeAndShoot(editor, 0.2);  // stroke 1: power 0.18 -> 4.93 m/s -> ~3.1 m, short of the cup
  KIMIA_REQUIRE(editor.strokes() == 1U);
  for (i32 i = 0; i < 120 * 10 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(!editor.celebrating());
  const f64 remaining = editor.ballPosition().z - (-4.0);
  KIMIA_REQUIRE(remaining > 0.5);
  // Stroke 2: exactly the speed that arrives at 2 m/s: v = sqrt(2^2 + 2 a d).
  const f64 arrive = std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * remaining);
  editor.setBallVelocity(Vec3{0.0, 0.0, -arrive});
  bool holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  KIMIA_REQUIRE(editor.score() == 1U);
  KIMIA_REQUIRE(editor.menuTitle() ==
                "رفت تو سوراخ! ضربه‌ها: 1 — بعدی: سوراخ 2");
  editor.update(2.5);  // celebration over -> cup 2, played from cup 1's spot
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(!editor.roundOver());
  KIMIA_REQUIRE(editor.currentHole() == 1U);
  KIMIA_REQUIRE(editor.currentHoleName() == "Hole_2");
  KIMIA_REQUIRE(editor.scorecard().size() == 1U);
  KIMIA_REQUIRE(editor.scorecard()[0] == 1U);
  KIMIA_REQUIRE(editor.strokes() == 0U);
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, -4.0}, 1e-9));
  KIMIA_REQUIRE(editor.ballAtRest());
  KIMIA_REQUIRE(editor.menuTitle() == "سوراخ 2 از 3 — نشانه بگیر (← →) و «شوت» را نگه دار");

  // Cup 2 is 2 m along +X. Rolling THROUGH Hole_1's spot first (we start on
  // it) proves a non-current cup does not capture: roll away and back.
  editor.setBallVelocity(Vec3{0.0, 0.0, 2.0});  // away, +Z; stops after 0.51 m
  for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(!editor.celebrating());
  const Vec3 offCup = editor.ballPosition();
  KIMIA_REQUIRE(offCup.z > -3.6);
  // Back over Hole_1 (current is Hole_2): must roll through, not drop.
  editor.setBallVelocity(
      Vec3{0.0, 0.0, -3.0});  // arrives at Hole_1 at ~2.2 m/s, slow enough to be captured IF it counted
  for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(editor.ballPosition().z < -4.3);  // went past Hole_1
  KIMIA_REQUIRE(editor.currentHole() == 1U);
  // Now hole cup 2 from wherever we are: aim straight at it with a slow arrival.
  const Vec3 from = editor.ballPosition();
  const f64 dx = 2.0 - from.x;
  const f64 dz = -4.0 - from.z;
  const f64 dist = std::sqrt(dx * dx + dz * dz);
  const f64 v2 = std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * dist);
  editor.setBallVelocity(Vec3{dx / dist * v2, 0.0, dz / dist * v2});
  holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  editor.update(2.5);
  KIMIA_REQUIRE(editor.currentHole() == 2U);
  KIMIA_REQUIRE(editor.currentHoleName() == "Hole_3");
  KIMIA_REQUIRE(editor.scorecard().size() == 2U);
  KIMIA_REQUIRE(editor.scorecard()[1] == 0U);  // (hook-driven: no real stroke on cup 2)

  // Cup 3: 8 m up +Z from cup 2. Two real strokes then a computed drop.
  editor.setAimYaw(kimia::kPi);  // aim toward +Z
  KIMIA_REQUIRE(near3(editor.aimDirection(), Vec3{0.0, 0.0, 1.0}, 1e-9));
  chargeAndShoot(editor, 0.2);
  for (i32 i = 0; i < 120 * 10 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  chargeAndShoot(editor, 0.2);
  for (i32 i = 0; i < 120 * 10 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.strokes() == 2U);
  KIMIA_REQUIRE(!editor.celebrating());
  const Vec3 at = editor.ballPosition();
  const f64 left = 4.0 - at.z;
  KIMIA_REQUIRE(left > 0.3);
  KIMIA_REQUIRE(near(at.x, 2.0, 1e-6));
  editor.setBallVelocity(Vec3{0.0, 0.0, std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * left)});
  holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  KIMIA_REQUIRE(editor.menuTitle() == "رفت تو سوراخ! ضربه‌ها: 2");  // last cup: no «بعدی»
  editor.update(2.5);
  // Round over: 1 + 0 + 2 = 3 strokes on a par 9 course = 6 under.
  KIMIA_REQUIRE(editor.roundOver());
  KIMIA_REQUIRE(editor.scorecard().size() == 3U);
  KIMIA_REQUIRE(editor.totalStrokes() == 3U);
  KIMIA_REQUIRE(editor.scoreToPar() == -6);
  KIMIA_REQUIRE(editor.scorecardText() == "1 0 2 | جمع 3 | پار 9 | 6 زیر پار");
  KIMIA_REQUIRE(editor.menuTitle() == "پایان دور! 1 0 2 | جمع 3 | پار 9 | 6 زیر پار");
  KIMIA_REQUIRE(editor.statsLine().find("| hole 3/3 | total 3 | par 3") != std::string::npos);
  KIMIA_REQUIRE(editor.score() == 3U);
  // «منو» leaves to the builder; PLAY again starts a fresh round at cup 1.
  editor.choose(1);
  KIMIA_REQUIRE(!editor.playing());
  editor.choose(3);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.currentHole() == 0U);
  KIMIA_REQUIRE(editor.scorecard().empty());
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kGolfBallRadius, 6.0}, 1e-9));
}

KIMIA_TEST(world_golf_scorecard_words_over_and_even_par) {
  // The scorecard wording for over par and even par (under par is covered
  // by the course test), and the course-less edge: no cup = no capture.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -1.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.5});
  exitPlace(editor);
  editor.choose(3);
  // Four taps that never reach (aim away from the cup), then drop it: 5 strokes on par 3.
  editor.setAimYaw(kimia::kPi);  // +Z, away from the cup; the field edge clamps the ball
  for (i32 stroke = 0; stroke < 4; ++stroke) {
    chargeAndShoot(editor, 1.0 / 120.0);  // the weakest tap: 2.5 m/s
    for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  }
  KIMIA_REQUIRE(editor.strokes() == 4U);
  KIMIA_REQUIRE(!editor.celebrating());
  editor.setAimYaw(0.0);
  const f64 d = editor.ballPosition().z - (-1.0);
  KIMIA_REQUIRE(near(editor.ballPosition().x, 0.0, 1e-6));
  // The 5th stroke is real: pick the charge time whose speed arrives slowly.
  // speed = 2.5 + power * 13.5, power = frames / 120 * 0.9.
  const f64 wanted = std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * d);
  const f64 power = (wanted - 2.5) / 13.5;
  KIMIA_REQUIRE(power > 0.0);
  const i32 frames = static_cast<i32>(std::ceil(power * 120.0 / 0.9));
  chargeAndShoot(editor, static_cast<f64>(frames) / 120.0);
  KIMIA_REQUIRE(editor.strokes() == 5U);
  bool holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  editor.update(2.5);
  KIMIA_REQUIRE(editor.roundOver());
  KIMIA_REQUIRE(editor.scorecardText() == "5 | جمع 5 | پار 3 | 2 بالای پار");
  // Even par: a fresh round holed in exactly 3 (two taps away, one computed drop).
  editor.choose(0);  // دور جدید
  KIMIA_REQUIRE(editor.scorecard().empty());
  editor.setAimYaw(kimia::kPi);
  for (i32 stroke = 0; stroke < 2; ++stroke) {
    chargeAndShoot(editor, 1.0 / 120.0);
    for (i32 i = 0; i < 120 * 5 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
  }
  const f64 d2 = editor.ballPosition().z - (-1.0);
  const f64 wanted2 = std::sqrt(4.0 + 2.0 * 0.40 * 9.81 * d2);
  const i32 frames2 = static_cast<i32>(std::ceil((wanted2 - 2.5) / 13.5 * 120.0 / 0.9));
  editor.setAimYaw(0.0);
  chargeAndShoot(editor, static_cast<f64>(frames2) / 120.0);
  holed = false;
  for (i32 i = 0; i < 120 * 10 && !holed; ++i) {
    editor.update(1.0 / 120.0);
    holed = editor.celebrating();
  }
  KIMIA_REQUIRE(holed);
  editor.update(2.5);
  KIMIA_REQUIRE(editor.scorecardText() == "3 | جمع 3 | پار 3 | برابر پار");
  // No cup at all: the ball can never be captured; hole 0/0 in the stats.
  WorldEditor empty;
  createWorldFor(empty, "golf");
  addGolfBall(empty, Vec3{0.0, 0.0, 0.0});
  exitPlace(empty);
  empty.choose(3);
  KIMIA_REQUIRE(empty.currentHoleName().empty());
  empty.setBallVelocity(Vec3{0.0, 0.0, -1.0});
  for (i32 i = 0; i < 240; ++i) empty.update(1.0 / 120.0);
  KIMIA_REQUIRE(!empty.celebrating());
  KIMIA_REQUIRE(empty.statsLine().find("| hole 0/0 | total 0 | par 3") != std::string::npos);
}

KIMIA_TEST(world_football_profile_can_also_use_a_cup) {
  // The cup is an engine feature, not a golf-only one: a street world with a
  // hole and «scoring hole» would score it too — here the plain street
  // profile keeps gate scoring, so a ball in the cup is NOT a score.
  WorldEditor editor;
  createWorldFor(editor, "street");
  addHole(editor, Vec3{0.0, 0.0, -3.0});
  exitPlace(editor);
  addPlayer(editor, 1, Vec3{0.0, 0.0, 2.0});
  exitPlace(editor);
  editor.choose(0);
  editor.choose(1);  // توپ (no question in street)
  editor.setGhostPosition(Vec3{0.0, 0.0, -2.5});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(!editor.shotMode());
  KIMIA_REQUIRE(!editor.holeScoring());
  editor.setBallVelocity(Vec3{0.0, 0.0, -1.0});
  for (i32 i = 0; i < 240; ++i) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.score() == 0U);
  KIMIA_REQUIRE(!editor.celebrating());
  // The runner still works in the same world (kick mode untouched). street
  // is a 5-a-side match, so it gets the full stage 23 set: four directions
  // plus dribble and the two curl sticks.
  KIMIA_REQUIRE(editor.holdPad().size() == 7U);
  KIMIA_REQUIRE(editor.tapPad()[0].second == "j");
}

// --- Stage 20.5-b2: wind and the best round ---

KIMIA_TEST(world_best_round_records_persists_and_only_improves) {
  // A one-cup course: finish rounds and watch the record behave. The record
  // must be saved into the world file (a personal record survives quitting).
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addHole(editor, Vec3{0.0, 0.0, -8.0});
  exitPlace(editor);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.5});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.bestRound() == 0U);  // nothing played yet
  KIMIA_REQUIRE(!editor.bestRoundIsNew());

  // A helper that plays one round of `strokes` shots and drops the ball in.
  const auto playRound = [&editor](u32 strokes) {
    editor.choose(3);  // PLAY
    for (u32 i = 0; i < strokes; ++i) {
      editor.setAimYaw(0.0);
      chargeAndShoot(editor, 0.05);  // a tiny tap: never reaches the cup
      for (i32 s = 0; s < 120 * 5 && !editor.ballAtRest(); ++s) editor.update(1.0 / 120.0);
    }
    // Drop it in with a computed arrival speed.
    const f64 left = editor.ballPosition().z - (-8.0);
    editor.setBallVelocity(Vec3{0.0, 0.0, -std::sqrt(1.0 + 2.0 * 0.40 * 9.81 * std::abs(left))});
    for (i32 s = 0; s < 120 * 10 && !editor.celebrating(); ++s) editor.update(1.0 / 120.0);
    KIMIA_REQUIRE(editor.celebrating());
    editor.update(2.5);  // celebration -> round over (single cup)
    KIMIA_REQUIRE(editor.roundOver());
  };

  playRound(3U);
  KIMIA_REQUIRE(editor.totalStrokes() == 3U);
  KIMIA_REQUIRE(editor.bestRound() == 3U);  // first finished round sets it
  KIMIA_REQUIRE(editor.bestRoundIsNew());
  std::vector<std::string> hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 3U);
  KIMIA_REQUIRE(hud[2] == "NEW BEST 3");
  KIMIA_REQUIRE(editor.statsLine().find("| best 3") != std::string::npos);

  // A WORSE round leaves the record alone and says so quietly.
  editor.choose(1);  // «منو» -> builder
  playRound(5U);
  KIMIA_REQUIRE(editor.totalStrokes() == 5U);
  KIMIA_REQUIRE(editor.bestRound() == 3U);
  KIMIA_REQUIRE(!editor.bestRoundIsNew());
  hud = editor.hudLines();
  KIMIA_REQUIRE(hud[2] == "BEST 3");

  // A BETTER round takes it.
  editor.choose(1);
  playRound(1U);
  KIMIA_REQUIRE(editor.totalStrokes() == 1U);
  KIMIA_REQUIRE(editor.bestRound() == 1U);
  KIMIA_REQUIRE(editor.bestRoundIsNew());
  KIMIA_REQUIRE(editor.hudLines()[2] == "NEW BEST 1");

  // It rides along in the world file, and reloading brings it back.
  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  KIMIA_REQUIRE(text.find("# best 1\n") != std::string::npos);
  kimia::WorldData reloaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, error));
  KIMIA_REQUIRE(reloaded.bestRound == 1U);
  // Byte-identical round trip, record included.
  std::string again;
  KIMIA_REQUIRE(kimia::WorldIO::save(reloaded, again));
  KIMIA_REQUIRE(again == text);
}

KIMIA_TEST(world_best_round_is_absent_from_worlds_never_finished) {
  // A world nobody finished must serialize exactly like it always did — no
  // stray `# best` line, so old and new files stay comparable.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.5});
  exitPlace(editor);
  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  KIMIA_REQUIRE(text.find("# best") == std::string::npos);
  // And a file that has no record loads as "no record".
  kimia::WorldData loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, loaded, error));
  KIMIA_REQUIRE(loaded.bestRound == 0U);
}

KIMIA_TEST(world_wind_comes_from_the_profile_and_bends_a_shot) {
  // The same shot, calm and in a crosswind: the windy one must land clearly
  // to the side, and the calm one must be dead straight.
  const auto shotLanding = [](f64 windSpeed, f64 windDirection) {
    WorldEditor editor;
    createWorldFor(editor, "golf");
    // Retune the world's own profile copy: this is exactly what an edited
    // Profiles/golf.kimiaprofile does.
    kimia::GameProfile windy = editor.profile();
    windy.windSpeed = windSpeed;
    windy.windDirection = windDirection;
    editor.createWorld(windy);
    addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
    exitPlace(editor);
    editor.choose(3);  // PLAY
    editor.setAimYaw(0.0);
    // A medium shot: long enough for the breeze to work on, short enough to
    // stop well inside the 24 m field (a tailwind must have room to run).
    chargeAndShoot(editor, 0.35);
    for (i32 i = 0; i < 120 * 20 && !editor.ballAtRest(); ++i) editor.update(1.0 / 120.0);
    return editor.ballPosition();
  };
  const Vec3 calm = shotLanding(0.0, 0.0);
  KIMIA_REQUIRE(near(calm.x, 0.0, 1e-9));                 // no wind: perfectly straight
  const Vec3 blown = shotLanding(6.0, kimia::kPi * 0.5);  // 6 m/s^2 toward -X
  KIMIA_REQUIRE(blown.x < -0.05);                         // pushed to -X
  KIMIA_REQUIRE(near(blown.z, calm.z, 0.6));              // mostly a sideways effect
  // A tailwind carries the ball FARTHER than calm (aim 0 = -Z, wind 0 = -Z).
  const Vec3 tail = shotLanding(6.0, 0.0);
  KIMIA_REQUIRE(tail.z < calm.z - 0.02);
}

KIMIA_TEST(world_wind_hud_and_stats_read_relative_to_the_aim) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  kimia::GameProfile windy = editor.profile();
  windy.windSpeed = 3.0;
  windy.windDirection = kimia::kPi * 0.5;  // blowing toward -X
  editor.createWorld(windy);
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.windActive());
  KIMIA_REQUIRE(near(editor.windSpeed(), 3.0));
  KIMIA_REQUIRE(near3(editor.windVector(), Vec3{-1.0, 0.0, 0.0}, 1e-12));
  editor.choose(3);  // PLAY
  // Aiming down -Z, a wind toward -X blows across from the right: "<-".
  editor.setAimYaw(0.0);
  KIMIA_REQUIRE(editor.windHudText() == "WIND 3 <-");
  // Turn to face the wind: it becomes a headwind.
  editor.setAimYaw(kimia::kPi * 0.5);
  KIMIA_REQUIRE(editor.windHudText() == "WIND 3 ^");  // blowing exactly where I aim = tail
  editor.setAimYaw(-kimia::kPi * 0.5);
  KIMIA_REQUIRE(editor.windHudText() == "WIND 3 v");  // straight into my face
  editor.setAimYaw(kimia::kPi);
  KIMIA_REQUIRE(editor.windHudText() == "WIND 3 ->");
  // It shows up on the HUD and in the stats line while playing.
  editor.setAimYaw(0.0);
  const std::vector<std::string> hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() == 3U);
  KIMIA_REQUIRE(hud[2] == "WIND 3 <-");
  KIMIA_REQUIRE(editor.statsLine().find("| wind 3") != std::string::npos);
}

KIMIA_TEST(world_calm_games_show_no_wind_anywhere) {
  // Every shipped game is calm, so nothing about the HUD or the stats line
  // changed for them.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  editor.choose(3);
  KIMIA_REQUIRE(!editor.windActive());
  KIMIA_REQUIRE(editor.windHudText().empty());
  KIMIA_REQUIRE(near3(editor.windVector(), Vec3{0.0, 0.0, 0.0}, 0.0));
  KIMIA_REQUIRE(editor.hudLines().size() == 2U);
  KIMIA_REQUIRE(editor.statsLine().find("| wind") == std::string::npos);
}

KIMIA_TEST(world_wind_rides_along_in_the_world_file) {
  // A world saved in a gale plays in the same gale even if the profile file
  // is edited or deleted later (the world carries its profile).
  WorldEditor editor;
  createWorldFor(editor, "golf");
  kimia::GameProfile windy = editor.profile();
  windy.windSpeed = 4.5;
  windy.windDirection = 1.25;
  editor.createWorld(windy);
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  KIMIA_REQUIRE(text.find("# profile wind 4.500000 1.250000\n") != std::string::npos);
  kimia::WorldData loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, loaded, error));
  KIMIA_REQUIRE(near(loaded.profile.windSpeed, 4.5));
  KIMIA_REQUIRE(near(loaded.profile.windDirection, 1.25));
  std::string again;
  KIMIA_REQUIRE(kimia::WorldIO::save(loaded, again));
  KIMIA_REQUIRE(again == text);
  // An old file with no wind line is calm.
  kimia::WorldData old;
  KIMIA_REQUIRE(kimia::WorldIO::load(
      "# KIMIA scene v1\ne \"Ground\" mesh plane pos 0 0 0 scale 20 1 20 color 0.2 0.4 0.2 rough 0.9\n", old,
      error));
  KIMIA_REQUIRE(near(old.profile.windSpeed, 0.0));
}
