#pragma once

// A conservative offline diagnostic, not a possession or pass-completion
// detector. It follows real AI pass traces and reports who first came near the
// ball, or why the observation could not be completed.
#include <kimia/World.h>

#include <array>
#include <cmath>
#include <vector>

namespace football_eval {

struct Player {
  kimia::u32 id = 0U, team = 0U;
  kimia::Vec3 position{};
};

struct PassCounts {
  int attempts = 0, intendedNear = 0, teammateNear = 0, opponentNear = 0;
  int expired = 0, superseded = 0, restart = 0, censored = 0;
  int nextPassByIntended = 0, nextPassByMate = 0, nextPassByOpponent = 0, nextPassByPasser = 0;
  int samePasserBeforeOneSecond = 0, samePasserUnderOneMeter = 0;
};

class PassOutcomes {
 public:
  explicit PassOutcomes(kimia::u32 team) : team_(team) {}

  // Call once after each simulation tick. Incoming passes supersede any
  // earlier unresolved pass; without touch attribution we cannot claim which
  // event caused an intervening contact. A goal similarly invalidates the
  // sample because the ball may have been reset to the kickoff position.
  void step(int frame, const kimia::Vec3& ball, kimia::f64 ballRadius,
            const std::vector<Player>& players,
            const std::vector<kimia::WorldEditor::AiPassTrace>& passes, bool goal) {
    if (goal && hasPending_) { ++counts_.restart; hasPending_ = false; }
    for (const auto& pass : passes) {
      if (hasPending_) {
        ++counts_.superseded;
        if (pass.passer == pending_.pass.passer) {
          ++counts_.nextPassByPasser;
          if (frame - pending_.frame < 60) ++counts_.samePasserBeforeOneSecond;
          const kimia::f64 displacement = std::hypot(pass.ball.x - pending_.pass.ball.x,
                                                      pass.ball.z - pending_.pass.ball.z);
          if (displacement < 1.0) ++counts_.samePasserUnderOneMeter;
        }
        else if (pass.team != team_) ++counts_.nextPassByOpponent;
        else if (pass.passer == pending_.pass.receiver) ++counts_.nextPassByIntended;
        else ++counts_.nextPassByMate;
        hasPending_ = false;
      }
      if (pass.team != team_) continue;
      ++counts_.attempts;
      if (goal) { ++counts_.restart; continue; }
      pending_ = Pending{pass, frame};
      hasPending_ = true;
    }
    if (!hasPending_) return;
    const int age = frame - pending_.frame;
    const kimia::f64 travelled = std::hypot(ball.x - pending_.pass.ball.x, ball.z - pending_.pass.ball.z);
    if (age >= 3 && travelled >= 0.5) {
      // Nearest player in kick reach, excluding the passer. This is proximity
      // to a moving ball, not proof of an actual touch or controlled possession.
      kimia::f64 closest = ballRadius + kimia::kWorldKickReach;
      const Player* nearest = nullptr;
      for (const Player& player : players) {
        if (player.id == pending_.pass.passer) continue;
        const kimia::f64 distance = std::hypot(player.position.x - ball.x, player.position.z - ball.z);
        if (distance < closest || (nearest != nullptr && distance == closest && player.id < nearest->id)) {
          closest = distance;
          nearest = &player;
        }
      }
      if (nearest != nullptr) {
        if (nearest->team != team_) ++counts_.opponentNear;
        else if (nearest->id == pending_.pass.receiver) ++counts_.intendedNear;
        else ++counts_.teammateNear;
        hasPending_ = false;
      }
    }
    if (hasPending_ && age >= 120) { ++counts_.expired; hasPending_ = false; }
  }

  void finish() { if (hasPending_) { ++counts_.censored; hasPending_ = false; } }
  const PassCounts& counts() const { return counts_; }

