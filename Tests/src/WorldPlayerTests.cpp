// World suite: the player on the pitch. The character motor (walk, run,
// jump, turn), ball control (dribble, curl, pass) and the skill moves.
#include <world_test_helpers.h>
#include <kimia/GameProfile.h>
#include <kimia/Physics.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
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
using kimia::EnvironmentKind;
using kimia::EntityData;
using kimia::Vec3;
using kimia::WorldData;
using kimia::WorldEditor;
using kimia::WorldIO;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::kWorldFantasyRadius;

}  // namespace

// --- The character motor (phase 3) -------------------------------------------
// How an entity walks is data on the entity (Documentation/CharacterMotor.md).
// These tests pin the three things that makes true: the pace it owns, the ramp
// it adds, and the behaviour of a world that has no motor at all.

KIMIA_TEST(world_without_a_motor_moves_exactly_as_before) {
  WorldEditor editor = editorWithWorld();
  addPlayer(editor, 1, Vec3{0.0, 0.0, -6.0});  // 1 = «معمولی» = 4 m/s
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.characterMotor("Player") == nullptr);
  editor.setPlayerPosition(Vec3{0.0, 0.5, -6.0});
  editor.setMoveInput(1.0, 0.0);
  editor.update(1.0 / 60.0);
  // One frame of input is full speed, and one frame without it is a stop:
  // the step the engine has always taken. A motor is what replaces it with a
  // ramp, so this must keep saying exactly that.
  KIMIA_REQUIRE(near(editor.squadSpeed(kimia::kPrimaryCharacter), kimia::kWorldPlayerNormal, 1e-9));
  editor.setMoveInput(0.0, 0.0);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) == 0.0);
}

KIMIA_TEST(character_motor_sets_the_pace_and_the_ramp) {
  WorldEditor editor = editorWithWorld();
  addPlayer(editor, 0, Vec3{0.0, 0.0, -6.0});  // 0 = «تند» = 6 m/s
  exitPlace(editor);
  editor.choose(3);  // PLAY

  kimia::CharacterMotorComponent motor;
  motor.maxSpeed = 2.0;
  motor.acceleration = 4.0;  // 4 m/s^2: half a second to the top speed
  motor.airControl = 0.25;
  KIMIA_REQUIRE(editor.setEntityMotor("Player", motor));
  const kimia::CharacterMotorComponent* stored = editor.characterMotor("Player");
  KIMIA_REQUIRE(stored != nullptr);
  KIMIA_REQUIRE(stored->maxSpeed == 2.0);

  // The motor owns the pace: 2 m/s even though the world was built at 6. And
  // the world's own number follows it, because kick strength, dribbling and
  // the opponents are all tuned against that one number.
  KIMIA_REQUIRE(editor.playerPace() == 2.0);
  KIMIA_REQUIRE(editor.world().player.speed == 2.0);

  editor.setPlayerPosition(Vec3{0.0, 0.5, -6.0});
  // A teleport leaves the body technically off the ground for one frame (the
  // physics lands it on the next move). Settle it first, so what is measured
  // below is the ground ramp and not the air-control fraction of it.
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.physicsCharacterOnGround());
  editor.setMoveInput(1.0, 0.0);
  editor.update(1.0 / 60.0);
  // One frame is 4 * (1/60) = 0.0667 m/s, not 2: the whole point of a motor.
  const f64 first = editor.squadSpeed(kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(near(first, 4.0 / 60.0, 1e-9));
  for (i32 i = 0; i < 120; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.squadSpeed(kimia::kPrimaryCharacter), 2.0, 1e-9));

  // Releasing the key is a ramp too, not a wall.
  editor.setMoveInput(0.0, 0.0);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.squadSpeed(kimia::kPrimaryCharacter), 2.0 - 4.0 / 60.0, 1e-9));
  for (i32 i = 0; i < 60; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) == 0.0);

  // The pace menu writes the motor when there is one: two numbers, one pace.
  editor.setPlayerPace(kimia::kWorldPlayerFast);
  KIMIA_REQUIRE(editor.playerPace() == kimia::kWorldPlayerFast);
  KIMIA_REQUIRE(editor.characterMotor("Player")->maxSpeed == kimia::kWorldPlayerFast);
  editor.setMoveInput(1.0, 0.0);
  editor.update(1.0 / 60.0);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) > 4.0 / 60.0);  // ramping to 6, not 2

  // Taking the motor off puts the entity back on the world's pace, instantly
  // again — a world that never had one cannot be changed by this feature.
  KIMIA_REQUIRE(editor.clearEntityMotor("Player"));
  KIMIA_REQUIRE(editor.characterMotor("Player") == nullptr);
  KIMIA_REQUIRE(!editor.clearEntityMotor("Player"));  // nothing left to remove
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.squadSpeed(kimia::kPrimaryCharacter), kimia::kWorldPlayerFast, 1e-9));
}

