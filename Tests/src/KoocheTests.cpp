// World suite: «کوی ابوذر» — the big alley map and the game that lives in it.
// The map is engine primitives with materials (no asset pack), so this file
// is also the honest test of what the engine can already do: scene IO at
// scale, physics from body components, the lobby on the curbs, a match in
// the same street, گلِ طلایی at a draw, and the crowd's dialogue and sounds
// when someone scores.
#include <world_test_helpers.h>
#include <kimia/GameplayEvents.h>

#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::GameProfile;
using kimia::WorldEditor;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u8;
using kimia::usize;
using kimia::Vec3;
using kimia::net::Roster;
using kimia::net::SeatKind;
using kimia::test::contains;
using kimia::test::near;

constexpr const char* kMap = "Worlds/kooche_abuzar.kimia";

// The street game's numbers with a one-second clock and the golden goal on —
// the rule under test, without waiting five minutes for full time.
GameProfile goldenStreet() {
  for (const GameProfile& profile : kimia::builtinProfiles()) {
    if (profile.name == "street") {
      GameProfile out = profile;
      out.matchSeconds = 1.0;
      out.aiSkill = 0.0;  // isolate the golden-goal rule from player tackles
      out.goldenGoal = true;
      return out;
    }
  }
  return GameProfile{};
}

// The map's ball, hard at the east boards: it must come back.
Vec3 rollBallAtWall(WorldEditor& editor, f64 speed) {
  editor.setBallPosition(Vec3{5.5, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{speed, 0.0, 0.0});
  return editor.ballPosition();
}

}  // namespace

KIMIA_TEST(kooche_the_big_alley_loads_whole) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(kMap, error));
  // The whole street: court, boards, ten blocks with their windows, lamps,
  // trees, cars, the tea house, the bazaar arch and the crowd.
  KIMIA_REQUIRE(editor.world().scene.count() > 500U);
  KIMIA_REQUIRE(editor.entity("Ball") != nullptr);
  KIMIA_REQUIRE(editor.entity("Player") != nullptr);
  KIMIA_REQUIRE(editor.entity("GoalNBar") != nullptr);
  KIMIA_REQUIRE(editor.entity("GoalSBar") != nullptr);
  KIMIA_REQUIRE(editor.entity("Wall_E") != nullptr);
  KIMIA_REQUIRE(editor.entity("BazaarLintel") != nullptr);
  KIMIA_REQUIRE(editor.entity("TeaSamovar") != nullptr);
  KIMIA_REQUIRE(editor.entity("Court") != nullptr);
  KIMIA_REQUIRE(editor.entity("Court")->texture ==
                "assets/ifs/abuzar_asphalt_albedo.png");
  KIMIA_REQUIRE(editor.entity("Ball")->texture ==
                "assets/ifs/football_ball_albedo_equirectangular.png");
  for (const char* sidewalk : {"SidewalkW", "SidewalkE", "SidewalkS", "SidewalkN"}) {
    KIMIA_REQUIRE(editor.entity(sidewalk) != nullptr);
    KIMIA_REQUIRE(editor.entity(sidewalk)->texture ==
                  "assets/ifs/abuzar_sidewalk_albedo.png");
  }
  // The game's numbers travel with the map: 5v5, five minutes, tricks,
  // broadcast, a light alley wind, damp asphalt — and گلِ طلایی.
  const GameProfile& profile = editor.world().profile;
  KIMIA_REQUIRE(profile.teamSize == 5U);
  KIMIA_REQUIRE(near(profile.matchSeconds, 300.0));
  KIMIA_REQUIRE(profile.tricks);
  KIMIA_REQUIRE(profile.goldenGoal);
  KIMIA_REQUIRE(profile.windSpeed > 0.0);
  KIMIA_REQUIRE(profile.wetness > 0.0);
  KIMIA_REQUIRE(profile.camera == kimia::CameraStyle::Broadcast);
  KIMIA_REQUIRE(profile.surface == kimia::SurfaceKind::Asphalt);
}

KIMIA_TEST(kooche_golden_goal_is_part_of_the_saved_profile_format) {
  GameProfile source = goldenStreet();
  const std::string text = kimia::ProfileIO::save(source);
  KIMIA_REQUIRE(contains(text, "golden on\n"));
  GameProfile loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load(text, loaded, error));
  KIMIA_REQUIRE(loaded.goldenGoal);
  // Old profile text without the optional field stays ordinary sudden-
  // death-free football; existing files do not change their meaning.
  GameProfile old;
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname old\n", old, error));
  KIMIA_REQUIRE(!old.goldenGoal);
}

