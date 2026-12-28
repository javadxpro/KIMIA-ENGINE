#!/usr/bin/env python3
"""Build Worlds/zorah_court.kimia — a handcrafted palace-bras sanctuary
court for the KIMIA engine, in the spirit of the Zorah reference:
a monumental domed pavilion closing the axis, arcaded stone wings with
balconies and lanterns, a great foreground arch, and a long reflecting
pool with lily pads and floating lamps between them.

Authored geometry, honestly within the engine: the scene format is
cube/plane/sphere plus mesh files, so the sculpted pieces (fluted
columns with capital profiles, the ribbed dome, amphorae, statues,
lamp bowls, the finial) are lathe-turned OBJ meshes written next to
this script (assets/zorah/*.obj) and instanced through meshfile
entities; everything else is placed box/sphere construction with
per-piece tone variation — deterministic placement code, the same
authorship pattern as build_sunset_street.py, no random scatter
standing in for design.

Renderer truth (Documentation/SunsetBenchmark.md audit): materials
are scalar PBR channels plus one albedo texture slot per entity;
the OBJ loader reads Kd/map_Kd only — there are no normal, roughness,
metallic, AO or height maps anywhere in this pipeline, and none are
claimed here. Lighting is the cine pass (KIMIA_CINE=1): one sun,
soft shadow map, SSAO, planar reflection, height fog, bloom, ACES.
Lamp*Head entities with hot emissive become real point lights,
budget 8.

Open in the editor (--world Worlds/zorah_court.kimia --assets assets)
or walk it with the agent walker (Tools/kimia_agent.py). Deterministic:
rerunning rebuilds the same file and the same meshes.
"""
import math
import os
import pathlib

DST = pathlib.Path("Worlds/zorah_court.kimia")
MESH_DIR = pathlib.Path("assets/zorah")
DENSITY = float(os.environ.get("KIMIA_STRESS_DENSITY", "1.0") or 1.0)
_stress_out = os.environ.get("KIMIA_STRESS_OUT")
if _stress_out:
    DST = pathlib.Path(_stress_out)


def dn(n):
    """Detail count scaled by the active density profile."""
    return max(1, int(round(n * DENSITY)))


HEADER = [
    "# KIMIA scene v1",
    "# world name ZorahCourt",
    "# profile name zorah",
    "# profile title Zorah — the Sanctuary Court",
    "# profile field 56.000000 40.000000",
    "# profile environment sand",
    "# profile player speed 5.000000 jump 1.800000",
    "# profile ball fantasy choice off",
    "# profile kick 3.000000 0.600000 2.000000",
    "# profile mode kick",
    "# profile scoring gate",
    "# profile par 3",
    "# profile wind 0.400000 0.200000",
    "# profile team 1",
    "# profile match 300.000000",
    "# profile weather 0.000000 0.000000",
    "# profile time 18.200000",
    "# profile tricks off",
    "# profile ai 0.000000",
    "# profile camera chase",
    "# profile rules off",
    "# profile stamina 0.000000",
    "# profile arena off",
    "# profile weapon 100 30 6.000000 17 60.000000 1.800000",
    "# profile surface concrete",
    "# profile golden off",
    "# env sand",
]

lines = list(HEADER)
names = set()


def q(axis, deg):
    half = math.radians(deg) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def _norm(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / n for c in v)


def q_from_to(u, v):
    u, v = _norm(u), _norm(v)
    d = max(-1.0, min(1.0, sum(a * b for a, b in zip(u, v))))
    if d > 0.9999:
        return (0.0, 0.0, 0.0, 1.0)
    if d < -0.9999:
        axis = _norm((1, 0, 0) if abs(u[0]) < 0.9 else (0, 1, 0))
        return q(axis, 180.0)
    axis = _norm((u[1] * v[2] - u[2] * v[1],
                  u[2] * v[0] - u[0] * v[2],
                  u[0] * v[1] - u[1] * v[0]))
    return q(axis, math.degrees(math.acos(d)))


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def e(name, mesh, pos, scale, color, rough=0.9, metal=0.0, rot=None,
      emissive=None, alpha=None, coat=0.0, wet=0.0, refl=0.0, sss=0.0,
      sheen=0.0, wind=0.0, camtarget=None, texture=None, meshfile=None):
    assert name not in names, f"duplicate entity {name}"
    names.add(name)
    parts = [f'e "{name}" mesh {mesh}',
             f"pos {pos[0]:.6f} {pos[1]:.6f} {pos[2]:.6f}"]
    if rot is not None:
        parts.append("rot " + " ".join(f"{v:.6f}" for v in rot))
    parts.append(f"scale {scale[0]:.6f} {scale[1]:.6f} {scale[2]:.6f}")
    if meshfile:
        parts.append(f'meshfile "{meshfile}"')
    if texture:
        parts.append(f'texture "{texture}"')
    parts.append("color " + " ".join(f"{v:.6f}" for v in color))
    parts.append(f"rough {rough:.6f}")
    if metal:
        parts.append(f"metal {metal:.6f}")
    if emissive is not None:
        parts.append("emissive " + " ".join(f"{v:.6f}" for v in emissive))
    if alpha is not None and alpha != 1.0:
        parts.append(f"alpha {alpha:.6f}")
    if coat:
        parts.append(f"coat {coat:.6f}")
    if wet:
        parts.append(f"wet {wet:.6f}")
    if refl:
        parts.append(f"refl {refl:.6f}")
    if sss:
        parts.append(f"sss {sss:.6f}")
    if sheen:
        parts.append(f"sheen {sheen:.6f}")
    if wind:
        parts.append(f"wind {wind:.6f}")
    if camtarget is not None:
        w, mode, off = camtarget
        parts.append(f"camtarget {w:.6f} {mode} "
                     f"{off[0]:.6f} {off[1]:.6f} {off[2]:.6f}")
    lines.append(" ".join(parts))


def beam(name, p1, p2, w, h, color, **kw):
    d = tuple(b - a for a, b in zip(p1, p2))
    length = math.sqrt(sum(c * c for c in d))
    mid = tuple((a + b) / 2 for a, b in zip(p1, p2))
    e(name, "cube", mid, (w, h, length), color,
      rot=q_from_to((0, 0, 1), d), **kw)


def lit01(seed):
    v = math.sin(seed * 12.9898 + 4.1414) * 43758.5453
    return v - math.floor(v)


def shade(base, f):
    return tuple(min(1.0, max(0.0, c * f)) for c in base)


# ------------------------------------------------- authored lathe meshes
# The scene format has no cylinder/cone/torus, so sculpted round forms
# are lathe profiles turned into OBJ (smooth normals computed here).
# One material per mesh (Kd only — the loader reads nothing else).
def write_lathe(stem, profile, segments, kd, rib_count=0, rib_amp=0.0):
    max_r = max(r for r, _ in profile) or 1.0
    verts = []
    for (r, y) in profile:
        rr = max(r, 0.001)
        for i in range(segments):
            th = 2.0 * math.pi * i / segments
            rad = rr * (1.0 + rib_amp * math.cos(rib_count * th) * (rr / max_r) ** 0.7)
            verts.append((rad * math.cos(th), y, rad * math.sin(th)))
    faces = []
    rings = len(profile)
    for j in range(rings - 1):
        for i in range(segments):
            i2 = (i + 1) % segments
            a = j * segments + i
            b = j * segments + i2
            c = (j + 1) * segments + i2
            d = (j + 1) * segments + i
            faces.append((a, b, c))
            faces.append((a, c, d))
    # Orient every face outward (away from the lathe axis), then build
    # smooth per-vertex normals by accumulation.
    def sub(u, v):
        return (u[0] - v[0], u[1] - v[1], u[2] - v[2])

    def cross(u, v):
        return (u[1] * v[2] - u[2] * v[1],
                u[2] * v[0] - u[0] * v[2],
                u[0] * v[1] - u[1] * v[0])

    fixed = []
    for (ia, ib, ic) in faces:
        va, vb, vc = verts[ia], verts[ib], verts[ic]
        n = cross(sub(vb, va), sub(vc, va))
        cen = tuple((va[k] + vb[k] + vc[k]) / 3.0 for k in range(3))
        out = (cen[0], 0.0, cen[2])
        if n[0] * out[0] + n[2] * out[2] < 0.0:
            ib, ic = ic, ib
        fixed.append((ia, ib, ic))
    normals = [[0.0, 0.0, 0.0] for _ in verts]
    for (ia, ib, ic) in fixed:
        va, vb, vc = verts[ia], verts[ib], verts[ic]
        n = cross(sub(vb, va), sub(vc, va))
        for idx in (ia, ib, ic):
            for k in range(3):
                normals[idx][k] += n[k]
    normals = [list(_norm(tuple(n))) if (n[0] or n[1] or n[2]) else [0.0, 1.0, 0.0]
               for n in normals]
    MESH_DIR.mkdir(parents=True, exist_ok=True)
    obj = [f"# KIMIA authored lathe mesh: {stem}"]
    obj.append(f"mtllib {stem}.mtl")
    obj.append("usemtl stone")
    for v in verts:
        obj.append(f"v {v[0]:.5f} {v[1]:.5f} {v[2]:.5f}")
    for n in normals:
        obj.append(f"vn {n[0]:.5f} {n[1]:.5f} {n[2]:.5f}")
    for (ia, ib, ic) in fixed:
        obj.append(f"f {ia + 1}//{ia + 1} {ib + 1}//{ib + 1} {ic + 1}//{ic + 1}")
    (MESH_DIR / f"{stem}.obj").write_text("\n".join(obj) + "\n")
    (MESH_DIR / f"{stem}.mtl").write_text(
        f"newmtl stone\nKd {kd[0]:.3f} {kd[1]:.3f} {kd[2]:.3f}\n")
    return f"assets/zorah/{stem}.obj"


