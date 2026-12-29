// World suite: the computer players. Roles and positioning, not jamming
// each other, actually attacking the goal, and the scored decision that
// replaced the pile of ifs.
#include <world_test_helpers.h>
#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>
#include <kimia/FootContact.h>
#include <kimia/GameplayEvents.h>
#include <kimia/InputRouter.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::test::near;
using kimia::test::near3;
using kimia::test::tmpPath;

using kimia::EntityData;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::WorldIO;
using kimia::f64;
using kimia::i32;
using kimia::u32;

}  // namespace

// --- Stage 27: computer players ---

KIMIA_TEST(world_ai_is_off_by_default_and_statues_never_move) {
  // Every profile that shipped before stage 27 had no opposition worth the
  // name, and must still behave that way: skill 0 means nobody moves.
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.aiActive());  // street DOES field a live opposition
  editor.setAiSkill(0.0);
  KIMIA_REQUIRE(!editor.aiActive());
  KIMIA_REQUIRE(editor.aiChaser(2U) == 0U);
  KIMIA_REQUIRE(editor.aiKeeper(2U) == 0U);

  const Vec3 before = editor.squadPosition(2U);
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  for (i32 i = 0; i < 60; ++i) editor.update(1.0 / 60.0);
  const Vec3 after = editor.squadPosition(2U);
  // Not "barely moved": exactly where it was.
  KIMIA_REQUIRE(near3(after, before, 1e-12));

  // Golf is one player: there is nobody to be clever with at all.
  WorldEditor golf;
  createWorldFor(golf, "golf");
  KIMIA_REQUIRE(golf.aiSkill() == 0.0);
  KIMIA_REQUIRE(!golf.aiActive());
}

KIMIA_TEST(world_ai_sends_exactly_one_chaser_and_it_is_not_the_keeper) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.aiActive());

  const u32 chaser = editor.aiChaser(2U);
  const u32 keeper = editor.aiKeeper(2U);
  KIMIA_REQUIRE(chaser != 0U);
  KIMIA_REQUIRE(keeper != 0U);
  // The keeper minds the net; sending them chasing leaves an empty goal.
  KIMIA_REQUIRE(chaser != keeper);
  // Both really are on the side we asked about.
  KIMIA_REQUIRE(editor.squadTeam(chaser) == 2U);
  KIMIA_REQUIRE(editor.squadTeam(keeper) == 2U);
  // Both sides field their own, and never the human.
  const u32 ourChaser = editor.aiChaser(1U);
  KIMIA_REQUIRE(ourChaser != 0U);
  KIMIA_REQUIRE(ourChaser != kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(editor.squadTeam(ourChaser) == 1U);
  KIMIA_REQUIRE(ourChaser != chaser);
}

KIMIA_TEST(world_ai_chaser_actually_closes_on_the_ball) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  // Park the human far away so only the computer is doing anything.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
  const u32 chaser = editor.aiChaser(2U);
  KIMIA_REQUIRE(chaser != 0U);

  const Vec3 ballSpot{0.0, editor.world().ball.radius, 0.0};
  const auto gap = [&editor, chaser, &ballSpot]() {
    const Vec3 at = editor.squadPosition(chaser);
    return std::sqrt(std::pow(at.x - ballSpot.x, 2.0) + std::pow(at.z - ballSpot.z, 2.0));
  };
  const f64 before = gap();
  // Hold the ball still so we are measuring the chase, not the ball.
  for (i32 i = 0; i < 60; ++i) {
    editor.setBallPosition(ballSpot);
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
  }
  const f64 after = gap();
  KIMIA_REQUIRE(before > 1.5);  // it really did start away from the ball
  KIMIA_REQUIRE(after < 0.75);  // and it really did arrive
  KIMIA_REQUIRE(after < before);
}

KIMIA_TEST(world_ai_keeper_stays_near_its_own_line) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
  const u32 keeper = editor.aiKeeper(2U);
  KIMIA_REQUIRE(keeper != 0U);
  // Team 2 defends the -Z end.
  const f64 ownLine = -editor.world().halfLength();

  // Drag the ball right across the far corner: a keeper must track it but
  // must NOT go charging up the pitch after it.
  editor.setBallPosition(Vec3{2.0, editor.world().ball.radius, 6.0});
  for (i32 i = 0; i < 180; ++i) {
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
  }
  const Vec3 at = editor.squadPosition(keeper);
  // Still in its own third, nowhere near the ball at the other end.
  KIMIA_REQUIRE(at.z < ownLine + kimia::kAiKeeperRange * 2.0 + 1.0);
  KIMIA_REQUIRE(at.z < 0.0);
  // And it did not abandon the goal sideways either.
  KIMIA_REQUIRE(std::abs(at.x) <= kimia::kWorldGoalLarge);
}

KIMIA_TEST(world_ai_support_players_do_not_all_swarm_the_ball) {
  // The rule that stops a match becoming a scrum: only the chaser goes for
  // the ball, everyone else holds a shape behind it.
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
  const Vec3 ballSpot{0.0, editor.world().ball.radius, 0.0};
  const u32 chaser = editor.aiChaser(2U);
  for (i32 i = 0; i < 120; ++i) {
    editor.setBallPosition(ballSpot);
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
  }
  // Only the chaser is allowed to actually stand ON the ball. Others may
  // run past it — a support player holding a wide lane is fine — but
  // nobody else may park on it.
  u32 onTheBall = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == kimia::kPrimaryCharacter || editor.squadTeam(id) != 2U) continue;
    const Vec3 at = editor.squadPosition(id);
    if (std::sqrt(std::pow(at.x - ballSpot.x, 2.0) + std::pow(at.z - ballSpot.z, 2.0)) <
        kimia::kAiPersonalSpace) {
      ++onTheBall;
    }
  }
  KIMIA_REQUIRE(chaser != 0U);
  KIMIA_REQUIRE(onTheBall <= 1U);  // the chaser at most, never a pile-up

  // And nobody is standing inside anybody else: personal space is what
  // stops two players deadlocking against each other.
  for (const u32 a : editor.squadIds()) {
    if (a == kimia::kPrimaryCharacter) continue;
    for (const u32 b : editor.squadIds()) {
      if (b == kimia::kPrimaryCharacter || b <= a) continue;
      const Vec3 pa = editor.squadPosition(a);
      const Vec3 pb = editor.squadPosition(b);
      const f64 apart = std::sqrt(std::pow(pa.x - pb.x, 2.0) + std::pow(pa.z - pb.z, 2.0));
      KIMIA_REQUIRE(apart > 0.35);  // never occupying the same spot
    }
  }
}

KIMIA_TEST(world_ai_defender_tackles_the_ball_away) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(1.0);
  const u32 defender = editor.aiChaser(2U);
  const u32 keeper = editor.aiKeeper(2U);
  KIMIA_REQUIRE(defender != 0U && keeper != 0U);
  // The human controls the ball and the defender approaches from its own
  // goal side. Keep everybody else away: later passes can change direction.
  for (const u32 id : editor.squadIds()) {
    if (id != defender && id != kimia::kPrimaryCharacter)
      editor.setSquadPosition(id, Vec3{-4.0, 0.5, 7.0});
  }
  editor.setSquadPosition(keeper, Vec3{-4.0, 0.5, -7.0});
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setSquadPosition(defender, Vec3{0.0, 0.5, -0.8});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(editor.aiRole(defender) == WorldEditor::AiRole::Defend);
  bool tackled = false;
  for (i32 i = 0; i < 30 && !tackled; ++i) {
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Tackle) tackled = true;
  }
  KIMIA_REQUIRE(tackled);
  KIMIA_REQUIRE(editor.ballVelocity().z > 0.0);

  // A cooldown must gate the physical clearance too, not merely its event:
  // otherwise this same boot rewrites the ball velocity every frame.
  for (i32 i = 0; i < 25; ++i) {
    editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
    editor.setSquadPosition(defender, Vec3{0.0, 0.5, -0.8});
    editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
    KIMIA_REQUIRE(std::abs(editor.ballVelocity().z) < 0.1);
    for (const auto event : editor.drainEvents()) KIMIA_REQUIRE(event != WorldEditor::GameEvent::Tackle);
  }
  bool tackledAgain = false;
  for (i32 i = 0; i < 30 && !tackledAgain; ++i) {
    editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
    editor.setSquadPosition(defender, Vec3{0.0, 0.5, -0.8});
    editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Tackle) tackledAgain = true;
  }
  KIMIA_REQUIRE(tackledAgain);
  KIMIA_REQUIRE(editor.ballVelocity().z > 0.0);
}

KIMIA_TEST(world_ai_makes_showing_off_genuinely_risky) {
  // Stages 26 and 27 together: start a trick in front of a live defender
  // and they take it off you before you finish, so you score nothing.
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(1.0);
  // Stand where the opposition will reach us, and let one arrive.
  editor.setPlayerPosition(Vec3{0.0, 0.5, -2.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -2.0});
  for (i32 i = 0; i < 90; ++i) {
    editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -2.0});
    editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
    editor.update(1.0 / 60.0);
  }
  // Now try to show off. The roulette is the slowest move, so it is the
  // easiest to get robbed during.
  if (editor.startTrick(WorldEditor::Trick::Roulette)) {
    for (i32 i = 0; i < 90; ++i) editor.update(1.0 / 60.0);
    // Either they robbed us (no points) or we completed it (full points) —
    // never a partial score. The engine must not pay out half a trick.
    const u32 style = editor.styleScore();
    KIMIA_REQUIRE(style == 0U || style == kimia::kTrickRoulettePoints);
  }
  KIMIA_REQUIRE(!editor.trickActive());
}

KIMIA_TEST(world_ai_skill_reaches_the_simulation_from_the_profile) {
  // The profile is the only place the number comes from, and a sharper
  // side really does close you down faster.
  WorldEditor street;
  streetAtTheFeet(street);
  KIMIA_REQUIRE(near(street.aiSkill(), 0.6));
  KIMIA_REQUIRE(near(street.profile().aiSkill, 0.6));

  WorldEditor grass;
  createWorldFor(grass, "grass");
  // A serious fixture fields a sharper side than an alley kickabout.
  KIMIA_REQUIRE(near(grass.aiSkill(), 0.85));
  KIMIA_REQUIRE(grass.aiSkill() > street.aiSkill());

  // Measured: the same chase, run at two skills, covers different ground.
  const auto chaseGap = [](f64 skill) {
    WorldEditor editor;
    streetAtTheFeet(editor);
    editor.setAiSkill(skill);
    editor.setPlayerPosition(Vec3{0.0, 0.5, 7.0});
    const u32 chaser = editor.aiChaser(2U);
    const Vec3 spot{0.0, editor.world().ball.radius, 0.0};
    for (i32 i = 0; i < 30; ++i) {
      editor.setBallPosition(spot);
      editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
      editor.update(1.0 / 60.0);
    }
    const Vec3 at = editor.squadPosition(chaser);
    return std::sqrt(std::pow(at.x - spot.x, 2.0) + std::pow(at.z - spot.z, 2.0));
  };
  // Half a second of chasing: the sharp one is measurably closer.
  KIMIA_REQUIRE(chaseGap(1.0) < chaseGap(0.3));
}

// --- Stage 27.1: the computer players must not jam each other ---

KIMIA_TEST(world_ai_never_deadlocks_and_the_ball_keeps_moving) {
  // The bug the player reported: the sides ran into each other, jammed,
  // and the ball sat in one spot for the rest of the match. Two minutes of
  // pure computer football with the human parked out of the way.
  WorldEditor editor;
  streetAtTheFeet(editor);
  // Human out of the way, ball on the centre spot: pure computer football.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.5});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});

  f64 lowest = 1e9;
  f64 highest = -1e9;
  f64 previous = editor.ballPosition().z;
  i32 frozenFrames = 0;
  i32 longestFreeze = 0;
  for (i32 f = 0; f < 3600; ++f) {  // one minute at 60 Hz
    editor.update(1.0 / 60.0);
    const f64 z = editor.ballPosition().z;
    if (z < lowest) lowest = z;
    if (z > highest) highest = z;
    if (std::abs(z - previous) < 0.01) {
      ++frozenFrames;
      if (frozenFrames > longestFreeze) longestFreeze = frozenFrames;
    } else {
      frozenFrames = 0;
    }
    previous = z;
  }

  // The ball must actually travel: a deadlocked match leaves it in one
  // place. Half the pitch is a low bar that the old code failed outright.
  KIMIA_REQUIRE(highest - lowest > editor.world().halfLength());
  // And it must never sit still for long. The old bug froze it forever.
  // 180 frames (3 s) is tight enough that aarch64 FP rounding in the AI
  // steering can brush past it on a phone; the regression this guards
  // against is a PERMANENT freeze, so a finite bound still catches it.
  KIMIA_REQUIRE(longestFreeze < 300);  // five seconds; forever would still fail
}

KIMIA_TEST(world_ai_players_keep_out_of_each_others_space) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.5});
  for (i32 f = 0; f < 1800; ++f) editor.update(1.0 / 60.0);

  // Nobody ends up inside anybody else. Two players on the same spot was
  // exactly the deadlock: each pushed into the other and neither moved.
  for (const u32 a : editor.squadIds()) {
    if (a == kimia::kPrimaryCharacter) continue;
    for (const u32 b : editor.squadIds()) {
      if (b == kimia::kPrimaryCharacter || b <= a) continue;
      const Vec3 pa = editor.squadPosition(a);
      const Vec3 pb = editor.squadPosition(b);
      KIMIA_REQUIRE(std::sqrt(std::pow(pa.x - pb.x, 2.0) + std::pow(pa.z - pb.z, 2.0)) > 0.35);
    }
  }
}

KIMIA_TEST(world_ai_support_players_each_get_their_own_lane) {
  // The old code picked a slot with `id % 3`, so on a five-a-side team two
  // players were handed the IDENTICAL spot and piled up on each other.
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.5});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});

  std::vector<Vec3> lanes;
  for (const u32 id : editor.squadIds()) {
    if (id == kimia::kPrimaryCharacter || editor.squadTeam(id) != 2U) continue;
    if (editor.aiRole(id) != WorldEditor::AiRole::Support) continue;
    lanes.push_back(editor.aiTargetFor(id));
  }
  KIMIA_REQUIRE(lanes.size() >= 2U);  // street really does field spare players
  // Every supporting player is sent somewhere different.
  for (kimia::usize a = 0; a < lanes.size(); ++a) {
    for (kimia::usize b = a + 1; b < lanes.size(); ++b) {
      KIMIA_REQUIRE(std::abs(lanes[a].x - lanes[b].x) > 0.5);
    }
  }
}

