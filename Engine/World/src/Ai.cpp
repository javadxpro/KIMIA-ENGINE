// Computer players: the AI that fills a team's shirts (stage 27).
//
// Split out of World.cpp with no behaviour change — same code, same order of
// arguments, only a different translation unit. What it owns:
//
//   * who goes for the ball (aiChaser) and who guards the net (aiKeeper),
//   * the roles a player can hold (aiRole) and where each one wants to stand,
//   * how two computer players keep out of each other's way (aiSeparation),
//   * the per-frame step that turns all of that into movement (updateAi).
//
// The design is one idea: only ONE player per side goes for the ball; everyone
// else holds a shape. Without that rule every character runs at the ball at
// once and a match becomes a scrum.
#include "WorldInternal.h"
#include "AiPassPrediction.h"

#include <kimia/World.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <limits>

namespace kimia {

using namespace worldinternal;  // the World module's own toolbox (see the header)

bool WorldEditor::setAiMode(AiMode mode) {
  if (mode != AiMode::Code && mode != AiMode::Neural) return false;
  if (mode == AiMode::Neural && (!neuralPolicyLoaded_ || netMode() || netPlay_)) return false;
  aiMode_ = mode;
  return true;
}

bool WorldEditor::setNeuralPolicy(const NeuralPolicy& policy) {
  if (netMode() || netPlay_) return false;
  neuralPolicy_ = policy;
  neuralPolicyLoaded_ = true;
  return true;
}

bool WorldEditor::setNeuralTeam(u32 team) {
  if (team > 2U || netMode() || netPlay_) return false;
  neuralTeam_ = team;
  return true;
}

u32 WorldEditor::characterAiKey(u32 id) const { return squadTeam(id) * 65536U + squadIndexFor(id); }

f64 WorldEditor::challengeCharacter(u32 attacker, u32 victim) {
  if (!contactPlay() || attacker == victim) return 0.0;
  const CharacterBody* a = physics_.characterById(attacker);
  const CharacterBody* b = physics_.characterById(victim);
  if (a == nullptr || b == nullptr || a->team == b->team) return 0.0;
  const f64 dx = b->position.x - a->position.x;
  const f64 dz = b->position.z - a->position.z;
  const f64 length = std::sqrt(dx * dx + dz * dz);
  if (length <= 1e-9 || length > kWorldPlayerRadius * 2.0 + 0.25) return 0.0;
  const f64 impulse = 300.0 * characterAiPower(attacker);
  const f64 gained = physics_.nudgeCharacter(victim, Vec3{dx / length * impulse, 0.0, dz / length * impulse});
  if (gained > 0.0 && victim == kPrimaryCharacter) {
    dribbling_ = false;
    trick_ = Trick::None;
    trickTimer_ = 0.0;
    trickLength_ = 0.0;
  }
  return gained;
}

bool WorldEditor::setCharacterAiPower(u32 id, f64 power) {
  if (physics_.characterById(id) == nullptr || !std::isfinite(power) || power < 0.0 || power > 1.0)
    return false;
  world_.characterAiPowers[characterAiKey(id)] = power;
  return true;
}

f64 WorldEditor::characterAiPower(u32 id) const {
  if (physics_.characterById(id) == nullptr) return 0.0;
  const auto authored = world_.characterAiPowers.find(characterAiKey(id));
  if (authored != world_.characterAiPowers.end()) return authored->second;
  const auto found = aiPower_.find(id);
  if (found != aiPower_.end()) return found->second;
  const EntityData* role = characterRoleEntity(id);
  return role != nullptr && role->ai.has_value() ? role->ai->power : 1.0;
}

void WorldEditor::randomizeCharacterAiPower(u32 seed) {
  world_.profile.aiSeed = seed;
  aiPower_.clear();
  for (const u32 id : physics_.characterIds()) {
    const EntityData* role = characterRoleEntity(id);
    if (role != nullptr && role->ai.has_value()) continue;  // authored power wins
    // Hash each stable ID independently: adding a player does not reroll others.
    u32 bits = seed ^ (characterAiKey(id) * 0x9e3779b9U);
    bits ^= bits >> 16U;
    bits *= 0x85ebca6bU;
    bits ^= bits >> 13U;
    bits *= 0xc2b2ae35U;
    bits ^= bits >> 16U;
    // Exact binary fraction in [0.5,1); independent of C++ library RNGs.
    aiPower_[id] = 0.5 + static_cast<f64>(bits >> 8U) / 33554432.0;
  }
}

u32 WorldEditor::aiChaser(u32 team) const {
  if (!aiActive()) return 0U;
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return 0U;
  const u32 keeper = aiKeeper(team);
  u32 best = 0U;
  f64 bestDistance = 0.0;
  for (const u32 id : physics_.characterIds()) {
    // The human is never picked: the player chases their own ball.
    if (id == kPrimaryCharacter || netDriven_.count(id) > 0U) continue;
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr || body->team != team) continue;
    if (id == keeper) continue;  // the keeper minds the net, not the ball
    const f64 dx = ball->position.x - body->position.x;
    const f64 dz = ball->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (best == 0U || distance < bestDistance) {
      best = id;
      bestDistance = distance;
    }
  }
  return best;
}

u32 WorldEditor::aiKeeper(u32 team) const {
  if (!aiActive()) return 0U;
  // A side needs somebody to spare: with one outfield player, that player
  // goes for the ball rather than standing on the line.
  u32 count = 0U;
  for (const u32 id : physics_.characterIds()) {
    if (id == kPrimaryCharacter || netDriven_.count(id) > 0U) continue;
    const CharacterBody* body = physics_.characterById(id);
    if (body != nullptr && body->team == team) ++count;
  }
  if (count < 2U) return 0U;

  // An authored keeper is the keeper for the whole match. The rule below —
  // whoever happens to be deepest right now — handed the shirt to a different
  // player every few seconds, so the keeper wandered off as soon as a striker
  // dropped back, and the net was guarded by whoever was standing near it.
  if (!world_.profile.squad.empty()) {
    for (const u32 id : physics_.characterIds()) {
      if (id == kPrimaryCharacter || netDriven_.count(id) > 0U) continue;
      const CharacterBody* body = physics_.characterById(id);
      if (body == nullptr || body->team != team) continue;
      const SquadSlot* slot = squadSlotFor(id);
      if (slot != nullptr && slot->role == SquadRole::Keeper) return id;
    }
  }

  // The keeper is whoever is deepest in their own half.
  const f64 ownGoalZ = -attackDirectionZ(team, sidesSwapped_) * world_.halfLength();
  u32 best = 0U;
  f64 bestDistance = 0.0;
  for (const u32 id : physics_.characterIds()) {
    if (id == kPrimaryCharacter || netDriven_.count(id) > 0U) continue;
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr || body->team != team) continue;
    const f64 distance = std::abs(body->position.z - ownGoalZ);
    if (best == 0U || distance < bestDistance) {
      best = id;
      bestDistance = distance;
    }
  }
  return best;
}

const char* WorldEditor::aiRoleName(AiRole role) {
  switch (role) {
    case AiRole::Keeper: return "KEEPER";
    case AiRole::Attack: return "ATTACK";
    case AiRole::Defend: return "DEFEND";
    case AiRole::Support: return "SUPPORT";
    case AiRole::Idle: break;
  }
  return "IDLE";
}

// Find the closest player in control range to recognize a human carrier.
// Stable ties keep the same result on both sides of a deterministic match.
u32 WorldEditor::aiBallOwner() const {
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr || !aiActive()) return 0U;
  const f64 reach = world_.ball.radius + kAiTackleReach + kAiApproachOffset;
  u32 best = 0U;
  f64 bestDistance = reach;
  for (const u32 id : physics_.characterIds()) {
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    const f64 dx = ball->position.x - body->position.x;
    const f64 dz = ball->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    // A person can only play the ball within their actual kick reach;
    // merely standing nearby must not make the AI abandon a loose ball.
    const f64 controlReach = id == kPrimaryCharacter || netDriven_.count(id) > 0U
                                 ? world_.ball.radius + kWorldKickReach : reach;
    if (distance >= controlReach) continue;
    if (best == 0U || distance < bestDistance - 1e-9 ||
        (std::abs(distance - bestDistance) <= 1e-9 && id < best)) {
      best = id;
      bestDistance = distance;
    }
  }
  return best;
}

