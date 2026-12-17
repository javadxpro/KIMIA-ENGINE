#!/usr/bin/env python3
"""Kimia Assistant — reference implementation (the spec the C++ engine module
mirrors): code-aware tokenizer + tiny decoder-only transformer + the KAI1
expert file format. Trained per task (code/docs/build); the engine loads one
task's parameters at a time on demand. Everything here is deterministic given
a seed: the same weights and prompt always produce the same text.

This file is the crosscheck reference: Tools/assistant_crosscheck dumps logits
from here and the C++ tool must agree within tolerance.

KAI1 layout (all little-endian):
  "KAI1" | u32 version=1 | u32 nLayer | u32 nHead | u32 dModel | u32 maxCtx
  | u32 vocabSize | vocabSize * { u16 byteLen, utf8 bytes }
  | f32 weights in fixed order:
      wte[vocab*d]  wpe[maxCtx*d]
      per layer: ln1g[d] ln1b[d] wqkv[d*3d] bqkv[3d] wproj[d*d] bproj[d]
                 ln2g[d] ln2b[d] w1[d*4d] b1[4d] w2[4d*d] b2[d]
      lnfg[d] lnfb[d]
  The output head is tied to wte (logits = x @ wte.T).
"""
import math
import re
import struct
import sys

import numpy as np

SPECIALS = ["<bos>", "<eos>", "<unk>"]
EPS = 1e-5

# ---------------------------------------------------------------------------
# Tokenizer — the regexes and ordering here define the exact split the C++
# tokenizer must reproduce. Input is normalized first: \r\n and \r become \n.
# ---------------------------------------------------------------------------

TOKEN_RE = re.compile(
    r"\n"                                  # each newline is one token
    r"|[ \t]+"                             # maximal run of spaces/tabs
    r"|[A-Za-z_\u00A0-\uFFFF][A-Za-z0-9_\u00A0-\uFFFF]*"  # words/identifiers
    r"|[0-9]+"                             # number runs
    r"|."                                  # every other char on its own
)


def normalize(text):
    return text.replace("\r\n", "\n").replace("\r", "\n")


def split_tokens(text):
    return TOKEN_RE.findall(normalize(text))


class Tokenizer:
    def __init__(self, vocab):
        self.itos = list(vocab)
        self.stoi = {}
        for i, t in enumerate(self.itos):
            self.stoi.setdefault(t, i)   # first id wins duplicates (as C++)
        self.unk = self.stoi["<unk>"]

    def encode(self, text):
        return [self.stoi.get(t, self.unk) for t in split_tokens(text)]

    def decode(self, ids):
        # Literal concatenation of token strings (roundtrips in-vocab text
        # byte-for-byte; "<unk>" appears literally where OOV happened).
        return "".join(self.itos[i] for i in ids)


def build_vocab(texts, size):
    """Top-(size-3) tokens by (count desc, string asc); specials first."""
    counts = {}
    for text in texts:
        for t in split_tokens(text):
            counts[t] = counts.get(t, 0) + 1
    ranked = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
    vocab = list(SPECIALS)
    for token, _ in ranked:
        if len(vocab) >= size:
            break
        vocab.append(token)
    while len(vocab) < size:  # pad with synthetic entries (never matched)
        vocab.append("<pad:%d>" % len(vocab))
    return vocab


# ---------------------------------------------------------------------------
# Model — pre-LN GPT with tied head. f32 end to end.
# ---------------------------------------------------------------------------

def gelu(x):
    x3 = x * x * x
    u = 0.7978845608028654 * (x + 0.044715 * x3)   # sqrt(2/pi) folded
    return (0.5 * x) * (1.0 + np.tanh(u))


def layer_norm(x, gain, bias):
    mean = x.mean(axis=-1, keepdims=True)
    var = x.var(axis=-1, keepdims=True)
    return (x - mean) / np.sqrt(var + EPS) * gain + bias


def softmax(x):
    x = x - x.max(axis=-1, keepdims=True)
    e = np.exp(x)
    return e / e.sum(axis=-1, keepdims=True)


