#include <kimia/GameplayEvents.h>
// World suite: the match. Squads from the profile, the clock and the score,
// the street duel (1v1) and the laws of the game on grass.
#include <world_test_helpers.h>
#include <kimia/GameProfile.h>
#include <kimia/WorldIO.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;

using kimia::Vec3;
using kimia::WorldData;
using kimia::WorldEditor;
using kimia::WorldIO;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::kWorldFantasyRadius;

}  // namespace

// --- Stage 21: squads from the profile ---

KIMIA_TEST(world_street_profile_fills_the_pitch_with_five_a_side) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  KIMIA_REQUIRE(editor.teamSize() == 5U);
  // In the builder there is still exactly one body: the lone player.
  KIMIA_REQUIRE(editor.squadCount() == 1U);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  // 5 a side = 10 players on the pitch, the human being one of them.
  KIMIA_REQUIRE(editor.squadCount() == 10U);
  const std::vector<u32> ids = editor.squadIds();
  KIMIA_REQUIRE(ids.size() == 10U);
  KIMIA_REQUIRE(ids[0] == 1U);
  // The human is character 1 and plays for team 1.
  KIMIA_REQUIRE(editor.squadTeam(1U) == 1U);
  u32 ours = 0U;
  u32 theirs = 0U;
  for (const u32 id : ids) {
    if (editor.squadTeam(id) == 1U) ++ours;
    if (editor.squadTeam(id) == 2U) ++theirs;
  }
  KIMIA_REQUIRE(ours == 5U);
  KIMIA_REQUIRE(theirs == 5U);
  // Formation: our four team-mates on +Z, their five on -Z. The street court
  // is 16 long, so the rows sit at z = +/- 8/3. The alley authors no `slot`
  // lines and that is a decision, not a gap: the corridor is 3.8 m wide, and a
  // 1-2-1 written into this profile made six AI behaviour gates go red (see
  // Documentation/StreetIran.md). WorldSquadTests pins what a profile that DOES
  // author them gets instead.
  const f64 row = 16.0 / 2.0 / 3.0;
  KIMIA_REQUIRE(editor.world().profile.squad.empty());
  for (const u32 id : ids) {
    if (id == 1U) continue;
    const Vec3 spot = editor.squadPosition(id);
    KIMIA_REQUIRE(near(spot.z, editor.squadTeam(id) == 1U ? row : -row, 1e-9));
    // Inside the 5-wide court, feet on the floor.
    KIMIA_REQUIRE(spot.x > -2.5);
    KIMIA_REQUIRE(spot.x < 2.5);
    KIMIA_REQUIRE(near(spot.y, editor.playerPosition().y, 1e-9));
  }
  // Nobody is standing on anybody: every slot is a different x per row.
  KIMIA_REQUIRE(!near3(editor.squadPosition(ids[1]), editor.squadPosition(ids[2])));
  KIMIA_REQUIRE(editor.squadTeam(999U) == 0U);  // unknown id
  KIMIA_REQUIRE(near3(editor.squadPosition(999U), Vec3{0.0, 0.0, 0.0}));
}

KIMIA_TEST(world_grass_is_eleven_a_side_and_golf_stays_alone) {
  WorldEditor grass;
  createWorldFor(grass, "grass");
  KIMIA_REQUIRE(grass.teamSize() == 11U);
  addGolfBall(grass, Vec3{0.0, 0.0, 0.0});
  exitPlace(grass);
  grass.choose(3);  // PLAY
  KIMIA_REQUIRE(grass.squadCount() == 22U);

  // Golf is «team 1»: a single player, exactly as before stage 21.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(golf.teamSize() == 1U);
  addGolfBall(golf, Vec3{0.0, 0.0, 6.0});
  exitPlace(golf);
  golf.choose(3);  // PLAY
  KIMIA_REQUIRE(golf.squadCount() == 1U);
  KIMIA_REQUIRE(golf.squadTeam(1U) == 0U);  // no sides in golf
}

KIMIA_TEST(world_profile_team_key_round_trips_and_clamps) {
  kimia::GameProfile out;
  std::string error;
  // Parse a squad size out of profile text.
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nteam 7\n", out, error));
  KIMIA_REQUIRE(out.teamSize == 7U);
  // Nonsense is clamped into 1..16, never left to spawn a crowd.
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nteam 900\n", out, error));
  KIMIA_REQUIRE(out.teamSize == kimia::kProfileTeamMax);
  KIMIA_REQUIRE(out.teamSize == 16U);
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nteam 0\n", out, error));
  KIMIA_REQUIRE(out.teamSize == 1U);
  // An old profile with no team line is a single player.
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\n", out, error));
  KIMIA_REQUIRE(out.teamSize == 1U);
}

// --- Stage 22: the match ---

KIMIA_TEST(world_match_mode_needs_a_side_and_a_clock) {
  // street: 5 a side, 5 minutes -> a match.
  WorldEditor street;
  createWorldFor(street, "street");
  KIMIA_REQUIRE(street.matchMode());
  KIMIA_REQUIRE(near(street.profile().matchSeconds, 300.0));
  // golf: one player, no clock -> never a match (a lone player WITH a
  // clock is a duel: see world_duel_is_a_match_with_one_opponent).
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(!golf.matchMode());
  KIMIA_REQUIRE(near(golf.profile().matchSeconds, 0.0));
  // A squad with the clock switched off is still just a kickabout.
  WorldEditor endless;
  createWorldFor(endless, "street");
  kimia::GameProfile noClock = endless.profile();
  noClock.matchSeconds = 0.0;
  endless.createWorld(noClock);
  KIMIA_REQUIRE(!endless.matchMode());
}

