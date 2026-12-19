#!/usr/bin/env python3
"""Seamless procedural textures for the Street Iran map (PIL only).

Every pattern is written near-white so the material Kd in the MTL acts as the
tint (the engine computes albedo = Kd x texel). Grid patterns (brick, tile)
draw wrapped at the edges so they tile perfectly.
"""
import math
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFilter

SIZE = 256


def _wrap_dot(draw, x, y, r, fill):
    for dx in (-SIZE, 0, SIZE):
        for dy in (-SIZE, 0, SIZE):
            draw.ellipse((x - r + dx, y - r + dy, x + r + dx, y + r + dy), fill=fill)


def cement(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            px[x, y] = max(0, min(255, int(rng.gauss(205, 11))))
    img = img.filter(ImageFilter.GaussianBlur(0.8))
    blot = Image.new('L', (SIZE, SIZE))
    d = ImageDraw.Draw(blot)
    for _ in range(14):
        _wrap_dot(d, rng.randrange(SIZE), rng.randrange(SIZE), rng.randrange(14, 44),
                  rng.randrange(175, 225))
    blot = blot.filter(ImageFilter.GaussianBlur(9))
    return Image.blend(img, blot, 0.35)


def asphalt(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            px[x, y] = max(0, min(255, int(rng.gauss(190, 20))))
    img = img.filter(ImageFilter.GaussianBlur(0.5))
    d = ImageDraw.Draw(img)
    for _ in range(240):
        _wrap_dot(d, rng.randrange(SIZE), rng.randrange(SIZE), rng.randrange(1, 3),
                  rng.randrange(140, 235))
    return img


def brick(rng):
    img = Image.new('L', (SIZE, SIZE), 168)  # mortar
    d = ImageDraw.Draw(img)
    bh, bw, gap = 22, 54, 4
    for row in range(-1, SIZE // bh + 2):
        off = (bw // 2) if row % 2 else 0
        for col in range(-1, SIZE // bw + 2):
            x0 = col * bw + off + gap // 2
            y0 = row * bh + gap // 2
            v = rng.randrange(196, 226)
            d.rectangle((x0, y0, x0 + bw - gap, y0 + bh - gap), fill=v)
    return img.filter(ImageFilter.GaussianBlur(0.6))


def tile(rng):
    img = Image.new('L', (SIZE, SIZE), 160)  # grout
    d = ImageDraw.Draw(img)
    t = 32
    for gy in range(SIZE // t):
        for gx in range(SIZE // t):
            v = rng.randrange(218, 240)
            x0, y0 = gx * t + 2, gy * t + 2
            d.rectangle((x0, y0, x0 + t - 4, y0 + t - 4), fill=v)
    return img.filter(ImageFilter.GaussianBlur(0.5))


def wood(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    colv = [rng.gauss(200, 14) for _ in range(SIZE)]
    for x in range(SIZE):
        base = colv[x]
        for y in range(SIZE):
            wave = 8 * math.sin(y * 0.05 + x * 0.11) + rng.gauss(0, 5)
            px[x, y] = max(0, min(255, int(base + wave)))
    return img.filter(ImageFilter.GaussianBlur(0.7))


def metal(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            rib = 16 * math.sin(x * math.pi / 8.0)
            px[x, y] = max(0, min(255, int(206 + rib + rng.gauss(0, 6))))
    return img


def foliage(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            px[x, y] = max(0, min(255, int(rng.gauss(190, 16))))
    blot = Image.new('L', (SIZE, SIZE))
    d = ImageDraw.Draw(blot)
    for _ in range(26):
        _wrap_dot(d, rng.randrange(SIZE), rng.randrange(SIZE), rng.randrange(8, 22),
                  rng.randrange(160, 235))
    blot = blot.filter(ImageFilter.GaussianBlur(4))
    return Image.blend(img, blot, 0.5)


def glass(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            px[x, y] = max(0, min(255, int(190 + 30 * math.sin((x + y) * 0.012) + rng.gauss(0, 3))))
    d = ImageDraw.Draw(img)
    d.polygon([(0, 210), (SIZE, 60), (SIZE, 96), (0, 246)], fill=238)
    return img.filter(ImageFilter.GaussianBlur(3))


def gold(rng):
    img = Image.new('L', (SIZE, SIZE))
    px = img.load()
    rowv = [rng.gauss(228, 10) for _ in range(SIZE)]
    for y in range(SIZE):
        for x in range(SIZE):
            px[x, y] = max(0, min(255, int(rowv[y] + rng.gauss(0, 5))))
    d = ImageDraw.Draw(img)
    for _ in range(120):
        _wrap_dot(d, rng.randrange(SIZE), rng.randrange(SIZE), 1, 255)
    return img.filter(ImageFilter.GaussianBlur(0.6))


PATTERNS = {
    'cement.png': cement,
    'asphalt.png': asphalt,
    'brick.png': brick,
    'tile.png': tile,
    'wood.png': wood,
    'metal.png': metal,
    'foliage.png': foliage,
    'glass.png': glass,
    'gold.png': gold,
}


def generate_all(outdir):
    os.makedirs(outdir, exist_ok=True)
    for i, (name, fn) in enumerate(sorted(PATTERNS.items())):
        rng = random.Random(1337 + i)
        img = fn(rng)
        img.convert('L').save(os.path.join(outdir, name))
        print('texture', name)


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else 'build/street-iran/textures'
    generate_all(out)
