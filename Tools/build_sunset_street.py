#!/usr/bin/env python3
"""Build Worlds/sunset_street.kimia — «خیابان غروب» (Sunset Street), a
golden-hour street-football render map for the Kimia engine.

A self-contained scene built only from engine primitives (cube / plane /
sphere): wet concrete court with painted lines and netted goals, perimeter
walls with chain-link fencing, lit buildings, real lamp heads (the scene
builder turns hot *Lamp*Head emissives into point lights), palm trees, a
clearcoat car parked south of the cage, stylized figures along the south
touchline, and a far sunset over the sea (skybox bands, sun disc and a
glitter path). The north-west hero view is authored with a `camtarget` on
the centre spot: from the south-east corner the frame holds the bench,
hero floodlight and FOOTBALL graffiti on the west wall at left, the low
sun and palms across the middle, the north goal at right and the ball in
the near foreground. Deterministic: rerunning rebuilds the same file.
Open it in the Kimia editor (`--world Worlds/sunset_street.kimia`) or
launch it as a game (`--play Worlds/sunset_street.kimia`); pair with
KIMIA_CINE=1 for the full finishing pass.
"""
import math
import os
import pathlib

DST = pathlib.Path("Worlds/sunset_street.kimia")
# Benchmark density profiles (Documentation/SunsetBenchmark.md): the
# canonical scene builds at 1.0; KIMIA_STRESS_DENSITY scales the detail
# scatter (leaflets, debris, gravel, weeds, net strands) for stress runs,
# and KIMIA_STRESS_OUT redirects the output file.
DENSITY = float(os.environ.get("KIMIA_STRESS_DENSITY", "1.0") or 1.0)
_stress_out = os.environ.get("KIMIA_STRESS_OUT")
if _stress_out:
    DST = pathlib.Path(_stress_out)


def dn(n):
    """Detail count scaled by the active density profile."""
    return max(1, int(round(n * DENSITY)))

HEADER = [
    "# KIMIA scene v1",
    "# world name SunsetStreet",
    "# profile name street",
    "# profile title فوتبال خیابونی: خیابان غروب",
    "# profile field 24.000000 13.000000",
    "# profile environment asphalt",
    "# profile player speed 5.000000 jump 1.800000",
    "# profile ball fantasy choice off",
    "# profile kick 3.000000 0.600000 2.000000",
    "# profile mode kick",
    "# profile scoring gate",
    "# profile par 3",
    "# profile wind 1.200000 0.350000",
    "# profile team 5",
    "# profile match 300.000000",
    "# profile weather 0.150000 0.100000",
    "# profile time 17.150000",
    "# profile tricks on",
    "# profile ai 0.600000",
    "# profile camera broadcast",
    "# profile rules off",
    "# profile stamina 0.250000",
    "# profile arena off",
    "# profile weapon 100 30 6.000000 17 60.000000 1.800000",
    "# profile surface asphalt",
    "# profile golden on",
    "# env asphalt",
]

lines = list(HEADER)
names = set()


def q(axis, deg):
    """Quaternion (x,y,z,w) for a rotation of deg degrees about axis."""
    half = math.radians(deg) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def _norm(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / n for c in v)


def q_from_to(u, v):
    """Quaternion rotating unit vector u onto unit vector v."""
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
    """Hamilton product a*b (b applied first to a vector)."""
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
    """A box stretched between two points (length along local +Z)."""
    d = tuple(b - a for a, b in zip(p1, p2))
    length = math.sqrt(sum(c * c for c in d))
    mid = tuple((a + b) / 2 for a, b in zip(p1, p2))
    e(name, "cube", mid, (w, h, length), color,
      rot=q_from_to((0, 0, 1), d), **kw)


def lit01(seed):
    """Deterministic pseudo-random 0..1 from an integer seed."""
    v = math.sin(seed * 12.9898 + 4.1414) * 43758.5453
    return v - math.floor(v)


# ---------------------------------------------------------------- ground / sea
e("Ground", "plane", (0, 0, 0), (96, 1, 80), (0.30, 0.28, 0.26),
  rough=0.95, wet=0.5, refl=0.10)
# the sea the sunset dies into: one wet reflective sheet under everything,
# visible past the north and west walls on the horizon
e("Sea", "plane", (0, 0.003, 0), (104, 1, 104), (0.55, 0.38, 0.28),
  rough=0.45, wet=1.0)
e("SunGlitter", "plane", (-19, 0.016, -30), (4.4, 1, 28),
  (0.98, 0.58, 0.26), rough=0.12, wet=1.0, refl=0.85, alpha=0.80,
  emissive=(0.50, 0.28, 0.12))
e("Apron", "plane", (0, 0.004, 0), (19, 1, 29), (0.36, 0.32, 0.28),
  rough=0.92, wet=0.6, refl=0.12)
e("Court", "plane", (0, 0.008, 0), (13.4, 1, 24.4), (0.40, 0.35, 0.30),
  rough=0.55, wet=1.0, refl=0.16)

# ---------------------------------------------------------------- markings
LINE = (0.92, 0.90, 0.85)
e("LineMid", "cube", (0, 0.016, 0), (13.0, 0.02, 0.09), LINE, rough=0.9)
for side, gz in (("S", -11.0), ("N", 11.0)):
    e(f"LineGoal{side}", "cube", (0, 0.016, gz), (13.0, 0.02, 0.09), LINE, rough=0.9)
    e(f"BoxFront{side}", "cube", (0, 0.016, gz + (2.6 if side == "S" else -2.6)),
      (8.4, 0.02, 0.09), LINE, rough=0.9)
    for sgn in (-1, 1):
        e(f"BoxSide{side}{sgn}", "cube", (sgn * 4.2, 0.016, gz + (1.3 if side == "S" else -1.3)),
          (0.09, 0.02, 2.6), LINE, rough=0.9)
for sgn in (-1, 1):
    e(f"LineSide{sgn}", "cube", (sgn * 6.5, 0.016, 0), (0.09, 0.02, 22.0), LINE, rough=0.9)
    e(f"Spot{sgn}", "cube", (sgn * 6.5, 0.018, 0), (0.20, 0.025, 0.20), LINE, rough=0.9)
for i in range(24):
    a = i / 24.0 * math.tau
    e(f"Circle{i:02d}", "cube", (math.cos(a) * 1.9, 0.016, math.sin(a) * 1.9),
      (0.08, 0.02, 0.48), LINE, rough=0.9,
      rot=q((0, 1, 0), -math.degrees(a)))
# penalty spots, six-yard boxes and corner arcs
for side, gz3 in (("S", -11.0), ("N", 11.0)):
    inward3 = 1 if side == "S" else -1
    e(f"PenSpot{side}", "cube", (0, 0.018, gz3 + inward3 * 7.6),
      (0.22, 0.025, 0.22), LINE, rough=0.9)
    e(f"SmallBoxF{side}", "cube", (0, 0.016, gz3 + inward3 * 2.2),
      (5.2, 0.02, 0.09), LINE, rough=0.9)
    for sgn in (-1, 1):
        e(f"SmallBoxS{side}{sgn}", "cube",
          (sgn * 2.6, 0.016, gz3 + inward3 * 1.1), (0.09, 0.02, 2.2), LINE,
          rough=0.9)
for ci, (kx2, kz2) in enumerate(((-6.5, -11.0), (6.5, -11.0), (-6.5, 11.0), (6.5, 11.0))):
    for ai in range(6):
        ang = ai / 5.0 * math.pi / 2.0
        sx_in = 1 if kx2 < 0 else -1
        sz_in = 1 if kz2 < 0 else -1
        # quarter arc bulging into the court from the corner
        ax3 = kx2 + sx_in * math.sin(ang) * 0.85
        az3 = kz2 + sz_in * (1 - math.cos(ang)) * 0.85 if False else kz2 + sz_in * math.cos(ang) * 0.0 + sz_in * (ai / 5.0) * 0.85
        e(f"CornerArc{ci}_{ai}", "cube", (ax3, 0.016, az3), (0.09, 0.02, 0.30),
          LINE, rough=0.9, rot=q((0, 1, 0), -math.degrees(ang) * sx_in))
# worn patches and puddles on the wet court (deterministic scatter)
for i in range(26):
    r1 = lit01(900 + i * 37)
    r2 = lit01(901 + i * 53)
    r3 = lit01(902 + i * 71)
    wx3 = -6.0 + r1 * 12.0
    wz3 = -11.5 + r2 * 23.0
    dark = r3 < 0.55
    col = (0.24, 0.22, 0.20) if dark else (0.51, 0.46, 0.39)
    e(f"Wear{i}", "cube", (wx3, 0.012, wz3),
      (0.5 + r1 * 1.3, 0.012, 0.4 + r2 * 0.9), col, rough=0.9,
      alpha=0.55, rot=q((0, 1, 0), r3 * 180.0))
for i, (px3, pz3, ps) in enumerate(((-4.6, -6.5, 1.5), (3.4, 5.8, 1.2), (-2.2, 8.9, 1.7),
                                    (5.2, -3.4, 1.1), (1.8, -9.6, 1.4), (-5.6, 2.8, 1.0),
                                    (2.6, 4.2, 0.85), (5.6, 1.2, 0.7))):
    e(f"Puddle{i}", "sphere", (px3, 0.012, pz3), (ps, 0.035, ps * 0.62),
      (0.21, 0.21, 0.23), rough=0.06, wet=1.0, refl=0.75,
      rot=q((0, 1, 0), i * 37.0))
# the centre spot also carries the authored hero camera target: the editor
# orbit centres on the spot pushed north-west and raised a touch, so a low
# orbit from the south-east corner frames wall, sun and goal like the cover
e("CenterSpot", "cube", (0, 0.018, 0), (0.28, 0.025, 0.28), LINE, rough=0.9,
  camtarget=(10.0, "edit", (-3.0, 0.32, -5.2)))

# ---------------------------------------------------------------- goals
# Posts stand on the goal line; the net box extends OUTWARD behind the
# line, away from the centre spot — never into the pitch.
GOAL = (0.94, 0.93, 0.91)
NET = (0.90, 0.90, 0.88)
for side, gz, outward in (("S", -11.0, -1), ("N", 11.0, 1)):
    e(f"Goal{side}PostLeft", "cube", (-2.2, 0.575, gz), (0.17, 1.15, 0.17), GOAL,
      rough=0.45, metal=0.6)
    e(f"Goal{side}PostRight", "cube", (2.2, 0.575, gz), (0.17, 1.15, 0.17), GOAL,
      rough=0.45, metal=0.6)
    e(f"Goal{side}Bar", "cube", (0, 1.18, gz), (4.72, 0.15, 0.17), GOAL,
      rough=0.45, metal=0.6)
    back_z = gz + outward * 0.9
    for sgn in (-1, 1):
        beam(f"Goal{side}Stanch{sgn}", (sgn * 2.2, 1.14, gz),
             (sgn * 2.2, 0.03, back_z), 0.07, 0.07, GOAL, rough=0.45, metal=0.6)
        beam(f"Goal{side}SideTop{sgn}", (sgn * 2.2, 1.12, gz),
             (sgn * 2.2, 1.12, back_z), 0.055, 0.055, GOAL, rough=0.45, metal=0.6)
        for j, dd in enumerate((0.22, 0.45, 0.68, 0.9)):
            e(f"NetGoal{side}Side{sgn}_{j}", "cube",
              (sgn * 2.2, 0.55, gz + outward * dd), (0.025, 1.05, 0.025),
              NET, rough=0.6, alpha=0.40)
        for j, hy2 in enumerate((0.38, 0.72)):
            e(f"NetGoal{side}SideH{sgn}_{j}", "cube",
              (sgn * 2.2, hy2, gz + outward * 0.45), (0.025, 0.025, 0.9),
              NET, rough=0.6, alpha=0.40)
    nvc = dn(41)
    for i in range(nvc):
        vx = -2.2 + i * (4.4 / max(1, nvc - 1))
        e(f"NetGoal{side}V{i:02d}", "cube", (vx, 0.56, back_z), (0.018, 1.12, 0.018),
          NET, rough=0.6, alpha=0.45)
    for i, hy in enumerate((0.14, 0.28, 0.42, 0.57, 0.71, 0.85, 0.99, 1.10)):
        e(f"NetGoal{side}H{i}", "cube", (0, hy, back_z), (4.4, 0.022, 0.022),
          NET, rough=0.6, alpha=0.45)
    e(f"NetGoal{side}Top", "cube", (0, 1.13, gz + outward * 0.45), (4.4, 0.03, 0.9),
      NET, rough=0.6, alpha=0.15)
    for i in range(dn(9)):
        tx2 = -2.2 + i * (4.4 / max(1, dn(9) - 1))
        e(f"NetGoal{side}TopS{i}", "cube", (tx2, 1.13, gz + outward * 0.45),
          (0.02, 0.02, 0.9), NET, rough=0.6, alpha=0.4)