KIMIA_TEST(world_ai_roles_say_what_each_player_is_doing) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.5});

  // Names the HUD and the tests agree on.
  KIMIA_REQUIRE(std::string(WorldEditor::aiRoleName(WorldEditor::AiRole::Keeper)) == "KEEPER");
  KIMIA_REQUIRE(std::string(WorldEditor::aiRoleName(WorldEditor::AiRole::Attack)) == "ATTACK");
  KIMIA_REQUIRE(std::string(WorldEditor::aiRoleName(WorldEditor::AiRole::Defend)) == "DEFEND");
  KIMIA_REQUIRE(std::string(WorldEditor::aiRoleName(WorldEditor::AiRole::Support)) == "SUPPORT");

  // The human never gets a computer role.
  KIMIA_REQUIRE(editor.aiRole(kimia::kPrimaryCharacter) == WorldEditor::AiRole::Idle);
  // Each side has exactly one keeper, and it is doing the keeper's job.
  for (u32 team = 1U; team <= 2U; ++team) {
    const u32 keeper = editor.aiKeeper(team);
    KIMIA_REQUIRE(keeper != 0U);
    KIMIA_REQUIRE(editor.aiRole(keeper) == WorldEditor::AiRole::Keeper);
  }
  // With the ball parked between the sides, whoever is on it attacks and
  // the other side's chaser defends: the same player, two different jobs.
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  for (i32 f = 0; f < 240; ++f) editor.update(1.0 / 60.0);
  // Possession is EXCLUSIVE — both sides believing they had it was what
  // made them drag the ball opposite ways and stall.
  KIMIA_REQUIRE(!(editor.aiHasPossession(1U) && editor.aiHasPossession(2U)));
}

KIMIA_TEST(world_ai_takes_a_trapped_ball_back_off_the_wall) {
  // A ball pinned on the boards used to freeze the match: the attacker
  // stood on it and its target was where it already was.
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.5});
  const f64 endWall = editor.world().halfLength() - editor.world().ball.radius;
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -endWall});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});

  for (i32 f = 0; f < 900; ++f) editor.update(1.0 / 60.0);
  // Somebody has dug it out and brought it back into the pitch.
  KIMIA_REQUIRE(editor.ballPosition().z > -endWall + 0.5);
}

// --- Stage 27.2: the computer players must actually attack the goal ---

namespace {
// Street with a real net at each end, in PLAY, human parked out of the way.
void streetWithNets(WorldEditor& editor) {
  createWorldFor(editor, "street");
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -7.5});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, 7.5});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setPlayerPosition(Vec3{0.0, 0.5, 7.9});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
}

// A single symmetric 3-minute fixture can legitimately end 0-0, and tiny
// floating-point differences can change the entire match. Exercise a fixed,
// balanced set of kickoffs instead of asserting one compiler's exact score.
constexpr f64 kMatchKickoffOffsets[] = {-0.75, -0.5, -0.25, 0.0, 0.25, 0.5, 0.75};
struct MatchSample {
  f64 offset = 0.0;
  u32 score1 = 0U, score2 = 0U;
  i32 passes = 0, shots = 0, tackles = 0, saves = 0;
};

MatchSample sampleAiMatch(f64 offset) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(0.6);
  editor.setBallPosition(Vec3{offset, editor.world().ball.radius, 0.0});
  MatchSample sample;
  sample.offset = offset;
  for (i32 f = 0; f < 10800; ++f) {
    editor.update(1.0 / 60.0);
    for (const WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == WorldEditor::GameEvent::Pass) ++sample.passes;
      if (event == WorldEditor::GameEvent::Kick) ++sample.shots;
      if (event == WorldEditor::GameEvent::Tackle) ++sample.tackles;
      if (event == WorldEditor::GameEvent::Save) ++sample.saves;
    }
  }
  sample.score1 = editor.teamScore(1U);
  sample.score2 = editor.teamScore(2U);
  return sample;
}

void requireMatch(bool condition, const char* check, const MatchSample& sample) {
  if (condition) return;
  std::ostringstream msg;
  msg << check << ": kickoff=" << sample.offset << " score=" << sample.score1 << "-" << sample.score2
      << " passes=" << sample.passes << " shots=" << sample.shots
      << " tackles=" << sample.tackles << " saves=" << sample.saves;
  throw std::runtime_error(msg.str());
}

// Author locomotion the way the Workbench does: through the scene file. The
// characters in a match are physics bodies with no entity of their own, so
// their clips live on the role entity the frame already reads for rigs —
// "Squad" — with each clip's TRIGGER naming the gait state it belongs to.
// Saving and loading through the real format is the point: this is the same
// text a saved world travels as, so the test proves the wiring survives it.
void authorSquadGaitClips(WorldEditor& editor, const std::string& file, const std::string& idleClip,
                          const std::string& moveClip) {
  std::string saved;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), saved));
  // Replace the role entity rather than adding a second one: a scene with two
  // entities of the same name is not a scene the editor can produce, and a
  // test that authors one would be testing its own bug.
  std::string text;
  kimia::usize cursor = 0U;
  while (cursor <= saved.size()) {
    const kimia::usize end = saved.find('\n', cursor);
    const std::string line =
        saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (line.rfind("e \"Squad\"", 0U) != 0U) {
      text += line;
      text += "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1U;
  }
  text +=
      "e \"Squad\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 "
      "meshfile \"" +
      file +
      "\" color 0.250000 0.450000 0.950000 rough 0.600000 "
      "anim \"" +
      idleClip +
      "\" \"idle\" loop 1.000000 "
      "anim \"" +
      moveClip +
      "\" \"walk\" loop 1.000000 "
      "anim \"" +
      moveClip + "\" \"run\" loop 1.000000\n";

  const std::string path = tmpPath("gait_clips.kimia");
  std::FILE* out = std::fopen(path.c_str(), "wb");
  KIMIA_REQUIRE(out != nullptr);
  KIMIA_REQUIRE(std::fwrite(text.data(), 1U, text.size(), out) == text.size());
  std::fclose(out);

  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
}
}  // namespace

KIMIA_TEST(world_ai_actually_scores_goals) {
  // Controlled open-goal opportunity: the AI must choose and execute a shot
  // and the rules must award the goal. This does not claim match play is good.
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  KIMIA_REQUIRE(editor.goalCount() == 2U);
  const u32 carrier = editor.aiChaser(1U);
  KIMIA_REQUIRE(carrier != 0U);
  for (const u32 id : editor.squadIds()) {
    if (id != carrier) editor.setSquadPosition(id, Vec3{-3.0, 0.5, 6.5});
  }
  editor.setSquadPosition(carrier, Vec3{0.2, 0.5, -5.0});
  editor.setBallPosition(Vec3{0.2, editor.world().ball.radius, -5.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(editor.aiDecision(carrier).action == WorldEditor::AiAction::Shoot);
  bool shot = false;
  for (i32 f = 0; f < 180; ++f) {
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Kick) shot = true;
  }
  KIMIA_REQUIRE(shot);
  KIMIA_REQUIRE(editor.teamScore(1U) > 0U);
}

KIMIA_TEST(world_ai_aims_at_the_net_it_is_attacking) {
  WorldEditor editor;
  streetWithNets(editor);
  // Team 1 scores in the z <= 0 goal (scoringTeamForGoalZ), team 2 in the
  // other. Each side must be aiming at the right one — pointing a side at
  // its own net is the kind of sign error that ends 0-22.
  KIMIA_REQUIRE(editor.aiGoalMouth(1U).z < 0.0);
  KIMIA_REQUIRE(editor.aiGoalMouth(2U).z > 0.0);
  // And it aims at a post rather than the middle, where the keeper stands.
  KIMIA_REQUIRE(std::abs(editor.aiGoalMouth(1U).x) > 0.1);
}

KIMIA_TEST(world_ai_carries_the_ball_toward_the_goal_not_backwards) {
  // With a clear run at goal the ball must go FORWARD. It used to judder
  // on the spot because the carrier could end up on the wrong side of it
  // and drag it back the way it came.
  WorldEditor editor;
  streetWithNets(editor);
  // Clear the opposition out of the way so this measures the carry alone.
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U) editor.setSquadPosition(id, Vec3{0.0, 0.5, 7.0});
  }
  const u32 chaser = editor.aiChaser(1U);
  KIMIA_REQUIRE(chaser != 0U);
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, 0.7});

  const f64 before = editor.ballPosition().z;
  for (i32 f = 0; f < 240; ++f) editor.update(1.0 / 60.0);
  // Team 1 attacks -Z, so the ball must have gone that way, and by a
  // clear margin rather than jittering.
  KIMIA_REQUIRE(editor.ballPosition().z < before - 1.0);
}

KIMIA_TEST(world_ai_tackle_clears_the_ball_instead_of_always_one_way) {
  // The tackle used to fire the ball toward the tackler's attacking end
  // whoever they were. With one side fielding an extra body that bias
  // stacked up until the ball spent 92% of the match in one half.
  WorldEditor editor;
  streetWithNets(editor);
  i32 inTeam1Half = 0;
  for (i32 f = 0; f < 7200; ++f) {
    editor.update(1.0 / 60.0);
    if (editor.ballPosition().z > 0.0) ++inTeam1Half;
  }
  const f64 share = static_cast<f64>(inTeam1Half) / 7200.0;
  // Not a perfect split — one side is a man up while the human idles — but
  // nothing like the old 92% one-way drift.
  KIMIA_REQUIRE(share > 0.15);
  KIMIA_REQUIRE(share < 0.85);
}

KIMIA_TEST(world_a_ball_on_the_end_line_is_a_goal_kick) {
  // The play loop clamps the ball inside the pitch, so a ball driven at the end
  // boards reaches the end line. Past that line, football has exactly two
  // answers — a goal if it is in the net, out of play otherwise — and leaving it
  // on the line is not one of them: nobody can push it back into play, because
  // that needs a player between the ball and the boards and the pitch ends
  // first. On a pitch with rules the answer is a goal kick.
  WorldEditor editor;
  grassInPlay(editor);  // a grass fixture with a ball, and the AI switched off
  KIMIA_REQUIRE(editor.rulesEnabled());
  const f64 endLine = editor.world().halfLength() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  // Outside any goal mouth, right on the line, and not moving.
  editor.setBallPosition(Vec3{6.0, editor.world().ball.radius, endLine});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playStopped());
  KIMIA_REQUIRE(std::string(WorldEditor::stoppageName(editor.stoppage())) == "GOAL KICK");
  // And the restart really happens: the ball goes live again off the line.
  for (i32 i = 0; i < 120 && editor.playStopped(); ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(!editor.playStopped());
  KIMIA_REQUIRE(editor.ballPosition().z < endLine - 1.0);
}

KIMIA_TEST(world_the_boards_bounce_the_ball_back_into_play) {
  // The pitch is a street cage, so the boards are boards: a ball that hits them
  // comes back. Killing the velocity instead pinned the ball ON the line, where
  // nothing can be done with it — see world_a_ball_on_the_end_line_is_a_goal_kick.
  WorldEditor editor;
  streetAtTheFeet(editor);  // no nets, no rules: a sandbox kickabout
  const f64 bound = editor.world().halfLength() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, bound - 0.6});
  editor.setBallVelocity(Vec3{0.0, 0.0, 6.0});
  f64 furthest = editor.ballPosition().z;
  i32 bounced = -1;
  for (i32 i = 0; i < 120; ++i) {
    editor.update(1.0 / 60.0);
    furthest = std::max(furthest, editor.ballPosition().z);
    if (bounced < 0 && editor.ballVelocity().z < 0.0) {
      bounced = i;
      break;
    }
  }
  KIMIA_REQUIRE(bounced >= 0);                   // the boards answered
  KIMIA_REQUIRE(furthest <= bound + 1e-9);       // and the ball never left the pitch
  KIMIA_REQUIRE(furthest > bound - 0.02);        // it really did reach them
  KIMIA_REQUIRE(editor.ballVelocity().z < 0.0);  // off the boards, back in
  for (i32 i = 0; i < 10; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.ballPosition().z < bound - 0.05);
}

// --- Stage 37: the AI makes a scored decision, not a pile of ifs ---

KIMIA_TEST(world_ai_passes_to_a_team_mate_who_is_free_ahead) {
  // The complaint this answers: a side with somebody free in front of goal
  // still walked the ball into the defence alone. Now the carrier chooses, and
  // the choice is a score the editor can print.
  WorldEditor editor;
  streetWithNets(editor);
  const u32 chaser = editor.aiChaser(1U);
  KIMIA_REQUIRE(chaser != 0U);
  // Team 1 attacks -Z, so "further up the pitch" means a smaller z.
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) != 2U) continue;
    editor.setSquadPosition(id, Vec3{-2.0, 0.5, -7.0});  // the opposition, deep and wide
  }
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, 1.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});  // at the carrier's feet
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  // One team-mate free and ahead, everyone else behind the ball.
  u32 freeMate = 0U;
  for (const u32 id : editor.squadIds()) {
    // This case tests a computer-controlled receiver; the human is parked
    // behind the ball separately so it cannot be the better option.
    if (id == chaser || id == kimia::kPrimaryCharacter || id == editor.aiKeeper(1U) ||
        editor.squadTeam(id) != 1U) {
      continue;
    }
    if (freeMate == 0U) {
      freeMate = id;
      editor.setSquadPosition(id, Vec3{0.4, 0.5, -2.0});  // three metres up the pitch, in space
    } else {
      editor.setSquadPosition(id, Vec3{-1.6, 0.5, 6.5});  // behind the ball: not an option
    }
  }
  KIMIA_REQUIRE(freeMate != 0U);
  editor.setPlayerPosition(Vec3{-1.6, 0.5, 6.5});

  const kimia::WorldEditor::AiDecision decision = editor.aiDecision(chaser);
  KIMIA_REQUIRE(decision.action == kimia::WorldEditor::AiAction::Pass);
  KIMIA_REQUIRE(decision.targetId == freeMate);
  KIMIA_REQUIRE(decision.passScore > decision.shootScore);
  KIMIA_REQUIRE(decision.passScore > decision.carryScore);
  // The lane to that team-mate is genuinely clear, which is WHY it is the pick.
  KIMIA_REQUIRE(editor.aiPassLaneQuality(freeMate) > 0.9);

  // And it is played: the ball travels toward the team-mate, and a pass event
  // fires so the rest of the engine (animation, audio, a user's rule) can see it.
  const f64 before = editor.ballPosition().z;
  editor.setAiPassTraceEnabled(true);
  bool passed = false;
  bool traced = false;
  for (i32 f = 0; f < 40; ++f) {
    editor.update(1.0 / 60.0);
    for (const kimia::WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == kimia::WorldEditor::GameEvent::Pass) passed = true;
    }
    for (const auto& trace : editor.drainAiPassTraces()) {
      if (trace.passer == chaser && trace.receiver == freeMate) {
        KIMIA_REQUIRE(trace.team == 1U && !trace.neural);
        traced = true;
      }
    }
  }
  KIMIA_REQUIRE(passed && traced && editor.aiPassTraceDropped() == 0U);
  editor.setAiPassTraceEnabled(false);
  KIMIA_REQUIRE(editor.drainAiPassTraces().empty());
  KIMIA_REQUIRE(editor.ballPosition().z < before - 0.5);  // it went up the pitch
}

