#!/usr/bin/env python3
"""Crosscheck dump: computes tokenizer + logits + greedy-generation
expectations from a KAI1 expert file using the Python reference, for the C++
tool (WorkshopTrials/performance/kimia-assistant/crosscheck_assistant.cpp) to
recompute with the engine module and compare.

Usage:
  python3 Tools/assistant_crosscheck.py probe  --out probe.kai     # random weights, real vocab
  python3 Tools/assistant_crosscheck.py dump   --model X.kai --out expect.txt
  # then: crosscheck_assistant X.kai expect.txt

Expectation file format (KIMIA-CROSSCHECK-1), one record per line:
  TOK <hex-utf8-text> <id> <id> ...
  LOG <hex-utf8-text> <v space-separated f32 logits of the last position>
  GREEDY <hex-utf8-text> <maxTokens> <hex-utf8-output>
  COUNTS tok=<n> log=<n> greedy=<n>
Sampling is intentionally not crosschecked: the C++ side uses a xorshift64*
RNG while numpy has its own; each side is self-deterministic instead.
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from assistant_model import (Config, Tokenizer, build_vocab, generate,
                             load_kai1, make_weights, save_kai1, forward_batch)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def union_texts():
    chunks = []
    for base in ("Engine", "Tests"):
        for dirpath, _dirs, files in os.walk(os.path.join(ROOT, base)):
            for name in sorted(files):
                if name.endswith((".cpp", ".h")):
                    with open(os.path.join(dirpath, name), "r",
                              encoding="utf-8", errors="replace") as f:
                        chunks.append(f.read())
    for dirpath, _dirs, files in os.walk(os.path.join(ROOT, "Documentation")):
        for name in sorted(files):
            if name.endswith(".md"):
                with open(os.path.join(dirpath, name), "r",
                          encoding="utf-8", errors="replace") as f:
                    chunks.append(f.read())
    chunks.append(open(os.path.join(ROOT, "CMakeLists.txt")).read())
    return "\n".join(chunks)


PROMPTS = [
    "kimia::assets::",
    "KIMIA_REQUIRE(",
    "float 3.14;",
    "a\r\nb",
    "سلام کیمیا",
    "  \t\t",
    "",
    "b12",
    "target_link_libraries(",
    "## موتور کیمیا",
    "x " * 120,         # 240 tokens: longer than maxCtx, exercises truncation
]


def hexof(text):
    # "-" stands for the empty string (an empty hex field would vanish in the
    # C++ tool's whitespace splitting).
    return text.encode("utf-8").hex() or "-"


def last_logits(tok, params, cfg, prompt):
    ids = tok.encode(prompt)
    if not ids:
        ids = [tok.stoi["<bos>"]]
    if len(ids) > cfg.max_ctx:
        ids = ids[-cfg.max_ctx:]
    x = np.asarray(ids, dtype=np.int64)[None, :]
    logits, _ = forward_batch(params, cfg, x)
    return logits[0, -1].astype(np.float64)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["probe", "dump"])
    ap.add_argument("--model")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    if args.mode == "probe":
        vocab = build_vocab([union_texts()], 3072)
        cfg = Config()
        params = make_weights(cfg, 42)   # deterministic random weights
        save_kai1(args.out, cfg, vocab, params)
        print("probe model written:", args.out)
        return

    cfg, vocab, params = load_kai1(args.model)
    tok = Tokenizer(vocab)
    lines = ["KIMIA-CROSSCHECK-1"]
    n_tok = n_log = n_greedy = 0
    for prompt in PROMPTS:
        ids = tok.encode(prompt)
        lines.append("TOK %s %s" % (hexof(prompt), " ".join(str(i) for i in ids)))
        n_tok += 1
    for prompt in PROMPTS:
        logits = last_logits(tok, params, cfg, prompt)
        lines.append("LOG %s %s" % (hexof(prompt),
                                    " ".join("%.6f" % v for v in logits)))
        n_log += 1
    for prompt in PROMPTS:
        _ids, out = generate(tok, params, cfg, prompt, max_tokens=24,
                             temperature=0.0)
        lines.append("GREEDY %s 24 %s" % (hexof(prompt), hexof(out)))
        n_greedy += 1
    lines.append("COUNTS tok=%d log=%d greedy=%d" % (n_tok, n_log, n_greedy))
    with open(args.out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("expectations written:", args.out)


if __name__ == "__main__":
    main()