# ------------------------------------------------------------ perimeter cage
WALL = (0.58, 0.54, 0.48)
RAIL = (0.25, 0.27, 0.28)
for sgn in (-1, 1):
    tag = "W" if sgn < 0 else "E"
    e(f"Wall_{tag}", "cube", (sgn * 8.2, 0.55, 0), (0.3, 1.1, 26.4), WALL, rough=0.95)
    e(f"Rail_{tag}", "cube", (sgn * 8.2, 2.35, 0), (0.08, 0.08, 26.4), RAIL,
      rough=0.6, metal=0.7)
    e(f"RailMid_{tag}", "cube", (sgn * 8.2, 1.72, 0), (0.05, 0.05, 26.4), RAIL,
      rough=0.6, metal=0.7)
    for i in range(14):
        e(f"FencePost{tag}{i:02d}", "cube", (sgn * 8.2, 1.7, -12.35 + i * 1.9),
          (0.07, 1.25, 0.07), (0.30, 0.32, 0.33), rough=0.6, metal=0.7)
    if tag == "W":  # chain-link suggestion on the hero wall
        for i in range(33):
            e(f"FenceBarW{i:02d}", "cube", (-8.2, 1.72, -12.8 + i * 0.8),
              (0.035, 1.3, 0.035), (0.55, 0.57, 0.58), rough=0.5, metal=0.6, alpha=0.5)
for tag, gz2 in (("S", -13.2), ("N", 13.2)):
    e(f"Wall_{tag}", "cube", (0, 0.55, gz2), (16.7, 1.1, 0.3), WALL, rough=0.95)
    e(f"Rail_{tag}", "cube", (0, 2.35, gz2), (16.7, 0.08, 0.08), RAIL,
      rough=0.6, metal=0.7)
    e(f"RailMid_{tag}", "cube", (0, 1.72, gz2), (16.7, 0.05, 0.05), RAIL,
      rough=0.6, metal=0.7)
# north chain-link over the goal wall (the S wall keeps posts only)
for i in range(21):
    e(f"FenceBarN{i:02d}", "cube", (-8.0 + i * 0.8, 1.72, -13.2),
      (0.035, 1.3, 0.035), (0.55, 0.57, 0.58), rough=0.5, metal=0.6, alpha=0.5)

# east chain-link + south wall bars, and a darker plinth strip on every wall
for i in range(33):
    e(f"FenceBarE{i:02d}", "cube", (8.2, 1.72, -12.8 + i * 0.8),
      (0.035, 1.3, 0.035), (0.55, 0.57, 0.58), rough=0.5, metal=0.6, alpha=0.5)
for i in range(21):
    e(f"FenceBarS{i:02d}", "cube", (-8.0 + i * 0.8, 1.72, -13.2),
      (0.035, 1.3, 0.035), (0.55, 0.57, 0.58), rough=0.5, metal=0.6, alpha=0.5)
TRIM = (0.34, 0.32, 0.30)
for sgn in (-1, 1):
    tag2 = "W" if sgn < 0 else "E"
    e(f"WallTrim_{tag2}", "cube", (sgn * 8.2, 0.17, 0), (0.36, 0.34, 26.4), TRIM,
      rough=0.98)
for tag3, gz4 in (("S", -13.2), ("N", 13.2)):
    e(f"WallTrim_{tag3}", "cube", (0, 0.17, gz4), (16.7, 0.34, 0.36), TRIM,
      rough=0.98)

# ------------------------------------------------------------------ lamps
LAMP_POLE = (0.30, 0.33, 0.34)
for i, (lx, lz) in enumerate(((-7.6, 12.4), (7.6, 12.4))):
    toward_x = -1 if lx > 0 else 1
    e(f"Lamp{i}Pole", "cube", (lx, 1.7, lz), (0.12, 3.4, 0.12), LAMP_POLE,
      rough=0.6, metal=0.6)
    e(f"Lamp{i}Arm", "cube", (lx + toward_x * 0.45, 3.38, lz), (1.0, 0.08, 0.08),
      LAMP_POLE, rough=0.6, metal=0.6)
    e(f"Lamp{i}Head", "cube", (lx + toward_x * 0.9, 3.3, lz), (0.55, 0.14, 0.3),
      (0.85, 0.80, 0.65), rough=0.4, emissive=(2.6, 1.9, 1.1))
# hero floodlight on the west touchline: a tall pole with twin hot heads
e("LampHeroPole", "cube", (-6.9, 2.9, 0.6), (0.28, 5.8, 0.28), LAMP_POLE,
  rough=0.55, metal=0.65)
e("LampHeroBase", "cube", (-6.9, 0.18, 0.6), (0.42, 0.36, 0.42), LAMP_POLE,
  rough=0.7, metal=0.4)
e("LampHeroBar", "cube", (-6.88, 5.72, 0.6), (0.10, 0.10, 1.5), LAMP_POLE,
  rough=0.55, metal=0.65)
for i, dz3 in enumerate((-0.36, 0.36)):
    e(f"LampHeroHead{i}", "cube", (-6.55, 5.60, 0.6 + dz3), (0.85, 0.45, 0.85),
      (0.95, 0.87, 0.68), rough=0.4, emissive=(3.4, 2.4, 1.25),
      rot=qmul(q((0, 1, 0), 32), q((0, 0, 1), -22)))

