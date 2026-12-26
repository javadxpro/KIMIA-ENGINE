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
import pathlib

DST = pathlib.Path("Worlds/sunset_street.kimia")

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
      sheen=0.0, wind=0.0, camtarget=None):
    assert name not in names, f"duplicate entity {name}"
    names.add(name)
    parts = [f'e "{name}" mesh {mesh}',
             f"pos {pos[0]:.6f} {pos[1]:.6f} {pos[2]:.6f}"]
    if rot is not None:
        parts.append("rot " + " ".join(f"{v:.6f}" for v in rot))
    parts.append(f"scale {scale[0]:.6f} {scale[1]:.6f} {scale[2]:.6f}")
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
# the centre spot also carries the authored hero camera target: the editor
# orbit centres on the spot pushed north-west and raised a touch, so a low
# orbit from the south-east corner frames wall, sun and goal like the cover
e("CenterSpot", "cube", (0, 0.018, 0), (0.28, 0.025, 0.28), LINE, rough=0.9,
  camtarget=(10.0, "edit", (-3.0, 0.32, -5.2)))

# ---------------------------------------------------------------- goals
GOAL = (0.94, 0.93, 0.91)
NET = (0.90, 0.90, 0.88)
for side, gz, inward in (("S", -11.0, 1), ("N", 11.0, -1)):
    e(f"Goal{side}PostLeft", "cube", (-2.2, 0.575, gz), (0.14, 1.15, 0.14), GOAL,
      rough=0.45, metal=0.6)
    e(f"Goal{side}PostRight", "cube", (2.2, 0.575, gz), (0.14, 1.15, 0.14), GOAL,
      rough=0.45, metal=0.6)
    e(f"Goal{side}Bar", "cube", (0, 1.18, gz), (4.68, 0.12, 0.14), GOAL,
      rough=0.45, metal=0.6)
    back_z = gz + inward * 0.9
    for sgn in (-1, 1):
        beam(f"Goal{side}Stanch{sgn}", (sgn * 2.2, 1.14, gz),
             (sgn * 2.2, 0.03, back_z), 0.07, 0.07, GOAL, rough=0.45, metal=0.6)
        beam(f"Goal{side}SideTop{sgn}", (sgn * 2.2, 1.12, gz),
             (sgn * 2.2, 1.12, back_z), 0.055, 0.055, GOAL, rough=0.45, metal=0.6)
        for j, dd in enumerate((0.3, 0.6, 0.9)):
            e(f"NetGoal{side}Side{sgn}_{j}", "cube",
              (sgn * 2.2, 0.55, gz + inward * dd), (0.03, 1.05, 0.03),
              NET, rough=0.6, alpha=0.40)
    for i in range(11):
        vx = -2.2 + i * 0.44
        e(f"NetGoal{side}V{i:02d}", "cube", (vx, 0.56, back_z), (0.03, 1.12, 0.03),
          NET, rough=0.6, alpha=0.45)
    for i, hy in enumerate((0.28, 0.56, 0.84, 1.10)):
        e(f"NetGoal{side}H{i}", "cube", (0, hy, back_z), (4.4, 0.03, 0.03),
          NET, rough=0.6, alpha=0.45)
    e(f"NetGoal{side}Top", "cube", (0, 1.13, gz + inward * 0.45), (4.4, 0.03, 0.9),
      NET, rough=0.6, alpha=0.28)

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
e("LampHeroPole", "cube", (-6.9, 2.9, 0.6), (0.24, 5.8, 0.24), LAMP_POLE,
  rough=0.55, metal=0.65)
e("LampHeroBase", "cube", (-6.9, 0.18, 0.6), (0.42, 0.36, 0.42), LAMP_POLE,
  rough=0.7, metal=0.4)
e("LampHeroBar", "cube", (-6.88, 5.72, 0.6), (0.10, 0.10, 1.5), LAMP_POLE,
  rough=0.55, metal=0.65)
for i, dz3 in enumerate((-0.36, 0.36)):
    e(f"LampHeroHead{i}", "cube", (-6.6, 5.60, 0.6 + dz3), (0.65, 0.34, 0.72),
      (0.92, 0.84, 0.66), rough=0.4, emissive=(2.4, 1.75, 1.0),
      rot=q((0, 0, 1), -22))

