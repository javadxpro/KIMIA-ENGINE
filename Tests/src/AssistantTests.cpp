#include <kimia/Assistant.h>
#include <kimia_test.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {
using kimia::assistant::GenerateOptions;
using kimia::assistant::Model;
using kimia::assistant::Task;

// Minimal KAI1 writer for tests: strict-format bytes with LCG weights, so the
// loader, tokenizer and generator can be exercised without any trained file.
struct TinySpec {
  std::uint32_t nLayer = 1, nHead = 2, dModel = 8, maxCtx = 16, vocab = 8;
  std::vector<std::string> tokens = {"<bos>", "<eos>", "<unk>", "a",
                                     "b",     "\n",    "12",    ";"};
};

void putU16(std::vector<unsigned char>* out, std::uint16_t v) {
  out->push_back(static_cast<unsigned char>(v & 0xFFu));
  out->push_back(static_cast<unsigned char>((v >> 8) & 0xFFu));
}
void putU32(std::vector<unsigned char>* out, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) out->push_back(static_cast<unsigned char>((v >> (8 * i)) & 0xFFu));
}
void putF32(std::vector<unsigned char>* out, float f) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &f, sizeof(bits));
  putU32(out, bits);
}

std::vector<unsigned char> kaiBytes(const TinySpec& spec, std::uint64_t seed = 7,
                                    int trapToken = -1) {
  std::vector<unsigned char> out;
  for (char c : {'K', 'A', 'I', '1'}) out.push_back(static_cast<unsigned char>(c));
  putU32(&out, 1);
  putU32(&out, spec.nLayer);
  putU32(&out, spec.nHead);
  putU32(&out, spec.dModel);
  putU32(&out, spec.maxCtx);
  putU32(&out, spec.vocab);
  for (const std::string& token : spec.tokens) {
    putU16(&out, static_cast<std::uint16_t>(token.size()));
    for (char c : token) out.push_back(static_cast<unsigned char>(c));
  }
  const std::size_t d = spec.dModel;
  const std::size_t wteCount = static_cast<std::size_t>(spec.vocab) * d;
  const std::size_t layerFloats = 12 * d * d + 13 * d;
  const std::size_t totalFloats =
      wteCount + static_cast<std::size_t>(spec.maxCtx) * d +
      static_cast<std::size_t>(spec.nLayer) * layerFloats + 2 * d;
  std::uint64_t state = seed ? seed : 1;
  for (std::size_t i = 0; i < totalFloats; ++i) {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    float f = static_cast<float>(static_cast<std::int32_t>(state >> 40)) /
              8388608.0f * 0.05f;
    if (trapToken >= 0) {
      // Deterministic argmax trap: lnfg=0, lnfb=1 => lnf is the all-ones
      // vector, so logits[o] = rowsum(wte[o]); pick one winner.
      const std::size_t lnfg = wteCount + static_cast<std::size_t>(spec.maxCtx) * d +
                               static_cast<std::size_t>(spec.nLayer) * layerFloats;
      const std::size_t lnfb = lnfg + d;
      if (i < wteCount) {
        const std::size_t row = i / d;
        f = (row == static_cast<std::size_t>(trapToken)) ? 0.5f : 0.0f;
      } else if (i >= lnfg && i < lnfb) {
        f = 0.0f;
      } else if (i >= lnfb) {
        f = 1.0f;
      }
    }
    putF32(&out, f);
  }
  return out;
}

std::string writeTiny(const std::string& name, const TinySpec& spec,
                      std::uint64_t seed = 7, int trapToken = -1) {
  const std::string path = kimia::test::tmpPath(name);
  const std::vector<unsigned char> bytes = kaiBytes(spec, seed, trapToken);
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  return path;
}

bool loads(Model* model, const std::string& path) {
  std::string error;
  return model->loadTask(Task::Code, path, &error) && error.empty();
}