# ---------------------------------------------------------------- buildings
def building(tag, cx, cz, w, h, d, color, seed0, face="+z", lit_cut=0.42,
             hero_cells=()):
    e(f"Bld{tag}Body", "cube", (cx, h / 2, cz), (w, h, d), color, rough=0.92)
    e(f"Bld{tag}Roof", "cube", (cx, h + 0.12, cz), (w + 0.3, 0.24, d + 0.3),
      tuple(min(1.0, c * 0.72) for c in color), rough=0.95)
    # cornice strip under the roof cap + plinth at the foot
    e(f"Bld{tag}Cornice", "cube", (cx, h - 0.18, cz), (w + 0.34, 0.16, d + 0.34),
      tuple(min(1.0, c * 0.82) for c in color), rough=0.9)
    e(f"Bld{tag}Plinth", "cube", (cx, 0.28, cz), (w + 0.12, 0.56, d + 0.12),
      tuple(max(0.0, c * 0.55) for c in color), rough=0.98)
    floors = max(1, int(h // 2.6))
    cols = max(2, int(w // 1.7))

    def face_point(off, out):
        if face == "+z":
            return (cx + off, cz + d / 2 + out)
        if face == "-z":
            return (cx + off, cz - d / 2 - out)
        if face == "-x":
            return (cx - w / 2 - out, cz + off)
        return (cx + w / 2 + out, cz + off)

    horizontal = face in ("+z", "-z")
    for f in range(floors):
        wy = 1.6 + f * 2.6
        if wy > h - 0.8:
            break
        for c in range(cols):
            off = -w / 2 + (c + 0.5) * (w / cols)
            win_h = 0.85
            r1 = lit01(seed0 + f * 131 + c * 17)
            hero = (f, c) in hero_cells
            lit = hero or r1 > lit_cut
            # window frame backing (dark border proud of the wall a hair less
            # than the glass) + sill + optional shutters
            fx, fz = face_point(off, 0.015)
            if horizontal:
                e(f"Bld{tag}Frm{f}_{c}", "cube", (fx, wy, fz),
                  (0.80, win_h + 0.16, 0.05), (0.16, 0.15, 0.14), rough=0.85)
            else:
                e(f"Bld{tag}Frm{f}_{c}", "cube", (fx, wy, fz),
                  (0.05, win_h + 0.16, 0.80), (0.16, 0.15, 0.14), rough=0.85)
            wx, wz = face_point(off, 0.045)
            if horizontal:
                glass = (0.62, win_h, 0.06)
                sill = (0.92, 0.07, 0.16)
                shut = (0.30, win_h + 0.05, 0.045)
            else:
                glass = (0.06, win_h, 0.62)
                sill = (0.16, 0.07, 0.92)
                shut = (0.045, win_h + 0.05, 0.30)
            if lit:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), glass,
                  (0.95, 0.78, 0.48), rough=0.3,
                  emissive=((1.3, 0.8, 0.38) if hero else
                            ((1.05, 0.68, 0.34) if r1 > 0.75 else (0.62, 0.44, 0.24))))
                if lit01(seed0 + 500 + f * 31 + c * 7) < 0.35:
                    # half curtain: brighter lower pane, kept inside the
                    # glass bounds and a hair prouder, so it never pokes
                    # below the sill or z-fights the glass
                    cxp, czp = face_point(off, 0.058)
                    cur = ((0.62, win_h * 0.45, 0.07) if horizontal
                           else (0.07, win_h * 0.45, 0.62))
                    e(f"Bld{tag}Cur{f}_{c}", "cube",
                      (cxp, wy - win_h * 0.27, czp), cur,
                      (0.98, 0.85, 0.58), rough=0.4,
                      emissive=(1.55, 1.05, 0.55))
            else:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), glass,
                  (0.10, 0.12, 0.16), rough=0.25, metal=0.4)
            if horizontal:
                e(f"Bld{tag}Sill{f}_{c}", "cube", (wx, wy - win_h / 2 - 0.08, wz),
                  sill, tuple(min(1.0, cc * 0.85) for cc in color), rough=0.9)
            else:
                e(f"Bld{tag}Sill{f}_{c}", "cube", (wx, wy - win_h / 2 - 0.08, wz),
                  sill, tuple(min(1.0, cc * 0.85) for cc in color), rough=0.9)
            if lit01(seed0 + 977 + f * 13 + c * 29) < 0.42:
                scol = (0.30, 0.38, 0.36) if (f + c) % 2 else (0.34, 0.36, 0.42)
                for sgn in (-1, 1):
                    if horizontal:
                        sp = (wx + sgn * 0.55, wy, wz)
                        e(f"Bld{tag}Shu{f}_{c}{sgn}", "cube", sp, shut, scol,
                          rough=0.85, sheen=0.2)
                    else:
                        sp = (wx, wy, wz + sgn * 0.55)
                        e(f"Bld{tag}Shu{f}_{c}{sgn}", "cube", sp, shut, scol,
                          rough=0.85, sheen=0.2)
    # weathering: plaster patches, streak stains under windows, exposed
    # brick at the foot (hero faces), bars on ground windows, one open
    # window with a lit interior, gutter + junction box
    for pi in range(3):
        po = (lit01(seed0 + 601 + pi * 17) - 0.5) * w * 0.8
        py3 = 1.2 + lit01(seed0 + 602 + pi * 23) * (h - 2.2)
        pxp3, pzp3 = face_point(po, 0.012)
        pcol = tuple(min(1.0, c * (1.18 if pi % 2 else 0.82)) for c in color)
        psz = (0.9 + lit01(seed0 + pi * 31) * 0.8, 0.55 + lit01(seed0 + pi * 7) * 0.5)
        if horizontal:
            e(f"Bld{tag}Patch{pi}", "cube", (pxp3, py3, pzp3), (psz[0], psz[1], 0.02),
              pcol, rough=0.97)
        else:
            e(f"Bld{tag}Patch{pi}", "cube", (pxp3, py3, pzp3), (0.02, psz[1], psz[0]),
              pcol, rough=0.97)
    for f in range(floors):
        wy = 1.6 + f * 2.6
        if wy > h - 0.8:
            break
        for c in range(cols):
            off = -w / 2 + (c + 0.5) * (w / cols)
            if lit01(seed0 + 800 + f * 41 + c * 19) < 0.5:
                sxp, szp = face_point(off, 0.055)
                if horizontal:
                    e(f"Bld{tag}Streak{f}_{c}", "cube", (sxp, wy - 0.95, szp),
                      (0.20, 0.85, 0.03), (0.20, 0.18, 0.16), rough=0.98, alpha=0.4)
                else:
                    e(f"Bld{tag}Streak{f}_{c}", "cube", (sxp, wy - 0.95, szp),
                      (0.03, 0.85, 0.20), (0.20, 0.18, 0.16), rough=0.98, alpha=0.4)
            if f == 0 and lit01(seed0 + 900 + c * 13) < 0.45:
                sgx, sgz = face_point(off, 0.11)
                for bi in range(3):
                    bo = -0.2 + bi * 0.2
                    if horizontal:
                        e(f"Bld{tag}Bar{c}_{bi}", "cube", (sgx + bo, wy, sgz),
                          (0.035, 0.95, 0.035), (0.16, 0.16, 0.17), rough=0.5, metal=0.7)
                    else:
                        e(f"Bld{tag}Bar{c}_{bi}", "cube", (sgx, wy, sgz + bo),
                          (0.035, 0.95, 0.035), (0.16, 0.16, 0.17), rough=0.5, metal=0.7)
    if tag in ("W1", "W2", "N1", "E1"):
        for bi in range(10):
            boff = -w / 2 + 0.5 + bi * (w - 1.0) / 9.0 + (lit01(seed0 + bi * 3) - 0.5) * 0.2
            byy = 0.35 + (bi % 3) * 0.24
            bxp, bzp = face_point(boff, 0.02)
            bcol = (0.55, 0.30, 0.21) if bi % 2 else (0.48, 0.26, 0.19)
            if horizontal:
                e(f"Bld{tag}Brick{bi}", "cube", (bxp, byy, bzp), (0.30, 0.13, 0.04),
                  bcol, rough=0.95)
            else:
                e(f"Bld{tag}Brick{bi}", "cube", (bxp, byy, bzp), (0.04, 0.13, 0.30),
                  bcol, rough=0.95)
    # one open window: dark reveal, warm interior back, slid casement pane
    ow_f = 1 if floors > 1 else 0
    ow_off = -w / 2 + (1.5) * (w / cols) if cols > 1 else 0.0
    ow_y = 1.6 + ow_f * 2.6
    if ow_y <= h - 0.8:
        oxp, ozp = face_point(ow_off, 0.02)
        if horizontal:
            e(f"Bld{tag}OpenDark", "cube", (oxp, ow_y, ozp), (0.66, 0.92, 0.04),
              (0.05, 0.04, 0.05), rough=1.0)
            e(f"Bld{tag}OpenGlow", "cube", (oxp - 0.10, ow_y, ozp + 0.012),
              (0.34, 0.80, 0.04), (0.55, 0.34, 0.16), rough=0.9,
              emissive=(0.85, 0.5, 0.22))
            e(f"Bld{tag}OpenPane", "cube", (oxp + 0.24, ow_y, ozp + 0.05),
              (0.30, 0.85, 0.03), (0.55, 0.65, 0.75), rough=0.2, metal=0.3, alpha=0.55)
        else:
            e(f"Bld{tag}OpenDark", "cube", (oxp, ow_y, ozp), (0.04, 0.92, 0.66),
              (0.05, 0.04, 0.05), rough=1.0)
            e(f"Bld{tag}OpenGlow", "cube", (oxp + 0.012, ow_y, ozp - 0.10),
              (0.04, 0.80, 0.34), (0.55, 0.34, 0.16), rough=0.9,
              emissive=(0.85, 0.5, 0.22))
            e(f"Bld{tag}OpenPane", "cube", (oxp + 0.05, ow_y, ozp + 0.24),
              (0.03, 0.85, 0.30), (0.55, 0.65, 0.75), rough=0.2, metal=0.3, alpha=0.55)
    # gutter trough under the cornice on the hero face + junction box
    gxp, gzp = face_point(0.0, 0.14)
    if horizontal:
        e(f"Bld{tag}Gutter", "cube", (gxp, h - 0.42, gzp), (w + 0.1, 0.09, 0.13),
          (0.42, 0.43, 0.44), rough=0.6, metal=0.5)
    else:
        e(f"Bld{tag}Gutter", "cube", (gxp, h - 0.42, gzp), (0.13, 0.09, w + 0.1),
          (0.42, 0.43, 0.44), rough=0.6, metal=0.5)
    jxp, jzp = face_point(w * 0.38, 0.07)
    if horizontal:
        e(f"Bld{tag}Jbox", "cube", (jxp, 2.7, jzp), (0.30, 0.42, 0.12),
          (0.58, 0.58, 0.60), rough=0.7, metal=0.4)
    else:
        e(f"Bld{tag}Jbox", "cube", (jxp, 2.7, jzp), (0.12, 0.42, 0.30),
          (0.58, 0.58, 0.60), rough=0.7, metal=0.4)
    # entrance door with step + little awning, drainpipe at a corner
    door_off = (lit01(seed0 + 7) - 0.5) * w * 0.5
    dxp, dzp = face_point(door_off, 0.04)
    if horizontal:
        e(f"Bld{tag}Door", "cube", (dxp, 1.05, dzp), (0.95, 2.1, 0.08),
          (0.24, 0.18, 0.13), rough=0.8)
        e(f"Bld{tag}DoorStep", "cube", (dxp, 0.09, dzp + (0.22 if face == "+z" else -0.22)),
          (1.2, 0.18, 0.5), (0.55, 0.52, 0.49), rough=0.95)
        if lit01(seed0 + 21) < 0.7:
            e(f"Bld{tag}Awn", "cube", (dxp, 2.32, dzp + (0.35 if face == "+z" else -0.35)),
              (1.5, 0.06, 0.75), (0.62, 0.32, 0.20), rough=0.9,
              rot=q((1, 0, 0), -18 if face == "+z" else 18))
    else:
        e(f"Bld{tag}Door", "cube", (dxp, 1.05, dzp), (0.08, 2.1, 0.95),
          (0.24, 0.18, 0.13), rough=0.8)
        e(f"Bld{tag}DoorStep", "cube", (dxp + (0.22 if face == "+x" else -0.22), 0.09, dzp),
          (0.5, 0.18, 1.2), (0.55, 0.52, 0.49), rough=0.95)
    pipe_off = w / 2 - 0.25
    pxp, pzp = face_point(pipe_off, 0.09)
    if horizontal:
        e(f"Bld{tag}Pipe", "cube", (pxp, h / 2, pzp), (0.09, h, 0.09),
          (0.45, 0.46, 0.47), rough=0.6, metal=0.5)
    else:
        e(f"Bld{tag}Pipe", "cube", (pxp, h / 2, pzp), (0.09, h, 0.09),
          (0.45, 0.46, 0.47), rough=0.6, metal=0.5)
    # roof clutter: water tank or antenna, plus an AC box
    if lit01(seed0 + 33) < 0.55:
        tx = cx - w * 0.28
        tz = cz + (d * 0.28 if lit01(seed0 + 35) < 0.5 else -d * 0.28)
        e(f"Bld{tag}Tank", "cube", (tx, h + 0.85, tz), (1.1, 1.1, 1.1),
          (0.55, 0.56, 0.58), rough=0.7, metal=0.3)
        e(f"Bld{tag}TankLid", "cube", (tx, h + 1.45, tz), (1.2, 0.1, 1.2),
          (0.42, 0.43, 0.45), rough=0.7, metal=0.3)
        for li2, (ox2, oz2) in enumerate(((-0.45, -0.45), (0.45, -0.45),
                                          (-0.45, 0.45), (0.45, 0.45))):
            e(f"Bld{tag}TankLeg{li2}", "cube", (tx + ox2, h + 0.32, tz + oz2),
              (0.09, 0.55, 0.09), (0.25, 0.25, 0.26), rough=0.7, metal=0.5)
    else:
        ax2 = cx + w * 0.3
        az2 = cz - d * 0.3
        e(f"Bld{tag}Ant", "cube", (ax2, h + 1.1, az2), (0.06, 1.9, 0.06),
          (0.30, 0.30, 0.31), rough=0.5, metal=0.7)
        for ai, ay2 in enumerate((h + 1.75, h + 1.45, h + 1.15)):
            e(f"Bld{tag}AntBar{ai}", "cube", (ax2, ay2, az2),
              (0.9 - ai * 0.2, 0.04, 0.04), (0.30, 0.30, 0.31), rough=0.5, metal=0.7)
    if lit01(seed0 + 47) < 0.6:
        e(f"Bld{tag}RoofAC", "cube", (cx + w * 0.32, h + 0.5, cz + d * 0.3),
          (0.9, 0.55, 0.7), (0.80, 0.80, 0.78), rough=0.6, metal=0.3)


# west skyline (pink, eta left edge) — lit windows are sparse here
building("W1", -15.2, 0.5, 7, 6.2, 6, (0.68, 0.48, 0.42), 131, face="+x",
         lit_cut=0.72, hero_cells=((1, 2), (0, 1)))
building("W2", -15.5, -10.5, 7, 6.8, 6, (0.66, 0.52, 0.47), 137, face="+x",
         lit_cut=0.72, hero_cells=((1, 2),))
building("W3", -13.8, -17.5, 6, 4.6, 5, (0.60, 0.64, 0.66), 139, face="+x", lit_cut=0.66)
# north-east beige block with the balcony, and low houses toward the sea
building("N1", 11, -19.5, 8, 6.8, 6, (0.78, 0.70, 0.60), 149, face="+z",
         lit_cut=0.72, hero_cells=((1, 1),))
building("N2", 2.0, -27, 6, 3.0, 5, (0.55, 0.50, 0.48), 151, face="+z", lit_cut=0.60)
building("N3", -5.5, -27.5, 5, 2.8, 4, (0.52, 0.48, 0.46), 157, face="+z", lit_cut=0.60)
# east and south backdrop blocks (other views / play)
building("E1", 13.5, -7, 5, 7, 7, (0.74, 0.62, 0.50), 53, face="-x")
building("E2", 13.5, 6, 5, 6, 7, (0.68, 0.64, 0.58), 67, face="-x")
building("E3", 22, -0.5, 6, 5.2, 11, (0.62, 0.55, 0.48), 71, face="-x", lit_cut=0.62)
building("S1", -7, 19, 9, 3.6, 4, (0.72, 0.64, 0.52), 97, face="-z")
building("S2", 6, 19.5, 8, 4.4, 4, (0.66, 0.58, 0.50), 103, face="-z")

# guaranteed lit windows + details on the hero buildings
e("BldW1AC", "cube", (-11.62, 2.4, 2.6), (0.18, 0.55, 0.75), (0.85, 0.85, 0.83),
  rough=0.6, metal=0.3)
e("BldW1ACFan", "cube", (-11.50, 2.4, 2.6), (0.05, 0.34, 0.34), (0.13, 0.14, 0.16),
  rough=0.7)
# balcony under the NE lit window
e("BalconySlab", "cube", (10.8, 3.55, -15.95), (5.2, 0.14, 1.15), (0.62, 0.58, 0.54),
  rough=0.85)
e("BalconyRailTop", "cube", (10.8, 4.28, -15.42), (5.2, 0.06, 0.06), (0.20, 0.21, 0.22),
  rough=0.5, metal=0.7)