# Column with square-profiled plinth zone (plinth itself is a box in the
# scene), tapered fluted shaft (24 flutes via radius modulation is
# expensive in verts; 18 smooth segments read cleaner at distance).
COLUMN = write_lathe("column", [
    (0.001, 0.0), (0.58, 0.0), (0.58, 0.16), (0.48, 0.28), (0.42, 0.5),
    (0.385, 0.9), (0.365, 2.0), (0.355, 3.0), (0.35, 3.6), (0.37, 3.78),
    (0.44, 3.95), (0.56, 4.12), (0.58, 4.28), (0.58, 4.45), (0.001, 4.45),
], 18, (0.84, 0.76, 0.63), rib_count=18, rib_amp=0.045)

# Ribbed dome: 16 ribs swell the radius along the profile.
DOME = write_lathe("dome", [
    (0.001, 0.0), (6.60, 0.0), (6.78, 0.22), (6.45, 0.55), (6.05, 1.35),
    (5.45, 2.35), (4.55, 3.35), (3.35, 4.25), (2.0, 4.95), (0.92, 5.45),
    (0.36, 5.8), (0.001, 6.0),
], 96, (0.74, 0.60, 0.42), rib_count=16, rib_amp=0.085)

DRUM = write_lathe("drum", [
    (0.001, 0.0), (6.55, 0.0), (6.72, 0.3), (6.35, 0.65), (6.28, 1.6),
    (6.32, 2.1), (6.58, 2.35), (6.60, 2.6), (0.001, 2.6),
], 48, (0.68, 0.56, 0.42))

AMPHORA = write_lathe("amphora", [
    (0.001, 0.0), (0.20, 0.02), (0.32, 0.18), (0.43, 0.52), (0.44, 0.78),
    (0.36, 1.06), (0.19, 1.26), (0.17, 1.40), (0.25, 1.52), (0.25, 1.58),
    (0.001, 1.58),
], 16, (0.62, 0.42, 0.28))

STATUE = write_lathe("statue", [
    (0.001, 0.0), (0.56, 0.0), (0.52, 0.28), (0.43, 0.85), (0.37, 1.4),
    (0.40, 1.85), (0.31, 2.25), (0.17, 2.45), (0.20, 2.58), (0.165, 2.8),
    (0.001, 2.98),
], 18, (0.78, 0.72, 0.62))

FINIAL = write_lathe("finial", [
    (0.001, 0.0), (0.34, 0.04), (0.30, 0.16), (0.12, 0.3), (0.30, 0.48),
    (0.26, 0.66), (0.10, 0.85), (0.045, 1.15), (0.001, 1.65),
], 16, (0.88, 0.66, 0.28))

DRUMBIT = write_lathe("drumbit", [
    (0.001, 0.0), (0.52, 0.0), (0.56, 0.08), (0.50, 0.22), (0.56, 0.36),
    (0.50, 0.50), (0.54, 0.62), (0.54, 0.70), (0.001, 0.70),
], 20, (0.74, 0.63, 0.47))

BOWL = write_lathe("bowl", [
    (0.001, 0.0), (0.30, 0.02), (0.42, 0.09), (0.45, 0.17), (0.41, 0.21),
    (0.32, 0.19), (0.30, 0.11), (0.001, 0.10),
], 18, (0.50, 0.38, 0.24))

# ---------------------------------------------------------------- palette
STONE_L = (0.68, 0.56, 0.41)
STONE_M = (0.62, 0.50, 0.36)
STONE_D = (0.46, 0.38, 0.29)
TRIM = (0.78, 0.65, 0.48)
PAVE = (0.54, 0.45, 0.35)
PAVE_D = (0.36, 0.30, 0.23)
SAND = (0.70, 0.59, 0.42)
GOLD = (0.88, 0.66, 0.28)
BRONZE = (0.46, 0.35, 0.21)
WOOD = (0.35, 0.23, 0.14)
WATER = (0.19, 0.29, 0.27)
LEAF1 = (0.11, 0.27, 0.11)
LEAF2 = (0.14, 0.33, 0.12)
LEAF_D = (0.08, 0.20, 0.09)
IVY = (0.15, 0.34, 0.14)
LILY = (0.15, 0.34, 0.16)
LILY2 = (0.20, 0.42, 0.17)
LOTUS = (0.93, 0.63, 0.68)
FLAME = (1.0, 0.72, 0.34)

# ------------------------------------------------------------- arch helper
def arch_boxes(tag, cx, cy, cz, rx, ry, thick, depth, segs, yaw_deg,
               color, rough=0.85, metal=0.0):
    """Segmented elliptical arch (voussoirs) in a plane spanned by local
    X (rotated by yaw about Y) and world Y; depth along local Z."""
    yaw_r = math.radians(yaw_deg)
    cosy, siny = math.cos(yaw_r), math.sin(yaw_r)
    base = q((0, 1, 0), yaw_deg)
    for i in range(segs):
        a0 = math.pi * i / segs
        a1 = math.pi * (i + 1) / segs
        am = (a0 + a1) / 2.0

        def pt(a, grow=0.0):
            return (math.cos(a) * (rx + grow), math.sin(a) * (ry + grow))

        x0, y0 = pt(a0, thick * 0.5)
        x1, y1 = pt(a1, thick * 0.5)
        xm, ym = pt(am, thick * 0.5)
        seg_len = math.hypot(x1 - x0, y1 - y0) * 1.12
        tang = math.atan2(ry * math.cos(am), -rx * math.sin(am))
        rot = qmul(base, q((0, 0, 1), math.degrees(tang)))
        wx = cx + xm * cosy
        wz = cz - xm * siny
        e(f"{tag}{i:02d}", "cube", (wx, cy + ym, wz),
          (seg_len, thick, depth), color, rough=rough, metal=metal, rot=rot)


# ------------------------------------------------------------ ground/paving
e("OuterSand", "plane", (0, -0.02, 0), (170, 1, 170), SAND, rough=1.0)
for i, (dx, dz, sx, sz, sy) in enumerate((
        (-46, -6, 26, 10, 3.0), (47, 4, 24, 9, 2.6), (-42, 26, 22, 9, 2.2),
        (44, -30, 28, 10, 3.4), (-20, -52, 34, 9, 3.0), (26, -54, 30, 9, 2.6))):
    e(f"Dune{i}", "sphere", (dx, -sy * 0.35, dz), (sx, sy, sz),
      shade(SAND, 0.92), rough=1.0)
e("CourtSlab", "plane", (0, 0.01, 0), (46, 1, 60), PAVE, rough=0.85)
for i, lx in enumerate(range(-21, 22, 3)):
    e(f"JointZ{i}", "cube", (lx, 0.025, 0), (0.13, 0.03, 58), PAVE_D, rough=0.9)
for i, lz in enumerate(range(-27, 28, 3)):
    e(f"JointX{i}", "cube", (0, 0.025, lz), (44, 0.03, 0.13), PAVE_D, rough=0.9)
# Inlaid medallions under the great arch (foreground of the spawn view)
for mi, mx in enumerate((-7.0, 0.0, 7.0)):
    for ri, (rr, col) in enumerate(((2.3, PAVE_D), (1.7, STONE_M), (1.1, PAVE_D))):
        e(f"Medal{mi}_{ri}", "sphere", (mx, 0.03 + ri * 0.012, 16.5),
          (rr * 2, 0.05, rr * 2), col, rough=0.8)
    e(f"Medal{mi}Dot", "sphere", (mx, 0.09, 16.5), (0.5, 0.08, 0.5), GOLD,
      rough=0.35, metal=0.8)
# Grime drifts along the walkways and at the steps
for i in range(dn(26)):
    gx = (lit01(700 + i * 3) - 0.5) * 26
    gz = (lit01(701 + i * 3) - 0.5) * 44
    if abs(gx) < 6.2 and -18 < gz < 15:
        continue
    gs = 0.7 + lit01(702 + i * 3) * 1.3
    e(f"Grime{i}", "sphere", (gx, 0.03, gz), (gs * 2, 0.04, gs * 1.4),
      (0.36, 0.32, 0.26), rough=0.95, alpha=0.32)

# ------------------------------------------------------------ reflecting pool
POOL_Z0, POOL_Z1 = 14.0, -17.0
POOL_CZ = (POOL_Z0 + POOL_Z1) / 2.0
POOL_LEN = POOL_Z0 - POOL_Z1
e("PoolFloor", "plane", (0, 0.02, POOL_CZ), (10.6, 1, POOL_LEN + 0.6),
  (0.22, 0.26, 0.22), rough=0.6, wet=0.6)
e("PoolWater", "plane", (0, 0.06, POOL_CZ), (10.0, 1, POOL_LEN - 0.4),
  WATER, rough=0.08, wet=1.0, refl=1.0, alpha=0.85)
for sgn in (-1, 1):
    e(f"PoolWall{sgn}", "cube", (sgn * 5.18, 0.25, POOL_CZ),
      (0.36, 0.5, POOL_LEN + 0.4), STONE_M, rough=0.9, wet=0.4)
for ei, ez in enumerate((POOL_Z0 + 0.18, POOL_Z1 - 0.18)):
    e(f"PoolEndWall{ei}", "cube", (0, 0.25, ez), (10.7, 0.5, 0.36),
      STONE_D, rough=0.9, wet=0.4)
# Coping stones: individual segments with per-stone tone steps.
for sgn in (-1, 1):
    nseg = int(POOL_LEN / 1.55)
    for i in range(nseg):
        cz = POOL_Z1 + 0.8 + i * 1.55
        f = 0.92 + lit01(800 + i * 7 + (0 if sgn < 0 else 400)) * 0.14
        e(f"Coping{sgn}_{i}", "cube", (sgn * 5.42, 0.52, cz),
          (0.9, 0.2, 1.48), shade(STONE_L, f), rough=0.8)