bool rejects(const std::vector<unsigned char>& bytes, const char* why) {
  const std::string path = kimia::test::tmpPath("assistant_reject.kai");
  {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
  }
  Model model;
  std::string error;
  const bool ok = model.loadTask(Task::Code, path, &error);
  static_cast<void>(why);
  return !ok && !error.empty() && !model.isLoaded();
}
}  // namespace

KIMIA_TEST(assistant_dormant_until_loaded) {
  Model model;
  KIMIA_REQUIRE(!model.isLoaded());
  KIMIA_REQUIRE(model.residentBytes() == 0U);
  KIMIA_REQUIRE(model.vocabSize() == 0U);
  KIMIA_REQUIRE(model.paramCount() == 0U);
  KIMIA_REQUIRE(model.tokenize("a\n").empty());
  KIMIA_REQUIRE(model.decode({3}).empty());
  std::string error;
  std::vector<float> logits;
  KIMIA_REQUIRE(!model.lastLogits("a", &logits, &error));
  KIMIA_REQUIRE(error == "no model loaded");
  const GenerateOptions options;
  KIMIA_REQUIRE(model.generate("a", options, &error).empty());
  KIMIA_REQUIRE(error == "no model loaded");
}

KIMIA_TEST(assistant_kai1_strict_loader) {
  const TinySpec spec;
  Model model;
  KIMIA_REQUIRE(loads(&model, writeTiny("assistant_ok.kai", spec)));
  KIMIA_REQUIRE(model.isLoaded());
  KIMIA_REQUIRE(model.vocabSize() == spec.vocab);
  KIMIA_REQUIRE(model.task() == Task::Code);
  const std::size_t d = spec.dModel;
  const std::size_t expected = spec.vocab * d + spec.maxCtx * d +
                               spec.nLayer * (12 * d * d + 13 * d) + 2 * d;
  KIMIA_REQUIRE(model.paramCount() == expected);
  KIMIA_REQUIRE(model.residentBytes() > expected * sizeof(float));

  std::vector<unsigned char> good = kaiBytes(spec);
  std::vector<unsigned char> bad = good;
  bad[0] = 'X';
  KIMIA_REQUIRE(rejects(bad, "bad magic"));
  bad = good;
  bad[4] = 2;
  KIMIA_REQUIRE(rejects(bad, "bad version"));
  bad = good;
  bad.resize(good.size() - 4);
  KIMIA_REQUIRE(rejects(bad, "truncated weights"));
  bad = good;
  bad.push_back(0);
  KIMIA_REQUIRE(rejects(bad, "trailing bytes"));
  bad = good;
  bad.resize(20);
  KIMIA_REQUIRE(rejects(bad, "truncated vocab"));
  {  // bad specials: swap "<bos>" bytes with garbage
    std::vector<unsigned char> swap = good;
    for (std::size_t i = 28; i < 28 + 5; ++i) swap[i] = static_cast<unsigned char>('z');
    KIMIA_REQUIRE(rejects(swap, "bad specials"));
  }
  KIMIA_REQUIRE(!loads(&model, kimia::test::tmpPath("assistant_missing.kai")));
  KIMIA_REQUIRE(!model.isLoaded());
}

KIMIA_TEST(assistant_tokenizer_normalize) {
  const TinySpec spec;
  Model model;
  KIMIA_REQUIRE(loads(&model, writeTiny("assistant_tok.kai", spec)));
  // \r\n and \r normalize to \n before splitting.
  KIMIA_REQUIRE(model.tokenize("a\r\nb") == model.tokenize("a\nb"));
  KIMIA_REQUIRE(model.tokenize("a\rb") == model.tokenize("a\nb"));
  // Roundtrip is byte-exact for in-vocab text.
  const std::string text = "a\nb;";
  KIMIA_REQUIRE(model.decode(model.tokenize(text)) == text);
  KIMIA_REQUIRE(model.decode(model.tokenize("12")) == "12");
  // Word runs swallow digits: "b12" is ONE word token (like the regex),
  // so it maps to a single <unk> here instead of "b" + "12".
  KIMIA_REQUIRE(model.tokenize("b12") == std::vector<std::uint32_t>{2});
  // Unknown surface forms map to <unk> and decode back to its literal.
  KIMIA_REQUIRE(model.tokenize("zz") == std::vector<std::uint32_t>{2});
  KIMIA_REQUIRE(model.decode(model.tokenize("zz")) == "<unk>");
  // Longest-match runs: "12" is one digit run; spaces collapse to one token.
  KIMIA_REQUIRE(model.tokenize("a  b") == (std::vector<std::uint32_t>{3, 2, 4}) ||
                model.tokenize("a  b").size() == 3U);
}

