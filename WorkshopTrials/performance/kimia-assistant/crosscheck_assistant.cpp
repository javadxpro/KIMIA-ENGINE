// Crosscheck comparator for the Kimia Assistant: recomputes tokenization,
// final-position logits and greedy generation with the engine C++ module and
// compares against expectations dumped by Tools/assistant_crosscheck.py.
//
// Usage: crosscheck_assistant <model.kai> <expect.txt>
// Exit 0 = MATCH on every record; prints a per-record summary and the max
// |logit delta| seen (tolerance 2e-3 for f32 vs BLAS accumulation order).
#include <kimia/Assistant.h>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string hexDecode(const std::string& hex) {
  std::string out;
  out.reserve(hex.size() / 2);
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
    const auto nib = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      return -1;
    };
    out.push_back(static_cast<char>((nib(hex[i]) << 4) | nib(hex[i + 1])));
  }
  return out;
}

std::vector<std::string> splitWs(const std::string& line) {
  std::istringstream stream(line);
  std::vector<std::string> out;
  std::string item;
  while (stream >> item) out.push_back(item);
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: crosscheck_assistant <model.kai> <expect.txt>\n";
    return 2;
  }
  kimia::assistant::Model model;
  std::string error;
  if (!model.loadTask(kimia::assistant::Task::Code, argv[1], &error)) {
    std::cerr << "load failed: " << error << "\n";
    return 2;
  }
  std::ifstream in(argv[2]);
  if (!in) {
    std::cerr << "cannot open " << argv[2] << "\n";
    return 2;
  }
  std::string line;
  if (!std::getline(in, line) || line != "KIMIA-CROSSCHECK-1") {
    std::cerr << "bad expectations header\n";
    return 2;
  }

  int match = 0, total = 0;
  double worstLogit = 0.0;
  bool ok = true;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    const std::vector<std::string> parts = splitWs(line);
    if (parts.empty()) continue;
    const auto field = [&](std::size_t i) -> std::string {
      return parts[i] == "-" ? std::string() : hexDecode(parts[i]);
    };
    if (parts[0] == "TOK") {
      if (parts.size() < 2) { std::cout << "TOK parse error\n"; ok = false; continue; }
      const std::string text = field(1);
      std::vector<std::uint32_t> expect;
      for (std::size_t i = 2; i < parts.size(); ++i) {
        expect.push_back(static_cast<std::uint32_t>(std::stoul(parts[i])));
      }
      const auto got = model.tokenize(text);
      ++total;
      const bool good = got == expect;
      if (good) ++match;
      ok = ok && good;
      if (!good) {
        std::cout << "TOK MISMATCH for " << parts[1] << " (got " << got.size()
                  << " ids, expected " << expect.size() << ")\n";
      }
    } else if (parts[0] == "LOG") {
      if (parts.size() < 3) { std::cout << "LOG parse error\n"; ok = false; continue; }
      const std::string text = field(1);
      std::vector<float> got;
      std::string err;
      if (!model.lastLogits(text, &got, &err)) {
        std::cout << "LOG ERROR: " << err << "\n";
        ok = false;
        continue;
      }
      ++total;
      bool good = got.size() + 2 == parts.size();
      double worst = 0.0;
      if (good) {
        for (std::size_t i = 0; i < got.size(); ++i) {
          const double expect = std::stod(parts[i + 2]);
          const double diff = std::abs(static_cast<double>(got[i]) - expect);
          if (diff > worst) worst = diff;
        }
        good = worst <= 2e-3;
      }
      if (worst > worstLogit) worstLogit = worst;
      if (good) ++match;
      ok = ok && good;
      if (!good) {
        std::cout << "LOG MISMATCH for " << parts[1] << " (worst |delta| "
                  << worst << ")\n";
      }
    } else if (parts[0] == "GREEDY") {
      if (parts.size() < 4) { std::cout << "GREEDY parse error\n"; ok = false; continue; }
      const std::string text = field(1);
      kimia::assistant::GenerateOptions options;
      options.maxTokens = static_cast<std::uint32_t>(std::stoul(parts[2]));
      options.temperature = 0.0f;
      const std::string got = model.generate(text, options);
      const std::string expect = field(3);
      ++total;
      const bool good = got == expect;
      if (good) ++match;
      ok = ok && good;
      if (!good) {
        std::cout << "GREEDY MISMATCH for " << parts[1] << "\n  got:      "
                  << got << "\n  expected: " << expect << "\n";
      }
    } else if (parts[0] == "COUNTS") {
      std::cout << line << "\n";
    }
  }
  std::cout << "worst |logit delta|: " << worstLogit << "\n";
  std::cout << (ok ? "CROSSCHECK-MATCH " : "CROSSCHECK-MISMATCH ") << match
            << "/" << total << "\n";
  return ok ? 0 : 1;
}