KIMIA_TEST(character_motor_owns_the_jump) {
  WorldEditor editor = editorWithWorld();
  addPlayer(editor, 1, Vec3{0.0, 0.0, -6.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY

  // Jump once and report how high the feet got. The sandbox has no obstacles
  // where this player stands, so the apex is the take-off speed and gravity.
  const auto apex = [&editor](f64 jumpSpeed) {
    kimia::CharacterMotorComponent motor;
    motor.jumpSpeed = jumpSpeed;
    KIMIA_REQUIRE(editor.setEntityMotor("Player", motor));
    editor.setPlayerPosition(Vec3{0.0, 0.5, -6.0});
    editor.setMoveInput(0.0, 0.0);
    editor.jumpPressed();
    f64 highest = 0.0;
    for (i32 i = 0; i < 180; ++i) {
      editor.update(1.0 / 60.0);
      highest = std::max(highest, editor.playerPosition().y);
    }
    KIMIA_REQUIRE(editor.physicsCharacterOnGround());  // and came back down
    return highest;
  };

  const f64 low = apex(4.0);   // ~0.82 m of rise
  const f64 high = apex(6.0);  // ~1.83 m
  KIMIA_REQUIRE(high > low + 0.6);
  KIMIA_REQUIRE(near(low, 0.5 + 4.0 * 4.0 / (2.0 * kimia::kGravity), 0.1));

  // A motor with no take-off speed takes the jump AWAY, even though the world
  // has one: a component overrides, it does not add.
  KIMIA_REQUIRE(near(apex(0.0), 0.5, 1e-9));
}

KIMIA_TEST(world_file_carries_the_profile_and_field) {
  WorldEditor editor;
  createWorldFor(editor, "grass");  // 40 x 25
  editor.choose(0);
  editor.choose(2);                                 // block
  editor.choose(2);                                 // large
  editor.setGhostPosition(Vec3{10.0, 0.0, -15.0});  // outside a 20 x 20 sandbox, inside the pitch
  editor.choose(0);
  exitPlace(editor);
  const std::string path = tmpPath("grass_world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));

  // A fresh editor with NO grass profile available still plays this world
  // as grass football: the file is self-contained.
  WorldEditor reloaded;
  reloaded.setProfileDirectory(tmpPath("no_profiles_here"));
  KIMIA_REQUIRE(reloaded.loadWorld(path, error));
  KIMIA_REQUIRE(reloaded.profile().name == "grass");
  KIMIA_REQUIRE(reloaded.profile().title == "زمین چمن: کوی ابوذر");
  KIMIA_REQUIRE(near(reloaded.world().halfLength(), 20.0));
  KIMIA_REQUIRE(near(reloaded.world().halfWidth(), 12.5));
  KIMIA_REQUIRE(!reloaded.profile().ballChoice);
  KIMIA_REQUIRE(near(reloaded.profile().kickBase, 4.0));
  const EntityData* block = reloaded.world().scene.get(reloaded.world().scene.find("Block_1"));
  KIMIA_REQUIRE(block != nullptr);
  KIMIA_REQUIRE(near3(block->transform.position, Vec3{10.0, 1.0, -15.0}));

  // Byte-stable: save -> load -> save is identical.
  std::string first;
  std::string second;
  KIMIA_REQUIRE(WorldIO::save(editor.world(), first));
  KIMIA_REQUIRE(WorldIO::save(reloaded.world(), second));
  KIMIA_REQUIRE(first == second);
  KIMIA_REQUIRE(first.find("# profile name grass\n") != std::string::npos);
  KIMIA_REQUIRE(first.find("# profile field 40.000000 25.000000\n") != std::string::npos);
}

KIMIA_TEST(world_file_carries_the_motor) {
  WorldEditor editor;
  createWorldFor(editor, "grass");
  editor.choose(0);
  editor.choose(0);  // player
  editor.choose(1);  // normal
  editor.setGhostPosition(Vec3{0.0, 0.0, -5.0});
  editor.choose(0);  // place
  exitPlace(editor);

  kimia::CharacterMotorComponent motor;
  motor.maxSpeed = 3.5;
  motor.acceleration = 12.0;
  motor.airControl = 0.4;
  motor.jumpSpeed = 5.5;
  motor.turnRate = 7.0;
  KIMIA_REQUIRE(editor.setEntityMotor("Player", motor));

  const std::string path = tmpPath("motor_world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));

  // The world file carries the scene, and the scene needs v3 because of the
  // motor: a world saved today says what engine can open it.
  std::ifstream file(path, std::ios::binary);
  std::stringstream buffer;
  buffer << file.rdbuf();
  const std::string text = buffer.str();
  KIMIA_REQUIRE(text.find("motor 3.5 12 0.4 5.5 7") != std::string::npos);

  WorldEditor reloaded;
  KIMIA_REQUIRE(reloaded.loadWorld(path, error));
  const kimia::CharacterMotorComponent* back = reloaded.characterMotor("Player");
  KIMIA_REQUIRE(back != nullptr);
  KIMIA_REQUIRE(back->maxSpeed == 3.5);
  KIMIA_REQUIRE(back->acceleration == 12.0);
  KIMIA_REQUIRE(back->airControl == 0.4);
  KIMIA_REQUIRE(back->jumpSpeed == 5.5);
  KIMIA_REQUIRE(back->turnRate == 7.0);
  // The world's own pace line and the motor still agree after a round trip.
  KIMIA_REQUIRE(reloaded.playerPace() == 3.5);
  KIMIA_REQUIRE(reloaded.world().player.speed == 3.5);
}

KIMIA_TEST(world_old_file_takes_field_from_its_ground) {
  // A stage-17 file: no profile lines, a 20 x 20 ground -> sandbox 20 x 20.
  const std::string text =
      "# KIMIA scene v1\n"
      "# world name Old\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 12 1 30 color 0.22 0.45 0.24 rough 0.95\n";
  WorldData loaded;
  std::string error;
  KIMIA_REQUIRE(WorldIO::load(text, loaded, error));
  KIMIA_REQUIRE(loaded.profile.name == "sandbox");
  KIMIA_REQUIRE(near(loaded.profile.fieldWidth, 12.0));
  KIMIA_REQUIRE(near(loaded.profile.fieldLength, 30.0));
  // The ball type / env lines of old files still win over the profile defaults.
  const std::string fantasy = text + "# ball type fantasy\n# env night\n";
  KIMIA_REQUIRE(WorldIO::load(fantasy, loaded, error));
  KIMIA_REQUIRE(loaded.ball.type == BallType::Fantasy);
  KIMIA_REQUIRE(loaded.environment == EnvironmentKind::Night);
}

// --- Stage 23: ball control (dribble, curl, pass) ---

KIMIA_TEST(world_dribble_carries_the_ball_instead_of_blasting_it) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  // Off by default: this is exactly the old kick, unchanged.
  KIMIA_REQUIRE(!editor.dribbleHeld());
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.6, kWorldFantasyRadius, 0.0});
  editor.setMoveInput(1.0, 0.0);
  editor.update(0.0);
  KIMIA_REQUIRE(!editor.dribbling());
  KIMIA_REQUIRE(near(editor.ballVelocity().x, 3.0 + 5.0 * 0.6));  // the full kick
  KIMIA_REQUIRE(near(editor.ballVelocity().y, 2.0));

  // Now hold the dribble: the same touch carries the ball at walking pace
  // and never pops it into the air.
  WorldEditor carry;
  createWorldFor(carry, "street");
  addGolfBall(carry, Vec3{0.0, 0.0, 0.0});
  exitPlace(carry);
  carry.choose(3);
  carry.setDribbleHeld(true);
  carry.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  carry.setBallPosition(Vec3{0.6, kWorldFantasyRadius, 0.0});
  carry.setMoveInput(1.0, 0.0);
  carry.update(1.0 / 60.0);
  KIMIA_REQUIRE(carry.dribbling());
  KIMIA_REQUIRE(carry.ballVelocity().y == 0.0);  // never popped up
  // Carried at no more than the player's pace, not the 6 m/s kick.
  const f64 pace = 5.0 * kimia::kWorldDribbleSpeed;
  KIMIA_REQUIRE(carry.ballVelocity().length() <= pace + 1e-9);
  KIMIA_REQUIRE(carry.ballVelocity().length() < 3.0 + 5.0 * 0.6);
  // Walk on: the ball stays with the player instead of running away.
  for (i32 i = 0; i < 45; ++i) carry.update(1.0 / 60.0);
  const f64 gap = std::sqrt(std::pow(carry.ballPosition().x - carry.playerPosition().x, 2.0) +
                            std::pow(carry.ballPosition().z - carry.playerPosition().z, 2.0));
  KIMIA_REQUIRE(gap < 1.2);
  KIMIA_REQUIRE(carry.ballPosition().x > 0.6);  // and it did travel forward
}

KIMIA_TEST(world_curl_puts_spin_on_the_shot_and_is_spent_by_it) {
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.curl() == 0.0);
  KIMIA_REQUIRE(near3(editor.ballSpin(), Vec3{0.0, 0.0, 0.0}));
  // The stick clamps to -1..1 however hard it is pushed.
  editor.setCurl(5.0);
  KIMIA_REQUIRE(near(editor.curl(), 1.0));
  editor.setCurl(-5.0);
  KIMIA_REQUIRE(near(editor.curl(), -1.0));
  editor.setCurl(0.5);
  KIMIA_REQUIRE(near(editor.curl(), 0.5));
  // Taking the shot turns the stick into spin and empties it. Charge and
  // release exactly like a player does.
  editor.setShootHeld(true);
  editor.update(0.5);
  editor.setShootHeld(false);
  editor.update(0.0);
  KIMIA_REQUIRE(near(editor.ballSpin().y, -0.5 * kimia::kWorldMaxCurl));
  KIMIA_REQUIRE(near(editor.ballSpin().y, -7.0));
  KIMIA_REQUIRE(editor.ballSpin().x == 0.0);
  KIMIA_REQUIRE(editor.curl() == 0.0);  // spent
}