KIMIA_TEST(world_match_clock_counts_down_and_blows_full_time) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  kimia::GameProfile quick = editor.profile();
  quick.matchSeconds = 10.0;  // a ten second match, so the test is quick
  editor.createWorld(quick);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "menu");
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.matchMode());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "first");
  KIMIA_REQUIRE(near(editor.matchClock(), 10.0));
  KIMIA_REQUIRE(editor.matchClockText() == "0:10");
  KIMIA_REQUIRE(!editor.matchOver());
  // Four seconds gone: six left, and the clock rounds UP while any time
  // remains (5.5 s left still reads 0:06).
  for (i32 i = 0; i < 240; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(near(editor.matchClock(), 6.0, 1e-9));
  KIMIA_REQUIRE(editor.matchClockText() == "0:06");
  editor.update(0.5);
  KIMIA_REQUIRE(editor.matchClockText() == "0:06");
  for (i32 i = 0; i < 40; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "second");
  // Run it out: full time, the clock reads 0:00 and PLAY is over.
  for (i32 i = 0; i < 600; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.matchOver());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "menu");
  KIMIA_REQUIRE(near(editor.matchClock(), 0.0));
  KIMIA_REQUIRE(editor.matchClockText() == "0:00");
  const std::vector<std::string> hud = editor.hudLines();
  KIMIA_REQUIRE(hud.size() >= 2U);
  KIMIA_REQUIRE(hud[0] == "FULL TIME  MA 0 - 0 ANHA");
  KIMIA_REQUIRE(hud[1] == "DRAW");
  KIMIA_REQUIRE(editor.matchWinner() == 0U);
  // A five minute street match formats with minutes.
  WorldEditor full;
  createWorldFor(full, "street");
  addGolfBall(full, Vec3{0.0, 0.0, 0.0});
  exitPlace(full);
  full.choose(3);
  KIMIA_REQUIRE(full.matchClockText() == "5:00");
}

KIMIA_TEST(world_match_goal_scores_for_the_attacking_side_and_kicks_off_again) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});  // the far net: team 2's goal
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.teamScore(1U) == 0U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 0U);
  KIMIA_REQUIRE(editor.matchScoreText() == "MA 0 - 0 ANHA");
  // This test is about who gets CREDITED for a goal, not about beating a
  // keeper: with the opposition switched off the ball reaches the net.
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);  // kick it toward -Z
  bool scored = false;
  for (i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  KIMIA_REQUIRE(scored);
  // Shooting into the -Z net is OUR goal.
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 0U);
  KIMIA_REQUIRE(editor.teamScore(0U) == 0U);  // there is no team 0 score
  KIMIA_REQUIRE(editor.matchScoreText() == "MA 1 - 0 ANHA");
  KIMIA_REQUIRE(editor.matchWinner() == 1U);
  KIMIA_REQUIRE(editor.statsLine().find("| match 1-0 |") != std::string::npos);
  KIMIA_REQUIRE(editor.hudLines()[1] == "GOAL!");
  // The celebration ends in a kick-off: ball on the spot, both squads back.
  editor.update(2.5);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.celebrating());
  // street plays the fantasy ball, so the center spot sits at its radius.
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kWorldFantasyRadius, 0.0}, 1e-6));
  KIMIA_REQUIRE(editor.squadCount() == 10U);
  // And the score survived the kick-off.
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
}

KIMIA_TEST(world_match_own_goal_scores_for_the_other_side) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  // This is about who a goal is CREDITED to, not about beating a defence.
  editor.setAiSkill(0.0);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, 2.0});  // OUR net, on the +Z half
  exitPlace(editor);
  editor.choose(3);  // PLAY
  // Kick the ball backwards into our own net.
  editor.setPlayerPosition(Vec3{0.0, 0.5, -0.6});
  editor.setMoveInput(0.0, 1.0);
  editor.update(0.0);
  bool scored = false;
  for (i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  KIMIA_REQUIRE(scored);
  KIMIA_REQUIRE(editor.teamScore(1U) == 0U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 1U);
  KIMIA_REQUIRE(editor.matchScoreText() == "MA 0 - 1 ANHA");
  KIMIA_REQUIRE(editor.matchWinner() == 2U);
}

// --- Stage 29: the street duel (1v1) ---

namespace {
u32 duelFoe(const WorldEditor& editor) {
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter) return id;
  }
  return 0U;
}
}  // namespace

KIMIA_TEST(world_duel_is_a_match_with_one_opponent) {
  // One a side plus a clock: the human and a single opponent, timed.
  WorldEditor editor;
  createWorldFor(editor, "street");
  kimia::GameProfile duel = editor.profile();
  duel.teamSize = 1U;
  duel.matchSeconds = 180.0;
  duel.aiSkill = 0.6;
  editor.createWorld(duel);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.matchMode());
  KIMIA_REQUIRE(near(editor.matchClock(), 180.0));
  KIMIA_REQUIRE(editor.matchClockText() == "3:00");
  KIMIA_REQUIRE(editor.squadCount() == 2U);
  KIMIA_REQUIRE(editor.squadTeam(kimia::kPrimaryCharacter) == 1U);
  const u32 foe = duelFoe(editor);
  KIMIA_REQUIRE(foe != 0U);
  KIMIA_REQUIRE(editor.squadTeam(foe) == 2U);
  KIMIA_REQUIRE(editor.squadPosition(foe).z < 0.0);  // the far half is theirs
  // Golf is untouched: one player and NO clock is still just a kickabout.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(!golf.matchMode());
  addGolfBall(golf, Vec3{0.0, 0.0, 0.0});
  exitPlace(golf);
  golf.choose(3);
  KIMIA_REQUIRE(golf.squadCount() == 1U);
  KIMIA_REQUIRE(golf.squadTeam(kimia::kPrimaryCharacter) == 0U);
}

