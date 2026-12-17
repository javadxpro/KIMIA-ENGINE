#!/usr/bin/env python3
"""Edge smoother crosscheck: independent NumPy/float64 reference.

Reimplements the smoothEdges spec of Engine/Graphics/include/kimia/EdgeSmooth.h
operation for operation (left-to-right additions, canonical IEEE division,
lround as floor(x+0.5) for x >= 0) and generates test cases:

    .local/performance-edge-smoothing/cases/<case>/
        A.png A.raw options.txt expected.raw expected.png

options.txt lines: size W H C, strength, threshold.
The C++ tool WorkshopTrials/performance/edge-smoothing/edge_smooth_crosscheck
reads each case, runs smoothEdges and byte-compares with expected.raw.

Usage:
    python3 Tools/edge_smooth_crosscheck.py generate   # write cases
    python3 Tools/edge_smooth_crosscheck.py cases      # print case dirs
"""
import math
import os
import sys

import numpy as np
from PIL import Image as PILImage

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CASES = os.path.join(REPO, ".local", "performance-edge-smoothing", "cases")


def clamp_to_byte(value):
    v = min(max(value, 0.0), 255.0)
    return int(math.floor(v + 0.5))


def luma_of(pixel):
    return (77.0 * float(pixel[0]) + 151.0 * float(pixel[1]) +
            28.0 * float(pixel[2])) / 256.0


def smooth_edges(img, strength, threshold):
    height, width, channels = img.shape
    w = float(np.float32(strength))
    luma = np.zeros((height, width), dtype=np.float64)
    for y in range(height):
        for x in range(width):
            luma[y, x] = luma_of(img[y, x])

    def luma_at(x, y):
        return luma[y, x]

    def at(x, y):
        return img[min(max(y, 0), height - 1), min(max(x, 0), width - 1)]

    out = np.zeros_like(img)
    for y in range(height):
        for x in range(width):
            xw = min(x + 1, width - 1)
            xe = max(x - 1, 0)
            ys = min(y + 1, height - 1)
            yn = max(y - 1, 0)
            hx = luma_at(xw, y) - luma_at(xe, y)
            vy = luma_at(x, ys) - luma_at(x, yn)
            g = max(abs(hx), abs(vy))
            center = img[y, x]
            if g <= float(threshold):
                out[y, x] = center
                continue
            horizontal = abs(hx) >= abs(vy)
            dx, dy = (1, 0) if horizontal else (0, 1)
            n1 = at(x - dx, y - dy)
            n2 = at(x + dx, y + dy)
            l1 = luma_of(n1)
            l2 = luma_of(n2)
            f, b = (n2, n1) if l2 >= l1 else (n1, n2)
            lmid = (l1 + l2) / 2.0
            corners = 0
            for sy in (-1, 1):
                for sx in (-1, 1):
                    if luma_of(at(x + sx, y + sy)) > lmid:
                        corners += 1
            coverage = corners / 4.0
            for c in range(channels):
                mixed = float(b[c]) * (1.0 - coverage) + float(f[c]) * coverage
                out[y, x, c] = clamp_to_byte(
                    float(center[c]) * (1.0 - w) + mixed * w)
    return out


def make_staircase(width, height, slope, cut):
    img = np.zeros((height, width, 3), dtype=np.uint8)
    for y in range(height):
        for x in range(width):
            if x + slope * y < cut:
                img[y, x] = 200
            else:
                img[y, x] = 40
    return img


def lcg_noise(width, height, channels, seed):
    state = seed if seed else 1
    out = np.zeros((height, width, channels), dtype=np.uint8)
    for i in range(height * width * channels):
        state = (state * 1664525 + 1013904223) & 0xFFFFFFFF
        out.flat[i] = (state >> 24) & 255
    return out


def load_png(path, size=None):
    image = PILImage.open(path)
    if image.mode == "RGBA":
        pass
    else:
        image = image.convert("RGB")
    if size is not None:
        image = image.resize(size, PILImage.Resampling.BOX)
    return np.asarray(image, dtype=np.uint8)


def write_case(name, img, strength, threshold):
    case_dir = os.path.join(CASES, name)
    os.makedirs(case_dir, exist_ok=True)
    mode = "RGB" if img.shape[2] == 3 else "RGBA"
    PILImage.fromarray(img, mode).save(os.path.join(case_dir, "A.png"))
    img.tofile(os.path.join(case_dir, "A.raw"))
    with open(os.path.join(case_dir, "options.txt"), "w", encoding="ascii") as handle:
        handle.write(f"size {img.shape[1]} {img.shape[0]} {img.shape[2]}\n")
        handle.write(f"strength {float(np.float32(strength)):.9g}\n")
        handle.write(f"threshold {threshold}\n")
    expected = smooth_edges(img, strength, threshold)
    expected.tofile(os.path.join(case_dir, "expected.raw"))
    PILImage.fromarray(expected, mode).save(os.path.join(case_dir, "expected.png"))
    changed = int(np.count_nonzero(expected != img))
    print(f"{name}: {img.shape[1]}x{img.shape[0]}x{img.shape[2]} "
          f"strength={float(np.float32(strength)):.9g} thr={threshold} "
          f"changed_bytes={changed}")


def generate():
    os.makedirs(CASES, exist_ok=True)
    real = load_png(os.path.join(REPO, "Tests", "assets", "2x3.png"), (128, 84))
    crate = load_png(os.path.join(REPO, "Tests", "assets", "crate_skin.png"), (96, 96))

    write_case("photo_rgb", real, 0.75, 16)
    write_case("staircase_s2", make_staircase(48, 24, 2, 24), 0.75, 16)
    write_case("staircase_s1", make_staircase(48, 24, 1, 16), 0.75, 16)
    write_case("staircase_strong", make_staircase(48, 24, 2, 24), 1.0, 8)
    write_case("staircase_off", make_staircase(48, 24, 2, 24), 0.0, 16)
    write_case("staircase_maxthr", make_staircase(48, 24, 2, 24), 0.75, 255)
    write_case("crate_rgb", crate, 0.75, 16)
    write_case("noise_rgba", lcg_noise(31, 17, 4, 1234), 0.75, 32)


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("generate", "cases"):
        print(__doc__)
        return 1
    if sys.argv[1] == "generate":
        generate()
    else:
        for name in sorted(os.listdir(CASES)):
            print(os.path.join(CASES, name))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
