#!/usr/bin/env python3
"""Build Worlds/sunset_street.kimia — «خیابان غروب» (Sunset Street), a
golden-hour street-football render map for the Kimia engine.

A self-contained scene built only from engine primitives (cube / plane /
sphere): wet asphalt court with painted lines and caged goals, perimeter
walls, lit buildings with emissive windows, real lamp heads (the scene
builder turns hot *Lamp*Head emissives into point lights), a clearcoat
car, stylized players and sideline fans, trees, props, puddles and a
far skyline with a low sun. Deterministic: rerunning rebuilds the same
file. Open it in the Kimia editor (`--world Worlds/sunset_street.kimia`)
or launch it as a game (`--play Worlds/sunset_street.kimia`); pair with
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
    "# profile weather 0.150000 0.300000",
    "# profile time 17.800000",
    "# profile tricks on",
    "# profile ai 0.600000",
    "# profile camera broadcast",
    "# profile rules off",
    "# profile stamina 0.250000",
    "# profile arena off",
    "# profile weapon 100 30 6.000000 17 60.000000 1.800000",
    "# profile surface asphalt",
    "# profile golden on",
]

lines = list(HEADER)
names = set()


def q(axis, deg):
    """Quaternion (x,y,z,w) for a rotation of deg degrees about axis."""
    half = math.radians(deg) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def e(name, mesh, pos, scale, color, rough=0.9, metal=0.0, rot=None,
      emissive=None, alpha=None, coat=0.0, wet=0.0, refl=0.0, sss=0.0,
      sheen=0.0, wind=0.0):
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
    lines.append(" ".join(parts))


def lit01(seed):
    """Deterministic pseudo-random 0..1 from an integer seed."""
    v = math.sin(seed * 12.9898 + 4.1414) * 43758.5453
    return v - math.floor(v)


# ---------------------------------------------------------------- ground
e("Ground", "plane", (0, 0, 0), (96, 1, 80), (0.27, 0.26, 0.25),
  rough=0.95, wet=0.5, refl=0.25)
e("Apron", "plane", (0, 0.004, 0), (19, 1, 29), (0.30, 0.29, 0.28),
  rough=0.92, wet=0.6, refl=0.30)
e("Court", "plane", (0, 0.008, 0), (13.4, 1, 24.4), (0.33, 0.32, 0.31),
  rough=0.85, wet=1.0, refl=0.38)
for i, (px, pz, sx, sz) in enumerate(((-6.2, -4.0, 3.4, 2.2),
                                      (5.4, 6.5, 2.8, 1.9),
                                      (-4.0, 9.8, 2.2, 1.5))):
    e(f"Puddle{i}", "plane", (px, 0.012, pz), (sx, 1, sz),
      (0.16, 0.17, 0.19), rough=0.12, wet=1.0, refl=0.7)

# ---------------------------------------------------------------- markings
LINE = (0.88, 0.86, 0.80)
e("LineMid", "cube", (0, 0.016, 0), (13.0, 0.02, 0.09), LINE, rough=0.9)
for side, gz in (("S", -11.0), ("N", 11.0)):
    e(f"LineGoal{side}", "cube", (0, 0.016, gz), (13.0, 0.02, 0.09), LINE, rough=0.9)
    e(f"BoxFront{side}", "cube", (0, 0.016, gz + (1.8 if side == "S" else -1.8)),
      (7.0, 0.02, 0.09), LINE, rough=0.9)
    for sgn in (-1, 1):
        e(f"BoxSide{side}{sgn}", "cube", (sgn * 3.5, 0.016, gz + (0.9 if side == "S" else -0.9)),
          (0.09, 0.02, 1.8), LINE, rough=0.9)
for sgn in (-1, 1):
    e(f"LineSide{sgn}", "cube", (sgn * 6.5, 0.016, 0), (0.09, 0.02, 22.0), LINE, rough=0.9)
    e(f"Spot{sgn}", "cube", (sgn * 6.5, 0.018, 0), (0.22, 0.025, 0.22),
      (0.95, 0.80, 0.20), rough=0.9)
for i in range(20):
    a = i / 20.0 * math.tau
    e(f"Circle{i:02d}", "cube", (math.cos(a) * 1.8, 0.016, math.sin(a) * 1.8),
      (0.09, 0.02, 0.30), (0.95, 0.80, 0.20), rough=0.9,
      rot=q((0, 1, 0), -math.degrees(a)))
e("CenterSpot", "cube", (0, 0.018, 0), (0.30, 0.025, 0.30),
  (0.95, 0.80, 0.20), rough=0.9)

# ---------------------------------------------------------------- goals
GOAL = (0.92, 0.92, 0.90)
NET = (0.88, 0.88, 0.86)
for side, gz, inward in (("S", -11.0, 1), ("N", 11.0, -1)):
    e(f"Goal{side}PostLeft", "cube", (-2.2, 0.55, gz), (0.12, 1.1, 0.12), GOAL,
      rough=0.5, metal=0.6)
    e(f"Goal{side}PostRight", "cube", (2.2, 0.55, gz), (0.12, 1.1, 0.12), GOAL,
      rough=0.5, metal=0.6)
    e(f"Goal{side}Bar", "cube", (0, 1.12, gz), (4.52, 0.10, 0.12), GOAL,
      rough=0.5, metal=0.6)
    back_z = gz + inward * 0.85
    face_z = gz + inward * 0.42
    for i, vx in enumerate((-1.8, -0.9, 0.0, 0.9, 1.8)):
        e(f"NetGoal{side}V{i}", "cube", (vx, 0.55, back_z), (0.045, 1.05, 0.045),
          NET, rough=0.6, alpha=0.55)
    for i, hy in enumerate((0.35, 0.75, 1.08)):
        e(f"NetGoal{side}H{i}", "cube", (0, hy, back_z), (4.3, 0.04, 0.04),
          NET, rough=0.6, alpha=0.55)
    e(f"NetGoal{side}Top", "cube", (0, 1.08, face_z), (4.3, 0.04, 0.85),
      NET, rough=0.6, alpha=0.35)

# ------------------------------------------------------------ perimeter cage
WALL = (0.62, 0.58, 0.52)
for sgn in (-1, 1):
    e(f"Wall_{'W' if sgn < 0 else 'E'}", "cube", (sgn * 8.2, 0.55, 0),
      (0.3, 1.1, 26.4), WALL, rough=0.95)
    e(f"Rail_{'W' if sgn < 0 else 'E'}", "cube", (sgn * 8.2, 2.35, 0),
      (0.08, 0.08, 26.4), (0.25, 0.27, 0.28), rough=0.6, metal=0.7)
    for i in range(14):
        e(f"FencePost{'W' if sgn < 0 else 'E'}{i:02d}", "cube",
          (sgn * 8.2, 1.7, -12.35 + i * 1.9), (0.07, 1.25, 0.07),
          (0.30, 0.32, 0.33), rough=0.6, metal=0.7)
for tag, gz in (("S", -13.2), ("N", 13.2)):
    e(f"Wall_{tag}", "cube", (0, 0.55, gz), (16.7, 1.1, 0.3), WALL, rough=0.95)
    e(f"Rail_{tag}", "cube", (0, 2.35, gz), (16.7, 0.08, 0.08),
      (0.25, 0.27, 0.28), rough=0.6, metal=0.7)

# ------------------------------------------------------------------ lamps
LAMP_POLE = (0.16, 0.20, 0.18)
for i, (lx, lz) in enumerate(((-7.6, -12.4), (7.6, -12.4), (-7.6, 12.4),
                              (7.6, 12.4), (-7.6, 0.0), (7.6, 0.0))):
    toward_x = -1 if lx > 0 else 1
    e(f"Lamp{i}Pole", "cube", (lx, 1.7, lz), (0.12, 3.4, 0.12), LAMP_POLE,
      rough=0.6, metal=0.6)
    e(f"Lamp{i}Arm", "cube", (lx + toward_x * 0.45, 3.38, lz), (1.0, 0.08, 0.08),
      LAMP_POLE, rough=0.6, metal=0.6)
    e(f"Lamp{i}Head", "cube", (lx + toward_x * 0.9, 3.3, lz), (0.55, 0.14, 0.3),
      (0.85, 0.80, 0.65), rough=0.4, emissive=(2.6, 1.9, 1.1))

# ---------------------------------------------------------------- buildings
def building(tag, cx, cz, w, h, d, color, seed0, face="+z", shop=False):
    e(f"Bld{tag}Body", "cube", (cx, h / 2, cz), (w, h, d), color, rough=0.92)
    e(f"Bld{tag}Roof", "cube", (cx, h + 0.12, cz), (w + 0.3, 0.24, d + 0.3),
      tuple(min(1.0, c * 0.75) for c in color), rough=0.95)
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
            if lit > 0.42:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), (sx, win_h, sz),
                  (0.95, 0.78, 0.48), rough=0.3,
                  emissive=(1.5, 1.05, 0.55) if lit > 0.6 else (0.8, 0.6, 0.35))
            else:
                e(f"Bld{tag}Win{f}_{c}", "cube", (wx, wy, wz), (sx, win_h, sz),
                  (0.10, 0.12, 0.16), rough=0.25, metal=0.4)
    if shop:
        if face == "+z":
            sp, ss = (cx, 1.05, cz + d / 2 + 0.04), (w * 0.7, 1.9, 0.08)
            gp, gs = (cx, 2.25, cz + d / 2 + 0.06), (w * 0.8, 0.42, 0.08)
        elif face == "-z":
            sp, ss = (cx, 1.05, cz - d / 2 - 0.04), (w * 0.7, 1.9, 0.08)
            gp, gs = (cx, 2.25, cz - d / 2 - 0.06), (w * 0.8, 0.42, 0.08)
        elif face == "-x":
            sp, ss = (cx - w / 2 - 0.04, 1.05, cz), (0.08, 1.9, w * 0.7)
            gp, gs = (cx - w / 2 - 0.06, 2.25, cz), (0.08, 0.42, w * 0.8)
        else:  # "+x"
            sp, ss = (cx + w / 2 + 0.04, 1.05, cz), (0.08, 1.9, w * 0.7)
            gp, gs = (cx + w / 2 + 0.06, 2.25, cz), (0.08, 0.42, w * 0.8)
        e(f"Bld{tag}Shop", "cube", sp, ss, (1.0, 0.82, 0.55), rough=0.35,
          emissive=(1.1, 0.85, 0.5))
        e(f"Bld{tag}Sign", "cube", gp, gs, (0.75, 0.20, 0.16), rough=0.5,
          emissive=(0.55, 0.14, 0.10))


building("N1", -11, -20, 8, 13, 5, (0.72, 0.58, 0.46), 11, face="+z")
building("N2", -2.5, -21, 7, 16, 5, (0.66, 0.60, 0.55), 23, face="+z")
building("N3", 6.5, -20, 8, 11, 5, (0.78, 0.66, 0.52), 37, face="+z")
building("N4", 14.5, -21, 6, 14, 5, (0.60, 0.56, 0.54), 41, face="+z")
building("E1", 13.5, -7, 5, 7, 7, (0.74, 0.62, 0.50), 53, face="-x", shop=True)
building("E2", 13.5, 6, 5, 6, 7, (0.68, 0.64, 0.58), 67, face="-x", shop=True)
building("W1", -13.5, -6, 5, 8, 7, (0.70, 0.60, 0.48), 71, face="+x", shop=True)
building("W2", -13.5, 7, 5, 5.5, 7, (0.76, 0.68, 0.56), 83, face="+x")
building("S1", -7, 19, 9, 3.6, 4, (0.72, 0.64, 0.52), 97, face="-z")
building("S2", 6, 19.5, 8, 4.4, 4, (0.66, 0.58, 0.50), 103, face="-z", shop=True)

# ------------------------------------------------------------ skyline / sky
for i, (mx, mz, mw, mh) in enumerate(((-26, -46, 26, 9), (2, -52, 34, 12),
                                      (28, -44, 24, 8))):
    e(f"Mtn{i}", "cube", (mx, mh / 2, mz), (mw, mh, 8), (0.38, 0.44, 0.52),
      rough=1.0)
e("SunDisc", "sphere", (17, 11, -58), (5.0, 5.0, 1.2), (1.0, 0.82, 0.55),
  rough=1.0, emissive=(3.2, 2.2, 1.1))
for ci, (cx2, cy2, cz2) in enumerate(((-30, 20, -70), (4, 24, -78), (38, 19, -66))):
    for j, (ox, oy, sx) in enumerate(((0, 0, 15), (-9, -1.2, 9), (10, -0.8, 10))):
        e(f"Cloud{ci}{j}", "sphere", (cx2 + ox, cy2 + oy, cz2), (sx, 3.2, 6),
          (0.97, 0.95, 0.94), rough=1.0, emissive=(0.30, 0.28, 0.26))

# -------------------------------------------------------------------- trees
for i, (tx, tz) in enumerate(((-9.6, -14.6), (9.6, -14.6), (-9.6, 14.6),
                              (9.6, 14.6), (-10.2, 2.0), (10.2, -3.0))):
    e(f"Tree{i}Trunk", "cube", (tx, 1.1, tz), (0.22, 2.2, 0.22),
      (0.40, 0.30, 0.18), rough=0.95)
    e(f"Tree{i}Leaf0", "sphere", (tx, 2.9, tz), (2.0, 1.5, 2.0),
      (0.16, 0.46, 0.18), rough=0.9, sss=0.5, wind=0.55)
    e(f"Tree{i}Leaf1", "sphere", (tx + 0.7, 2.4, tz + 0.4), (1.4, 1.1, 1.4),
      (0.20, 0.52, 0.22), rough=0.9, sss=0.5, wind=0.45)
    e(f"Tree{i}Leaf2", "sphere", (tx - 0.6, 2.5, tz - 0.5), (1.3, 1.0, 1.3),
      (0.13, 0.42, 0.16), rough=0.9, sss=0.5, wind=0.45)

# ------------------------------------------------------------------ the car
CAR = (0.62, 0.10, 0.10)
e("CarBody", "cube", (10.6, 0.62, -4.5), (1.8, 0.62, 4.3), CAR,
  rough=0.32, metal=0.25, coat=1.0)
e("CarHood", "cube", (10.6, 0.86, -6.1), (1.66, 0.18, 1.1),
  tuple(c * 1.08 for c in CAR), rough=0.3, metal=0.25, coat=1.0)
e("CarCabin", "cube", (10.6, 1.18, -4.1), (1.62, 0.55, 2.0),
  (0.09, 0.11, 0.16), rough=0.18, metal=0.5, refl=0.3)
e("CarRoof", "cube", (10.6, 1.48, -4.1), (1.5, 0.07, 1.7), CAR,
  rough=0.3, metal=0.25, coat=1.0)
for i, (wx, wz) in enumerate(((9.78, -5.9), (11.42, -5.9), (9.78, -3.1), (11.42, -3.1))):
    e(f"CarWheel{i}", "sphere", (wx, 0.34, wz), (0.34, 0.68, 0.68),
      (0.05, 0.05, 0.06), rough=0.95)
    e(f"CarHub{i}", "cube", (wx + (0.19 if wx > 10.6 else -0.19), 0.34, wz),
      (0.06, 0.3, 0.3), (0.75, 0.76, 0.78), rough=0.35, metal=0.9)
for sgn in (-1, 1):
    e(f"CarHead{sgn}", "cube", (10.6 + sgn * 0.55, 0.72, -6.68), (0.42, 0.16, 0.06),
      (1.0, 0.95, 0.8), rough=0.25, emissive=(2.2, 1.9, 1.2))
    e(f"CarTail{sgn}", "cube", (10.6 + sgn * 0.55, 0.72, -2.32), (0.42, 0.14, 0.06),
      (0.8, 0.08, 0.06), rough=0.3, emissive=(1.4, 0.15, 0.1))
    e(f"CarMirror{sgn}", "cube", (10.6 + sgn * 0.95, 1.22, -5.05), (0.16, 0.12, 0.06),
      (0.2, 0.2, 0.22), rough=0.4, metal=0.5)
e("CarBumperF", "cube", (10.6, 0.42, -6.72), (1.84, 0.22, 0.12),
  (0.16, 0.16, 0.18), rough=0.6, metal=0.4)
e("CarBumperR", "cube", (10.6, 0.42, -2.28), (1.84, 0.22, 0.12),
  (0.16, 0.16, 0.18), rough=0.6, metal=0.4)

# ------------------------------------------------------------- people figures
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


# sideline fans (Fan1..6 get the goal-jump FX if this map is ever played)
for i in range(6):
    side = -1 if i % 2 == 0 else 1
    fx = side * 7.55
    fz = -6.0 + (i // 2) * 4.5 + (0.8 if i % 2 else 0.0)
    figure(f"Fan{i + 1}", fx, fz, -90 if side < 0 else 90,
           SHIRTS[i % len(SHIRTS)], SKIN[i % len(SKIN)], pose=i % 3)
# posed players on the pitch (two kits)
for i, (px, pz, yaw2, pose) in enumerate(((-1.6, -3.2, 180, 1), (1.8, -5.2, 165, 0),
                                          (-2.4, 4.6, 0, 2), (2.6, 6.4, -15, 0),
                                          (-2.0, 1.8, 90, 1), (-0.8, -8.0, 180, 0))):
    shirt = (0.85, 0.22, 0.18) if i < 3 else (0.18, 0.32, 0.85)
    figure(f"PlayerFig{i + 1}", px, pz, yaw2, shirt, SKIN[i % len(SKIN)], pose=pose)

e("Ball", "sphere", (0, 0.22, 0), (0.44, 0.44, 0.44), (0.94, 0.93, 0.90),
  rough=0.45, sheen=0.25)

# ---------------------------------------------------------------------- props
for i, (cx3, cz3, cy3, col) in enumerate(((-9.4, 5.0, 0.3, (0.72, 0.55, 0.32)),
                                         (-9.4, 5.0, 0.88, (0.62, 0.48, 0.30)),
                                         (-8.75, 5.25, 0.28, (0.55, 0.45, 0.28)),
                                         (9.7, 10.8, 0.3, (0.70, 0.52, 0.30)))):
    e(f"Crate{i}", "cube", (cx3, cy3, cz3), (0.58, 0.56, 0.58), col, rough=0.95)
for i, (bx, bz, col) in enumerate(((-9.5, -8.0, (0.15, 0.45, 0.25)),
                                   (9.5, 8.5, (0.15, 0.30, 0.70)),
                                   (-9.5, 11.0, (0.55, 0.55, 0.55)))):
    e(f"Bin{i}", "cube", (bx, 0.45, bz), (0.55, 0.9, 0.55), col, rough=0.8, metal=0.3)
    e(f"Bin{i}Lid", "cube", (bx, 0.95, bz), (0.62, 0.09, 0.62),
      tuple(c * 0.8 for c in col), rough=0.7, metal=0.3)
for i, (nx, nz, yaw3) in enumerate(((-7.4, -2.0, 90), (7.4, 3.5, -90))):
    e(f"Bench{i}Seat", "cube", (nx, 0.48, nz), (0.45, 0.08, 2.2),
      (0.45, 0.32, 0.18), rough=0.9, rot=q((0, 1, 0), yaw3))
    e(f"Bench{i}Back", "cube", (nx + (0.28 if nx < 0 else -0.28), 0.82, nz),
      (0.07, 0.5, 2.2), (0.45, 0.32, 0.18), rough=0.9, rot=q((0, 1, 0), yaw3))
# kiosk south-west corner (Lamp.CompanionHead becomes a real point light)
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
# posters + graffiti on the cage walls
POSTERS = [(0.85, 0.20, 0.45), (0.95, 0.55, 0.10), (0.15, 0.55, 0.75), (0.20, 0.70, 0.30)]
for i, (px2, py2, pz2, vertical) in enumerate(((-8.02, 1.7, -5.0, True),
                                               (-8.02, 1.7, 6.0, True),
                                               (8.02, 1.7, -2.0, True),
                                               (8.02, 1.7, 9.0, True),
                                               (-4.0, 1.6, -13.02, False),
                                               (4.5, 1.6, -13.02, False))):
    sc = (0.05, 1.3, 1.0) if vertical else (1.5, 1.2, 0.05)
    e(f"Poster{i}", "cube", (px2, py2, pz2), sc, POSTERS[i % len(POSTERS)], rough=0.85)
GRAFFITI = [(0.15, 0.60, 0.80), (0.90, 0.75, 0.15), (0.85, 0.30, 0.55), (0.25, 0.75, 0.35)]
for i in range(10):
    gx = -6.5 + i * 1.45
    e(f"Graffiti{i:02d}", "cube", (gx, 0.45 + (i % 3) * 0.16, -13.38),
      (0.8 + (i * 37 % 40) / 100.0, 0.16, 0.04), GRAFFITI[i % len(GRAFFITI)], rough=0.8)
# foreground framing props (south-east, near the default camera side)
for i, (bx5, bz5, by5, col) in enumerate(((7.6, 11.8, 0.3, (0.70, 0.52, 0.30)),
                                          (7.6, 11.8, 0.88, (0.60, 0.46, 0.28)),
                                          (8.35, 12.15, 0.28, (0.52, 0.42, 0.26)))):
    e(f"FgCrate{i}", "cube", (bx5, by5, bz5), (0.58, 0.56, 0.58), col, rough=0.95)
e("FgBin", "cube", (6.9, 0.45, 12.6), (0.55, 0.9, 0.55), (0.15, 0.45, 0.25),
  rough=0.8, metal=0.3)
# corner flags with wind-cloth
for i, (fx2, fz2) in enumerate(((-6.5, -11.0), (6.5, -11.0), (-6.5, 11.0), (6.5, 11.0))):
    e(f"CornerFlag{i}Pole", "cube", (fx2, 0.75, fz2), (0.05, 1.5, 0.05),
      (0.85, 0.75, 0.20), rough=0.5, metal=0.4)
    e(f"CornerFlag{i}Cloth", "cube", (fx2 + (0.26 if fx2 < 0 else -0.26), 1.32, fz2),
      (0.5, 0.34, 0.03), (0.20, 0.55, 0.25) if i % 2 else (0.90, 0.75, 0.15),
      rough=0.85, sheen=0.4, wind=0.9)

DST.write_text("\n".join(lines) + "\n")
print("wrote", DST, "entities:", len(names))