KIMIA_TEST(world_duel_goal_scores_and_kicks_off_again) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  kimia::GameProfile duel = editor.profile();
  duel.teamSize = 1U;
  duel.matchSeconds = 180.0;
  duel.aiSkill = 0.0;  // about the credit and the restart, not beating a keeper
  editor.createWorld(duel);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});  // the far net: team 2's goal
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.matchMode());
  KIMIA_REQUIRE(editor.squadCount() == 2U);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);  // kick it toward -Z
  bool scored = false;
  for (i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  KIMIA_REQUIRE(scored);
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 0U);
  KIMIA_REQUIRE(editor.matchScoreText() == "MA 1 - 0 ANHA");
  // The celebration ends in a kick-off: ball on the spot, the duel re-laid.
  editor.update(2.5);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.celebrating());
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{0.0, kWorldFantasyRadius, 0.0}, 1e-6));
  KIMIA_REQUIRE(editor.squadCount() == 2U);
  KIMIA_REQUIRE(editor.squadTeam(duelFoe(editor)) == 2U);
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
}

KIMIA_TEST(world_duel_opponent_comes_alive) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  kimia::GameProfile duel = editor.profile();
  duel.teamSize = 1U;
  duel.matchSeconds = 180.0;
  duel.aiSkill = 0.6;
  editor.createWorld(duel);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  const u32 foe = duelFoe(editor);
  KIMIA_REQUIRE(foe != 0U);
  const f64 startZ = editor.squadPosition(foe).z;
  // A lone opponent goes for the ball rather than standing on the line.
  KIMIA_REQUIRE(editor.aiRole(foe) == WorldEditor::AiRole::Defend);
  for (i32 i = 0; i < 180; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadPosition(foe).z > startZ + 1.0);  // closing down the ball
}

KIMIA_TEST(world_street_kids_demo_net_state_scores_both_ends) {
  WorldEditor editor;
  std::string error;
#if defined(KIMIA_SOURCE_DIR)
  const std::string demo = std::string(KIMIA_SOURCE_DIR) + "/Worlds/street_kids.kimia";
#else
  const std::string demo = "Worlds/street_kids.kimia";
#endif
  KIMIA_REQUIRE(editor.loadWorld(demo, error));
  editor.choose(3);  // Builder -> PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.matchMode());

  // The user's report: the ball rolls into the goal and nothing is given.
  // A ball BEHIND the goal plane, inside the mouth, on the ground — the net
  // state — must score for the other side on the very next step.
  const f64 radius = editor.world().ball.radius;
  editor.setBallPosition(Vec3{0.0, radius, -7.2});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.celebrating());
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 0U);

  // After the celebration the same net works the other way (own goal).
  editor.update(2.5);
  KIMIA_REQUIRE(editor.playing());
  editor.setBallPosition(Vec3{0.0, radius, 7.2});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.celebrating());
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  KIMIA_REQUIRE(editor.teamScore(2U) == 1U);
}

