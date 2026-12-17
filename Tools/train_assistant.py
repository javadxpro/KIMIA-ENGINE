#!/usr/bin/env python3
"""Trains the Kimia Assistant per-task experts (code / docs / build) on the
engine's own corpus only — no outside knowledge. Produces KAI1 expert files
for the C++ module (Engine/Assistant) and a metrics JSON.

Usage:
  python3 Tools/train_assistant.py --task code --steps 2500
  python3 Tools/train_assistant.py --task docs --steps 1500
  python3 Tools/train_assistant.py --task build --steps 800
  python3 Tools/train_assistant.py --gradcheck     # sanity: analytic vs numeric

Everything is deterministic given --seed (default 1337). The corpus slices:
  code  = Engine/** and Tests/** C++ sources (the engine's own code)
  docs  = Documentation/** markdown (the engine's own docs)
  build = CMakeLists.txt + Tools/** scripts (the engine's own tooling)
"""
import argparse
import json
import math
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from assistant_model import (Config, Tokenizer, build_vocab, flatten, forward,
                             forward_batch, generate, gelu, load_kai1,
                             make_weights, save_kai1, softmax, unflatten, EPS)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, ".local", "assistant-models")

# ---------------------------------------------------------------------------
# Corpus
# ---------------------------------------------------------------------------


def read_files(paths):
    chunks = []
    for path in paths:
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                chunks.append(f.read())
        except OSError:
            pass
    return "\n".join(chunks)


def corpus_for(task):
    if task == "code":
        paths = []
        for base in ("Engine", "Tests"):
            for dirpath, _dirs, files in os.walk(os.path.join(ROOT, base)):
                for name in files:
                    if name.endswith((".cpp", ".h")):
                        paths.append(os.path.join(dirpath, name))
        return read_files(sorted(paths))
    if task == "docs":
        paths = []
        for dirpath, _dirs, files in os.walk(os.path.join(ROOT, "Documentation")):
            for name in files:
                if name.endswith(".md"):
                    paths.append(os.path.join(dirpath, name))
        return read_files(sorted(paths))
    if task == "build":
        paths = [os.path.join(ROOT, "CMakeLists.txt")]
        tooling = os.path.join(ROOT, "Tools")
        for name in sorted(os.listdir(tooling)):
            if name.endswith((".py", ".sh")):
                paths.append(os.path.join(tooling, name))
        return read_files(paths)
    raise SystemExit("unknown task: " + task)


# ---------------------------------------------------------------------------
# Training
# ---------------------------------------------------------------------------


def ln_backward(ghat_scale, h, hhat, std, gain):
    """Given g (gradient w.r.t. ln output), returns grad w.r.t. h."""
    g = ghat_scale
    gb = g.sum(axis=(0, 1))
    gg = (g * hhat).sum(axis=(0, 1))
    gu = g * gain
    m1 = gu.mean(axis=-1, keepdims=True)
    m2 = (gu * hhat).mean(axis=-1, keepdims=True)
    gh = (gu - m1 - hhat * m2) / std
    return gh, gg, gb