for ei, ez in enumerate((POOL_Z0 + 0.18, POOL_Z1 - 0.18)):
    for i in range(7):
        cxp = -4.65 + i * 1.55
        f = 0.92 + lit01(850 + ei * 31 + i) * 0.14
        e(f"CopingEnd{ei}_{i}", "cube", (cxp, 0.52, ez), (1.48, 0.2, 0.9),
          shade(STONE_L, f), rough=0.8)
# Steps down into the water at the south end
for si in range(3):
    e(f"PoolStep{si}", "cube", (0, 0.44 - si * 0.15, 13.45 - si * 0.62),
      (3.6, 0.16, 0.66), STONE_M, rough=0.7, wet=0.7)

# Lily pads in authored clusters, lotus buds, ripple rings.
pad_clusters = ((-3.2, 11.5), (3.4, 12.5), (-4.0, 6.0), (4.2, 2.0),
                (-4.3, -3.0), (3.8, -8.0), (-3.4, -13.5), (2.8, -15.0),
                (0.5, 13.2), (-1.5, -5.5))
for i in range(dn(56)):
    cx0, cz0 = pad_clusters[i % len(pad_clusters)]
    px = cx0 + (lit01(900 + i * 3) - 0.5) * 2.6
    pz = cz0 + (lit01(901 + i * 3) - 0.5) * 2.8
    pd = 0.3 + lit01(902 + i * 3) * 0.45
    e(f"Lily{i}", "sphere", (px, 0.085, pz), (pd * 2, 0.05, pd * 1.7),
      LILY if i % 2 else LILY2, rough=0.5, wet=0.4,
      rot=q((0, 1, 0), lit01(903 + i * 3) * 180.0))
for i in range(dn(10)):
    cx0, cz0 = pad_clusters[(i * 3) % len(pad_clusters)]
    lx2 = cx0 + (lit01(950 + i * 5) - 0.5) * 2.0
    lz2 = cz0 + (lit01(951 + i * 5) - 0.5) * 2.0
    e(f"LotusStem{i}", "cube", (lx2, 0.16, lz2), (0.04, 0.24, 0.04),
      LEAF_D, rough=0.8)
    e(f"Lotus{i}", "sphere", (lx2, 0.33, lz2), (0.20, 0.26, 0.20), LOTUS,
      rough=0.55, sss=0.4)
    e(f"LotusTip{i}", "sphere", (lx2, 0.46, lz2), (0.09, 0.11, 0.09),
      (0.97, 0.78, 0.80), rough=0.5, sss=0.5)
for i in range(dn(12)):
    cx0, cz0 = pad_clusters[(i * 4 + 1) % len(pad_clusters)]
    rx2 = cx0 + (lit01(980 + i * 7) - 0.5) * 2.2
    rz2 = cz0 + (lit01(981 + i * 7) - 0.5) * 2.2
    rr2 = 0.5 + lit01(982 + i * 7) * 0.5
    e(f"Ripple{i}", "sphere", (rx2, 0.072, rz2), (rr2 * 2, 0.015, rr2 * 1.8),
      (0.72, 0.78, 0.74), rough=0.3, alpha=0.20)
# Floating lamps: bronze bowls with a live flame (emissive only — the
# point-light budget is spent on the architecture's lanterns).
for i in range(12):
    fx = (lit01(1000 + i * 11) - 0.5) * 7.6
    fz = -15.0 + i * 2.6 + (lit01(1001 + i * 11) - 0.5) * 1.4
    e(f"LampFloatBowl{i}", "cube", (fx, 0.07, fz), (0.5, 0.5, 0.5),
      BRONZE, rough=0.5, metal=0.7, meshfile=BOWL)
    e(f"LampFloat{i}", "sphere", (fx, 0.20, fz), (0.13, 0.17, 0.13),
      (1.0, 0.80, 0.45), rough=0.4, emissive=(2.0, 1.15, 0.42))

# ------------------------------------------------------------ foreground arch
for sgn in (-1, 1):
    px = sgn * 12.5
    e(f"ArchPylon{sgn}Base", "cube", (px, 0.6, 17), (4.8, 1.2, 4.8), STONE_M, rough=0.9)
    e(f"ArchPylon{sgn}Shaft", "cube", (px, 4.1, 17), (3.7, 5.8, 3.7), STONE_L, rough=0.85)
    e(f"ArchPylon{sgn}Band", "cube", (px, 7.15, 17), (4.3, 0.5, 4.3), TRIM, rough=0.8)
    e(f"ArchPylon{sgn}Attic", "cube", (px, 8.2, 17), (3.3, 1.6, 3.3), STONE_M, rough=0.85)
    e(f"ArchPylon{sgn}Cap", "cube", (px, 9.15, 17), (3.8, 0.35, 3.8), TRIM, rough=0.8)
    # niche on the court face with a statue lamp glow
    e(f"ArchNiche{sgn}", "cube", (px - sgn * 1.87, 3.4, 17), (0.1, 3.4, 1.5),
      STONE_D, rough=0.9)
    e(f"LampArchNiche{sgn}", "sphere", (px - sgn * 2.0, 4.3, 17), (0.22, 0.22, 0.22),
      (1.0, 0.82, 0.5), rough=0.4, emissive=(1.6, 1.0, 0.42))
arch_boxes("ArchRingA", 0, 7.0, 16.35, 12.5, 6.0, 1.15, 1.15, 21, 0, STONE_M)
arch_boxes("ArchRingB", 0, 7.0, 17.65, 12.5, 6.0, 1.15, 1.15, 21, 0, STONE_M)
arch_boxes("ArchMold", 0, 7.0, 17.0, 11.05, 5.15, 0.5, 2.9, 21, 0, TRIM)
e("ArchKeystone", "cube", (0, 13.35, 17), (1.9, 2.1, 2.9), TRIM, rough=0.8)
e("ArchMedallion", "sphere", (0, 12.55, 18.62), (1.7, 1.7, 0.3), GOLD,
  rough=0.32, metal=0.85)
e("ArchMedallionB", "sphere", (0, 12.55, 15.38), (1.7, 1.7, 0.3), GOLD,
  rough=0.32, metal=0.85)