for i in range(9):
    e(f"BalconyBar{i}", "cube", (8.4 + i * 0.6, 3.95, -15.42), (0.05, 0.72, 0.05),
      (0.20, 0.21, 0.22), rough=0.5, metal=0.7)
for sgn in (-1, 1):
    e(f"BalconyPost{sgn}", "cube", (10.8 + sgn * 2.55, 3.95, -15.42), (0.07, 0.75, 0.07),
      (0.20, 0.21, 0.22), rough=0.5, metal=0.7)
# satellite dish on the NE roof
e("DishPole", "cube", (9.8, 7.15, -18.5), (0.08, 0.7, 0.08), (0.3, 0.31, 0.32),
  rough=0.5, metal=0.7)
e("Dish", "sphere", (9.8, 7.7, -18.5), (1.15, 1.15, 0.22), (0.76, 0.77, 0.79),
  rough=0.4, metal=0.3, rot=q((1, 0, 0), -55))
beam("DishArm", (9.8, 7.7, -18.45), (9.8, 8.05, -17.6), 0.05, 0.05,
     (0.3, 0.31, 0.32), rough=0.5, metal=0.7)
# antenna pole feeding the power lines (top-right of frame)
e("WirePole", "cube", (14.6, 7.9, -17.5), (0.12, 2.2, 0.12), (0.32, 0.28, 0.22),
  rough=0.9)
e("WireCross", "cube", (14.6, 8.85, -17.5), (1.1, 0.08, 0.08), (0.32, 0.28, 0.22),
  rough=0.9)
WIRE = (0.07, 0.07, 0.08)
for li, (dy, dx) in enumerate(((0.0, 0.0), (0.55, 0.45))):
    pts = [(14.6 + dx, 9.0 + dy, -17.5), (2, 10.6 + dy, -30),
           (-14, 11.6 + dy, -43), (-30, 11.2 + dy, -50)]
    for si in range(3):
        beam(f"Wire{li}_{si}", pts[si], pts[si + 1], 0.13, 0.13, WIRE, rough=0.8)

# ------------------------------------------------------------ skybox / sunset
BANDS = [(0.93, 0.44, 0.16), (0.94, 0.52, 0.24), (0.95, 0.56, 0.29),
         (0.92, 0.50, 0.30), (0.87, 0.45, 0.38), (0.80, 0.41, 0.45),
         (0.72, 0.38, 0.51), (0.62, 0.34, 0.56), (0.52, 0.29, 0.60),
         (0.42, 0.27, 0.59)]
for k, col in enumerate(BANDS):
    em = tuple(c * 0.55 for c in col)
    y = 2.1 + k * 4.2
    e(f"SkyN{k}", "cube", (0, y, -52), (110, 4.3, 1), col, rough=1.0, emissive=em)
    e(f"SkyS{k}", "cube", (0, y, 52), (110, 4.3, 1), col, rough=1.0, emissive=em)
    e(f"SkyW{k}", "cube", (-52, y, 0), (1, 4.3, 110), col, rough=1.0, emissive=em)
    e(f"SkyE{k}", "cube", (52, y, 0), (1, 4.3, 110), col, rough=1.0, emissive=em)
e("SunDisc", "sphere", (-27, 4.2, -44), (6.8, 6.8, 1.4), (0.95, 0.50, 0.18),
  rough=1.0, emissive=(1.25, 0.5, 0.16))
MNT = (0.19, 0.19, 0.27)
e("MtnW1", "cube", (-40, 4, -49), (30, 8, 3), MNT, rough=1.0, rot=q((0, 1, 0), 6))
e("MtnW2", "cube", (-36, 9.5, -49), (18, 5, 3), MNT, rough=1.0, rot=q((0, 1, 0), 6))
e("MtnE1", "cube", (28, 5, -49), (34, 10, 3), MNT, rough=1.0, rot=q((0, 1, 0), -5))
e("MtnE2", "cube", (24, 11.5, -49), (20, 5, 3), MNT, rough=1.0, rot=q((0, 1, 0), -5))
e("MtnC", "cube", (-8, 0.7, -50), (46, 1.4, 2), (0.24, 0.21, 0.29), rough=1.0)


def cloud(tag, cx, cy, cz, s, col, em):
    for j, (ox, oy, sx) in enumerate(((0, 0, s), (-s * 0.55, -0.5, s * 0.6),
                                      (s * 0.6, -0.4, s * 0.65))):
        e(f"{tag}{j}", "sphere", (cx + ox, cy + oy, cz), (sx, 1.3, 2.2), col,
          rough=1.0, emissive=em)


cloud("CloudA", -28, 16, -47, 11, (0.98, 0.68, 0.52), (0.38, 0.24, 0.20))
cloud("CloudB", 8, 19, -48, 13, (0.98, 0.72, 0.56), (0.36, 0.24, 0.20))
cloud("CloudC", 30, 14, -46, 9, (0.97, 0.66, 0.50), (0.36, 0.22, 0.19))
cloud("CloudD", -6, 25, -49, 14, (0.72, 0.52, 0.66), (0.20, 0.15, 0.22))
cloud("CloudE", 18, 27, -49, 12, (0.78, 0.56, 0.66), (0.20, 0.15, 0.22))
cloud("CloudF", -38, 11, -45, 9, (0.99, 0.64, 0.38), (0.42, 0.26, 0.16))

# -------------------------------------------------------------------- palms
def palm(tag, x, z, height, lean_deg=0.0, lean_amt=0.0):
    lx, lz = math.sin(math.radians(lean_deg)), math.cos(math.radians(lean_deg))
    segs = 6
    for i in range(segs):
        t = i / segs
        off = lean_amt * t * t
        e(f"{tag}Trunk{i}", "cube",
          (x + lx * off, (i + 0.5) * height / segs, z + lz * off),
          (0.26 - i * 0.016, height / segs + 0.03, 0.26 - i * 0.016),
          (0.42, 0.33, 0.22), rough=0.95)
    for i in range(1, segs):
        t = i / segs
        off = lean_amt * t * t
        e(f"{tag}Ring{i}", "cube", (x + lx * off, i * height / segs, z + lz * off),
          (0.30 - i * 0.016, 0.07, 0.30 - i * 0.016), (0.34, 0.26, 0.17), rough=0.97)
    top = (x + lx * lean_amt, height, z + lz * lean_amt)
    elevs = (2, -8, -20, -30, -4, -16, -26, -2, -14, -10, -24, -18, -6,
             -12, -28, -4, -20)
    greens = [(0.13, 0.33, 0.12), (0.17, 0.41, 0.15)]
    for k in range(dn(17)):
        yaw_deg = k * 21.2 + (k % 3) * 8
        el_deg = elevs[k % len(elevs)]
        yaw_r, el_r = math.radians(yaw_deg), math.radians(el_deg)
        d = (math.sin(yaw_r) * math.cos(el_r), math.sin(el_r),
             math.cos(yaw_r) * math.cos(el_r))
        length = 2.2 + (k % 3) * 0.3
        p1 = tuple(top[i] + d[i] * 0.12 for i in range(3))
        p2 = tuple(top[i] + d[i] * length * 0.55 for i in range(3))
        el2_deg = el_deg - 26
        el2_r = math.radians(el2_deg)
        d2 = (math.sin(yaw_r) * math.cos(el2_r), math.sin(el2_r),
              math.cos(yaw_r) * math.cos(el2_r))
        p3 = tuple(p2[i] + d2[i] * length * 0.5 for i in range(3))
        col = greens[k % 2]
        rot1 = qmul(q((0, 1, 0), yaw_deg), q((1, 0, 0), -el_deg))
        rot2 = qmul(q((0, 1, 0), yaw_deg), q((1, 0, 0), -el2_deg))
        mid1 = tuple((a + b) / 2 for a, b in zip(p1, p2))
        mid2 = tuple((a + b) / 2 for a, b in zip(p2, p3))
        len1 = math.sqrt(sum((b - a) ** 2 for a, b in zip(p1, p2)))
        len2 = math.sqrt(sum((b - a) ** 2 for a, b in zip(p2, p3)))
        e(f"{tag}Frond{k}A", "cube", mid1, (0.56, 0.045, len1), col,
          rough=0.9, sss=0.3, wind=0.65, rot=rot1)
        e(f"{tag}Frond{k}B", "cube", mid2, (0.36, 0.04, len2), col,
          rough=0.9, sss=0.3, wind=0.65, rot=rot2)
        nleaf = dn(3)
        for li2 in range(nleaf):
            lt = 0.22 + (0.6 * li2 / max(1, nleaf - 1)) if nleaf > 1 else 0.4
            lp = tuple(p2[i] + (p3[i] - p2[i]) * lt for i in range(3))
            for sgn2 in (-1, 1):
                yaw_l = yaw_deg + sgn2 * 48
                el_l = el2_deg + 16
                yr, er = math.radians(yaw_l), math.radians(el_l)
                dl = (math.sin(yr) * math.cos(er), math.sin(er),
                      math.cos(yr) * math.cos(er))
                lp2 = tuple(lp[i] + dl[i] * (0.55 - li2 * 0.09) for i in range(3))
                lm = tuple((a + b) / 2 for a, b in zip(lp, lp2))
                ll = math.sqrt(sum((b - a) ** 2 for a, b in zip(lp, lp2)))
                rotl = qmul(q((0, 1, 0), yaw_l), q((1, 0, 0), -el_l))
                e(f"{tag}Frond{k}Leaf{li2}_{sgn2}", "cube", lm, (0.10, 0.03, ll),
                  col, rough=0.9, sss=0.3, wind=0.65, rot=rotl)
    for k in range(6):  # dry skirt under the crown
        yaw_deg = k * 60 + 15
        el_deg = -78 + (k % 3) * 5
        yaw_r, el_r = math.radians(yaw_deg), math.radians(el_deg)
        d = (math.sin(yaw_r) * math.cos(el_r), math.sin(el_r),
             math.cos(yaw_r) * math.cos(el_r))
        p1 = tuple(top[i] + d[i] * 0.10 for i in range(3))
        p2 = tuple(top[i] + d[i] * 1.15 for i in range(3))
        rot1 = qmul(q((0, 1, 0), yaw_deg), q((1, 0, 0), -el_deg))
        mid1 = tuple((a + b) / 2 for a, b in zip(p1, p2))
        len1 = math.sqrt(sum((b - a) ** 2 for a, b in zip(p1, p2)))
        e(f"{tag}Skirt{k}", "cube", mid1, (0.13, 0.035, len1), (0.45, 0.36, 0.22),
          rough=0.95, rot=rot1)
    for i, (ox, oz) in enumerate(((0.16, 0.05), (-0.13, -0.1))):
        e(f"{tag}Coco{i}", "sphere", (top[0] + ox, height - 0.18, top[2] + oz),
          (0.24, 0.24, 0.24), (0.35, 0.30, 0.18), rough=0.9)


palm("PalmW", -10.8, -9.0, 6.8, lean_deg=65, lean_amt=0.7)
palm("PalmN", 1.8, -17.0, 5.8, lean_deg=-30, lean_amt=0.5)
palm("PalmNW", -9.0, -17.0, 7.4, lean_deg=20, lean_amt=0.6)
palm("PalmNE", 10.5, -15.5, 6.4, lean_deg=140, lean_amt=0.5)
palm("PalmE", 19.5, -4.8, 6.2, lean_deg=-90, lean_amt=0.5)  # east-gap layering


def blobtree(tag, x, z, s=1.0):
    e(f"{tag}Trunk", "cube", (x, 1.1 * s, z), (0.24 * s, 2.2 * s, 0.24 * s),
      (0.40, 0.30, 0.18), rough=0.95)
    # Six small flattened clusters with per-blob olive tones: the canopy
    # silhouette breaks up instead of reading as three smooth balls.
    blobs = ((0, 3.0, 0, 1.55), (0.85, 2.62, 0.35, 1.05), (-0.75, 2.7, -0.4, 1.1),
             (0.35, 2.45, -0.65, 0.95), (-0.4, 2.5, 0.6, 0.9), (0.05, 3.3, -0.15, 0.95))
    olives = [(0.11, 0.30, 0.12), (0.14, 0.35, 0.13), (0.10, 0.27, 0.11)]
    for j, (ox, oy, oz, sc) in enumerate(blobs):
        e(f"{tag}Leaf{j}", "sphere", (x + ox * s, oy * s, z + oz * s),
          (sc * s, sc * 0.66 * s, sc * s), olives[j % 3],
          rough=0.95, sss=0.35, wind=0.5)


