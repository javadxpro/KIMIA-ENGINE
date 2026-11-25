#pragma once

#include <kimia/Types.h>

#include <array>
#include <string>

namespace kimia {

// A small inference-only network for football actions. Training is separate
// from match execution: a match never changes weights behind the user's back.
// All dimensions and parameter order are part of the v1 file format.
class NeuralPolicy {
 public:
  static constexpr usize kInputs = 12U;
  static constexpr usize kHidden = 12U;
  static constexpr usize kOutputs = 3U;  // shoot, pass, carry
  static constexpr usize kParameters = kInputs * kHidden + kHidden + kHidden * kOutputs + kOutputs;
  using Inputs = std::array<f64, kInputs>;
  using Weights = std::array<f64, kParameters>;
  using Probabilities = std::array<f64, kOutputs>;
  using Legal = std::array<bool, kOutputs>;

  // Reject non-finite or extreme parameters; a rejected load never replaces
  // the previous network. All-zero weights are valid but not a trained model.
  bool setWeights(const Weights& weights);
  const Weights& weights() const { return weights_; }
  // Version 2 optionally carries a separate, independently trained support
  // positioning head. Version 1 remains action-only and round-trips unchanged.
  bool setPositionWeights(const Weights& weights);
  bool hasPositionWeights() const { return positionLoaded_; }
  const Weights& positionWeights() const { return positionWeights_; }
  bool loadText(const std::string& text, std::string& error);
  std::string saveText() const;

  // Stable softmax over legal actions. Invalid input or no legal action returns
  // all zeros so callers must explicitly handle the failure.
  Probabilities probabilities(const Inputs& input, const Legal& legal) const;
  Probabilities positionProbabilities(const Inputs& input, const Legal& legal) const;

 private:
  Weights weights_{};
  Weights positionWeights_{};
  bool positionLoaded_ = false;
};

}  // namespace kimia