# ------------------------------------------------------------ arcaded wings
def wing(tag, sgn):
    fx = sgn * 15.0                 # column line (court face)
    bx = fx + sgn * 2.6             # recessed back wall
    z0, z1 = -20.0, 16.0
    zc = (z0 + z1) / 2.0
    length = z1 - z0
    bays = 8
    pitch = length / bays
    bay_c = [z0 + pitch * (i + 0.5) for i in range(bays)]
    col_edges = [z0 + pitch * i for i in range(bays + 1)]
    # stepped plinth carrying the arcade floor
    e(f"{tag}Plinth0", "cube", (fx + sgn * 1.15, 0.17, zc), (3.7, 0.34, length + 0.5),
      STONE_D, rough=0.9)
    e(f"{tag}Plinth1", "cube", (fx + sgn * 1.45, 0.48, zc), (3.1, 0.3, length + 0.3),
      STONE_L, rough=0.88)
    floor_y = 0.63
    # back wall (full height) + end caps
    e(f"{tag}BackWall", "cube", (bx, 4.85, zc), (0.55, 9.7, length), shade(STONE_D, 0.82), rough=0.9)
    for ei, ez in enumerate((z0 - 0.25, z1 + 0.25)):
        e(f"{tag}EndWall{ei}", "cube", (fx + sgn * 4.6, 4.85, ez), (9.2, 9.7, 0.5),
          shade(STONE_M, 0.92), rough=0.9)
    # columns on square plinths
    col_top = floor_y + 0.3 + 3.6
    for ci, cz2 in enumerate(col_edges):
        e(f"{tag}ColPlinth{ci}", "cube", (fx, floor_y + 0.15, cz2), (0.95, 0.3, 0.95),
          TRIM, rough=0.85)
        tint = 0.92 + lit01(1100 + ci * 13 + (0 if sgn < 0 else 500)) * 0.1
        e(f"{tag}Col{ci}", "cube", (fx, floor_y + 0.3, cz2),
          (1.0, 3.6 / 4.45, 1.0), shade((1.0, 1.0, 1.0), tint), rough=0.82,
          meshfile=COLUMN)
    # bay arches between columns + keystone drops + entablature band
    for bi, bzc in enumerate(bay_c):
        arch_boxes(f"{tag}Arch{bi}_", fx, col_top, bzc, pitch * 0.5, 1.5,
                   0.55, 0.55, 9, 90, STONE_L)
        e(f"{tag}Key{bi}", "cube", (fx, col_top + 1.28, bzc), (0.62, 0.75, 0.42),
          TRIM, rough=0.8)
    e(f"{tag}Architrave", "cube", (fx, col_top + 1.62, zc), (0.72, 0.5, length + 0.4),
      TRIM, rough=0.8)
    # per-bay openings on the recessed wall: doors, lit and dark windows
    for bi, bzc in enumerate(bay_c):
        wx = bx - sgn * 0.3
        if bi % 3 == 0:
            e(f"{tag}Door{bi}", "cube", (wx, floor_y + 1.35, bzc), (0.12, 2.7, 1.5),
              WOOD, rough=0.82)
            for si2 in range(3):
                e(f"{tag}DoorStrap{bi}_{si2}", "cube",
                  (wx - sgn * 0.07, floor_y + 0.6 + si2 * 0.8, bzc), (0.04, 0.1, 1.3),
                  BRONZE, rough=0.5, metal=0.7)
            e(f"{tag}DoorHandle{bi}", "sphere", (wx - sgn * 0.16, floor_y + 1.35, bzc - 0.5),
              (0.11, 0.11, 0.11), BRONZE, rough=0.4, metal=0.8)
            e(f"{tag}DoorLintel{bi}", "cube", (wx - sgn * 0.08, floor_y + 2.85, bzc),
              (0.18, 0.28, 1.9), TRIM, rough=0.8)
            arch_boxes(f"{tag}DoorArch{bi}_", wx - sgn * 0.06, floor_y + 2.7, bzc,
                       0.95, 0.55, 0.3, 0.24, 7, 90, TRIM)
        elif bi % 3 == 1:
            e(f"{tag}WinLit{bi}", "cube", (wx, floor_y + 1.7, bzc), (0.1, 2.0, 1.3),
              (0.95, 0.78, 0.48), rough=0.35, emissive=(1.35, 0.78, 0.38))
            e(f"{tag}WinMullV{bi}", "cube", (wx - sgn * 0.06, floor_y + 1.7, bzc),
              (0.05, 2.0, 0.09), WOOD, rough=0.8)
            e(f"{tag}WinMullH{bi}", "cube", (wx - sgn * 0.06, floor_y + 1.7, bzc),
              (0.05, 0.09, 1.3), WOOD, rough=0.8)
        else:
            e(f"{tag}WinDark{bi}", "cube", (wx, floor_y + 1.7, bzc), (0.1, 2.0, 1.3),
              (0.20, 0.24, 0.29), rough=0.35, metal=0.25)
            for sgi, sgn2 in enumerate((-1, 1)):
                e(f"{tag}Shut{bi}_{sgi}", "cube",
                  (wx - sgn * 0.18, floor_y + 1.7, bzc + sgn2 * 0.95),
                  (0.06, 2.0, 0.62), shade(WOOD, 0.7), rough=0.85,
                  rot=q((0, 1, 0), sgn2 * sgn * -24))
        # hanging lantern under the arch crown
        e(f"{tag}LampChain{bi}", "cube", (fx, col_top + 1.15, bzc), (0.05, 0.85, 0.05),
          BRONZE, rough=0.5, metal=0.7)
        hot = bi in (2, 5)
        lname = f"LampWing{tag[-1]}{bi}Head" if hot else f"LampGlow{tag}{bi}"
        lem = (2.2, 1.35, 0.6) if hot else (1.5, 0.95, 0.45)
        lsc = 0.27 if hot else 0.23
        e(lname, "sphere", (fx, col_top + 0.62, bzc), (lsc, lsc * 1.15, lsc),
          (1.0, 0.85, 0.55), rough=0.4, emissive=lem)
        e(f"{tag}LampCap{bi}", "cube", (fx, col_top + 0.82, bzc), (0.34, 0.1, 0.34),
          BRONZE, rough=0.5, metal=0.7)
        # planter between columns on the plinth edge
        pz2 = fx - sgn * 1.15
        e(f"{tag}Planter{bi}", "cube", (pz2, floor_y + 0.22, bzc), (0.62, 0.44, 1.9),
          shade(STONE_D, 1.05), rough=0.9)
        for pj, (pox, poy, poz, psc) in enumerate(((0, 0.62, -0.5, 0.4),
                                                   (0.1, 0.72, 0.05, 0.48),
                                                   (-0.05, 0.6, 0.55, 0.38))):
            e(f"{tag}Plant{bi}_{pj}", "sphere",
              (pz2 + pox * sgn, floor_y + poy, bzc + poz), (psc * 1.25, psc * 0.9, psc * 1.25),
              (LEAF1, LEAF2, LEAF_D)[pj % 3], rough=0.95, sss=0.35, wind=0.35)
    # balcony: slab, balusters, handrail, newels
    bal_y = col_top + 1.87
    e(f"{tag}BalconySlab", "cube", (fx - sgn * 0.35, bal_y, zc), (1.7, 0.32, length + 0.4),
      STONE_L, rough=0.85)
    e(f"{tag}BalconyFascia", "cube", (fx - sgn * 1.12, bal_y - 0.22, zc),
      (0.22, 0.3, length + 0.4), TRIM, rough=0.8)
    nb = dn(66)
    for i in range(nb):
        bz3 = z0 + 0.4 + i * (length - 0.8) / max(1, nb - 1)
        e(f"{tag}Baluster{i}", "cube", (fx - sgn * 1.05, bal_y + 0.47, bz3),
          (0.15, 0.62, 0.13), shade(STONE_L, 0.95 + lit01(1200 + i) * 0.08), rough=0.85)
    e(f"{tag}Handrail", "cube", (fx - sgn * 1.05, bal_y + 0.84, zc),
      (0.18, 0.13, length + 0.4), TRIM, rough=0.75)
    for ni, nz in enumerate((z0 + 0.2, z1 - 0.2)):
        e(f"{tag}Newel{ni}", "cube", (fx - sgn * 1.05, bal_y + 0.55, nz),
          (0.24, 1.1, 0.24), STONE_M, rough=0.85)
        e(f"{tag}NewelBall{ni}", "sphere", (fx - sgn * 1.05, bal_y + 1.2, nz),
          (0.3, 0.3, 0.3), GOLD, rough=0.35, metal=0.8)
    # upper windows on the recessed wall above the balcony, some lit
    for bi, bzc in enumerate(bay_c):
        wx = bx - sgn * 0.3
        lit_up = bi % 4 == 1
        e(f"{tag}UpWin{bi}", "cube", (wx, bal_y + 2.3, bzc), (0.1, 1.9, 1.15),
          (0.95, 0.78, 0.48) if lit_up else (0.19, 0.23, 0.28),
          rough=0.35, emissive=(1.2, 0.72, 0.36) if lit_up else None)
        arch_boxes(f"{tag}UpArch{bi}_", wx - sgn * 0.05, bal_y + 3.25, bzc,
                   0.72, 0.5, 0.28, 0.22, 7, 90, TRIM)
        e(f"{tag}UpSill{bi}", "cube", (wx - sgn * 0.1, bal_y + 1.3, bzc),
          (0.22, 0.16, 1.5), TRIM, rough=0.8)
    # molding strings + cornice stack + parapet
    for mi2, my in enumerate((bal_y + 0.95, bal_y + 3.55)):
        e(f"{tag}String{mi2}", "cube", (bx - sgn * 0.36, my, zc), (0.18, 0.22, length),
          TRIM, rough=0.8)
    top_y = bal_y + 3.9
    for ci2, (cy2, cd, ch) in enumerate(((top_y, 0.85, 0.28), (top_y + 0.26, 1.1, 0.26),
                                         (top_y + 0.5, 1.35, 0.3))):
        e(f"{tag}Cornice{ci2}", "cube", (fx - sgn * (cd * 0.5 - 0.3) + sgn * 0.3, cy2, zc),
          (cd, ch, length + 0.5), TRIM if ci2 == 1 else STONE_L, rough=0.8)
    e(f"{tag}Parapet", "cube", (fx + sgn * 1.6, top_y + 0.95, zc), (3.4, 0.85, length),
      STONE_M, rough=0.88)
    for bi, bzc in enumerate(bay_c):
        e(f"{tag}Domelet{bi}", "sphere", (fx + sgn * 0.3, top_y + 1.15, bzc),
          (1.9, 1.15, 1.9), shade(STONE_D, 0.82), rough=0.9)
        e(f"{tag}DomeletFin{bi}", "sphere", (fx + sgn * 0.3, top_y + 1.78, bzc),
          (0.22, 0.34, 0.22), GOLD, rough=0.35, metal=0.8)
    # corner turrets with dome caps closing both ends
    for ti, tz in enumerate((z0 - 0.4, z1 + 0.4)):
        e(f"{tag}Turret{ti}", "cube", (fx + sgn * 2.0, 6.15, tz), (4.6, 12.3, 4.6),
          STONE_L, rough=0.87)
        e(f"{tag}TurretBand{ti}", "cube", (fx + sgn * 2.0, 10.9, tz), (5.0, 0.4, 5.0),
          TRIM, rough=0.8)
        e(f"{tag}TurretDome{ti}", "sphere", (fx + sgn * 2.0, 12.6, tz), (5.0, 2.7, 5.0),
          shade(STONE_M, 0.9), rough=0.88)
        e(f"{tag}TurretFin{ti}", "sphere", (fx + sgn * 2.0, 14.15, tz), (0.4, 0.55, 0.4),
          GOLD, rough=0.35, metal=0.8)
    # ivy: hanging strips from the architrave + patches on the back wall
    for i in range(dn(26)):
        bi = i % bays
        iz = bay_c[bi] + (lit01(1300 + i * 3) - 0.5) * 3.6
        ilen = 0.9 + lit01(1301 + i * 3) * 1.8
        e(f"{tag}Ivy{i}", "cube", (fx - sgn * 0.42, col_top + 1.85 - ilen / 2, iz),
          (0.09, ilen, 0.3), IVY if i % 2 else LEAF2, rough=0.95, sss=0.3, wind=0.45)
    for i in range(dn(10)):
        bi = i % bays
        e(f"{tag}IvyPatch{i}", "cube",
          (bx - sgn * 0.34, floor_y + 1.2 + lit01(1350 + i) * 2.2,
           bay_c[bi] + (lit01(1351 + i) - 0.5) * 3.4),
          (0.06, 0.9 + lit01(1352 + i) * 1.4, 0.7), IVY, rough=0.95, wind=0.3)


wing("WinW", -1)
wing("WinE", 1)

