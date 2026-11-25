#include <kimia/NeuralPolicy.h>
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