blobtree("LeafW", -11.5, 4.5, 1.5)      # top-left framing foliage
blobtree("LeafSW", -9.8, 13.5, 1.1)
blobtree("LeafSE", 9.8, 13.5, 1.1)
blobtree("LeafE", 18.5, 3.2, 1.25)   # east-gap layering, behind E1/E2
blobtree("LeafNE", 10.5, -22.0, 1.2)

# ------------------------------------------------------- west-wall graffiti
FONT = {
    "F": ("111", "100", "110", "100", "100"),
    "O": ("111", "101", "101", "101", "111"),
    "T": ("111", "010", "010", "010", "010"),
    "B": ("110", "101", "110", "101", "110"),
    "A": ("010", "101", "111", "101", "101"),
    "L": ("100", "100", "100", "100", "111"),
}
PX = 0.185
WORD = "FOOTBALL"
for li, ch in enumerate(WORD):
    z_home = -3.4 - li * 0.74
    for r, rowtxt in enumerate(FONT[ch]):
        y = 0.98 - r * PX
        shear = (4 - r) * 0.028  # italic lean toward the north end
        for c, bit in enumerate(rowtxt):
            if bit != "1":
                continue
            zc = z_home - c * PX - shear
            e(f"Graff{li}{r}{c}Out", "cube", (-8.02, y, zc), (0.04, 0.26, 0.26),
              (0.10, 0.09, 0.10), rough=0.85)
            e(f"Graff{li}{r}{c}", "cube", (-7.99, y, zc), (0.05, 0.175, 0.175),
              (0.95, 0.55, 0.10), rough=0.8, emissive=(0.18, 0.10, 0.02))
# ball icon joining the word at its south (screen-left) end
e("GraffBall", "sphere", (-7.98, 0.62, -2.55), (0.14, 0.52, 0.52), (0.92, 0.91, 0.88),
  rough=0.6)
for i, (dy, dz) in enumerate(((0.13, 0.0), (-0.13, 0.09), (-0.02, -0.15),
                             (0.17, -0.11), (0.02, 0.17))):
    e(f"GraffBallPatch{i}", "cube", (-7.92, 0.62 + dy, -2.55 + dz),
      (0.05, 0.15, 0.15), (0.09, 0.09, 0.10), rough=0.6)
# pixel crown on the north wall, right of the goal
CROWN = ("1001001", "1111111", "1011101", "1111111")
for r, rowtxt in enumerate(CROWN):
    for c, bit in enumerate(rowtxt):
        if bit != "1":
            continue
        e(f"Crown{r}{c}", "cube", (4.55 + c * 0.19, 0.92 - r * 0.19, -13.02),
          (0.18, 0.18, 0.05), (0.95, 0.72, 0.12), rough=0.8,
          emissive=(0.22, 0.16, 0.03))
# laundry line behind the west fence, under PalmW
e("LaundryPost0", "cube", (-12.3, 1.9, -12.2), (0.07, 3.8, 0.07), (0.35, 0.28, 0.20),
  rough=0.9)
e("LaundryPost1", "cube", (-9.8, 1.8, -14.8), (0.07, 3.6, 0.07), (0.35, 0.28, 0.20),
  rough=0.9)
beam("LaundryLine", (-12.3, 3.75, -12.2), (-9.8, 3.55, -14.8), 0.03, 0.03,
     (0.15, 0.14, 0.13), rough=0.8)
CLOTH = [(0.55, 0.50, 0.45), (0.40, 0.45, 0.55), (0.60, 0.45, 0.35), (0.45, 0.50, 0.42)]
for i in range(4):
    t = 0.18 + i * 0.22
    cx3 = -12.3 + (-9.8 + 12.3) * t
    cz3 = -12.2 + (-14.8 + 12.2) * t
    cy3 = 3.75 + (3.55 - 3.75) * t - 0.45
    e(f"Laundry{i}", "cube", (cx3, cy3, cz3), (0.62, 0.75, 0.04), CLOTH[i],
      rough=0.9, sheen=0.3, wind=0.8, rot=q((0, 1, 0), 35))

# ------------------------------------------------------------- hero props
WOOD = (0.54, 0.37, 0.20)
e("BenchHeroSeat", "cube", (-7.78, 0.47, 3.6), (0.46, 0.07, 2.5), WOOD, rough=0.85)
for i, by in enumerate((0.78, 0.98)):
    e(f"BenchHeroBack{i}", "cube", (-7.99, by, 3.6), (0.05, 0.16, 2.5), WOOD,
      rough=0.85, rot=q((0, 0, 1), 8))
for i, bz5 in enumerate((2.55, 4.65)):
    e(f"BenchHeroLeg{i}", "cube", (-7.85, 0.24, bz5), (0.08, 0.48, 0.08),
      (0.20, 0.20, 0.21), rough=0.5, metal=0.7)
    e(f"BenchHeroFrame{i}", "cube", (-7.78, 0.42, bz5), (0.44, 0.06, 0.09),
      (0.20, 0.20, 0.21), rough=0.5, metal=0.7)
# dark ribbed bin between bench and cone
e("BinHero", "sphere", (-7.75, 0.42, 2.2), (0.56, 0.84, 0.56), (0.17, 0.18, 0.19),
  rough=0.7, metal=0.35)
e("BinHeroRim", "cube", (-7.75, 0.86, 2.2), (0.60, 0.07, 0.60), (0.13, 0.14, 0.15),
  rough=0.6, metal=0.4)
e("BinHeroLid", "cube", (-7.75, 0.92, 2.2), (0.54, 0.06, 0.54), (0.20, 0.21, 0.22),
  rough=0.6, metal=0.4)
# stepped traffic cone, white band, beside the hero lamp
CONE_O = (0.92, 0.45, 0.12)
e("ConeBase", "cube", (-7.7, 0.03, 1.1), (0.44, 0.05, 0.44), CONE_O, rough=0.8)
for i, (wy2, ww, col) in enumerate(((0.12, 0.36, CONE_O), (0.26, 0.29, CONE_O),
                                    (0.40, 0.22, (0.92, 0.90, 0.86)),
                                    (0.54, 0.15, CONE_O))):
    e(f"ConeLayer{i}", "cube", (-7.7, wy2, 1.1), (ww, 0.14, ww), col, rough=0.8)
e("ConeTip", "cube", (-7.7, 0.64, 1.1), (0.09, 0.08, 0.09), CONE_O, rough=0.8)

# ------------------------------------------------------------------ the car
# parked outside the south-east corner, out of the hero frame
CAR = (0.62, 0.10, 0.10)
CX, CZ = 11.6, 16.8
e("CarBody", "cube", (CX, 0.62, CZ), (1.8, 0.62, 4.3), CAR,
  rough=0.32, metal=0.25, coat=1.0)
e("CarHood", "cube", (CX, 0.86, CZ - 1.6), (1.66, 0.18, 1.1),
  tuple(c * 1.08 for c in CAR), rough=0.3, metal=0.25, coat=1.0)
e("CarCabin", "cube", (CX, 1.18, CZ + 0.4), (1.62, 0.55, 2.0),
  (0.09, 0.11, 0.16), rough=0.18, metal=0.5, refl=0.3)
e("CarRoof", "cube", (CX, 1.48, CZ + 0.4), (1.5, 0.07, 1.7), CAR,
  rough=0.3, metal=0.25, coat=1.0)
for i, (wx, wz) in enumerate(((CX - 0.82, CZ - 1.4), (CX + 0.82, CZ - 1.4),
                              (CX - 0.82, CZ + 1.4), (CX + 0.82, CZ + 1.4))):
    e(f"CarWheel{i}", "sphere", (wx, 0.34, wz), (0.34, 0.68, 0.68),
      (0.05, 0.05, 0.06), rough=0.95)
    e(f"CarHub{i}", "cube", (wx + (0.19 if wx > CX else -0.19), 0.34, wz),
      (0.06, 0.3, 0.3), (0.75, 0.76, 0.78), rough=0.35, metal=0.9)
for sgn in (-1, 1):
    e(f"CarHead{sgn}", "cube", (CX + sgn * 0.55, 0.72, CZ - 2.18), (0.42, 0.16, 0.06),
      (1.0, 0.95, 0.8), rough=0.25, emissive=(2.2, 1.9, 1.2))
    e(f"CarTail{sgn}", "cube", (CX + sgn * 0.55, 0.72, CZ + 2.18), (0.42, 0.14, 0.06),
      (0.8, 0.08, 0.06), rough=0.3, emissive=(1.4, 0.15, 0.1))
    e(f"CarMirror{sgn}", "cube", (CX + sgn * 0.95, 1.22, CZ - 0.55), (0.16, 0.12, 0.06),
      (0.2, 0.2, 0.22), rough=0.4, metal=0.5)
e("CarBumperF", "cube", (CX, 0.42, CZ - 2.22), (1.84, 0.22, 0.12),
  (0.16, 0.16, 0.18), rough=0.6, metal=0.4)
e("CarBumperR", "cube", (CX, 0.42, CZ + 2.22), (1.84, 0.22, 0.12),
  (0.16, 0.16, 0.18), rough=0.6, metal=0.4)
# wheel arches, door seams + handles, side skirts, plates, exhaust, fin
for i, (wx, wz) in enumerate(((CX - 0.82, CZ - 1.4), (CX + 0.82, CZ - 1.4),
                              (CX - 0.82, CZ + 1.4), (CX + 0.82, CZ + 1.4))):
    e(f"CarArch{i}", "cube", (wx, 0.72, wz), (0.30, 0.16, 0.86),
      (0.08, 0.08, 0.09), rough=0.9)
for sgn in (-1, 1):
    sx2 = CX + sgn * 0.92
    for di, dz4 in enumerate((-0.55, 1.05)):
        e(f"CarSeam{sgn}_{di}", "cube", (sx2, 0.78, CZ + dz4), (0.03, 0.62, 0.05),
          (0.10, 0.10, 0.11), rough=0.6)
        e(f"CarHandle{sgn}_{di}", "cube", (sx2 + sgn * 0.03, 0.98, CZ + dz4 + 0.28),
          (0.05, 0.05, 0.26), (0.78, 0.79, 0.81), rough=0.3, metal=0.9)
    e(f"CarSkirt{sgn}", "cube", (sx2, 0.30, CZ), (0.08, 0.22, 3.4),
      (0.12, 0.12, 0.13), rough=0.8)
e("CarPlateF", "cube", (CX, 0.55, CZ - 2.30), (0.52, 0.14, 0.04),
  (0.92, 0.92, 0.90), rough=0.5)
e("CarPlateR", "cube", (CX, 0.55, CZ + 2.30), (0.52, 0.14, 0.04),
  (0.92, 0.85, 0.30), rough=0.5)
e("CarExhaust", "sphere", (CX + 0.55, 0.22, CZ + 2.28), (0.11, 0.11, 0.22),
  (0.35, 0.35, 0.36), rough=0.4, metal=0.85)
e("CarFin", "cube", (CX, 1.58, CZ + 1.15), (0.05, 0.14, 0.34), CAR,
  rough=0.3, metal=0.25, coat=1.0)

# ------------------------------------------------------------- people figures
# the hero frame is an empty court; the tableau lives along the south
# touchline (behind the hero camera), still part of the played world
SKIN = [(0.82, 0.62, 0.48), (0.62, 0.44, 0.32), (0.45, 0.32, 0.22), (0.90, 0.70, 0.55)]
SHIRTS = [(0.85, 0.25, 0.20), (0.20, 0.35, 0.85), (0.95, 0.90, 0.85),
          (0.15, 0.55, 0.30), (0.95, 0.75, 0.15), (0.30, 0.20, 0.55)]