KIMIA_TEST(assistant_generate_determinism) {
  const TinySpec spec;
  Model model;
  KIMIA_REQUIRE(loads(&model, writeTiny("assistant_gen.kai", spec)));
  GenerateOptions greedy;
  greedy.maxTokens = 5;
  greedy.temperature = 0.0f;
  const std::string out1 = model.generate("a", greedy);
  const std::string out2 = model.generate("a", greedy);
  KIMIA_REQUIRE(out1 == out2);
  greedy.seed = 42;  // greedy ignores the seed
  KIMIA_REQUIRE(model.generate("a", greedy) == out1);

  GenerateOptions sampled;
  sampled.maxTokens = 5;
  sampled.temperature = 0.9f;
  sampled.seed = 7;
  const std::string s1 = model.generate("a", sampled);
  sampled.seed = 7;
  KIMIA_REQUIRE(model.generate("a", sampled) == s1);

  // Prefix consistency: more tokens never rewrite the beginning.
  GenerateOptions three = greedy;
  three.maxTokens = 3;
  const std::string out3 = model.generate("a", three);
  KIMIA_REQUIRE(out1.size() >= out3.size());
  KIMIA_REQUIRE(out1.compare(0, out3.size(), out3) == 0);

  GenerateOptions zero;
  zero.maxTokens = 0;
  KIMIA_REQUIRE(model.generate("a", zero).empty());
}

KIMIA_TEST(assistant_generate_eos_stop) {
  const TinySpec spec;
  // Trap the argmax on <eos> (id 1): generation must stop immediately and
  // emit nothing.
  Model eosModel;
  KIMIA_REQUIRE(loads(&eosModel, writeTiny("assistant_eos.kai", spec, 7, 1)));
  GenerateOptions greedy;
  greedy.maxTokens = 10;
  KIMIA_REQUIRE(eosModel.generate("a", greedy).empty());
  // Trap the argmax on "a" (id 3): exactly maxTokens copies come out.
  Model aModel;
  KIMIA_REQUIRE(loads(&aModel, writeTiny("assistant_a.kai", spec, 7, 3)));
  const std::string out = aModel.generate("b", greedy);
  KIMIA_REQUIRE(out == "aaaaaaaaaa");
}

KIMIA_TEST(assistant_task_isolation) {
  const TinySpec spec;
  const std::string path = writeTiny("assistant_task.kai", spec);
  Model model;
  std::string error;
  KIMIA_REQUIRE(model.loadTask(Task::Build, path, &error));
  KIMIA_REQUIRE(model.task() == Task::Build);
  KIMIA_REQUIRE(kimia::assistant::taskName(model.task()) == std::string("build"));
  const std::size_t resident = model.residentBytes();
  KIMIA_REQUIRE(resident > 0U);
  // Loading another task replaces the resident parameters entirely.
  KIMIA_REQUIRE(model.loadTask(Task::Docs, path, &error));
  KIMIA_REQUIRE(model.task() == Task::Docs);
  KIMIA_REQUIRE(model.residentBytes() == resident);
  model.unload();
  KIMIA_REQUIRE(!model.isLoaded());
  KIMIA_REQUIRE(model.residentBytes() == 0U);
}