bool WorldEditor::aiHasPossession(u32 team) const {
  const u32 ownerId = aiBallOwner();
  const CharacterBody* owner = physics_.characterById(ownerId);
  if (owner != nullptr && (ownerId == kPrimaryCharacter || netDriven_.count(ownerId) > 0U))
    return owner->team == team;
  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return false;
  const u32 chaser = aiChaser(team);
  if (chaser == 0U) return false;
  const CharacterBody* body = physics_.characterById(chaser);
  if (body == nullptr) return false;
  const f64 dx = ball->position.x - body->position.x;
  const f64 dz = ball->position.z - body->position.z;
  const f64 mine = std::sqrt(dx * dx + dz * dz);
  if (mine >= world_.ball.radius + kAiTackleReach + kAiApproachOffset) return false;

  // Anybody closer — including the human — takes it off us. A perfect tie
  // (mirror-symmetric chasers, which clang's FP contraction makes EXACTLY
  // equal where GCC merely made them close) must also pick ONE owner, or
  // both sides "have" the ball and drag it opposite ways: the lower id wins
  // the tie, deterministically.
  for (const u32 other : physics_.characterIds()) {
    const CharacterBody* rival = physics_.characterById(other);
    if (rival == nullptr || rival->team == team) continue;
    const f64 rx = ball->position.x - rival->position.x;
    const f64 rz = ball->position.z - rival->position.z;
    const f64 theirs = std::sqrt(rx * rx + rz * rz);
    if (theirs < mine - 1e-9) return false;
    if (std::abs(theirs - mine) <= 1e-9 && other < chaser) return false;
  }
  return true;
}

// The net this side is attacking. Team 1 shoots at the -Z goal, team 2 at
// the +Z one (matching scoringTeamForGoalZ).
f64 WorldEditor::aiGoalMouthHalf(u32 team) const {
  const f64 forward = attackDirectionZ(team, sidesSwapped_);
  std::map<std::string, GoalGroup> goals;
  scanGoals(world_.scene, goals);
  for (const auto& entry : goals) {
    const GoalGroup& goal = entry.second;
    if (!goal.valid()) continue;
    if (forward > 0.0 ? goal.z() <= 0.0 : goal.z() > 0.0) continue;
    return goal.width() * 0.5;
  }
  return kWorldGoalMedium * 0.5;
}

Vec3 WorldEditor::aiGoalMouth(u32 team, u32 shooterId) const {
  const f64 forward = attackDirectionZ(team, sidesSwapped_);
  // Default: the middle of the far goal line, in case no goal was built.
  Vec3 mouth{0.0, 0.0, forward * world_.halfLength()};
  f64 half = kWorldGoalMedium * 0.5;
  std::map<std::string, GoalGroup> goals;
  scanGoals(world_.scene, goals);
  for (const auto& entry : goals) {
    const GoalGroup& goal = entry.second;
    if (!goal.valid()) continue;
    // The one we are shooting AT is on their side of halfway.
    if (forward > 0.0 ? goal.z() <= 0.0 : goal.z() > 0.0) continue;
    mouth = Vec3{goal.x(), 0.0, goal.z()};
    // Through the line, not at it: a delivery aimed at the line parks the
    // ball ON the line — visibly inside the net, never counted as a goal.
    mouth.z += goal.z() > 0.0 ? kAiAimPastGoalLine : -kAiAimPastGoalLine;
    half = goal.width() * 0.5;
    break;
  }
  // Aim at a POST, not the middle. The keeper stands on the centre of its
  // line, so a side that always shoots down the middle is saved every
  // time — which is exactly why one team could never score. Each side
  // favours a different corner so the two are not mirror images.
  const SphereBody* ball = physics_.sphere(ballId_);
  const f64 side = ball != nullptr && ball->position.x > mouth.x ? 1.0 : -1.0;
  mouth.x += side * half * kAiGoalCorner;
  if (shooterId != 0U) {
    // A per-player aim signature: the same id aims at the same spot every
    // run (determinism is the contract), but no two players are mirror
    // images of each other. Without it a whole team shot at one binary
    // corner, and which compiler you built with decided the scoreline.
    const f64 hash = std::sin(static_cast<f64>(shooterId) * 12.9898) * 43758.5453;
    const f64 frac = hash - std::floor(hash);  // [0,1)
    // Vary BETWEEN half-corner and full corner on the chosen side: players
    // disagree about the exact spot, but nobody shoots into the keeper's
    // near-side wedge, which is what turned matches into scrambles.
    mouth.x += side * half * kAiGoalCorner * (0.6 * frac - 0.22);
  }
  return mouth;
}

const char* WorldEditor::aiActionName(AiAction action) {
  switch (action) {
    case AiAction::Shoot: return "shoot";
    case AiAction::Pass: return "pass";
    case AiAction::Carry: return "carry";
    case AiAction::None: break;
  }
  return "none";
}

// How easy the pass to `mateId` is to cut out. 1 = nobody within
// kAiPassLaneClear of the lane; 0 = an opponent is standing on it (or there is
// no lane at all). Distance is measured to the SEGMENT, not to its ends: a
// defender level with the carrier but in the way still blocks the ball.
f64 WorldEditor::aiPassLaneQuality(u32 mateId) const {
  const SphereBody* ball = physics_.sphere(ballId_);
  const CharacterBody* mate = physics_.characterById(mateId);
  if (ball == nullptr || mate == nullptr) return 0.0;
  // Test the segment the ball will actually travel, not a line from the
  // carrier's body which can be offset to either side of the ball.
  const Vec3 from{ball->position.x, 0.0, ball->position.z};
  const Vec3 predicted = aiPassTarget(mateId);
  const Vec3 to{predicted.x, 0.0, predicted.z};
  const Vec3 along{to.x - from.x, 0.0, to.z - from.z};
  const f64 length = along.length();
  if (length <= kMoveEpsilon) return 0.0;  // on top of each other: no lane
  f64 closest = kAiPassLaneClear;
  for (const u32 other : physics_.characterIds()) {
    const CharacterBody* rival = physics_.characterById(other);
    if (rival == nullptr || rival->team == mate->team) continue;
    const Vec3 offset{rival->position.x - from.x, 0.0, rival->position.z - from.z};
    f64 t = kimia::dot(offset, along) / (length * length);
    t = std::min(1.0, std::max(0.0, t));  // inside the lane only
    const Vec3 point{from.x + along.x * t, 0.0, from.z + along.z * t};
    const f64 gap = std::sqrt((rival->position.x - point.x) * (rival->position.x - point.x) +
                              (rival->position.z - point.z) * (rival->position.z - point.z));
    closest = std::min(closest, gap);
  }
  return std::min(1.0, closest / kAiPassLaneClear);
}

Vec3 WorldEditor::aiPassLeadTarget(u32 mateId, f64 seconds) const {
  const CharacterBody* mate = physics_.characterById(mateId);
  if (mate == nullptr) return Vec3{0.0, 0.0, 0.0};
  const f64 lead = std::max(0.0, seconds);
  const f64 boundX = std::max(0.0, world_.halfWidth() - world_.ball.radius);
  const f64 boundZ = std::max(0.0, world_.halfLength() - world_.ball.radius);
  return Vec3{std::min(boundX, std::max(-boundX, mate->position.x + mate->velocity.x * lead)),
              mate->position.y,
              std::min(boundZ, std::max(-boundZ, mate->position.z + mate->velocity.z * lead))};
}