KIMIA_TEST(world_a_curled_kick_lands_wide_of_a_straight_one) {
  // The whole point of stage 23: the same strike, curled, must finish
  // somewhere else — measured on the real world simulation. It has to be a
  // FLIGHTED ball: a putt rolling on the turf has its spin scrubbed off by
  // the ground, which is exactly what the physics layer promises.
  const auto kickLanding = [](f64 curl) {
    WorldEditor editor;
    createWorldFor(editor, "street");  // kick pops the ball up 2.0 m/s
    editor.setAiSkill(0.0);            // measure the curl, not a defender's boot
    addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
    exitPlace(editor);
    editor.choose(3);
    editor.setCurl(curl);
    editor.setPlayerPosition(Vec3{0.0, 0.5, 1.0});
    editor.setBallPosition(Vec3{0.0, kWorldFantasyRadius, 0.4});
    editor.setMoveInput(0.0, -1.0);  // strike it down the pitch, toward -Z
    editor.update(0.0);
    editor.setMoveInput(0.0, 0.0);
    for (i32 i = 0; i < 120; ++i) editor.update(1.0 / 60.0);
    return editor.ballPosition();
  };
  const Vec3 straight = kickLanding(0.0);
  const Vec3 right = kickLanding(1.0);
  const Vec3 left = kickLanding(-1.0);
  // Straight really is straight.
  KIMIA_REQUIRE(near(straight.x, 0.0, 1e-9));
  // And the curled ones bend to opposite sides by a visible amount.
  KIMIA_REQUIRE(right.x > 0.02);
  KIMIA_REQUIRE(left.x < -0.02);
  KIMIA_REQUIRE(near(right.x, -left.x, 1e-9));
  // A bend, never a boomerang: it stays small next to the distance travelled.
  KIMIA_REQUIRE(std::abs(right.x) < std::abs(right.z - 0.4) * 0.5);
}