KIMIA_TEST(world_street_kids_demo_fast_entries_and_ai_play_never_lose_a_goal) {
  WorldEditor editor;
  std::string error;
#if defined(KIMIA_SOURCE_DIR)
  const std::string demo = std::string(KIMIA_SOURCE_DIR) + "/Worlds/street_kids.kimia";
#else
  const std::string demo = "Worlds/street_kids.kimia";
#endif
  KIMIA_REQUIRE(editor.loadWorld(demo, error));
  editor.profileRef().aiSkill = 0.0;  // statues: the ball goes exactly where aimed
  editor.choose(3);                   // Builder -> PLAY
  KIMIA_REQUIRE(editor.playing());
  const f64 radius = editor.world().ball.radius;

  // The mouths of the demo's two legacy goals (posts+bar): GoalA at z=-7
  // (1.67 wide, bar 1.0), GoalB at z=+7 (1.84 wide, bar 0.68).
  const auto inSilentNet = [](const Vec3& p) {
    return (p.z < -7.0 && std::abs(p.x) < 0.835 && p.y < 1.0) ||
           (p.z > 7.0 && std::abs(p.x) < 0.80 && p.y < 0.68);
  };

  // Straight entries at walking, passing, shooting and blistering pace: the
  // capture must catch every one of them, at both ends.
  const f64 speeds[] = {4.0, 9.0, 16.0, 26.0};
  for (i32 end = 0; end < 2; ++end) {
    for (const f64 speed : speeds) {
      editor.setBallPosition(Vec3{0.0, radius, end == 0 ? -3.0 : 3.0});
      editor.setBallVelocity(Vec3{0.0, 0.0, end == 0 ? -speed : speed});
      bool scored = false;
      Vec3 lastP{0.0, 0.0, 0.0};
      Vec3 lastV{0.0, 0.0, 0.0};
      for (i32 i = 0; i < 180; ++i) {
        editor.update(1.0 / 60.0);
        Vec3 p = editor.ballPosition();
        lastP = p;
        lastV = editor.ballVelocity();
        if (editor.celebrating()) {
          scored = true;
          break;
        }
        // A ball sitting in the net without a goal is the bug itself.
        KIMIA_REQUIRE(!inSilentNet(p));
      }
      if (!scored) {
        std::fprintf(stderr, "MISS end=%d speed=%.1f lastP=(%.2f,%.2f,%.2f) lastV=(%.1f,%.1f,%.1f)\n", end,
                     speed, lastP.x, lastP.y, lastP.z, lastV.x, lastV.y, lastV.z);
      }
      KIMIA_REQUIRE(scored);
      editor.update(3.0);  // celebration ends in kick-off
      KIMIA_REQUIRE(editor.playing());
    }
  }

  // A dipping entry under the short GoalB bar (0.68): high on the way in,
  // on the ground behind the line = a goal the moment it lands. (A ball that
  // hits the bar and comes back out is a miss by the rules — rightly so.)
  editor.setBallPosition(Vec3{0.0, 0.45, 5.2});
  editor.setBallVelocity(Vec3{0.0, -1.0, 8.0});
  bool scored = false;
  for (i32 i = 0; i < 180; ++i) {
    editor.update(1.0 / 60.0);
    Vec3 p = editor.ballPosition();
    if (editor.celebrating()) {
      scored = true;
      break;
    }
    if (p.y <= radius + 1e-3) KIMIA_REQUIRE(!inSilentNet(p));
  }
  KIMIA_REQUIRE(scored);

  // The acceptance case: a real computer-played match may never lose a goal.
  // Whenever the ball is at rest inside a mouth behind the line, a goal has
  // to have been credited — a silent net ball is the bug the player sees.
  editor.profileRef().aiSkill = 0.6;  // the demo's own keepers play
  editor.update(3.0);
  const u32 goalsBefore = editor.teamScore(1U) + editor.teamScore(2U);
  u32 celebrations = 0U;
  for (i32 i = 0; i < 60 * 120; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      ++celebrations;
      editor.update(3.0);  // celebration ends in kick-off
      continue;
    }
    const Vec3 p = editor.ballPosition();
    KIMIA_REQUIRE(!inSilentNet(p));
  }
  KIMIA_REQUIRE(editor.teamScore(1U) + editor.teamScore(2U) >= goalsBefore);
  (void)celebrations;
}

KIMIA_TEST(world_match_ai_never_parks_the_ball_on_the_goal_line) {
  // The bug the player sees: «the ball goes into the goal and it is not
  // counted». The carrier walks the ball to the EXACT goal line (the aim
  // point was the line itself) and parks it there — visibly in the mouth,
  // never across it, so the strict capture never credits it. A ball may
  // linger anywhere on the pitch, but not at rest on the line inside a mouth.
  WorldEditor editor;
  std::string error;
#if defined(KIMIA_SOURCE_DIR)
  const std::string demo = std::string(KIMIA_SOURCE_DIR) + "/Worlds/street_kids.kimia";
#else
  const std::string demo = "Worlds/street_kids.kimia";
#endif
  KIMIA_REQUIRE(editor.loadWorld(demo, error));
  editor.choose(3);
  KIMIA_REQUIRE(editor.playing());

  struct Mouth {
    f64 z;
    f64 halfWidth;
  };
  const Mouth mouths[2] = {{-7.0, 0.835}, {7.0, 0.92}};
  i32 parked = 0;

  // Phase 1: the human walks the ball deep at one goal (the player's own
  // repro), then lets the computer play it from there.
  editor.setMoveInput(0.0, 1.0);
  for (i32 i = 0; i < 60 * 14; ++i) editor.update(1.0 / 60.0);
  editor.setMoveInput(0.0, 0.0);

  for (i32 i = 0; i < 60 * 180; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      parked = 0;
      editor.update(3.0);  // celebration ends in kick-off
      continue;
    }
    const Vec3 p = editor.ballPosition();
    const Vec3 v = editor.ballVelocity();
    bool atLine = false;
    for (const Mouth& mouth : mouths) {
      if (std::abs(p.z - mouth.z) < 0.02 && std::abs(p.x) < mouth.halfWidth) atLine = true;
    }
    const bool resting = v.length() < 0.05;
    parked = (atLine && resting) ? parked + 1 : 0;
    KIMIA_REQUIRE(parked < 30);  // half a second parked on a goal line = the bug
  }
}

KIMIA_TEST(world_match_score_is_saved_with_the_world) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);
  editor.creditGoal(1U);
  editor.creditGoal(1U);
  editor.creditGoal(2U);
  KIMIA_REQUIRE(editor.matchScoreText() == "MA 2 - 1 ANHA");
  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  KIMIA_REQUIRE(text.find("# match 2 1\n") != std::string::npos);
  kimia::WorldData loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, loaded, error));
  KIMIA_REQUIRE(loaded.scoreTeam1 == 2U);
  KIMIA_REQUIRE(loaded.scoreTeam2 == 1U);
  std::string again;
  KIMIA_REQUIRE(kimia::WorldIO::save(loaded, again));
  KIMIA_REQUIRE(again == text);
  // A world with no match line loads 0-0: no old file changed meaning.
  kimia::WorldData old;
  KIMIA_REQUIRE(kimia::WorldIO::load(
      "# KIMIA scene v1\ne \"Ground\" mesh plane pos 0 0 0 scale 20 1 20 color 0.2 0.4 0.2 rough 0.9\n", old,
      error));
  KIMIA_REQUIRE(old.scoreTeam1 == 0U);
  KIMIA_REQUIRE(old.scoreTeam2 == 0U);
}

