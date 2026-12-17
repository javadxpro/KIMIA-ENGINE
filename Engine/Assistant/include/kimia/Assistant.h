// Kimia Assistant — tiny code-aware language model for this engine.
//
// The assistant is a small decoder-only transformer whose parameters are
// trained per task (code / docs / build) on the engine's own corpus only; it
// carries no outside knowledge (see Tools/train_assistant.py). The engine
// module is inference-only:
//   * dormant until loadTask() succeeds — zero work while idle, no threads;
//   * one task's parameters resident at a time (loadTask replaces any);
//   * generation is deterministic: same prompt + options = same text.
//
// Expert files use the KAI1 format (see Tools/assistant_model.py for the
// byte layout; the loader here is strict: magic/version/size math must all
// match exactly).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kimia::assistant {

enum class Task { Code, Docs, Build };

const char* taskName(Task task);

struct GenerateOptions {
  std::uint32_t maxTokens = 64;
  float temperature = 0.0f;      // 0 => greedy (lowest id wins ties)
  std::uint64_t seed = 0;        // only used when temperature > 0
};

class Model {
public:
  Model();
  ~Model();
  Model(const Model&) = delete;
  Model& operator=(const Model&) = delete;

  // Loads one task's expert file, replacing any resident task. Returns false
  // and fills `error` on any format mismatch; on failure the model is left
  // unloaded.
  bool loadTask(Task task, const std::string& path, std::string* error = nullptr);
  void unload();

  bool isLoaded() const { return impl_ != nullptr; }
  Task task() const;             // valid only while loaded
  std::size_t residentBytes() const;   // 0 while unloaded
  std::size_t vocabSize() const;
  std::size_t paramCount() const;

  // Tokenizer introspection (UTF-8 in, normalized: \r\n and \r -> \n).
  std::vector<std::uint32_t> tokenize(const std::string& text) const;
  std::string decode(const std::vector<std::uint32_t>& ids) const;

  // Logits of the final position after a forward pass over the prompt —
  // the basis for top-k suggestions. Empty prompt means just <bos>.
  bool lastLogits(const std::string& prompt, std::vector<float>* logits,
                  std::string* error = nullptr) const;

  // Continuation text for `prompt` (the prompt itself is not included).
  // On error returns "" and fills `error`.
  std::string generate(const std::string& prompt, const GenerateOptions& options,
                       std::string* error = nullptr) const;

private:
  class Impl;
  Impl* impl_;
};

}  // namespace kimia::assistant