# ------------------------------------------------------------ domed pavilion
PAV_Z = -23.8
for ti, (tw, td, ty) in enumerate(((20, 12, 0.275), (18, 11, 0.83), (16, 10, 1.38))):
    e(f"Podium{ti}", "cube", (0, ty, -24), (tw, 0.55, td), STONE_M if ti < 2 else STONE_L,
      rough=0.88)
pod_top = 1.65
for si in range(4):
    e(f"PavStep{si}", "cube", (0, pod_top - 0.33 * (si + 1) + 0.165, -18.55 + si * 0.62),
      (7.0, 0.33, 0.66), STONE_L, rough=0.85)
# portico columns + entablature with dentil frieze
for ci in range(6):
    cxp = -6.25 + ci * 2.5
    e(f"PavColPlinth{ci}", "cube", (cxp, pod_top + 0.15, -20.2), (1.1, 0.3, 1.1),
      TRIM, rough=0.85)
    tint = 0.94 + lit01(1400 + ci) * 0.08
    e(f"PavCol{ci}", "cube", (cxp, pod_top + 0.3, -20.2), (1.35, 6.4 / 4.45, 1.35),
      shade((1.0, 1.0, 1.0), tint), rough=0.82, meshfile=COLUMN)
ent_y = pod_top + 0.3 + 6.4
e("PavFrieze", "cube", (0, ent_y + 0.28, -20.2), (14.8, 0.55, 1.7), STONE_M, rough=0.88)
for di in range(dn(29)):
    dx = -7.0 + di * 0.5
    e(f"Dentil{di}", "cube", (dx, ent_y - 0.05, -20.2 + 0.95), (0.26, 0.34, 0.22),
      STONE_D, rough=0.85)
e("PavCornice", "cube", (0, ent_y + 0.72, -20.2), (15.4, 0.38, 2.1), TRIM, rough=0.8)
beam("PedL", (-7.4, ent_y + 0.9, -20.2), (0, ent_y + 2.9, -20.2), 0.5, 0.55, STONE_L, rough=0.85)
beam("PedR", (7.4, ent_y + 0.9, -20.2), (0, ent_y + 2.9, -20.2), 0.5, 0.55, STONE_L, rough=0.85)
for pi2, (pw, py2) in enumerate(((9.6, ent_y + 1.25), (6.4, ent_y + 1.85), (3.2, ent_y + 2.4))):
    e(f"PedFill{pi2}", "cube", (0, py2, -20.2), (pw, 0.55, 1.2), STONE_M, rough=0.88)
e("PedMedal", "sphere", (0, ent_y + 1.65, -19.35), (1.5, 1.5, 0.28), GOLD,
  rough=0.32, metal=0.85)
e("PedFinial", "sphere", (0, ent_y + 3.25, -20.2), (0.42, 0.55, 0.42), GOLD,
  rough=0.35, metal=0.8)
# cella walls, door, niches with statues
e("CellaBack", "cube", (0, pod_top + 3.8, -25.6), (13.2, 7.6, 0.8), shade(STONE_D, 1.12), rough=0.95)
for sgn in (-1, 1):
    e(f"CellaSide{sgn}", "cube", (sgn * 6.2, pod_top + 3.8, -23.1), (0.8, 7.6, 5.2),
      shade(STONE_D, 1.12), rough=0.95)
e("CellaRoof", "cube", (0, pod_top + 7.75, -23.3), (13.6, 0.5, 6.0), STONE_D, rough=0.9)
e("DoorRecess", "cube", (0, pod_top + 2.1, -25.14), (2.3, 4.2, 0.16), (0.16, 0.12, 0.09),
  rough=0.9)
for sgn in (-1, 1):
    e(f"DoorLeaf{sgn}", "cube", (sgn * 0.52, pod_top + 2.0, -25.05), (0.98, 4.0, 0.12),
      WOOD, rough=0.8)
    for si2 in range(3):
        e(f"DoorStrap{sgn}_{si2}", "cube", (sgn * 0.52, pod_top + 0.8 + si2 * 1.3, -24.96),
          (0.9, 0.12, 0.05), BRONZE, rough=0.45, metal=0.75)
    e(f"DoorRing{sgn}", "sphere", (sgn * 0.16, pod_top + 2.0, -24.92), (0.11, 0.11, 0.06),
      BRONZE, rough=0.4, metal=0.8)
arch_boxes("DoorCrown_", 0, pod_top + 4.2, -25.05, 1.4, 1.0, 0.45, 0.3, 9, 0, TRIM)
e("DoorSill", "cube", (0, pod_top + 0.12, -24.95), (2.9, 0.24, 0.5), TRIM, rough=0.8)
for sgn in (-1, 1):
    nx = sgn * 3.7
    e(f"Niche{sgn}", "cube", (nx, pod_top + 2.2, -25.12), (1.5, 4.4, 0.14), STONE_D, rough=0.9)
    e(f"StatuePed{sgn}", "cube", (nx, pod_top + 0.55, -24.55), (1.15, 1.1, 1.15),
      STONE_M, rough=0.88)
    e(f"Statue{sgn}", "cube", (nx, pod_top + 1.1, -24.55), (1.3, 1.3, 1.3),
      (0.96, 0.96, 0.96), rough=0.7, meshfile=STATUE)
    arch_boxes(f"NicheArch{sgn}_", nx, pod_top + 4.4, -25.05, 0.95, 0.65, 0.32, 0.26, 7, 0, TRIM)
# the four real point lights of the pavilion (budget: 4 wing + 4 here)
for sgn, nm in ((-1, "L"), (1, "R")):
    e(f"LampStand{sgn}", "cube", (sgn * 1.9, pod_top + 0.85, -24.7), (0.1, 1.7, 0.1),
      BRONZE, rough=0.45, metal=0.75)
    e(f"LampStandBowl{sgn}", "cube", (sgn * 1.9, pod_top + 1.78, -24.7), (0.55, 0.55, 0.55),
      BRONZE, rough=0.45, metal=0.7, meshfile=BOWL)
    e(f"LampDoor{nm}Head", "sphere", (sgn * 1.9, pod_top + 2.02, -24.7), (0.3, 0.3, 0.3),
      (1.0, 0.85, 0.55), rough=0.4, emissive=(2.4, 1.5, 0.7))
    e(f"LampPorticoChain{nm}", "cube", (sgn * 5.0, ent_y - 0.35, -20.2), (0.05, 0.7, 0.05),
      BRONZE, rough=0.5, metal=0.7)
    e(f"LampPortico{nm}Head", "sphere", (sgn * 5.0, ent_y - 0.85, -20.2), (0.32, 0.38, 0.32),
      (1.0, 0.85, 0.55), rough=0.4, emissive=(2.2, 1.35, 0.6))
# offering bowls with fruit on the steps
for oi, (ox, oz) in enumerate(((-2.6, -18.2), (2.6, -18.2), (0, -17.4))):
    e(f"Offering{oi}", "cube", (ox, 0.42, oz), (0.85, 0.85, 0.85), BRONZE,
      rough=0.5, metal=0.7, meshfile=BOWL)
    for fj, (fox, foy, foz, fc) in enumerate(((0, 0.3, 0, (0.9, 0.55, 0.15)),
                                              (0.14, 0.3, 0.08, (0.8, 0.2, 0.15)),
                                              (-0.13, 0.3, -0.05, (0.85, 0.7, 0.2)))):
        e(f"OfferingFruit{oi}_{fj}", "sphere", (ox + fox, 0.42 + foy, oz + foz),
          (0.17, 0.17, 0.17), fc, rough=0.5, sheen=0.4)
# drum + ribbed dome + gilded finial
e("PavDrum", "cube", (0, pod_top + 7.7, PAV_Z), (1, 1, 1), (1.0, 1.0, 1.0),
  rough=0.85, meshfile=DRUM)
e("PavDome", "cube", (0, pod_top + 10.25, PAV_Z), (1, 1, 1), (1.0, 0.98, 0.94),
  rough=0.72, meshfile=DOME)
e("PavFinial", "cube", (0, pod_top + 16.15, PAV_Z), (1.25, 1.25, 1.25), (1.05, 1.02, 0.95),
  rough=0.35, metal=0.85, meshfile=FINIAL)
e("LampFinialFlame", "sphere", (0, pod_top + 18.35, PAV_Z), (0.3, 0.42, 0.3),
  (1.0, 0.75, 0.4), rough=0.4, emissive=(2.0, 1.15, 0.45))
# drum windows and gilded bands
for wi in range(12):
    wa = math.pi * 2 * wi / 12
    e(f"DrumWin{wi}", "cube",
      (math.sin(wa) * 6.15, pod_top + 8.9, PAV_Z + math.cos(wa) * 6.15),
      (0.8, 1.25, 0.7), (0.16, 0.19, 0.23), rough=0.35, metal=0.2,
      rot=q((0, 1, 0), math.degrees(wa)))
e("DrumBandGold", "sphere", (0, pod_top + 7.85, PAV_Z), (13.45, 0.32, 13.45),
  GOLD, rough=0.35, metal=0.85)
e("DrumBandTop", "sphere", (0, pod_top + 10.28, PAV_Z), (13.4, 0.3, 13.4),
  TRIM, rough=0.8)

# ------------------------------------------------------------ gardens/props
def leaf_cluster(tag, x, y, z, s=1.0, tones=((0, 0.5, 0, 0.85), (0.55, 0.38, 0.2, 0.6),
                                             (-0.5, 0.4, -0.15, 0.65))):
    for j, (ox, oy, oz, sc) in enumerate(tones):
        e(f"{tag}{j}", "sphere", (x + ox * s, y + oy * s, z + oz * s),
          (sc * 1.15 * s, sc * 0.8 * s, sc * 1.15 * s),
          (LEAF1, LEAF2, LEAF_D)[j % 3], rough=0.95, sss=0.35, wind=0.3)


