#include "../../Tools/src/FootballPassOutcomes.h"
#include <kimia_test.h>

#include <vector>

using kimia::Vec3;
using kimia::WorldEditor;
using football_eval::PassOutcomes;
using football_eval::Player;

KIMIA_TEST(football_pass_outcome_proximity_is_not_claimed_as_a_touch) {
  PassOutcomes tracker(1U);
  const WorldEditor::AiPassTrace own{1U, 2U, 1U, Vec3{0.0, 0.0, 0.0}, Vec3{2.0, 0.0, 0.0}, true};
  const WorldEditor::AiPassTrace rival{4U, 5U, 2U, Vec3{}, Vec3{}, false};
  const Vec3 start{0.0, 0.0, 0.0}, arrived{1.0, 0.0, 0.0};
  const std::vector<Player> intended{{1U, 1U, arrived}, {2U, 1U, arrived}};
  const std::vector<Player> mate{{1U, 1U, arrived}, {3U, 1U, arrived}};
  const std::vector<Player> opponent{{1U, 1U, arrived}, {4U, 2U, arrived}};
  tracker.step(0, start, 0.15, intended, {own}, false);
  tracker.step(2, arrived, 0.15, intended, {}, false);  // grace period
  KIMIA_REQUIRE(tracker.counts().intendedNear == 0);
  tracker.step(3, arrived, 0.15, intended, {}, false);
  KIMIA_REQUIRE(tracker.counts().intendedNear == 1);
  tracker.step(10, start, 0.15, mate, {own}, false);
  tracker.step(13, arrived, 0.15, mate, {}, false);
  tracker.step(20, start, 0.15, opponent, {own}, false);
  tracker.step(23, arrived, 0.15, opponent, {}, false);
  tracker.step(30, start, 0.15, {}, {own}, false);
  tracker.step(150, start, 0.15, {}, {}, false);  // no arrival within 2 s
  tracker.step(160, start, 0.15, {}, {own}, false);
  tracker.step(161, start, 0.15, {}, {rival}, false);  // another pass intervenes
  tracker.step(170, start, 0.15, {}, {own}, false);
  tracker.step(171, start, 0.15, {}, {}, true);  // goal resets position
  tracker.step(180, start, 0.15, {}, {own}, false);
  tracker.finish();
  const auto& p = tracker.counts();
  KIMIA_REQUIRE(p.attempts == 7);
  KIMIA_REQUIRE(p.intendedNear == 1 && p.teammateNear == 1 && p.opponentNear == 1);
  KIMIA_REQUIRE(p.expired == 1 && p.superseded == 1 && p.restart == 1 && p.censored == 1);
  KIMIA_REQUIRE(p.nextPassByOpponent == 1 && p.nextPassByIntended == 0 && p.nextPassByPasser == 0);
}

KIMIA_TEST(football_pass_outcomes_handle_goal_overlap_and_deterministic_ties) {
  PassOutcomes tracker(1U);
  const WorldEditor::AiPassTrace own{1U, 2U, 1U, Vec3{}, Vec3{}, false};
  const std::vector<Player> tied{{9U, 2U, Vec3{1.0, 0.0, 0.0}}, {2U, 1U, Vec3{1.0, 0.0, 0.0}}};
  tracker.step(0, {}, 0.15, {}, {own, own}, false);
  KIMIA_REQUIRE(tracker.counts().superseded == 1 && tracker.counts().nextPassByPasser == 1);
  KIMIA_REQUIRE(tracker.counts().samePasserBeforeOneSecond == 1 && tracker.counts().samePasserUnderOneMeter == 1);
  tracker.step(3, Vec3{1.0, 0.0, 0.0}, 0.15, tied, {}, false);
  KIMIA_REQUIRE(tracker.counts().intendedNear == 1);
  tracker.step(4, {}, 0.15, {}, {own}, true);
  KIMIA_REQUIRE(tracker.counts().restart == 1);
  KIMIA_REQUIRE(tracker.counts().attempts == 3);
}

KIMIA_TEST(football_pass_outcomes_report_next_recorded_passer_not_first_touch) {
  PassOutcomes tracker(1U);
  const WorldEditor::AiPassTrace original{1U, 2U, 1U, Vec3{}, Vec3{}, false};
  const WorldEditor::AiPassTrace intended{2U, 4U, 1U, Vec3{}, Vec3{}, false};
  const WorldEditor::AiPassTrace mate{3U, 2U, 1U, Vec3{}, Vec3{}, false};
  const WorldEditor::AiPassTrace opponent{5U, 4U, 2U, Vec3{}, Vec3{}, false};
  tracker.step(0, {}, 0.15, {}, {original, intended, mate, opponent}, false);
  const auto& p = tracker.counts();
  KIMIA_REQUIRE(p.attempts == 3 && p.superseded == 3);
  KIMIA_REQUIRE(p.nextPassByIntended == 1 && p.nextPassByMate == 1 && p.nextPassByOpponent == 1);
  KIMIA_REQUIRE(p.nextPassByPasser == 0);
}

KIMIA_TEST(football_pass_outcomes_repeat_metrics_use_net_displacement_and_tick_age) {
  PassOutcomes tracker(1U);
  const WorldEditor::AiPassTrace start{1U, 2U, 1U, Vec3{}, Vec3{}, true};
  const WorldEditor::AiPassTrace next{1U, 2U, 1U, Vec3{1.0, 0.0, 0.0}, Vec3{}, true};
  tracker.step(0, {}, 0.15, {}, {start}, false);
  tracker.step(60, Vec3{1.0, 0.0, 0.0}, 0.15, {}, {next}, false);
  KIMIA_REQUIRE(tracker.counts().nextPassByPasser == 1);
  KIMIA_REQUIRE(tracker.counts().samePasserBeforeOneSecond == 0);
  KIMIA_REQUIRE(tracker.counts().samePasserUnderOneMeter == 0);
}

KIMIA_TEST(football_pass_touch_outcomes_preserve_action_order_and_boundaries) {
  using Kind = WorldEditor::BallTouchKind;
  using Trace = WorldEditor::BallTouchTrace;
  football_eval::PassTouchOutcomes tracker(1U);
  const Trace pass{Kind::AiPass, 1U, 1U, 2U, {}};
  const Trace receiver{Kind::AiCarry, 2U, 1U, 0U, {}};
  const Trace mate{Kind::AiTackle, 3U, 1U, 0U, {}};
  const Trace rival{Kind::AiSave, 4U, 2U, 0U, {}};
  tracker.step(0, {pass, receiver, pass, mate, pass, rival, pass, pass}, false);
  tracker.step(120, {receiver}, false); // expiry is exclusive at 2 seconds
  tracker.step(121, {pass}, true);      // goal tick has ambiguous ordering
  tracker.step(122, {pass}, false);
  tracker.step(123, {}, true);
  tracker.step(124, {pass}, false);
  tracker.finish();
  const auto& c = tracker.counts();
  KIMIA_REQUIRE(c.attempts == 8);
  KIMIA_REQUIRE(c.intended == 1 && c.teammate == 1 && c.opponent == 1 && c.passer == 1);
  KIMIA_REQUIRE(c.expired == 1 && c.restart == 2 && c.censored == 1);
}