KIMIA_TEST(world_pass_finds_a_team_mate_ahead_and_reaches_their_feet) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY: the squads come out, team 1 on +Z
  KIMIA_REQUIRE(editor.squadCount() == 10U);
  // This measures the WEIGHT of the pass: how far the ball runs. With the
  // computer players live the receiver would jog off to a new position and
  // the arrival point would be measuring their run, not the pass.
  editor.setAiSkill(0.0);
  // The player stands at the centre; team 1 mates are on the +Z half, so
  // aim back up the pitch (yaw pi = toward +Z) to find them.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, kWorldFantasyRadius, 0.0});
  editor.setAimYaw(3.14159265358979323846);
  const u32 target = editor.passTarget();
  KIMIA_REQUIRE(target != 0U);
  KIMIA_REQUIRE(target != kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(editor.squadTeam(target) == 1U);  // never to the opposition
  const Vec3 mate = editor.squadPosition(target);
  KIMIA_REQUIRE(mate.z > 0.0);
  editor.setBallTouchTraceEnabled(true);
  // A distant ball cannot be controlled remotely, even with a valid receiver.
  editor.setBallPosition(Vec3{5.0, kWorldFantasyRadius, 0.0});
  const Vec3 distantVelocity = editor.ballVelocity();
  editor.drainEvents();
  KIMIA_REQUIRE(!editor.pass());
  KIMIA_REQUIRE(near3(editor.ballVelocity(), distantVelocity));
  KIMIA_REQUIRE(editor.drainEvents().empty());
  KIMIA_REQUIRE(editor.drainBallTouchTraces().empty());
  editor.setBallPosition(Vec3{0.0, kWorldFantasyRadius, 0.0});
  editor.setPaused(true);
  KIMIA_REQUIRE(!editor.pass());
  KIMIA_REQUIRE(editor.drainEvents().empty());
  editor.setPaused(false);
  editor.drainEvents();
  KIMIA_REQUIRE(editor.pass());
  const auto passEvents = editor.drainEvents();
  const auto touches = editor.drainBallTouchTraces();
  KIMIA_REQUIRE(touches.size() == 1U && touches[0].kind == WorldEditor::BallTouchKind::HumanPass);
  KIMIA_REQUIRE(touches[0].actor == kimia::kPrimaryCharacter && touches[0].intendedReceiver == target);
  KIMIA_REQUIRE(passEvents.size() == 1U && passEvents[0] == WorldEditor::GameEvent::Pass);
  // A ground pass: along the floor, no lofting.
  KIMIA_REQUIRE(editor.ballVelocity().y == 0.0);
  KIMIA_REQUIRE(editor.ballVelocity().length() > 0.0);
  // Let it run and check it actually arrives near the receiver's feet.
  for (i32 i = 0; i < 300; ++i) editor.update(1.0 / 60.0);
  const f64 miss = std::sqrt(std::pow(editor.ballPosition().x - mate.x, 2.0) +
                             std::pow(editor.ballPosition().z - mate.z, 2.0));
  KIMIA_REQUIRE(miss < 1.0);
}

KIMIA_TEST(world_pass_refuses_when_there_is_nobody_to_pass_to) {
  // Golf is one player: there is no team-mate, so a pass must fail rather
  // than fling the ball at nothing.
  WorldEditor editor;
  createWorldFor(editor, "golf");
  addGolfBall(editor, Vec3{0.0, 0.0, 6.0});
  exitPlace(editor);
  editor.choose(3);
  KIMIA_REQUIRE(editor.squadCount() == 1U);
  KIMIA_REQUIRE(editor.passTarget() == 0U);
  KIMIA_REQUIRE(!editor.pass());
  KIMIA_REQUIRE(near3(editor.ballVelocity(), Vec3{0.0, 0.0, 0.0}));

  // In a match, a team-mate strictly BEHIND the aim is not a pass target.
  WorldEditor street;
  createWorldFor(street, "street");
  addGolfBall(street, Vec3{0.0, 0.0, 0.0});
  exitPlace(street);
  street.choose(3);
  street.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  street.setAimYaw(0.0);  // toward -Z, where only the opposition stands
  KIMIA_REQUIRE(street.passTarget() == 0U);
  KIMIA_REQUIRE(!street.pass());
}

KIMIA_TEST(world_ball_control_pads_appear_only_where_they_make_sense) {
  // A match: dribble, both curl sticks and a pass button.
  WorldEditor street;
  createWorldFor(street, "street");
  addGolfBall(street, Vec3{0.0, 0.0, 0.0});
  exitPlace(street);
  street.choose(3);  // PLAY
  KIMIA_REQUIRE(street.holdPad().size() == 7U);
  KIMIA_REQUIRE(street.holdPad()[4].second == "c");
  KIMIA_REQUIRE(street.holdPad()[5].second == "q");
  KIMIA_REQUIRE(street.holdPad()[6].second == "e");
  bool hasPass = false;
  for (const auto& pad : street.tapPad()) {
    if (pad.second == "p") hasPass = true;
  }
  KIMIA_REQUIRE(hasPass);

  // Golf is one player aiming a shot: curl sticks, but never a pass.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  addGolfBall(golf, Vec3{0.0, 0.0, 6.0});
  exitPlace(golf);
  golf.choose(3);
  KIMIA_REQUIRE(golf.holdPad().size() == 5U);
  KIMIA_REQUIRE(golf.holdPad()[2].second == "space");
  KIMIA_REQUIRE(golf.holdPad()[3].second == "q");
  KIMIA_REQUIRE(golf.holdPad()[4].second == "e");
  for (const auto& pad : golf.tapPad()) KIMIA_REQUIRE(pad.second != "p");
}

// --- Stage 26: skill moves ---

KIMIA_TEST(world_tricks_are_a_street_thing_and_grass_says_no) {
  // The alley allows showboating.
  WorldEditor street;
  streetAtTheFeet(street);
  KIMIA_REQUIRE(street.tricksEnabled());
  KIMIA_REQUIRE(street.profile().tricks);

  // A serious fixture does not, and refuses to start one at all.
  WorldEditor grass;
  createWorldFor(grass, "grass");
  KIMIA_REQUIRE(!grass.tricksEnabled());
  KIMIA_REQUIRE(!grass.profile().tricks);
  KIMIA_REQUIRE(!grass.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(!grass.trickActive());
  KIMIA_REQUIRE(grass.styleScore() == 0U);
  // Golf, with no opponents at all, is off too.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(!golf.tricksEnabled());
}

KIMIA_TEST(world_trick_needs_the_ball_and_cannot_be_double_started) {
  WorldEditor editor;
  streetAtTheFeet(editor);

  // The ball is far away: there is nothing to flick.
  editor.setBallPosition(Vec3{6.0, editor.world().ball.radius, 0.0});
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::Juggle));

  // Back at the feet it works.
  editor.setBallPosition(Vec3{0.3, editor.world().ball.radius, 0.0});
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(editor.trickActive());
  KIMIA_REQUIRE(editor.currentTrick() == WorldEditor::Trick::Juggle);
  // You are committed: no starting a second one to wriggle out of it.
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::Roulette));
  KIMIA_REQUIRE(editor.currentTrick() == WorldEditor::Trick::Juggle);
  // And Trick::None is never a move.
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::None));
}