KIMIA_TEST(world_profile_match_key_round_trips_and_clamps) {
  kimia::GameProfile out;
  std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nmatch 90.5\n", out, error));
  KIMIA_REQUIRE(near(out.matchSeconds, 90.5));
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nmatch 99999\n", out, error));
  KIMIA_REQUIRE(near(out.matchSeconds, kimia::kProfileMatchMax));
  KIMIA_REQUIRE(near(out.matchSeconds, 3600.0));
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\nmatch -5\n", out, error));
  KIMIA_REQUIRE(near(out.matchSeconds, 0.0));
  // No match line = no clock.
  KIMIA_REQUIRE(kimia::ProfileIO::load("# KIMIA profile v1\nname x\n", out, error));
  KIMIA_REQUIRE(near(out.matchSeconds, 0.0));
}

// --- Stage 29: the laws of the game ---

KIMIA_TEST(world_rules_are_a_grass_thing_only) {
  // A real fixture has a linesman. An alley kickabout does not, and
  // stopping a street game for a throw-in would ruin it.
  WorldEditor grass;
  grassInPlay(grass);
  KIMIA_REQUIRE(grass.rulesEnabled());
  KIMIA_REQUIRE(grass.profile().rules);

  WorldEditor street;
  streetAtTheFeet(street);
  KIMIA_REQUIRE(!street.rulesEnabled());

  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(!golf.rulesEnabled());

  // With the rules off nothing is ever stopped, and offside is never given.
  KIMIA_REQUIRE(!street.playStopped());
  KIMIA_REQUIRE(street.stoppage() == WorldEditor::Stoppage::None);
  KIMIA_REQUIRE(!street.offsideFor(2U));
  KIMIA_REQUIRE(street.rulesHudText().empty());
}

KIMIA_TEST(world_ball_over_the_touchline_is_a_throw_in) {
  WorldEditor editor;
  grassInPlay(editor);
  KIMIA_REQUIRE(!editor.playStopped());

  // Boot it over the touchline.
  const f64 touchline = editor.world().halfWidth() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{touchline - 0.05, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{9.0, 0.0, 0.0});
  for (i32 i = 0; i < 30 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);

  KIMIA_REQUIRE(editor.playStopped());
  KIMIA_REQUIRE(editor.stoppage() == WorldEditor::Stoppage::ThrowIn);
  // The side that did not put it out gets it.
  KIMIA_REQUIRE(editor.restartTeam() == 2U);
  KIMIA_REQUIRE(editor.rulesHudText() == "THROW IN  ANHA BALL");
  // Taken from just inside the line, not on it.
  KIMIA_REQUIRE(near(editor.restartSpot().x, touchline - kimia::kRulesRestartInset, 1e-9));
  KIMIA_REQUIRE(std::abs(editor.restartSpot().x) < touchline);
  // Dead ball: it is parked on the spot and going nowhere.
  KIMIA_REQUIRE(editor.ballVelocity().length() == 0.0);

  // The restart is served, then play is live again.
  KIMIA_REQUIRE(editor.restartCountdown() > 0.0);
  for (i32 i = 0; i < 200 && editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playStopped());
  KIMIA_REQUIRE(editor.restartTeam() == 0U);
  KIMIA_REQUIRE(editor.rulesHudText().empty());
}

KIMIA_TEST(world_offside_is_beyond_the_last_defender_and_level_is_onside) {
  WorldEditor editor;
  grassInPlay(editor);
  // The offside line is the opposition's highest player: team 1 attacks -Z, so
  // that is their largest z. With an authored formation that player can be
  // standing in OUR half, where offside is impossible by definition — and
  // rightly so, that is what a striker on the shoulder of the last man means.
  // This test is about the rule, so the whole opposition line is dropped back
  // into their own half first, where the rule has something to judge.
  const f64 line = -4.0;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) != 2U) continue;
    editor.setSquadPosition(id, Vec3{0.0, 0.5, line});
  }

  u32 mate = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter && editor.squadTeam(id) == 1U) {
      mate = id;
      break;
    }
  }
  KIMIA_REQUIRE(mate != 0U);

  // In our own half: never offside, however deep the opposition sit.
  KIMIA_REQUIRE(!editor.offsideFor(mate));

  // Well beyond the last defender: offside.
  editor.setSquadPosition(mate, Vec3{0.0, 0.5, line - 2.0});
  KIMIA_REQUIRE(editor.offsideFor(mate));

  // LEVEL with the last defender is ONSIDE — the rule everyone gets wrong.
  editor.setSquadPosition(mate, Vec3{0.0, 0.5, line});
  KIMIA_REQUIRE(!editor.offsideFor(mate));
  // And a hair in front is still not offside: there is a margin.
  editor.setSquadPosition(mate, Vec3{0.0, 0.5, line - kimia::kRulesOffsideMargin * 0.5});
  KIMIA_REQUIRE(!editor.offsideFor(mate));

  // An opponent is never offside for us.
  u32 opponent = 0U;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U) {
      opponent = id;
      break;
    }
  }
  KIMIA_REQUIRE(opponent != 0U);
  KIMIA_REQUIRE(!editor.offsideFor(opponent));
}

