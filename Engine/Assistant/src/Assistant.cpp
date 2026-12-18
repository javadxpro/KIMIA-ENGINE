#include "kimia/Assistant.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace kimia::assistant {
namespace {

constexpr float kLnEps = 1e-5f;
constexpr float kAttnScale0 = 0.7978845608028654f;  // sqrt(2/pi)

float gelu(float x) {
  const float x3 = x * x * x;
  const float u = kAttnScale0 * (x + 0.044715f * x3);
  return 0.5f * x * (1.0f + std::tanh(u));
}

void layerNorm(const float* in, const float* gain, const float* bias,
               std::size_t d, float* out) {
  float mean = 0.0f;
  for (std::size_t i = 0; i < d; ++i) mean += in[i];
  mean /= static_cast<float>(d);
  float var = 0.0f;
  for (std::size_t i = 0; i < d; ++i) {
    const float diff = in[i] - mean;
    var += diff * diff;
  }
  var /= static_cast<float>(d);
  const float inv = 1.0f / std::sqrt(var + kLnEps);
  for (std::size_t i = 0; i < d; ++i) {
    out[i] = (in[i] - mean) * inv * gain[i] + bias[i];
  }
}

// Strict little-endian readers.
bool readU16(const std::vector<unsigned char>& b, std::size_t& pos,
             std::uint16_t* out) {
  if (pos + 2 > b.size()) return false;
  *out = static_cast<std::uint16_t>(static_cast<std::uint16_t>(b[pos]) |
                                    (static_cast<std::uint16_t>(b[pos + 1]) << 8));
  pos += 2;
  return true;
}
bool readU32(const std::vector<unsigned char>& b, std::size_t& pos,
             std::uint32_t* out) {
  if (pos + 4 > b.size()) return false;
  *out = static_cast<std::uint32_t>(b[pos]) |
         (static_cast<std::uint32_t>(b[pos + 1]) << 8) |
         (static_cast<std::uint32_t>(b[pos + 2]) << 16) |
         (static_cast<std::uint32_t>(b[pos + 3]) << 24);
  pos += 4;
  return true;
}

// ---------------------------------------------------------------------------
// Tokenizer — mirrors Tools/assistant_model.py exactly: normalize \r\n/\r to
// \n; then longest-match in this order at each codepoint: "\n", [ \t]+,
// word ([A-Za-z_\u00A0-\uFFFF][A-Za-z0-9_\u00A0-\uFFFF]*), [0-9]+, or a
// single codepoint. Word classes are capped at U+FFFF like the regex.
// ---------------------------------------------------------------------------

bool decodeUtf8(const std::string& s, std::size_t& pos, std::uint32_t* cp) {
  const unsigned char c0 = static_cast<unsigned char>(s[pos]);
  if (c0 < 0x80) {
    *cp = c0;
    pos += 1;
    return true;
  }
  std::size_t extra = 0;
  std::uint32_t value = 0;
  if ((c0 & 0xE0u) == 0xC0u) {
    extra = 1;
    value = c0 & 0x1Fu;
  } else if ((c0 & 0xF0u) == 0xE0u) {
    extra = 2;
    value = c0 & 0x0Fu;
  } else if ((c0 & 0xF8u) == 0xF0u) {
    extra = 3;
    value = c0 & 0x07u;
  } else {
    return false;
  }
  if (pos + extra >= s.size()) return false;
  for (std::size_t i = 1; i <= extra; ++i) {
    const unsigned char cx = static_cast<unsigned char>(s[pos + i]);
    if ((cx & 0xC0u) != 0x80u) return false;
    value = (value << 6) | (cx & 0x3Fu);
  }
  *cp = value;
  pos += extra + 1;
  return true;
}

bool isWordStart(std::uint32_t cp) {
  return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || cp == '_' ||
         (cp >= 0xA0 && cp <= 0xFFFF);
}
bool isWordCont(std::uint32_t cp) {
  return isWordStart(cp) || (cp >= '0' && cp <= '9');
}

std::vector<std::string> splitTokenStrings(const std::string& text) {
  std::string norm;
  norm.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
      norm.push_back('\n');
    } else {
      norm.push_back(c);
    }
  }
  std::vector<std::string> out;
  std::size_t pos = 0;
  while (pos < norm.size()) {
    std::uint32_t cp = 0;
    const std::size_t start = pos;
    if (!decodeUtf8(norm, pos, &cp)) {
      // Invalid byte: single-byte token, like regex "." on surrogate handling.
      out.push_back(std::string(1, norm[start]));
      pos = start + 1;
      continue;
    }
    if (cp == '\n') {
      out.emplace_back("\n");
    } else if (cp == ' ' || cp == '\t') {
      while (pos < norm.size()) {
        std::size_t peek = pos;
        std::uint32_t cp2 = 0;
        if (!decodeUtf8(norm, peek, &cp2)) break;
        if (cp2 != ' ' && cp2 != '\t') break;
        pos = peek;
      }
      out.push_back(norm.substr(start, pos - start));
    } else if (isWordStart(cp)) {
      while (pos < norm.size()) {
        std::size_t peek = pos;
        std::uint32_t cp2 = 0;
        if (!decodeUtf8(norm, peek, &cp2)) break;
        if (!isWordCont(cp2)) break;
        pos = peek;
      }
      out.push_back(norm.substr(start, pos - start));
    } else if (cp >= '0' && cp <= '9') {
      while (pos < norm.size()) {
        std::size_t peek = pos;
        std::uint32_t cp2 = 0;
        if (!decodeUtf8(norm, peek, &cp2)) break;
        if (cp2 < '0' || cp2 > '9') break;
        pos = peek;
      }
      out.push_back(norm.substr(start, pos - start));
    } else {
      out.push_back(norm.substr(start, pos - start));
    }
  }
  return out;
}