Vec3 WorldEditor::aiPassTarget(u32 mateId) const {
  const CharacterBody* mate = physics_.characterById(mateId);
  const SphereBody* ball = physics_.sphere(ballId_);
  if (mate == nullptr || ball == nullptr) return Vec3{0.0, 0.0, 0.0};
  const f64 dx = mate->position.x - ball->position.x;
  const f64 dz = mate->position.z - ball->position.z;
  const f64 distance = std::sqrt(dx * dx + dz * dz);
  const f64 speed = std::min(kAiPassMaxSpeed, std::max(kAiPassMinSpeed, distance * kAiPassSpeedPerMeter));
  const u32 carrier = aiChaser(mate->team);
  const f64 actualSpeed = speed * world_.profile.aiSkill * characterAiPower(carrier);
  const f64 flight = actualSpeed > kMoveEpsilon ? distance / actualSpeed : 0.0;
  return aiPassLeadTarget(mateId, std::min(flight, kAiPassLeadMaxSeconds));
}

WorldEditor::AiDecision WorldEditor::aiDecision(u32 id) const {
  AiDecision decision;
  const CharacterBody* body = physics_.characterById(id);
  const SphereBody* ball = physics_.sphere(ballId_);
  if (body == nullptr || ball == nullptr || !aiActive()) return decision;
  // Only the player ON the ball makes this choice. Everyone else is holding
  // shape (see aiTargetFor), and inventing an action for them would put a lie
  // in the debug view.
  if (aiRole(id) != AiRole::Attack) return decision;
  const f64 ballDistance =
      std::sqrt((ball->position.x - body->position.x) * (ball->position.x - body->position.x) +
                (ball->position.z - body->position.z) * (ball->position.z - body->position.z));
  if (ballDistance >= world_.ball.radius + kAiTackleReach + kAiApproachOffset) return decision;
  // A player in the wider control radius may carry while closing, but cannot
  // pass or shoot until its foot is within the gameplay kick reach.
  const bool canStrike = ballDistance < world_.ball.radius + kWorldKickReach;
  const u32 team = body->team;
  const f64 skill = world_.profile.aiSkill * characterAiPower(id);
  const f64 forward = attackDirectionZ(team, sidesSwapped_);
  const bool neuralSide = aiMode_ == AiMode::Neural && neuralPolicyLoaded_ && !netMode() && !netPlay_ &&
                          (neuralTeam_ == 0U || neuralTeam_ == team);
  const Vec3 mouth = aiGoalMouth(team, id);

  // --- Shooting ---
  // The goal is worth the most, but only from range: a shot from the halfway
  // line is a pass to the other keeper. The keeper standing in the right place
  // takes the value down, which is what makes the AI look for the other corner.
  const f64 shotDistance = std::sqrt((mouth.x - ball->position.x) * (mouth.x - ball->position.x) +
                                     (mouth.z - ball->position.z) * (mouth.z - ball->position.z));
  if (canStrike && shotDistance <= kAiShootRange) {
    decision.shootScore = 1.0 - shotDistance / kAiShootRange * 0.6;
    const u32 keeper = aiKeeper(team == 1U ? 2U : 1U);
    const CharacterBody* goalie = physics_.characterById(keeper);
    if (goalie != nullptr) {
      const f64 keeperGap = std::sqrt((goalie->position.x - mouth.x) * (goalie->position.x - mouth.x) +
                                      (goalie->position.z - mouth.z) * (goalie->position.z - mouth.z));
      // A keeper sitting on the line where we are aiming takes a good part of
      // the value off the shot; one dragged out of position leaves it as good
      // as it was. The floor keeps a tap-in a shot even with the keeper home —
      // a striker two metres out shooting into the keeper is football, and
      // turning that into a square pass would look like the AI is scared.
      decision.shootScore *= 0.55 + 0.45 * std::min(1.0, keeperGap / kAiKeeperRange);
    }
  }

  // Pressure makes keeping the ball less attractive and can justify recycling
  // possession sideways or backwards, not just forcing it towards the goal.
  f64 nearestRival = kAiPressureRadius;
  for (const u32 other : physics_.characterIds()) {
    const CharacterBody* rival = physics_.characterById(other);
    if (rival == nullptr || rival->team == team) continue;
    const f64 dx = rival->position.x - ball->position.x;
    const f64 dz = rival->position.z - ball->position.z;
    nearestRival = std::min(nearestRival, std::sqrt(dx * dx + dz * dz));
  }
  const f64 pressure = 1.0 - nearestRival / kAiPressureRadius;

  // --- Passing ---
  // A team-mate is worth passing to when the ball would end up further up the
  // pitch, nobody is standing in the lane, and the team-mate is not himself
  // marked. Skill weights the lane: a weak side only plays the safe ball.
  u32 bestMate = 0U;
  Vec3 bestPassTarget{};
  f64 bestGain = 0.0, bestLane = 0.0, bestRoom = 0.0;
  for (const u32 other : physics_.characterIds()) {
    if (!canStrike) break;
    // Human-controlled team-mates are legitimate receivers too. Their input
    // controls their movement, not whether the team can pass to them.
    if (other == id) continue;
    const CharacterBody* mate = physics_.characterById(other);
    if (mate == nullptr || mate->team != team) continue;
    // The keeper remains a safety anchor, not an outfield receiver.
    if (other == aiKeeper(team)) continue;
    const Vec3 predicted = aiPassTarget(other);
    const f64 gain = (predicted.z - ball->position.z) * forward;
    const f64 dx = predicted.x - ball->position.x;
    const f64 dz = predicted.z - ball->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (distance < kAiReliefPassMinDistance || gain < -kAiReliefPassMaxBack) continue;
    // How much room the team-mate has: a pass into a crowd is a tackle waiting
    // to happen. Measured against the nearest opponent.
    f64 room = kAiPassLaneClear;
    for (const u32 rival : physics_.characterIds()) {
      const CharacterBody* opponent = physics_.characterById(rival);
      if (opponent == nullptr || opponent->team == team) continue;
      const f64 gap =
          std::sqrt((opponent->position.x - predicted.x) * (opponent->position.x - predicted.x) +
                    (opponent->position.z - predicted.z) * (opponent->position.z - predicted.z));
      room = std::min(room, gap);
    }
    const f64 freeSpace = std::min(1.0, room / kAiPassLaneClear);
    const f64 lane = aiPassLaneQuality(other);
    // Do not deliberately feed a visibly blocked lane or a marked receiver,
    // even when pressure makes a relief pass valuable.
    if (lane < kAiSafePassMinQuality || freeSpace < kAiSafePassMinQuality) continue;
    // The static lane can be open even when a defender is already running
    // across it. Restrict the short projection to the neural side; the code
    // opponent and network play retain their original behavior.
    if (neuralSide && neuralPredictivePass_ && skill > kMoveEpsilon) {
      const f64 currentDistance = std::hypot(mate->position.x - ball->position.x,
                                             mate->position.z - ball->position.z);
      const f64 speed = std::min(kAiPassMaxSpeed, std::max(kAiPassMinSpeed,
                                                          currentDistance * kAiPassSpeedPerMeter)) * skill;
      const f64 horizon = std::min(kAiPassLeadMaxSeconds, distance / speed);
      // Scale the segment as well as time when the flight is longer than the
      // prediction horizon: do not pretend the ball covers it in 0.5 seconds.
      const f64 fraction = std::min(1.0, speed * horizon / distance);
      const Vec3 projected{ball->position.x + dx * fraction, 0.0, ball->position.z + dz * fraction};
      bool threatened = false;
      for (const u32 rival : physics_.characterIds()) {
        const CharacterBody* opponent = physics_.characterById(rival);
        if (opponent == nullptr || opponent->team == team) continue;
        if (movingPassGap(ball->position, projected, opponent->position, opponent->velocity, horizon) <
            kAiSafePassMinQuality * kAiPassLaneClear) { threatened = true; break; }
      }
      if (threatened) continue;
    }
    const f64 laneWeight = kAiPassSkillWeight + (1.0 - kAiPassSkillWeight) * skill;
    const f64 safety = (1.0 - laneWeight + laneWeight * lane) * (0.5 + 0.5 * freeSpace);
    const f64 forwardValue = gain >= kAiPassMinGain
                                 ? std::min(1.0, gain / (world_.halfLength() * 0.5)) : 0.0;
    const f64 reliefValue = pressure * kAiReliefPassScore;
    const f64 score = safety * std::max(forwardValue, reliefValue);
    if (score > decision.passScore) {
      decision.passScore = score;
      bestMate = other;
      bestPassTarget = predicted;
      bestGain = gain;
      bestLane = lane;
      bestRoom = freeSpace;
    }
  }

  // --- Carry (the old dribble-at-goal) ---
  // Worth something, because standing still is worth nothing; but it is the
  // worst option when a shot or a real pass exists.
  decision.carryScore = kAiCarryScore * (1.0 - 0.45 * pressure);

  decision.action = AiAction::Carry;
  decision.target = mouth;
  decision.score = decision.carryScore;
  decision.runnerUp = 0.0;
  if (decision.passScore > decision.score) {
    decision.action = AiAction::Pass;
    decision.targetId = bestMate;
    decision.target = Vec3{bestPassTarget.x, 0.0, bestPassTarget.z};
    decision.score = decision.passScore;
    decision.runnerUp = std::max(decision.carryScore, decision.shootScore);
  } else {
    decision.runnerUp = decision.passScore;
  }
  if (decision.shootScore > decision.score) {
    decision.action = AiAction::Shoot;
    decision.target = mouth;
    decision.runnerUp = std::max(decision.score, decision.passScore);
    decision.score = decision.shootScore;
  }
  // Inputs are observable state and the code policy's candidate scores, not
  // source code. The same features are exported to the trainer and inference.
  const f64 fieldLength = std::max(1.0, world_.halfLength());
  const f64 fieldWidth = std::max(1.0, world_.halfWidth());
  decision.observation = {decision.shootScore, decision.passScore, decision.carryScore,
                          std::min(1.0, shotDistance / (2.0 * fieldLength)), pressure,
                          std::max(-1.0, std::min(1.0, bestGain / fieldLength)), bestLane, bestRoom,
                          std::max(-1.0, std::min(1.0, ball->position.x / fieldWidth)),
                          std::max(-1.0, std::min(1.0, ball->position.z * forward / fieldLength)),
                          std::min(1.0, std::hypot(ball->velocity.x, ball->velocity.z) / kAiPassMaxSpeed),
                          skill};
  decision.legal = {decision.shootScore > 0.0, bestMate != 0U, true};
  if (neuralSide) {
    decision.probabilities = neuralPolicy_.probabilities(decision.observation, decision.legal);
    usize best = 0U;
    for (usize i = 1U; i < NeuralPolicy::kOutputs; ++i)
      if (decision.probabilities[i] > decision.probabilities[best]) best = i;
    if (decision.probabilities[best] > 0.0) {
      decision.usedNeural = true;
      decision.action = best == 0U ? AiAction::Shoot : (best == 1U ? AiAction::Pass : AiAction::Carry);
      decision.targetId = best == 1U ? bestMate : 0U;
      decision.target = best == 1U ? Vec3{bestPassTarget.x, 0.0, bestPassTarget.z} : mouth;
      decision.score = decision.probabilities[best];
      decision.runnerUp = 0.0;
      for (usize i = 0; i < NeuralPolicy::kOutputs; ++i)
        if (i != best) decision.runnerUp = std::max(decision.runnerUp, decision.probabilities[i]);
    }
  }
  return decision;
}

