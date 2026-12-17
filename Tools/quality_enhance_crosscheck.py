#!/usr/bin/env python3
"""Independent reference for the Kimia quality enhancer (contrast-adaptive
sharpening) + crosscheck case generator.

This implements the spec documented in
Engine/Graphics/include/kimia/QualityEnhance.h directly from that text (not
from the C++ source), in plain Python floats (f64), so the crosscheck tool
(WorkshopTrials/performance/kimia-quality-enhance/crosscheck_quality.cpp)
can compare the engine output byte-for-byte against it.

Usage:
  python3 Tools/quality_enhance_crosscheck.py gen --out-dir DIR
  # then: crosscheck_quality DIR/manifest.txt

Cases are deterministic; synthetic pixels use a local LCG with fixed seed.
Real-content cases decode Tests/assets PNGs through Pillow.
"""
import argparse
import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# --- The spec (from QualityEnhance.h), implemented independently -----------

def peak_of(sharpness):
    if not (0.0 <= sharpness <= 1.0):
        return 0.0
    return -1.0 / (8.0 - 3.0 * sharpness)


def clamp01(v):
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def enhance(pixels, width, height, channels, sharpness):
    """pixels: flat list of bytes (row-major). Returns a new flat list."""
    assert channels in (3, 4)
    peak = peak_of(sharpness)

    def sample(x, y, ch):
        if x < 0:
            x = 0
        if x >= width:
            x = width - 1
        if y < 0:
            y = 0
        if y >= height:
            y = height - 1
        return pixels[(y * width + x) * channels + ch] / 255.0

    out = list(pixels)
    for y in range(height):
        for x in range(width):
            b = [sample(x, y - 1, c) for c in range(3)]
            d = [sample(x - 1, y, c) for c in range(3)]
            e = [sample(x, y, c) for c in range(3)]
            f = [sample(x + 1, y, c) for c in range(3)]
            h = [sample(x, y + 1, c) for c in range(3)]
            amp = []
            for c in range(3):
                five = [b[c], d[c], e[c], f[c], h[c]]
                mn = min(five)
                mx = max(five)
                if mx == 0.0:
                    amp.append(0.0)
                else:
                    amp.append(math.sqrt(clamp01(min(mn, 1.0 - mx) / mx)))
            weight = amp[1] * peak          # green channel drives the weight
            denominator = 1.0 + 4.0 * weight
            for c in range(3):
                total = b[c] + d[c] + f[c] + h[c]   # left-to-right
                value = clamp01((total * weight + e[c]) / denominator)
                out[(y * width + x) * channels + c] = math.floor(value * 255.0 + 0.5)
    return out


# --- Deterministic case generation -----------------------------------------

def lcg(seed):
    state = seed

    def nxt():
        nonlocal state
        state = (state * 6364136223846793005 + 1442695040888963407) % (1 << 64)
        return (state >> 33) & 0xFFFFFFFF

    return nxt


def flat(width, height, channels, value, alpha=255):
    px = []
    for _ in range(width * height):
        for c in range(channels):
            px.append(value if c < 3 else alpha)
    return px


def step(width, height, channels, left, right, horizontal=True):
    px = []
    for y in range(height):
        for x in range(width):
            v = right if (x if horizontal else y) >= (width if horizontal else height) // 2 else left
            for c in range(channels):
                px.append(v if c < 3 else 255)
    return px


def ramp(width, height, channels):
    px = []
    for y in range(height):
        for x in range(width):
            v = (x * 255) // max(1, width - 1)
            g = (y * 255) // max(1, height - 1)
            for c in range(channels):
                px.append([v, g, 255 - v, 255][c])
    return px


def noise(width, height, channels, seed):
    rnd = lcg(seed)
    px = []
    for _ in range(width * height):
        for c in range(channels):
            px.append(rnd() % 256 if c < 3 else 255)
    return px


def photo_like(width, height, channels):
    rnd = lcg(99)
    px = []
    for y in range(height):
        for x in range(width):
            wave = 0.5 + 0.5 * math.sin(x * 0.11) * math.cos(y * 0.07)
            for c in range(channels):
                if c < 3:
                    base = [180 * wave, 90 + 120 * (1 - wave), 220 * wave * wave][c]
                    px.append(max(0, min(255, int(base) + (rnd() % 9) - 4)))
                else:
                    px.append(255)
    return px


def checker(width, height, channels):
    px = []
    for y in range(height):
        for x in range(width):
            v = 255 if ((x ^ y) & 1) else 0
            for c in range(channels):
                px.append(v if c < 3 else 255)
    return px


def load_png(path):
    from PIL import Image
    img = Image.open(path).convert("RGB")
    return list(img.tobytes()), img.width, img.height, 3


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["gen"])
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    out_dir = args.out_dir
    os.makedirs(out_dir, exist_ok=True)

    cases = [
        ("flat_128", flat(32, 24, 3, 128), 32, 24, 3),
        ("flat_white_rgba", flat(8, 8, 4, 255), 8, 8, 4),
        ("flat_black", flat(16, 16, 3, 0), 16, 16, 3),
        ("step_v", step(40, 31, 3, 37, 220, True), 40, 31, 3),
        ("step_h_rgba", step(33, 17, 4, 200, 30, False), 33, 17, 4),
        ("ramp", ramp(64, 48, 3), 64, 48, 3),
        ("noise", noise(48, 48, 3, 7), 48, 48, 3),
        ("photo_like", photo_like(96, 64, 3), 96, 64, 3),
        ("checker", checker(31, 27, 3), 31, 27, 3),
        ("tiny_1x1", flat(1, 1, 4, 77), 1, 1, 4),
        ("tiny_1xN", flat(1, 9, 3, 40), 1, 9, 3),
        ("tiny_Nx1", flat(11, 1, 3, 200), 11, 1, 3),
    ]
    real = []
    for name in ("2x3.png", "crate_skin.png"):
        path = os.path.join(ROOT, "Tests", "assets", name)
        if os.path.exists(path):
            px, w, h, c = load_png(path)
            real.append((name.replace(".", "_"), px, w, h, c))
    cases.extend(real)

    lines = ["KIMIA-QUALITY-CROSSCHECK-1"]
    n = 0
    for name, px, w, h, c in cases:
        for sharpness in (0.0, 0.5, 1.0):
            in_name = "%s_s%g.in" % (name, sharpness)
            exp_name = "%s_s%g.expect" % (name, sharpness)
            with open(os.path.join(out_dir, in_name), "wb") as f:
                f.write(bytes(px))
            expected = enhance(px, w, h, c, sharpness)
            with open(os.path.join(out_dir, exp_name), "wb") as f:
                f.write(bytes(expected))
            lines.append("CASE %s %d %d %d %g %s %s" %
                         (name, w, h, c, sharpness, in_name, exp_name))
            n += 1
    lines.append("COUNT %d" % n)
    with open(os.path.join(out_dir, "manifest.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("generated %d cases in %s" % (n, out_dir))


if __name__ == "__main__":
    main()
