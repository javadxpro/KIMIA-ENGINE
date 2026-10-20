#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generates Worlds/kooche_abuzar.kimia — «کوی ابوذر», the home of
«فوتبال خیابونی ایران».

One big, detailed alley: the street court where the match is played AND the
curbs where the online lobby seats its kids, framed by apartment blocks with
lit windows at dusk, lamps, trees, parked cars, a tea house and a bazaar
arch. Everything is engine primitives with materials — no asset pack needed —
so the whole game (lobby, match, golden goal, wind, wet asphalt) is playable
and testable TODAY; selected street and ball textures from the IFS asset pack
are included locally and loaded by the WebGL build.

Run:  python3 Tools/gen_kooche.py   (writes Worlds/kooche_abuzar.kimia)
The output is deterministic: the same bytes every run.
"""

import math

LINES = []


def emit(line):
    LINES.append(line)


def f(v):
    return "%.6f" % v


def quat_y(degrees):
    """Quaternion for a rotation about Y (the map only needs this and X)."""
    a = math.radians(degrees) * 0.5
    return (0.0, math.sin(a), 0.0, math.cos(a))


def quat_x(degrees):
    a = math.radians(degrees) * 0.5
    return (math.sin(a), 0.0, 0.0, math.cos(a))


class Entity:
    def __init__(self, name, mesh, pos, scale):
        self.name = name
        self.mesh = mesh  # cube | plane | sphere
        self.pos = pos
        self.scale = scale
        self.rot = None
        self.color = None
        self.texture = None
        self.rough = None
        self.metal = None
        self.emissive = None
        self.alpha = None
        self.tags = []
        self.body = None  # (kind, mass, friction, restitution, radius)
        self.sounds = []  # (name, trigger, volume)
        self.says = []    # (line, trigger, volume, hold)

    def write(self):
        parts = ['e "%s"' % self.name, "mesh", self.mesh]
        if self.rot is not None:
            parts += ["rot", f(self.rot[0]), f(self.rot[1]), f(self.rot[2]), f(self.rot[3])]
        parts += ["pos", f(self.pos[0]), f(self.pos[1]), f(self.pos[2])]
        parts += ["scale", f(self.scale[0]), f(self.scale[1]), f(self.scale[2])]
        if self.color is not None:
            parts += ["color", f(self.color[0]), f(self.color[1]), f(self.color[2])]
        if self.texture is not None:
            parts += ["texture", self.texture]
        if self.rough is not None:
            parts += ["rough", f(self.rough)]
        if self.metal is not None:
            parts += ["metal", f(self.metal)]
        if self.emissive is not None:
            parts += ["emissive", f(self.emissive[0]), f(self.emissive[1]), f(self.emissive[2])]
        if self.alpha is not None:
            parts += ["alpha", f(self.alpha)]
        for tag in self.tags:
            parts += ["tag", tag]
        if self.body is not None:
            parts += ["body", self.body[0], f(self.body[1]), f(self.body[2]), f(self.body[3]),
                      f(self.body[4])]
        for (sound, trigger, volume) in self.sounds:
            parts += ["sound", sound, trigger, f(volume)]
        for (line, trigger, volume, hold) in self.says:
            parts += ['say "%s"' % line, trigger, f(volume), f(hold)]
        emit(" ".join(parts))


def box(name, pos, scale, color, rough=0.85, metal=0.0, emissive=None, body=None,
        rot=None, tags=(), alpha=None, says=(), sounds=(), texture=None):
    e = Entity(name, "cube", pos, scale)
    e.color = color
    e.texture = texture
    e.rough = rough
    e.metal = metal
    e.emissive = emissive
    e.body = body
    e.rot = rot
    e.tags = list(tags)
    e.alpha = alpha
    e.says = list(says)
    e.sounds = list(sounds)
    e.write()
    return e


def sphere(name, pos, scale, color, rough=0.85, metal=0.0, emissive=None, body=None,
           says=(), sounds=(), texture=None):
    e = Entity(name, "sphere", pos, scale)
    e.color = color
    e.texture = texture
    e.rough = rough
    e.metal = metal
    e.emissive = emissive
    e.body = body
    e.says = list(says)
    e.sounds = list(sounds)
    e.write()
    return e


def plane(name, pos, scale, color, rough=0.95, texture=None):
    e = Entity(name, "plane", pos, scale)
    e.color = color
    e.texture = texture
    e.rough = rough
    e.write()
    return e


# ---------------------------------------------------------------- palette ---
ASPHALT = (0.16, 0.16, 0.18)
COURT = (0.26, 0.25, 0.24)
STONE = (0.62, 0.58, 0.52)
CURB = (0.72, 0.70, 0.66)
LINE = (0.82, 0.82, 0.78)
BRICK = (0.52, 0.27, 0.18)
BRICK_DARK = (0.42, 0.22, 0.15)
PAINT = (0.55, 0.76, 0.73)          # the turquoise band on the alley walls
WHITE = (0.92, 0.92, 0.90)
WOOD = (0.36, 0.24, 0.14)
WOOD_LIGHT = (0.55, 0.40, 0.24)
METAL = (0.55, 0.56, 0.58)
DARK_METAL = (0.25, 0.26, 0.28)
GLASS = (0.08, 0.11, 0.14)
LIT = (2.2, 1.6, 0.9)               # emissive windows at dusk
LAMP = (2.6, 1.9, 1.1)
SIGN_COLORS = [(2.0, 0.5, 0.3), (0.4, 1.6, 0.9), (1.9, 1.4, 0.4), (0.5, 0.9, 1.9)]
PLASTERS = [
    (0.74, 0.57, 0.36), (0.76, 0.52, 0.43), (0.80, 0.70, 0.52),
    (0.47, 0.70, 0.68), (0.62, 0.38, 0.30), (0.83, 0.64, 0.40),
]
FOLIAGE = [(0.18, 0.42, 0.16), (0.22, 0.50, 0.20), (0.28, 0.55, 0.22)]
SHIRTS = [(0.85, 0.30, 0.25), (0.30, 0.45, 0.85), (0.90, 0.75, 0.30),
          (0.35, 0.70, 0.45), (0.75, 0.45, 0.70), (0.90, 0.55, 0.25)]

# --------------------------------------------------------------- profile ----
# The game's numbers travel WITH the map (a .kimia carries its profile): the
# tuned «کوی ابوذر» — 5v5, five minutes, tricks, broadcast camera, a light
# alley wind, damp asphalt, and گلِ طلایی when the clock dies on a draw.
PROFILE_LINES = [
    "name street",
    "title فوتبال خیابونی ایران: کوی ابوذر",
    "field 24.000000 13.000000",
    "environment asphalt",
    "player speed 5.000000 jump 1.800000",
    "ball fantasy choice off",
    "kick 3.000000 0.600000 2.000000",
    "mode kick",
    "scoring gate",
    "par 3",
    "wind 1.200000 0.350000",
    "team 5",
    "match 300.000000",
    "weather 0.150000 0.300000",
    "time 17.000000",
    "tricks on",
    "ai 0.600000",
    "camera broadcast",
    "rules off",
    "stamina 0.250000",
    "arena off",
    "weapon 100 30 6.000000 17 60.000000 1.800000",
    "surface asphalt",
    "golden on",
]

HALF_X = 6.5    # the court's half width (profile fieldWidth / 2)
HALF_Z = 12.0   # the court's half length
GOAL_Z = 11.0   # the goal lines sit inside the boards, like the street wants


def goal_group(prefix, z, facing):
    """A street goal: white posts + bar (physics by name), a slat net, flags."""
    x = 2.2
    box("%sPostLeft" % prefix, (-x, 0.55, z), (0.12, 1.1, 0.12), WHITE, 0.5,
        body=("static", 0, 0.6, 0.6, 0))
    box("%sPostRight" % prefix, (x, 0.55, z), (0.12, 1.1, 0.12), WHITE, 0.5,
        body=("static", 0, 0.6, 0.6, 0))
    box("%sBar" % prefix, (0, 1.12, z), (4.52, 0.10, 0.12), WHITE, 0.5,
        body=("static", 0, 0.6, 0.6, 0))
    # the net: pale slats in a shallow box behind the line
    back = z + facing * 0.85
    for i, dx in enumerate([-1.8, -0.9, 0.0, 0.9, 1.8]):
        box("Net%sV%d" % (prefix, i), (dx, 0.55, (z + back) * 0.5), (0.045, 1.05, 0.045),
            (0.88, 0.88, 0.86), 0.6, alpha=0.55)
    for i, yy in enumerate([0.35, 0.75, 1.08]):
        box("Net%sH%d" % (prefix, i), (0, yy, back), (4.3, 0.04, 0.04),
            (0.88, 0.88, 0.86), 0.6, alpha=0.55)
    box("Net%sTop" % prefix, (0, 1.08, (z + back) * 0.5), (4.3, 0.04, 0.9),
        (0.88, 0.88, 0.86), 0.6, alpha=0.35)
    # a little flag on each post
    box("Flag%sL" % prefix, (-x, 1.35, z), (0.02, 0.5, 0.02), DARK_METAL, 0.6)
    box("Flag%sLC" % prefix, (-x, 1.55, z + facing * 0.12), (0.26, 0.16, 0.02),
        SIGN_COLORS[0], 0.7)
    box("Flag%sR" % prefix, (x, 1.35, z), (0.02, 0.5, 0.02), DARK_METAL, 0.6)
    box("Flag%sRC" % prefix, (x, 1.55, z + facing * 0.12), (0.26, 0.16, 0.02),
        SIGN_COLORS[1], 0.7)


def court_markings():
    plane("Court", (0, 0.006, 0), (13.4, 1.0, 24.4), COURT,
          texture="assets/ifs/abuzar_asphalt_albedo.png")
    y = 0.014
    t = 0.09
    box("LineMid", (0, y, 0), (13.0, 0.02, t), LINE, 0.9)
    box("LineGoalS", (0, y, -GOAL_Z), (13.0, 0.02, t), LINE, 0.9)
    box("LineGoalN", (0, y, GOAL_Z), (13.0, 0.02, t), LINE, 0.9)
    box("LineTouchW", (-HALF_X, y, 0), (t, 0.02, 23.0), LINE, 0.9)
    box("LineTouchE", (HALF_X, y, 0), (t, 0.02, 23.0), LINE, 0.9)
    # the centre circle, sixteen honest segments
    radius = 2.3
    seg = 2 * math.pi * radius / 16 * 0.92
    for i in range(16):
        a = i * 22.5
        rad = math.radians(a)
        box("Circle%02d" % i,
            (math.sin(rad) * radius, y, math.cos(rad) * radius),
            (seg, 0.02, t), LINE, 0.9, rot=quat_y(a))
    sphere("CenterSpot", (0, y, 0), (0.16, 0.02, 0.16), LINE)
    sphere("SpotS", (0, y, -GOAL_Z + 4.5), (0.12, 0.02, 0.12), LINE)
    sphere("SpotN", (0, y, GOAL_Z - 4.5), (0.12, 0.02, 0.12), LINE)
    # penalty boxes and goal boxes, as line pieces
    for side, zline, spot in (("S", -GOAL_Z, -GOAL_Z + 4.5), ("N", GOAL_Z, GOAL_Z - 4.5)):
        box("Box%sFront" % side, (0, y, zline + (2.6 if side == "S" else -2.6)),
            (9.0, 0.02, t), LINE, 0.9)
        box("Box%sW" % side, (-4.5, y, zline + (1.3 if side == "S" else -1.3)),
            (t, 0.02, 2.6), LINE, 0.9)
        box("Box%sE" % side, (4.5, y, zline + (1.3 if side == "S" else -1.3)),
            (t, 0.02, 2.6), LINE, 0.9)
        box("PenaltyBox%sFront" % side, (0, y, zline + (1.1 if side == "S" else -1.1)),
            (5.0, 0.02, t), LINE, 0.9)


def building(tag, x0, x1, z0, z1, height, color, seed):
    """One apartment block: plaster slab, window grid (some lit), shops,
    balconies, and a roof full of tanks and dishes."""
    w = x1 - x0
    d = z1 - z0
    cx = (x0 + x1) * 0.5
    cz = (z0 + z1) * 0.5
    box("%sBody" % tag, (cx, height * 0.5, cz), (w, height, d), color, 0.88)
    # the street face: which side looks at the court
    face_x = x0 if cx > 0 else x1
    look = -1.0 if cx > 0 else 1.0
    floors = max(2, int((height - 3.0) / 3.0))
    cols = max(2, int(d / 2.1))
    for fl in range(floors):
        yy = 3.2 + fl * 3.0
        if yy + 1.0 > height:
            break
        for c in range(cols):
            zz = z0 + (c + 0.5) * d / cols
            lit = (seed * 7 + fl * 3 + c * 5) % 10 < 4
            box("%sWin%d%d" % (tag, fl, c), (face_x + look * 0.06, yy, zz),
                (0.10, 1.15, 1.0), GLASS, 0.25, metal=0.55, emissive=LIT if lit else None)
            box("%sWinF%d%d" % (tag, fl, c), (face_x + look * 0.10, yy, zz),
                (0.06, 1.35, 1.2), (0.85, 0.80, 0.72), 0.8)
        # a balcony on some floors
        if (seed + fl) % 2 == 0:
            bzc = z0 + 0.18 * d
            box("%sBal%d" % (tag, fl), (face_x + look * 0.55, yy - 0.75, bzc),
                (1.1, 0.10, 2.2), STONE, 0.85)
            box("%sBalR%d" % (tag, fl), (face_x + look * 1.05, yy - 0.35, bzc),
                (0.06, 0.7, 2.2), DARK_METAL, 0.6, metal=0.6)
    # shops at street level
    shops = max(1, int(d / 3.4))
    for s in range(shops):
        zz = z0 + (s + 0.5) * d / shops
        box("%sShop%d" % (tag, s), (face_x + look * 0.05, 1.35, zz), (0.12, 2.1, 2.4),
            (0.10, 0.10, 0.12), 0.7)
        for k in range(4):
            box("%sShut%d%d" % (tag, s, k), (face_x + look * 0.10, 0.35 + k * 0.5, zz),
                (0.08, 0.22, 2.3), METAL, 0.55, metal=0.5)
        sign = SIGN_COLORS[(seed + s) % len(SIGN_COLORS)]
        box("%sSign%d" % (tag, s), (face_x + look * 0.16, 2.75, zz), (0.10, 0.5, 2.2),
            (0.05, 0.05, 0.05), 0.5, emissive=sign)
        # a door between the shops
        box("%sDoor%d" % (tag, s), (face_x + look * 0.06, 1.0, zz + 1.35),
            (0.10, 2.0, 0.9), WOOD, 0.75)
        box("%sStep%d" % (tag, s), (face_x + look * 0.35, 0.06, zz + 1.35),
            (0.7, 0.12, 1.1), STONE, 0.9)
    # the roof world: parapet, tank, dish, AC
    box("%sParapetF" % tag, (face_x, height + 0.25, cz), (0.25, 0.5, d), color, 0.85)
    box("%sParapetB" % tag, (x1 + x0 - face_x, height + 0.25, cz), (0.25, 0.5, d), color, 0.85)
    box("%sParapetL" % tag, (cx, height + 0.25, z0), (w, 0.5, 0.25), color, 0.85)
    box("%sParapetR" % tag, (cx, height + 0.25, z1), (w, 0.5, 0.25), color, 0.85)
    tank_z = z0 + d * 0.25
    box("%sTank" % tag, (cx, height + 0.85, tank_z), (1.1, 1.2, 1.1), METAL, 0.55, metal=0.75)
    box("%sTankL" % tag, (cx, height + 0.25, tank_z), (0.12, 0.5, 0.12), DARK_METAL, 0.6)
    dish_z = z0 + d * 0.7
    box("%sDishArm" % tag, (cx, height + 0.7, dish_z), (0.10, 1.0, 0.10), DARK_METAL, 0.6)
    box("%sDish" % tag, (cx, height + 1.35, dish_z), (1.0, 0.10, 1.0), (0.85, 0.85, 0.86),
        0.4, metal=0.8, rot=quat_x(-28.0))
    box("%sAC" % tag, (face_x - look * 0.45, height - 1.2, z0 + d * 0.5),
        (0.7, 0.5, 0.9), (0.75, 0.75, 0.78), 0.6, metal=0.4)


def tree(tag, x, z):
    box("%sTrunk" % tag, (x, 0.9, z), (0.22, 1.8, 0.22), (0.32, 0.22, 0.13), 0.9)
    for i, (dx, dy, dz, r) in enumerate(
            [(0, 2.3, 0, 1.0), (-0.55, 1.95, 0.25, 0.75), (0.5, 2.0, -0.3, 0.8)]):
        sphere("%sLeaf%d" % (tag, i), (x + dx, dy, z + dz), (r, r * 0.8, r),
               FOLIAGE[i % len(FOLIAGE)], 0.9)


def lamp(tag, x, z, toward):
    box("%sPole" % tag, (x, 1.9, z), (0.11, 3.8, 0.11), DARK_METAL, 0.55, metal=0.7,
        body=("static", 0, 0.6, 0.5, 0))
    box("%sArm" % tag, (x + toward * 0.55, 3.75, z), (1.1, 0.08, 0.08), DARK_METAL, 0.55,
        metal=0.7, rot=quat_y(0))
    box("%sHead" % tag, (x + toward * 1.05, 3.62, z), (0.55, 0.14, 0.30), (0.12, 0.12, 0.12),
        0.5, emissive=LAMP)


def car(tag, x, z, color, yaw):
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))

    def place(name, dx, dy, dz, scale, col, rough=0.6, metal=0.0, glass=False):
        box(name, (x + dx * c - dz * s, dy, z + dx * s + dz * c), scale, col,
            0.2 if glass else rough, 0.5 if glass else metal, rot=quat_y(yaw))

    place("%sBody" % tag, 0, 0.55, 0, (1.75, 0.55, 3.6), color, 0.45, 0.35)
    place("%sCabin" % tag, 0, 1.05, -0.15, (1.55, 0.55, 1.9), color, 0.45, 0.35)
    place("%sGlass" % tag, 0, 1.10, -0.15, (1.48, 0.42, 1.82), GLASS, glass=True)
    for i, (dx, dz) in enumerate([(-0.85, 1.15), (0.85, 1.15), (-0.85, -1.15), (0.85, -1.15)]):
        place("%sWheel%d" % (tag, i), dx, 0.32, dz, (0.28, 0.62, 0.62), (0.08, 0.08, 0.09), 0.9)


def spectator(tag, x, z, shirt, saying=None, sound=None):
    box("%sBody" % tag, (x, 0.62, z), (0.42, 0.85, 0.26), shirt, 0.85)
    sphere("%sHead" % tag, (x, 1.28, z), (0.21, 0.24, 0.21), (0.78, 0.62, 0.50), 0.8,
           says=[saying] if saying else (), sounds=[sound] if sound else ())


def main():
    emit("# KIMIA scene v1")
    emit("# world name KoocheAbuzar")
    for line in PROFILE_LINES:
        emit("# profile " + line)

    # ---- the ground and the street ------------------------------------
    plane("Ground", (0, 0, 0), (72.0, 1.0, 60.0), ASPHALT)
    court_markings()
    for name, pos, scale in (
            ("SidewalkW", (-7.45, 0.055, 0), (1.7, 0.11, 27.5)),
            ("SidewalkE", (7.45, 0.055, 0), (1.7, 0.11, 27.5)),
            ("SidewalkS", (0, 0.055, -14.2), (16.5, 0.11, 1.6)),
            ("SidewalkN", (0, 0.055, 14.2), (16.5, 0.11, 1.6))):
        box(name, pos, scale, STONE, 0.92, texture="assets/ifs/abuzar_sidewalk_albedo.png")
    box("CurbW", (-6.62, 0.10, 0), (0.16, 0.2, 27.5), CURB, 0.9)
    box("CurbE", (6.62, 0.10, 0), (0.16, 0.2, 27.5), CURB, 0.9)

    # ---- the boards: the alley walls ---------------------------------
    box("Wall_N", (0, 2.2, 12.75), (17.8, 4.4, 0.55), BRICK, 0.92,
        body=("static", 0, 0.7, 0.55, 0))
    box("Wall_S", (0, 2.2, -12.75), (17.8, 4.4, 0.55), BRICK, 0.92,
        body=("static", 0, 0.7, 0.55, 0))
    box("Wall_E", (8.35, 2.2, 0), (0.55, 4.4, 26.0), BRICK_DARK, 0.92,
        body=("static", 0, 0.7, 0.55, 0))
    box("Wall_W", (-8.35, 2.2, 0), (0.55, 4.4, 26.0), BRICK, 0.92,
        body=("static", 0, 0.7, 0.55, 0))
    for name, pos, scale in (
            ("Band_N", (0, 0.55, 12.42), (17.6, 1.1, 0.06)),
            ("Band_S", (0, 0.55, -12.42), (17.6, 1.1, 0.06)),
            ("Band_E", (8.02, 0.55, 0), (0.06, 1.1, 25.8)),
            ("Band_W", (-8.02, 0.55, 0), (0.06, 1.1, 25.8))):
        box(name, pos, scale, PAINT, 0.8)

    # ---- goals at both ends ------------------------------------------
    goal_group("GoalS", -GOAL_Z, -1.0)
    goal_group("GoalN", GOAL_Z, 1.0)

    # ---- the apartment blocks ----------------------------------------
    building("BldSW", -15.0, -8.7, -13.5, -3.5, 12.5, PLASTERS[0], 1)
    building("BldSW2", -15.0, -8.7, -3.2, 7.5, 9.5, PLASTERS[1], 2)
    building("BldSW3", -15.0, -8.7, 7.8, 16.5, 14.0, PLASTERS[2], 3)
    building("BldSE", 8.7, 15.0, -15.5, -5.0, 11.0, PLASTERS[3], 4)
    building("BldSE2", 8.7, 15.0, -4.7, 5.5, 13.5, PLASTERS[4], 5)
    building("BldSE3", 8.7, 15.0, 5.8, 15.5, 10.0, PLASTERS[5], 6)
    building("BldN1", -8.0, -1.0, 16.6, 22.5, 12.0, PLASTERS[1], 7)
    building("BldN2", 1.0, 8.0, 16.6, 22.5, 9.5, PLASTERS[2], 8)
    building("BldS1", -8.0, -1.5, -22.5, -16.6, 10.5, PLASTERS[3], 9)
    building("BldS2", 1.5, 8.5, -22.5, -16.6, 13.0, PLASTERS[0], 10)

    # ---- the bazaar arch on the north wall ---------------------------
    box("BazaarPillarL", (-2.6, 2.6, 12.45), (0.9, 5.2, 0.9), PAINT, 0.85,
        body=("static", 0, 0.7, 0.5, 0))
    box("BazaarPillarR", (2.6, 2.6, 12.45), (0.9, 5.2, 0.9), PAINT, 0.85,
        body=("static", 0, 0.7, 0.5, 0))
    box("BazaarLintel", (0, 5.0, 12.45), (6.1, 0.75, 0.9), BRICK_DARK, 0.85)
    box("BazaarBand", (0, 4.25, 12.30), (5.2, 0.55, 0.12), (0.20, 0.55, 0.58), 0.45,
        emissive=(0.15, 0.35, 0.38))
    for i, dx in enumerate([-1.3, 1.3]):
        box("BazaarLampC%d" % i, (dx, 4.35, 11.9), (0.06, 0.8, 0.06), DARK_METAL, 0.6)
        sphere("BazaarLamp%d" % i, (dx, 3.85, 11.9), (0.22, 0.26, 0.22), (0.15, 0.12, 0.10),
               0.5, emissive=LAMP)

    # ---- lamps, trees, cars, tea house -------------------------------
    for i, z in enumerate([-9.0, -3.0, 3.0, 9.0]):
        lamp("LampW%d" % i, -7.9, z, 1.0)
        lamp("LampE%d" % i, 7.9, z, -1.0)
    for i, (x, z) in enumerate([(-7.3, -11.0), (-7.3, -5.0), (-7.3, 6.5), (-7.3, 11.5),
                                (7.3, -11.5), (7.3, -6.5), (7.3, 5.0), (7.3, 11.0)]):
        tree("Tree%d" % i, x, z)
    car("Car1", -3.6, -15.3, (0.72, 0.16, 0.14), 90.0)
    car("Car2", 3.2, -15.6, (0.85, 0.85, 0.88), 82.0)
    car("Car3", 9.6, -18.5, (0.16, 0.30, 0.55), 0.0)

    # چایخونه: the tea terrace in the south-west corner
    box("TeaFloor", (-11.2, 0.14, -6.0), (5.2, 0.28, 6.0), (0.60, 0.52, 0.42), 0.9,
        body=("static", 0, 0.8, 0.3, 0))
    box("TeaCounter", (-12.6, 0.55, -6.0), (1.4, 1.1, 4.4), WOOD, 0.8,
        body=("static", 0, 0.7, 0.4, 0))
    box("TeaSamovar", (-12.6, 1.35, -6.0), (0.55, 0.75, 0.55), METAL, 0.35, metal=0.9,
        emissive=(0.9, 0.55, 0.25))
    box("TeaShelf", (-13.2, 1.9, -6.0), (0.5, 0.12, 3.6), WOOD_LIGHT, 0.8)
    for i, zz in enumerate([-7.6, -6.0, -4.4]):
        box("TeaStool%d" % i, (-10.2, 0.35, zz), (0.42, 0.7, 0.42), WOOD_LIGHT, 0.85,
            body=("static", 0, 0.7, 0.4, 0))
    box("TeaLampC", (-11.2, 3.4, -6.0), (0.05, 1.4, 0.05), DARK_METAL, 0.6)
    sphere("TeaLamp", (-11.2, 2.6, -6.0), (0.24, 0.28, 0.24), (0.15, 0.12, 0.10), 0.5,
           emissive=LAMP)

    # ---- the crowd on the curbs -------------------------------------
    says_goal = ("ایول! گلِ قشنگی بود", "goal", 1.0, 3.0)
    says_kick = ("شوت کن ببینم!", "kick", 0.8, 2.0)
    says_win = ("ما بریم، ما بریم!", "victory", 1.0, 3.0)
    spectator("Fan1", -7.25, -2.2, SHIRTS[0], saying=says_goal)
    spectator("Fan2", -7.35, -1.3, SHIRTS[1])
    spectator("Fan3", -7.25, 1.4, SHIRTS[2], saying=says_kick,
              sound=("cheer", "goal", 1.0))
    spectator("Fan4", 7.25, -1.8, SHIRTS[3], saying=says_goal)
    spectator("Fan5", 7.35, 0.6, SHIRTS[4])
    spectator("Fan6", 7.25, 2.1, SHIRTS[5], saying=says_win)
    spectator("TeaMan", -10.2, -3.0, (0.55, 0.55, 0.60))

    # ---- street furniture --------------------------------------------
    for i, (x, z) in enumerate([(-5.9, -8.6), (5.9, 8.6), (-5.9, 8.2)]):
        box("Crate_%d" % (i + 1), (x, 0.31, z), (0.62, 0.62, 0.62), (0.58, 0.44, 0.26), 0.85,
            body=("dynamic", 12.0, 0.55, 0.35, 0))
    for i, (x, z) in enumerate([(-7.6, -8.2), (7.6, -2.6), (7.6, 7.8)]):
        box("Bin%d" % i, (x, 0.5, z), (0.55, 1.0, 0.55), DARK_METAL, 0.55, metal=0.6,
            body=("static", 0, 0.6, 0.4, 0))
    box("BenchW", (-7.55, 0.28, 3.6), (0.55, 0.12, 1.9), WOOD_LIGHT, 0.85,
        body=("static", 0, 0.7, 0.4, 0))
    box("BenchWL", (-7.55, 0.14, 3.6), (0.5, 0.28, 1.9), WOOD, 0.85)
    box("BenchE", (7.55, 0.28, -3.9), (0.55, 0.12, 1.9), WOOD_LIGHT, 0.85,
        body=("static", 0, 0.7, 0.4, 0))
    box("BikeFrame", (-7.5, 0.55, 7.4), (0.10, 0.55, 1.5), (0.20, 0.45, 0.75), 0.5, metal=0.4,
        rot=quat_y(18.0))
    box("BikeSeat", (-7.5, 0.95, 7.0), (0.16, 0.10, 0.34), (0.10, 0.10, 0.10), 0.8)
    # laundry over the alley
    for i, (x0, x1, z, y) in enumerate([(-8.3, 8.3, -6.5, 7.6), (-8.3, 8.3, 2.5, 8.2),
                                        (-8.3, 8.3, 8.0, 7.2)]):
        box("Line%d" % i, ((x0 + x1) * 0.5, y, z), (x1 - x0, 0.035, 0.035), DARK_METAL, 0.7)
        for k, dx in enumerate([-5.2, -2.0, 1.4, 4.8]):
            col = SHIRTS[(i + k) % len(SHIRTS)]
            box("Cloth%d%d" % (i, k), (dx, y - 0.55, z), (0.65, 1.05, 0.03), col, 0.85,
                alpha=0.92)
    # a carpet on the west wall — everybody has one
    box("Carpet", (-8.02, 1.85, -1.2), (0.06, 2.5, 1.7), (0.62, 0.16, 0.14), 0.9)
    box("CarpetBorder", (-7.98, 1.85, -1.2), (0.05, 2.2, 1.4), (0.82, 0.68, 0.30), 0.9)

    # ---- the world beyond the alley ----------------------------------
    for i, (x, z, w, h) in enumerate([(-18.0, 30.0, 26.0, 9.0), (6.0, 33.0, 30.0, 12.0),
                                      (-30.0, 26.0, 22.0, 7.0)]):
        box("Ridge%d" % i, (x, h * 0.5, z), (w, h, 6.0), (0.30, 0.33, 0.42), 0.95)
    for i, (x, z, w, h) in enumerate([(-24.0, -27.0, 14.0, 8.0), (18.0, -28.0, 16.0, 10.0)]):
        box("Far%d" % i, (x, h * 0.5, z), (w, h, 5.0), (0.42, 0.38, 0.36), 0.92)

    # ---- the ball and the player (the engine finds them by name) -----
    sphere("Ball", (0, 0.15, 0), (0.15, 0.15, 0.15), (0.98, 0.98, 0.98),
           0.30, texture="assets/ifs/football_ball_albedo_equirectangular.png")
    box("Player", (0, 0.5, 7.2), (0.01, 0.01, 0.01), (0.95, 0.95, 0.95), 0.6)
    box("Squad", (0, 0, 0), (0.01, 0.01, 0.01), (0.25, 0.45, 0.95), 0.6)

    import io
    import sys
    text = "\n".join(LINES) + "\n"
    with io.open("Worlds/kooche_abuzar.kimia", "w", encoding="utf-8", newline="\n") as out:
        out.write(text)
    sys.stdout.write("Worlds/kooche_abuzar.kimia: %d entities, %d bytes\n"
                     % (sum(1 for l in LINES if l.startswith("e ")), len(text)))


if __name__ == "__main__":
    main()