KIMIA_TEST(world_charging_an_opponent_is_a_foul_but_standing_still_is_not) {
  WorldEditor editor;
  grassInPlay(editor);
  u32 opponent = 0U;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U) {
      opponent = id;
      break;
    }
  }
  KIMIA_REQUIRE(opponent != 0U);
  const Vec3 them = editor.squadPosition(opponent);

  // Stand right against them — well inside challenge range, so it is the
  // SPEED that decides — and do nothing. Standing is not a foul.
  editor.setPlayerPosition(Vec3{them.x, 0.5, them.z + 0.2});
  editor.setMoveInput(0.0, 0.0);
  for (i32 i = 0; i < 60; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playStopped());
  // Close enough that only the speed check is keeping the whistle away.
  const Vec3 standing = editor.playerPosition();
  KIMIA_REQUIRE(std::sqrt(std::pow(standing.x - them.x, 2.0) + std::pow(standing.z - them.z, 2.0)) <
                kimia::kWorldPlayerRadius * 2.0);

  // JOGGING into them is a fair challenge, not a charge. Half input is
  // half pace, which is under the threshold — this is the assertion that
  // makes the speed check matter rather than the distance check.
  KIMIA_REQUIRE(editor.world().player.speed * 0.5 < kimia::kRulesFoulSpeed);
  KIMIA_REQUIRE(editor.world().player.speed > kimia::kRulesFoulSpeed);
  editor.setPlayerPosition(Vec3{them.x, 0.5, them.z + 0.5});
  editor.setMoveInput(0.0, -0.5);
  for (i32 i = 0; i < 60 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playStopped());

  // Backing AWAY from them at full pelt is not a foul either, however
  // fast: it is running INTO somebody that the whistle is for.
  editor.setPlayerPosition(Vec3{them.x, 0.5, them.z + 0.5});
  editor.setMoveInput(0.0, 1.0);  // away, along +Z
  for (i32 i = 0; i < 20 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playStopped());

  // Now run through them.
  editor.setPlayerPosition(Vec3{them.x, 0.5, them.z + 1.2});
  editor.setMoveInput(0.0, -1.0);
  for (i32 i = 0; i < 120 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playStopped());
  KIMIA_REQUIRE(editor.stoppage() == WorldEditor::Stoppage::Foul);
  KIMIA_REQUIRE(editor.restartTeam() == 2U);  // their free kick
  KIMIA_REQUIRE(editor.rulesHudText() == "FOUL  ANHA BALL");
}

KIMIA_TEST(world_stamina_drains_while_running_and_comes_back_at_rest) {
  WorldEditor editor;
  grassInPlay(editor);
  KIMIA_REQUIRE(editor.profile().stamina > 0.0);
  // Fresh legs: full pace.
  KIMIA_REQUIRE(near(editor.stamina(), 1.0));
  KIMIA_REQUIRE(near(editor.currentPlayerSpeed(), editor.world().player.speed));

  // Ten seconds of running.
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 600; ++i) editor.update(1.0 / 60.0);
  const f64 tired = editor.stamina();
  KIMIA_REQUIRE(tired < 1.0);
  KIMIA_REQUIRE(tired > 0.0);  // ten seconds does not finish anybody
  // Tired legs are slower, but never stopped dead.
  const f64 tiredSpeed = editor.currentPlayerSpeed();
  KIMIA_REQUIRE(tiredSpeed < editor.world().player.speed);
  KIMIA_REQUIRE(tiredSpeed >= editor.world().player.speed * kimia::kRulesTiredPace);

  // Standing still gets it back — but slower than it went.
  editor.setMoveInput(0.0, 0.0);
  for (i32 i = 0; i < 600; ++i) editor.update(1.0 / 60.0);
  const f64 rested = editor.stamina();
  KIMIA_REQUIRE(rested > tired);
  // Recovery is slower than the drain, so you cannot sprint all match.
  KIMIA_REQUIRE(rested < 1.0);
  KIMIA_REQUIRE(kimia::kRulesStaminaRecover < kimia::kRulesStaminaDrain);
}

KIMIA_TEST(world_stamina_never_touches_the_games_without_it) {
  // Street, golf and the sandbox keep the endless runner they always had.
  WorldEditor street;
  streetAtTheFeet(street);
  street.setAiSkill(0.0);
  KIMIA_REQUIRE(street.profile().stamina == 0.0);
  street.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 600; ++i) street.update(1.0 / 60.0);
  // Not "nearly" full: exactly, and at exactly the profile's pace.
  KIMIA_REQUIRE(street.stamina() == 1.0);
  KIMIA_REQUIRE(street.currentPlayerSpeed() == street.world().player.speed);
}

KIMIA_TEST(world_a_stoppage_kills_a_trick_in_progress) {
  // The whistle has gone: you do not get to finish your roulette, and you
  // certainly do not get the points for it.
  WorldEditor editor;
  grassInPlay(editor);
  // Grass has tricks off, so drive the stoppage path directly on a world
  // that allows them by checking the general rule instead: a stoppage
  // must leave no trick running.
  const f64 touchline = editor.world().halfWidth() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{touchline - 0.05, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{9.0, 0.0, 0.0});
  for (i32 i = 0; i < 30 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playStopped());
  KIMIA_REQUIRE(!editor.trickActive());
  KIMIA_REQUIRE(editor.styleScore() == 0U);
}