def round_tree(tag, x, z, s=1.0):
    e(f"{tag}Planter", "cube", (x, 0.4, z), (3.0 * s, 0.8, 3.0 * s), STONE_D, rough=0.9)
    e(f"{tag}Soil", "cube", (x, 0.82, z), (2.7 * s, 0.08, 2.7 * s), (0.30, 0.24, 0.17),
      rough=1.0)
    e(f"{tag}Trunk", "cube", (x, 1.9 * s, z), (0.3 * s, 2.4 * s, 0.3 * s),
      (0.40, 0.30, 0.18), rough=0.95)
    leaf_cluster(tag + "Canopy", x, 3.1 * s, z, s=s,
                 tones=((0, 0.4, 0, 1.5), (0.8, 0.05, 0.35, 1.05),
                        (-0.7, 0.15, -0.4, 1.1), (0.35, -0.25, -0.6, 0.9),
                        (-0.4, -0.2, 0.55, 0.85), (0.05, 0.95, -0.15, 0.9)))


round_tree("TreeSW", -13.2, 13.0, 1.3)
round_tree("TreeSE", 13.2, 13.0, 1.3)
round_tree("TreeNW", -13.2, -16.5, 1.15)
round_tree("TreeNE", 13.2, -16.5, 1.15)


def cypress(tag, x, z, h=5.2):
    e(f"{tag}Pot", "cube", (x, 0.35, z), (1.5, 0.7, 1.5), STONE_D, rough=0.9)
    e(f"{tag}Trunk", "cube", (x, 1.0, z), (0.22, 0.9, 0.22), (0.38, 0.28, 0.17), rough=0.95)
    for j, (yy, rr) in enumerate(((0.5, 1.0), (0.42, 0.82), (0.4, 0.66), (0.38, 0.5), (0.34, 0.34))):
        e(f"{tag}Tier{j}", "sphere", (x, 1.2 + j * h * 0.185, z),
          (rr * 1.6, h * 0.3, rr * 1.6), LEAF_D if j % 2 else (0.08, 0.22, 0.08),
          rough=0.95, sss=0.25, wind=0.25)
    e(f"{tag}Tip", "sphere", (x, 1.2 + h * 0.92, z), (0.35, 0.7, 0.35), LEAF_D,
      rough=0.95, wind=0.25)


cypress("CypNW", -8.4, -17.6)
cypress("CypNE", 8.4, -17.6)
cypress("CypSW", -8.6, 15.8, 4.4)
cypress("CypSE", 8.6, 15.8, 4.4)

# long planters flanking the pool with flowers
for sgn in (-1, 1):
    for i in range(9):
        pz3 = -14.5 + i * 3.35
        if abs(pz3) < 1.8:
            continue  # cross-axis gap at mid-court
        px3 = sgn * 7.3
        e(f"PoolPlant{sgn}_{i}", "cube", (px3, 0.3, pz3), (1.15, 0.6, 2.7),
          shade(STONE_D, 1.05), rough=0.9)
        e(f"PoolPlantSoil{sgn}_{i}", "cube", (px3, 0.62, pz3), (0.95, 0.06, 2.5),
          (0.30, 0.24, 0.17), rough=1.0)
        leaf_cluster(f"PoolLeaf{sgn}_{i}_", px3, 0.75, pz3, s=0.85)
        for fj in range(2):
            e(f"PoolFlower{sgn}_{i}_{fj}", "sphere",
              (px3 + (lit01(1500 + i * 9 + fj) - 0.5) * 0.7, 1.05,
               pz3 + (lit01(1501 + i * 9 + fj) - 0.5) * 2.0),
              (0.12, 0.12, 0.12), LOTUS if fj else (0.95, 0.82, 0.45), rough=0.5, sss=0.4)
# hedge rows with knotted sphere tops along the outer walkways
for sgn in (-1, 1):
    e(f"Hedge{sgn}", "cube", (sgn * 10.6, 0.4, -1.5), (0.85, 0.8, 30), LEAF_D, rough=0.98)
    nh = dn(21)
    for i in range(nh):
        hz = -15.5 + i * 1.45
        e(f"HedgeTop{sgn}_{i}", "sphere", (sgn * 10.6, 0.95, hz), (1.05, 0.55, 1.05),
          (0.12, 0.30, 0.12) if i % 2 else LEAF_D, rough=0.98, wind=0.2)
# stone benches facing the water
for bi2, (bx9, bz9, brot) in enumerate(((-8.8, -6, 90), (8.8, -6, -90),
                                        (-8.8, 6, 90), (8.8, 6, -90))):
    byaw = q((0, 1, 0), brot)
    for part, (ox, oy, oz, sx, sy, sz) in enumerate((
            (0, 0.5, 0, 2.3, 0.16, 0.62), (-0.85, 0.25, 0, 0.35, 0.5, 0.55),
            (0.85, 0.25, 0, 0.35, 0.5, 0.55), (0, 0.95, -0.3, 2.3, 0.55, 0.14))):
        ca, sa = math.cos(math.radians(brot)), math.sin(math.radians(brot))
        e(f"Bench{bi2}_{part}", "cube",
          (bx9 + ox * ca + oz * sa, oy, bz9 - ox * sa + oz * ca), (sx, sy, sz),
          STONE_M, rough=0.88, rot=byaw if part == 3 else byaw)
# amphorae by the wing doors and flanking the pavilion door
for sgn in (-1, 1):
    for ai, az in enumerate((-17.75, -8.75, 0.25, 9.25)):
        asc = 0.85 + lit01(1600 + ai + (0 if sgn < 0 else 50)) * 0.3
        tint = 0.85 + lit01(1601 + ai) * 0.3
        e(f"Amph{sgn}_{ai}", "cube", (sgn * 13.4, 0.63, az + 1.35),
          (asc, asc, asc), shade((1.0, 1.0, 1.0), tint), rough=0.75, meshfile=AMPHORA)
for sgn in (-1, 1):
    e(f"AmphPav{sgn}", "cube", (sgn * 2.9, pod_top, -24.3), (1.35, 1.35, 1.35),
      (0.95, 0.92, 0.88), rough=0.75, meshfile=AMPHORA)
# a fallen column drum + capital by the east wing (quiet storytelling)
e("BrokenDrum0", "cube", (12.7, 0.56, 5.2), (1.15, 1.15, 1.15), (0.98, 0.97, 0.94),
  rough=0.92, rot=q((0, 0, 1), 93), meshfile=DRUMBIT)
e("BrokenDrum1", "cube", (12.15, 0.5, 6.55), (1.05, 1.05, 1.05), (0.94, 0.93, 0.90),
  rough=0.92, rot=qmul(q((0, 1, 0), 28), q((0, 0, 1), 88)), meshfile=DRUMBIT)
e("BrokenCap", "cube", (13.4, 0.06, 6.9), (1.55, 0.8, 1.55), (0.9, 0.88, 0.84),
  rough=0.92, rot=q((0, 0, 1), 10), meshfile=DRUMBIT)
for i in range(dn(9)):
    e(f"StoneChip{i}", "cube",
      (12.4 + (lit01(1700 + i * 3) - 0.5) * 2.4, 0.09,
       6.0 + (lit01(1701 + i * 3) - 0.5) * 2.6),
      (0.16 + lit01(1702 + i * 3) * 0.2, 0.12, 0.2), STONE_D, rough=0.95,
      rot=q((0, 1, 0), lit01(1703 + i * 3) * 180.0))
# fallen-leaf drifts near planters, steps and the pool's south end
LEAF_FALL = [(0.78, 0.52, 0.22), (0.70, 0.38, 0.16), (0.85, 0.64, 0.30), (0.62, 0.44, 0.20)]
for i in range(dn(110)):
    zone = i % 4
    if zone == 0:
        lx3, lz3 = -7.3 + (lit01(1800 + i * 3) - 0.5) * 2.4, (lit01(1801 + i * 3) - 0.5) * 28
    elif zone == 1:
        lx3, lz3 = 7.3 + (lit01(1800 + i * 3) - 0.5) * 2.4, (lit01(1801 + i * 3) - 0.5) * 28
    elif zone == 2:
        lx3, lz3 = (lit01(1800 + i * 3) - 0.5) * 5.0, 13.0 + lit01(1801 + i * 3) * 3.0
    else:
        lx3, lz3 = (lit01(1800 + i * 3) - 0.5) * 12.0, -17.5 + lit01(1801 + i * 3) * 2.4
    e(f"FallenLeaf{i}", "cube", (lx3, 0.05, lz3), (0.2, 0.02, 0.13),
      LEAF_FALL[i % 4], rough=0.9, rot=q((0, 1, 0), lit01(1802 + i * 3) * 360.0))