struct LayerPtrs {
  const float *ln1g = nullptr, *ln1b = nullptr, *wqkv = nullptr,
              *bqkv = nullptr, *wproj = nullptr, *bproj = nullptr,
              *ln2g = nullptr, *ln2b = nullptr, *w1 = nullptr, *b1 = nullptr,
              *w2 = nullptr, *b2 = nullptr;
};

std::uint64_t xorshift64(std::uint64_t& state) {
  state ^= state >> 12;
  state ^= state << 25;
  state ^= state >> 27;
  return state * 0x2545F4914F6CDD1DULL;
}

}  // namespace

const char* taskName(Task task) {
  switch (task) {
    case Task::Code: return "code";
    case Task::Docs: return "docs";
    case Task::Build: return "build";
  }
  return "unknown";
}

class Model::Impl {
public:
  Task task = Task::Code;
  std::uint32_t nLayer = 0, nHead = 0, dModel = 0, maxCtx = 0, vocabSize = 0;
  std::vector<std::string> itos;
  std::unordered_map<std::string, std::uint32_t> stoi;
  std::uint32_t unkId = 2, bosId = 0, eosId = 1;
  std::vector<float> data;
  const float* wte = nullptr;
  const float* wpe = nullptr;
  const float* lnfg = nullptr;
  const float* lnfb = nullptr;
  std::vector<LayerPtrs> layers;

  std::size_t paramCount() const { return data.size(); }

  std::size_t residentBytes() const {
    std::size_t bytes = data.size() * sizeof(float);
    for (const std::string& s : itos) bytes += s.size();
    return bytes;
  }

  std::vector<std::uint32_t> tokenize(const std::string& text) const {
    const std::vector<std::string> parts = splitTokenStrings(text);
    std::vector<std::uint32_t> ids;
    ids.reserve(parts.size());
    for (const std::string& part : parts) {
      const auto it = stoi.find(part);
      ids.push_back(it == stoi.end() ? unkId : it->second);
    }
    return ids;
  }

  std::string decode(const std::vector<std::uint32_t>& ids) const {
    std::string out;
    for (std::uint32_t id : ids) {
      if (id < itos.size()) out += itos[id];
    }
    return out;
  }