def figure(tag, x, z, yaw_deg, shirt, skin, pose=0):
    yaw = q((0, 1, 0), yaw_deg)
    e(f"{tag}Body", "cube", (x, 1.02, z), (0.36, 0.72, 0.21), shirt,
      rough=0.85, sheen=0.35, rot=yaw)
    e(f"{tag}Head", "sphere", (x, 1.58, z), (0.30, 0.34, 0.30), skin,
      rough=0.7, sss=0.45, rot=yaw)
    e(f"{tag}Hair", "sphere", (x, 1.66, z), (0.32, 0.22, 0.32),
      (0.13, 0.10, 0.08), rough=0.95, rot=yaw)
    e(f"{tag}Shorts", "cube", (x, 0.74, z), (0.38, 0.26, 0.23),
      (0.14, 0.14, 0.17), rough=0.9, rot=yaw)
    lean = (8 if pose == 1 else -6 if pose == 2 else 0)
    for sgn in (-1, 1):
        lx = x + math.cos(math.radians(yaw_deg)) * sgn * 0.10
        lz = z - math.sin(math.radians(yaw_deg)) * sgn * 0.10
        shx = lx + math.sin(math.radians(yaw_deg)) * 0.07
        shz = lz + math.cos(math.radians(yaw_deg)) * 0.07
        e(f"{tag}Shoe{sgn}", "cube", (shx, 0.05, shz), (0.13, 0.09, 0.26),
          (0.85, 0.85, 0.85) if sgn > 0 else (0.20, 0.20, 0.22), rough=0.7,
          rot=yaw)
        e(f"{tag}Leg{sgn}", "cube", (lx, 0.36, lz), (0.13, 0.72, 0.15),
          (0.16, 0.16, 0.20), rough=0.9,
          rot=q((math.cos(math.radians(yaw_deg)), 0, -math.sin(math.radians(yaw_deg))),
                lean * sgn))
        ax = x + math.cos(math.radians(yaw_deg)) * sgn * 0.26
        az = z - math.sin(math.radians(yaw_deg)) * sgn * 0.26
        e(f"{tag}Arm{sgn}", "cube", (ax, 1.08, az), (0.10, 0.58, 0.12), skin,
          rough=0.75, sss=0.4,
          rot=q((math.cos(math.radians(yaw_deg)), 0, -math.sin(math.radians(yaw_deg))),
                -lean * sgn + (18 if pose == 1 and sgn > 0 else 0)))


for i in range(6):
    figure(f"Fan{i + 1}", -5.0 + i * 2.0, 12.45, 180,
           SHIRTS[i % len(SHIRTS)], SKIN[i % len(SKIN)], pose=i % 3)
for i, (px, pz, yaw2, pose) in enumerate(((2.8, 12.0, 170, 1), (-2.6, 11.9, 10, 0),
                                          (5.9, 12.3, -30, 2), (-5.8, 12.2, 140, 0))):
    shirt = (0.85, 0.22, 0.18) if i < 2 else (0.18, 0.32, 0.85)
    figure(f"PlayerFig{i + 1}", px, pz, yaw2, shirt, SKIN[i % len(SKIN)], pose=pose)

# the ball rests in the near foreground of the hero view, wearing the real
# printed soccer-ball skin from the IFS pack (equirectangular albedo)
BALL_POS = (4.8, 0.26, 3.0)
e("Ball", "sphere", BALL_POS, (0.50, 0.50, 0.50), (1.0, 1.0, 1.0),
  rough=0.45, sheen=0.25,
  texture="assets-ifs/models/ground objects/football_ball_albedo_equirectangular.png")

# ---------------------------------------------------------------------- props
for i, (cx3, cz3, cy3, col) in enumerate(((-9.4, 5.0, 0.3, (0.72, 0.55, 0.32)),
                                         (-9.4, 5.0, 0.88, (0.62, 0.48, 0.30)),
                                         (-8.75, 5.25, 0.28, (0.55, 0.45, 0.28)),
                                         (9.7, 10.8, 0.3, (0.70, 0.52, 0.30)))):
    e(f"Crate{i}", "cube", (cx3, cy3, cz3), (0.58, 0.56, 0.58), col, rough=0.95)
for i, (bx, bz, col) in enumerate(((-9.5, 8.0, (0.15, 0.45, 0.25)),
                                   (9.5, 8.5, (0.15, 0.30, 0.70)),
                                   (-9.5, 11.0, (0.55, 0.55, 0.55)))):
    e(f"Bin{i}", "cube", (bx, 0.45, bz), (0.55, 0.9, 0.55), col, rough=0.8, metal=0.3)
    e(f"Bin{i}Lid", "cube", (bx, 0.95, bz), (0.62, 0.09, 0.62),
      tuple(c * 0.8 for c in col), rough=0.7, metal=0.3)
e("BenchSeat", "cube", (7.5, 0.48, 10.5), (2.2, 0.08, 0.45), (0.45, 0.32, 0.18),
  rough=0.9)
e("BenchBack", "cube", (7.5, 0.82, 10.78), (2.2, 0.5, 0.07), (0.45, 0.32, 0.18),
  rough=0.9)
# kiosk south-west corner (LampKioskHead becomes a real point light)
e("KioskCounter", "cube", (-8.6, 0.55, 12.2), (2.4, 1.1, 0.9), (0.55, 0.40, 0.24), rough=0.85)
for i, (kx, kz) in enumerate(((-9.6, 11.6), (-7.6, 11.6), (-9.6, 12.8), (-7.6, 12.8))):
    e(f"KioskPost{i}", "cube", (kx, 1.15, kz), (0.09, 2.3, 0.09), (0.30, 0.22, 0.14), rough=0.9)
e("KioskRoof", "cube", (-8.6, 2.42, 12.2), (2.9, 0.10, 1.9), (0.65, 0.30, 0.18), rough=0.85)
e("LampKioskHead", "cube", (-8.6, 2.2, 12.2), (0.5, 0.12, 0.3), (0.9, 0.85, 0.7),
  rough=0.4, emissive=(1.8, 1.3, 0.75))
e("KioskSamovar", "sphere", (-9.2, 1.35, 12.2), (0.34, 0.5, 0.34),
  (0.80, 0.62, 0.18), rough=0.35, metal=0.85)
for i, (bx4, bz4) in enumerate(((-8.0, 11.5), (-9.2, 11.4), (-7.7, 12.9))):
    e(f"KioskBottle{i}", "cube", (bx4, 1.25, bz4), (0.09, 0.28, 0.09),
      (0.35, 0.25, 0.10), rough=0.25, refl=0.3)
# muted posters on the south wall (out of the hero frame)
for i, (px2, col) in enumerate(((-4.0, (0.60, 0.35, 0.30)), (4.5, (0.35, 0.45, 0.50)))):
    e(f"Poster{i}", "cube", (px2, 0.65, 13.02), (1.5, 0.85, 0.05), col, rough=0.85)
# corner flags on the south (camera) end only
for i, (fx2, fz2) in enumerate(((-6.5, 11.0), (6.5, 11.0))):
    e(f"CornerFlag{i}Pole", "cube", (fx2, 0.75, fz2), (0.05, 1.5, 0.05),
      (0.85, 0.75, 0.20), rough=0.5, metal=0.4)
    e(f"CornerFlag{i}Cloth", "cube", (fx2 + (0.26 if fx2 < 0 else -0.26), 1.32, fz2),
      (0.5, 0.34, 0.03), (0.20, 0.55, 0.25) if i % 2 else (0.90, 0.75, 0.15),
      rough=0.85, sheen=0.4, wind=0.9)

# ---------------------------------------------------------- street dressing
# lamp bases for the two plain poles
for i, (lx2, lz2) in enumerate(((-7.6, 12.4), (7.6, 12.4))):
    e(f"Lamp{i}Base", "cube", (lx2, 0.17, lz2), (0.32, 0.34, 0.32), LAMP_POLE,
      rough=0.7, metal=0.4)
# tire stacks on the aprons
for ti, (tx2, tz2) in enumerate(((-9.4, -12.6), (9.5, 3.2), (9.5, -12.4))):
    for j in range(3):
        e(f"Tire{ti}_{j}", "sphere",
          (tx2 + (0.06 if j == 1 else 0.0), 0.13 + j * 0.24, tz2 + (0.05 if j == 2 else 0.0)),
          (0.62, 0.26, 0.62), (0.07, 0.07, 0.08), rough=0.95)
# rusty barrels in the NE corner
for i, (bx5, bz5, col) in enumerate(((10.9, -11.6, (0.55, 0.30, 0.16)),
                                     (11.7, -10.9, (0.25, 0.38, 0.55)))):
    e(f"Barrel{i}", "cube", (bx5, 0.45, bz5), (0.56, 0.9, 0.56), col, rough=0.85,
      metal=0.3)
    e(f"Barrel{i}Band", "cube", (bx5, 0.45, bz5), (0.60, 0.1, 0.60), (0.2, 0.2, 0.2),
      rough=0.7, metal=0.5)
# posters on the west wall south of the graffiti
for i, (pz2, col) in enumerate(((7.6, (0.62, 0.38, 0.28)), (9.5, (0.32, 0.46, 0.52)),
                                (-9.8, (0.55, 0.50, 0.30)))):
    e(f"PosterW{i}Back", "cube", (-8.03, 0.78, pz2), (0.04, 0.95, 1.35),
      (0.88, 0.86, 0.82), rough=0.9)
    e(f"PosterW{i}", "cube", (-7.99, 0.78, pz2), (0.05, 0.80, 1.18), col, rough=0.85)
    e(f"PosterW{i}Art", "cube", (-7.95, 0.92, pz2 - 0.15), (0.05, 0.30, 0.55),
      tuple(min(1.0, c * 1.25) for c in col), rough=0.8)
# potted plants along the west apron
for i, pz3 in enumerate((-6.2, -1.8, 6.8, 10.6)):
    e(f"Pot{i}", "cube", (-7.85, 0.17, pz3), (0.36, 0.34, 0.36), (0.62, 0.34, 0.22),
      rough=0.9)
    for pj, (pox, poy, poz, psc) in enumerate(((0, 0.55, 0, 0.34),
                                                 (0.16, 0.45, 0.08, 0.26),
                                                 (-0.15, 0.47, -0.07, 0.27))):
        e(f"Pot{i}Plant{pj}", "sphere", (-7.85 + pox, poy, pz3 + poz),
          (psc * 1.2, psc * 0.85, psc * 1.2), (0.14, 0.34, 0.13),
          rough=0.95, sss=0.35, wind=0.4)
# trash bags by the hero bin
for i, (bgx, bgz) in enumerate(((-7.15, 2.85), (-7.35, 1.55))):
    e(f"TrashBag{i}", "sphere", (bgx, 0.16, bgz), (0.42, 0.34, 0.42),
      (0.09, 0.09, 0.10), rough=0.55, sheen=0.3)
# bench dressing: backpack, water bottles, bottle crate on the ground
e("BenchPack", "cube", (-7.78, 0.66, 2.95), (0.36, 0.32, 0.24), (0.70, 0.22, 0.16),
  rough=0.9, sheen=0.4)
e("BenchPackFlap", "cube", (-7.78, 0.80, 2.90), (0.38, 0.10, 0.26), (0.45, 0.14, 0.10),
  rough=0.9, sheen=0.4)
for i, bz6 in enumerate((4.05, 4.30)):
    e(f"BenchBottle{i}", "cube", (-7.78, 0.62, bz6), (0.08, 0.22, 0.08),
      (0.55, 0.75, 0.85), rough=0.15, alpha=0.75, refl=0.3)
e("BottleCrate", "cube", (-7.55, 0.17, 5.15), (0.52, 0.34, 0.40), (0.55, 0.30, 0.16),
  rough=0.9)