KIMIA_TEST(kooche_the_boards_bounce_and_the_crates_are_pushable) {
  // Physics from body components, on content that was authored as text:
  // the alley walls are solid and the crates are the pushable kind.
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(kMap, error));
  KIMIA_REQUIRE(editor.enterPlayMode());
  const Vec3 start = rollBallAtWall(editor, 7.0);
  for (i32 i = 0; i < 90; ++i) editor.update(1.0 / 60.0);
  // It came back off the boards (the field's edge) toward the middle.
  KIMIA_REQUIRE(editor.ballPosition().x < start.x + 0.5);
  KIMIA_REQUIRE(editor.ballPosition().x < 5.0);
  // A crate yields when the player walks it over: its body is dynamic.
  const Vec3 crateBefore = editor.cratePosition("Crate_1");
  editor.setPlayerPosition(Vec3{crateBefore.x - 1.2, 0.5, crateBefore.z});
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 45; ++i) editor.update(1.0 / 60.0);
  editor.setMoveInput(0.0, 0.0);
  KIMIA_REQUIRE(editor.cratePosition("Crate_1").x > crateBefore.x + 0.2);
}

KIMIA_TEST(kooche_the_lobby_sits_on_the_curbs_and_the_match_plays_there) {
  // The alley is both rooms of the game: kids on the curbs before kick-off,
  // the match in the same street after it.
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(kMap, error));
  Roster roster;
  roster.room = "KOOCH1";
  roster.hostId = "kimia-host01";
  roster.teamSize = 5U;
  roster.seats.resize(10U);
  for (usize i = 0; i < 10U; ++i) {
    roster.seats[i].team = i < 5U ? 1U : 2U;
    roster.seats[i].kind = SeatKind::Bot;
    roster.seats[i].name = "bot";
    roster.seats[i].ready = true;
  }
  roster.seats[0].kind = SeatKind::Human;
  roster.seats[0].clientId = roster.hostId;
  roster.seats[0].name = "میزبان";
  roster.seats[6].kind = SeatKind::Human;
  roster.seats[6].clientId = "kimia-guest01";
  roster.seats[6].name = "مهمان";
  roster.seats[6].ready = true;
  editor.showLobby(roster, roster.hostId, true);
  KIMIA_REQUIRE(editor.inLobby());
  // The kids line the curbs just outside the touchline (±7.2 on this map).
  const Vec3 left = editor.lobbySeatPosition(0);
  const Vec3 right = editor.lobbySeatPosition(6);
  KIMIA_REQUIRE(std::abs(left.x) > 6.0 && std::abs(left.x) < 8.5);
  KIMIA_REQUIRE(std::abs(right.x) > 6.0 && std::abs(right.x) < 8.5);
  KIMIA_REQUIRE(left.x * right.x < 0.0);  // one team on each curb
  KIMIA_REQUIRE(editor.startLobbyMatch());
  KIMIA_REQUIRE(editor.playing());
  for (i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playing());
}

KIMIA_TEST(kooche_a_draw_at_full_time_goes_to_the_golden_goal) {
  // گلِ طلایی — the street rule: nobody leaves on a draw. The clock dies,
  // the game does not; the first goal wins it (and the HUD says GOLDEN).
  WorldEditor editor;
  editor.createWorld(goldenStreet());
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -7.5});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, 7.5});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.enterPlayMode());
  // Full time with the score level: sudden death, not the final whistle.
  for (i32 i = 0; i < 90; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.goldenGoalActive());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "overtime");
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.roundOver());
  KIMIA_REQUIRE(contains(editor.matchClockText(), "GOLDEN"));
  // The goal that wins it. Half time already switched ends at 0.5s (the
  // clock's midpoint), so the south net is team 1's own now and a ball
  // across the south line scores for team 2 — then the celebration runs out
  // and the round ends with a winner.
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -6.4});
  editor.setBallVelocity(Vec3{0.0, 0.0, -9.0});
  for (i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.teamScore(2U) == 1U);  // after the switch the −Z net is team 1's own
  KIMIA_REQUIRE(editor.matchOver() || editor.roundOver());
  for (i32 i = 0; i < 180; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.roundOver());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "menu");
  KIMIA_REQUIRE(editor.matchWinner() == 2U);
}