# ---------------------------------------------------------------- buildings
def building(tag, cx, cz, w, h, d, color, seed0, face="+z", lit_cut=0.42):
    e(f"Bld{tag}Body", "cube", (cx, h / 2, cz), (w, h, d), color, rough=0.92)
    e(f"Bld{tag}Roof", "cube", (cx, h + 0.12, cz), (w + 0.3, 0.24, d + 0.3),
      tuple(min(1.0, c * 0.72) for c in color), rough=0.95)
    floors = max(1, int(h // 2.6))
    cols = max(2, int(w // 1.7))
    for f in range(floors):
        wy = 1.6 + f * 2.6
        if wy > h - 0.8:
            break
        for c in range(cols):
            off = -w / 2 + (c + 0.5) * (w / cols)
            if face == "+z":
                wx, wz, sx, sz = cx + off, cz + d / 2 + 0.03, 0.62, 0.06
            elif face == "-z":
                wx, wz, sx, sz = cx + off, cz - d / 2 - 0.03, 0.62, 0.06
            elif face == "-x":
                wx, wz, sx, sz = cx - w / 2 - 0.03, cz + off, 0.06, 0.62
            else:
                wx, wz, sx, sz = cx + w / 2 + 0.03, cz + off, 0.06, 0.62
            win_h = 0.85
            lit = lit01(seed0 + f * 131 + c * 17)
            if lit > lit_cut:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), (sx, win_h, sz),
                  (0.95, 0.78, 0.48), rough=0.3,
                  emissive=(1.5, 1.05, 0.55) if lit > 0.75 else (0.8, 0.6, 0.35))
            else:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), (sx, win_h, sz),
                  (0.10, 0.12, 0.16), rough=0.25, metal=0.4)


# west skyline (pink, eta left edge) — lit windows are sparse here
building("W1", -15.2, 0.5, 7, 6.2, 6, (0.68, 0.48, 0.42), 131, face="+x", lit_cut=0.72)
building("W2", -15.5, -10.5, 7, 6.8, 6, (0.66, 0.52, 0.47), 137, face="+x", lit_cut=0.72)
building("W3", -13.8, -17.5, 6, 4.6, 5, (0.60, 0.64, 0.66), 139, face="+x", lit_cut=0.66)
# north-east beige block with the balcony, and low houses toward the sea
building("N1", 11, -19.5, 8, 6.8, 6, (0.78, 0.70, 0.60), 149, face="+z", lit_cut=0.72)
building("N2", 2.0, -27, 6, 3.0, 5, (0.55, 0.50, 0.48), 151, face="+z", lit_cut=0.60)
building("N3", -5.5, -27.5, 5, 2.8, 4, (0.52, 0.48, 0.46), 157, face="+z", lit_cut=0.60)
# east and south backdrop blocks (other views / play)
building("E1", 13.5, -7, 5, 7, 7, (0.74, 0.62, 0.50), 53, face="-x")
building("E2", 13.5, 6, 5, 6, 7, (0.68, 0.64, 0.58), 67, face="-x")
building("S1", -7, 19, 9, 3.6, 4, (0.72, 0.64, 0.52), 97, face="-z")
building("S2", 6, 19.5, 8, 4.4, 4, (0.66, 0.58, 0.50), 103, face="-z")

# guaranteed lit windows + details on the hero buildings
e("WinHeroW1a", "cube", (-11.66, 3.4, 0.5), (0.06, 0.95, 0.70), (0.98, 0.82, 0.52),
  rough=0.3, emissive=(1.7, 1.15, 0.55))
e("WinHeroW1b", "cube", (-11.66, 1.7, -0.9), (0.06, 0.85, 0.62), (0.95, 0.78, 0.48),
  rough=0.3, emissive=(1.2, 0.85, 0.45))
e("WinHeroW2", "cube", (-11.96, 3.6, -10.5), (0.06, 0.95, 0.70), (0.98, 0.82, 0.52),
  rough=0.3, emissive=(1.6, 1.05, 0.5))
e("BldW1AC", "cube", (-11.62, 2.4, 2.6), (0.18, 0.55, 0.75), (0.85, 0.85, 0.83),
  rough=0.6, metal=0.3)
e("BldW1ACFan", "cube", (-11.50, 2.4, 2.6), (0.05, 0.34, 0.34), (0.13, 0.14, 0.16),
  rough=0.7)
e("WinHeroN1", "cube", (10.3, 4.7, -16.46), (0.78, 1.05, 0.06), (0.98, 0.82, 0.52),
  rough=0.3, emissive=(1.8, 1.2, 0.55))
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
BANDS = [(0.92, 0.35, 0.08), (0.94, 0.44, 0.14), (0.95, 0.51, 0.22),
         (0.92, 0.50, 0.30), (0.87, 0.45, 0.38), (0.80, 0.41, 0.45),
         (0.72, 0.38, 0.51), (0.62, 0.34, 0.56), (0.52, 0.29, 0.60),
         (0.42, 0.27, 0.59)]
for k, col in enumerate(BANDS):
    em = tuple(c * 0.75 for c in col)
    y = 2.1 + k * 4.2
    e(f"SkyN{k}", "cube", (0, y, -52), (110, 4.3, 1), col, rough=1.0, emissive=em)
    e(f"SkyS{k}", "cube", (0, y, 52), (110, 4.3, 1), col, rough=1.0, emissive=em)
    e(f"SkyW{k}", "cube", (-52, y, 0), (1, 4.3, 110), col, rough=1.0, emissive=em)
    e(f"SkyE{k}", "cube", (52, y, 0), (1, 4.3, 110), col, rough=1.0, emissive=em)
e("SunDisc", "sphere", (-27, 3.6, -44), (7.4, 7.4, 1.4), (1.0, 0.76, 0.42),
  rough=1.0, emissive=(3.6, 2.2, 0.9))
