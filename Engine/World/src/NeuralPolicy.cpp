#include <kimia/NeuralPolicy.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace kimia {

bool NeuralPolicy::setWeights(const Weights& weights) {
  for (const f64 value : weights) if (!std::isfinite(value) || std::abs(value) > 100.0) return false;
  weights_ = weights;
  return true;
}

bool NeuralPolicy::setPositionWeights(const Weights& weights) {
  for (const f64 value : weights) if (!std::isfinite(value) || std::abs(value) > 100.0) return false;
  positionWeights_ = weights;
  positionLoaded_ = true;
  return true;
}

bool NeuralPolicy::loadText(const std::string& text, std::string& error) {
  if (text.size() > 128U * 1024U) { error = "neural policy too large"; return false; }
  std::istringstream input(text);
  input.imbue(std::locale::classic());
  std::string magic;
  usize version = 0U, inputs = 0U, hidden = 0U, outputs = 0U;
  if (!(input >> magic >> version >> inputs >> hidden >> outputs) || magic != "KIMIA_NEURAL_POLICY" ||
      (version != 1U && version != 2U) || inputs != kInputs || hidden != kHidden || outputs != kOutputs) {
    error = "invalid neural policy header";
    return false;
  }
  Weights candidate{};
  for (f64& value : candidate) {
    if (!(input >> value) || !std::isfinite(value) || std::abs(value) > 100.0) {
      error = "invalid neural policy weight";
      return false;
    }
  }
  Weights position{};
  if (version == 2U) {
    for (f64& value : position) {
      if (!(input >> value) || !std::isfinite(value) || std::abs(value) > 100.0) {
        error = "invalid positioning policy weight";
        return false;
      }
    }
  }
  std::string extra;
  if (input >> extra) { error = "extra neural policy data"; return false; }
  // Both heads are validated before committing either, including v1 reset.
  weights_ = candidate;
  positionWeights_ = position;
  positionLoaded_ = version == 2U;
  error.clear();
  return true;
}

std::string NeuralPolicy::saveText() const {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << "KIMIA_NEURAL_POLICY " << (positionLoaded_ ? 2 : 1) << ' ' << kInputs << ' ' << kHidden << ' ' << kOutputs << '\n';
  out << std::setprecision(std::numeric_limits<f64>::max_digits10);
  for (const f64 value : weights_) out << value << '\n';
  if (positionLoaded_) for (const f64 value : positionWeights_) out << value << '\n';
  return out.str();
}

namespace {
NeuralPolicy::Probabilities infer(const NeuralPolicy::Weights& weights_, const NeuralPolicy::Inputs& input,
                                  const NeuralPolicy::Legal& legal) {
  using Probabilities = NeuralPolicy::Probabilities;
  constexpr usize kInputs = NeuralPolicy::kInputs, kHidden = NeuralPolicy::kHidden, kOutputs = NeuralPolicy::kOutputs;
  Probabilities out{};
  for (f64 value : input) if (!std::isfinite(value) || std::abs(value) > 1000.0) return out;
  std::array<f64, kHidden> hidden{};
  constexpr usize hiddenBias = kInputs * kHidden;
  constexpr usize outputWeights = hiddenBias + kHidden;
  constexpr usize outputBias = outputWeights + kHidden * kOutputs;
  for (usize h = 0; h < kHidden; ++h) {
    f64 sum = weights_[hiddenBias + h];
    for (usize i = 0; i < kInputs; ++i) sum += weights_[h * kInputs + i] * input[i];
    hidden[h] = std::tanh(sum);
  }
  f64 maximum = -std::numeric_limits<f64>::infinity();
  for (usize o = 0; o < kOutputs; ++o) {
    if (!legal[o]) continue;
    f64 sum = weights_[outputBias + o];
    for (usize h = 0; h < kHidden; ++h) sum += weights_[outputWeights + o * kHidden + h] * hidden[h];
    out[o] = sum;
    maximum = std::max(maximum, sum);
  }
  if (!std::isfinite(maximum)) return Probabilities{};
  f64 denominator = 0.0;
  for (usize o = 0; o < kOutputs; ++o) {
    if (legal[o]) { out[o] = std::exp(out[o] - maximum); denominator += out[o]; }
  }
  if (!std::isfinite(denominator) || denominator <= 0.0) return Probabilities{};
  for (f64& p : out) p /= denominator;
  return out;
}

}  // namespace

NeuralPolicy::Probabilities NeuralPolicy::probabilities(const Inputs& input, const Legal& legal) const {
  return infer(weights_, input, legal);
}

NeuralPolicy::Probabilities NeuralPolicy::positionProbabilities(const Inputs& input, const Legal& legal) const {
  return positionLoaded_ ? infer(positionWeights_, input, legal) : Probabilities{};
}

}  // namespace kimia