KIMIA_TEST(world_trick_reach_covers_the_carry_and_refusals_explain_why) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  const f64 ballRadius = editor.world().ball.radius;

  // The dribble carries the ball up to (radius + player radius + hold) ahead
  // of the player. A trick tap at that distance must fire — the buttons are
  // pressed while running with the ball, never at a standstill photo pose.
  const f64 carried = ballRadius + kimia::kWorldPlayerRadius + kimia::kWorldDribbleHold;
  editor.setBallPosition(Vec3{carried, ballRadius, 0.0});
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Roulette));
  KIMIA_REQUIRE(editor.trickActive());
  KIMIA_REQUIRE(editor.lastTrickRefusal() == WorldEditor::TrickRefusal::None);

  // A second tap while it runs is refused — and SAYS so on both HUD lines,
  // so the button never reads as dead.
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(editor.lastTrickRefusal() == WorldEditor::TrickRefusal::Busy);
  KIMIA_REQUIRE(!editor.trickRefusalText().empty());
  KIMIA_REQUIRE(!editor.trickRefusalHudLine().empty());

  // Finish the roulette, then tap with the ball gone: the reason names the
  // ball (in Persian for the browser title, ASCII for the frame HUD).
  editor.update(kimia::kTrickRouletteTime + 0.1);
  KIMIA_REQUIRE(!editor.trickActive());
  editor.setBallPosition(Vec3{6.0, ballRadius, 0.0});
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(editor.lastTrickRefusal() == WorldEditor::TrickRefusal::NoBall);
  KIMIA_REQUIRE(editor.trickRefusalText().find("توپ") != std::string::npos);
  KIMIA_REQUIRE(editor.trickRefusalHudLine().find("NO BALL") != std::string::npos);

  // The reason expires instead of haunting the HUD forever.
  editor.update(kimia::kTrickRefusalSeconds + 0.1);
  KIMIA_REQUIRE(editor.trickRefusalText().empty());
  KIMIA_REQUIRE(editor.trickRefusalHudLine().empty());
}

KIMIA_TEST(world_juggle_flicks_the_ball_up_and_scores_only_at_the_end) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(editor.styleScore() == 0U);

  // Half way through: still running, still nothing banked.
  editor.update(kimia::kTrickJuggleTime * 0.5);
  KIMIA_REQUIRE(editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == 0U);
  const f64 progress = editor.trickProgress();
  KIMIA_REQUIRE(progress > 0.3 && progress < 0.7);

  // Finish it: the ball goes UP and the points land.
  editor.update(kimia::kTrickJuggleTime * 0.6);
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == kimia::kTrickJugglePoints);
  KIMIA_REQUIRE(editor.lastTrick() == WorldEditor::Trick::Juggle);
  KIMIA_REQUIRE(editor.trickProgress() == 0.0);
  // The flick really lifted it off the deck.
  KIMIA_REQUIRE(editor.ballVelocity().y > 1.0);
}

KIMIA_TEST(world_nutmeg_needs_an_opponent_in_front_of_you) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  // Street fields squads on the far (-Z) half. Stand at the near end and
  // face AWAY from all of them: there are no legs to put the ball through,
  // so the move must be refused outright.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 7.0});
  editor.setAimYaw(3.14159265358979323846);  // look up-field, away from them
  KIMIA_REQUIRE(!editor.startTrick(WorldEditor::Trick::Nutmeg));
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == 0U);

  // Put an opponent right in front and try again.
  WorldEditor second;
  streetAtTheFeet(second);
  u32 opponent = 0U;
  for (const u32 id : second.squadIds()) {
    if (second.squadTeam(id) == 2U) {
      opponent = id;
      break;
    }
  }
  KIMIA_REQUIRE(opponent != 0U);  // street really does field an opposition
  // Stand right behind them, facing their way (-Z is aim yaw 0).
  const Vec3 them = second.squadPosition(opponent);
  second.setPlayerPosition(Vec3{them.x, 0.5, them.z + 1.5});
  second.setBallPosition(Vec3{them.x, second.world().ball.radius, them.z + 1.5});
  second.setAimYaw(0.0);
  KIMIA_REQUIRE(second.startTrick(WorldEditor::Trick::Nutmeg));

  // Complete it: the ball is knocked forward, along the ground.
  second.update(kimia::kTrickNutmegTime + 0.01);
  KIMIA_REQUIRE(!second.trickActive());
  KIMIA_REQUIRE(second.styleScore() == kimia::kTrickNutmegPoints);
  // A nutmeg is worth more than the flashy-but-safe juggle.
  KIMIA_REQUIRE(kimia::kTrickNutmegPoints > kimia::kTrickJugglePoints);
}

KIMIA_TEST(world_roulette_turns_the_player_around) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  const f64 before = editor.aimYaw();
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Roulette));
  editor.update(kimia::kTrickRouletteTime + 0.01);
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == kimia::kTrickRoulettePoints);
  // A roulette is a half turn away from where you were facing.
  KIMIA_REQUIRE(near(editor.aimYaw() - before, kimia::kTrickRouletteTurn, 1e-9));
}

KIMIA_TEST(world_trick_is_cancelled_when_the_ball_is_lost) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Roulette));
  KIMIA_REQUIRE(editor.trickActive());
  // Someone takes it off you mid-trick. (Down the length of the pitch: a
  // street court is only a few meters wide, so sideways would be clamped.)
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 6.0});
  editor.update(0.05);
  // The move dies and pays nothing: that is the risk of showing off.
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == 0U);
  KIMIA_REQUIRE(editor.lastTrick() == WorldEditor::Trick::None);
}

