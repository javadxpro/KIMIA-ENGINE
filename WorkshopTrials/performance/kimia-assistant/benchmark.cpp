// Benchmark for the Kimia Assistant engine module: load time, resident
// memory, per-call latency and — the design requirement — that an unloaded
// assistant is truly dormant (zero-cost until asked).
//
// Usage: assistant_bench <expert.kai> [iterations]
// Prints one line per measurement; run twice and keep both outputs.
#include <kimia/Assistant.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

double ms(std::chrono::steady_clock::time_point a,
          std::chrono::steady_clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}

template <typename Fn>
double timeIt(int iterations, Fn fn) {
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < iterations; ++i) fn();
  const auto t1 = std::chrono::steady_clock::now();
  return ms(t0, t1) / static_cast<double>(iterations);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: assistant_bench <expert.kai> [iters]\n");
    return 2;
  }
  const int iters = argc > 2 ? std::atoi(argv[2]) : 20;
  kimia::assistant::Model model;
  std::string error;

  // Dormant: no resident state, calls fail fast and cost ~nothing.
  kimia::assistant::GenerateOptions options;
  options.maxTokens = 24;
  const double dormantCall =
      timeIt(iters * 10, [&] {
        std::string err;
        model.generate("kimia::", options, &err);
      });
  std::printf("dormant_generate_ms %.4f\n", dormantCall);
  std::printf("dormant_resident_bytes %zu\n", model.residentBytes());

  // Load once (cold) then measure again.
  const auto l0 = std::chrono::steady_clock::now();
  if (!model.loadTask(kimia::assistant::Task::Code, argv[1], &error)) {
    std::fprintf(stderr, "load failed: %s\n", error.c_str());
    return 2;
  }
  const auto l1 = std::chrono::steady_clock::now();
  std::printf("load_ms %.3f\n", ms(l0, l1));
  std::printf("resident_bytes %zu\n", model.residentBytes());
  std::printf("param_count %zu\n", model.paramCount());
  std::printf("vocab_size %zu\n", model.vocabSize());

  // Forward latency on short / medium / long contexts. The long prompt is
  // "x " x 120 = 240 tokens, so it exercises the maxCtx window.
  std::string longPrompt;
  for (int i = 0; i < 120; ++i) longPrompt += "x ";
  for (const std::string& prompt : {std::string("kimia::assets::"),
                                   std::string("bool kimia::resizeImage(const Image& src, Image* out) {"),
                                   longPrompt}) {
    std::vector<float> logits;
    const double t = timeIt(iters, [&] {
      std::string err;
      model.lastLogits(prompt, &logits, &err);
    });
    std::printf("forward_ms chars=%zu %.3f\n", prompt.size(), t);
  }

  // Generation latency (greedy and sampled) for 24 tokens.
  const double greedy = timeIt(iters, [&] {
    std::string err;
    model.generate("kimia::assets::", options, &err);
  });
  kimia::assistant::GenerateOptions sampled = options;
  sampled.temperature = 0.8f;
  sampled.seed = 1234;
  const double warm = timeIt(iters, [&] {
    std::string err;
    model.generate("kimia::assets::", sampled, &err);
  });
  std::printf("generate24_greedy_ms %.3f\n", greedy);
  std::printf("generate24_sampled_ms %.3f\n", warm);

  // Unload frees everything again.
  model.unload();
  std::printf("after_unload_resident_bytes %zu\n", model.residentBytes());
  return 0;
}