def backward(params, cfg, cache, glogits):
    d, n = cfg.d_model, cfg.n_head
    hd = d // n
    grads = {"wte": np.zeros_like(params["wte"]), "wpe": np.zeros_like(params["wpe"]),
             "lnfg": np.zeros_like(params["lnfg"]), "lnfb": np.zeros_like(params["lnfb"]),
             "layers": []}
    for layer in params["layers"]:
        grads["layers"].append({k: np.zeros_like(layer[k]) for k in
                                ("ln1g", "ln1b", "wqkv", "bqkv", "wproj", "bproj",
                                 "ln2g", "ln2b", "w1", "b1", "w2", "b2")})

    # Head (tied): logits = lnf @ wte.T
    lnf = cache["lnf"]
    grads["wte"] += np.einsum("btv,btd->vd", glogits, lnf)
    gh = glogits @ params["wte"]                      # [B,T,d]
    gh, gg, gb = ln_backward(gh, cache["hf"], cache["hhatf"], cache["stdf"],
                             params["lnfg"])
    grads["lnfg"] += gg
    grads["lnfb"] += gb
    ghf = gh                                          # gradient w.r.t. final h

    for li in range(cfg.n_layer - 1, -1, -1):
        layer = params["layers"][li]
        grad = grads["layers"][li]
        entry = cache["layers"][li]
        # ffn: h = h2_pre + a1 @ w2 + b2 (ghf = dL/d(out) here)
        ga1 = ghf @ layer["w2"].T
        grad["w2"] += (entry["a1"].reshape(-1, entry["a1"].shape[-1]).T @
                       ghf.reshape(-1, ghf.shape[-1]))
        grad["b2"] += ghf.sum(axis=(0, 1))
        gz1 = ga1 * gelu_grad(entry["z1"])
        grad["w1"] = entry["ln2"].reshape(-1, entry["ln2"].shape[-1]).T @ gz1.reshape(-1, gz1.shape[-1])
        grad["b1"] += gz1.sum(axis=(0, 1))
        gh2 = gz1 @ layer["w1"].T
        g2, gg, gb = ln_backward(gh2, entry["h2"], entry["hhat2"], entry["std2"],
                                 layer["ln2g"])
        grad["ln2g"] += gg
        grad["ln2b"] += gb
        gx2 = g2 + ghf                                # residual past ffn
        # attention projection: x2 = h + att @ wproj + bproj (gx2 = dL/d(x2))
        gatt = gx2 @ layer["wproj"].T
        grad["wproj"] += (entry["att"].reshape(-1, entry["att"].shape[-1]).T @
                          gx2.reshape(-1, gx2.shape[-1]))
        grad["bproj"] += gx2.sum(axis=(0, 1))
        gx1 = gx2                                     # residual past attn
        # attention (layout [b,n,t,hd] as stored in the cache)
        b, t = gatt.shape[0], gatt.shape[1]
        gatt4 = gatt.reshape(b, t, n, hd).transpose(0, 2, 1, 3)   # [b,n,t,hd]
        probs, v = entry["probs"], entry["v"]                     # v [b,n,t,hd]
        gv = probs.transpose(0, 1, 3, 2) @ gatt4                  # [b,n,t,hd]
        gp = gatt4 @ v.transpose(0, 1, 3, 2)                      # [b,n,t,t]
        gs = probs * (gp - (probs * gp).sum(axis=-1, keepdims=True))
        qkv = entry["qkv"]
        q = qkv[:, :, :d].reshape(b, t, n, hd).transpose(0, 2, 1, 3)
        k = qkv[:, :, d:2 * d].reshape(b, t, n, hd).transpose(0, 2, 1, 3)
        scale = 1.0 / math.sqrt(hd)
        gq = (gs @ k) * scale                                     # [b,n,t,hd]
        gk = (gs.transpose(0, 1, 3, 2) @ q) * scale               # [b,n,t,hd]
        gqkv = np.concatenate([
            gq.transpose(0, 2, 1, 3).reshape(b, t, d),
            gk.transpose(0, 2, 1, 3).reshape(b, t, d),
            gv.transpose(0, 2, 1, 3).reshape(b, t, d)], axis=-1)
        grad["wqkv"] = entry["ln1"].reshape(-1, d).T @ gqkv.reshape(-1, 3 * d)
        grad["bqkv"] += gqkv.sum(axis=(0, 1))
        gh0 = gqkv @ layer["wqkv"].T
        g0, gg, gb = ln_backward(gh0, entry["h"], entry["hhat"], entry["std"],
                                 layer["ln1g"])
        grad["ln1g"] += gg
        grad["ln1b"] += gb
        ghf = g0 + gx1                                # residual into previous block

    # embeddings (tied head already accumulated into grads["wte"])
    x = cache["x"]
    np.add.at(grads["wte"], x.reshape(-1), ghf.reshape(-1, d))
    t = x.shape[1]
    grads["wpe"][:t] += ghf.sum(axis=0)
    return grads


def gelu_grad(x):
    c = math.sqrt(2.0 / math.pi)
    u = c * (x + 0.044715 * x * x * x)
    th = np.tanh(u)
    return (0.5 * (1.0 + th) + 0.5 * x * (1.0 - th * th) * c *
            (1.0 + 3.0 * 0.044715 * x * x)).astype(x.dtype)


# ---------------------------------------------------------------------------
# Training
# ---------------------------------------------------------------------------


class Adam:
    def __init__(self, params, lr=1e-3):
        self.lr = lr
        self.t = 0
        self.m = {k: np.zeros_like(v) for k, v in self._flat(params)}
        self.v = {k: np.zeros_like(v) for k, v in self._flat(params)}

    @staticmethod
    def _flat(params):
        items = [("wte", params["wte"]), ("wpe", params["wpe"]),
                 ("lnfg", params["lnfg"]), ("lnfb", params["lnfb"])]
        for li, layer in enumerate(params["layers"]):
            for k, v in layer.items():
                items.append(("L%d.%s" % (li, k), v))
        return items

    def step(self, params, grads, lr):
        self.t += 1
        b1, b2, eps = 0.9, 0.95, 1e-8
        for (key, p), (gkey, g) in zip(self._flat(params), self._flat(grads)):
            assert key == gkey
            self.m[key] = b1 * self.m[key] + (1 - b1) * g
            self.v[key] = b2 * self.v[key] + (1 - b2) * g * g
            mh = self.m[key] / (1 - b1 ** self.t)
            vh = self.v[key] / (1 - b2 ** self.t)
            np.subtract(p, lr * mh / (np.sqrt(vh) + eps), out=p)