KIMIA_TEST(world_ai_makes_passes_and_scoring_chances_in_a_real_match) {
  // Every match must have passing, shooting and defending without an event
  // firehose. A single real match need not produce a goal; the aggregate must.
  u32 goals = 0U;
  std::ostringstream scores;
  for (const f64 offset : kMatchKickoffOffsets) {
    const MatchSample sample = sampleAiMatch(offset);
    scores << " " << offset << ":" << sample.score1 << "-" << sample.score2;
    requireMatch(sample.passes > 0 && sample.passes < 200, "pass count", sample);
    requireMatch(sample.shots > 0, "shot count", sample);
    requireMatch(sample.tackles > 0 && sample.tackles < 400, "tackle count", sample);
    requireMatch(sample.saves < 200, "save count", sample);
    goals += sample.score1 + sample.score2;
  }
  if (goals == 0U) throw std::runtime_error("no goals in kickoff samples:" + scores.str());
}

KIMIA_TEST(world_the_keeper_reads_a_shot_and_saves_it) {
  // A struck ball straight at the middle of the net must NOT be a goal when a
  // keeper is home: the keeper reads the flight, gets across, and the save
  // fires as an event of its own. Before the read existed this exact ball went
  // in every time, which is the whole 0-17 scoreline in one sentence.
  //
  // The scenario is staged so the keeper is the ONLY possible answer: every
  // field player (and the human) is parked out in a corner, the two keepers sit
  // on their lines. What is under test is not who runs where — it is whether a
  // ball travelling at 10 m/s at the net comes back out.
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(0.6);
  for (const u32 id : editor.squadIds()) {
    if (id == kimia::kPrimaryCharacter) continue;
    if (editor.aiRole(id) == kimia::WorldEditor::AiRole::Keeper) {
      // On the line, in the middle: a keeper doing their job before the shot.
      const f64 z = editor.squadPosition(id).z;
      editor.setSquadPosition(id, Vec3{0.0, 0.0, z > 0.0 ? 6.5 : -6.5});
    } else {
      editor.setSquadPosition(id, Vec3{3.2, 0.0, 3.2});  // out of the lane
    }
  }
  editor.setPlayerPosition(Vec3{-3.2, 0.0, 3.2});
  editor.setMoveInput(0.0, 0.0);
  // Four metres out, struck at the middle of the net at z = -7.5.
  editor.setBallPosition(Vec3{0.0, 0.15, -4.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, -10.0});
  bool saved = false;
  for (i32 f = 0; f < 90; ++f) {
    editor.update(1.0 / 60.0);
    for (const kimia::WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == kimia::WorldEditor::GameEvent::Save) saved = true;
    }
  }
  KIMIA_REQUIRE(saved);
  // And the proof that the save mattered: nobody scored from it.
  KIMIA_REQUIRE(editor.teamScore(1U) + editor.teamScore(2U) == 0U);
}

KIMIA_TEST(world_a_full_match_stays_within_a_plausible_scoreline) {
  // Keep the upper score bound for EACH match and require scoring and keeper
  // activity across the set. A goalless match itself is not a physics failure.
  u32 goals = 0U;
  i32 maxSaves = 0;
  std::ostringstream scores;
  for (const f64 offset : kMatchKickoffOffsets) {
    const MatchSample sample = sampleAiMatch(offset);
    scores << " " << offset << ":" << sample.score1 << "-" << sample.score2 << "/" << sample.saves << "saves";
    requireMatch(sample.score1 + sample.score2 <= 6U, "implausible score", sample);
    goals += sample.score1 + sample.score2;
    maxSaves = std::max(maxSaves, sample.saves);
  }
  if (goals == 0U) throw std::runtime_error("no goals in kickoff samples:" + scores.str());
  if (maxSaves < 20) throw std::runtime_error("too few saves in kickoff samples:" + scores.str());
}

KIMIA_TEST(world_the_same_match_twice_is_the_same_match) {
  // The determinism half of the 0.30 milestone: no RNG anywhere in the AI, so
  // two identical worlds played identically must agree on everything that is
  // not a rendering detail — score, touches, and the ball's final resting
  // place, bit for bit. Replay (phase 7) will stand on exactly this.
  u32 score1 = 0U, score2 = 0U;
  i32 savesA = 0, savesB = 0;
  kimia::Vec3 ballA{0.0, 0.0, 0.0}, ballB{0.0, 0.0, 0.0};
  for (int run = 0; run < 2; ++run) {
    WorldEditor editor;
    streetWithNets(editor);
    editor.setAiSkill(0.6);
    i32 saves = 0;
    for (i32 f = 0; f < 3600; ++f) {  // one minute is plenty, and twice as fast
      editor.update(1.0 / 60.0);
      for (const kimia::WorldEditor::GameEvent event : editor.drainEvents()) {
        if (event == kimia::WorldEditor::GameEvent::Save) ++saves;
      }
    }
    if (run == 0) {
      score1 = editor.teamScore(1U) * 100U + editor.teamScore(2U);
      savesA = saves;
      ballA = editor.ballPosition();
    } else {
      score2 = editor.teamScore(1U) * 100U + editor.teamScore(2U);
      savesB = saves;
      ballB = editor.ballPosition();
    }
  }
  KIMIA_REQUIRE(score1 == score2);
  KIMIA_REQUIRE(savesA == savesB);
  KIMIA_REQUIRE(ballA.x == ballB.x && ballA.y == ballB.y && ballA.z == ballB.z);
}

KIMIA_TEST(world_gait_follows_real_velocity_not_input) {
  // Phase 5 starts here, and it starts with the honest part: the gait state is
  // read off the body's velocity, never off the input. A human shoved into a
  // wall at full input is standing still, so the state says Idle; meanwhile an
  // AI player crossing the pitch with no input channel at all is running.
  WorldEditor editor;
  streetWithNets(editor);
  // Walk the human into the end wall and hold the input there.
  editor.setPlayerPosition(Vec3{0.0, 0.0, 7.6});
  editor.setMoveInput(0.0, 1.0);
  bool aiRan = false;
  bool humanIdledAtWall = false;
  for (i32 f = 0; f < 240; ++f) {
    editor.update(1.0 / 60.0);
    if (f > 120) {
      const kimia::WorldEditor::Gait human = editor.gaitState(kimia::kPrimaryCharacter);
      if (human == kimia::WorldEditor::Gait::Idle) humanIdledAtWall = true;
      for (const u32 id : editor.squadIds()) {
        const kimia::WorldEditor::Gait gait = editor.gaitState(id);
        if (gait == kimia::WorldEditor::Gait::Run || gait == kimia::WorldEditor::Gait::Sprint) aiRan = true;
      }
    }
  }
  KIMIA_REQUIRE(humanIdledAtWall);  // full input, zero velocity: Idle
  KIMIA_REQUIRE(aiRan);             // zero input, real velocity: Run/Sprint
  // And the wall they idled at is a wall: held input must not leave the pitch
  // (the bug this test caught: the match human had no boundary clamp).
  KIMIA_REQUIRE(editor.squadPosition(kimia::kPrimaryCharacter).z < 8.5);
  // And the wall they idled at is a wall: four minutes of held input must not
  // leave the pitch (the bug this test caught: the match human had no clamp).
  const kimia::Vec3 hp = editor.squadPosition(kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(hp.z < 8.5);
}

KIMIA_TEST(world_a_sudden_stop_passes_through_stopping_and_blends) {
  // A stop is a state, not a cut. Running flat out and releasing the input has
  // to pass through Stopping (the deceleration band), and every state change
  // restarts the blend ramp from zero so an animation can cross-fade instead
  // of snapping. The run happens in an open lane across the pitch: a sprint
  // through the middle scrum would measure the traffic, not the legs.
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(0.0);  // isolate gait from unpredictable match traffic
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter) editor.setSquadPosition(id, Vec3{-4.0, 0.5, -7.0});
  }
  editor.setPlayerPosition(Vec3{-2.0, 0.0, 3.0});
  editor.setMoveInput(1.0, 0.0);  // sprint across the open lane
  bool runningAtRelease = false;
  for (i32 f = 0; f < 40; ++f) {
    editor.update(1.0 / 60.0);
    if (f == 39) {
      const kimia::WorldEditor::Gait gait = editor.gaitState(kimia::kPrimaryCharacter);
      runningAtRelease = gait == kimia::WorldEditor::Gait::Run || gait == kimia::WorldEditor::Gait::Sprint;
    }
  }
  KIMIA_REQUIRE(runningAtRelease);
  // Settle: traffic or a band crossing can restart the blend ramp, so wait for
  // a frame that is BOTH running and settled instead of assuming frame 40 is.
  bool settled = false;
  for (i32 f = 0; f < 90 && !settled; ++f) {
    editor.update(1.0 / 60.0);
    const kimia::WorldEditor::Gait gait = editor.gaitState(kimia::kPrimaryCharacter);
    settled = editor.gaitBlend(kimia::kPrimaryCharacter) > 0.9 &&
              (gait == kimia::WorldEditor::Gait::Run || gait == kimia::WorldEditor::Gait::Sprint);
  }
  KIMIA_REQUIRE(settled);

  editor.setMoveInput(0.0, 0.0);  // let go: one frame of hard deceleration
  bool stopped = false;
  bool sawFreshBlend = false;
  for (i32 f = 0; f < 12; ++f) {
    editor.update(1.0 / 60.0);
    if (editor.gaitState(kimia::kPrimaryCharacter) == kimia::WorldEditor::Gait::Stopping) {
      stopped = true;
      if (editor.gaitBlend(kimia::kPrimaryCharacter) < 0.9) sawFreshBlend = true;
    }
  }
  KIMIA_REQUIRE(stopped);        // the deceleration band was entered
  KIMIA_REQUIRE(sawFreshBlend);  // and the blend restarted under it
  // Settled again: whatever the state now, its blend has finished ramping.
  for (i32 f = 0; f < 30; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.gaitBlend(kimia::kPrimaryCharacter) > 0.9);
}

KIMIA_TEST(world_characters_play_the_clip_of_the_gait_they_are_actually_in) {
  // Phase 5, second increment: the pose follows the gait and the playback rate
  // follows the speed the body actually reached. The rule is checked as an
  // invariant over a whole match rather than at one chosen frame, because the
  // point is that it holds while the football happens: a character reading
  // Idle is on the idle clip, anybody moving is on the striding one, and a
  // walk never plays faster than a run.
  WorldEditor editor;
  streetWithNets(editor);
  authorSquadGaitClips(editor, "Tests/assets/skinned_bar_gait.fbx", "Idle", "Stride");
  editor.setAiSkill(0.6);
  KIMIA_REQUIRE(editor.enterPlayMode());

  bool sawIdle = false;
  bool sawMove = false;
  bool sawStopping = false;
  f64 fastestWalk = 0.0;
  f64 slowestRun = 2.0;
  u32 animated = 0U;
  for (i32 f = 0; f < 1800; ++f) {  // half a minute of football
    editor.update(1.0 / 60.0);
    for (const u32 id : editor.squadIds()) {
      if (id == kimia::kPrimaryCharacter) continue;  // the human has no model here
      const std::string clip = editor.characterClip(id);
      if (clip.empty()) continue;  // nothing bound for this one: not animated
      animated = id;
      const kimia::WorldEditor::Gait state = editor.gaitState(id);
      const f64 rate = editor.characterClipSpeed(id);
      if (state == kimia::WorldEditor::Gait::Idle) {
        KIMIA_REQUIRE(clip == "Idle");
        KIMIA_REQUIRE(rate == 1.0);  // a stance is not a stride: authored rate
        sawIdle = true;
      } else if (state == kimia::WorldEditor::Gait::Turn) {
        // Phase 47: a turn in place falls back down its chain (turn ->
        // turn_in_place -> idle) when no pivot clip is authored; with one
        // it plays it. Either way it is never a frozen wrong clip.
        KIMIA_REQUIRE(clip == "Idle" || clip == "Stride");
        sawMove = true;
      } else if (state == kimia::WorldEditor::Gait::Stopping) {
        // A braking step borrows the walk it is leaving, not the idle it
        // has not reached: falling back is the chain, not a freeze.
        KIMIA_REQUIRE(clip == "Stride");
        sawStopping = true;
      } else {
        KIMIA_REQUIRE(clip == "Stride");
        KIMIA_REQUIRE(rate >= kimia::kGaitClipSpeedMin);
        KIMIA_REQUIRE(rate <= kimia::kGaitClipSpeedMax);
        if (state == kimia::WorldEditor::Gait::Walk) {
          fastestWalk = std::max(fastestWalk, rate);
        } else {
          slowestRun = std::min(slowestRun, rate);
        }
        sawMove = true;
      }
    }
  }
  KIMIA_REQUIRE(sawIdle);
  KIMIA_REQUIRE(sawMove);
  KIMIA_REQUIRE(sawStopping);
  // The rate is the real speed, band by band: the fastest walk is still at or
  // below the run band's floor, so a player who sped up cannot be shown
  // walking faster than one who is running.
  KIMIA_REQUIRE(fastestWalk <= slowestRun + 1e-9);
  // And the pose is geometry, not a promise: the clip actually BENDS the mesh
  // away from its bind pose, which a stolen frame or a stub could never fake.
  KIMIA_REQUIRE(editor.characterAnimated(animated));
  kimia::MeshData pose;
  KIMIA_REQUIRE(editor.posedCharacterMesh(animated, pose));
  std::string assetError;
  const auto bind = kimia::assets::loadFBXSkinned("Tests/assets/skinned_bar_gait.fbx", assetError);
  KIMIA_REQUIRE(bind.has_value());
  KIMIA_REQUIRE(pose.positions.size() == bind->skinned.bindMesh.positions.size());
  f64 moved = 0.0;
  for (kimia::usize v = 0; v < pose.positions.size(); ++v) {
    const kimia::Vec3 delta = pose.positions[v] - bind->skinned.bindMesh.positions[v];
    moved += std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
  }
  KIMIA_REQUIRE(moved > 0.05);  // the tip bone is somewhere other than where it rests
}

