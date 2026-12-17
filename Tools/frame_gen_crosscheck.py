#!/usr/bin/env python3
"""Frame generation crosscheck: independent NumPy/float64 reference.

Reimplements the generateFrame spec of Engine/Graphics/include/kimia/FrameGeneration.h
operation for operation (left-to-right additions, canonical IEEE division,
lround as floor(x+0.5) for x >= 0) and generates test cases:

    .local/performance-frame-generation/cases/<case>/
        A.png B.png A.raw B.raw options.txt expected.raw expected.png

options.txt lines: size W H C, mode motion|lerp, position, block, radius,
threshold.
The C++ tool WorkshopTrials/performance/frame-generation/frame_gen_crosscheck
reads each case, runs generateFrame and byte-compares with expected.raw.

Usage:
    python3 Tools/frame_gen_crosscheck.py generate   # write cases
    python3 Tools/frame_gen_crosscheck.py cases      # print case dirs
"""
import math
import os
import sys

import numpy as np
from PIL import Image as PILImage

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CASES = os.path.join(REPO, ".local", "performance-frame-generation", "cases")


def f32(value):
    return float(np.float32(value))


def luma_of(r, g, b):
    return (77.0 * r + 151.0 * g + 28.0 * b) / 256.0


def clamp_to_byte(value):
    v = min(max(value, 0.0), 255.0)
    return int(math.floor(v + 0.5))


def sample_bilinear(arr, px, py, channel):
    height, width, _ = arr.shape
    sx = min(max(px, 0.0), float(width - 1))
    sy = min(max(py, 0.0), float(height - 1))
    x0 = int(sx)
    y0 = int(sy)
    x1 = min(x0 + 1, width - 1)
    y1 = min(y0 + 1, height - 1)
    fx = sx - float(x0)
    fy = sy - float(y0)
    p00 = float(arr[y0, x0, channel])
    p10 = float(arr[y0, x1, channel])
    p01 = float(arr[y1, x0, channel])
    p11 = float(arr[y1, x1, channel])
    a = p00 * (1.0 - fx) + p10 * fx
    b = p01 * (1.0 - fx) + p11 * fx
    return a * (1.0 - fy) + b * fy


