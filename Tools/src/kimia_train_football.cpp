// Offline football policy training. The world simulation provides both the
// code teacher and the later, paired code-vs-network fitness evaluation.
// No weights are updated during a live game or in network lockstep.
#include "FootballPassOutcomes.h"

#include <kimia/NeuralPolicy.h>
#include <kimia/World.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace kimia;

struct Options {
  std::string world;
  std::string assets = ".";
  std::string output;
  std::string evaluateModel;
  std::string positionBase;
  int seeds = 1;
  bool passOutcomes = false;
  bool predictivePass = false;
  u32 seed = 1U;
  int seconds = 30;
  int episodes = 4;
  int epochs = 8;
  int generations = 2;
  int candidates = 3;
};

struct Random {
  u32 state;
  explicit Random(u32 seed) : state(seed != 0U ? seed : 0x6d2b79f5U) {}
  u32 next() { state ^= state << 13U; state ^= state >> 17U; state ^= state << 5U; return state; }
  f64 unit() { return static_cast<f64>(next() >> 8U) / 16777216.0; }
  f64 signedUnit() { return unit() * 2.0 - 1.0; }
};

struct Sample {
  NeuralPolicy::Inputs input{};
  NeuralPolicy::Legal legal{};
  usize label = 0U;
};

bool number(const char* value, u32 limit, u32& result) {
  if (value == nullptr || *value == '\0') return false;
  for (const char* p = value; *p != '\0'; ++p) if (*p < '0' || *p > '9') return false;
  char* end = nullptr;
  const unsigned long long parsed = std::strtoull(value, &end, 10);
  if (end == value || *end != '\0' || parsed > static_cast<unsigned long long>(limit)) return false;
  result = static_cast<u32>(parsed);
  return true;
}

bool parse(int argc, char** argv, Options& out) {
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      std::printf("Usage: kimia_train_football --world FILE --assets DIR --out FILE "
                  "[--seed N] [--seconds 1..180] [--episodes 1..100] [--epochs 1..100] "
                  "[--generations 0..100] [--candidates 1..100]\n"
                  "       kimia_train_football --world FILE --assets DIR --evaluate MODEL "
                  "[--seed N] [--seeds 1..100] [--seconds 1..180] [--pass-outcomes] [--predictive-pass]\n"
                  "       kimia_train_football --world FILE --assets DIR --position-base MODEL --out FILE "
                  "[--seed N] [--seconds 1..180] [--generations 0..100] [--candidates 1..100]\n");
      std::exit(0);
    }
    if (arg == "--pass-outcomes") { out.passOutcomes = true; continue; }
    if (arg == "--predictive-pass") { out.predictivePass = true; continue; }
    if (i + 1 >= argc) return false;
    const char* value = argv[++i];
    if (arg == "--world") out.world = value;
    else if (arg == "--assets") out.assets = value;
    else if (arg == "--out") out.output = value;
    else if (arg == "--evaluate") out.evaluateModel = value;
    else if (arg == "--position-base") out.positionBase = value;
    else {
      u32 n = 0U;
      if (!number(value, arg == "--seed" ? std::numeric_limits<u32>::max() : 10000U, n)) return false;
      if (arg == "--seed") out.seed = n;
      else if (arg == "--seeds" && n >= 1U && n <= 100U) out.seeds = static_cast<int>(n);
      else if (arg == "--seconds" && n >= 1U && n <= 180U) out.seconds = static_cast<int>(n);
      else if (arg == "--episodes" && n >= 1U && n <= 100U) out.episodes = static_cast<int>(n);
      else if (arg == "--epochs" && n >= 1U && n <= 100U) out.epochs = static_cast<int>(n);
      else if (arg == "--generations" && n <= 100U) out.generations = static_cast<int>(n);
      else if (arg == "--candidates" && n >= 1U && n <= 100U) out.candidates = static_cast<int>(n);
      else return false;
    }
  }
  return !out.world.empty() && !out.assets.empty() &&
         (out.output.empty() != out.evaluateModel.empty()) &&
         (out.evaluateModel.empty() || out.positionBase.empty()) &&
         ((!out.passOutcomes && !out.predictivePass) || !out.evaluateModel.empty());
}