WorldEditor::AiRole WorldEditor::aiRole(u32 id) const {
  if (!aiActive() || id == kPrimaryCharacter || netDriven_.count(id) > 0U) return AiRole::Idle;
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return AiRole::Idle;
  const u32 team = body->team;
  if (id == aiKeeper(team)) return AiRole::Keeper;
  if (id == aiChaser(team)) {
    const u32 ownerId = aiBallOwner();
    const CharacterBody* owner = physics_.characterById(ownerId);
    // When a human controls the ball, offer support rather than barging in.
    if (owner != nullptr && owner->team == team &&
        (ownerId == kPrimaryCharacter || netDriven_.count(ownerId) > 0U)) return AiRole::Support;
    return aiHasPossession(team) ? AiRole::Attack : AiRole::Defend;
  }
  return AiRole::Support;
}

// Push away from anyone standing too close. This is what stops two players
// occupying the same spot and deadlocking — the bug where a match froze
// with two opponents stacked on the ball.
Vec3 WorldEditor::aiSeparation(u32 id) const {
  const CharacterBody* self = physics_.characterById(id);
  if (self == nullptr) return Vec3{0.0, 0.0, 0.0};
  Vec3 push{0.0, 0.0, 0.0};
  for (const u32 other : physics_.characterIds()) {
    if (other == id) continue;
    const CharacterBody* body = physics_.characterById(other);
    if (body == nullptr) continue;
    const f64 dx = self->position.x - body->position.x;
    const f64 dz = self->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (distance >= kAiPersonalSpace) continue;
    if (distance < kMoveEpsilon) {
      // Exactly on top of each other: break the tie with the id so the two
      // of them pick opposite directions instead of both waiting.
      const f64 nudge = id % 2U == 0U ? 1.0 : -1.0;
      push.x += nudge;
      continue;
    }
    // The closer they are, the harder the shove.
    const f64 strength = (kAiPersonalSpace - distance) / kAiPersonalSpace;
    push.x += dx / distance * strength;
    push.z += dz / distance * strength;
  }
  return push;
}

WorldEditor::AiPositionDecision WorldEditor::aiSupportPositionDecision(u32 id, const Vec3& baseline) const {
  AiPositionDecision out;
  const CharacterBody* self = physics_.characterById(id);
  const SphereBody* ball = physics_.sphere(ballId_);
  if (self == nullptr || ball == nullptr || !std::isfinite(baseline.x) || !std::isfinite(baseline.z) ||
      aiMode_ != AiMode::Neural || !neuralPolicyLoaded_ ||
      !neuralPolicy_.hasPositionWeights() || netMode() || netPlay_ ||
      (neuralTeam_ != 0U && neuralTeam_ != self->team) || arenaMode() || !aiActive() ||
      id == kPrimaryCharacter || netDriven_.count(id) > 0U || aiRole(id) != AiRole::Support) return out;

  // Three small alternatives around the code formation, never an unbounded
  // movement command. Reject candidates outside the playable pitch or within
  // personal space of a teammate/ball. The existing separation and role
  // logic remains in charge of collision safety and formation.
  constexpr f64 shift = 1.2;
  const f64 width = std::max(1.0, world_.halfWidth());
  const f64 length = std::max(1.0, world_.halfLength());
  const f64 boundX = std::max(0.0, world_.halfWidth() - kPlayerMargin);
  const f64 forward = attackDirectionZ(self->team, sidesSwapped_);
  const f64 candidates[3] = {baseline.x - shift, baseline.x, baseline.x + shift};
  std::array<f64, 3> rivals{}, mates{};
  for (usize i = 0; i < 3U; ++i) {
    f64 rivalGap = 6.0, mateGap = 6.0;
    for (const u32 other : physics_.characterIds()) {
      if (other == id) continue;
      const CharacterBody* body = physics_.characterById(other);
      if (body == nullptr) continue;
      const f64 gap = std::hypot(body->position.x - candidates[i], body->position.z - baseline.z);
      if (body->team == self->team) mateGap = std::min(mateGap, gap);
      else rivalGap = std::min(rivalGap, gap);
    }
    rivals[i] = rivalGap / 6.0;
    mates[i] = mateGap / 6.0;
    const f64 ballGap = std::hypot(ball->position.x - candidates[i], ball->position.z - baseline.z);
    out.legal[i] = i == 1U || (std::abs(candidates[i]) <= boundX &&
                                mateGap >= kAiPersonalSpace && ballGap >= kAiPersonalSpace);
  }
  const auto clamp = [](f64 v) { return std::max(-1.0, std::min(1.0, v)); };
  const u32 opponent = self->team == 1U ? 2U : 1U;
  out.observation = {clamp(baseline.x / width), clamp(baseline.z * forward / length),
                     clamp(ball->position.x / width), clamp(ball->position.z * forward / length),
                     aiHasPossession(self->team) ? 1.0 : (aiHasPossession(opponent) ? -1.0 : 0.0),
                     clamp((self->position.x - baseline.x) / width),
                     rivals[0], rivals[1], rivals[2], mates[0], mates[1], mates[2]};
  out.probabilities = neuralPolicy_.positionProbabilities(out.observation, out.legal);
  // Exact ties prefer the unchanged formation. Invalid inference also falls
  // back to the original waypoint rather than inventing a decision.
  usize choice = 1U;
  if (out.probabilities[0] > out.probabilities[choice]) choice = 0U;
  if (out.probabilities[2] > out.probabilities[choice]) choice = 2U;
  if (out.probabilities[choice] > 0.0) {
    out.usedNeural = true;
    out.offsetX = candidates[choice] - baseline.x;
  }
  return out;
}

