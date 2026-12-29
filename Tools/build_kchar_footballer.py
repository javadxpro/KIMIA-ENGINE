#!/usr/bin/env python3
"""Build the reference KIMIA-native footballer (stage 43 proof, stage 44 quality).

Writes assets/characters/footballer.kchar and four .kanim clips beside it,
authored from scratch in metres (Y up, facing +Z): an 11-bone biped.

Skinning (stage 44): limb segments are segmented boxes (ring strips along
Y) whose vertices carry a continuous weight FIELD: across every joint
(waist, neck, shoulder, elbow, hip, knee) the weights blend smoothly
between the two bones over a band around the joint, and the two parts
sharing the joint evaluate the SAME field, so boundary vertices move
coherently instead of cracking apart (v1 was rigid per-part: measured
6.5 cm joint separation at the kick strike). Shoes stay rigid to the foot
— a rigid attachment, deliberately.

Regenerate:  python3 Tools/build_kchar_footballer.py
"""
import math
import os

OUT_DIR = os.path.join(os.path.dirname(__file__), "..", "assets", "characters")
ANIM_DIR = os.path.join(OUT_DIR, "footballer")

# --- skeleton: name, parent, joint position in bind space (metres) ---
BONES = [
    ("Hips",     None,    (0.00, 0.98, 0.00)),
    ("Chest",    "Hips",  (0.00, 1.42, 0.00)),
    ("Head",     "Chest", (0.00, 1.62, 0.00)),
    ("LeftArm",  "Chest", (0.22, 1.38, 0.00)),
    ("LeftHand", "LeftArm",  (0.26, 1.08, 0.00)),
    ("RightArm", "Chest", (-0.22, 1.38, 0.00)),
    ("RightHand", "RightArm", (-0.26, 1.08, 0.00)),
    ("LeftLeg",  "Hips",  (0.11, 0.95, 0.00)),
    ("LeftFoot", "LeftLeg",  (0.11, 0.48, 0.00)),
    ("RightLeg", "Hips",  (-0.11, 0.95, 0.00)),
    ("RightFoot", "RightLeg", (-0.11, 0.48, 0.00)),
]
JOINT = {name: pos for name, _, pos in BONES}
BONE_INDEX = {name: i for i, (name, _, _) in enumerate(BONES)}


def local_rest(name):
    parent = next(p for n, p, _ in BONES if n == name)
    pos = JOINT[name]
    if parent is None:
        return pos
    pp = JOINT[parent]
    return (pos[0] - pp[0], pos[1] - pp[1], pos[2] - pp[2])


def smooth01(lo, hi, x):
    if x <= lo:
        return 0.0
    if x >= hi:
        return 1.0
    t = (x - lo) / (hi - lo)
    return t * t * (3.0 - 2.0 * t)


def blend(bone_lo, bone_hi, lo, hi, y):
    """(boneLo, wLo, boneHi, wHi): weight shifts lo->hi as y goes lo..hi."""
    w_hi = smooth01(lo, hi, y)
    return [(bone_lo, 1.0 - w_hi), (bone_hi, w_hi)]


def normalize_pairs(pairs):
    total = sum(w for _, w in pairs)
    if total <= 0:
        return pairs
    return [(b, w / total) for b, w in pairs if w > 1e-9]