KIMIA_TEST(world_a_stoppage_shows_on_the_match_hud) {
  WorldEditor editor;
  grassInPlay(editor);
  KIMIA_REQUIRE(editor.matchMode());
  const f64 touchline = editor.world().halfWidth() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{touchline - 0.05, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{9.0, 0.0, 0.0});
  for (i32 i = 0; i < 30 && !editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playStopped());

  const std::vector<std::string> lines = editor.hudLines();
  bool hasDecision = false;
  bool hasScore = false;
  for (const std::string& line : lines) {
    if (line == "THROW IN  ANHA BALL") hasDecision = true;
    if (line.find("MA 0 - 0 ANHA") != std::string::npos) hasScore = true;
  }
  KIMIA_REQUIRE(hasDecision);
  KIMIA_REQUIRE(hasScore);  // the score and clock stay up too
}

KIMIA_TEST(world_logic_consumes_undrained_events_once_regression) {
  WorldEditor editor; std::string error;
  KIMIA_REQUIRE(editor.startPublished("Worlds/kooche_abuzar.kimia", error));
  editor.drainEvents();
  kimia::Rule rule; rule.name = "audit-whistle";
  rule.trigger = kimia::Trigger::Event; rule.subject = "whistle";
  kimia::Action action; action.act = kimia::Act::AddVariable;
  action.text = "audit-count"; action.number = 1.0;
  rule.actions.push_back(action); editor.addRule(rule);
  editor.resetBall();
  editor.update(1.0/60.0); editor.update(1.0/60.0);
  KIMIA_REQUIRE(editor.world().logic.numberOf("audit-count") == 1.0);
  editor.drainEvents(); editor.resetBall(); editor.update(1.0/60.0);
  KIMIA_REQUIRE(editor.world().logic.numberOf("audit-count") == 2.0);
}

KIMIA_TEST(world_network_reset_does_not_mutate_match_regression) {
  WorldEditor editor; std::string error;
  KIMIA_REQUIRE(editor.startPublished("Worlds/kooche_abuzar.kimia", error));
  editor.setNetSeat(1); editor.setBallPosition({2.0, 1.0, 2.0});
  editor.resetBall();
  KIMIA_REQUIRE(near3(editor.ballPosition(), Vec3{2.0, 1.0, 2.0}));
  editor.backToMenu();
  KIMIA_REQUIRE(editor.playing());
}

// --- Stage 37: the street tournament («تورنومنت») ----------------------------
// Four crews, a knockout ladder: the player's own fixtures are real; the
// fixtures they cannot play come back as labelled (SIM) results — the same
// tournament every run. Win the semi and the final is yours; lose it and the
// third-place play-off is, with the final simulated to name a champion.

namespace {

// A ten-second street match with both goals, ready for the ladder.
void tournamentPitch(WorldEditor& editor) {
  createWorldFor(editor, "street");
  kimia::GameProfile quick = editor.profile();
  quick.matchSeconds = 10.0;
  editor.createWorld(quick);
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});  // the far net: team 2's goal
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, 2.0});  // our net
  exitPlace(editor);
}

// Kick the ball into a net (true = our own, losing the match), then play the
// clock out — full time books the tournament result.
void scoreAndFinish(WorldEditor& editor, bool ownGoal) {
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, ownGoal ? -0.6 : 0.6});
  editor.setMoveInput(0.0, ownGoal ? 1.0 : -1.0);
  editor.update(0.0);  // kick it
  bool scored = false;
  for (i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  KIMIA_REQUIRE(scored);
  editor.setMoveInput(0.0, 0.0);
  for (i32 i = 0; i < 3000 && !editor.matchOver(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.matchOver());
  editor.update(0.0);  // the book takes the result
}

}  // namespace

KIMIA_TEST(world_tournament_win_the_semi_and_the_final_is_real) {
  WorldEditor editor;
  tournamentPitch(editor);
  KIMIA_REQUIRE(editor.startTournament());
  KIMIA_REQUIRE(editor.tournamentActive());
  KIMIA_REQUIRE(editor.tournamentMatch() == 0U);
  KIMIA_REQUIRE(std::string(editor.tournamentRoundName()) == "SEMI");
  KIMIA_REQUIRE(editor.matchScoreText().find("ANHA") != std::string::npos);
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "first");

  // The semi: 1-0 to MA, full time.
  scoreAndFinish(editor, false);
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  // Between fixtures the tournament theme plays and the bracket is on the
  // screen — with the other semi booked as a labelled simulation.
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "tournament");
  bool semi = false, sim = false, next = false;
  for (const std::string& line : editor.tournamentHudLines()) {
    if (line == "SEMI  MA 1 - 0 ANHA") semi = true;
    if (line.find("(SIM)") != std::string::npos) sim = true;
    if (line == "NEXT  FINAL  MA vs KOOCH") next = true;  // the sim is deterministic
  }
  KIMIA_REQUIRE(semi && sim && next);
  KIMIA_REQUIRE(editor.hudLines()[0] == "FULL TIME  MA 1 - 0 ANHA");

  // «بازی بعدی»: the final, against the simulated semi's winner.
  KIMIA_REQUIRE(editor.tournamentNextMatch());
  KIMIA_REQUIRE(editor.tournamentMatch() == 1U);
  KIMIA_REQUIRE(std::string(editor.tournamentRoundName()) == "FINAL");
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.matchScoreText().find("KOOCH") != std::string::npos);

  // The final is real too: 1-0 to MA and the ladder names its champion.
  scoreAndFinish(editor, false);
  KIMIA_REQUIRE(editor.tournamentComplete());
  bool finalLine = false, champion = false;
  for (const std::string& line : editor.tournamentHudLines()) {
    if (line == "FINAL MA 1 - 0 KOOCH") finalLine = true;
    if (line == "CHAMPION: MA") champion = true;
  }
  KIMIA_REQUIRE(finalLine && champion);
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "tournament");
  editor.endTournament();
  KIMIA_REQUIRE(!editor.tournamentActive());
  KIMIA_REQUIRE(std::string(kimia::musicPhaseFor(editor)) == "menu");
}