for i, (ox3, oz3) in enumerate(((-0.12, -0.09), (0.12, -0.09), (-0.12, 0.10), (0.12, 0.10))):
    e(f"CrateBottle{i}", "cube", (-7.55 + ox3, 0.42, 5.15 + oz3), (0.08, 0.20, 0.08),
      (0.30, 0.45, 0.25), rough=0.2, refl=0.3)
# chalk scoreboard on the east fence
e("ScoreBoard", "cube", (7.96, 1.45, -6.0), (0.07, 1.15, 1.9), (0.10, 0.20, 0.15),
  rough=0.85)
e("ScoreFrameT", "cube", (7.94, 2.06, -6.0), (0.09, 0.08, 2.0), (0.55, 0.50, 0.44),
  rough=0.8)
e("ScoreFrameB", "cube", (7.94, 0.84, -6.0), (0.09, 0.08, 2.0), (0.55, 0.50, 0.44),
  rough=0.8)
for i, (scz, scol) in enumerate(((-6.45, (0.92, 0.90, 0.82)), (-5.55, (0.92, 0.90, 0.82)))):
    e(f"ScoreDigit{i}", "cube", (7.91, 1.62, scz), (0.06, 0.34, 0.30), scol,
      rough=0.7, emissive=(0.25, 0.25, 0.22))
e("ScoreColon", "cube", (7.91, 1.62, -6.0), (0.06, 0.10, 0.10), (0.92, 0.90, 0.82),
  rough=0.7)
# kiosk: sagging bulb string + menu board
for i in range(9):
    t = i / 8.0
    bx6 = -9.65 + t * 2.1
    by6 = 2.28 - math.sin(t * math.pi) * 0.16
    e(f"KioskBulb{i}", "sphere", (bx6, by6 - 0.06, 11.62), (0.09, 0.12, 0.09),
      (1.0, 0.85, 0.55), rough=0.3, emissive=(2.4, 1.7, 0.9))
for i in range(4):
    t1, t2 = i / 4.0, (i + 1) / 4.0
    beam(f"KioskWire{i}",
         (-9.65 + t1 * 2.1, 2.28 - math.sin(t1 * math.pi) * 0.16, 11.62),
         (-9.65 + t2 * 2.1, 2.28 - math.sin(t2 * math.pi) * 0.16, 11.62),
         0.02, 0.02, (0.10, 0.09, 0.09), rough=0.8)
e("KioskMenu", "cube", (-7.38, 1.45, 12.2), (0.05, 0.95, 0.75), (0.88, 0.84, 0.74),
  rough=0.85)
for i, my in enumerate((1.68, 1.48, 1.28)):
    e(f"KioskMenuLine{i}", "cube", (-7.34, my, 12.2), (0.04, 0.07, 0.55),
      (0.25, 0.20, 0.16), rough=0.85)
# spray-paint splatter around the west graffiti
for i in range(16):
    r1 = lit01(3200 + i * 41)
    r2 = lit01(3201 + i * 67)
    e(f"Splatter{i}", "cube", (-8.0, 0.35 + r1 * 1.1, -6.5 + r2 * 4.5),
      (0.04, 0.07 + r1 * 0.09, 0.07 + r2 * 0.09),
      (0.95, 0.55, 0.10) if i % 3 else (0.15, 0.13, 0.14), rough=0.85)
# far headland houses across the water (front of the sky bands)
for i, (hx, hz, hw, hh, col) in enumerate(((-21, -39, 9, 3.2, (0.40, 0.34, 0.36)),
                                           (19, -41, 8, 2.8, (0.44, 0.37, 0.38)))):
    e(f"FarHouse{i}", "cube", (hx, hh / 2, hz), (hw, hh, 5), col, rough=0.95)
    e(f"FarHouse{i}Roof", "cube", (hx, hh + 0.15, hz), (hw + 0.4, 0.3, 5.4),
      tuple(c * 0.7 for c in col), rough=0.95)
    for j in range(3):
        if lit01(700 + i * 13 + j) < 0.65:
            e(f"FarHouse{i}Win{j}", "cube",
              (hx - hw / 2 + 1.4 + j * (hw / 3.2), 1.5, hz + 2.53),
              (0.55, 0.7, 0.06), (0.95, 0.78, 0.48), rough=0.3,
              emissive=(1.3, 0.9, 0.45))
# evening birds over the sea
for i, (bx7, by7, bz7, bs) in enumerate(((-14, 15.5, -42, 1.0), (-10.5, 16.8, -44, 0.8),
                                          (-18, 17.5, -45, 1.2), (6, 18.5, -43, 0.9),
                                          (10.5, 16.2, -46, 0.75))):
    beam(f"Bird{i}L", (bx7, by7, bz7), (bx7 - bs, by7 + bs * 0.32, bz7),
         0.07, 0.05, (0.10, 0.09, 0.12), rough=0.9)
    beam(f"Bird{i}R", (bx7, by7, bz7), (bx7 + bs, by7 + bs * 0.32, bz7),
         0.07, 0.05, (0.10, 0.09, 0.12), rough=0.9)

# --------------------------------------------------- ground micro-detail
# cracks: random-walk chains of thin dark segments on court and apron
for ci in range(8):
    cx4 = -6.0 + lit01(4000 + ci * 17) * 12.0
    cz4 = -11.0 + lit01(4001 + ci * 23) * 22.0
    ang = lit01(4002 + ci * 29) * 360.0
    for si in range(6):
        nxt = ang + (lit01(4100 + ci * 31 + si) - 0.5) * 70.0
        step = 0.35 + lit01(4200 + ci * 13 + si) * 0.3
        nx, nz = cx4 + math.sin(math.radians(nxt)) * step, cz4 + math.cos(math.radians(nxt)) * step
        beam(f"Crack{ci}_{si}", (cx4, 0.02, cz4), (nx, 0.02, nz), 0.04, 0.015,
             (0.15, 0.14, 0.13), rough=1.0, alpha=0.65)
        cx4, cz4, ang = nx, nz, nxt
# oil stains: dark glossy ellipses on the aprons
for i, (ox4, oz4, os4) in enumerate(((-6.9, 7.6, 1.0), (5.6, -8.2, 0.8),
                                     (-3.2, 10.6, 1.15), (7.7, 5.8, 0.9))):
    e(f"OilStain{i}", "sphere", (ox4, 0.014, oz4), (os4, 0.03, os4 * 0.7),
      (0.07, 0.07, 0.08), rough=0.18, refl=0.5, rot=q((0, 1, 0), i * 53.0))
# tire arcs: twin dark tracks sweeping the west apron
for ti2, lat in enumerate((-0.28, 0.28)):
    prev = None
    for ai in range(13):
        t = ai / 12.0
        bx7 = -8.0 + t * 1.3 + math.sin(t * math.pi) * 0.5
        bz7 = 11.0 - t * 5.2
        pt = (bx7 + lat, 0.018, bz7)
        if prev is not None:
            beam(f"TireTrack{ti2}_{ai}", prev, pt, 0.15, 0.012, (0.13, 0.12, 0.11),
                 rough=1.0, alpha=0.55)
        prev = pt
# footprints trailing from the ball toward the centre spot
for i in range(6):
    t = (i + 1) / 7.0
    fx4 = 4.8 + (1.4 - 4.8) * t
    fz4 = 3.0 + (0.7 - 3.0) * t
    side4 = 0.15 if i % 2 else -0.15
    e(f"Footprint{i}", "sphere", (fx4 - 0.38 * side4, 0.016, fz4 + 0.93 * side4),
      (0.10, 0.02, 0.24), (0.22, 0.20, 0.18), rough=1.0, alpha=0.55,
      rot=q((0, 1, 0), -55))
# scattered debris: paper scraps, stones, fallen leaves (density-scaled)
for i in range(dn(90)):
    r1 = lit01(5000 + i * 37)
    r2 = lit01(5001 + i * 53)
    r3 = lit01(5002 + i * 71)
    dx5 = -7.9 + r1 * 15.8
    dz5 = -12.6 + r2 * 25.2
    if dx5 * dx5 + dz5 * dz5 < 5.0:
        continue
    near_wall = dx5 < -6.2 or dx5 > 6.2 or abs(dz5) > 10.5
    if near_wall and r3 < 0.55:
        e(f"DebrisLeaf{i}", "cube", (dx5, 0.02, dz5), (0.10, 0.015, 0.13),
          (0.62, 0.38, 0.16) if i % 2 else (0.50, 0.34, 0.14), rough=1.0,
          rot=q((0, 1, 0), r3 * 180.0))
    elif r3 < 0.4:
        e(f"DebrisPaper{i}", "cube", (dx5, 0.018, dz5), (0.16, 0.012, 0.20),
          (0.82, 0.80, 0.74) if i % 3 else (0.60, 0.58, 0.54), rough=0.95,
          rot=q((0, 1, 0), r3 * 180.0))
    else:
        sz5 = 0.04 + r3 * 0.05
        e(f"DebrisStone{i}", "cube", (dx5, 0.03, dz5), (sz5, sz5 * 0.7, sz5),
          (0.45, 0.42, 0.38) if i % 2 else (0.38, 0.34, 0.30), rough=1.0,
          rot=q((0, 1, 0), r3 * 180.0))
# gravel spill along the wall bases
for i in range(dn(60)):
    r1 = lit01(6000 + i * 41)
    r2 = lit01(6001 + i * 59)
    side5 = i % 2
    gx5 = (-7.95 + r1 * 0.3) if side5 == 0 else (7.65 + r1 * 0.3)
    gz5 = -12.5 + r2 * 25.0
    sz5 = 0.03 + r1 * 0.035
    e(f"Gravel{i}", "cube", (gx5, 0.025, gz5), (sz5, sz5 * 0.7, sz5),
      (0.50, 0.46, 0.40) if i % 3 else (0.40, 0.37, 0.33), rough=1.0)

# ------------------------------------------------------------- vegetation+
# weed tufts in the cracks along the walls and fence corners
WEEDS = [(0.16, 0.36, 0.14), (0.22, 0.44, 0.16), (0.13, 0.30, 0.12)]
for i in range(dn(36)):
    r1 = lit01(7000 + i * 43)
    r2 = lit01(7001 + i * 61)
    zone = i % 4
    if zone == 0:
        wx4, wz4 = -7.85 + r1 * 0.25, -12.0 + r2 * 24.0
    elif zone == 1:
        wx4, wz4 = 7.6 + r1 * 0.25, -12.0 + r2 * 24.0
    elif zone == 2:
        wx4, wz4 = -7.5 + r1 * 15.0, 12.9 - r2 * 0.2
    else:
        wx4, wz4 = -7.5 + r1 * 15.0, -12.9 + r2 * 0.2
    for bi in range(3):
        yaw_w = r1 * 360.0 + bi * 120.0
        tilt_w = 18.0 + r2 * 22.0
        e(f"Weed{i}_{bi}", "cube", (wx4, 0.13, wz4), (0.035, 0.30, 0.035),
          WEEDS[(i + bi) % 3], rough=0.9, sss=0.3, wind=0.5,
          rot=qmul(q((0, 1, 0), yaw_w), q((1, 0, 0), tilt_w)))
# bush clusters at building feet
for bi2, (bx8, bz8) in enumerate(((-11.2, 3.6), (-11.5, -8.2), (7.4, -15.8),
                                  (7.7, -4.5), (-9.9, 13.4))):
    for j, (ox5, oy5, oz5, osc) in enumerate(((0, 0.45, 0, 0.85), (0.55, 0.35, 0.2, 0.6),
                                             (-0.5, 0.38, -0.15, 0.65))):
        e(f"Bush{bi2}_{j}", "sphere", (bx8 + ox5, oy5, bz8 + oz5),
          (osc * 1.15, osc * 0.8, osc * 1.15), WEEDS[j % 3], rough=0.95, sss=0.4,
          wind=0.3)