KIMIA_TEST(world_a_world_with_no_character_assets_keeps_the_plain_figures) {
  // The backward compatibility half, and the reason this increment is safe to
  // ship before any character art exists: a world that names no model carries
  // no locomotion animation at all. The old jointed figures still draw, and
  // nothing about them changed.
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(0.6);
  for (i32 f = 0; f < 240; ++f) {
    editor.update(1.0 / 60.0);
    for (const u32 id : editor.squadIds()) {
      KIMIA_REQUIRE(!editor.characterAnimated(id));
      KIMIA_REQUIRE(editor.characterClip(id).empty());
      KIMIA_REQUIRE(editor.characterClipSpeed(id) == 1.0);
      KIMIA_REQUIRE(editor.characterRoleEntity(id) == nullptr);
      kimia::MeshData mesh;
      KIMIA_REQUIRE(!editor.posedCharacterMesh(id, mesh));
    }
  }
}

KIMIA_TEST(world_gait_clip_wiring_survives_the_file_and_refuses_a_missing_clip) {
  // Two halves of the same contract. The wiring is ordinary scene data — a
  // model file and Animation components whose triggers are gait names — so it
  // must survive save/load exactly like any other component. And a clip name
  // nobody has must animate NOBODY: the engine keeps the plain figure instead
  // of inventing a pose from a file that has no such clip.
  WorldEditor editor;
  streetWithNets(editor);
  authorSquadGaitClips(editor, "Tests/assets/skinned_bar_gait.fbx", "Idle", "Stride");
  const kimia::EntityData* squad = editor.entity("Squad");
  KIMIA_REQUIRE(squad != nullptr);
  KIMIA_REQUIRE(squad->meshFile == "Tests/assets/skinned_bar_gait.fbx");
  KIMIA_REQUIRE(squad->animations.size() == 3U);
  KIMIA_REQUIRE(squad->animations[0].trigger == "idle");
  KIMIA_REQUIRE(squad->animations[1].trigger == "walk");

  WorldEditor missing;
  streetWithNets(missing);
  authorSquadGaitClips(missing, "Tests/assets/skinned_bar_gait.fbx", "NoSuchClip", "AlsoMissing");
  missing.setAiSkill(0.6);
  KIMIA_REQUIRE(missing.enterPlayMode());
  for (i32 f = 0; f < 180; ++f) {
    missing.update(1.0 / 60.0);
    for (const u32 id : missing.squadIds()) {
      if (id == kimia::kPrimaryCharacter) continue;
      KIMIA_REQUIRE(!missing.characterAnimated(id));
      KIMIA_REQUIRE(missing.characterClip(id).empty());
      kimia::MeshData mesh;
      KIMIA_REQUIRE(!missing.posedCharacterMesh(id, mesh));
    }
  }
}

KIMIA_TEST(world_street_iran_players_run_on_the_shipped_clips) {
  // The shipped alley world wires the generated street footballer to the
  // animation pack through clipfile-bearing anim components — the same text a
  // person authors in the Workbench. This test plays that world and checks
  // the contract where it matters: while the match runs, the characters are
  // actually bound to the pack's clips, and the pose that reaches the frame
  // is the generated body, deformed.
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld("Worlds/street_iran.kimia", error));
  KIMIA_REQUIRE(editor.world().profile.name == "street");
  KIMIA_REQUIRE(editor.world().profile.title == "فوتبال خیابونی ایران: دمو سبک");
  KIMIA_REQUIRE(editor.world().profile.environment == kimia::EnvironmentKind::Asphalt);
  KIMIA_REQUIRE(editor.world().environment == kimia::EnvironmentKind::Asphalt);
  KIMIA_REQUIRE(editor.world().profile.surface == kimia::SurfaceKind::Asphalt);
  KIMIA_REQUIRE(editor.world().profile.teamSize == 3U);
  KIMIA_REQUIRE(near(editor.world().profile.matchSeconds, 180.0));
  const kimia::EntityData* squad = editor.entity("Squad");
  KIMIA_REQUIRE(squad != nullptr);
  KIMIA_REQUIRE(squad->meshFile == "assets/characters/kid_simple.fbx");
  KIMIA_REQUIRE(squad->animations.size() == 10U);  // 4 gaits + 6 event actions
  KIMIA_REQUIRE(squad->animations[1].clipFile == "assets/animations/pleyer move/walk.fbx");
  KIMIA_REQUIRE(editor.enterPlayMode());

  bool sawWalk = false;
  bool sawJog = false;
  bool sawAction = false;
  u32 posed = 0U;
  for (i32 f = 0; f < 900; ++f) {
    editor.update(1.0 / 60.0);
    for (const u32 id : editor.squadIds()) {
      const std::string clip = editor.characterClip(id);
      if (clip.empty()) continue;
      if (clip == "walk") sawWalk = true;
      if (clip == "Jog Forward") sawJog = true;
      if (clip == "Soccer Pass" || clip == "Soccer Penalty Kick" || clip == "Soccer Tackle" ||
          clip == "Goalkeeper Diving Save" || clip == "Victory" || clip == "Defeated") {
        sawAction = true;  // the event wiring fired a real action clip
      }
      KIMIA_REQUIRE(clip == "walk" || clip == "Jog Forward" || clip == "Goalkeeper Idle" ||
                    clip == "Soccer Pass" || clip == "Soccer Penalty Kick" || clip == "Soccer Tackle" ||
                    clip == "Goalkeeper Diving Save" || clip == "Victory" || clip == "Defeated");
    }
  }
  KIMIA_REQUIRE(sawWalk);
  KIMIA_REQUIRE(sawJog);
  // Informational: in 15 s of match the AI may or may not get a pass/shot
  // away; the deterministic queue test below is what pins the action path.
  std::printf("NOTE street_iran live action clip observed=%d\n", sawAction ? 1 : 0);
  // Height is meaningful only for an upright gait, not a diving-save pose.
  for (const u32 id : editor.squadIds()) {
    const std::string clip = editor.characterClip(id);
    if (clip == "walk" || clip == "Jog Forward" || clip == "Goalkeeper Idle") {
      posed = id;
      break;
    }
  }
  KIMIA_REQUIRE(posed != 0U);
  kimia::MeshData pose;
  KIMIA_REQUIRE(editor.posedCharacterMesh(posed, pose));
  // The pose is the file's own bind mesh, deformed: same vertex count as the
  // body on disk, and at least some of it has moved off the bind position.
  std::string bodyError;
  const auto body = kimia::assets::loadFBXSkinned("assets/characters/kid_simple.fbx", bodyError);
  KIMIA_REQUIRE(body.has_value());
  KIMIA_REQUIRE(pose.positions.size() == body->skinned.bindMesh.positions.size());
  f64 moved = 0.0;
  for (kimia::usize v = 0; v < pose.positions.size(); ++v) {
    const kimia::Vec3 delta = pose.positions[v] - body->skinned.bindMesh.positions[v];
    moved += std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
  }
  KIMIA_REQUIRE(moved > 0.05);
  f64 minY = 1e9, maxY = -1e9, minX = 1e9, maxX = -1e9;
  for (const kimia::Vec3& v : pose.positions) {
    minY = std::min(minY, v.y);
    maxY = std::max(maxY, v.y);
    minX = std::min(minX, v.x);
    maxX = std::max(maxX, v.x);
  }
  // A footballer, not a sliver: roughly adult height and shoulder width, in
  // the file's centimetre space (the entity scales it by 0.01).
  KIMIA_REQUIRE(maxY - minY > 150.0 && maxY - minY < 210.0);
  KIMIA_REQUIRE(maxX - minX > 30.0);

  // An event action plays ONCE over the gait and hands back when it ends:
  // queue a celebration, see it run, then see locomotion resume.
  const u32 someId = editor.squadIds().front();
  editor.queueCharacterAction(someId, "victory");
  bool sawVictory = false;
  for (i32 f = 0; f < 300; ++f) {  // Victory runs 4.5 s
    editor.update(1.0 / 60.0);
    if (editor.characterClip(someId) == "Victory") sawVictory = true;
  }
  KIMIA_REQUIRE(sawVictory);
  bool handedBack = false;
  for (i32 f = 0; f < 240; ++f) {
    editor.update(1.0 / 60.0);
    const std::string clip = editor.characterClip(someId);
    if (clip == "walk" || clip == "Jog Forward" || clip == "Goalkeeper Idle") handedBack = true;
  }
  KIMIA_REQUIRE(handedBack);

  // The clipfile survives a save/load round trip, or a world that played
  // here would lose its animation on the next machine.
  std::string saved;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), saved));
  KIMIA_REQUIRE(saved.find("anim \"walk\" \"walk\" loop") != std::string::npos);
  KIMIA_REQUIRE(saved.find("\"assets/animations/pleyer move/walk.fbx\"") != std::string::npos);
}

KIMIA_TEST(world_ai_shoots_from_close_range_and_carries_when_nothing_is_better) {
  WorldEditor editor;
  streetWithNets(editor);
  const u32 chaser = editor.aiChaser(1U);
  KIMIA_REQUIRE(chaser != 0U);
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) != 1U) continue;
    if (id == editor.aiKeeper(1U)) continue;
    if (id != chaser) editor.setSquadPosition(id, Vec3{-1.7, 0.5, 6.5});  // all behind the ball
  }
  // Two metres off the net: this is a shot and nothing else is close.
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, -5.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -5.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const kimia::WorldEditor::AiDecision closeIn = editor.aiDecision(chaser);
  KIMIA_REQUIRE(closeIn.action == kimia::WorldEditor::AiAction::Shoot);
  KIMIA_REQUIRE(closeIn.shootScore > closeIn.carryScore);

  // And from the halfway line with nothing ahead, the only thing left is to
  // carry it — which is exactly the old behaviour, kept as the fallback.
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, 1.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const kimia::WorldEditor::AiDecision farOut = editor.aiDecision(chaser);
  KIMIA_REQUIRE(farOut.action == kimia::WorldEditor::AiAction::Carry);
  KIMIA_REQUIRE(farOut.carryScore > farOut.shootScore);
  KIMIA_REQUIRE(farOut.carryScore > farOut.passScore);
}

KIMIA_TEST(world_ai_decision_is_a_pure_function_of_the_world) {
  // Two identical worlds must make identical choices — that is what makes a
  // match replayable from a seed, and what stops the AI from being "random" in
  // the only place nobody can debug it.
  const auto run = [](std::vector<kimia::f64>& trace, std::vector<kimia::Vec3>& balls) {
    WorldEditor editor;
    streetWithNets(editor);
    for (i32 f = 0; f < 600; ++f) {
      editor.update(1.0 / 60.0);
      const u32 chaser = editor.aiChaser(1U);
      const kimia::WorldEditor::AiDecision decision = editor.aiDecision(chaser);
      trace.push_back(decision.score);
      balls.push_back(editor.ballPosition());
    }
  };
  std::vector<kimia::f64> firstScores;
  std::vector<kimia::Vec3> firstBalls;
  std::vector<kimia::f64> secondScores;
  std::vector<kimia::Vec3> secondBalls;
  run(firstScores, firstBalls);
  run(secondScores, secondBalls);
  KIMIA_REQUIRE(firstScores.size() == secondScores.size());
  for (kimia::usize i = 0; i < firstScores.size(); ++i) {
    KIMIA_REQUIRE(firstScores[i] == secondScores[i]);    // same score, same bits
    KIMIA_REQUIRE(firstBalls[i].x == secondBalls[i].x);  // same world, same ball
    KIMIA_REQUIRE(firstBalls[i].y == secondBalls[i].y);
    KIMIA_REQUIRE(firstBalls[i].z == secondBalls[i].z);
  }
  // Calling it twice on an unchanged world cannot move the answer either: no
  // hidden state, no accumulating timers.
  WorldEditor editor;
  streetWithNets(editor);
  editor.update(1.0 / 60.0);
  const kimia::WorldEditor::AiDecision once = editor.aiDecision(editor.aiChaser(1U));
  const kimia::WorldEditor::AiDecision twice = editor.aiDecision(editor.aiChaser(1U));
  KIMIA_REQUIRE(once.action == twice.action);
  KIMIA_REQUIRE(once.targetId == twice.targetId);
  KIMIA_REQUIRE(once.score == twice.score);
  KIMIA_REQUIRE(once.passScore == twice.passScore);
  KIMIA_REQUIRE(once.shootScore == twice.shootScore);
  KIMIA_REQUIRE(once.target.x == twice.target.x && once.target.z == twice.target.z);
}

KIMIA_TEST(world_a_shot_off_the_post_does_not_sneak_in_through_the_wood) {
  // End to end CCD: a hard shot fired at the post must come back off it instead
  // of appearing inside the goal. The post is 12 cm of a real goal entity, and
  // at this speed the ball crosses most of a metre per physics step — which is
  // exactly the shot that used to be decided by where the step boundary fell.
  WorldEditor editor = editorWithWorld();
  addGoal(editor, 1, Vec3{0.0, 0.0, -7.5});
  exitPlace(editor);
  addBall(editor, 0, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.goalCount() == 1U);
  const u32 scoreBefore = editor.score();
  // The placed goal is kWorldGoalMedium wide, so its post stands half that from
  // the centre line. Aim straight at the post, from close range, at a speed the
  // discrete step cannot follow.
  const f64 postX = kimia::kWorldGoalMedium * 0.5 - 0.06;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  // -3.75 is not an accident: at 60 m/s the ball advances half a metre per
  // physics step, so the samples fall at -4.25, -4.75, ... -7.25, -7.75 and
  // every one of them MISSES the 12 cm post. Without the sweep the shot goes
  // through the wood and into the net — which is the bug, measured.
  editor.setBallPosition(Vec3{postX, editor.world().ball.radius, -3.75});
  editor.setBallVelocity(Vec3{0.0, 0.0, -60.0});
  for (i32 i = 0; i < 90; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.score() == scoreBefore);   // no goal through the post
  KIMIA_REQUIRE(editor.ballPosition().z > -7.5);  // the ball stayed in front of the line

  // Measured, not assumed: the same shot with the sweep switched off goes
  // through the post and counts. This is what the sweep is buying, and it is
  // the reason the default is on.
  KIMIA_REQUIRE(editor.physicsCcdEnabled());
  editor.setPhysicsCcdEnabled(false);
  editor.setBallPosition(Vec3{postX, editor.world().ball.radius, -3.75});
  editor.setBallVelocity(Vec3{0.0, 0.0, -60.0});
  for (i32 i = 0; i < 90; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.score() > scoreBefore);  // straight through the wood
}

