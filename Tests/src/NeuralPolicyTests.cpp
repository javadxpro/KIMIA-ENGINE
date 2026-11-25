#include <kimia/NeuralPolicy.h>
#include "../../Engine/World/src/AiPassPrediction.h"
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <string>

KIMIA_TEST(neural_policy_inference_masks_illegal_actions_and_is_deterministic) {
  kimia::NeuralPolicy policy;
  kimia::NeuralPolicy::Weights weights{};
  // Connect input 0 through hidden 0 to the shoot output.
  weights[0] = 2.0;
  weights[kimia::NeuralPolicy::kInputs * kimia::NeuralPolicy::kHidden + kimia::NeuralPolicy::kHidden] = 3.0;
  KIMIA_REQUIRE(policy.setWeights(weights));
  kimia::NeuralPolicy::Inputs input{};
  input[0] = 1.0;
  const auto a = policy.probabilities(input, {true, true, true});
  const auto b = policy.probabilities(input, {true, true, true});
  KIMIA_REQUIRE(a == b);
  KIMIA_REQUIRE(a[0] > a[1] && a[0] > a[2]);
  KIMIA_REQUIRE(kimia::test::near(a[0] + a[1] + a[2], 1.0));
  const auto masked = policy.probabilities(input, {false, true, true});
  KIMIA_REQUIRE(masked[0] == 0.0 && kimia::test::near(masked[1], 0.5) && kimia::test::near(masked[2], 0.5));
  const auto none = policy.probabilities(input, {false, false, false});
  KIMIA_REQUIRE(none[0] == 0.0 && none[1] == 0.0 && none[2] == 0.0);
  input[0] = std::numeric_limits<kimia::f64>::quiet_NaN();
  KIMIA_REQUIRE(policy.probabilities(input, {true, true, true}) == none);
}

KIMIA_TEST(neural_policy_format_is_strict_and_transactional) {
  kimia::NeuralPolicy original;
  kimia::NeuralPolicy::Weights weights{};
  for (kimia::usize i = 0; i < weights.size(); ++i) weights[i] = static_cast<kimia::f64>(i) / 1000.0;
  KIMIA_REQUIRE(original.setWeights(weights));
  const std::string serialized = original.saveText();
  kimia::NeuralPolicy loaded;
  std::string error;
  KIMIA_REQUIRE(loaded.loadText(serialized, error));
  KIMIA_REQUIRE(error.empty() && loaded.weights() == weights);
  KIMIA_REQUIRE(!loaded.loadText(serialized + "trailing", error) && loaded.weights() == weights);
  KIMIA_REQUIRE(!loaded.loadText("KIMIA_NEURAL_POLICY 2 12 12 3\n", error) && loaded.weights() == weights);
  KIMIA_REQUIRE(!loaded.loadText(serialized.substr(0, serialized.size() / 2U), error) && loaded.weights() == weights);
  KIMIA_REQUIRE(!loaded.loadText(std::string(128U * 1024U + 1U, '0'), error) && loaded.weights() == weights);
  weights[0] = std::numeric_limits<kimia::f64>::infinity();
  KIMIA_REQUIRE(!loaded.setWeights(weights));
  KIMIA_REQUIRE(loaded.saveText() == serialized);
}

KIMIA_TEST(neural_position_head_is_versioned_and_loads_transactionally) {
  kimia::NeuralPolicy policy;
  kimia::NeuralPolicy::Weights head{};
  constexpr kimia::usize bias = kimia::NeuralPolicy::kInputs * kimia::NeuralPolicy::kHidden +
                                kimia::NeuralPolicy::kHidden + kimia::NeuralPolicy::kHidden * kimia::NeuralPolicy::kOutputs;
  head[bias + 2U] = 4.0;
  KIMIA_REQUIRE(policy.setPositionWeights(head));
  const std::string v2 = policy.saveText();
  KIMIA_REQUIRE(v2.find("KIMIA_NEURAL_POLICY 2 12 12 3\n") == 0U);
  kimia::NeuralPolicy loaded;
  std::string error;
  KIMIA_REQUIRE(loaded.loadText(v2, error) && loaded.hasPositionWeights());
  KIMIA_REQUIRE(loaded.positionWeights() == head && loaded.saveText() == v2);
  auto p = loaded.positionProbabilities({}, {true, true, true});
  KIMIA_REQUIRE(p[2] > p[1] && p[2] > p[0]);
  KIMIA_REQUIRE(!loaded.loadText(v2.substr(0, v2.size() / 2U), error));
  KIMIA_REQUIRE(loaded.saveText() == v2);
  head[0] = std::numeric_limits<kimia::f64>::infinity();
  KIMIA_REQUIRE(!loaded.setPositionWeights(head) && loaded.saveText() == v2);
  kimia::NeuralPolicy v1;
  KIMIA_REQUIRE(loaded.loadText(v1.saveText(), error) && !loaded.hasPositionWeights());
  KIMIA_REQUIRE(loaded.positionProbabilities({}, {true, true, true}) == kimia::NeuralPolicy::Probabilities{});
}

KIMIA_TEST(neural_pass_prediction_checks_relative_motion_within_horizon) {
  using kimia::Vec3;
  using kimia::worldinternal::movingPassGap;
  const Vec3 start{0.0, 0.0, 0.0}, end{0.0, 0.0, 3.0};
  // A stationary marker a metre from the lane remains a metre away.
  KIMIA_REQUIRE(kimia::test::near(movingPassGap(start, end, {1.0, 0.0, 1.5}, {}, 0.5), 1.0));
  // The same marker running in crosses exactly as the ball arrives.
  KIMIA_REQUIRE(movingPassGap(start, end, {1.0, 0.0, 1.5}, {-4.0, 0.0, 0.0}, 0.5) < 1e-9);
  // Running away or arriving after the ball is not the same as an interception.
  KIMIA_REQUIRE(movingPassGap(start, end, {1.0, 0.0, 1.5}, {4.0, 0.0, 0.0}, 0.5) > 1.0);
  KIMIA_REQUIRE(movingPassGap(start, end, {1.0, 0.0, 3.5}, {-4.0, 0.0, 0.0}, 0.5) > 0.7);
  // Zero relative displacement must not divide by zero.
  KIMIA_REQUIRE(kimia::test::near(movingPassGap(start, end, {1.0, 0.0, 0.0}, {0.0, 0.0, 6.0}, 0.5), 1.0));
}