  // Forward over `ids`, writing the logits of every position into `scratch`
  // then copying the last row to `last`. `scratch` is reused to avoid churn.
  bool forward(const std::vector<std::uint32_t>& ids, std::vector<float>* last,
               std::string* error) const {
    const std::size_t d = dModel;
    const std::size_t n = nHead;
    const std::size_t hd = d / n;
    const std::size_t t = ids.size();
    if (t == 0 || t > maxCtx) {
      if (error) *error = "token count out of range";
      return false;
    }
    std::vector<float> x(t * d), att(t * d), scores(t), probs(t);
    for (std::size_t i = 0; i < t; ++i) {
      const float* emb = wte + static_cast<std::size_t>(ids[i]) * d;
      const float* pos = wpe + i * d;
      for (std::size_t j = 0; j < d; ++j) x[i * d + j] = emb[j] + pos[j];
    }
    std::vector<float> ln1(t * d), ln2(t * d), qkv(t * 3 * d), a1(t * 4 * d);
    for (std::size_t layer = 0; layer < nLayer; ++layer) {
      const LayerPtrs& L = layers[layer];
      // LN1 + qkv projection. Weight layout follows numpy row-major (in, out)
      // exactly like the KAI1 writer flattens it: W[j * outDim + o].
      for (std::size_t i = 0; i < t; ++i) {
        layerNorm(&x[i * d], L.ln1g, L.ln1b, d, &ln1[i * d]);
        for (std::size_t o = 0; o < 3 * d; ++o) {
          float sum = L.bqkv[o];
          for (std::size_t j = 0; j < d; ++j) {
            sum += ln1[i * d + j] * L.wqkv[j * 3 * d + o];
          }
          qkv[i * 3 * d + o] = sum;
        }
      }
      // Causal multi-head attention (softmax in f32).
      const float scale = 1.0f / std::sqrt(static_cast<float>(hd));
      for (std::size_t i = 0; i < t; ++i) {
        for (std::size_t h = 0; h < n; ++h) {
          const float* q = &qkv[i * 3 * d + h * hd];
          float maxScore = -std::numeric_limits<float>::infinity();
          for (std::size_t j = 0; j <= i; ++j) {
            const float* k = &qkv[j * 3 * d + d + h * hd];
            float dot = 0.0f;
            for (std::size_t r = 0; r < hd; ++r) dot += q[r] * k[r];
            dot *= scale;
            scores[j] = dot;
            if (dot > maxScore) maxScore = dot;
          }
          float denom = 0.0f;
          for (std::size_t j = 0; j <= i; ++j) {
            const float e = std::exp(scores[j] - maxScore);
            probs[j] = e;
            denom += e;
          }
          const float inv = 1.0f / denom;
          float* out = &att[i * d + h * hd];
          for (std::size_t r = 0; r < hd; ++r) out[r] = 0.0f;
          for (std::size_t j = 0; j <= i; ++j) {
            const float p = probs[j] * inv;
            const float* v = &qkv[j * 3 * d + 2 * d + h * hd];
            for (std::size_t r = 0; r < hd; ++r) out[r] += p * v[r];
          }
        }
      }
      // proj + residual.
      for (std::size_t i = 0; i < t; ++i) {
        for (std::size_t o = 0; o < d; ++o) {
          float sum = L.bproj[o];
          for (std::size_t j = 0; j < d; ++j) {
            sum += att[i * d + j] * L.wproj[j * d + o];
          }
          x[i * d + o] += sum;
        }
      }
      // LN2 + FFN + residual.
      for (std::size_t i = 0; i < t; ++i) {
        layerNorm(&x[i * d], L.ln2g, L.ln2b, d, &ln2[i * d]);
        float* z = &a1[i * 4 * d];
        for (std::size_t o = 0; o < 4 * d; ++o) {
          float sum = L.b1[o];
          for (std::size_t j = 0; j < d; ++j) {
            sum += ln2[i * d + j] * L.w1[j * 4 * d + o];
          }
          z[o] = gelu(sum);
        }
        for (std::size_t o = 0; o < d; ++o) {
          float sum = L.b2[o];
          for (std::size_t j = 0; j < 4 * d; ++j) {
            sum += z[j] * L.w2[j * d + o];
          }
          x[i * d + o] += sum;
        }
      }
    }
    // Final LN + tied head at the last position.
    std::vector<float> lnf(d);
    layerNorm(&x[(t - 1) * d], lnfg, lnfb, d, lnf.data());
    last->assign(vocabSize, 0.0f);
    for (std::size_t o = 0; o < vocabSize; ++o) {
      float sum = 0.0f;
      const float* w = wte + o * d;
      for (std::size_t j = 0; j < d; ++j) sum += lnf[j] * w[j];
      (*last)[o] = sum;
    }
    return true;
  }
};