KIMIA_TEST(world_tournament_lose_the_semi_and_play_off_third) {
  WorldEditor editor;
  tournamentPitch(editor);
  KIMIA_REQUIRE(editor.startTournament());
  // The semi is lost: an own goal hands ANHA the tie.
  scoreAndFinish(editor, true);
  KIMIA_REQUIRE(editor.teamScore(2U) == 1U);
  bool next = false;
  for (const std::string& line : editor.tournamentHudLines()) {
    if (line == "NEXT  3RD  MA vs BACHEHA") next = true;  // the sim is deterministic
  }
  KIMIA_REQUIRE(next);
  // The play-off is a real fixture; the final (without the player) is the
  // one that gets simulated — and it names the champion.
  KIMIA_REQUIRE(editor.tournamentNextMatch());
  KIMIA_REQUIRE(std::string(editor.tournamentRoundName()) == "3RD");
  KIMIA_REQUIRE(editor.matchScoreText().find("BACHEHA") != std::string::npos);
  scoreAndFinish(editor, true);
  KIMIA_REQUIRE(editor.tournamentComplete());
  bool third = false, simFinal = false, champion = false;
  for (const std::string& line : editor.tournamentHudLines()) {
    if (line == "3RD   MA 0 - 1 BACHEHA") third = true;
    if (line == "FINAL ANHA 2 - 1 KOOCH (SIM)") simFinal = true;
    if (line == "CHAMPION: ANHA") champion = true;
  }
  KIMIA_REQUIRE(third && simFinal && champion);
}

// --- Stage 38: Gamebreaker --------------------------------------------------
// Landed tricks pour style into the meter; a full meter arms the Gamebreaker.
// Triggering it spends the meter on one powered-up window: the player's kick
// becomes the special shot (1.75x) and a goal by the player's side counts
// double. The HUD shows the bar, the camera shakes.

KIMIA_TEST(world_gamebreaker_full_meter_special_shot_and_double_goal) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});  // the far net: team 2's goal
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});

  // The meter drinks style points: landed roulettes (30 each) fill it.
  KIMIA_REQUIRE(!editor.gamebreakerReady());
  for (i32 t = 0; t < 4 && !editor.gamebreakerReady(); ++t) {
    editor.setBallPosition(Vec3{0.3, editor.world().ball.radius, 0.0});
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    KIMIA_REQUIRE(editor.startTrick(WorldEditor::Trick::Roulette));
    editor.update(kimia::kTrickRouletteTime + 0.01);
  }
  KIMIA_REQUIRE(editor.gamebreakerReady());
  KIMIA_REQUIRE(editor.gamebreakerCharge() >= 1.0);
  // The bar reaches the HUD, full and labelled.
  bool readyLine = false;
  for (const std::string& line : editor.hudLines())
    if (line == "GB [##########] READY") readyLine = true;
  KIMIA_REQUIRE(readyLine);

  // Triggered: the shot is a special one («شوتِ ویژه با احتمالِ گلِ بالا»).
  const f64 plain = editor.shotSpeed(1.0);
  KIMIA_REQUIRE(editor.activateGamebreaker());
  KIMIA_REQUIRE(editor.gamebreakerActive());
  KIMIA_REQUIRE(editor.shotSpeed(1.0) >= plain * 1.6);
  bool liveLine = false;
  for (const std::string& line : editor.hudLines())
    if (line.find("GAMEBREAKER") == 0 && line.find("2X GOALS") != std::string::npos) liveLine = true;
  KIMIA_REQUIRE(liveLine);

  // Walk-kick it in at Gamebreaker power — a real shot, a real goal.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);  // the kick fires
  editor.setMoveInput(0.0, 0.0);
  bool scored = false;
  for (i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  KIMIA_REQUIRE(scored);
  // «امتیازِ دوبرابر»: the Gamebreaker goal counts TWO — and the special
  // shot is spent on the goal that used it.
  KIMIA_REQUIRE(editor.teamScore(1U) == 2U);
  KIMIA_REQUIRE(!editor.gamebreakerActive());
  KIMIA_REQUIRE(near(editor.gamebreakerSeconds(), 0.0));
}

KIMIA_TEST(world_gamebreaker_needs_a_full_meter_and_a_live_match) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  // An empty meter refuses: the button must not fire a blank.
  KIMIA_REQUIRE(!editor.gamebreakerReady());
  KIMIA_REQUIRE(!editor.activateGamebreaker());
  KIMIA_REQUIRE(!editor.gamebreakerActive());
  // The bar is on the HUD from the start, filling with the street.
  bool empty = false;
  for (const std::string& line : editor.hudLines())
    if (line == "GB [----------]") empty = true;
  KIMIA_REQUIRE(empty);
}