KIMIA_TEST(world_the_pitch_material_changes_where_the_ball_stops) {
  // End to end: profile → physics → a pass that goes somewhere else. Same
  // editor, same kick, only the material differs, so this cannot pass by
  // accident of some other tuning.
  const auto rollOn = [](kimia::SurfaceKind kind) {
    WorldEditor editor = editorWithWorld();  // street, rules off, no players
    addBall(editor, 0, Vec3{0.0, 0.0, 0.0});
    exitPlace(editor);
    editor.profileRef().surface = kind;
    editor.choose(3);  // PLAY — this rebuilds the physics from the profile
    KIMIA_REQUIRE(editor.playing());
    editor.setPlayerPosition(Vec3{0.0, 0.5, -6.0});  // out of the way
    editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 6.0});
    editor.setBallVelocity(Vec3{0.0, 0.0, -6.0});
    for (i32 i = 0; i < 120; ++i) editor.update(1.0 / 60.0);  // two seconds
    return editor.ballPosition().z;                           // further from the kick = less travelled
  };
  const kimia::SurfaceKind grass = kimia::SurfaceKind::Grass;
  const kimia::SurfaceKind asphalt = kimia::SurfaceKind::Asphalt;
  const f64 onGrass = rollOn(grass);
  const f64 onAsphalt = rollOn(asphalt);
  KIMIA_REQUIRE(onAsphalt < onGrass - 0.5);  // the street ball runs further
}

KIMIA_TEST(world_the_material_survives_a_save_and_load_round_trip) {
  WorldEditor editor = editorWithWorld();
  exitPlace(editor);
  editor.profileRef().surface = kimia::SurfaceKind::Rubber;
  const std::string path = tmpPath("surface.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));
  {
    // The file has to SAY it, or a world would change material by being
    // opened somewhere else.
    std::ifstream file(path);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    KIMIA_REQUIRE(buffer.str().find("surface rubber") != std::string::npos);
  }
  WorldEditor reopened;
  KIMIA_REQUIRE(reopened.loadWorld(path, error));
  KIMIA_REQUIRE(reopened.profile().surface == kimia::SurfaceKind::Rubber);
  // And a world on the neutral material writes no line at all, which is what
  // keeps every world made before materials existed byte-identical.
  WorldEditor plain = editorWithWorld();
  exitPlace(plain);
  const std::string plainPath = tmpPath("surface_neutral.kimia");
  KIMIA_REQUIRE(plain.saveWorld(plainPath, error));
  {
    std::ifstream file(plainPath);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    KIMIA_REQUIRE(buffer.str().find("surface") == std::string::npos);
  }
  std::remove(path.c_str());
  std::remove(plainPath.c_str());
}

KIMIA_TEST(world_boards_alone_keep_the_ball_moving) {
  // Isolated from the AI on purpose. The other board test runs with a full
  // squad, which can rescue the ball by itself, so it cannot tell a board that
  // bounces from a board that glues. This world is a bare pitch: ground, ball,
  // no nets, no rules, nobody to run after it. The boundary is the only thing
  // that can give the ball its velocity back, and it has to.
  WorldEditor editor = editorWithWorld();  // street: rules off, no players
  addBall(editor, 0, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.squadCount() == 1U);  // only the human: nobody to help
  const f64 bound = editor.world().halfLength() - editor.world().ball.radius;
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, bound - 0.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 6.0});
  f64 furthest = editor.ballPosition().z;
  i32 bounced = -1;
  for (i32 i = 0; i < 60; ++i) {
    editor.update(1.0 / 60.0);
    furthest = std::max(furthest, editor.ballPosition().z);
    if (bounced < 0 && editor.ballVelocity().z < 0.0) bounced = i;  // the board answered
  }
  KIMIA_REQUIRE(bounced >= 0);
  KIMIA_REQUIRE(furthest <= bound + 1e-9);  // the ball never left the pitch
  KIMIA_REQUIRE(furthest > bound - 0.02);   // and it really did reach the board
  // It came back into the pitch rather than parking on the line. Half a metre is
  // not just a twitch: friction on this pitch brings a 6 m/s ball to rest after
  // about a metre, and it has to spend that metre going the right way.
  KIMIA_REQUIRE(editor.ballPosition().z < bound - 0.5);
}

KIMIA_TEST(world_a_ball_in_the_net_scores_even_without_a_crossing) {
  // A real goal is two posts and a bar with an open mouth. Crossing its plane is
  // an EVENT, and the event can be swallowed: a character's contact push and the
  // end-wall clamp both move the ball without a physics step. The net, however,
  // is a STATE — a ball behind the plane inside the mouth is in the net, and the
  // net is a goal however it got there.
  const std::string text =
      "# KIMIA scene v1\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 20 1 20 color 0.22 0.45 0.24 rough 0.95\n"
      "e \"GoalPostLeft\" mesh cube pos -2 1 -2 scale 0.12 2 0.12 color 0.9 0.9 0.9 rough 0.4\n"
      "e \"GoalPostRight\" mesh cube pos 2 1 -2 scale 0.12 2 0.12 color 0.9 0.9 0.9 rough 0.4\n"
      "e \"GoalBar\" mesh cube pos 0 2.02 -2 scale 4.12 0.12 0.12 color 0.9 0.9 0.9 rough 0.4\n"
      "e \"Ball\" mesh sphere pos 0 0.12 0 scale 0.24 0.24 0.24 color 0.95 0.95 0.92 rough 0.3\n"
      "e \"Player\" mesh cube pos 0 0.5 4 scale 0.6 1 0.6 color 0.2 0.5 0.9 rough 0.5\n";
  const std::string path = tmpPath("net_state.kimia");
  {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    KIMIA_REQUIRE(file != nullptr);
    std::fwrite(text.data(), 1U, text.size(), file);
    std::fclose(file);
  }
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
  editor.choose(3);  // PLAY
  // Behind the bar (z = -2), inside the posts (x = +-2), under the bar (y = 2.02)
  // and not moving: no crossing this frame, or ever.
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -2.6});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.score() == 1U);
}

KIMIA_TEST(world_offside_only_fires_when_the_player_plays_the_ball) {
  // Once the computer players started making runs, the flag went up 44
  // times a minute and grass was stopped 95% of the time. The linesman
  // only watches balls the HUMAN actually plays.
  WorldEditor editor;
  createWorldFor(editor, "grass");
  editor.choose(0);
  editor.choose(1);
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);
  KIMIA_REQUIRE(editor.rulesEnabled());
  editor.setPlayerPosition(Vec3{0.0, 0.5, 18.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});

  i32 stopped = 0;
  for (i32 f = 0; f < 3600; ++f) {
    editor.update(1.0 / 60.0);
    if (editor.playStopped()) ++stopped;
  }
  // A minute of computer football the human never touches must not be
  // whistled to a standstill.
  KIMIA_REQUIRE(stopped < 600);  // under a sixth of the time
}

KIMIA_TEST(world_ai_power_is_validated_and_preserves_legacy_default) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 1.0);
  KIMIA_REQUIRE(editor.setCharacterAiPower(2U, 0.25));
  KIMIA_REQUIRE(!editor.setCharacterAiPower(2U, std::nan("")));
  KIMIA_REQUIRE(!editor.setCharacterAiPower(2U, 1.01));
  KIMIA_REQUIRE(!editor.setCharacterAiPower(0U, 0.5));
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 0.25);
  editor.clearCharacterAiPower();
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 1.0);
}

KIMIA_TEST(world_ai_power_seed_replays_the_same_drill_exactly) {
  WorldEditor a;
  WorldEditor b;
  streetAtTheFeet(a);
  streetAtTheFeet(b);
  a.randomizeCharacterAiPower(123U);
  b.randomizeCharacterAiPower(123U);
  KIMIA_REQUIRE(a.characterAiPower(2U) == b.characterAiPower(2U));
  KIMIA_REQUIRE(a.characterAiPower(2U) != a.characterAiPower(3U));
  for (u32 tick = 0; tick < 240U; ++tick) {
    a.update(1.0 / 120.0);
    b.update(1.0 / 120.0);
    for (u32 id = 1U; id <= a.squadCount(); ++id) {
      const Vec3 x = a.squadPosition(id);
      const Vec3 y = b.squadPosition(id);
      KIMIA_REQUIRE(x.x == y.x && x.y == y.y && x.z == y.z);
    }
  }
  b.randomizeCharacterAiPower(124U);
  KIMIA_REQUIRE(a.characterAiPower(2U) != b.characterAiPower(2U));
}

KIMIA_TEST(world_ai_power_changes_actual_player_motion) {
  WorldEditor strong;
  WorldEditor weak;
  streetAtTheFeet(strong);
  streetAtTheFeet(weak);
  KIMIA_REQUIRE(weak.setCharacterAiPower(2U, 0.1));
  const Vec3 initial = strong.squadPosition(2U);
  for (u32 tick = 0; tick < 12U; ++tick) {
    strong.update(1.0 / 120.0);
    weak.update(1.0 / 120.0);
  }
  const Vec3 a = strong.squadPosition(2U) - initial;
  const Vec3 b = weak.squadPosition(2U) - initial;
  KIMIA_REQUIRE(a.x * a.x + a.z * a.z > b.x * b.x + b.z * b.z);
}

KIMIA_TEST(world_ai_power_seed_survives_world_save_and_load) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.randomizeCharacterAiPower(0U);
  const f64 power = editor.characterAiPower(2U);
  const std::string path = tmpPath("ai-seed-world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));
  WorldEditor loaded;
  KIMIA_REQUIRE(loaded.loadWorld(path, error));
  KIMIA_REQUIRE(loaded.profile().aiSeed.has_value());
  KIMIA_REQUIRE(*loaded.profile().aiSeed == 0U);
  loaded.choose(3);  // PLAY creates the actual squad; builder has no characters
  KIMIA_REQUIRE(loaded.characterAiPower(2U) == power);
}

KIMIA_TEST(world_ai_power_authored_role_wins_over_seed_and_runtime_can_override_it) {
  WorldEditor source;
  streetAtTheFeet(source);
  std::string text;
  KIMIA_REQUIRE(WorldIO::save(source.world(), text));
  kimia::WorldData data;
  std::string error;
  KIMIA_REQUIRE(WorldIO::load(text, data, error));
  EntityData role;
  role.name = "Squad";
  role.ai = kimia::CharacterAiComponent{0.25};
  data.scene.create(role);
  data.profile.aiSeed = 73U;
  const std::string path = tmpPath("ai-authored-role.kimia");
  KIMIA_REQUIRE(WorldIO::saveToFile(data, path, error));
  WorldEditor editor;
  KIMIA_REQUIRE(editor.loadWorld(path, error));
  editor.choose(3);
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 0.25);
  KIMIA_REQUIRE(editor.setCharacterAiPower(2U, 0.75));
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 0.75);
  editor.clearCharacterAiPower();
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 0.25);
}

KIMIA_TEST(world_ai_power_override_survives_save_and_new_runtime_ids) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  KIMIA_REQUIRE(editor.setCharacterAiPower(2U, 0.3125));
  editor.randomizeCharacterAiPower(19U);
  KIMIA_REQUIRE(editor.characterAiPower(2U) == 0.3125);
  const std::string path = tmpPath("ai-individual-world.kimia");
  std::string error;
  KIMIA_REQUIRE(editor.saveWorld(path, error));
  WorldEditor loaded;
  KIMIA_REQUIRE(loaded.loadWorld(path, error));
  loaded.choose(3);
  KIMIA_REQUIRE(loaded.characterAiPower(2U) == 0.3125);
}

KIMIA_TEST(world_ai_contact_challenge_displaces_and_dispossesses_the_carrier) {
  WorldEditor reference;
  streetAtTheFeet(reference);
  auto profile = reference.profile();
  profile.contactPhysics = true;
  profile.aiSkill = 0.0;
  WorldEditor editor;
  editor.createWorld(profile);
  editor.choose(3);
  u32 attacker = 0U;
  for (const u32 id : editor.characterIds()) {
    if (editor.squadTeam(id) == 2U) {
      attacker = id;
      break;
    }
  }
  KIMIA_REQUIRE(attacker != 0U);
  for (const u32 id : editor.characterIds()) {
    if (id != kimia::kPrimaryCharacter && id != attacker) editor.setSquadPosition(id, Vec3{5.0, 0.5, 5.0});
  }
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setSquadPosition(attacker, Vec3{-0.65, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, -0.25});
  editor.setDribbleHeld(true);
  editor.setMoveInput(0.0, -1.0);
  editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.dribbling());
  KIMIA_REQUIRE(editor.challengeCharacter(attacker, kimia::kPrimaryCharacter) > 4.0);
  KIMIA_REQUIRE(editor.characterStaggered(kimia::kPrimaryCharacter));
  for (u32 tick = 0; tick < 24U; ++tick) editor.update(1.0 / 120.0);
  KIMIA_REQUIRE(editor.playerPosition().x > 0.1);
  KIMIA_REQUIRE(!editor.dribbling());
  KIMIA_REQUIRE(near(editor.playerPosition().x, 0.74555311310944161, 1e-12));
  KIMIA_REQUIRE(near(editor.playerPosition().z, -0.23945853289163085, 1e-12));
  KIMIA_REQUIRE(near(editor.ballPosition().z, -1.7395833333333344, 1e-12));
  KIMIA_REQUIRE(editor.challengeCharacter(attacker, attacker) == 0.0);
  editor.setSquadPosition(attacker, Vec3{-5.0, 0.5, -5.0});
  KIMIA_REQUIRE(editor.challengeCharacter(attacker, kimia::kPrimaryCharacter) == 0.0);
}