Model::Model() : impl_(nullptr) {}
Model::~Model() { unload(); }

void Model::unload() {
  delete impl_;
  impl_ = nullptr;
}

Task Model::task() const {
  return impl_ ? impl_->task : Task::Code;
}

std::size_t Model::residentBytes() const {
  return impl_ ? impl_->residentBytes() : 0;
}

std::size_t Model::vocabSize() const {
  return impl_ ? impl_->vocabSize : 0;
}

std::size_t Model::paramCount() const {
  return impl_ ? impl_->paramCount() : 0;
}

std::vector<std::uint32_t> Model::tokenize(const std::string& text) const {
  if (!impl_) return {};
  return impl_->tokenize(text);
}

std::string Model::decode(const std::vector<std::uint32_t>& ids) const {
  if (!impl_) return {};
  return impl_->decode(ids);
}

bool Model::loadTask(Task task, const std::string& path, std::string* error) {
  unload();
  auto fail = [error](const char* msg) {
    if (error) *error = msg;
    return false;
  };
  FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) return fail("cannot open expert file");
  std::vector<unsigned char> bytes;
  {
    unsigned char chunk[65536];
    std::size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0) {
      bytes.insert(bytes.end(), chunk, chunk + got);
    }
  }
  std::fclose(file);

  if (bytes.size() < 28 || bytes[0] != 'K' || bytes[1] != 'A' || bytes[2] != 'I' ||
      bytes[3] != '1') {
    return fail("bad magic");
  }
  std::size_t pos = 4;
  std::uint32_t version = 0, nLayer = 0, nHead = 0, dModel = 0, maxCtx = 0,
                vocabSize = 0;
  if (!readU32(bytes, pos, &version) || version != 1)
    return fail("bad version");
  if (!readU32(bytes, pos, &nLayer) || !readU32(bytes, pos, &nHead) ||
      !readU32(bytes, pos, &dModel) || !readU32(bytes, pos, &maxCtx) ||
      !readU32(bytes, pos, &vocabSize)) {
    return fail("truncated header");
  }
  if (nLayer == 0 || nLayer > 64 || nHead == 0 || dModel == 0 ||
      dModel % nHead != 0 || maxCtx == 0 || maxCtx > 16384 ||
      vocabSize < 3 || vocabSize > 1u << 20) {
    return fail("dims out of range");
  }
  auto impl = new Impl();
  impl->task = task;
  impl->nLayer = nLayer;
  impl->nHead = nHead;
  impl->dModel = dModel;
  impl->maxCtx = maxCtx;
  impl->vocabSize = vocabSize;
  impl->itos.reserve(vocabSize);
  for (std::uint32_t i = 0; i < vocabSize; ++i) {
    std::uint16_t len = 0;
    if (!readU16(bytes, pos, &len) || pos + len > bytes.size()) {
      delete impl;
      return fail("truncated vocab");
    }
    impl->itos.emplace_back(reinterpret_cast<const char*>(&bytes[pos]), len);
    pos += len;
  }
  if (impl->itos[0] != "<bos>" || impl->itos[1] != "<eos>" ||
      impl->itos[2] != "<unk>") {
    delete impl;
    return fail("bad specials");
  }
  const std::size_t d = dModel;
  const std::size_t layerFloats = 12 * d * d + 13 * d;
  const std::size_t totalFloats =
      static_cast<std::size_t>(vocabSize) * d + static_cast<std::size_t>(maxCtx) * d +
      static_cast<std::size_t>(nLayer) * layerFloats + 2 * d;
  if (bytes.size() != pos + totalFloats * sizeof(float)) {
    delete impl;
    return fail("weight size mismatch");
  }
  impl->data.resize(totalFloats);
  std::memcpy(impl->data.data(), &bytes[pos], totalFloats * sizeof(float));

  const float* cursor = impl->data.data();
  impl->wte = cursor;
  cursor += static_cast<std::size_t>(vocabSize) * d;
  impl->wpe = cursor;
  cursor += static_cast<std::size_t>(maxCtx) * d;
  impl->layers.resize(nLayer);
  for (std::uint32_t li = 0; li < nLayer; ++li) {
    LayerPtrs& L = impl->layers[li];
    L.ln1g = cursor; cursor += d;
    L.ln1b = cursor; cursor += d;
    L.wqkv = cursor; cursor += 3 * d * d;
    L.bqkv = cursor; cursor += 3 * d;
    L.wproj = cursor; cursor += d * d;
    L.bproj = cursor; cursor += d;
    L.ln2g = cursor; cursor += d;
    L.ln2b = cursor; cursor += d;
    L.w1 = cursor; cursor += 4 * d * d;
    L.b1 = cursor; cursor += 4 * d;
    L.w2 = cursor; cursor += 4 * d * d;
    L.b2 = cursor; cursor += d;
  }
  impl->lnfg = cursor; cursor += d;
  impl->lnfb = cursor; cursor += d;

  impl->stoi.reserve(vocabSize * 2);
  for (std::uint32_t i = 0; i < vocabSize; ++i) {
    impl->stoi.emplace(impl->itos[i], i);  // first id wins duplicates
  }
  impl->bosId = 0;
  impl->eosId = 1;
  impl->unkId = 2;
  impl_ = impl;
  return true;
}