def generate_frame(a, b, mode, position, block, radius, threshold):
    height, width, channels = a.shape
    assert b.shape == a.shape
    t = f32(position)

    if t == 0.0:
        return a.copy()
    if t == 1.0:
        return b.copy()

    luma_a = np.empty((height, width), dtype=np.float64)
    luma_b = np.empty((height, width), dtype=np.float64)
    for y in range(height):
        for x in range(width):
            luma_a[y, x] = luma_of(float(a[y, x, 0]), float(a[y, x, 1]), float(a[y, x, 2]))
            luma_b[y, x] = luma_of(float(b[y, x, 0]), float(b[y, x, 1]), float(b[y, x, 2]))

    blocks_x = (width + block - 1) // block
    blocks_y = (height + block - 1) // block
    motion_x = [[0] * blocks_x for _ in range(blocks_y)]
    motion_y = [[0] * blocks_x for _ in range(blocks_y)]
    if mode == "motion":
        for by in range(blocks_y):
            y0 = by * block
            y1 = min(y0 + block, height)
            for bx in range(blocks_x):
                x0 = bx * block
                x1 = min(x0 + block, width)
                best_sad = 0.0
                best_dx = 0
                best_dy = 0
                have_best = False
                for dy in range(-radius, radius + 1):
                    for dx in range(-radius, radius + 1):
                        sad = 0.0
                        for y in range(y0, y1):
                            sy = min(max(y + dy, 0), height - 1)
                            for x in range(x0, x1):
                                sx = min(max(x + dx, 0), width - 1)
                                sad += abs(float(luma_a[y, x]) - float(luma_b[sy, sx]))
                        magnitude = abs(dx) + abs(dy)
                        best_magnitude = abs(best_dx) + abs(best_dy)
                        better = (
                            not have_best
                            or sad < best_sad
                            or (
                                sad == best_sad
                                and (
                                    magnitude < best_magnitude
                                    or (
                                        magnitude == best_magnitude
                                        and (
                                            dy < best_dy
                                            or (dy == best_dy and dx < best_dx)
                                        )
                                    )
                                )
                            )
                        )
                        if better:
                            have_best = True
                            best_sad = sad
                            best_dx = dx
                            best_dy = dy
                motion_x[by][bx] = best_dx
                motion_y[by][bx] = best_dy

    out = np.zeros_like(a)
    for y in range(height):
        for x in range(width):
            dx = 0.0
            dy = 0.0
            if mode == "motion":
                dx = float(motion_x[y // block][x // block])
                dy = float(motion_y[y // block][x // block])
            ax = float(x) - t * dx
            ay = float(y) - t * dy
            bx = float(x) + (1.0 - t) * dx
            by = float(y) + (1.0 - t) * dy
            sa = [sample_bilinear(a, ax, ay, c) for c in range(3)]
            sb = [sample_bilinear(b, bx, by, c) for c in range(3)]
            la = luma_of(sa[0], sa[1], sa[2])
            lb = luma_of(sb[0], sb[1], sb[2])
            if abs(la - lb) > float(threshold):
                pa = a[y, x]
                pb = b[y, x]
                for c in range(channels):
                    out[y, x, c] = clamp_to_byte(float(pa[c]) * (1.0 - t) + float(pb[c]) * t)
            else:
                for c in range(3):
                    out[y, x, c] = clamp_to_byte(sa[c] * (1.0 - t) + sb[c] * t)
                if channels == 4:
                    a4 = sample_bilinear(a, ax, ay, 3)
                    b4 = sample_bilinear(b, bx, by, 3)
                    out[y, x, 3] = clamp_to_byte(a4 * (1.0 - t) + b4 * t)
    return out


def shifted(arr, dx, dy, fill):
    height, width, channels = arr.shape
    out = np.full_like(arr, fill)
    for y in range(height):
        sy = y - dy
        if 0 <= sy < height:
            for x in range(width):
                sx = x - dx
                if 0 <= sx < width:
                    out[y, x] = arr[sy, sx]
    return out


def load_png(path, size=None):
    image = PILImage.open(path).convert("RGB")
    if size is not None:
        image = image.resize(size, PILImage.Resampling.BOX)
    return np.asarray(image, dtype=np.uint8)


def lcg_noise(width, height, channels, seed):
    state = seed if seed else 1
    out = np.zeros((height, width, channels), dtype=np.uint8)
    for i in range(height * width * channels):
        state = (state * 1664525 + 1013904223) & 0xFFFFFFFF
        out.flat[i] = (state >> 24) & 255
    return out


def write_case(name, a, b, mode, position, block, radius, threshold):
    case_dir = os.path.join(CASES, name)
    os.makedirs(case_dir, exist_ok=True)
    PILImage.fromarray(a, "RGB" if a.shape[2] == 3 else "RGBA").save(
        os.path.join(case_dir, "A.png"))
    PILImage.fromarray(b, "RGB" if b.shape[2] == 3 else "RGBA").save(
        os.path.join(case_dir, "B.png"))
    with open(os.path.join(case_dir, "options.txt"), "w", encoding="ascii") as handle:
        handle.write(f"size {a.shape[1]} {a.shape[0]} {a.shape[2]}\n")
        handle.write(f"mode {mode}\n")
        handle.write(f"position {f32(position):.9g}\n")
        handle.write(f"block {block}\n")
        handle.write(f"radius {radius}\n")
        handle.write(f"threshold {threshold}\n")
    a.tofile(os.path.join(case_dir, "A.raw"))
    b.tofile(os.path.join(case_dir, "B.raw"))
    expected = generate_frame(a, b, mode, position, block, radius, threshold)
    expected.tofile(os.path.join(case_dir, "expected.raw"))
    PILImage.fromarray(expected, "RGB" if expected.shape[2] == 3 else "RGBA").save(
        os.path.join(case_dir, "expected.png"))
    print(f"{name}: {a.shape[1]}x{a.shape[0]}x{a.shape[2]} {mode} "
          f"t={f32(position):.9g} block={block} radius={radius} thr={threshold}")


def generate():
    os.makedirs(CASES, exist_ok=True)
    real = load_png(os.path.join(REPO, "Tests", "assets", "2x3.png"), (128, 84))
    crate = load_png(os.path.join(REPO, "Tests", "assets", "crate_skin.png"), (96, 96))

    write_case("identity_real", real, real.copy(), "motion", 0.5, 8, 8, 30)

    b_shift = shifted(real, 3, 2, 40)
    write_case("shift_real_rgb", real, b_shift, "motion", 0.5, 8, 8, 30)

    alpha = np.zeros((96, 96, 1), dtype=np.uint8)
    for y in range(96):
        for x in range(96):
            alpha[y, x, 0] = (x * 255) // 95
    rgba = np.concatenate([crate, alpha], axis=2)
    write_case("shift_real_rgba", rgba, shifted(rgba, 2, 1, 0),
               "motion", 0.5, 8, 8, 30)

    write_case("quarter_real", real, shifted(real, 2, 1, 20),
               "motion", 0.25, 8, 8, 30)

    write_case("lerp_real", real, shifted(real, 4, 3, 90),
               "lerp", 0.5, 8, 8, 30)

    # Synthetic occlusion strip: global 6-px translation with new content at
    # the left edge of B; low threshold forces the plain-lerp fallback.
    synth = lcg_noise(32, 16, 3, 7)
    write_case("occlusion_strip", synth, shifted(synth, 6, 0, 0),
               "motion", 0.5, 8, 8, 0)

    random_rgba = lcg_noise(31, 17, 4, 1234)
    write_case("random_rgba", random_rgba, shifted(random_rgba, 1, 2, 255),
               "motion", 0.5, 4, 3, 30)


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