Vec3 WorldEditor::aiTargetFor(u32 id, AiPositionDecision* position) const {
  if (position != nullptr) *position = AiPositionDecision{};
  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr || id == kPrimaryCharacter) return Vec3{0.0, 0.0, 0.0};

  // --- Arena fighters (stage 30) ---
  // A shooter has no ball to chase and no net to mind, so the football
  // roles are meaningless here: a "keeper" standing on a goal line in a
  // firefight is just an easy target.
  if (arenaMode()) {
    // Rudimentary zone survival: run toward the centre when outside. This is
    // not pathfinding and can still be blocked by obstacles.
    if (outsideSafeZone(id)) return Vec3{0.0,body->position.y,0.0};
    // Short-range opportunistic search, not navigation: survival beats combat.
    // Do not deliberately chase a pickup outside the current safe circle.
    if (lootMode() && health(id)>0U) {
      const LootInventory inventory=lootInventory(id);
      const bool needKit=inventory.medkits==0U && static_cast<f64>(health(id))<=0.6*world_.profile.health;
      const bool needAmmo=ammo(id)==0U && inventory.reserve==0U;
      for (const LootKind desired : {LootKind::Medkit, LootKind::Ammo}) {
        if ((desired==LootKind::Medkit && !needKit) || (desired==LootKind::Ammo && !needAmmo)) continue;
        bool found=false;
        Vec3 best{};
        f64 bestDistance=12.0;
        const auto consider = [&](const Vec3& at) {
          if (std::abs(at.y-body->position.y)>1.5) return;
          if (safeZoneActive() && std::hypot(at.x,at.z)>safeZoneRadius()) return;
          const f64 distance=std::hypot(at.x-body->position.x,at.z-body->position.z);
          if (distance<bestDistance) {best=at;bestDistance=distance;found=true;}
        };
        for (const auto& item:lootPickups_) {
          if (!item.second.amount || item.second.kind!=desired) continue;
          const EntityData* entity=world_.scene.get(item.first);
          if (entity) consider(entity->transform.position);
        }
        if (lootDropsMode()) for (const auto& item:arenaLootDrops_) {
          const auto& contents=item.second.contents;
          if ((desired==LootKind::Ammo && contents.reserve) || (desired==LootKind::Medkit && contents.medkits))
            consider(item.second.position);
        }
        if (found) return Vec3{best.x,body->position.y,best.z};
      }
    }
    const f64 boundX = world_.halfWidth() - kPlayerMargin;
    const f64 boundZ = world_.halfLength() - kPlayerMargin;
    // Close to the nearest standing enemy, but stop at a fighting distance
    // rather than walking into their muzzle.
    u32 target = 0U;
    f64 bestDistance = 0.0;
    for (const u32 other : physics_.characterIds()) {
      const CharacterBody* enemy = physics_.characterById(other);
      if (enemy == nullptr || enemy->team == body->team) continue;
      const auto hp = arenaHealth_.find(other);
      if (hp != arenaHealth_.end() && hp->second == 0U) continue;  // ignore the downed
      const f64 dx = enemy->position.x - body->position.x;
      const f64 dz = enemy->position.z - body->position.z;
      const f64 distance = std::sqrt(dx * dx + dz * dz);
      if (target == 0U || distance < bestDistance) {
        target = other;
        bestDistance = distance;
      }
    }
    if (target == 0U) return body->position;  // nobody left standing: hold
    const CharacterBody* enemy = physics_.characterById(target);
    if (enemy == nullptr) return body->position;
    // Hold at engagement range: close enough to shoot, far enough that a
    // firefight is not decided by who bumped into whom.
    const f64 dx = enemy->position.x - body->position.x;
    const f64 dz = enemy->position.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    if (distance < kMoveEpsilon) return body->position;
    const f64 want = distance - kArenaEngageRange;
    // Fan out sideways so a squad does not advance in single file.
    const f64 lane = (static_cast<f64>(id % 3U) - 1.0) * kArenaSpreadOut;
    return Vec3{
        std::min(boundX, std::max(-boundX, body->position.x + dx / distance * want - dz / distance * lane)),
        body->position.y,
        std::min(boundZ, std::max(-boundZ, body->position.z + dz / distance * want + dx / distance * lane))};
  }

  const SphereBody* ball = physics_.sphere(ballId_);
  if (ball == nullptr) return body->position;
  const u32 team = body->team;
  const f64 forward = attackDirectionZ(team, sidesSwapped_);
  const f64 ownGoalZ = -forward * world_.halfLength();

  // --- Keeper: read the shot, hold the real mouth ---
  if (id == aiKeeper(team)) {
    // Two old leaks, both measured in conceded goals. First, the lateral clamp
    // was kWorldGoalLarge: on a pitch whose nets are narrower the keeper
    // shuffled OUTSIDE their own posts and left the middle empty. The clamp is
    // now the mouth this scene actually has, minus a body radius.
    // aiGoalMouth(team) is an attacking corner at the OTHER end. A keeper
    // must guard the centre and width of its own goal, including asymmetric
    // pitches where the two goals have different positions or sizes.
    Vec3 ownMouth{0.0, 0.0, ownGoalZ};
    f64 halfWidth = kWorldGoalMedium * 0.5;
    std::map<std::string, GoalGroup> goals;
    scanGoals(world_.scene, goals);
    for (const auto& entry : goals) {
      const GoalGroup& goal = entry.second;
      if (!goal.valid()) continue;
      if (forward > 0.0 ? goal.z() >= 0.0 : goal.z() <= 0.0) continue;
      ownMouth = Vec3{goal.x(), 0.0, goal.z()};
      halfWidth = goal.width() * 0.5;
      break;
    }
    const f64 postLimit = std::max(0.2, halfWidth - 0.25);
    // Second, the keeper watched where the ball IS. A ball travelling at 9 m/s
    // is already past that spot when the keeper arrives, so the keeper read
    // the flight instead: where will the ball cross the keeper's line within
    // the next kAiKeeperPredict seconds? A capped linear read, not prophecy —
    // and deterministic, like everything else here.
    const f64 ballDepth = std::abs(ball->position.z - ownMouth.z);
    const f64 comeOut = ballDepth < kAiKeeperRange * 2.0 ? kAiKeeperRange : kAiKeeperRange * 0.35;
    const f64 keeperZ = ownMouth.z + forward * comeOut;
    f64 x = ball->position.x;
    const bool coming = ball->velocity.z * forward < -kMoveEpsilon;
    if (coming) {
      const f64 arrival = (keeperZ - ball->position.z) / ball->velocity.z;
      if (arrival > 0.0) x = ball->position.x + ball->velocity.x * std::min(kAiKeeperPredict, arrival);
    }
    x = std::min(ownMouth.x + postLimit, std::max(ownMouth.x - postLimit, x));
    return Vec3{x, body->position.y, keeperZ};
  }

  const f64 boundX = world_.halfWidth() - kPlayerMargin;
  const f64 limit = world_.halfLength() - kPlayerMargin;

  // --- The player on the ball ---
  if (id == aiChaser(team) && aiRole(id) != AiRole::Support) {
    const f64 toBallX = ball->position.x - body->position.x;
    const f64 toBallZ = ball->position.z - body->position.z;
    const f64 range = std::sqrt(toBallX * toBallX + toBallZ * toBallZ);

    // ATTACK: already on the ball, so carry it at their goal rather than
    // standing over it. This is the difference between a game and a scrum:
    // somebody has to actually take the ball somewhere.
    if (range < world_.ball.radius + kAiTackleReach + kAiApproachOffset) {
      // Run AT the goal. This used to stop short: the "trapped ball" rule
      // counted the END wall as trouble, but that is exactly where the net
      // is, so the attacker turned back every time it got close and the
      // score stayed 0-0 forever.
      //
      // Only the SIDE walls trap a ball. A ball in the corner gets taken
      // back infield; a ball near the goal line gets put in the net.
      const f64 wallX = world_.halfWidth() - world_.ball.radius;
      if (std::abs(ball->position.x) > wallX - kAiWallEscape) {
        return Vec3{0.0, body->position.y, ball->position.z};
      }
      const Vec3 mouth = aiGoalMouth(team);
      // Run THROUGH the ball toward the goal, not at the goal directly.
      // Heading straight for the net meant the player could end up on the
      // wrong side of the ball and drag it backwards, which made it
      // judder on the spot instead of advancing.
      const f64 toGoalX = mouth.x - ball->position.x;
      const f64 toGoalZ = mouth.z - ball->position.z;
      const f64 toGoal = std::sqrt(toGoalX * toGoalX + toGoalZ * toGoalZ);
      if (toGoal < kMoveEpsilon) return Vec3{mouth.x, body->position.y, mouth.z};
      // A point a stride beyond the ball, on the line from ball to goal.
      const f64 stepX = ball->position.x + toGoalX / toGoal * kAiGoalAim;
      const f64 stepZ = ball->position.z + toGoalZ / toGoal * kAiGoalAim;
      return Vec3{std::min(boundX, std::max(-boundX, stepX)), body->position.y,
                  std::min(limit, std::max(-limit, stepZ))};
    }

    // DEFEND / close down: approach the ball from our OWN goal side, not
    // its centre. Two chasers aiming at the exact same point met head on
    // and both stopped; arriving from behind it means they end up facing
    // the right way and the ball squirts free instead of jamming.
    return Vec3{ball->position.x, body->position.y,
                std::min(limit, std::max(-limit, ball->position.z - forward * kAiApproachOffset))};
  }

  // Each supporting player gets its OWN slot. The old code used id % 3, so on a
  // five-a-side team ids 7 and 10 were handed the identical spot and piled
  // up on each other. Numbering within the team fixes that.
  u32 slot = 0U;
  u32 mates = 0U;
  for (const u32 other : physics_.characterIds()) {
    if (other == kPrimaryCharacter) continue;
    const CharacterBody* mate = physics_.characterById(other);
    if (mate == nullptr || mate->team != team) continue;
    if (other == aiKeeper(team)) continue;
    if (other == aiChaser(team) && aiRole(other) != AiRole::Support) continue;
    if (other == id) slot = mates;
    ++mates;
  }
  if (mates == 0U) mates = 1U;
  // Spread the supporting players evenly across the width instead of
  // stacking them: (slot + 1) / (mates + 1) maps to the whole pitch.
  const f64 t = static_cast<f64>(slot + 1U) / static_cast<f64>(mates + 1U);
  f64 lane = -boundX + 2.0 * boundX * t;
  // Keep out of the ball carrier's way. A lane that happens to run through
  // the ball turns the support player into a second attacker and they end
  // up jostling over it, which is the pile-up all over again.
  if (std::abs(lane - ball->position.x) < kAiPersonalSpace) {
    lane += lane < ball->position.x ? -kAiPersonalSpace : kAiPersonalSpace;
  }

  // With the ball, push UP in support so there is an option ahead; without
  // it, drop goal-side and defend. A team that only ever sits behind the
  // ball never attacks.
  f64 supportZ = 0.0;
  const u32 opponents = team == 1U ? 2U : 1U;
  if (aiHasPossession(team)) {
    supportZ = ball->position.z + forward * kAiSupportGap * 0.5;
  } else if (aiHasPossession(opponents)) {
    // The other side has it: hold a LINE between our own goal and the ball
    // instead of an attacking shape around a ball we do not have. Depth is a
    // fraction of the way from goal to ball, and the lane leans ball-side so
    // the line actually covers the side the danger is on. Without this a
    // counter-attack ran at a defence scattered across the halfway line.
    const f64 depth = std::abs(ball->position.z - ownGoalZ);
    supportZ = ownGoalZ + forward * (depth * kAiDefendLineFraction + kAiSupportGap * 0.5);
    lane = lane * 0.5 + ball->position.x * 0.5;
  } else {
    supportZ = ball->position.z - forward * kAiSupportGap;
  }

  // The shape's share of the depth (stage 38.1), and the default is 0: with
  // nothing asked for, this is the old support maths, line for line. A profile
  // that authors `slot` lines may ask for a share, and the authored depth is
  // then blended into the ball-relative line above; the lane stays the fair even
  // spread it always was. Why the default is 0 is measured, next to the rest of
  // the shape's story: WorldTuning.h and Documentation/StreetIran.md §7.7.
  const SquadSlot* home = squadSlotFor(id);
  if (home != nullptr) {
    const f64 hold = world_.profile.shapeHold;
    const f64 homeZ = ownGoalZ + forward * (0.5 * (home->depth + 1.0)) * (2.0 * limit);
    supportZ = homeZ * hold + supportZ * (1.0 - hold);
  }
  Vec3 target{std::min(boundX, std::max(-boundX, lane)), body->position.y,
              std::min(limit, std::max(-limit, supportZ))};
  const AiPositionDecision adjustment = aiSupportPositionDecision(id, target);
  target.x += adjustment.offsetX;
  if (position != nullptr) *position = adjustment;
  return target;
}