bool Model::lastLogits(const std::string& prompt, std::vector<float>* logits,
                       std::string* error) const {
  if (!impl_) {
    if (error) *error = "no model loaded";
    return false;
  }
  std::vector<std::uint32_t> ids = impl_->tokenize(prompt);
  if (ids.empty()) ids.push_back(impl_->bosId);
  if (ids.size() > impl_->maxCtx) {
    ids.erase(ids.begin(), ids.end() - impl_->maxCtx);
  }
  return impl_->forward(ids, logits, error);
}

std::string Model::generate(const std::string& prompt,
                            const GenerateOptions& options,
                            std::string* error) const {
  if (!impl_) {
    if (error) *error = "no model loaded";
    return {};
  }
  std::vector<std::uint32_t> ids = impl_->tokenize(prompt);
  if (ids.empty()) ids.push_back(impl_->bosId);
  if (ids.size() > impl_->maxCtx) {
    ids.erase(ids.begin(), ids.end() - impl_->maxCtx);
  }
  std::uint64_t state =
      options.seed != 0 ? options.seed : 0x9E3779B97F4A7C15ULL;
  const double temp = static_cast<double>(options.temperature);
  std::vector<float> logits;
  std::vector<std::uint32_t> out;
  for (std::uint32_t step = 0; step < options.maxTokens; ++step) {
    std::vector<std::uint32_t> window = ids;
    if (window.size() > impl_->maxCtx) {
      window.erase(window.begin(), window.end() - impl_->maxCtx);
    }
    if (!impl_->forward(window, &logits, error)) return {};
    std::uint32_t next = 0;
    if (options.temperature <= 0.0f) {
      float best = -std::numeric_limits<float>::infinity();
      for (std::uint32_t i = 0; i < impl_->vocabSize; ++i) {
        if (logits[i] > best) {  // strict: lowest id wins ties
          best = logits[i];
          next = i;
        }
      }
    } else {
      // Inverse-CDF sampling over softmax(logits / T) in f64.
      double maxScore = -std::numeric_limits<double>::infinity();
      for (std::uint32_t i = 0; i < impl_->vocabSize; ++i) {
        const double s = static_cast<double>(logits[i]) / temp;
        if (s > maxScore) maxScore = s;
      }
      double denom = 0.0;
      for (std::uint32_t i = 0; i < impl_->vocabSize; ++i) {
        denom += std::exp(static_cast<double>(logits[i]) / temp - maxScore);
      }
      const double u =
          static_cast<double>(xorshift64(state) >> 11) *
          (1.0 / 9007199254740992.0);  // [0,1)
      double cdf = 0.0;
      next = impl_->vocabSize - 1;
      for (std::uint32_t i = 0; i < impl_->vocabSize; ++i) {
        cdf += std::exp(static_cast<double>(logits[i]) / temp - maxScore) / denom;
        if (cdf > u) {
          next = i;
          break;
        }
      }
    }
    if (next == impl_->eosId) break;
    ids.push_back(next);
    out.push_back(next);
  }
  return impl_->decode(out);
}

}  // namespace kimia::assistant