def weight_field(part_kind, side, x, y):
    """Skin weights for one vertex. `side` is 'Left'/'Right'/'' (center)."""
    if part_kind == "pelvis":
        pairs = blend("Hips", "Chest", 1.02, 1.18, y)
        if abs(x) > 0.03:
            leg = "LeftLeg" if x > 0 else "RightLeg"
            w_leg = (1.0 - smooth01(0.78, 1.06, y)) * (1.0 - smooth01(1.02, 1.18, y))
            pairs = [(b, w * (1.0 - w_leg)) for b, w in pairs] + [(leg, w_leg)]
        return normalize_pairs(pairs)
    if part_kind == "torso":
        if y < 1.18:
            return normalize_pairs(blend("Hips", "Chest", 1.02, 1.18, y))
        if y > 1.50:
            return normalize_pairs(blend("Chest", "Head", 1.50, 1.70, y))
        return [("Chest", 1.0)]
    if part_kind == "head":
        if y < 1.70:
            return normalize_pairs(blend("Chest", "Head", 1.50, 1.70, y))
        return [("Head", 1.0)]
    if part_kind in ("upperarm", "sleeve"):
        arm, hand = f"{side}Arm", f"{side}Hand"
        if y > 1.28:
            # Above the shoulder joint the arm box reaches into the torso:
            # weights hand over from the arm (at the joint) to the chest.
            return normalize_pairs(blend(arm, "Chest", 1.28, 1.48, y))
        if y < 1.18:
            return normalize_pairs(blend(hand, arm, 0.98, 1.18, y))
        return [(arm, 1.0)]
    if part_kind == "forearm":
        arm, hand = f"{side}Arm", f"{side}Hand"
        if y > 0.98:
            return normalize_pairs(blend(hand, arm, 0.98, 1.18, y))
        return [(hand, 1.0)]
    if part_kind in ("thigh", "shortleg"):
        leg, foot = f"{side}Leg", f"{side}Foot"
        if y > 0.78:
            return normalize_pairs(blend(leg, "Hips", 0.78, 1.06, y))
        if y < 0.58:
            return normalize_pairs(blend(foot, leg, 0.38, 0.58, y))
        return [(leg, 1.0)]
    if part_kind == "shin":
        leg, foot = f"{side}Leg", f"{side}Foot"
        if y > 0.38:
            return normalize_pairs(blend(foot, leg, 0.38, 0.58, y))
        return [(foot, 1.0)]
    if part_kind == "shoe":
        return [(f"{side}Foot", 1.0)]
    raise ValueError(part_kind)


def ring_ys(y0, y1, extra, fine_zones=()):
    # Round to a micrometre grid: accumulated steps otherwise land a hair
    # away from the exact band heights and create sliver quads. Inside a
    # blend band the rings step finer (0.02 m): neighbouring rings then
    # differ less in weight, which is what keeps band edges from stretching
    # when the two bones rotate apart.
    def snap(v):
        return round(v * 1e6) / 1e6

    ys = {snap(y0), snap(y1)}
    y = y0
    while y < y1:
        y += 0.05
        ys.add(snap(min(y, y1)))
    for e in extra:
        if y0 < e < y1:
            ys.add(snap(e))
    for lo, hi in fine_zones:
        y = max(lo, y0)
        top = min(hi, y1)
        while y < top:
            ys.add(snap(y))
            y += 0.02
        if y0 < top < y1:
            ys.add(snap(top))
    return sorted(ys)


def segment_box(x0, x1, y0, y1, z0, z1, extra_ys, fine_zones=()):
    """Axis-aligned box subdivided into horizontal rings.

    Returns (positions, normals, indices, ring_of_vertex) where vertices
    are duplicated per side (crisp normals), sides first, then caps.
    Ring membership lets the caller assign weights per height.
    """
    if x0 > x1:
        x0, x1 = x1, x0
    ys = ring_ys(y0, y1, extra_ys, fine_zones)
    positions, normals, indices, rings = [], [], [], []
    sides = [
        ((0, 0, 1), [(x0, z1), (x1, z1)]),
        ((0, 0, -1), [(x1, z0), (x0, z0)]),
        ((1, 0, 0), [(x1, z1), (x1, z0)]),
        ((-1, 0, 0), [(x0, z0), (x0, z1)]),
    ]
    for normal, corners in sides:
        for ri, y in enumerate(ys):
            for (cx, cz) in corners:
                positions.append((cx, y, cz))
                normals.append(normal)
                rings.append(ri)
        base_offset = len(positions) - len(ys) * 2
        for ri in range(len(ys) - 1):
            a = base_offset + ri * 2
            indices.extend([a, a + 2, a + 3, a, a + 3, a + 1])
    # Caps.
    for (y_cap, normal, quad) in [
        (y0, (0, -1, 0), [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]),
        (y1, (0, 1, 0), [(x0, z1), (x1, z1), (x1, z0), (x0, z0)]),
    ]:
        base = len(positions)
        ring_index = 0 if y_cap == y0 else len(ys) - 1
        for (cx, cz) in quad:
            positions.append((cx, y_cap, cz))
            normals.append(normal)
            rings.append(ring_index)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return positions, normals, indices, [ys[r] for r in rings]