void WorldEditor::updateAi(f64 seconds) {
  if (!aiActive() || seconds <= 0.0) return;
  SphereBody* ball = physics_.sphere(ballId_);
  const f64 boundX = world_.halfWidth() - kPlayerMargin;
  const f64 boundZ = world_.halfLength() - kPlayerMargin;

  for (auto& cooldown : aiTouchCooldown_) {
    if (cooldown.second > 0.0) cooldown.second = std::max(0.0, cooldown.second - seconds);
  }

  for (const u32 id : physics_.characterIds()) {
    if (id == kPrimaryCharacter) continue;  // the human drives themself
    if (eliminationMode() && downed(id)) continue;
    // ...and so do the networked match's other humans, this tick. A seat the
    // ledger handed to the AI is NOT in netDriven_ and keeps its computer
    // brain — that is the takeover, happening right here.
    if (netDriven_.count(id) > 0U) continue;
    CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    const f64 skill = world_.profile.aiSkill * characterAiPower(id);
    const f64 speed = world_.player.speed * kAiMaxSpeedFactor * skill;
    // A keeper reading a shot on target dives: a shot crosses the line in a
    // third of a second, so the shuffle that is enough to hold a mouth is not
    // enough to reach a corner. The dive is the same read the waypoint uses,
    // just with legs - deterministic, like the rest of the AI.
    f64 mySpeed = speed;
    bool diving = false;
    if (ball != nullptr && id == aiKeeper(body->team)) {
      const f64 fwd = attackDirectionZ(body->team, sidesSwapped_);
      const f64 ownZ = -fwd * world_.halfLength();
      const bool coming = ball->velocity.z * fwd < 0.0;
      if (coming && std::abs(ball->position.z - ownZ) < kAiKeeperRange * 2.5 &&
          std::abs(ball->velocity.z) > 4.0) {
        mySpeed = speed * kAiKeeperDiveFactor;
        diving = true;
      }
    }
    const Vec3 target = aiTargetFor(id);
    const f64 dx = target.x - body->position.x;
    const f64 dz = target.z - body->position.z;
    const f64 distance = std::sqrt(dx * dx + dz * dz);
    Vec3 wanted{0.0, 0.0, 0.0};
    // Do not jitter on the spot once they have arrived.
    if (distance > kMoveEpsilon) {
      // Ease off over the last stride so they settle instead of overshooting.
      const f64 pace = std::min(mySpeed, distance / std::max(seconds, 1e-4));
      wanted = Vec3{dx / distance * pace, 0.0, dz / distance * pace};
    }

    // --- Personal space ---
    // Steer away from anyone crowding this player. Without it two of them
    // walk into each other, each keeps pressing forward, and neither ever
    // moves again.
    const Vec3 apart = aiSeparation(id);
    wanted.x += apart.x * mySpeed * kAiSeparationForce;
    wanted.z += apart.z * mySpeed * kAiSeparationForce;

    // --- Getting unjammed ---
    // Wanting to move but going nowhere means something is in the way.
    // After kAiStuckTime of that, sidestep for a moment to walk around it.
    const bool tryingToMove = distance > kAiStuckDistance;
    const Vec3 previous = aiLastPos_.count(id) > 0U ? aiLastPos_[id] : body->position;
    const f64 travelled = std::sqrt(std::pow(body->position.x - previous.x, 2.0) +
                                    std::pow(body->position.z - previous.z, 2.0));
    f64& stuckFor = aiStuckFor_[id];
    f64& unstickFor = aiUnstickFor_[id];
    // Moving slower than a crawl while trying to run = something is in the way.
    if (tryingToMove && travelled < kAiStuckDistance * seconds) {
      stuckFor += seconds;
    } else {
      stuckFor = 0.0;
    }
    if (stuckFor > kAiStuckTime) {
      unstickFor = kAiUnstickTime;
      stuckFor = 0.0;
    }
    if (unstickFor > 0.0) {
      unstickFor -= seconds;
      // Strafe across the blocked direction. Odd and even ids go opposite
      // ways, so two players jammed together never pick the same escape.
      const f64 side = id % 2U == 0U ? 1.0 : -1.0;
      const f64 length = std::sqrt(wanted.x * wanted.x + wanted.z * wanted.z);
      if (length > kMoveEpsilon) {
        // Take a copy first: rotating in place would feed the already
        // updated x back into z and bend the sidestep off course.
        const f64 wx = wanted.x;
        const f64 wz = wanted.z;
        wanted.x += -wz / length * mySpeed * side;
        wanted.z += wx / length * mySpeed * side;
      } else {
        wanted.x += mySpeed * side;
      }
    }
    aiLastPos_[id] = body->position;

    // Never ask for more than a run: the pushes above can stack up.
    const f64 wantedSpeed = std::sqrt(wanted.x * wanted.x + wanted.z * wanted.z);
    if (wantedSpeed > mySpeed) {
      wanted.x = wanted.x / wantedSpeed * mySpeed;
      wanted.z = wanted.z / wantedSpeed * mySpeed;
    }
    physics_.moveCharacter(id, seconds, wanted);
    // Keep them on the pitch, like the human.
    body->position.x = std::min(boundX, std::max(-boundX, body->position.x));
    body->position.z = std::min(boundZ, std::max(-boundZ, body->position.z));

    // --- The save ---
    // A keeper who gets within reach of the ball CATCHES it and clears it up
    // the near side, once per touch. Before this the keeper was scenery: the
    // ball bounced off their body and trickled in, which is how a five-a-side
    // ended 0-17. The clear is aimed infield-and-wide on purpose — a save that
    // drops the ball at the opponent's feet is not a save.
    if (ball != nullptr && aiRole(id) == AiRole::Keeper && aiTouchCooldown_[id] <= 0.0) {
      const f64 saveDx = ball->position.x - body->position.x;
      const f64 saveDz = ball->position.z - body->position.z;
      const f64 forwardK = attackDirectionZ(body->team, sidesSwapped_);
      const f64 ownZ = -forwardK * world_.halfLength();
      const bool inOwnBox = std::abs(ball->position.z - ownZ) < kAiKeeperRange * 2.5;
      // A dive stretches the body: a keeper flat out reaches further than
      // one standing, so the catch radius grows with the dive.
      const f64 saveReach = world_.ball.radius + kAiTackleReach + (diving ? kAiKeeperDiveReach : 0.0);
      if (inOwnBox && std::sqrt(saveDx * saveDx + saveDz * saveDz) < saveReach) {
        const f64 side = ball->position.x >= 0.0 ? 1.0 : -1.0;
        const f64 clearLength = std::sqrt(1.0 + 0.5 * 0.5);
        recordBallTouch(BallTouchKind::AiSave, id);
        ball->velocity.x = side * 0.5 / clearLength * kAiKeeperClearSpeed;
        ball->velocity.z = forwardK * 1.0 / clearLength * kAiKeeperClearSpeed;
        events_.push_back(GameEvent::Save);
        queueCharacterAction(id, "save");
        aiTouchCooldown_[id] = kAiTouchCooldown;
      }
    }

    // --- Carrying the ball ---
    // The player on the ball nudges it toward where it is running. Without
    // this an "attacking" player just stands over a stationary ball.
    if (ball != nullptr && aiRole(id) == AiRole::Attack) {
      const f64 ballDx = ball->position.x - body->position.x;
      const f64 ballDz = ball->position.z - body->position.z;
      if (std::sqrt(ballDx * ballDx + ballDz * ballDz) <
          world_.ball.radius + kAiTackleReach + kAiApproachOffset) {
        // A pass or shot is one physical touch as well as one event. Without
        // this the carrier immediately overwrites the pass with a new choice
        // (often a dribble), before the ball can reach the receiver.
        if (aiTouchCooldown_[id] > 0.0) continue;
        // Push it at the NET. Pushing it toward the player's own waypoint
        // sent it sideways or backwards, because that waypoint is a spot
        // beside the ball rather than somewhere to take it.
        // A ball already ON the attacking end line with no net behind it has
        // nowhere to go: aiGoalMouth falls back to a spot on the goal line when
        // the scene has no goal, and a carrier pushing the ball at that spot
        // drives it into the end boards and holds it there — the boards hand it
        // back, the carrier pushes again, and the ball never moves again for the
        // rest of the match. From the line the only place the ball can go is
        // infield, so that is where the carrier plays it. Everywhere else the
        // ball is pushed at the net exactly as before, net or no net: a pitch
        // without nets is still a pitch, and the side still plays up it.
        const f64 forward = attackDirectionZ(body->team, sidesSwapped_);
        const f64 endWall = world_.halfLength() - world_.ball.radius;
        const bool atAttackingLine = forward > 0.0 ? ball->position.z > endWall - kAiWallEscape
                                                   : ball->position.z < -(endWall - kAiWallEscape);
        // What to do with the ball is a DECISION, scored, not a chain of ifs:
        // shoot, pass to a team-mate, or carry it yourself (stage 37). The
        // scores are in aiDecision() and the editor can print them.
        const AiDecision choice = aiDecision(id);
        Vec3 aimXZ = choice.target; // use the same player-specific aim that was scored
        f64 push = kAiDribblePush;  // how hard
        if (choice.action == AiAction::Shoot) {
          push = kAiShootSpeed;
        } else if (choice.action == AiAction::Pass) {
          const CharacterBody* mate = physics_.characterById(choice.targetId);
          const f64 passDistance =
              mate != nullptr
                  ? std::sqrt((mate->position.x - ball->position.x) * (mate->position.x - ball->position.x) +
                              (mate->position.z - ball->position.z) * (mate->position.z - ball->position.z))
                  : 0.0;
          // Lead the runner: aim where the team-mate WILL be when the ball
          // arrives, not where they are now — a pass to a walking player's feet
          // is a pass to where the ball was.
          const f64 passSpeed =
              std::min(kAiPassMaxSpeed, std::max(kAiPassMinSpeed, passDistance * kAiPassSpeedPerMeter));
          // choice.target is the predicted endpoint whose lane and space
          // were scored above, not a second, potentially different estimate.
          push = passSpeed;
        }
        // The end-wall trap still wins over everything: from the line with no
        // net behind it the only way out is infield.
        const bool stuck = atAttackingLine && !goalAtEnd(forward > 0.0);
        const f64 towardX = stuck ? -ball->position.x : aimXZ.x - ball->position.x;
        const f64 towardZ = stuck ? -ball->position.z : aimXZ.z - ball->position.z;
        const f64 towardLength = std::sqrt(towardX * towardX + towardZ * towardZ);
        if (towardLength > kMoveEpsilon) {
          const BallTouchKind kind = stuck ? BallTouchKind::AiClearance :
              (choice.action == AiAction::Pass ?
                   (aiTouchCooldown_[id] <= 0.0 ? BallTouchKind::AiPass : BallTouchKind::AiPassPush) :
               (choice.action == AiAction::Shoot ? BallTouchKind::AiShot : BallTouchKind::AiCarry));
          recordBallTouch(kind, id, (kind == BallTouchKind::AiPass || kind == BallTouchKind::AiPassPush)
                                        ? choice.targetId : 0U);
          ball->velocity.x = towardX / towardLength * push * skill;
          ball->velocity.z = towardZ / towardLength * push * skill;
          // A pass is a real event: the animation, the audio and a rule can
          // all hang off it, exactly like a shot. One event per TOUCH, though —
          // the push above repeats every frame the player stays on the ball,
          // and six hundred "passes" a minute is not a match.
          if (aiTouchCooldown_[id] <= 0.0) {
            if (choice.action == AiAction::Shoot) {
              events_.push_back(GameEvent::Kick);
              queueCharacterAction(id, "shoot");
              aiTouchCooldown_[id] = kAiTouchCooldown;
            } else if (choice.action == AiAction::Pass && !stuck) {
              events_.push_back(GameEvent::Pass);
              if (aiPassTraceEnabled_) {
                constexpr usize maxTraces = 4096U;
                if (aiPassTraces_.size() < maxTraces) {
                  aiPassTraces_.push_back(AiPassTrace{id, choice.targetId, body->team, ball->position,
                                                       choice.target, choice.usedNeural});
                } else if (aiPassTraceDropped_ < std::numeric_limits<u32>::max()) {
                  ++aiPassTraceDropped_;
                }
              }
              queueCharacterAction(id, "pass");
              aiTouchCooldown_[id] = kAiTouchCooldown;
            }
          }
        }
      }
    }

    // --- Tackling ---
    // An opponent who reaches the ball knocks it away toward their own
    // attacking end. This is what makes a trick risky: start showing off
    // in front of a defender and they will take it off you.
    //
    // Only a DEFENDER tackles. This used to fire for the attacker too, so
    // the side in possession booted its own ball goal-ward every frame —
    // straight into the end wall, where it stuck and the match froze.
    //
    // BOTH sides tackle. This was once limited to team 2, back when team 2
    // meant "the human's opponents" — but the player's own side is run by
    // the computer too, so that quietly made every match one-way: team 1
    // could hold the ball all game and never be able to win it back or
    // clear it, and finished 0-22.
    if (ball == nullptr) continue;
    if (aiRole(id) != AiRole::Defend || aiTouchCooldown_[id] > 0.0) continue;
    const f64 ballDx = ball->position.x - body->position.x;
    const f64 ballDz = ball->position.z - body->position.z;
    if (std::sqrt(ballDx * ballDx + ballDz * ballDz) > world_.ball.radius + kAiTackleReach) continue;
    // A tackle CLEARS the ball away from the tackler, it does not fire it
    // up the pitch. Sending it toward the tackler's attacking end meant
    // every challenge nudged the ball the same way; with one side holding
    // an extra body, that bias piled up until the ball spent 92% of the
    // match in one half and only one team could ever score.
    recordBallTouch(BallTouchKind::AiTackle, id);
    const f64 awayLength = std::sqrt(ballDx * ballDx + ballDz * ballDz);
    if (awayLength > kMoveEpsilon) {
      // Clear it away, but bend the clearance back INFIELD — on BOTH axes.
      //
      // The x term is the old fix for a defender on the touchline hammering the
      // ball straight out for a throw-in every time, which on a narrow pitch
      // stopped play almost continuously. The z term is the same bug at the
      // other pair of walls, and it was worse than a throw-in: a defender who
      // gets behind a ball near the end line clears it INTO the boards at full
      // power, the boards hold it, and the same touch repeats every frame
      // forever — the ball never moves again and the match freezes on the spot.
      // Nobody can push a ball off the end line either, because that needs a
      // player between the ball and the boards and the pitch ends first.
      const f64 infield = -ball->position.x / std::max(world_.halfWidth(), 1e-6);
      // The z bend is only where it is needed — within a wall's reach of the
      // boards. A bend applied across the whole pitch is not a wall fix, it is
      // a bias: it pulls every clearance toward the centre spot, one half stops
      // being played in, and the match goes one-way again (the test that guards
      // the tackle's fairness caught exactly that).
      const f64 endGap = (world_.halfLength() - kAiWallEscape) - std::abs(ball->position.z);
      const f64 upfield =
          endGap >= 0.0 ? 0.0 : -std::copysign(std::min(-endGap / kAiWallEscape, 1.0), ball->position.z);
      f64 outX = ballDx / awayLength + infield;
      f64 outZ = ballDz / awayLength + upfield;
      const f64 outLength = std::sqrt(outX * outX + outZ * outZ);
      if (outLength > kMoveEpsilon) {
        outX /= outLength;
        outZ /= outLength;
      }
      ball->velocity.x = outX * kAiTacklePush * skill;
      ball->velocity.z = outZ * kAiTacklePush * skill;
    } else {
      // Dead on top of it: clear it toward the tackler's own attacking end —
      // unless the ball is ALREADY there. A clearance aimed at the end the ball
      // is sitting against is a clearance into the boards, and the boards hand
      // it straight back to the same foot, which repeats every frame: that is
      // the freeze this whole block has been chasing. From up against the end
      // line the only way out is infield, so that is what this does.
      const f64 toward = attackDirectionZ(body->team, sidesSwapped_);
      const f64 endWall = world_.halfLength() - world_.ball.radius;
      const bool onTheLine = std::abs(ball->position.z) > endWall - kAiWallEscape;
      ball->velocity.z = (onTheLine ? -toward : toward) * kAiTacklePush * skill;
    }
    // A challenge is one physical touch and one event, not a repeated
    // impulse on every frame while the defender remains in reach.
    if (aiTouchCooldown_[id] <= 0.0) {
      // One physical impulse per touch event, not one per simulation frame.
      for (const u32 victim : physics_.characterIds()) {
        const CharacterBody* other = physics_.characterById(victim);
        if (other != nullptr && other->team != body->team &&
            (other->position - ball->position).length() < world_.ball.radius + kAiTackleReach) {
          challengeCharacter(id, victim);
          break;
        }
      }
      events_.push_back(GameEvent::Tackle);
      queueCharacterAction(id, "tackle");
      aiTouchCooldown_[id] = kAiTouchCooldown;
    }
  }
}

}  // namespace kimia