def forward_batch(params, cfg, x):
    """x: [B, T] int. Returns logits [B, T, vocab] plus a cache for backward.
    This batched path is THE definition of the model math (used by training,
    generation and crosscheck alike)."""
    b, t = x.shape
    d, n = cfg.d_model, cfg.n_head
    hd = d // n
    tok = params["wte"][x]                      # [B,T,d]
    pos = params["wpe"][:t][None, :, :]         # [1,T,d]
    h0 = tok + pos
    cache = {"x": x, "h0": h0, "layers": []}
    h = h0
    for layer in params["layers"]:
        entry = {}
        mu = h.mean(-1, keepdims=True)
        var = h.var(-1, keepdims=True)
        std = np.sqrt(var + EPS)
        hhat = (h - mu) / std
        entry["h"], entry["hhat"], entry["std"] = h, hhat, std
        ln1 = hhat * layer["ln1g"] + layer["ln1b"]
        entry["ln1"] = ln1
        qkv = ln1 @ layer["wqkv"] + layer["bqkv"]
        entry["qkv"] = qkv
        q = qkv[:, :, :d].reshape(b, t, n, hd).transpose(0, 2, 1, 3)
        k = qkv[:, :, d:2 * d].reshape(b, t, n, hd).transpose(0, 2, 1, 3)
        v = qkv[:, :, 2 * d:].reshape(b, t, n, hd).transpose(0, 2, 1, 3)
        scores = (q @ k.transpose(0, 1, 3, 2)) / math.sqrt(hd)   # [B,n,T,T]
        mask = np.triu(np.ones((t, t), dtype=bool), k=1)
        scores = np.where(mask[None, None], np.float32(-np.inf), scores)
        probs = softmax(scores)                 # [B,n,T,T]
        att = (probs @ v).transpose(0, 2, 1, 3).reshape(b, t, d)
        entry["probs"], entry["v"] = probs, v
        proj = att @ layer["wproj"] + layer["bproj"]
        entry["att"] = att
        h = h + proj
        entry["h2_pre"] = h
        mu2 = h.mean(-1, keepdims=True)
        var2 = h.var(-1, keepdims=True)
        std2 = np.sqrt(var2 + EPS)
        hhat2 = (h - mu2) / std2
        entry["h2"], entry["hhat2"], entry["std2"] = h, hhat2, std2
        ln2 = hhat2 * layer["ln2g"] + layer["ln2b"]
        entry["ln2"] = ln2
        z1 = ln2 @ layer["w1"] + layer["b1"]
        a1 = gelu(z1).astype(h.dtype)
        entry["z1"], entry["a1"] = z1, a1
        h = h + a1 @ layer["w2"] + layer["b2"]
        cache["layers"].append(entry)
    mu = h.mean(-1, keepdims=True)
    var = h.var(-1, keepdims=True)
    std = np.sqrt(var + EPS)
    hhat = (h - mu) / std
    cache["hf"], cache["hhatf"], cache["stdf"] = h, hhat, std
    lnf = hhat * params["lnfg"] + params["lnfb"]
    cache["lnf"] = lnf
    logits = lnf @ params["wte"].T
    return logits, cache


class Config:
    def __init__(self, n_layer=2, n_head=4, d_model=96, max_ctx=128, vocab=3072):
        self.n_layer = n_layer
        self.n_head = n_head
        self.d_model = d_model
        self.max_ctx = max_ctx
        self.vocab = vocab

    @property
    def n_params(self):
        d = self.d_model
        return (self.vocab * d + self.max_ctx * d + self.n_layer *
                (2 * d + d * 3 * d + 3 * d + d * d + d + 2 * d + d * 4 * d +
                 4 * d + 4 * d * d + d) + 2 * d)


def make_weights(cfg, seed):
    """Deterministic init given the seed (numpy RandomState). Per-side seeded
    models are each self-consistent; crosscheck compares C++ vs Python on
    SAVED KAI1 files, not on random draws."""
    rng = np.random.RandomState(seed)
    d = cfg.d_model

    def w(*shape):
        return (rng.randn(*shape) * 0.02).astype(np.float32)

    def zeros(*shape):
        return np.zeros(shape, dtype=np.float32)

    def ones(*shape):
        return np.ones(shape, dtype=np.float32)

    params = {"wte": w(cfg.vocab, d), "wpe": w(cfg.max_ctx, d), "layers": []}
    for _ in range(cfg.n_layer):
        params["layers"].append({
            "ln1g": ones(d), "ln1b": zeros(d),
            "wqkv": w(d, 3 * d), "bqkv": zeros(3 * d),
            "wproj": w(d, d), "bproj": zeros(d),
            "ln2g": ones(d), "ln2b": zeros(d),
            "w1": w(d, 4 * d), "b1": zeros(4 * d),
            "w2": w(4 * d, d), "b2": zeros(d),
        })
    params["lnfg"] = ones(d)
    params["lnfb"] = zeros(d)
    return params


def forward(params, cfg, ids):
    """Returns logits [T, vocab] for the token sequence `ids` (list of int).
    Delegates to the batched implementation so this file has exactly one
    definition of the math. Causal: position i attends to j <= i only."""
    x = np.asarray(ids, dtype=np.int64)[None, :]
    logits, _cache = forward_batch(params, cfg, x)
    return logits[0]