# name, material, kind, side, box (x0,x1,y0,y1,z0,z1), extra ring heights
def side_parts(side, sx):
    return [
        (f"{side}Arm", "skin", "upperarm", side,
         (sx * 0.175, sx * 0.305, 1.08, 1.48, -0.055, 0.055), [0.98, 1.18, 1.28, 1.48], [(0.98, 1.18), (1.28, 1.48)]),
        (f"{side}Sleeve", "shirt", "sleeve", side,
         (sx * 0.165, sx * 0.315, 1.28, 1.48, -0.065, 0.065), [1.28, 1.48], [(1.28, 1.48)]),
        (f"{side}Hand", "skin", "forearm", side,
         (sx * 0.20, sx * 0.32, 0.94, 1.08, -0.05, 0.05), [0.98, 1.18], [(0.98, 1.18)]),
        (f"{side}Thigh", "skin", "thigh", side,
         (sx * 0.045, sx * 0.175, 0.48, 1.04, -0.065, 0.065), [0.38, 0.58, 0.78, 1.06], [(0.38, 0.58), (0.78, 1.06)]),
        (f"{side}ShortLeg", "shorts", "shortleg", side,
         (sx * 0.03, sx * 0.19, 0.78, 0.98, -0.085, 0.085), [0.78, 1.06], [(0.78, 1.06)]),
        (f"{side}Shin", "skin", "shin", side,
         (sx * 0.055, sx * 0.165, 0.10, 0.48, -0.055, 0.055), [0.38, 0.58], [(0.38, 0.58)]),
        (f"{side}Shoe", "shoe", "shoe", side,
         (sx * 0.05, sx * 0.17, 0.02, 0.10, -0.06, 0.20), [], []),
    ]


PARTS = [
    ("pelvis", "shorts", "pelvis", "", (-0.17, 0.17, 0.82, 1.06, -0.10, 0.10),
     [0.78, 1.02, 1.06, 1.18], [(0.78, 1.06), (1.02, 1.18)]),
    ("torso", "shirt", "torso", "", (-0.18, 0.18, 1.06, 1.58, -0.10, 0.10),
     [1.02, 1.18, 1.50, 1.70], [(1.02, 1.18), (1.50, 1.58)]),
    ("head", "skin", "head", "", (-0.11, 0.11, 1.58, 1.84, -0.11, 0.11),
     [1.50, 1.70], [(1.58, 1.70)]),
] + side_parts("Left", 1) + side_parts("Right", -1)

MATERIALS = [
    ("skin", (0.85, 0.62, 0.48)),
    ("shirt", (0.85, 0.15, 0.15)),
    ("shorts", (0.10, 0.10, 0.38)),
    ("shoe", (0.12, 0.12, 0.12)),
]


def fmt(v):
    return f"{v:.6f}"