# ------------------------------------------------------------ detail pass
# A second authorship pass: facade ornament, fountain, lanterns,
# banners, niches and ground dressing, layered over the main build.
for sgn in (-1, 1):
    fx = sgn * 15.0
    bx = sgn * 17.6
    floor_y = 0.63
    col_top = floor_y + 0.3 + 3.6
    bal_y = col_top + 1.87
    bay_c = [-20.0 + 4.5 * (i + 0.5) for i in range(8)]
    tag = "W" if sgn < 0 else "E"
    # pilaster strips at every bay division on the back wall
    for i in range(9):
        e(f"Det{tag}Pil{i}", "cube", (bx - sgn * 0.30, 4.85, -20.0 + 4.5 * i),
          (0.16, 9.4, 0.55), TRIM, rough=0.85)
    # gilded spandrel medallions on the architrave face
    for i, bzc in enumerate(bay_c):
        e(f"Det{tag}Medal{i}", "sphere", (fx - sgn * 0.40, col_top + 1.62, bzc),
          (0.16, 0.85, 0.85), GOLD, rough=0.35, metal=0.8)
    # corbels under the balcony slab
    for i in range(23):
        e(f"Det{tag}Corbel{i}", "cube", (fx - sgn * 1.0, bal_y - 0.45, -19.3 + i * 1.57),
          (0.62, 0.2, 0.3), STONE_M, rough=0.88, rot=q((0, 0, 1), -sgn * 38))
    # flower boxes under the lit windows
    for bi in (1, 4, 7):
        wz = bay_c[bi]
        e(f"Det{tag}FlwBox{bi}", "cube", (bx - sgn * 0.55, floor_y + 0.62, wz),
          (0.36, 0.3, 1.5), STONE_D, rough=0.9)
        for j, zo in enumerate((-0.5, 0.0, 0.5)):
            e(f"Det{tag}Flw{bi}_{j}", "sphere", (bx - sgn * 0.55, floor_y + 0.85, wz + zo),
              (0.42, 0.34, 0.42), LEAF2, rough=0.95)
            e(f"Det{tag}FlwDot{bi}_{j}", "sphere", (bx - sgn * 0.72, floor_y + 0.98, wz + zo),
              (0.11, 0.11, 0.11), LOTUS if j % 2 else (0.95, 0.82, 0.45), rough=0.5)
    for bi in (1, 5):
        wz = bay_c[bi]
        e(f"Det{tag}FlwUp{bi}", "cube", (bx - sgn * 0.55, bal_y + 1.12, wz),
          (0.36, 0.3, 1.4), STONE_D, rough=0.9)
        for j, zo in enumerate((-0.4, 0.35)):
            e(f"Det{tag}FlwUpLeaf{bi}_{j}", "sphere", (bx - sgn * 0.55, bal_y + 1.34, wz + zo),
              (0.4, 0.32, 0.4), LEAF1, rough=0.95)
    # statue niches in the two dark-window bays
    for ni, bi in enumerate((2, 6)):
        wz = bay_c[bi]
        e(f"Det{tag}Niche{ni}", "cube", (bx - sgn * 0.32, floor_y + 1.55, wz),
          (0.18, 3.1, 1.3), shade(STONE_D, 0.75), rough=0.95)
        e(f"Det{tag}NicheStatue{ni}", "cube", (bx - sgn * 0.62, floor_y + 0.08, wz),
          (0.62, 0.62, 0.62), (0.95, 0.94, 0.90), rough=0.75, meshfile=STATUE)
        arch_boxes(f"Det{tag}NicheArch{ni}_", bx - sgn * 0.34, floor_y + 3.1, wz,
                   0.85, 0.55, 0.3, 0.24, 7, 90, TRIM)
    # woven rugs at the door thresholds
    for ri, bi in enumerate((0, 3, 6)):
        wz = bay_c[bi]
        e(f"Det{tag}Rug{ri}", "cube", (bx - sgn * 1.15, floor_y + 0.03, wz),
          (1.5, 0.05, 1.9), (0.42, 0.14, 0.16) if ri % 2 else (0.16, 0.20, 0.34),
          rough=0.95, sheen=0.5)
        e(f"Det{tag}RugIn{ri}", "cube", (bx - sgn * 1.15, floor_y + 0.065, wz),
          (1.15, 0.02, 1.5), (0.62, 0.44, 0.24), rough=0.95, sheen=0.5)
    # windows on the end walls (lit to the south court, dark to the north)
    for ei, (ez, lit_e) in enumerate(((16.25, True), (-20.25, False))):
        fz = ez + (0.31 if ei == 0 else -0.31)
        e(f"DetEndWin{sgn}_{ei}", "cube", (fx + sgn * 3.2, 3.1, fz), (1.35, 2.3, 0.12),
          (0.95, 0.78, 0.48) if lit_e else (0.17, 0.20, 0.25), rough=0.35,
          emissive=(1.15, 0.68, 0.34) if lit_e else None)
        arch_boxes(f"DetEndArch{sgn}_{ei}_", fx + sgn * 3.2, 4.25, fz,
                   0.85, 0.6, 0.32, 0.24, 7, 0, TRIM)

# pavilion ornament: acroteria, podium stud bands, drum corbels,
# cella side windows, flank statues
for sgn in (-1, 1):
    e(f"DetAcro{sgn}", "cube", (sgn * 7.4, ent_y + 0.95, -20.2), (0.55, 0.55, 0.55),
      (1.0, 0.98, 0.92), rough=0.35, metal=0.85, meshfile=FINIAL)
    sb = pod_top - 0.55
    e(f"DetPavStatuePed{sgn}", "cube", (sgn * 8.2, sb + 0.45, -19.2), (1.25, 0.9, 1.25),
      STONE_M, rough=0.88)
    e(f"DetPavStatue{sgn}", "cube", (sgn * 8.2, sb + 0.9, -19.2), (1.12, 1.12, 1.12),
      (0.96, 0.95, 0.91), rough=0.7, meshfile=STATUE)
    for wi, wz in enumerate((-24.3, -22.2)):
        lit_side = wi == 0
        e(f"DetCellaWin{sgn}_{wi}", "cube", (sgn * 6.62, pod_top + 4.1, wz),
          (0.12, 1.9, 1.05), (0.95, 0.78, 0.48) if lit_side else (0.17, 0.20, 0.25),
          rough=0.35, emissive=(1.1, 0.65, 0.32) if lit_side else None)
        e(f"DetCellaSill{sgn}_{wi}", "cube", (sgn * 6.68, pod_top + 3.05, wz),
          (0.24, 0.16, 1.35), TRIM, rough=0.8)
for ti, (fy, fz, fx0) in enumerate(((0.40, -17.88, -9.0), (0.95, -18.38, -8.4))):
    for si in range(int(18.0 / 1.2) + 1):
        e(f"DetStud{ti}_{si}", "cube", (fx0 + si * 1.2, fy, fz), (0.42, 0.3, 0.22),
          TRIM, rough=0.85)
for ci in range(16):
    ca = math.pi * 2 * ci / 16
    e(f"DetDrumCorbel{ci}", "cube",
      (math.sin(ca) * 6.45, pod_top + 7.32, PAV_Z + math.cos(ca) * 6.45),
      (0.5, 0.55, 0.45), STONE_D, rough=0.9, rot=q((0, 1, 0), math.degrees(ca)))
# festival banners between the portico columns
for gi, gx in enumerate((-5.0, -2.5, 0.0, 2.5, 5.0)):
    bcol = (0.52, 0.15, 0.13) if gi % 2 == 0 else (0.16, 0.22, 0.38)
    e(f"DetBanner{gi}", "cube", (gx, ent_y - 1.55, -19.5), (1.3, 2.4, 0.06), bcol,
      rough=0.85, sheen=0.55, wind=0.5)
    e(f"DetBannerBand{gi}", "cube", (gx, ent_y - 2.62, -19.5), (1.3, 0.28, 0.07), GOLD,
      rough=0.6, sheen=0.4, wind=0.5)
    e(f"DetBannerRod{gi}", "cube", (gx, ent_y - 0.12, -19.5), (1.6, 0.09, 0.09), BRONZE,
      rough=0.45, metal=0.75)

# great arch ornament: quoins, niche statues on shelves, attic finials,
# gilded bosses along the outer ring
for sgn in (-1, 1):
    px = sgn * 12.5
    for qi in range(5):
        qy = 1.55 + qi * 1.24
        qs = 0.52 if qi % 2 else 0.42
        for qj, qx in enumerate((px - 1.82, px + 1.82)):
            e(f"DetQuoin{sgn}_{qi}_{qj}", "cube", (qx, qy, 15.18), (qs, 0.6, qs),
              TRIM if qi % 2 else STONE_M, rough=0.85)
    e(f"DetArchShelf{sgn}", "cube", (px - sgn * 2.0, 1.62, 17), (1.0, 0.18, 1.2), TRIM,
      rough=0.85)
    e(f"DetArchStatue{sgn}", "cube", (px - sgn * 2.05, 1.72, 17), (0.95, 0.95, 0.95),
      (0.95, 0.94, 0.90), rough=0.75, meshfile=STATUE)
    e(f"DetArchFin{sgn}", "cube", (px, 9.32, 17), (0.9, 0.9, 0.9), (1.0, 0.98, 0.92),
      rough=0.35, metal=0.85, meshfile=FINIAL)
for bi in range(21):
    am = math.pi * (bi + 0.5) / 21
    e(f"DetBoss{bi}", "sphere", (math.cos(am) * 12.5, 7.0 + math.sin(am) * 6.0, 15.74),
      (0.36, 0.36, 0.2), GOLD, rough=0.35, metal=0.8)

# pool fountain near the north end: bronze bowl on a pedestal with
# a central jet, six arc jets and splash rings
FZ = -13.8
e("DetFountainPed", "cube", (0, 0.37, FZ), (1.15, 0.7, 1.15), STONE_M, rough=0.85, wet=0.6)
e("DetFountainStem", "cube", (0, 1.12, FZ), (0.3, 0.85, 0.3), BRONZE, rough=0.45, metal=0.75)
e("DetFountainBowl", "cube", (0, 1.5, FZ), (1.7, 1.7, 1.7), (0.95, 0.93, 0.88), rough=0.5,
  metal=0.7, meshfile=BOWL)
e("DetFountainWater", "sphere", (0, 1.74, FZ), (1.15, 0.1, 1.15), WATER, rough=0.1,
  refl=0.9, wet=1.0)
beam("DetJetC", (0, 1.72, FZ), (0, 3.05, FZ), 0.11, 0.11, (0.78, 0.87, 0.90),
     rough=0.25, alpha=0.55, emissive=(0.25, 0.3, 0.32))
