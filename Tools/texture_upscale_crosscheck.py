#!/usr/bin/env python3
"""Independent reference for the Kimia texture upscaler + crosscheck case
generator.

This implements the spec documented in
Engine/Graphics/include/kimia/TextureUpscale.h directly from that text (not
from the C++ source), in plain Python floats (f64), with the same operation
orders so the crosscheck tool can compare byte-for-byte:
(WorkshopTrials/performance/texture-upscaling/crosscheck_upscale.cpp).

Usage:
  python3 Tools/texture_upscale_crosscheck.py gen --out-dir DIR
  # then: crosscheck_upscale DIR/manifest.txt

Case inputs are deterministic; real-content cases are small crops/downscales
of Tests/assets PNGs (decoded with Pillow).
"""
import argparse
import math
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# --- The spec (from TextureUpscale.h / ImagePipeline.h), implemented ---------
# --- independently, mirroring the documented operation orders.            ---

def srgb_byte_to_linear(value):
    c = value / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def linear_to_srgb_byte(linear):
    clamped = 0.0 if linear < 0.0 else (1.0 if linear > 1.0 else linear)
    c = clamped * 12.92 if clamped <= 0.0031308 else 1.055 * (clamped ** (1.0 / 2.4)) - 0.055
    v = c * 255.0
    v = 0.0 if v < 0.0 else (255.0 if v > 255.0 else v)
    return math.floor(v + 0.5)


def clamp_to_byte(value):
    v = 0.0 if value < 0.0 else (255.0 if value > 255.0 else value)
    return math.floor(v + 0.5)


def kernel_weight(kind, d):
    t = abs(d)
    if kind == "nearest":
        return 1.0 if d == 0.0 else 0.0
    if kind == "bilinear":
        return 1.0 - t if t < 1.0 else 0.0
    if kind == "catmull":
        if t < 1.0:
            return (t * t) * (1.5 * t - 2.5) + 1.0
        if t < 2.0:
            return ((-0.5 * t + 2.5) * t - 4.0) * t + 2.0
        return 0.0
    if kind == "lanczos3":
        if t >= 3.0:
            return 0.0
        s1 = 1.0
        if d != 0.0:
            pix = math.pi * d
            s1 = math.sin(pix) / pix
        q = d / 3.0
        s2 = 1.0
        if q != 0.0:
            piq = math.pi * q
            s2 = math.sin(piq) / piq
        return s1 * s2
    raise ValueError(kind)


def kernel_radius(kind):
    return {"nearest": 1, "bilinear": 1, "catmull": 2, "lanczos3": 3}[kind]


def filter_axis_channels(kind, in_count, out_count, out_coord, channels, tap_value):
    """Mirrors the C++ filterAxis exactly (same clamps, order, normalization)."""
    u = (out_coord + 0.5) * in_count / out_count - 0.5
    if u < 0.0:
        u = 0.0
    if u > in_count - 1:
        u = float(in_count - 1)
    if kind == "nearest":
        j = math.floor(u + 0.5)
        j = 0 if j < 0 else (in_count - 1 if j > in_count - 1 else j)
        return [tap_value(j, c) for c in range(channels)]
    r = kernel_radius(kind)
    first = math.floor(u) - r
    last = math.floor(u) + r
    sum_w = 0.0
    sum_v = [0.0] * channels
    for j in range(first, last + 1):
        weight = kernel_weight(kind, j - u)
        if weight == 0.0:
            continue
        sum_w += weight
        clamped = 0 if j < 0 else (in_count - 1 if j > in_count - 1 else j)
        for c in range(channels):
            sum_v[c] += weight * tap_value(clamped, c)
    return [sum_v[c] / sum_w for c in range(channels)]


def upscale(pixels, width, height, channels, dst_w, dst_h, kind, srgb, premultiply):
    premult = premultiply and channels == 4

    def tap_value(x, y, channel):
        p = pixels[(y * width + x) * channels:(y * width + x) * channels + channels]
        if channel == 3:
            return float(p[3])
        if srgb:
            value = srgb_byte_to_linear(p[channel]) * 255.0
        else:
            value = float(p[channel])
        if premult:
            value = value * p[3] / 255.0
        return value

    # Pass 1: horizontal (source rows x destination columns).
    mid = []
    for y in range(height):
        for x in range(dst_w):
            vals = filter_axis_channels(kind, width, dst_w, x, channels,
                                        lambda j, c: tap_value(j, y, c))
            mid.extend(vals)
    # Pass 2: vertical + output conversion.
    out = []
    for y in range(dst_h):
        for x in range(dst_w):
            vals = filter_axis_channels(kind, height, dst_h, y, channels,
                                        lambda j, c: mid[(j * dst_w + x) * channels + c])
            alpha = 255.0
            if channels == 4:
                alpha = 0.0 if vals[3] < 0.0 else (255.0 if vals[3] > 255.0 else vals[3])
            for c in range(3):
                color = vals[c]
                if premult:
                    color = color * 255.0 / alpha if alpha > 0.0 else 0.0
                if srgb:
                    out.append(linear_to_srgb_byte(color / 255.0))
                else:
                    out.append(clamp_to_byte(color))
            if channels == 4:
                out.append(clamp_to_byte(alpha))
    return out