KIMIA_TEST(world_trick_hud_shows_the_move_then_the_running_total) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  // Nothing to say before anything has happened.
  KIMIA_REQUIRE(editor.trickHudText().empty());

  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Juggle));
  KIMIA_REQUIRE(editor.trickHudText() == "JUGGLE!");
  editor.update(kimia::kTrickJuggleTime + 0.01);
  // The move's name leaves the HUD when it lands; the running total lives
  // on the street book line (STYLE ... PANNA ...) now.
  KIMIA_REQUIRE(editor.trickHudText().empty());

  // Style accumulates across moves.
  editor.setBallPosition(Vec3{0.3, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Roulette));
  editor.update(kimia::kTrickRouletteTime + 0.01);
  KIMIA_REQUIRE(editor.styleScore() == kimia::kTrickJugglePoints + kimia::kTrickRoulettePoints);
  KIMIA_REQUIRE(editor.trickHudText().empty());
  // And it reaches the actual HUD the app draws.
  const std::vector<std::string> lines = editor.hudLines();
  bool found = false;
  for (const std::string& line : lines) {
    if (line == "STYLE 40   PANNA 0 - 0") found = true;
  }
  KIMIA_REQUIRE(found);

  // The names are the ones the HUD and the tests agree on.
  KIMIA_REQUIRE(std::string(WorldEditor::trickName(WorldEditor::Trick::Nutmeg)) == "NUTMEG");
  KIMIA_REQUIRE(std::string(WorldEditor::trickName(WorldEditor::Trick::Roulette)) == "ROULETTE");
  KIMIA_REQUIRE(std::string(WorldEditor::trickName(WorldEditor::Trick::Juggle)) == "JUGGLE");
  KIMIA_REQUIRE(std::string(WorldEditor::trickName(WorldEditor::Trick::None)).empty());
}

KIMIA_TEST(world_trick_pads_appear_only_for_the_games_that_allow_them) {
  WorldEditor street;
  streetAtTheFeet(street);
  const auto streetPads = street.tapPad();
  bool hasNutmeg = false;
  for (const auto& pad : streetPads) {
    if (pad.second == "n") hasNutmeg = true;
  }
  KIMIA_REQUIRE(hasNutmeg);

  // Grass plays the same sport with the same engine and gets no trick pads.
  WorldEditor grass;
  createWorldFor(grass, "grass");
  grass.choose(0);
  grass.choose(1);
  grass.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  grass.choose(0);
  exitPlace(grass);
  grass.choose(3);
  for (const auto& pad : grass.tapPad()) {
    KIMIA_REQUIRE(pad.second != "n");
    KIMIA_REQUIRE(pad.second != "o");
    KIMIA_REQUIRE(pad.second != "u");
  }
}

KIMIA_TEST(world_contact_play_switches_every_player_at_once) {
  // The switch is the world's, not the spawn site's: a substitute and the
  // eleventh man must land in the same rules as the ten already running.
  WorldEditor editor = editorWithWorld();
  addPlayer(editor, 1, Vec3{0.0, 0.0, -6.0});
  KIMIA_REQUIRE(!editor.contactPlay());
  KIMIA_REQUIRE(editor.characterMotion(kimia::kPrimaryCharacter) == kimia::CharacterMotion::Animated);

  editor.profileRef().contactPhysics = true;
  editor.rebuildPhysicsForProfile();
  KIMIA_REQUIRE(editor.contactPlay());
  for (const u32 id : editor.characterIds()) {
    KIMIA_REQUIRE(editor.characterMotion(id) == kimia::CharacterMotion::Physics);
  }

  // Back off and the world forgets the duel entirely — no leftover shove, no
  // player still staggering from a hit that no longer exists.
  editor.profileRef().contactPhysics = false;
  editor.rebuildPhysicsForProfile();
  for (const u32 id : editor.characterIds()) {
    KIMIA_REQUIRE(editor.characterMotion(id) == kimia::CharacterMotion::Animated);
  }
}

KIMIA_TEST(world_ball_touch_trace_is_bounded_and_can_be_reset) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, kWorldFantasyRadius, 0.0});
  editor.setAimYaw(3.14159265358979323846);
  editor.setBallTouchTraceEnabled(true);
  for (int i = 0; i < 4100; ++i) KIMIA_REQUIRE(editor.pass());
  KIMIA_REQUIRE(editor.ballTouchTraceDropped() == 4U);
  KIMIA_REQUIRE(editor.drainBallTouchTraces().size() == 4096U);
  KIMIA_REQUIRE(editor.ballTouchTraceDropped() == 4U); // draining cannot hide data loss
  editor.setBallTouchTraceEnabled(false);
  KIMIA_REQUIRE(editor.ballTouchTraceDropped() == 0U && editor.pass());
  KIMIA_REQUIRE(editor.drainBallTouchTraces().empty());
}

KIMIA_TEST(world_ball_touch_trace_keeps_body_before_walk_kick) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, kWorldFantasyRadius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.setMoveInput(0.0, 1.0);
  editor.setBallTouchTraceEnabled(true);
  editor.update(1.0 / 60.0);
  const auto touches = editor.drainBallTouchTraces();
  KIMIA_REQUIRE(touches.size() == 2U);
  KIMIA_REQUIRE(touches[0].kind == WorldEditor::BallTouchKind::HumanBody);
  KIMIA_REQUIRE(touches[1].kind == WorldEditor::BallTouchKind::HumanWalkKick);
  KIMIA_REQUIRE(touches[0].actor == kimia::kPrimaryCharacter && touches[1].actor == touches[0].actor);
}

// --- Stage 36: panna («لایی») ------------------------------------------------
// The street book: the ball through a beaten defender's stance is a panna —
// counted per side, banked as style, and shouted on the HUD the moment it
// happens. The nutmeg trick is the planned one; this also catches the
// unplanned one, the ball that simply slips through.

namespace {

// A frozen street match with the ball near a chosen defender of the other
// side (they line up on the -Z half), and where that defender stands.
struct PannaStage {
  Vec3 defender;
};
PannaStage stagePanna(WorldEditor& editor) {
  streetAtTheFeet(editor);
  editor.setAiSkill(0.0);  // the defender holds still while it happens
  PannaStage stage;
  bool found = false;
  for (const u32 id : editor.characterIds()) {
    if (id == editor.localCharacter()) continue;
    const Vec3 p = editor.squadPosition(id);
    if (p.z < -1.0 && (!found || std::abs(p.x) < std::abs(stage.defender.x))) {
      stage.defender = p;
      found = true;
    }
  }
  KIMIA_REQUIRE(found);
  return stage;
}

}  // namespace