# ----------------------------------------------------------------- props+
def plastic_chair(tag, x, z, yaw_deg, color, tipped=False):
    yaw_r = math.radians(yaw_deg)
    cy_, sy_ = math.cos(yaw_r), math.sin(yaw_r)

    def place(ox, oz):
        return (x + ox * cy_ + oz * sy_, z - ox * sy_ + oz * cy_)

    def rot2(extra=None):
        base = q((0, 1, 0), yaw_deg)
        if extra is None:
            return base
        return qmul(base, extra)

    if not tipped:
        pp = place(0, 0)
        e(f"{tag}Seat", "cube", (pp[0], 0.45, pp[1]), (0.46, 0.05, 0.44), color,
          rough=0.55, sheen=0.3, rot=rot2())
        bp = place(0, -0.22)
        e(f"{tag}Back", "cube", (bp[0], 0.78, bp[1]), (0.46, 0.55, 0.05), color,
          rough=0.55, sheen=0.3, rot=rot2(q((1, 0, 0), -10)))
        for li3, (ox6, oz6) in enumerate(((-0.19, -0.18), (0.19, -0.18),
                                          (-0.19, 0.18), (0.19, 0.18))):
            lp = place(ox6, oz6)
            e(f"{tag}Leg{li3}", "cube", (lp[0], 0.225, lp[1]), (0.05, 0.45, 0.05),
              color, rough=0.55, rot=rot2())
    else:
        pp = place(0, 0)
        e(f"{tag}Seat", "cube", (pp[0], 0.24, pp[1]), (0.46, 0.05, 0.44), color,
          rough=0.55, sheen=0.3, rot=rot2(q((0, 0, 1), 92)))
        bp = place(0, 0.30)
        e(f"{tag}Back", "cube", (bp[0], 0.24, bp[1]), (0.46, 0.55, 0.05), color,
          rough=0.55, sheen=0.3, rot=rot2(q((0, 0, 1), 92)))
        for li3, (ox6, oz6) in enumerate(((-0.19, -0.18), (0.19, -0.18))):
            lp = place(ox6, oz6)
            e(f"{tag}Leg{li3}", "cube", (lp[0], 0.10, lp[1]), (0.05, 0.20, 0.05),
              color, rough=0.55, rot=rot2())


plastic_chair("ChairA", -8.55, 11.1, 25, (0.88, 0.86, 0.80))
plastic_chair("ChairB", 8.7, -9.8, -50, (0.35, 0.50, 0.72))
plastic_chair("ChairC", -7.35, 9.9, 115, (0.55, 0.62, 0.38), tipped=True)
# striped street barrier at the NW apron corner
for i in range(6):
    bx9 = -7.6 + (i - 2.5) * 0.38 * math.cos(math.radians(25))
    bz9 = -12.2 + (i - 2.5) * 0.38 * math.sin(math.radians(25))
    e(f"BarrierSeg{i}", "cube", (bx9, 0.85, bz9), (0.38, 0.22, 0.06),
      (0.88, 0.30, 0.16) if i % 2 else (0.90, 0.89, 0.85), rough=0.6,
      rot=q((0, 1, 0), -25))
for i, sgn8 in enumerate((-1, 1)):
    lx8 = -7.6 + sgn8 * 0.95 * math.cos(math.radians(25))
    lz8 = -12.2 + sgn8 * 0.95 * math.sin(math.radians(25))
    e(f"BarrierLeg{i}a", "cube", (lx8, 0.42, lz8), (0.07, 0.9, 0.07),
      (0.30, 0.30, 0.32), rough=0.5, metal=0.7, rot=q((0, 0, 1), 18))
    e(f"BarrierLeg{i}b", "cube", (lx8, 0.42, lz8), (0.07, 0.9, 0.07),
      (0.30, 0.30, 0.32), rough=0.5, metal=0.7, rot=q((0, 0, 1), -18))
# two more cones (NW apron + east touchline)
def cone_mk(tag, x, z, yaw_deg=0):
    e(f"{tag}Base", "cube", (x, 0.03, z), (0.40, 0.05, 0.40), CONE_O, rough=0.8,
      rot=q((0, 1, 0), yaw_deg))
    for i, (wy2, ww, col) in enumerate(((0.11, 0.33, CONE_O), (0.24, 0.26, CONE_O),
                                        (0.37, 0.20, (0.92, 0.90, 0.86)),
                                        (0.50, 0.13, CONE_O))):
        e(f"{tag}Layer{i}", "cube", (x, wy2, z), (ww, 0.13, ww), col, rough=0.8,
          rot=q((0, 1, 0), yaw_deg))
    e(f"{tag}Tip", "cube", (x, 0.60, z), (0.08, 0.08, 0.08), CONE_O, rough=0.8)


cone_mk("Cone2", 6.9, -5.6, 20)
cone_mk("Cone3", -7.85, -7.6, 40)
# storefront sign on W2's ground floor + street sign at the NE corner
e("ShopSign", "cube", (-11.93, 2.75, -10.5), (0.08, 0.75, 3.4), (0.88, 0.80, 0.62),
  rough=0.7)
e("ShopSignStrip", "cube", (-11.88, 2.42, -10.5), (0.06, 0.10, 3.4),
  (0.95, 0.75, 0.40), rough=0.4, emissive=(1.4, 0.9, 0.4))
for i in range(6):
    e(f"ShopSignDot{i}", "cube", (-11.87, 2.80, -11.85 + i * 0.55), (0.05, 0.34, 0.30),
      (0.16, 0.32, 0.34), rough=0.6)
e("StreetSignPole", "cube", (7.85, 1.6, -12.85), (0.07, 3.2, 0.07), (0.35, 0.36, 0.37),
  rough=0.5, metal=0.7)
e("StreetSign", "cube", (7.85, 2.95, -12.85), (0.72, 0.5, 0.05), (0.15, 0.30, 0.62),
  rough=0.5, rot=q((0, 1, 0), 35))
e("StreetSignStripe", "cube", (7.85, 2.95, -12.85), (0.74, 0.12, 0.06),
  (0.90, 0.89, 0.85), rough=0.5, rot=q((0, 1, 0), 35))
# wall lanterns: real point lights (Lamp*Head, hot emissive) — budget to 8
for i, (wx5, wy5, wz5, tx5, ty5, tz5) in enumerate((
        (-11.95, 3.15, 3.4, -11.45, 2.95, 3.4),
        (-12.2, 3.15, -8.0, -11.7, 2.95, -8.0),
        (8.0, 3.3, -16.5, 8.0, 3.1, -16.0))):
    beam(f"LampWallArm{i}", (wx5, wy5, wz5), (tx5, ty5 + 0.12, tz5), 0.05, 0.05,
         LAMP_POLE, rough=0.5, metal=0.7)
    e(f"LampWallHead{i}", "cube", (tx5, ty5, tz5), (0.20, 0.15, 0.30),
      (0.95, 0.86, 0.62), rough=0.4, emissive=(3.2, 2.1, 1.0))
    e(f"LampWallCap{i}", "cube", (tx5, ty5 + 0.11, tz5), (0.26, 0.05, 0.36),
      (0.22, 0.22, 0.24), rough=0.6, metal=0.5)
# building-to-building sagging cables + cage junction boxes
cable_runs = [((-14.5, 7.7, 1.5), (-14.8, 8.3, -9.5)), ((12.0, 7.8, -18.0), (14.6, 9.0, -17.5)),
              ((-8.2, 2.4, -6.0), (-8.2, 2.4, 3.0))]
for ci2, (pa, pb) in enumerate(cable_runs):
    mid = ((pa[0] + pb[0]) / 2, min(pa[1], pb[1]) - 0.9, (pa[2] + pb[2]) / 2)
    beam(f"Cable{ci2}A", pa, mid, 0.05, 0.05, WIRE, rough=0.8)
    beam(f"Cable{ci2}B", mid, pb, 0.05, 0.05, WIRE, rough=0.8)
for i, (jx, jz) in enumerate(((-8.0, -6.0), (8.0, 4.0))):
    e(f"CageJbox{i}", "cube", (jx, 1.35, jz), (0.14, 0.42, 0.30), (0.55, 0.55, 0.57),
      rough=0.7, metal=0.4)
# balcony furniture on N1: chair, plant pot, towel over the rail
e("BalconyChairSeat", "cube", (9.7, 3.92, -15.85), (0.44, 0.05, 0.42),
  (0.30, 0.48, 0.52), rough=0.6, sheen=0.3)
e("BalconyChairBack", "cube", (9.7, 4.28, -16.05), (0.44, 0.52, 0.05),
  (0.30, 0.48, 0.52), rough=0.6, sheen=0.3, rot=q((1, 0, 0), -8))
for li4, (ox7, oz7) in enumerate(((-0.18, -0.17), (0.18, -0.17), (-0.18, 0.17), (0.18, 0.17))):
    e(f"BalconyChairLeg{li4}", "cube", (9.7 + ox7, 3.78, -15.85 + oz7), (0.05, 0.3, 0.05),
      (0.30, 0.48, 0.52), rough=0.6)
e("BalconyPot", "cube", (12.35, 3.80, -15.75), (0.34, 0.36, 0.34), (0.62, 0.34, 0.22),
  rough=0.9)
for bpj, (bpx, bpy, bpz, bpsc) in enumerate(((0, 4.18, 0, 0.32),
                                               (0.15, 4.08, 0.07, 0.24),
                                               (-0.14, 4.10, -0.06, 0.25))):
    e(f"BalconyPotPlant{bpj}", "sphere", (12.35 + bpx, bpy, -15.75 + bpz),
      (bpsc * 1.2, bpsc * 0.85, bpsc * 1.2), (0.14, 0.34, 0.13),
      rough=0.95, sss=0.35, wind=0.4)
e("BalconyTowelTop", "cube", (11.7, 4.33, -15.42), (0.55, 0.05, 0.08),
  (0.85, 0.45, 0.30), rough=0.9, sheen=0.5)
e("BalconyTowelFront", "cube", (11.7, 4.02, -15.37), (0.55, 0.58, 0.03),
  (0.85, 0.45, 0.30), rough=0.9, sheen=0.5, wind=0.3)
e("BalconyTowelBack", "cube", (11.7, 4.13, -15.48), (0.55, 0.36, 0.03),
  (0.78, 0.40, 0.27), rough=0.9, sheen=0.5, wind=0.3)
# flattened cardboard sheets on the aprons
for i, (cx9, cz9, ca) in enumerate(((-7.2, 11.8, 20), (6.8, 9.2, -35), (-6.4, -10.8, 65),
                                   (7.9, -3.4, 10))):
    e(f"Cardboard{i}", "cube", (cx9, 0.025, cz9), (0.75, 0.03, 0.55),
      (0.56, 0.43, 0.28), rough=1.0, rot=q((0, 1, 0), ca))
# a worn spare ball by the bench + a ground pipe along the west wall
e("BallSpare", "sphere", (-7.25, 0.23, 5.7), (0.46, 0.46, 0.46), (0.82, 0.80, 0.74),
  rough=0.85, sheen=0.2)
for i, dd in enumerate(((0.7, 0.4, 0.5), (-0.5, 0.6, 0.55), (0.2, -0.3, 0.9))):
    dn2 = _norm(dd)
    e(f"BallSpareDirt{i}", "sphere",
      (-7.25 + dn2[0] * 0.20, 0.23 + dn2[1] * 0.20, 5.7 + dn2[2] * 0.20),
      (0.11, 0.11, 0.11), (0.45, 0.38, 0.29), rough=1.0)
beam("WallPipeW", (-8.02, 0.12, -12.0), (-8.02, 0.12, 10.0), 0.09, 0.09,
     (0.40, 0.41, 0.42), rough=0.55, metal=0.6)
for i, pz9 in enumerate((-6.0, 0.0, 6.0)):
    e(f"WallPipeRiser{i}", "cube", (-8.08, 0.30, pz9), (0.08, 0.45, 0.08),
      (0.40, 0.41, 0.42), rough=0.55, metal=0.6)

DST.write_text("\n".join(lines) + "\n")
print("wrote", DST, "entities:", len(names))