def loss_and_grads(params, cfg, x, y):
    logits, cache = forward_batch(params, cfg, x)
    b, t, v = logits.shape
    flat = logits.reshape(-1, v)
    target = y.reshape(-1)
    m = flat.max(axis=1, keepdims=True)
    e = np.exp(flat - m)
    p = e / e.sum(axis=1, keepdims=True)
    nll = -np.log(p[np.arange(flat.shape[0]), target] + 1e-12).mean()
    g = p
    g[np.arange(flat.shape[0]), target] -= 1.0
    g /= flat.shape[0]
    grads = backward(params, cfg, cache, g.reshape(b, t, v).astype(logits.dtype))
    return float(nll), grads, p


def evaluate(params, cfg, tok, ids, batches=16):
    rng = np.random.RandomState(7)
    total, correct, count = 0.0, 0, 0
    for _ in range(batches):
        starts = rng.randint(0, len(ids) - cfg.max_ctx - 1, size=4)
        x = np.stack([ids[s:s + cfg.max_ctx] for s in starts])
        y = np.stack([ids[s + 1:s + cfg.max_ctx + 1] for s in starts])
        logits, _ = forward_batch(params, cfg, x)
        flat = logits.reshape(-1, logits.shape[-1])
        tgt = y.reshape(-1)
        m = flat.max(axis=1, keepdims=True)
        e = np.exp(flat - m)
        p = e / e.sum(axis=1, keepdims=True)
        total += float(-np.log(p[np.arange(flat.shape[0]), tgt] + 1e-12).sum())
        correct += int((flat.argmax(axis=1) == tgt).sum())
        count += tgt.size
    return math.exp(total / count), correct / count


def train(task, steps, seed):
    os.makedirs(OUT_DIR, exist_ok=True)
    text = corpus_for(task)
    print("[%s] corpus: %d chars" % (task, len(text)), flush=True)

    # Vocabulary is part of this task's own parameters: each expert carries
    # its own tokenizer table inside its KAI1 file (only the splitting rule
    # and the architecture are shared). This keeps e.g. Persian doc words
    # from losing all their vocab slots to code identifiers.
    vocab = build_vocab([text], 3072)
    tok = Tokenizer(vocab)
    ids_all = np.array(tok.encode(text), dtype=np.int64)
    split = max(1, int(len(ids_all) * 0.95))
    train_ids, valid_ids = ids_all[:split], ids_all[split:]
    oov = float((ids_all == tok.unk).mean())
    print("[%s] tokens: %d (train %d, valid %d, oov %.3f%%)" %
          (task, len(ids_all), len(train_ids), len(valid_ids), oov * 100), flush=True)

    cfg = Config()
    params = make_weights(cfg, seed)
    n_params = sum(v.size for v in [params["wte"], params["wpe"], params["lnfg"],
                                    params["lnfb"]] +
                   [t for l in params["layers"] for t in l.values()])
    print("[%s] model: %d params (%.2f MB fp32)" %
          (task, n_params, n_params * 4 / 1e6), flush=True)

    opt = Adam(params)
    rng = np.random.RandomState(seed + 1)
    history = []
    t0 = time.time()
    for step in range(1, steps + 1):
        starts = rng.randint(0, len(train_ids) - cfg.max_ctx - 1, size=4)
        x = np.stack([train_ids[s:s + cfg.max_ctx] for s in starts])
        y = np.stack([train_ids[s + 1:s + cfg.max_ctx + 1] for s in starts])
        frac = step / steps
        lr = 1e-3 * (0.1 + 0.9 * max(0.0, 1.0 - frac)) * \
            min(1.0, step / 100.0)          # warmup + linear decay
        nll, grads, _ = loss_and_grads(params, cfg, x, y)
        # grad clip
        total_norm = math.sqrt(sum(float((g.astype(np.float64) ** 2).sum())
                                   for g in [grads["wte"], grads["wpe"]] +
                                   [t for l in grads["layers"] for t in l.values()] +
                                   [grads["lnfg"], grads["lnfb"]]))
        if total_norm > 1.0:
            scale = 1.0 / total_norm
            for k in ("wte", "wpe", "lnfg", "lnfb"):
                grads[k] *= scale
            for layer in grads["layers"]:
                for k in layer:
                    layer[k] *= scale
        opt.step(params, grads, lr)
        if step % 250 == 0 or step == steps:
            ppl, top1 = evaluate(params, cfg, tok, valid_ids)
            elapsed = time.time() - t0
            history.append({"step": step, "train_nll": nll, "valid_ppl": ppl,
                            "valid_top1": top1, "lr": lr, "elapsed_s": round(elapsed, 1)})
            print("[%s] step %d/%d  nll %.3f  valid ppl %.2f  top1 %.3f  %.0fs" %
                  (task, step, steps, nll, ppl, top1, elapsed), flush=True)

    path = os.path.join(OUT_DIR, "%s.kai" % task)
    save_kai1(path, cfg, vocab, params)

    # Samples for the report (deterministic).
    prompts = {
        "code": ["  kimia::assets::", "KIMIA_REQUIRE(", "bool kimia::resizeImage("],
        "docs": ["## ", "موتور کیمیا ", "هدف: "],
        "build": ["add_library(kimia_", "target_link_libraries(", "export PYTHONPATH="],
    }[task]
    samples = []
    for prompt in prompts:
        _ids, greedy = generate(tok, params, cfg, prompt, max_tokens=48, temperature=0.0)
        _ids, warm = generate(tok, params, cfg, prompt, max_tokens=48, temperature=0.8,
                              seed=42)
        samples.append({"prompt": prompt, "greedy": greedy, "sample_t0.8": warm})

    metrics = {"task": task, "params": int(n_params), "tokens": int(len(ids_all)),
               "oov": oov, "steps": steps, "seed": seed, "history": history,
               "samples": samples, "wall_s": round(time.time() - t0, 1),
               "vocab_size": len(vocab)}
    with open(os.path.join(OUT_DIR, "%s.metrics.json" % task), "w",
              encoding="utf-8") as f:
        json.dump(metrics, f, ensure_ascii=False, indent=1)
    print("[%s] saved %s" % (task, path), flush=True)


