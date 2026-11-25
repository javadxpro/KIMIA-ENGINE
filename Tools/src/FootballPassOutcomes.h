#pragma once

// A conservative offline diagnostic, not a possession or pass-completion
// detector. It follows real AI pass traces and reports who first came near the
// ball, or why the observation could not be completed.
#include <kimia/World.h>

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
struct TouchCounts {
  int attempts = 0, passer = 0, intended = 0, teammate = 0, opponent = 0;
  int expired = 0, restart = 0, censored = 0;
};
class PassTouchOutcomes {
 public:
  explicit PassTouchOutcomes(kimia::u32 team) : team_(team) {}
  void step(int frame, const std::vector<kimia::WorldEditor::BallTouchTrace>& touches, bool goal) {
    if (pending_ && goal) { ++counts_.restart; pending_ = false; }
    if (pending_ && frame - frame_ >= 120) { ++counts_.expired; pending_ = false; }
    for (const auto& touch : touches) {
      if (pending_) {
        if (touch.actor == passer_) ++counts_.passer;
        else if (touch.team != team_) ++counts_.opponent;
        else if (touch.actor == receiver_) ++counts_.intended;
        else ++counts_.teammate;
        pending_ = false;
      }
      if (touch.kind != kimia::WorldEditor::BallTouchKind::AiPass || touch.team != team_) continue;
      ++counts_.attempts;
      if (goal) { ++counts_.restart; continue; }
      passer_ = touch.actor; receiver_ = touch.intendedReceiver; frame_ = frame; pending_ = true;
    }
  }
  void finish() { if (pending_) { ++counts_.censored; pending_ = false; } }
  const TouchCounts& counts() const { return counts_; }
 private:
  kimia::u32 team_, passer_ = 0U, receiver_ = 0U;
  int frame_ = 0;
  bool pending_ = false;
  TouchCounts counts_;
};

}  // namespace football_eval