KIMIA_TEST(world_panna_the_ball_through_the_stance_counts_and_says_so) {
  WorldEditor editor;
  const PannaStage stage = stagePanna(editor);
  const Vec3 at = stage.defender;
  // The human walks the ball past the defender at leg height: a touch (so
  // the ledger knows who played it), then the ball crosses the stance. The
  // walking line keeps the human's body clear of the defender; the ball's
  // line runs 0.6 to the side — inside the leg reach, outside the collision.
  editor.setPlayerPosition(Vec3{at.x - 1.5, 0.5, at.z + 0.9});
  editor.setBallPosition(Vec3{at.x - 1.2, editor.world().ball.radius, at.z + 0.6});
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  editor.setMoveInput(0.0, 0.0);
  // The book: a panna for every beaten defender the ball slipped through
  // (the squad line can put several in its path), all to the side that
  // played it, banked as style, shouted the moment it happens.
  const u32 pannas = editor.pannaCount(1U);
  KIMIA_REQUIRE(pannas >= 1U);
  KIMIA_REQUIRE(editor.pannaCount(2U) == 0U);
  KIMIA_REQUIRE(editor.styleScore() == kimia::kPannaPoints * pannas);
  KIMIA_REQUIRE(editor.hudAnnounceText().find("PANNA!") == 0U);
  bool book = false;
  for (const std::string& line : editor.hudLines()) {
    if (line.find("STYLE " + std::to_string(kimia::kPannaPoints * pannas) + "   PANNA " +
                  std::to_string(pannas) + " - 0") != std::string::npos)
      book = true;
  }
  KIMIA_REQUIRE(book);
}

KIMIA_TEST(world_nutmeg_trick_lands_as_a_panna_with_an_announcement) {
  WorldEditor editor;
  const PannaStage stage = stagePanna(editor);
  const Vec3 at = stage.defender;
  // The planned «لایی»: ball at the feet, the defender 1.5m straight ahead
  // of the aim (yaw 0 looks down -Z).
  editor.setPlayerPosition(Vec3{at.x, 0.5, at.z + 1.5});
  editor.setBallPosition(Vec3{at.x, editor.world().ball.radius, at.z + 1.2});
  KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Nutmeg));
  editor.update(kimia::kTrickNutmegTime + 0.1);
  // The trick scores its style AND counts as a panna — once. Its own push
  // through the stance must not be counted a second time by the detector.
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.lastTrick() == WorldEditor::Trick::Nutmeg);
  KIMIA_REQUIRE(editor.styleScore() == kimia::kTrickNutmegPoints);
  KIMIA_REQUIRE(editor.pannaCount(1U) == 1U);
  KIMIA_REQUIRE(editor.pannaCount(2U) == 0U);
  KIMIA_REQUIRE(editor.hudAnnounceText().find("NUTMEG! PANNA +1") == 0U);
}

// --- The agent walker (the remote pilot) ------------------------------------
//
// An outside agent drives the same player a keyboard does: held
// heading-relative movement through the character controller, look and
// camera from the rig, sprint through the pace. These tests pin the
// directions (the aim convention: yaw 0 faces -Z, +yaw turns left),
// the ramp, the jump and the two camera rigs.

namespace {

// A playing sandbox with the human at the middle, squads off, so a
// walk is measured in world metres and nothing else moves the player.
WorldEditor agentStage() {
  WorldEditor editor = editorWithWorld();
  addPlayer(editor, 1, Vec3{0.0, 0.0, 0.0});  // 1 = معمولی pace
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  return editor;
}

// Holds the walker's stick for `steps` fixed steps exactly the way the
// frame loop does: apply the pilot, then let the world step.
void agentStep(WorldEditor& editor, i32 steps) {
  for (i32 i = 0; i < steps; ++i) {
    editor.agentWalker().applyTo(editor, 1.0 / 60.0);
    editor.update(1.0 / 60.0);
  }
}

}  // namespace

KIMIA_TEST(agent_walker_walks_forward_relative_to_its_look) {
  WorldEditor editor = agentStage();
  KIMIA_REQUIRE(editor.agentWalker().start(editor, kimia::AgentCameraMode::Follow, 0.0, 0.0));
  editor.agentWalker().setMove(1.0, 0.0, false);  // forward = toward -Z at yaw 0
  const Vec3 before = editor.playerPosition();
  agentStep(editor, 60);
  const Vec3 after = editor.playerPosition();
  KIMIA_REQUIRE(after.z < before.z - 2.0);       // a full second at pace, minus the ramp
  KIMIA_REQUIRE(near(after.x, before.x, 0.25));  // forward is straight ahead
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) > 3.0);
  editor.agentWalker().stop(editor);
}

KIMIA_TEST(agent_walker_strafes_right_and_turns_like_a_person) {
  WorldEditor editor = agentStage();
  KIMIA_REQUIRE(editor.agentWalker().start(editor, kimia::AgentCameraMode::Follow, 0.0, 0.0));

  // Strafe right while facing -Z: +X, the walker's own right hand.
  editor.agentWalker().setMove(0.0, 1.0, false);
  agentStep(editor, 45);
  KIMIA_REQUIRE(editor.playerPosition().x > 1.5);
  KIMIA_REQUIRE(near(editor.playerPosition().z, 0.0, 0.35));

  // Turn left a quarter circle (yaw +90 degrees faces -X), then forward
  // must walk west, not north: movement follows the look.
  editor.agentWalker().setMove(0.0, 0.0, false);
  editor.agentWalker().turn(kimia::kPi / 2.0, 0.0);
  KIMIA_REQUIRE(editor.agentWalker().applyTo(editor, 1.0 / 60.0));  // the look reaches the editor per frame
  KIMIA_REQUIRE(near(editor.aimYaw(), kimia::kPi / 2.0, 1e-9));
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.agentWalker().setMove(1.0, 0.0, false);
  agentStep(editor, 45);
  KIMIA_REQUIRE(editor.playerPosition().x < -1.5);
  KIMIA_REQUIRE(near(editor.playerPosition().z, 0.0, 0.35));
  editor.agentWalker().stop(editor);
}