def gradcheck():
    cfg = Config(n_layer=1, n_head=2, d_model=8, max_ctx=4, vocab=12)
    rng = np.random.RandomState(0)
    params = make_weights(cfg, 3)
    x = rng.randint(0, 12, size=(2, 4))
    y = rng.randint(0, 12, size=(2, 4))
    # float64 for the numeric comparison
    params = unflatten(flatten(params, cfg).astype(np.float64), cfg)
    nll, grads, _ = loss_and_grads(params, cfg, x, y)
    worst = 0.0
    checks = [("wte", params["wte"], grads["wte"]),
              ("wpe", params["wpe"], grads["wpe"]),
              ("L0.wqkv", params["layers"][0]["wqkv"], grads["layers"][0]["wqkv"]),
              ("L0.w1", params["layers"][0]["w1"], grads["layers"][0]["w1"]),
              ("L0.w2", params["layers"][0]["w2"], grads["layers"][0]["w2"]),
              ("lnfg", params["lnfg"], grads["lnfg"])]
    for name, p, g in checks:
        flat_p = p.reshape(-1)
        flat_g = g.reshape(-1)
        for idx in rng.choice(p.size, size=min(6, p.size), replace=False):
            eps = 1e-6
            orig = flat_p[idx]
            flat_p[idx] = orig + eps
            plus, _, _ = loss_and_grads(params, cfg, x, y)
            flat_p[idx] = orig - eps
            minus, _, _ = loss_and_grads(params, cfg, x, y)
            flat_p[idx] = orig
            numeric = (plus - minus) / (2 * eps)
            analytic = float(flat_g[idx])
            rel = abs(numeric - analytic) / max(1e-6, abs(numeric) + abs(analytic))
            worst = max(worst, rel)
            print("%-10s[%d] numeric %.6e analytic %.6e rel %.2e" %
                  (name, idx, numeric, analytic, rel))
    print("gradcheck worst relative error: %.3e" % worst)
    if worst > 1e-4:
        raise SystemExit("GRADCHECK FAILED")
    print("gradcheck OK")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--task", choices=["code", "docs", "build"])
    ap.add_argument("--steps", type=int, default=2000)
    ap.add_argument("--seed", type=int, default=1337)
    ap.add_argument("--gradcheck", action="store_true")
    args = ap.parse_args()
    if args.gradcheck:
        gradcheck()
    else:
        train(args.task, args.steps, args.seed)
