#!/usr/bin/env python3
"""Build the reference KIMIA-native footballer (stage 43 proof content).

Writes assets/characters/footballer.kchar and four .kanim clips beside it,
authored from scratch in metres (Y up, facing +Z): an 11-bone biped built
from rigid boxes per segment, with procedural idle/walk/run/kick clips.

This is the end-to-end proof of the native format chain: text files authored
(as an AI tool or a script would) -> AssetManager dispatch -> SkinnedAsset ->
WorldEditor playback. It is deliberately a mannequin, not a finished
character: rigid per-segment skinning is the simplest valid weighting, and
the format supports blended weights whenever an author supplies them.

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


def local_rest(name):
    parent = next(p for n, p, _ in BONES if n == name)
    pos = JOINT[name]
    if parent is None:
        return pos
    pp = JOINT[parent]
    return (pos[0] - pp[0], pos[1] - pp[1], pos[2] - pp[2])


def box_faces(x0, x1, y0, y1, z0, z1):
    """24-vertex outward-CCW box. Returns (positions, normals, indices)."""
    quads = [
        ((0, 0, 1), [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]),
        ((0, 0, -1), [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)]),
        ((1, 0, 0), [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)]),
        ((-1, 0, 0), [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)]),
        ((0, 1, 0), [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)]),
        ((0, -1, 0), [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)]),
    ]
    positions, normals, indices = [], [], []
    for normal, corners in quads:
        base = len(positions)
        positions.extend(corners)
        normals.extend([normal] * 4)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return positions, normals, indices


# part name, material, bone, [boxes]
def side_parts(side, sx):
    """sx=+1 left, -1 right. Boxes in bind space."""
    return [
        (f"{side}Arm", "skin", f"{side}Arm",
         [(sx * 0.175, sx * 0.305, 1.08, 1.40, -0.055, 0.055)]),
        (f"{side}Sleeve", "shirt", f"{side}Arm",
         [(sx * 0.165, sx * 0.315, 1.30, 1.44, -0.065, 0.065)]),
        (f"{side}Hand", "skin", f"{side}Hand",
         [(sx * 0.20, sx * 0.32, 0.98, 1.10, -0.05, 0.05)]),
        (f"{side}Thigh", "skin", f"{side}Leg",
         [(sx * 0.045, sx * 0.175, 0.48, 0.95, -0.065, 0.065)]),
        (f"{side}ShortLeg", "shorts", f"{side}Leg",
         [(sx * 0.03, sx * 0.19, 0.78, 0.98, -0.085, 0.085)]),
        (f"{side}Shin", "skin", f"{side}Foot",
         [(sx * 0.055, sx * 0.165, 0.10, 0.48, -0.055, 0.055)]),
        (f"{side}Shoe", "shoe", f"{side}Foot",
         [(sx * 0.05, sx * 0.17, 0.02, 0.10, -0.06, 0.20)]),
    ]


PARTS = [
    ("pelvis", "shorts", "Hips", [(-0.17, 0.17, 0.82, 1.04, -0.10, 0.10)]),
    ("torso", "shirt", "Chest", [(-0.18, 0.18, 1.02, 1.56, -0.10, 0.10)]),
    ("head", "skin", "Head", [(-0.11, 0.11, 1.60, 1.84, -0.11, 0.11)]),
] + side_parts("Left", 1) + side_parts("Right", -1)

MATERIALS = [
    ("skin", (0.85, 0.62, 0.48)),
    ("shirt", (0.85, 0.15, 0.15)),
    ("shorts", (0.10, 0.10, 0.38)),
    ("shoe", (0.12, 0.12, 0.12)),
]

BONE_INDEX = {name: i for i, (name, _, _) in enumerate(BONES)}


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
    for part_name, material, bone, boxes in PARTS:
        positions, normals, indices = [], [], []
        for (x0, x1, y0, y1, z0, z1) in boxes:
            if x0 > x1:
                x0, x1 = x1, x0
            bp, bn, bi = box_faces(x0, x1, y0, y1, z0, z1)
            base = len(positions)
            positions.extend(bp)
            normals.extend(bn)
            indices.extend(i + base for i in bi)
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
        bi = BONE_INDEX[bone]
        for vi in range(len(positions)):
            lines.append(f"{vi} {bi} 1.0")
        lines.append("end")
    for name, rgb in MATERIALS:
        lines.append(f"material {name}")
        lines.append(f"albedo {fmt(rgb[0])} {fmt(rgb[1])} {fmt(rgb[2])}")
        lines.append("end")
    return "\n".join(lines) + "\n"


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
    # Breathing: near-rest, arms carried slightly forward (visible against
    # the bind pose), chest rising a touch. Distinct from bind on purpose.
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
        # Negative rotX swings a downward limb forward (+Z).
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
    # Right-leg shot: wind back, strike through at 0.38s, follow, settle.
    rows = [
        # time, rightLeg, rightFoot, chestYaw, leftArm, rightArm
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
    with open(os.path.join(OUT_DIR, "footballer.kchar"), "w") as f:
        f.write(build_kchar())
    clips = {
        "idle.kanim": idle_clip(),
        "walk.kanim": gait_clip("walk", 0.8, 32.0, 26.0, 0.03),
        "run.kanim": gait_clip("run", 0.55, 55.0, 38.0, 0.05),
        "kick.kanim": kick_clip(),
    }
    for name, text in clips.items():
        with open(os.path.join(ANIM_DIR, name), "w") as f:
            f.write(text)
    verts = sum(len(b) * 24 for _, _, _, b in PARTS)
    print(f"footballer.kchar + {len(clips)} kanim clips written "
          f"({len(PARTS)} parts, {verts} verts, {len(BONES)} bones)")


if __name__ == "__main__":
    main()