for ji in range(6):
    ja = math.pi * 2 * ji / 6 + 0.3
    jp = (math.sin(ja) * 1.65, 0.12, FZ + math.cos(ja) * 1.65)
    beam(f"DetJet{ji}", (0, 1.8, FZ), jp, 0.07, 0.07, (0.78, 0.87, 0.90),
         rough=0.25, alpha=0.5)
    e(f"DetSplash{ji}", "sphere", (jp[0], 0.09, jp[2]), (0.55, 0.06, 0.55),
      (0.8, 0.88, 0.9), rough=0.3, alpha=0.35)
for sgn in (-1, 1):
    e(f"DetGateFin{sgn}", "cube", (sgn * 5.42, 0.62, 14.18), (0.62, 0.62, 0.62),
      (1.0, 0.98, 0.92), rough=0.35, metal=0.85, meshfile=FINIAL)

# stone lanterns at the four pool corners (emissive only: the point
# light budget stays with the eight Lamp*Head lanterns)
for li, (lx, lz) in enumerate(((-8.6, 13.2), (8.6, 13.2), (-8.6, -15.8), (8.6, -15.8))):
    e(f"DetLanternBase{li}", "cube", (lx, 0.13, lz), (0.74, 0.26, 0.74), STONE_D, rough=0.92)
    e(f"DetLanternStem{li}", "cube", (lx, 0.62, lz), (0.24, 0.72, 0.24), STONE_M, rough=0.9)
    e(f"DetLanternBox{li}", "cube", (lx, 1.18, lz), (0.52, 0.44, 0.52), (1.0, 0.8, 0.45),
      rough=0.4, emissive=(1.25, 0.78, 0.38))
    e(f"DetLanternCap{li}", "cube", (lx, 1.5, lz), (0.9, 0.16, 0.9), STONE_D, rough=0.9,
      rot=q((0, 1, 0), 45))
    e(f"DetLanternJewel{li}", "sphere", (lx, 1.68, lz), (0.2, 0.24, 0.2), GOLD,
      rough=0.35, metal=0.8)

# miniature amphorae by the trees and flanking the pavilion steps
for mi2, (mx3, my3, mz3) in enumerate(((-11.0, 0.02, 11.0), (11.0, 0.02, 11.0),
                                      (-11.0, 0.02, -14.9), (11.0, 0.02, -14.9),
                                      (-4.6, 1.1, -19.0), (4.6, 1.1, -19.0))):
    e(f"DetMiniAmph{mi2}", "cube", (mx3, my3, mz3), (0.52, 0.52, 0.52),
      shade((1.0, 1.0, 1.0), 0.88 + lit01(2100 + mi2) * 0.2), rough=0.8, meshfile=AMPHORA)
# cushions on the benches
for bi2, (bx9, bz9, brot) in enumerate(((-8.8, -6, 90), (8.8, -6, -90),
                                        (-8.8, 6, 90), (8.8, 6, -90))):
    e(f"DetPillow{bi2}", "cube", (bx9, 0.66, bz9), (0.55, 0.16, 0.38),
      (0.5, 0.18, 0.16) if bi2 % 2 else (0.18, 0.26, 0.4), rough=0.9, sheen=0.6,
      rot=q((0, 1, 0), brot))
# second flowering shrubs in the pool planters
for si2, pz3 in enumerate((-14.5, -11.15, -7.8, -4.45, 1.85, 5.2, 8.55, 11.9)):
    for sgn in (-1, 1):
        i = si2 * 2 + (0 if sgn < 0 else 1)
        e(f"DetShrub{i}", "sphere", (sgn * 7.3, 0.85, pz3), (0.85, 0.6, 0.85),
          (LEAF1, LEAF2)[i % 2], rough=0.95, sss=0.3, wind=0.3)
# more lilies in the open water between the clusters
pad_clusters2 = ((-2.6, 9.0), (3.0, 5.0), (-3.8, -6.5), (3.6, -11.5),
                 (0.8, -2.0), (-1.2, 13.0))
for i in range(dn(16)):
    cx0, cz0 = pad_clusters2[i % len(pad_clusters2)]
    px = cx0 + (lit01(2200 + i * 3) - 0.5) * 2.0
    pz = cz0 + (lit01(2201 + i * 3) - 0.5) * 2.2
    pd = 0.26 + lit01(2202 + i * 3) * 0.4
    e(f"DetLily{i}", "sphere", (px, 0.085, pz), (pd * 2, 0.05, pd * 1.7),
      LILY2 if i % 2 else LILY, rough=0.5, wet=0.4,
      rot=q((0, 1, 0), lit01(2203 + i * 3) * 180.0))
# a second drift of fallen leaves by the arcades and steps
for i in range(dn(40)):
    zone = i % 3
    if zone == 0:
        lx3, lz3 = -13.0 + (lit01(2300 + i * 3) - 0.5) * 3.0, (lit01(2301 + i * 3) - 0.5) * 30
    elif zone == 1:
        lx3, lz3 = 13.0 + (lit01(2300 + i * 3) - 0.5) * 3.0, (lit01(2301 + i * 3) - 0.5) * 30
    else:
        lx3, lz3 = (lit01(2300 + i * 3) - 0.5) * 10.0, -17.8 + lit01(2301 + i * 3) * 2.0
    e(f"DetLeaf{i}", "cube", (lx3, 0.05, lz3), (0.2, 0.02, 0.13), LEAF_FALL[i % 4],
      rough=0.9, rot=q((0, 1, 0), lit01(2302 + i * 3) * 360.0))

# ------------------------------------------------------------ sky / distance
BANDS = [(0.93, 0.44, 0.16), (0.94, 0.52, 0.24), (0.95, 0.56, 0.29),
         (0.92, 0.50, 0.30), (0.87, 0.45, 0.38), (0.80, 0.41, 0.45),
         (0.72, 0.38, 0.51), (0.62, 0.34, 0.56), (0.52, 0.29, 0.60),
         (0.42, 0.27, 0.59)]
for k, col in enumerate(BANDS):
    em = tuple(c * 0.55 for c in col)
    y = 2.2 + k * 4.4
    e(f"SkyN{k}", "cube", (0, y, -58), (130, 4.5, 1), col, rough=1.0, emissive=em)
    e(f"SkyS{k}", "cube", (0, y, 58), (130, 4.5, 1), col, rough=1.0, emissive=em)
    e(f"SkyW{k}", "cube", (-58, y, 0), (1, 4.5, 130), col, rough=1.0, emissive=em)
    e(f"SkyE{k}", "cube", (58, y, 0), (1, 4.5, 130), col, rough=1.0, emissive=em)
e("SunDisc", "sphere", (-16, 10.5, -50), (6.8, 6.8, 1.4), (0.95, 0.50, 0.18),
  rough=1.0, emissive=(1.25, 0.5, 0.16))
for mi2, (mx2, mw, mh, mcol) in enumerate(((-24, 42, 7, (0.46, 0.43, 0.48)),
                                           (16, 36, 9, (0.42, 0.40, 0.46)),
                                           (38, 30, 6, (0.50, 0.46, 0.50)))):
    e(f"MtnN{mi2}", "cube", (mx2, mh * 0.32, -55), (mw, mh, 3), mcol, rough=1.0,
      rot=q((0, 1, 0), (mi2 - 1) * 4))


def cloud(tag, cx, cy, cz, s, col, em):
    for j, (ox, oy, sx) in enumerate(((0, 0, s), (-s * 0.55, -1.1, s * 0.6),
                                      (s * 0.6, -0.9, s * 0.65))):
        e(f"{tag}{j}", "sphere", (cx + ox, cy + oy, cz), (sx * 0.85, 3.4, 3.0), col,
          rough=1.0, emissive=em)


cloud("CloudA", -26, 18, -52, 12, (0.98, 0.72, 0.55), (0.42, 0.28, 0.22))
cloud("CloudB", 10, 22, -53, 14, (0.98, 0.74, 0.58), (0.40, 0.27, 0.22))
cloud("CloudC", 34, 16, -50, 10, (0.97, 0.70, 0.52), (0.41, 0.26, 0.21))
cloud("CloudD", -40, 13, -48, 9, (0.99, 0.68, 0.42), (0.46, 0.29, 0.19))
cloud("CloudE", -24, 30, -54, 15, (0.80, 0.56, 0.66), (0.26, 0.18, 0.26))
for bi3 in range(6):
    bx10 = -18 + bi3 * 7 + lit01(1900 + bi3) * 3
    by10 = 15 + lit01(1901 + bi3) * 6
    bz10 = -38 - lit01(1902 + bi3) * 8
    for sgi2, sgn3 in enumerate((-1, 1)):
        beam(f"Bird{bi3}_{sgi2}", (bx10, by10, bz10),
             (bx10 + sgn3 * 0.55, by10 + 0.16, bz10), 0.05, 0.05,
             (0.16, 0.13, 0.12), rough=0.9)

# ------------------------------------------------------------ player + hero view
e("Player", "cube", (0, 0.5, 21.5), (0.85, 1.15, 0.55), (0.84, 0.72, 0.54),
  rough=0.8, sheen=0.3)
e("HeroSpot", "cube", (0, 0.06, 12.0), (0.34, 0.05, 0.34), PAVE_D, rough=0.8,
  camtarget=(10.0, "edit", (0.0, 1.15, -8.0)))

DST.parent.mkdir(parents=True, exist_ok=True)
DST.write_text("\n".join(lines) + "\n")
print(f"wrote {DST} entities: {len(lines) - len(HEADER)}")
print(f"meshes in {MESH_DIR}: column dome drum amphora statue finial bowl drumbit")