 private:
  struct Pending { kimia::WorldEditor::AiPassTrace pass; int frame; };
  kimia::u32 team_;
  Pending pending_{};
  bool hasPending_ = false;
  PassCounts counts_;
};

// First subsequently recorded player action, in execution order, not a
// completion/possession detector. Same-tick actions are intentionally kept.
enum class NextActor : kimia::usize { Passer, Intended, Teammate, Opponent, Count };
enum class ActionGroup : kimia::usize { Pass, PassPush, Shot, Carry, Clearance, Tackle, Save, Body, Other, Count };

// Group all documented action kinds; body is human overlap resolution, not a
// solver contact. Other includes human tricks/dribbles and network controls.
inline ActionGroup actionGroup(kimia::WorldEditor::BallTouchKind kind) {
  using K = kimia::WorldEditor::BallTouchKind;
  switch (kind) {
    case K::AiPass: case K::HumanPass: return ActionGroup::Pass;
    case K::AiPassPush: return ActionGroup::PassPush;
    case K::AiShot: case K::HumanShot: case K::HumanWalkKick: case K::NetworkKick: return ActionGroup::Shot;
    case K::AiCarry: return ActionGroup::Carry;
    case K::AiClearance: return ActionGroup::Clearance;
    case K::AiTackle: return ActionGroup::Tackle;
    case K::AiSave: return ActionGroup::Save;
    case K::HumanBody: return ActionGroup::Body;
    case K::HumanDribble: case K::HumanTrick: case K::NetworkDribble: return ActionGroup::Other;
  }
  return ActionGroup::Other;
}
struct ActionDetail {
  std::array<int, static_cast<kimia::usize>(ActionGroup::Count)> kind{};
  // Exclusive bins: same tick, 1–2 ticks, 3–59 ticks, 60–119 ticks.
  std::array<int, 4> age{};
  // Net horizontal displacement at action: <0.5m, [0.5,1)m, >=1m.
  std::array<int, 3> displacement{};
};
struct TouchCounts {
  int attempts = 0, passer = 0, intended = 0, teammate = 0, opponent = 0;
  int expired = 0, restart = 0, censored = 0;
  std::array<ActionDetail, static_cast<kimia::usize>(NextActor::Count)> details{};
};
class PassTouchOutcomes {
 public:
  explicit PassTouchOutcomes(kimia::u32 team) : team_(team) {}
  void step(int frame, const std::vector<kimia::WorldEditor::BallTouchTrace>& touches, bool goal) {
    if (pending_ && goal) { ++counts_.restart; pending_ = false; }
    if (pending_ && frame - frame_ >= 120) { ++counts_.expired; pending_ = false; }
    for (const auto& touch : touches) {
      if (pending_) {
        NextActor actor;
        if (touch.actor == passer_) { ++counts_.passer; actor = NextActor::Passer; }
        else if (touch.team != team_) { ++counts_.opponent; actor = NextActor::Opponent; }
        else if (touch.actor == receiver_) { ++counts_.intended; actor = NextActor::Intended; }
        else { ++counts_.teammate; actor = NextActor::Teammate; }
        auto& detail = counts_.details[static_cast<kimia::usize>(actor)];
        ++detail.kind[static_cast<kimia::usize>(actionGroup(touch.kind))];
        const int age = frame - frame_;
        ++detail.age[age == 0 ? 0U : (age < 3 ? 1U : (age < 60 ? 2U : 3U))];
        const kimia::f64 displacement = std::hypot(touch.ball.x - start_.x, touch.ball.z - start_.z);
        ++detail.displacement[displacement < 0.5 ? 0U : (displacement < 1.0 ? 1U : 2U)];
        pending_ = false;
      }
      if (touch.kind != kimia::WorldEditor::BallTouchKind::AiPass || touch.team != team_) continue;
      ++counts_.attempts;
      if (goal) { ++counts_.restart; continue; }
      passer_ = touch.actor; receiver_ = touch.intendedReceiver; frame_ = frame;
      start_ = touch.ball; pending_ = true;
    }
  }
  void finish() { if (pending_) { ++counts_.censored; pending_ = false; } }
  const TouchCounts& counts() const { return counts_; }
 private:
  kimia::u32 team_, passer_ = 0U, receiver_ = 0U;
  int frame_ = 0;
  kimia::Vec3 start_{};
  bool pending_ = false;
  TouchCounts counts_;
};

}  // namespace football_eval