# --- Deterministic case generation -----------------------------------------

def lcg(seed):
    state = seed

    def nxt():
        nonlocal state
        state = (state * 6364136223846793005 + 1442695040888963407) % (1 << 64)
        return (state >> 33) & 0xFFFFFFFF

    return nxt


def flat(w, h, c, value, alpha=255):
    return [value if i % c < 3 else alpha for i in range(w * h * c)]


def step(w, h, c, left, right):
    px = []
    for y in range(h):
        for x in range(w):
            v = right if x >= w // 2 else left
            for ch in range(c):
                px.append(v if ch < 3 else 255)
    return px


def ramp(w, h, c):
    px = []
    for y in range(h):
        for x in range(w):
            v = (x * 255) // max(1, w - 1)
            g = (y * 255) // max(1, h - 1)
            for ch in range(c):
                px.append([v, g, 255 - v, 255][ch])
    return px


def noise(w, h, c, seed):
    rnd = lcg(seed)
    return [rnd() % 256 if i % c < 3 else 255 for i in range(w * h * c)]


def photo_like(w, h, c):
    rnd = lcg(99)
    px = []
    for y in range(h):
        for x in range(w):
            wave = 0.5 + 0.5 * math.sin(x * 0.11) * math.cos(y * 0.07)
            for ch in range(c):
                if ch < 3:
                    base = [180 * wave, 90 + 120 * (1 - wave), 220 * wave * wave][ch]
                    px.append(max(0, min(255, int(base) + (rnd() % 9) - 4)))
                else:
                    px.append(255)
    return px


def load_png(path, box=None):
    from PIL import Image
    img = Image.open(path).convert("RGB")
    if box is not None:
        img = img.resize(box, Image.BOX)
    return list(img.tobytes()), img.width, img.height, 3


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["gen"])
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    out_dir = args.out_dir
    os.makedirs(out_dir, exist_ok=True)

    cases = [
        ("flat_128", flat(16, 12, 3, 128), 16, 12, 3, 2),
        ("flat_rgba", flat(6, 5, 4, 200), 6, 5, 4, 3),
        ("step_v", step(27, 13, 3, 37, 220), 27, 13, 3, 2),
        ("step_rgba", step(9, 7, 4, 30, 220), 9, 7, 4, 3),
        ("ramp", ramp(20, 16, 3), 20, 16, 3, 2),
        ("noise", noise(16, 16, 3, 7), 16, 16, 3, 3),
        ("photo_like", photo_like(24, 16, 3), 24, 16, 3, 2),
        ("tiny_1x1", flat(1, 1, 4, 77), 1, 1, 4, 3),
        ("tiny_2x1", flat(2, 1, 3, 40), 2, 1, 3, 2),
    ]
    real = []
    p23 = os.path.join(ROOT, "Tests", "assets", "2x3.png")
    if os.path.exists(p23):
        px, w, h, c = load_png(p23)
        real.append(("real_2x3", px, w, h, c, 3))
    crate = os.path.join(ROOT, "Tests", "assets", "crate_skin.png")
    if os.path.exists(crate):
        px, w, h, c = load_png(crate, box=(16, 12))
        real.append(("real_crate", px, w, h, c, 2))
    cases.extend(real)

    filters = ["nearest", "bilinear", "catmull", "lanczos3"]
    lines = ["KIMIA-UPSCALE-CROSSCHECK-1"]
    inputs_written = set()
    n = 0
    for name, px, w, h, c, factor in cases:
        in_name = "%s.in" % name
        if in_name not in inputs_written:
            with open(os.path.join(out_dir, in_name), "wb") as f:
                f.write(bytes(px))
            inputs_written.add(in_name)
        dst_w, dst_h = w * factor, h * factor
        modes = [(False, False)]
        if name in ("photo_like", "step_v", "real_2x3", "real_crate", "ramp"):
            modes.append((True, False))
        if c == 4:
            modes.append((False, True))
            modes.append((True, True))
        for srgb, premult in modes:
            for kind in filters:
                exp_name = "%s_%s_s%d_p%d.expect" % (name, kind, int(srgb), int(premult))
                expected = upscale(px, w, h, c, dst_w, dst_h, kind, srgb, premult)
                with open(os.path.join(out_dir, exp_name), "wb") as f:
                    f.write(bytes(expected))
                lines.append("CASE %s %d %d %d %d %d %s %d %d %s %s" %
                             (name, w, h, c, dst_w, dst_h, kind, int(srgb),
                              int(premult), in_name, exp_name))
                n += 1
    lines.append("COUNT %d" % n)
    with open(os.path.join(out_dir, "manifest.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("generated %d cases in %s" % (n, out_dir))


if __name__ == "__main__":
    main()