KIMIA_TEST(kooche_the_crowd_talks_and_cheers_when_a_goal_comes) {
  // Content as data: the fans carry dialogue lines and a sound, both wired
  // to the game's "goal" trigger — the engine's event bus, exercised by
  // plain text on plain primitives.
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(kMap, error));
  KIMIA_REQUIRE(editor.enterPlayMode());
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 10.4});
  editor.setBallVelocity(Vec3{0.0, 0.0, 9.0});
  std::vector<std::string> spoken;
  std::vector<std::string> sounds;
  for (i32 i = 0; i < 30 && spoken.empty(); ++i) {
    editor.update(1.0 / 60.0);
    // The frame loop's other half: game events wake the triggers (the fans'
    // lines and sounds live on trigger names, not on code).
    for (const char* cue : kimia::pumpGameplayEvents(editor)) sounds.push_back(cue);
    spoken = editor.dialogueLines();
    for (const std::string& sound : editor.drainTriggeredSounds()) sounds.push_back(sound);
  }
  KIMIA_REQUIRE(!spoken.empty());
  bool cheered = false;
  for (const std::string& sound : sounds) {
    if (contains(sound, "cheer")) cheered = true;
  }
  KIMIA_REQUIRE(cheered);
}

KIMIA_TEST(kooche_half_time_switches_ends_with_a_whistle) {
  // Half time (the street rule): at the clock's midpoint one whistle blows,
  // the teams switch ends, the camera and the stick turn with them, and the
  // +Z net changes hands — گلِ طلایی unchanged at the end of it all.
  GameProfile profile = goldenStreet();
  profile.matchSeconds = 3.0;  // the midpoint falls at 1.5s — no waiting
  WorldEditor editor;
  editor.createWorld(profile);
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -7.5});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, 7.5});
  exitPlace(editor);
  KIMIA_REQUIRE(editor.enterPlayMode());
  KIMIA_REQUIRE(!editor.sidesSwapped());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "first");
  const Vec3 mark = editor.playerPosition();  // the rest mark, before the turn
  // Walk the clock up to just before the break, then watch the switch frame
  // for its whistle — the first half plays straight, ends unchanged.
  for (i32 i = 0; i < 85; ++i) {
    editor.update(1.0 / 60.0);
    kimia::pumpGameplayEvents(editor);
  }
  KIMIA_REQUIRE(!editor.sidesSwapped());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "first");
  bool whistled = false;
  for (i32 i = 0; i < 30 && !editor.sidesSwapped(); ++i) {
    editor.update(1.0 / 60.0);
    for (const char* cue : kimia::pumpGameplayEvents(editor)) {
      if (std::string(cue) == "whistle") whistled = true;
    }
  }
  KIMIA_REQUIRE(whistled);
  KIMIA_REQUIRE(editor.sidesSwapped());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "second");
  // The touchline camera walked to the other end (yaw π) and the human rests
  // on the 180°-rotated mark.
  const std::optional<f64> yaw = editor.cameraHomeYaw();
  KIMIA_REQUIRE(yaw.has_value());
  KIMIA_REQUIRE(std::abs(*yaw - 3.14159265358979323846) < 1e-9);
  // The human rests on the 180°-rotated mark.
  const Vec3 restAfter = editor.playerPosition();
  KIMIA_REQUIRE(std::abs(restAfter.z + mark.z) < 1e-6);
  KIMIA_REQUIRE(std::abs(restAfter.x + mark.x) < 1e-6);
  // The stick stays screen-relative: "toward -Z" on the pad is now "up the
  // screen" again, which is world +Z after the turn.
  editor.setPlayerPosition(Vec3{1.0, mark.y, 0.0});
  editor.setMoveInput(0.0, -1.0);
  for (i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  editor.setMoveInput(0.0, 0.0);
  KIMIA_REQUIRE(editor.playerPosition().z > 0.5);
  // The +Z net changed hands: a ball through it now belongs to team 1.
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 6.4});
  editor.setBallVelocity(Vec3{0.0, 0.0, 9.0});
  for (i32 i = 0; i < 30; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 0U);
}