bool setup(WorldEditor& editor, const Options& opt, u32 seed, std::string& error) {
  editor.setImportDirectory(opt.assets);
  if (!editor.startPublished(opt.world, error)) return false;
  if (!editor.aiActive() || editor.goalCount() < 2U) {
    error = "training requires an active football match with two goals and AI";
    return false;
  }
  editor.randomizeCharacterAiPower(seed);
  // Reproducible small kickoff changes, not a source-code or human annotation.
  const f64 offset = static_cast<f64>(static_cast<int>(seed % 5U) - 2) * 0.18;
  editor.setBallPosition(Vec3{offset, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  editor.drainEvents();
  return true;
}

bool collect(const Options& opt, std::vector<Sample>& samples, std::string& error) {
  for (int episode = 0; episode < opt.episodes; ++episode) {
    WorldEditor editor;
    if (!setup(editor, opt, opt.seed + static_cast<u32>(episode), error)) return false;
    for (int frame = 0; frame < opt.seconds * 60 && !editor.matchOver(); ++frame) {
      editor.update(1.0 / 60.0);
      editor.drainEvents();
      if (frame % 8 != 0) continue;
      for (u32 team = 1U; team <= 2U; ++team) {
        const auto choice = editor.aiDecision(editor.aiChaser(team));
        if (choice.action == WorldEditor::AiAction::None) continue;
        // A forced carry has only one legal action and zero learning signal;
        // counting it as a sample would make reported loss look misleadingly low.
        const usize legalCount = static_cast<usize>(choice.legal[0]) + static_cast<usize>(choice.legal[1]) +
                                 static_cast<usize>(choice.legal[2]);
        if (legalCount < 2U) continue;
        const usize label = choice.action == WorldEditor::AiAction::Shoot ? 0U
                            : choice.action == WorldEditor::AiAction::Pass ? 1U : 2U;
        if (choice.legal[label]) samples.push_back(Sample{choice.observation, choice.legal, label});
      }
    }
    std::printf("teacher episode %d/%d: %zu samples\n", episode + 1, opt.episodes, samples.size());
    std::fflush(stdout);
  }
  if (samples.empty()) { error = "no legal training decisions observed"; return false; }
  return true;
}

f64 loss(const NeuralPolicy& policy, const std::vector<Sample>& samples) {
  f64 total = 0.0;
  for (const Sample& s : samples) {
    const auto p = policy.probabilities(s.input, s.legal);
    total -= std::log(std::max(p[s.label], 1e-15));
  }
  return total / static_cast<f64>(samples.size());
}

// Cross-entropy behaviour cloning with actual backpropagation through tanh.
// Fixed sample order and portable integer PRNG make the same host reproducible.
void imitate(NeuralPolicy& policy, const std::vector<Sample>& samples, int epochs, Random& random) {
  NeuralPolicy::Weights w{};
  for (f64& value : w) value = random.signedUnit() * 0.08;
  policy.setWeights(w);
  std::array<usize, NeuralPolicy::kOutputs> labels{};
  for (const Sample& s : samples) ++labels[s.label];
  std::printf("teacher choices shoot/pass/carry: %zu/%zu/%zu\n", labels[0], labels[1], labels[2]);
  std::printf("teacher loss before %.6f\n", loss(policy, samples));
  constexpr usize hb = NeuralPolicy::kInputs * NeuralPolicy::kHidden;
  constexpr usize ow = hb + NeuralPolicy::kHidden;
  constexpr usize ob = ow + NeuralPolicy::kHidden * NeuralPolicy::kOutputs;
  for (int epoch = 0; epoch < epochs; ++epoch) {
    // Shuffle without relying on an implementation-specific C++ RNG.
    std::vector<usize> order(samples.size());
    for (usize i = 0; i < order.size(); ++i) order[i] = i;
    for (usize i = order.size(); i > 1U; --i) {
      const usize j = static_cast<usize>(random.next()) % i;
      std::swap(order[i - 1U], order[j]);
    }
    const f64 rate = 0.025;
    for (usize index : order) {
      const Sample& sample = samples[index];
      std::array<f64, NeuralPolicy::kHidden> hidden{};
      for (usize h = 0; h < hidden.size(); ++h) {
        f64 sum = w[hb + h];
        for (usize i = 0; i < sample.input.size(); ++i) sum += w[h * NeuralPolicy::kInputs + i] * sample.input[i];
        hidden[h] = std::tanh(sum);
      }
      const auto p = policy.probabilities(sample.input, sample.legal);
      std::array<f64, NeuralPolicy::kOutputs> delta{};
      for (usize o = 0; o < delta.size(); ++o) delta[o] = p[o] - (o == sample.label ? 1.0 : 0.0);
      std::array<f64, NeuralPolicy::kHidden> gradient{};
      for (usize h = 0; h < hidden.size(); ++h) {
        for (usize o = 0; o < delta.size(); ++o) gradient[h] += delta[o] * w[ow + o * NeuralPolicy::kHidden + h];
        gradient[h] *= 1.0 - hidden[h] * hidden[h];
      }
      for (usize o = 0; o < delta.size(); ++o) {
        w[ob + o] -= rate * delta[o];
        for (usize h = 0; h < hidden.size(); ++h) w[ow + o * NeuralPolicy::kHidden + h] -= rate * delta[o] * hidden[h];
      }
      for (usize h = 0; h < hidden.size(); ++h) {
        w[hb + h] -= rate * gradient[h];
        for (usize i = 0; i < sample.input.size(); ++i) w[h * NeuralPolicy::kInputs + i] -= rate * gradient[h] * sample.input[i];
      }
      policy.setWeights(w);
    }
    std::printf("teacher epoch %d/%d: loss %.6f\n", epoch + 1, epochs, loss(policy, samples));
    std::fflush(stdout);
  }
}

// Actual games against the code policy, once on each side, both using the
// same seed. The score rewards goals and modest ball territory/possession;
// it is a proxy, not proof of stronger play. Never train on the live match.
struct EvaluationSummary {
  int wins = 0, draws = 0, losses = 0, goalsFor = 0, goalsAgainst = 0, decisions = 0;
  int positionLeft = 0, positionHold = 0, positionRight = 0;
  football_eval::PassCounts passes;
  football_eval::TouchCounts touches;
};

bool evaluate(const Options& opt, const NeuralPolicy& policy, u32 seed, f64& result, std::string& error,
              EvaluationSummary* summary = nullptr) {
  f64 total = 0.0;
  for (u32 team = 1U; team <= 2U; ++team) {
    WorldEditor editor;
    if (!setup(editor, opt, seed, error) || !editor.setNeuralPolicy(policy) || !editor.setNeuralTeam(team) ||
        !editor.setAiMode(WorldEditor::AiMode::Neural)) { if (error.empty()) error = "cannot enable neural team"; return false; }
    editor.setNeuralPredictivePass(opt.predictivePass);
    football_eval::PassOutcomes passes(team);
    football_eval::PassTouchOutcomes touches(team);
    const bool observePasses = summary != nullptr && opt.passOutcomes;
    if (observePasses) { editor.setAiPassTraceEnabled(true); editor.setBallTouchTraceEnabled(true); }
    f64 territory = 0.0, possession = 0.0;
    int samples = 0, decisions = 0;
    for (int frame = 0; frame < opt.seconds * 60 && !editor.matchOver(); ++frame) {
      editor.update(1.0 / 60.0);
      const auto events = editor.drainEvents();
      if (observePasses) {
        const auto traces = editor.drainAiPassTraces();
        const auto touchTraces = editor.drainBallTouchTraces();
        if (editor.aiPassTraceDropped() != 0U || editor.ballTouchTraceDropped() != 0U) {
          error = "diagnostic trace overflow"; return false;
        }
        std::vector<football_eval::Player> players;
        for (const u32 id : editor.squadIds())
          players.push_back({id, editor.squadTeam(id), editor.squadPosition(id)});
        const bool goal = std::find(events.begin(), events.end(), WorldEditor::GameEvent::Goal) != events.end();
        passes.step(frame, editor.ballPosition(), editor.world().ball.radius, players, traces, goal);
        touches.step(frame, touchTraces, goal);
      }
      if (frame % 10 != 0) continue;
      const auto choice = editor.aiDecision(editor.aiChaser(team));
      if (choice.usedNeural) ++decisions;
      if (summary != nullptr && policy.hasPositionWeights()) {
        for (const u32 id : editor.squadIds()) {
          if (editor.squadTeam(id) != team) continue;
          WorldEditor::AiPositionDecision position;
          editor.aiTargetFor(id, &position);
          if (!position.usedNeural) continue;
          if (position.offsetX < -0.01) ++summary->positionLeft;
          else if (position.offsetX > 0.01) ++summary->positionRight;
          else ++summary->positionHold;
        }
      }
      const f64 forward = team == 1U ? -1.0 : 1.0;
      territory += std::max(-1.0, std::min(1.0, editor.ballPosition().z * forward / editor.world().halfLength()));
      possession += (editor.aiHasPossession(team) ? 1.0 : 0.0) - (editor.aiHasPossession(team == 1U ? 2U : 1U) ? 1.0 : 0.0);
      ++samples;
    }
    if (observePasses) {
      passes.finish();
      touches.finish();
      const auto& t = touches.counts();
      auto& allTouches = summary->touches;
      allTouches.attempts += t.attempts; allTouches.passer += t.passer; allTouches.intended += t.intended;
      allTouches.teammate += t.teammate; allTouches.opponent += t.opponent;
      allTouches.expired += t.expired; allTouches.restart += t.restart; allTouches.censored += t.censored;
      for (usize i = 0; i < allTouches.details.size(); ++i) {
        for (usize j = 0; j < allTouches.details[i].kind.size(); ++j)
          allTouches.details[i].kind[j] += t.details[i].kind[j];
        for (usize j = 0; j < allTouches.details[i].age.size(); ++j)
          allTouches.details[i].age[j] += t.details[i].age[j];
        for (usize j = 0; j < allTouches.details[i].displacement.size(); ++j)
          allTouches.details[i].displacement[j] += t.details[i].displacement[j];
      }
      const auto& p = passes.counts();
      auto& all = summary->passes;
      all.attempts += p.attempts; all.intendedNear += p.intendedNear; all.teammateNear += p.teammateNear;
      all.opponentNear += p.opponentNear; all.expired += p.expired; all.superseded += p.superseded;
      all.restart += p.restart; all.censored += p.censored;
      all.nextPassByIntended += p.nextPassByIntended; all.nextPassByMate += p.nextPassByMate;
      all.nextPassByOpponent += p.nextPassByOpponent; all.nextPassByPasser += p.nextPassByPasser;
      all.samePasserBeforeOneSecond += p.samePasserBeforeOneSecond;
      all.samePasserUnderOneMeter += p.samePasserUnderOneMeter;
    }
    const i32 own = static_cast<i32>(editor.teamScore(team));
    const i32 other = static_cast<i32>(editor.teamScore(team == 1U ? 2U : 1U));
    const f64 count = static_cast<f64>(std::max(1, samples));
    const f64 sideFitness = 10.0 * static_cast<f64>(own - other) + 2.0 * territory / count + 0.5 * possession / count;
    std::printf("  team %u score %d-%d territory %.4f possession %.4f decisions %d fitness %.6f\n",
                team, own, other, territory / count, possession / count, decisions, sideFitness);
    if (summary != nullptr) {
      summary->goalsFor += own;
      summary->goalsAgainst += other;
      summary->decisions += decisions;
      if (own > other) ++summary->wins;
      else if (own == other) ++summary->draws;
      else ++summary->losses;
    }
    total += sideFitness;
  }
  result = total * 0.5;
  return true;
}

bool evaluateSelection(const Options& opt, const NeuralPolicy& policy, u32 seed, f64& result, std::string& error) {
  f64 first = 0.0, second = 0.0;
  if (!evaluate(opt, policy, seed, first, error) || !evaluate(opt, policy, seed + 1U, second, error)) return false;
  result = (first + second) * 0.5;
  return true;
}

bool readModel(const std::string& path, NeuralPolicy& policy, std::string& error) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file || file.tellg() < 0 || file.tellg() > 128 * 1024) {
    error = "cannot read model (max 128 KB)"; return false;
  }
  file.seekg(0);
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (file.bad()) { error = "cannot read model"; return false; }
  return policy.loadText(text, error);
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse(argc, argv, opt)) { std::fprintf(stderr, "Invalid arguments; use --help\n"); return 2; }
  if (!opt.evaluateModel.empty()) {
    if (opt.seed > std::numeric_limits<u32>::max() - static_cast<u32>(opt.seeds - 1)) {
      std::fprintf(stderr, "Evaluation seed range overflows\n"); return 2;
    }
    NeuralPolicy policy;
    std::string error;
    if (!readModel(opt.evaluateModel, policy, error)) {
      std::fprintf(stderr, "Invalid model: %s\n", error.c_str()); return 2;
    }
    if (opt.predictivePass) std::printf("experimental moving-defender pass filter enabled\n");
    EvaluationSummary summary;
    f64 total = 0.0;
    for (int i = 0; i < opt.seeds; ++i) {
      f64 result = 0.0;
      const u32 seed = opt.seed + static_cast<u32>(i);
      std::printf("evaluation seed %u\n", seed);
      if (!evaluate(opt, policy, seed, result, error, &summary)) {
        std::fprintf(stderr, "Evaluation failed: %s\n", error.c_str()); return 1;
      }
      total += result;
      std::fflush(stdout);
    }
    std::printf("evaluation %d seeds %d games: wins/draws/losses %d/%d/%d goals %d-%d "
                "sampled decisions %d mean paired proxy %.6f\n",
                opt.seeds, opt.seeds * 2, summary.wins, summary.draws, summary.losses,
                summary.goalsFor, summary.goalsAgainst, summary.decisions, total / static_cast<f64>(opt.seeds));
    if (policy.hasPositionWeights()) {
      std::printf("sampled support positions left/hold/right %d/%d/%d\n",
                  summary.positionLeft, summary.positionHold, summary.positionRight);
    }
    if (opt.passOutcomes) {
      const auto& p = summary.passes;
      std::printf("observed AI passes %d: intended-near %d teammate-near %d opponent-near %d "
                  "expired %d superseded %d goal-reset %d censored %d\n",
                  p.attempts, p.intendedNear, p.teammateNear, p.opponentNear,
                  p.expired, p.superseded, p.restart, p.censored);
      std::printf("superseding AI pass by intended/teammate/opponent/passer %d/%d/%d/%d\n",
                  p.nextPassByIntended, p.nextPassByMate, p.nextPassByOpponent, p.nextPassByPasser);
      std::printf("same passer: before 1 second %d; net ball displacement under 1m %d\n",
                  p.samePasserBeforeOneSecond, p.samePasserUnderOneMeter);
      const auto& t = summary.touches;
      std::printf("first recorded player action after AI pass %d: passer/intended/teammate/opponent "
                  "%d/%d/%d/%d expired %d goal-reset %d censored %d\n",
                  t.attempts, t.passer, t.intended, t.teammate, t.opponent, t.expired, t.restart, t.censored);
      constexpr std::array<const char*, 4> actors{{"passer", "intended", "teammate", "opponent"}};
      for (usize i = 0; i < actors.size(); ++i) {
        const auto& d = t.details[i];
        std::printf("action detail %s kinds pass/pass-push/shot/carry/clear/tackle/save/body/other "
                    "%d/%d/%d/%d/%d/%d/%d/%d/%d; age ticks 0/1-2/3-59/60-119 %d/%d/%d/%d; "
                    "net displacement m <0.5/0.5-<1/>=1 %d/%d/%d\n", actors[i],
                    d.kind[0], d.kind[1], d.kind[2], d.kind[3], d.kind[4], d.kind[5], d.kind[6], d.kind[7], d.kind[8],
                    d.age[0], d.age[1], d.age[2], d.age[3], d.displacement[0], d.displacement[1], d.displacement[2]);
      }
      std::printf("Proximity, next pass and recorded actions do not prove possession or completion; "
                  "world collisions are not recorded.\n");
    }
    std::printf("Seeds must be independent of training for held-out evaluation; proxy is not proof of competitive quality.\n");
    return 0;
  }
  if (std::filesystem::exists(opt.output)) { std::fprintf(stderr, "Output exists; choose a new model path\n"); return 2; }
  if (!opt.positionBase.empty()) {
    NeuralPolicy best;
    std::string error;
    if (!readModel(opt.positionBase, best, error)) {
      std::fprintf(stderr, "Invalid base model: %s\n", error.c_str()); return 2;
    }
    if (!best.hasPositionWeights() && !best.setPositionWeights(NeuralPolicy::Weights{})) return 1;
    Random random(opt.seed);
    const u32 evalSeed = opt.seed ^ 0x9e3779b9U;
    f64 bestFitness = 0.0;
    if (!evaluateSelection(opt, best, evalSeed, bestFitness, error)) {
      std::fprintf(stderr, "Position evaluation failed: %s\n", error.c_str()); return 1;
    }
    std::printf("position initial paired fitness %.6f\n", bestFitness);
    for (int generation = 0; generation < opt.generations; ++generation) {
      NeuralPolicy winner = best;
      f64 winningFitness = bestFitness;
      for (int candidate = 0; candidate < opt.candidates; ++candidate) {
        auto weights = best.positionWeights();
        for (f64& value : weights) value += random.signedUnit() * 0.6;
        NeuralPolicy trial = best;
        if (!trial.setPositionWeights(weights)) { std::fprintf(stderr, "Invalid position weights\n"); return 1; }
        f64 fitness = 0.0;
        if (!evaluateSelection(opt, trial, evalSeed, fitness, error)) {
          std::fprintf(stderr, "Position evaluation failed: %s\n", error.c_str()); return 1;
        }
        if (fitness > winningFitness) { winner = trial; winningFitness = fitness; }
      }
      best = winner;
      bestFitness = winningFitness;
      std::printf("position generation %d/%d paired fitness %.6f\n", generation + 1, opt.generations, bestFitness);
      std::fflush(stdout);
    }
    f64 heldOut = 0.0;
    if (!evaluate(opt, best, opt.seed ^ 0x85ebca6bU, heldOut, error)) {
      std::fprintf(stderr, "Held-out evaluation failed: %s\n", error.c_str()); return 1;
    }
    std::printf("position held-out paired fitness %.6f (not used for selection)\n", heldOut);
    std::ofstream file(opt.output, std::ios::binary | std::ios::out);
    if (!file || !(file << best.saveText()) || !file.flush()) { std::fprintf(stderr, "Cannot write model\n"); return 1; }
    std::printf("saved %s (experimental positioning; not validated for competitive play)\n", opt.output.c_str());
    return 0;
  }
  std::vector<Sample> samples;
  std::string error;
  if (!collect(opt, samples, error)) { std::fprintf(stderr, "Training failed: %s\n", error.c_str()); return 1; }
  Random random(opt.seed);
  NeuralPolicy best;
  imitate(best, samples, opt.epochs, random);
  if (opt.generations > 0) {
    f64 bestFitness = 0.0;
    // Fixed evaluation seeds are shared by the incumbent and each candidate.
    const u32 evalSeed = opt.seed ^ 0x9e3779b9U;
    if (!evaluateSelection(opt, best, evalSeed, bestFitness, error)) { std::fprintf(stderr, "Evaluation failed: %s\n", error.c_str()); return 1; }
    std::printf("self-play initial paired fitness %.6f\n", bestFitness);
    for (int generation = 0; generation < opt.generations; ++generation) {
      NeuralPolicy winner = best;
      f64 winningFitness = bestFitness;
      for (int candidate = 0; candidate < opt.candidates; ++candidate) {
        auto weights = best.weights();
        for (f64& weight : weights) weight += random.signedUnit() * 0.6;
        NeuralPolicy trial;
        if (!trial.setWeights(weights)) { std::fprintf(stderr, "Invalid candidate weights\n"); return 1; }
        f64 fitness = 0.0;
        if (!evaluateSelection(opt, trial, evalSeed, fitness, error)) { std::fprintf(stderr, "Evaluation failed: %s\n", error.c_str()); return 1; }
        if (fitness > winningFitness) { winner = trial; winningFitness = fitness; }
      }
      best = winner;
      bestFitness = winningFitness;
      std::printf("self-play generation %d/%d paired fitness %.6f\n", generation + 1, opt.generations, bestFitness);
      std::fflush(stdout);
    }
    f64 heldOut = 0.0;
    if (!evaluate(opt, best, opt.seed ^ 0x85ebca6bU, heldOut, error)) {
      std::fprintf(stderr, "Held-out evaluation failed: %s\n", error.c_str());
      return 1;
    }
    std::printf("held-out paired fitness %.6f (not used for selection)\n", heldOut);
  }
  std::ofstream file(opt.output, std::ios::binary | std::ios::out);
  if (!file || !(file << best.saveText()) || !file.flush()) { std::fprintf(stderr, "Cannot write model\n"); return 1; }
  std::printf("saved %s (offline model; not validated for competitive play)\n", opt.output.c_str());
  return 0;
}