MNT = (0.22, 0.19, 0.32)
e("MtnW1", "cube", (-40, 4, -49), (30, 8, 3), MNT, rough=1.0, rot=q((0, 1, 0), 6))
e("MtnW2", "cube", (-36, 9.5, -49), (18, 5, 3), MNT, rough=1.0, rot=q((0, 1, 0), 6))
e("MtnE1", "cube", (28, 5, -49), (34, 10, 3), MNT, rough=1.0, rot=q((0, 1, 0), -5))
e("MtnE2", "cube", (24, 11.5, -49), (20, 5, 3), MNT, rough=1.0, rot=q((0, 1, 0), -5))
e("MtnC", "cube", (-8, 0.7, -50), (46, 1.4, 2), (0.28, 0.23, 0.34), rough=1.0)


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
    top = (x + lx * lean_amt, height, z + lz * lean_amt)
    elevs = (-6, -20, -34, -46, -14, -28, -40, -10, -24, -18, -36, -30, -16)
    greens = [(0.14, 0.36, 0.13), (0.19, 0.46, 0.16)]
    for k in range(13):
        yaw_deg = k * 27.7 + (k % 3) * 8
        el_deg = elevs[k]
        yaw_r, el_r = math.radians(yaw_deg), math.radians(el_deg)
        d = (math.sin(yaw_r) * math.cos(el_r), math.sin(el_r),
             math.cos(yaw_r) * math.cos(el_r))
        length = 2.2 + (k % 3) * 0.3
        p1 = tuple(top[i] + d[i] * 0.12 for i in range(3))
        p2 = tuple(top[i] + d[i] * length * 0.55 for i in range(3))
        el2_deg = el_deg - 36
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
        e(f"{tag}Frond{k}A", "cube", mid1, (0.44, 0.045, len1), col,
          rough=0.9, sss=0.3, wind=0.65, rot=rot1)
        e(f"{tag}Frond{k}B", "cube", mid2, (0.26, 0.04, len2), col,
          rough=0.9, sss=0.3, wind=0.65, rot=rot2)
    for i, (ox, oz) in enumerate(((0.16, 0.05), (-0.13, -0.1))):
        e(f"{tag}Coco{i}", "sphere", (top[0] + ox, height - 0.18, top[2] + oz),
          (0.24, 0.24, 0.24), (0.35, 0.30, 0.18), rough=0.9)


palm("PalmW", -10.8, -9.0, 6.8, lean_deg=65, lean_amt=0.7)
palm("PalmN", 1.8, -17.0, 5.8, lean_deg=-30, lean_amt=0.5)
palm("PalmNW", -9.0, -17.0, 7.4, lean_deg=20, lean_amt=0.6)
palm("PalmNE", 10.5, -15.5, 6.4, lean_deg=140, lean_amt=0.5)


def blobtree(tag, x, z, s=1.0):
    e(f"{tag}Trunk", "cube", (x, 1.1 * s, z), (0.24 * s, 2.2 * s, 0.24 * s),
      (0.40, 0.30, 0.18), rough=0.95)
    for j, (ox, oy, oz, sc) in enumerate(((0, 2.9, 0, 2.0), (0.7, 2.4, 0.4, 1.4),
                                         (-0.6, 2.5, -0.5, 1.3))):
        e(f"{tag}Leaf{j}", "sphere", (x + ox * s, oy * s, z + oz * s),
          (sc * s, sc * 0.75 * s, sc * s), (0.13, 0.34, 0.13),
          rough=0.9, sss=0.5, wind=0.5)


blobtree("LeafW", -11.5, 4.5, 1.5)      # top-left framing foliage
blobtree("LeafSW", -9.8, 13.5, 1.1)
blobtree("LeafSE", 9.8, 13.5, 1.1)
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
    lean = (8 if pose == 1 else -6 if pose == 2 else 0)
    for sgn in (-1, 1):
        lx = x + math.cos(math.radians(yaw_deg)) * sgn * 0.10
        lz = z - math.sin(math.radians(yaw_deg)) * sgn * 0.10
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

# the ball rests in the near foreground of the hero view, black patches on
BALL_POS = (4.8, 0.26, 3.0)
e("Ball", "sphere", BALL_POS, (0.50, 0.50, 0.50), (0.94, 0.93, 0.90),
  rough=0.45, sheen=0.25)
for i, d in enumerate(((0.8, 0.3, 0.5), (0.3, 0.7, 0.65), (0.65, -0.2, 0.72),
                       (0.95, -0.3, -0.1), (0.1, -0.5, 0.85), (-0.4, 0.45, 0.8))):
    dn = _norm(d)
    p = tuple(BALL_POS[k] + dn[k] * 0.215 for k in range(3))
    e(f"BallPatch{i}", "sphere", p, (0.14, 0.14, 0.14), (0.07, 0.07, 0.08),
      rough=0.5)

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

DST.write_text("\n".join(lines) + "\n")
print("wrote", DST, "entities:", len(names))