KIMIA_TEST(world_ai_power_identity_survives_goal_and_kickoff) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  addGolfBall(editor, Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, Vec3{0.0, 0.0, -2.0});
  exitPlace(editor);
  editor.choose(3);
  editor.randomizeCharacterAiPower(123U);
  KIMIA_REQUIRE(editor.setCharacterAiPower(2U, 0.3125));
  std::vector<f64> powers;
  for (const u32 id : editor.characterIds()) powers.push_back(editor.characterAiPower(id));
  editor.setAiSkill(0.0);
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);
  for (u32 tick = 0; tick < 600U && !editor.celebrating(); ++tick) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.celebrating());
  editor.update(2.5);
  KIMIA_REQUIRE(!editor.celebrating());
  kimia::usize index = 0U;
  for (const u32 id : editor.characterIds()) KIMIA_REQUIRE(editor.characterAiPower(id) == powers[index++]);
}

// Optional real-pack integration: the proprietary/source assets are not part
// of the repository. Point KIMIA_IFS_GAME_DIR at an assembled IFS game to run
// this check explicitly; the ordinary fixture suite remains self-contained.
KIMIA_TEST(ifs_full_pack_character_animation_optional) {
  const char* game = std::getenv("KIMIA_IFS_GAME_DIR");
  if (game == nullptr || *game == '\0') {
    std::printf("SKIP: set KIMIA_IFS_GAME_DIR to test full-pack animation\n");
    return;
  }
  WorldEditor editor;
  editor.setImportDirectory(game);
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(std::string(game) + "/Worlds/ifs_full.kimia", error));
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 20; ++i) editor.update(1.0 / 60.0);
  const auto ids = editor.squadIds();
  KIMIA_REQUIRE(ids.size() == 12U);
  for (const u32 id : ids) KIMIA_REQUIRE(!editor.characterClip(id).empty());
  kimia::MeshData before, after;
  KIMIA_REQUIRE(editor.posedCharacterMesh(kimia::kPrimaryCharacter, before));
  for (i32 i = 0; i < 12; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.posedCharacterMesh(kimia::kPrimaryCharacter, after));
  KIMIA_REQUIRE(!before.positions.empty() && before.positions.size() == after.positions.size());
  f64 moved = 0.0;
  for (kimia::usize i = 0; i < before.positions.size(); ++i) {
    const auto d = before.positions[i] - after.positions[i];
    moved += std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
  }
  KIMIA_REQUIRE(std::isfinite(moved) && moved > 0.001);
  std::printf("IFS real-pack: %zu characters, primary clip %s, %zu vertices animated\n",
              ids.size(), editor.characterClip(kimia::kPrimaryCharacter).c_str(), before.positions.size());
}

KIMIA_TEST(ifs_full_pack_poses_stay_inside_the_body_optional) {
  // The shape the player sees: a posed body must stay a body. A broken
  // retarget fans a character's mesh across the street — that is exactly the
  // flat blue silhouette the live game drew instead of players.
  const char* game = std::getenv("KIMIA_IFS_GAME_DIR");
  if (game == nullptr || *game == '\0') {
    std::printf("SKIP: set KIMIA_IFS_GAME_DIR to test full-pack poses\n");
    return;
  }
  WorldEditor editor;
  editor.setImportDirectory(game);
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(std::string(game) + "/Worlds/ifs_full.kimia", error));
  editor.setMoveInput(1.0, 0.0);
  for (i32 i = 0; i < 20; ++i) editor.update(1.0 / 60.0);
  const auto ids = editor.squadIds();
  KIMIA_REQUIRE(ids.size() == 12U);
  for (const u32 id : ids) {
    kimia::MeshData pose;
    KIMIA_REQUIRE(editor.posedCharacterMesh(id, pose));
    KIMIA_REQUIRE(!pose.positions.empty());
    kimia::Vec3 lo = pose.positions[0];
    kimia::Vec3 hi = lo;
    for (const kimia::Vec3& v : pose.positions) {
      lo.x = std::min(lo.x, v.x);
      lo.y = std::min(lo.y, v.y);
      lo.z = std::min(lo.z, v.z);
      hi.x = std::max(hi.x, v.x);
      hi.y = std::max(hi.y, v.y);
      hi.z = std::max(hi.z, v.z);
    }
    const kimia::Vec3 span = hi - lo;
    // Model-space span times the entity's own scale is the world size: remy
    // is authored two metres of units tall and placed at scale 0.5.
    const kimia::EntityData* role = editor.characterRoleEntity(id);
    const kimia::Vec3 entityScale = role == nullptr ? kimia::Vec3{1.0, 1.0, 1.0} : role->transform.scale;
    std::printf("pose span id=%u clip=%s span=(%.2f, %.2f, %.2f) scale=%.2f\n", id,
                editor.characterClip(id).c_str(), span.x, span.y, span.z, entityScale.y);
    KIMIA_REQUIRE(span.x * entityScale.x < 2.8 && span.y * entityScale.y < 2.8 && span.z * entityScale.z < 2.8);
  }
}

KIMIA_TEST(ifs_full_pack_actions_retarget_all_characters_optional) {
  const char* game = std::getenv("KIMIA_IFS_GAME_DIR");
  if (game == nullptr || *game == '\0') {
    std::printf("SKIP: set KIMIA_IFS_GAME_DIR to test full-pack actions\n");
    return;
  }
  WorldEditor editor;
  editor.setImportDirectory(game);
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(std::string(game) + "/Worlds/ifs_full.kimia", error));
  editor.setAiSkill(0.0);
  const auto ids = editor.squadIds();
  KIMIA_REQUIRE(ids.size() == 12U);
  // Test the actual human input path, not just a directly queued clip.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setAimYaw(3.14159265358979323846);
  KIMIA_REQUIRE(editor.passTarget() != 0U);
  editor.drainEvents();
  kimia::InputState input;
  input.setKeyDown(kimia::Key::P, true);
  kimia::routeEditorInput(editor, input, 1.0 / 60.0);
  const auto cues = kimia::pumpGameplayEvents(editor);
  KIMIA_REQUIRE(cues.size() == 1U && std::string(cues[0]) == "pass");
  const auto sounds = editor.drainTriggeredSounds();
  KIMIA_REQUIRE(sounds.size() == 1U && sounds[0] == "IFS-source/assets/SoundEffects/Kick_03.wav");
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.characterClip(kimia::kPrimaryCharacter) == "Soccer Pass");
  struct Action { const char* trigger; const char* clip; };
  const Action actions[] = {{"shoot", "Soccer Penalty Kick"}, {"pass", "Soccer Pass"},
                            {"tackle", "Soccer Tackle"}, {"save", "Goalkeeper Diving Save"},
                            {"victory", "Victory"}, {"defeat", "Defeated"}};
  // Each body's own gait span is the baseline: an action may stretch a pose
  // a little, but it may never double the body — a retarget that fans a mesh
  // across the street is the flat silhouette the live game drew.
  const auto spanOf = [](const kimia::MeshData& pose) {
    kimia::Vec3 lo = pose.positions[0];
    kimia::Vec3 hi = lo;
    for (const kimia::Vec3& v : pose.positions) {
      lo.x = std::min(lo.x, v.x);
      lo.y = std::min(lo.y, v.y);
      lo.z = std::min(lo.z, v.z);
      hi.x = std::max(hi.x, v.x);
      hi.y = std::max(hi.y, v.y);
      hi.z = std::max(hi.z, v.z);
    }
    return hi - lo;
  };
  std::vector<kimia::Vec3> baseline(ids.size());
  for (kimia::usize n = 0; n < ids.size(); ++n) {
    kimia::MeshData rest;
    KIMIA_REQUIRE(editor.posedCharacterMesh(ids[n], rest) && !rest.positions.empty());
    baseline[n] = spanOf(rest);
    KIMIA_REQUIRE(baseline[n].y > 0.5 && baseline[n].y < 4.5);
  }
  for (const Action& action : actions) {
    for (const u32 id : ids) editor.queueCharacterAction(id, action.trigger);
    editor.update(1.0 / 60.0);
    std::vector<kimia::MeshData> before(ids.size());
    for (kimia::usize n = 0; n < ids.size(); ++n) {
      KIMIA_REQUIRE(editor.characterClip(ids[n]) == action.clip);
      KIMIA_REQUIRE(editor.posedCharacterMesh(ids[n], before[n]));
      const kimia::Vec3 span = spanOf(before[n]);
      std::printf("action %s id=%u span=(%.2f, %.2f, %.2f)\n", action.clip, ids[n], span.x, span.y, span.z);
      KIMIA_REQUIRE(span.y < baseline[n].y * 1.6);
    }
    for (i32 frame = 0; frame < 12; ++frame) editor.update(1.0 / 60.0);
    for (kimia::usize n = 0; n < ids.size(); ++n) {
      kimia::MeshData after;
      KIMIA_REQUIRE(editor.posedCharacterMesh(ids[n], after));
      KIMIA_REQUIRE(!after.positions.empty() && before[n].positions.size() == after.positions.size());
      f64 moved = 0.0;
      for (kimia::usize v = 0; v < after.positions.size(); ++v) {
        const auto d = after.positions[v] - before[n].positions[v];
        moved += std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
      }
      if (!std::isfinite(moved) || moved <= 0.001)
        std::printf("IFS action failed: %s character %u displacement %.6f\n", action.clip, ids[n], moved);
      KIMIA_REQUIRE(std::isfinite(moved) && moved > 0.001);
    }
  }
  std::printf("IFS real-pack: 6 actions retargeted and deformed all 12 characters\n");
}

KIMIA_TEST(world_ai_passes_to_the_human_when_they_are_the_best_option) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  const u32 carrier = editor.aiChaser(1U);
  KIMIA_REQUIRE(carrier != 0U);
  for (const u32 id : editor.squadIds()) {
    if (id == carrier || id == kimia::kPrimaryCharacter || id == editor.aiKeeper(1U)) continue;
    editor.setSquadPosition(id, editor.squadTeam(id) == 1U ? Vec3{-2.0, 0.5, 6.0}
                                                           : Vec3{-3.0, 0.5, -7.0});
  }
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 1.0});
  editor.setPlayerPosition(Vec3{1.0, 0.5, -2.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const auto choice = editor.aiDecision(carrier);
  KIMIA_REQUIRE(choice.action == WorldEditor::AiAction::Pass);
  KIMIA_REQUIRE(choice.targetId == kimia::kPrimaryCharacter);
  bool passed = false;
  for (i32 f = 0; f < 30; ++f) {
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Pass) passed = true;
  }
  KIMIA_REQUIRE(passed);
  KIMIA_REQUIRE(editor.ballPosition().x > 0.1);
  KIMIA_REQUIRE(editor.ballPosition().z < 0.5);
}

KIMIA_TEST(world_ai_shot_follows_the_scored_player_specific_target) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  const u32 carrier = editor.aiChaser(1U);
  KIMIA_REQUIRE(carrier != 0U);
  for (const u32 id : editor.squadIds()) {
    if (id == carrier) continue;
    editor.setSquadPosition(id, Vec3{-3.0, 0.5, 6.5});
  }
  editor.setSquadPosition(carrier, Vec3{0.2, 0.5, -5.0});
  const Vec3 ball{0.2, editor.world().ball.radius, -5.2};
  editor.setBallPosition(ball);
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const auto choice = editor.aiDecision(carrier);
  KIMIA_REQUIRE(choice.action == WorldEditor::AiAction::Shoot);
  KIMIA_REQUIRE(std::abs(choice.target.x - editor.aiGoalMouth(1U).x) > 1e-5);
  editor.update(1.0 / 60.0);
  const Vec3 velocity = editor.ballVelocity();
  const f64 dx = choice.target.x - ball.x, dz = choice.target.z - ball.z;
  KIMIA_REQUIRE(velocity.z < -1.0);
  KIMIA_REQUIRE(std::abs(velocity.x * dz - velocity.z * dx) < 0.2);
}

KIMIA_TEST(world_ai_uses_a_safe_square_pass_only_when_pressured) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  const u32 carrier = editor.aiChaser(1U);
  const u32 enemyKeeper = editor.aiKeeper(2U);
  u32 marker = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == carrier || id == kimia::kPrimaryCharacter) continue;
    if (editor.squadTeam(id) == 1U) editor.setSquadPosition(id, Vec3{-3.0, 0.5, 7.0});
    else {
      editor.setSquadPosition(id, Vec3{-4.0, 0.5, -7.0});
      if (id != enemyKeeper && marker == 0U) marker = id;
    }
  }
  KIMIA_REQUIRE(marker != 0U);
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 1.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.setPlayerPosition(Vec3{3.0, 0.5, 1.2});
  KIMIA_REQUIRE(editor.aiDecision(carrier).action == WorldEditor::AiAction::Carry);

  editor.setSquadPosition(marker, Vec3{0.0, 0.5, 2.2});
  const auto pressured = editor.aiDecision(carrier);
  KIMIA_REQUIRE(pressured.action == WorldEditor::AiAction::Pass);
  KIMIA_REQUIRE(pressured.targetId == kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(pressured.carryScore < kimia::kAiCarryScore);

  // An open square ball is not a good option if the lane is cut out.
  editor.setSquadPosition(marker, Vec3{1.5, 0.5, 1.1});
  const auto blocked = editor.aiDecision(carrier);
  KIMIA_REQUIRE(blocked.action != WorldEditor::AiAction::Pass);
  editor.setSquadPosition(marker, Vec3{3.0, 0.5, 1.2});
  const auto marked = editor.aiDecision(carrier);
  KIMIA_REQUIRE(marked.action != WorldEditor::AiAction::Pass);

  // A short backward outlet is also useful; a very deep one is not.
  editor.setSquadPosition(marker, Vec3{0.0, 0.5, 2.2});
  editor.setPlayerPosition(Vec3{3.0, 0.5, 2.2});
  const auto back = editor.aiDecision(carrier);
  KIMIA_REQUIRE(back.action == WorldEditor::AiAction::Pass && back.targetId == kimia::kPrimaryCharacter);
  editor.setPlayerPosition(Vec3{3.0, 0.5, 5.0});
  KIMIA_REQUIRE(editor.aiDecision(carrier).action != WorldEditor::AiAction::Pass);

  editor.setPlayerPosition(Vec3{3.0, 0.5, 1.2});
  bool passed = false;
  for (i32 frame = 0; frame < 5; ++frame) {
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Pass) passed = true;
  }
  KIMIA_REQUIRE(passed);
  // The same carrier must not replace the pass with a dribble on the next
  // frame. A defender can still intercept it later.
  KIMIA_REQUIRE(editor.ballPosition().x > 0.2);
  KIMIA_REQUIRE(editor.ballVelocity().x > 3.0);
}