KIMIA_TEST(agent_walker_Ramps_instead_of_snapping_and_sprints_by_pace) {
  WorldEditor editor = agentStage();
  KIMIA_REQUIRE(editor.agentWalker().start(editor, kimia::AgentCameraMode::Follow, 0.0, 0.0));
  const f64 basePace = editor.playerPace();
  KIMIA_REQUIRE(basePace > 0.0);

  // One frame at 1/60 with a full-forward stick: the smoothed stick has
  // only travelled its acceleration step, so the walk starts like feet,
  // not like a switch.
  editor.agentWalker().setMove(1.0, 0.0, false);
  KIMIA_REQUIRE(editor.agentWalker().applyTo(editor, 1.0 / 60.0));
  KIMIA_REQUIRE(editor.agentWalker().smoothedForward() > 0.0);
  KIMIA_REQUIRE(editor.agentWalker().smoothedForward() < 0.5);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) < basePace * 0.6);

  // Sprint held: the pace itself rises, and stopping the session puts
  // the menu's pace back byte for byte.
  editor.agentWalker().setMove(1.0, 0.0, true);
  KIMIA_REQUIRE(editor.agentWalker().applyTo(editor, 1.0 / 60.0));
  KIMIA_REQUIRE(near(editor.playerPace(), basePace * kimia::AgentWalker::kSprintFactor, 1e-9));
  editor.agentWalker().setMove(1.0, 0.0, false);
  KIMIA_REQUIRE(editor.agentWalker().applyTo(editor, 1.0 / 60.0));
  KIMIA_REQUIRE(near(editor.playerPace(), basePace, 1e-9));
  editor.agentWalker().stop(editor);
  KIMIA_REQUIRE(near(editor.playerPace(), basePace, 1e-9));
  KIMIA_REQUIRE(!editor.agentWalker().active());
}

KIMIA_TEST(agent_walker_jumps_through_the_character_controller) {
  WorldEditor editor = agentStage();
  kimia::CharacterMotorComponent motor;
  motor.jumpSpeed = 5.0;
  KIMIA_REQUIRE(editor.setEntityMotor("Player", motor));
  KIMIA_REQUIRE(editor.agentWalker().start(editor, kimia::AgentCameraMode::Follow, 0.0, 0.0));
  editor.agentWalker().queueJump();
  f64 highest = editor.playerPosition().y;
  for (i32 i = 0; i < 180; ++i) {
    editor.agentWalker().applyTo(editor, 1.0 / 60.0);
    editor.update(1.0 / 60.0);
    highest = std::max(highest, editor.playerPosition().y);
  }
  KIMIA_REQUIRE(highest > 0.5 + 0.8);  // left the ground on the walker's tap
  KIMIA_REQUIRE(editor.physicsCharacterOnGround());  // ...and landed
  KIMIA_REQUIRE(!editor.agentWalker().jumpPending());
  editor.agentWalker().stop(editor);
}

KIMIA_TEST(agent_walker_camera_rigs_sit_where_a_persons_would) {
  WorldEditor editor = agentStage();
  const Vec3 pos = editor.playerPosition();

  // First person: the eye is at the walker's head, whatever the look.
  KIMIA_REQUIRE(editor.agentWalker().start(editor, kimia::AgentCameraMode::FirstPerson, 0.0, 0.0));
  const Vec3 eye = editor.agentWalker().eyeFor(editor);
  KIMIA_REQUIRE(near(eye.x, pos.x, 1e-9));
  KIMIA_REQUIRE(near(eye.z, pos.z, 1e-9));
  KIMIA_REQUIRE(eye.y > pos.y + 0.8);
  const kimia::OrbitCamera first = editor.agentWalker().rigFor(editor);
  KIMIA_REQUIRE(near(first.eye().x, eye.x, 1e-9));
  KIMIA_REQUIRE(near(first.eye().y, eye.y, 1e-9));
  KIMIA_REQUIRE(near(first.eye().z, eye.z, 1e-9));
  // Looking down -Z from yaw 0, the rig centre sits ahead of the eye.
  KIMIA_REQUIRE(first.center.z < eye.z);

  // Follow: the eye stands behind the walker (+Z when facing -Z) and
  // above it, looking at its back — the human player's chase view.
  editor.agentWalker().setCameraMode(kimia::AgentCameraMode::Follow);
  const Vec3 chaseEye = editor.agentWalker().eyeFor(editor);
  KIMIA_REQUIRE(chaseEye.z > pos.z + 2.0);
  KIMIA_REQUIRE(chaseEye.y > pos.y + 1.0);
  KIMIA_REQUIRE(near(chaseEye.x, pos.x, 0.6));

  // Pitch is clamped where a neck stops, and yaw wraps the short way.
  editor.agentWalker().turn(0.0, 10.0);
  KIMIA_REQUIRE(editor.agentWalker().pitch() <= kimia::AgentWalker::kMaxPitch + 1e-12);
  editor.agentWalker().look(3.0 * kimia::kPi, 0.0);
  KIMIA_REQUIRE(std::abs(editor.agentWalker().yaw()) <= kimia::kPi + 1e-12);
  editor.agentWalker().stop(editor);
}

KIMIA_TEST(agent_walker_refuses_to_start_outside_play) {
  WorldEditor editor = editorWithWorld();
  KIMIA_REQUIRE(!editor.playing());
  KIMIA_REQUIRE(!editor.agentWalker().start(editor, kimia::AgentCameraMode::Follow, 0.0, 0.0));
  KIMIA_REQUIRE(!editor.agentWalker().applyTo(editor, 1.0 / 60.0));
}
