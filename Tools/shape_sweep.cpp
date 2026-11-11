// The `shape hold` sweep behind Documentation/StreetIran.md §7.7. It plays
// self-passed matches on a built-in profile and prints the same envelope the AI
// balance gates in Tests/src/WorldAiTests.cpp check: goals, passes, shots,
// tackles, saves, how much of the match the ball spent in one half, and how many
// bodies ever stood within a metre of it. Numbers only, no assertions — this is a
// measuring stick, run by hand before anyone changes a shape number.
//
// Deliberately not part of the build. Compile and run it against whatever you
// have, from the repository root:
//
//   INC=$(for d in Engine/*/include; do printf -- "-I%s " "$d"; done)
//   LIBS="-Wl,--start-group $(ls build/*.a | grep -v kimia_tests) -Wl,--end-group"
//   g++ -std=c++17 -Wall -Wextra $INC Tools/shape_sweep.cpp -o /tmp/shape_sweep $LIBS -lpthread -ldl -lm
//   /tmp/shape_sweep 18000 street   # 300 s on the alley
//   /tmp/shape_sweep 18000 grass    # 300 s, 11 a side (a profile-built world has
//                                   # no nets, so goals stay 0: read the flow, not
//                                   # the scoreline)
#include <kimia/World.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace kimia;

namespace {

struct Result {
  f64 hold = 0.0;
  bool shaped = false;
  u32 goals = 0U;
  i32 passes = 0;
  i32 shots = 0;
  i32 tackles = 0;
  i32 saves = 0;
  f64 shareTeam1Half = 0.0;
  f64 maxOnBall = 0.0;  // how many of one side ever stood within a body of the ball
  i32 frames = 0;
};

Result run(f64 hold, bool shaped, i32 frames, const char* profileName) {
  GameProfile p;
  for (const GameProfile& q : builtinProfiles()) {
    if (q.name == profileName) p = q;
  }
  if (shaped) {
    p.squad = {
        {SquadRole::Keeper, 0.0, -0.90},
        {SquadRole::Defender, -0.60, -0.25},
        {SquadRole::Defender, 0.60, -0.25},
        {SquadRole::Middle, 0.0, 0.15},
        {SquadRole::Forward, 0.0, 0.65},
    };
    p.shapeHold = hold;
  }
  Result r;
  r.hold = hold;
  r.shaped = shaped;
  r.frames = frames;

  WorldEditor editor;
  editor.createWorld(p);
  const bool alley = std::string(profileName) == "street";
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);  // place
  editor.choose(1);  // back
  for (f64 z : alley ? std::vector<f64>{-7.5, 7.5} : std::vector<f64>{}) {
    editor.choose(0);  // catalog
    editor.choose(4);  // goal
    editor.choose(1);  // width
    editor.setGhostPosition(Vec3{0.0, 0.0, z});
    editor.choose(0);  // place
    editor.choose(1);  // back
  }
  editor.choose(3);  // PLAY
  editor.setPlayerPosition(Vec3{0.0, 0.5, alley ? 7.9 : 0.0});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.setAiSkill(0.6);

  i32 inTeam1Half = 0;
  for (i32 f = 0; f < frames; ++f) {
    editor.update(1.0 / 60.0);
    if (editor.ballPosition().z > 0.0) ++inTeam1Half;
    for (const WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == WorldEditor::GameEvent::Pass) ++r.passes;
      if (event == WorldEditor::GameEvent::Kick) ++r.shots;
      if (event == WorldEditor::GameEvent::Tackle) ++r.tackles;
      if (event == WorldEditor::GameEvent::Save) ++r.saves;
    }
    if ((f & 63) == 0) {
      const Vec3 ball = editor.ballPosition();
      for (u32 team = 1U; team <= 2U; ++team) {
        i32 onBall = 0;
        for (const u32 id : editor.squadIds()) {
          if (editor.squadTeam(id) != team) continue;
          const Vec3 at = editor.squadPosition(id);
          if (std::sqrt((at.x - ball.x) * (at.x - ball.x) + (at.z - ball.z) * (at.z - ball.z)) < 1.1) ++onBall;
        }
        r.maxOnBall = std::max(r.maxOnBall, static_cast<f64>(onBall));
      }
    }
  }
  r.goals = editor.teamScore(1U) + editor.teamScore(2U);
  r.shareTeam1Half = static_cast<f64>(inTeam1Half) / static_cast<f64>(frames);
  return r;
}

}  // namespace

int main(int argc, char** argv) {
  const i32 frames = argc > 1 ? std::atoi(argv[1]) : 10800;
  std::printf("frames=%d profile=%s\n", frames, argc > 2 ? argv[2] : "street");
  std::printf("%-7s %-7s %6s %7s %6s %8s %6s %10s %9s\n", "hold", "shape", "goals", "passes", "shots", "tackles",
              "saves", "share>0", "maxOnBall");
  Result control = run(0.0, false, frames, argv[2]);
  std::printf("%-7s %-7s %6u %7d %6d %8d %6d %10.3f %9.0f\n", "row", "off", control.goals, control.passes,
              control.shots, control.tackles, control.saves, control.shareTeam1Half, control.maxOnBall);
  for (f64 hold : {0.10, 0.15, 0.20, 0.25, 0.30, 0.40}) {
    Result r = run(hold, true, frames, argv[2]);
    std::printf("%-7.2f %-7s %6u %7d %6d %8d %6d %10.3f %9.0f\n", hold, "on", r.goals, r.passes, r.shots, r.tackles,
                r.saves, r.shareTeam1Half, r.maxOnBall);
  }
  return 0;
}