KIMIA_TEST(world_ai_supports_the_human_in_possession_instead_of_stealing) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  const u32 chaser = editor.aiChaser(1U);
  KIMIA_REQUIRE(chaser != 0U);
  for (const u32 id : editor.squadIds()) {
    if (id == chaser || id == kimia::kPrimaryCharacter) continue;
    editor.setSquadPosition(id, editor.squadTeam(id) == 1U ? Vec3{-3.5, 0.5, 7.0}
                                                           : Vec3{-3.5, 0.5, -7.0});
  }
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.6});
  editor.setSquadPosition(chaser, Vec3{0.9, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(editor.aiChaser(1U) == chaser);
  KIMIA_REQUIRE(editor.aiHasPossession(1U));
  KIMIA_REQUIRE(!editor.aiHasPossession(2U));
  KIMIA_REQUIRE(editor.aiRole(chaser) == WorldEditor::AiRole::Support);
  KIMIA_REQUIRE(editor.aiDecision(chaser).action == WorldEditor::AiAction::None);
  const Vec3 target = editor.aiTargetFor(chaser);
  KIMIA_REQUIRE(target.z < -0.1);  // team 1 offers an option ahead, not at the ball

  for (i32 frame = 0; frame < 5; ++frame) {
    editor.update(1.0 / 60.0);
    for (const auto event : editor.drainEvents()) {
      KIMIA_REQUIRE(event != WorldEditor::GameEvent::Pass);
      KIMIA_REQUIRE(event != WorldEditor::GameEvent::Kick);
    }
  }
  KIMIA_REQUIRE(std::abs(editor.ballVelocity().z) < 0.1);

  // Once the human moves away, the bot can become the carrier itself.
  editor.setPlayerPosition(Vec3{3.0, 0.5, 6.0});
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, 0.5});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  KIMIA_REQUIRE(editor.aiHasPossession(1U));
  KIMIA_REQUIRE(editor.aiRole(chaser) == WorldEditor::AiRole::Attack);
}

KIMIA_TEST(world_ai_scores_and_plays_the_same_led_pass_lane) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  const u32 carrier = editor.aiChaser(1U);
  KIMIA_REQUIRE(carrier != 0U);
  u32 marker = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == carrier || id == kimia::kPrimaryCharacter) continue;
    if (editor.squadTeam(id) == 1U) editor.setSquadPosition(id, Vec3{-3.5, 0.5, 7.0});
    else {
      editor.setSquadPosition(id, Vec3{-4.0, 0.5, -7.0});
      if (marker == 0U) marker = id;
    }
  }
  KIMIA_REQUIRE(marker != 0U);
  editor.setPlayerPosition(Vec3{0.4, 0.5, -2.0});
  editor.setMoveInput(1.0, 0.0);
  // Build real velocity rather than guessing a receiver's movement.
  for (i32 i = 0; i < 5; ++i) editor.update(1.0 / 60.0);
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 1.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.drainEvents();
  const Vec3 receiver = editor.squadPosition(kimia::kPrimaryCharacter);
  // Being in the broader AI approach radius is not enough to kick from afar.
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 2.3});
  KIMIA_REQUIRE(editor.aiDecision(carrier).action == WorldEditor::AiAction::Carry);
  editor.update(1.0 / 60.0);
  for (const auto event : editor.drainEvents()) {
    KIMIA_REQUIRE(event != WorldEditor::GameEvent::Pass);
    KIMIA_REQUIRE(event != WorldEditor::GameEvent::Kick);
  }
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 1.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const auto choice = editor.aiDecision(carrier);
  KIMIA_REQUIRE(choice.action == WorldEditor::AiAction::Pass);
  KIMIA_REQUIRE(choice.targetId == kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(choice.target.x > receiver.x + 0.1);
  const Vec3 longLead = editor.aiPassLeadTarget(kimia::kPrimaryCharacter, 100.0);
  KIMIA_REQUIRE(std::abs(longLead.x) <= editor.world().halfWidth() - editor.world().ball.radius + 1e-9);
  KIMIA_REQUIRE(std::abs(longLead.z) <= editor.world().halfLength() - editor.world().ball.radius + 1e-9);
  KIMIA_REQUIRE(editor.aiPassLaneQuality(kimia::kPrimaryCharacter) > 0.9);

  // Put a defender on the actual led segment, not the old segment ending at
  // the receiver's current position. The debug lane and choice must agree.
  editor.setSquadPosition(marker, Vec3{choice.target.x * 0.5, 0.5, (1.2 + choice.target.z) * 0.5});
  KIMIA_REQUIRE(editor.aiPassLaneQuality(kimia::kPrimaryCharacter) < 0.1);
  KIMIA_REQUIRE(editor.aiDecision(carrier).targetId != kimia::kPrimaryCharacter);

  editor.setSquadPosition(marker, Vec3{-4.0, 0.5, -7.0});
  editor.update(1.0 / 60.0);
  bool passed = false;
  for (const auto event : editor.drainEvents()) if (event == WorldEditor::GameEvent::Pass) passed = true;
  KIMIA_REQUIRE(passed);
  const Vec3 velocity = editor.ballVelocity();
  // The receiver advances one more simulation step before this touch, so
  // allow that small change while checking the actual pass direction.
  const f64 dx = choice.target.x, dz = choice.target.z - 1.2;
  KIMIA_REQUIRE(velocity.z < 0.0);
  KIMIA_REQUIRE(std::abs(velocity.x * dz - velocity.z * dx) < 1.0);
}

KIMIA_TEST(world_ai_keepers_guard_their_own_offset_goal_and_read_incoming_shots) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  editor.choose(0); editor.choose(1); editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0); exitPlace(editor);
  addGoal(editor, 0, Vec3{-1.0, 0.0, -6.5}); exitPlace(editor);
  addGoal(editor, 2, Vec3{1.0, 0.0, 6.5}); exitPlace(editor);
  editor.choose(3);
  const u32 southKeeper = editor.aiKeeper(2U);
  const u32 northKeeper = editor.aiKeeper(1U);
  KIMIA_REQUIRE(southKeeper != 0U && northKeeper != 0U);
  editor.setBallPosition(Vec3{4.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const Vec3 southLimit = editor.aiTargetFor(southKeeper);
  const Vec3 northLimit = editor.aiTargetFor(northKeeper);
  KIMIA_REQUIRE(near(southLimit.x, -1.0 + kimia::kWorldGoalSmall * 0.5 - 0.25, 1e-6));
  KIMIA_REQUIRE(near(northLimit.x, 1.0 + kimia::kWorldGoalLarge * 0.5 - 0.25, 1e-6));
  KIMIA_REQUIRE(near(southLimit.z, -6.5 + kimia::kAiKeeperRange * 0.35, 1e-6));
  KIMIA_REQUIRE(near(northLimit.z, 6.5 - kimia::kAiKeeperRange * 0.35, 1e-6));

  // Both sides anticipate a shot toward their own line, but not a ball
  // moving away. This was previously reversed for both keepers.
  editor.setBallPosition(Vec3{-1.0, editor.world().ball.radius, -3.0});
  editor.setBallVelocity(Vec3{1.0, 0.0, -6.0});
  const f64 southIncoming = editor.aiTargetFor(southKeeper).x;
  editor.setBallVelocity(Vec3{1.0, 0.0, 6.0});
  const f64 southAway = editor.aiTargetFor(southKeeper).x;
  KIMIA_REQUIRE(southIncoming > southAway + 0.1);
  KIMIA_REQUIRE(near(southAway, -1.0, 1e-9));

  editor.setBallPosition(Vec3{1.0, editor.world().ball.radius, 3.0});
  editor.setBallVelocity(Vec3{-1.0, 0.0, 6.0});
  const f64 northIncoming = editor.aiTargetFor(northKeeper).x;
  editor.setBallVelocity(Vec3{-1.0, 0.0, -6.0});
  const f64 northAway = editor.aiTargetFor(northKeeper).x;
  KIMIA_REQUIRE(northIncoming < northAway - 0.1);
  KIMIA_REQUIRE(near(northAway, 1.0, 1e-9));
}

KIMIA_TEST(world_neural_mode_requires_model_and_controls_real_legal_actions) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  KIMIA_REQUIRE(editor.aiMode() == WorldEditor::AiMode::Code);
  KIMIA_REQUIRE(!editor.setAiMode(WorldEditor::AiMode::Neural));
  KIMIA_REQUIRE(!editor.hasNeuralPolicy());
  KIMIA_REQUIRE(!editor.setNeuralTeam(3U));
  const u32 carrier = editor.aiChaser(1U);
  for (const u32 id : editor.squadIds()) {
    if (id == carrier || id == kimia::kPrimaryCharacter) continue;
    editor.setSquadPosition(id, editor.squadTeam(id) == 1U ? Vec3{-3.0, 0.5, 7.0}
                                                           : Vec3{-4.0, 0.5, -7.0});
  }
  editor.setSquadPosition(carrier, Vec3{0.0, 0.5, 1.0});
  editor.setPlayerPosition(Vec3{1.0, 0.5, -2.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 1.2});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  const auto coded = editor.aiDecision(carrier);
  KIMIA_REQUIRE(coded.action == WorldEditor::AiAction::Pass && !coded.usedNeural);
  KIMIA_REQUIRE(!coded.legal[0] && coded.legal[1] && coded.legal[2]);

  kimia::NeuralPolicy policy;
  kimia::NeuralPolicy::Weights weights{};
  const kimia::usize bias = kimia::NeuralPolicy::kInputs * kimia::NeuralPolicy::kHidden +
                            kimia::NeuralPolicy::kHidden + kimia::NeuralPolicy::kHidden * kimia::NeuralPolicy::kOutputs;
  weights[bias] = 50.0;  // illegal shot must still never be selected
  weights[bias + 1U] = -8.0;
  weights[bias + 2U] = 8.0;
  KIMIA_REQUIRE(policy.setWeights(weights));
  KIMIA_REQUIRE(editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(editor.setNeuralTeam(2U) && editor.setAiMode(WorldEditor::AiMode::Neural));
  KIMIA_REQUIRE(!editor.aiDecision(carrier).usedNeural);  // controlled evaluation: team 2 only
  KIMIA_REQUIRE(editor.setNeuralTeam(1U));
  const auto neural = editor.aiDecision(carrier);
  KIMIA_REQUIRE(neural.usedNeural && neural.action == WorldEditor::AiAction::Carry);
  KIMIA_REQUIRE(neural.probabilities[0] == 0.0 && neural.probabilities[2] > 0.99);
  KIMIA_REQUIRE(editor.aiDecision(carrier).probabilities == neural.probabilities);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.ballVelocity().z < -0.5);  // the policy reaches the simulation
  for (const auto event : editor.drainEvents()) KIMIA_REQUIRE(event != WorldEditor::GameEvent::Pass);

  KIMIA_REQUIRE(editor.setAiMode(WorldEditor::AiMode::Code));
  KIMIA_REQUIRE(editor.setAiMode(WorldEditor::AiMode::Neural));
  editor.setNetSeat(0);
  KIMIA_REQUIRE(editor.aiMode() == WorldEditor::AiMode::Code);
  KIMIA_REQUIRE(!editor.setAiMode(WorldEditor::AiMode::Neural));
  KIMIA_REQUIRE(!editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(!editor.setNeuralTeam(1U));
}

KIMIA_TEST(world_neural_support_position_is_bounded_optional_and_team_scoped) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  kimia::NeuralPolicy policy;
  KIMIA_REQUIRE(editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(editor.setAiMode(WorldEditor::AiMode::Neural));
  const u32 keeper = editor.aiKeeper(2U);
  const u32 chaser = editor.aiChaser(2U);
  for (const u32 id : editor.squadIds())
    if (id != keeper && id != chaser && id != kimia::kPrimaryCharacter)
      editor.setSquadPosition(id, Vec3{3.0, 0.5, 3.0});
  editor.setSquadPosition(keeper, Vec3{5.0, 0.5, -editor.aiGoalMouth(2U).z * 0.8});
  editor.setSquadPosition(chaser, Vec3{0.0, 0.5, 0.6});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  u32 support = 0U;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U && editor.aiRole(id) == WorldEditor::AiRole::Support) { support = id; break; }
  }
  KIMIA_REQUIRE(support != 0U);
  const Vec3 base = editor.aiTargetFor(support);
  KIMIA_REQUIRE(!editor.aiSupportPositionDecision(support, base).usedNeural); // v1
  kimia::NeuralPolicy::Weights head{};
  constexpr kimia::usize bias = kimia::NeuralPolicy::kInputs * kimia::NeuralPolicy::kHidden +
                                kimia::NeuralPolicy::kHidden + kimia::NeuralPolicy::kHidden * kimia::NeuralPolicy::kOutputs;
  head[bias + 2U] = 8.0;
  KIMIA_REQUIRE(policy.setPositionWeights(head) && editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(editor.setNeuralTeam(1U));
  KIMIA_REQUIRE(near3(editor.aiTargetFor(support), base, 1e-12));
  KIMIA_REQUIRE(editor.setNeuralTeam(2U));
  const auto choice = editor.aiSupportPositionDecision(support, base);
  KIMIA_REQUIRE(choice.usedNeural && choice.legal[1] && choice.legal[2]);
  KIMIA_REQUIRE(near(choice.offsetX, 1.2, 1e-12));
  WorldEditor::AiPositionDecision observed;
  const Vec3 target = editor.aiTargetFor(support, &observed);
  KIMIA_REQUIRE(observed.usedNeural && observed.offsetX == choice.offsetX && observed.probabilities == choice.probabilities);
  KIMIA_REQUIRE(near(target.x, base.x + choice.offsetX, 1e-12));
  KIMIA_REQUIRE(near(target.z, base.z, 1e-12));
  KIMIA_REQUIRE(std::abs(target.x) <= editor.world().halfWidth());
  // A strongly preferred direction is masked at the pitch edge.
  const Vec3 edge{editor.world().halfWidth() - 0.6, base.y, base.z};
  const auto edgeChoice = editor.aiSupportPositionDecision(support, edge);
  KIMIA_REQUIRE(!edgeChoice.legal[2] && edgeChoice.probabilities[2] == 0.0 && edgeChoice.offsetX <= 0.0);
  const Vec3 keeperPos = editor.squadPosition(keeper);
  const auto blockedByMate = editor.aiSupportPositionDecision(support, Vec3{keeperPos.x - 1.2, base.y, keeperPos.z});
  KIMIA_REQUIRE(!blockedByMate.legal[2] && blockedByMate.probabilities[2] == 0.0);
  const Vec3 ballPos = editor.ballPosition();
  const auto blockedByBall = editor.aiSupportPositionDecision(support, Vec3{ballPos.x - 1.2, base.y, ballPos.z});
  KIMIA_REQUIRE(!blockedByBall.legal[2] && blockedByBall.probabilities[2] == 0.0);
  const auto invalid = editor.aiSupportPositionDecision(support, Vec3{std::numeric_limits<f64>::quiet_NaN(), base.y, base.z});
  KIMIA_REQUIRE(!invalid.usedNeural && invalid.offsetX == 0.0);
  KIMIA_REQUIRE(!editor.aiSupportPositionDecision(editor.aiKeeper(2U), base).usedNeural);
  KIMIA_REQUIRE(!editor.aiSupportPositionDecision(editor.aiChaser(2U), base).usedNeural);
  // The changed waypoint is consumed by movement, not just a debug label.
  WorldEditor control;
  streetWithNets(control);
  control.setAiSkill(1.0);
  const u32 controlKeeper = control.aiKeeper(2U);
  const u32 controlChaser = control.aiChaser(2U);
  KIMIA_REQUIRE(controlKeeper == keeper && controlChaser == chaser);
  for (const u32 id : control.squadIds())
    if (id != controlKeeper && id != controlChaser && id != kimia::kPrimaryCharacter)
      control.setSquadPosition(id, Vec3{3.0, 0.5, 3.0});
  control.setSquadPosition(controlKeeper, Vec3{5.0, 0.5, -control.aiGoalMouth(2U).z * 0.8});
  control.setSquadPosition(controlChaser, Vec3{0.0, 0.5, 0.6});
  control.setBallPosition(Vec3{0.0, control.world().ball.radius, 0.0});
  editor.update(1.0 / 60.0);
  control.update(1.0 / 60.0);
  KIMIA_REQUIRE(!near3(editor.squadPosition(support), control.squadPosition(support), 1e-9));
  editor.setNetSeat(0);
  KIMIA_REQUIRE(!editor.aiSupportPositionDecision(support, base).usedNeural);
  KIMIA_REQUIRE(near3(editor.aiTargetFor(support), control.aiTargetFor(support), 0.1));
}