def build_kchar():
    lines = [
        "kchar 1",
        "name footballer",
        "units meters",
        "handedness right",
        "upaxis y",
        "skeleton",
    ]
    for name, parent, _ in BONES:
        p = BONE_INDEX[parent] if parent else -1
        lp = local_rest(name)
        lines.append(
            f"bone {name} {p} {fmt(lp[0])} {fmt(lp[1])} {fmt(lp[2])} 0 0 0 1 1 1 1")
    lines.append("end")
    total_verts = 0
    for part_name, material, kind, side, (x0, x1, y0, y1, z0, z1), extra, zones in PARTS:
        positions, normals, indices, vert_y = segment_box(x0, x1, y0, y1, z0, z1, extra, zones)
        total_verts += len(positions)
        lines.append(f"mesh {part_name} {len(positions)} {len(indices) // 3}")
        lines.append(f"material {material}")
        for v in positions:
            lines.append(f"v {fmt(v[0])} {fmt(v[1])} {fmt(v[2])}")
        for n in normals:
            lines.append(f"n {fmt(n[0])} {fmt(n[1])} {fmt(n[2])}")
        for i in range(0, len(indices), 3):
            lines.append(f"i {indices[i]} {indices[i + 1]} {indices[i + 2]}")
        lines.append("end")
        lines.append(f"skin {part_name}")
        for vi, v in enumerate(positions):
            pairs = weight_field(kind, side, v[0], vert_y[vi])
            assert 1 <= len(pairs) <= 4, (part_name, pairs)
            # Round to 6dp but keep the sum EXACTLY 1: the parser's 1e-6
            # tolerance is tighter than naive per-weight rounding drift on
            # three-influence vertices. The residual lands on the largest
            # weight, where a 1e-6 nudge is invisible.
            rounded = [(b, round(w * 1e6) / 1e6) for b, w in pairs]
            residual = round((1.0 - sum(w for _, w in rounded)) * 1e6) / 1e6
            if residual != 0.0:
                k = max(range(len(rounded)), key=lambda i: rounded[i][1])
                rounded[k] = (rounded[k][0], rounded[k][1] + residual)
            body = " ".join(f"{BONE_INDEX[b]} {fmt(w)}" for b, w in rounded)
            lines.append(f"{vi} {body}")
        lines.append("end")
    for name, rgb in MATERIALS:
        lines.append(f"material {name}")
        lines.append(f"albedo {fmt(rgb[0])} {fmt(rgb[1])} {fmt(rgb[2])}")
        lines.append("end")
    return "\n".join(lines) + "\n", total_verts


def quat_axis(axis, degrees):
    a = math.radians(degrees) / 2.0
    s = math.sin(a)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(a))


IDENT = (0.0, 0.0, 0.0, 1.0)


def key(time, bone, rotation=IDENT, position=None):
    pos = position if position is not None else local_rest(bone)
    return (time, bone, pos, rotation)


def build_kanim(name, duration, loop, keys, events=()):
    lines = [
        "kanim 1",
        "profile kimia",
        f"name {name}",
        "units meters",
        "handedness right",
        "upaxis y",
        f"duration {fmt(duration)}",
        f"loop {'true' if loop else 'false'}",
        "",
    ]
    by_bone = {}
    for k in keys:
        by_bone.setdefault(k[1], []).append(k)
    for bone in by_bone:
        lines.append(f"track {bone}")
        for time, _, pos, rot in sorted(by_bone[bone]):
            lines.append(
                f"key {fmt(time)} {fmt(pos[0])} {fmt(pos[1])} {fmt(pos[2])} "
                f"{fmt(rot[0])} {fmt(rot[1])} {fmt(rot[2])} {fmt(rot[3])} 1 1 1")
        lines.append("end")
        lines.append("")
    for ev_name, ev_time in events:
        lines.append(f"event {ev_name} {fmt(ev_time)}")
    return "\n".join(lines) + "\n"


X = (1.0, 0.0, 0.0)
Y = (0.0, 1.0, 0.0)