# ---------------------------------------------------------------------------
# KAI1 file format
# ---------------------------------------------------------------------------

WEIGHT_ORDER_BASE = ["wte", "wpe"]
WEIGHT_ORDER_LAYER = ["ln1g", "ln1b", "wqkv", "bqkv", "wproj", "bproj",
                      "ln2g", "ln2b", "w1", "b1", "w2", "b2"]
WEIGHT_ORDER_TAIL = ["lnfg", "lnfb"]


def flatten(params, cfg):
    out = []
    out.append(params["wte"].reshape(-1))
    out.append(params["wpe"].reshape(-1))
    for layer in params["layers"]:
        for name in WEIGHT_ORDER_LAYER:
            out.append(layer[name].reshape(-1))
    out.append(params["lnfg"].reshape(-1))
    out.append(params["lnfb"].reshape(-1))
    return np.concatenate(out).astype(np.float32)


def unflatten(flat, cfg):
    d = cfg.d_model
    flat = np.asarray(flat)  # dtype-preserving (f32 for files, f64 for gradcheck)
    pos = 0

    def take(*shape):
        nonlocal pos
        size = int(np.prod(shape))
        chunk = flat[pos:pos + size].reshape(shape)
        pos += size
        return chunk

    params = {"wte": take(cfg.vocab, d), "wpe": take(cfg.max_ctx, d), "layers": []}
    for _ in range(cfg.n_layer):
        params["layers"].append({
            "ln1g": take(d), "ln1b": take(d),
            "wqkv": take(d, 3 * d), "bqkv": take(3 * d),
            "wproj": take(d, d), "bproj": take(d),
            "ln2g": take(d), "ln2b": take(d),
            "w1": take(d, 4 * d), "b1": take(4 * d),
            "w2": take(4 * d, d), "b2": take(d),
        })
    params["lnfg"] = take(d)
    params["lnfb"] = take(d)
    assert pos == flat.size, "weight size mismatch"
    return params


def save_kai1(path, cfg, vocab, params, task=""):
    blob = [b"KAI1", struct.pack("<5I", 1, cfg.n_layer, cfg.n_head, cfg.d_model,
                                 cfg.max_ctx),
            struct.pack("<I", cfg.vocab)]
    for token in vocab:
        raw = token.encode("utf-8")
        blob.append(struct.pack("<H", len(raw)))
        blob.append(raw)
    flat = flatten(params, cfg)
    blob.append(flat.tobytes())  # numpy f32 is little-endian on CI hosts
    with open(path, "wb") as f:
        f.write(b"".join(blob))


def load_kai1(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"KAI1":
        raise ValueError("bad magic")
    version, n_layer, n_head, d_model, max_ctx = struct.unpack_from("<5I", data, 4)
    if version != 1:
        raise ValueError("bad version")
    (vocab_size,) = struct.unpack_from("<I", data, 24)
    cfg = Config(n_layer, n_head, d_model, max_ctx, vocab_size)
    pos = 28
    vocab = []
    for _ in range(vocab_size):
        (length,) = struct.unpack_from("<H", data, pos)
        pos += 2
        vocab.append(data[pos:pos + length].decode("utf-8"))
        pos += length
    n_floats = cfg.n_params
    need = n_floats * 4
    if len(data) != pos + need:
        raise ValueError("size mismatch")
    flat = np.frombuffer(data, dtype="<f4", count=n_floats, offset=pos).copy()
    return cfg, vocab, unflatten(flat, cfg)


# ---------------------------------------------------------------------------
# Generation — temperature 0 = greedy (lowest id wins ties); > 0 samples from
# the temperature-scaled distribution with a deterministic seeded RNG.
# ---------------------------------------------------------------------------

def generate(tok, params, cfg, prompt, max_tokens=64, temperature=0.0, seed=0):
    ids = tok.encode(prompt)
    if not ids:
        ids = [tok.stoi["<bos>"]]
    ids = ids[-cfg.max_ctx:]
    rng = np.random.RandomState(seed)
    out = list(ids)
    for _ in range(max_tokens):
        window = out[-cfg.max_ctx:]
        logits = forward(params, cfg, window)[-1].astype(np.float64)
        if temperature <= 0.0:
            nxt = int(np.argmax(logits))
        else:
            probs = softmax(logits / temperature)
            nxt = int(rng.choice(len(probs), p=probs))
        out.append(nxt)
        if nxt == tok.stoi["<eos>"]:
            break
    return out, tok.decode(out[len(ids):])