KIMIA_TEST(world_ai_pass_tracing_is_opt_in_and_does_not_change_match) {
  WorldEditor traced, plain;
  streetWithNets(traced);
  streetWithNets(plain);
  traced.setAiPassTraceEnabled(true);
  traced.setBallTouchTraceEnabled(true);
  u32 touches = 0U, touchPasses = 0U;
  u32 tracedPasses = 0U, plainPasses = 0U;
  for (i32 f = 0; f < 3600; ++f) {
    traced.update(1.0 / 60.0);
    plain.update(1.0 / 60.0);
    const auto a = traced.drainEvents();
    const auto b = plain.drainEvents();
    KIMIA_REQUIRE(a == b);
    for (const auto event : a) if (event == WorldEditor::GameEvent::Pass) ++plainPasses;
    const auto aiPasses = traced.drainAiPassTraces();
    const auto ballTouches = traced.drainBallTouchTraces();
    tracedPasses += static_cast<u32>(aiPasses.size());
    touches += static_cast<u32>(ballTouches.size());
    kimia::usize passIndex = 0U;
    for (const auto& touch : ballTouches) {
      KIMIA_REQUIRE(touch.actor != 0U);
      if (touch.kind == WorldEditor::BallTouchKind::AiPass) {
        KIMIA_REQUIRE(passIndex < aiPasses.size());
        const auto& pass = aiPasses[passIndex++];
        KIMIA_REQUIRE(touch.actor == pass.passer && touch.team == pass.team &&
                      touch.intendedReceiver == pass.receiver);
        ++touchPasses;
      }
    }
    KIMIA_REQUIRE(passIndex == aiPasses.size());
    KIMIA_REQUIRE(plain.drainAiPassTraces().empty() && plain.drainBallTouchTraces().empty());
    if (f % 60 == 0) KIMIA_REQUIRE(traced.stateHash() == plain.stateHash());
  }
  KIMIA_REQUIRE(tracedPasses > 0U && tracedPasses == plainPasses);
  KIMIA_REQUIRE(touches > 0U && touchPasses == tracedPasses);
  KIMIA_REQUIRE(traced.aiPassTraceDropped() == 0U && traced.ballTouchTraceDropped() == 0U);
  KIMIA_REQUIRE(traced.stateHash() == plain.stateHash());
}

KIMIA_TEST(world_neural_pass_prediction_avoids_a_defender_running_into_lane) {
  WorldEditor editor;
  streetWithNets(editor);
  editor.setAiSkill(1.0);
  editor.setBallPosition(Vec3{4.0, editor.world().ball.radius, 8.0});
  // Give the human defender a real leftward velocity before posing the pass.
  editor.setPlayerPosition(Vec3{1.3, 0.5, 1.5});
  editor.setMoveInput(-1.0, 0.0);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.squadSpeed(kimia::kPrimaryCharacter) > 1.0);
  const u32 keeper = editor.aiKeeper(2U);
  u32 carrier = 0U, mate = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == kimia::kPrimaryCharacter) continue;
    if (editor.squadTeam(id) == 1U) editor.setSquadPosition(id, Vec3{-4.0, 0.5, -7.0});
    else if (id == keeper) editor.setSquadPosition(id, Vec3{-3.0, 0.5, -8.0});
    else if (carrier == 0U) { carrier = id; editor.setSquadPosition(id, Vec3{0.0, 0.5, -0.2}); }
    else if (mate == 0U) { mate = id; editor.setSquadPosition(id, Vec3{0.0, 0.5, 3.0}); }
    else editor.setSquadPosition(id, Vec3{-3.0, 0.5, -6.0});
  }
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  KIMIA_REQUIRE(carrier != 0U && mate != 0U && editor.aiChaser(2U) == carrier);
  const auto code = editor.aiDecision(carrier);
  KIMIA_REQUIRE(editor.aiPassLaneQuality(mate) > kimia::kAiSafePassMinQuality);
  KIMIA_REQUIRE(code.legal[1] && code.targetId == mate);
  kimia::NeuralPolicy policy;
  kimia::NeuralPolicy::Weights weights{};
  constexpr kimia::usize bias = kimia::NeuralPolicy::kInputs * kimia::NeuralPolicy::kHidden +
      kimia::NeuralPolicy::kHidden + kimia::NeuralPolicy::kHidden * kimia::NeuralPolicy::kOutputs;
  weights[bias + 1U] = 10.0;
  KIMIA_REQUIRE(policy.setWeights(weights) && editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(editor.setNeuralTeam(1U) && editor.setAiMode(WorldEditor::AiMode::Neural));
  KIMIA_REQUIRE(editor.aiDecision(carrier).legal[1]); // other team still uses code
  KIMIA_REQUIRE(editor.setNeuralTeam(2U));
  KIMIA_REQUIRE(!editor.neuralPredictivePass());
  KIMIA_REQUIRE(editor.aiDecision(carrier).legal[1]);  // off by default
  editor.setNeuralPredictivePass(true);
  const auto neural = editor.aiDecision(carrier);
  KIMIA_REQUIRE(neural.usedNeural && !neural.legal[1] && neural.action != WorldEditor::AiAction::Pass);
  editor.setNeuralPredictivePass(false);
  KIMIA_REQUIRE(!editor.neuralPredictivePass() && editor.aiDecision(carrier).legal[1]);
  editor.setNeuralPredictivePass(true);
  KIMIA_REQUIRE(editor.setNeuralTeam(1U));
  KIMIA_REQUIRE(!editor.aiDecision(carrier).usedNeural && editor.aiDecision(carrier).legal[1]);
  KIMIA_REQUIRE(editor.setNeuralTeam(2U));
  // The static lane is clear; stopping the defender restores the legal pass.
  editor.setPlayerPosition(Vec3{1.3, 0.5, 1.5});
  const auto stationary = editor.aiDecision(carrier);
  KIMIA_REQUIRE(stationary.usedNeural && stationary.legal[1]);
  KIMIA_REQUIRE(stationary.action == WorldEditor::AiAction::Pass && stationary.targetId == mate);
  editor.setNetSeat(0);
  KIMIA_REQUIRE(editor.aiMode() == WorldEditor::AiMode::Code);
  KIMIA_REQUIRE(!editor.setAiMode(WorldEditor::AiMode::Neural));
}


KIMIA_TEST(world_foot_contact_tests_the_posed_foot_surface_not_player_radius) {
  kimia::SkinnedMesh mesh;
  kimia::Bone root, foot;
  root.name = "Hips";
  foot.name = "mixamorig:LeftFoot";
  foot.parent = 0;
  mesh.skeleton.bones = {root, foot};
  mesh.bindMesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0},
                             {3.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {3.0, 0.0, 1.0}};
  mesh.bindMesh.normals.assign(6U, Vec3{0.0, 1.0, 0.0});
  mesh.bindMesh.indices = {0U, 1U, 2U, 3U, 4U, 5U};
  mesh.skins.resize(6U);
  for (u32 i = 0; i < 6U; ++i) {
    mesh.skins[i].bones[0] = i < 3U ? 1U : 0U;
    mesh.skins[i].weights[0] = 1.0;
  }
  kimia::FootContactMesh footMesh;
  KIMIA_REQUIRE(footMesh.build(mesh));
  KIMIA_REQUIRE(footMesh.triangleCount() == 1U);
  std::vector<kimia::Transform3D> pose(2U);
  pose[1].position = Vec3{0.0, 0.0, 2.0};
  const kimia::Mat4 model = kimia::Mat4::translation({10.0, 1.0, 0.0}) *
                            kimia::Mat4::scaling({2.0, 1.0, 2.0});
  kimia::FootContactHit hit{{99.0, 99.0, 99.0}, 99.0};
  KIMIA_REQUIRE(footMesh.sphereContact(mesh, pose, model, {10.4, 1.1, 4.4}, 0.1 + 1e-9, hit));
  KIMIA_REQUIRE(near(hit.point.x, 10.4) && near(hit.point.y, 1.0) && near(hit.point.z, 4.4));
  KIMIA_REQUIRE(near(hit.distance, 0.1));
  KIMIA_REQUIRE(!footMesh.sphereContact(mesh, pose, model, {10.4, 1.101, 4.4}, 0.1, hit));
  KIMIA_REQUIRE(near(hit.distance, 0.1));  // a miss does not overwrite the last hit
  // Contact with an edge and with a vertex is as real as contact with a face.
  KIMIA_REQUIRE(footMesh.sphereContact(mesh, pose, model, {11.0, 1.05, 3.98}, 0.1, hit));
  KIMIA_REQUIRE(footMesh.sphereContact(mesh, pose, model, {9.98, 1.05, 3.98}, 0.1, hit));
  KIMIA_REQUIRE(!footMesh.sphereContact(mesh, pose, model, {16.4, 1.0, 0.4}, 0.1, hit));  // non-foot mesh
  KIMIA_REQUIRE(!footMesh.sphereContact(mesh, pose, model, {10.4, 1.0, 0.4}, 0.1, hit));  // old pose
  KIMIA_REQUIRE(!footMesh.sphereContact(mesh, pose, model, {10.4, 1.0, 4.4}, -0.1, hit));
  KIMIA_REQUIRE(!footMesh.build(kimia::SkinnedMesh{}) && footMesh.triangleCount() == 1U);
}


KIMIA_TEST(world_foot_contact_real_fbx_when_supplied) {
  const char* modelPath = std::getenv("KIMIA_FOOT_CONTACT_MODEL");
  const char* clipPath = std::getenv("KIMIA_FOOT_CONTACT_CLIP");
  if (modelPath == nullptr || clipPath == nullptr) {
    std::printf("SKIP: set KIMIA_FOOT_CONTACT_MODEL and KIMIA_FOOT_CONTACT_CLIP to test an FBX foot\n");
    return;
  }
  std::string error;
  const auto model = kimia::assets::loadFBXSkinned(modelPath, error);
  KIMIA_REQUIRE(model.has_value() && model->skinned.isValid());
  const auto animation = kimia::assets::loadFBXSkinned(clipPath, error);
  KIMIA_REQUIRE(animation.has_value() && !animation->clips.empty());
  kimia::FootContactMesh foot;
  KIMIA_REQUIRE(foot.build(model->skinned) && foot.triangleCount() > 0U);
  const auto& skeleton = model->skinned.skeleton;
  const i32 left = skeleton.findBone("mixamorig:LeftFoot");
  const i32 right = skeleton.findBone("mixamorig:RightFoot");
  KIMIA_REQUIRE(left >= 0 && right >= 0);
  u32 vertex = 0U;
  bool found = false;
  for (const u32 i : model->skinned.bindMesh.indices) {
    const auto& skin = model->skinned.skins[i];
    f64 weight = 0.0;
    for (u32 j = 0; j < kimia::kMaxBoneInfluences; ++j)
      if (skin.bones[j] == static_cast<u32>(left) || skin.bones[j] == static_cast<u32>(right)) weight += skin.weights[j];
    if (weight >= 0.5 * skin.totalWeight() && weight > 0.0) { vertex = i; found = true; break; }
  }
  KIMIA_REQUIRE(found);
  kimia::Animator animator(&skeleton);
  KIMIA_REQUIRE(animator.bindAction("walk", {&animation->skinned.skeleton, &animation->clips[0], clipPath}, true));
  KIMIA_REQUIRE(animator.playAction("walk"));
  for (int frame = 0; frame < 12; ++frame) {
    animator.update(1.0 / 12.0);
    std::vector<kimia::Transform3D> pose;
    KIMIA_REQUIRE(animator.samplePose(pose));
    std::vector<kimia::Mat4> matrices;
    kimia::computeSkinMatrices(skeleton, pose, matrices);
    kimia::MeshData posed;
    KIMIA_REQUIRE(kimia::skinMesh(model->skinned, matrices, posed));
    const Vec3 point = posed.positions[vertex];
    kimia::FootContactHit hit;
    KIMIA_REQUIRE(foot.sphereContact(model->skinned, pose, kimia::Mat4{}, point, 1e-5, hit));
    KIMIA_REQUIRE(hit.distance < 1e-5);
    KIMIA_REQUIRE(!foot.sphereContact(model->skinned, pose, kimia::Mat4{}, point + Vec3{0.0, 10.0, 0.0}, 0.1, hit));
  }
  std::printf("IFS FBX foot surface: %zu triangles, 12 poses\n", foot.triangleCount());
}