def idle_clip():
    keys = []
    for t in (0.0, 0.5, 1.0, 1.5, 2.0):
        ph = math.sin(2 * math.pi * t / 2.0)
        bob = local_rest("Hips")
        keys.append(key(t, "Hips", IDENT, (bob[0], bob[1] + 0.004 * ph, bob[2])))
        keys.append(key(t, "Chest", quat_axis(X, 2.0 * ph - 3.0)))
        for arm in ("LeftArm", "RightArm"):
            keys.append(key(t, arm, quat_axis(X, -16.0 + 3.0 * ph)))
    return build_kanim("idle", 2.0, True, keys)


def gait_clip(name, duration, leg_swing, arm_swing, bob_amp):
    keys = []
    steps = 8
    for i in range(steps + 1):
        t = duration * i / steps
        ph = 2 * math.pi * t / duration
        s = math.sin(ph)
        hips = local_rest("Hips")
        keys.append(key(t, "Hips", quat_axis(Y, 4.0 * s),
                        (hips[0], hips[1] + bob_amp * abs(math.cos(ph)), hips[2])))
        keys.append(key(t, "Chest", quat_axis(Y, -5.0 * s)))
        keys.append(key(t, "LeftLeg", quat_axis(X, -leg_swing * s)))
        keys.append(key(t, "RightLeg", quat_axis(X, leg_swing * s)))
        keys.append(key(t, "LeftFoot", quat_axis(X, -18.0 * math.sin(ph - 1.2))))
        keys.append(key(t, "RightFoot", quat_axis(X, -18.0 * math.sin(ph + math.pi - 1.2))))
        keys.append(key(t, "LeftArm", quat_axis(X, arm_swing * s - 25.0)))
        keys.append(key(t, "RightArm", quat_axis(X, -arm_swing * s - 25.0)))
        keys.append(key(t, "LeftHand", quat_axis(X, -20.0)))
        keys.append(key(t, "RightHand", quat_axis(X, -20.0)))
        keys.append(key(t, "Head", quat_axis(Y, 3.0 * s)))
    events = [("footstep", duration * 0.25), ("footstep", duration * 0.75)] if name == "walk" else []
    return build_kanim(name, duration, True, keys, events)


def kick_clip():
    rows = [
        (0.00, 0.0, 0.0, 0.0, -15.0, -15.0),
        (0.25, 38.0, 25.0, 14.0, -30.0, 10.0),
        (0.38, -52.0, -8.0, -16.0, 8.0, -42.0),
        (0.55, -30.0, -20.0, -6.0, -5.0, -25.0),
        (0.72, 0.0, 0.0, 0.0, -15.0, -15.0),
    ]
    keys = []
    for t, leg, foot, yaw, la, ra in rows:
        keys.append(key(t, "RightLeg", quat_axis(X, leg)))
        keys.append(key(t, "RightFoot", quat_axis(X, foot)))
        keys.append(key(t, "Chest", quat_axis(Y, yaw)))
        keys.append(key(t, "LeftArm", quat_axis(X, la)))
        keys.append(key(t, "RightArm", quat_axis(X, ra)))
        keys.append(key(t, "LeftLeg", quat_axis(X, -6.0 if t == 0.38 else 0.0)))
    return build_kanim("kick", 0.72, False, keys, [("strike", 0.38)])


def main():
    os.makedirs(ANIM_DIR, exist_ok=True)
    text, verts = build_kchar()
    with open(os.path.join(OUT_DIR, "footballer.kchar"), "w") as f:
        f.write(text)
    clips = {
        "idle.kanim": idle_clip(),
        "walk.kanim": gait_clip("walk", 0.8, 32.0, 26.0, 0.03),
        "run.kanim": gait_clip("run", 0.55, 55.0, 38.0, 0.05),
        "kick.kanim": kick_clip(),
    }
    for name, clip_text in clips.items():
        with open(os.path.join(ANIM_DIR, name), "w") as f:
            f.write(clip_text)
    print(f"footballer.kchar (stage44 blended skin) + {len(clips)} kanim clips written "
          f"({len(PARTS)} parts, {verts} verts, {len(BONES)} bones)")


if __name__ == "__main__":
    main()
