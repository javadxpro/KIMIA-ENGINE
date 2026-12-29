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
    # Phase-45 bands: wider than stage 44, especially the hip (the kick
    # strike's worst edge lived there). The smoothing pass in build_kchar
    # relaxes whatever gradient remains across mesh edges.
    if part_kind == "pelvis":
        pairs = blend("Hips", "Chest", 0.98, 1.22, y)
        if abs(x) > 0.03:
            leg = "LeftLeg" if x > 0 else "RightLeg"
            w_leg = (1.0 - smooth01(0.70, 1.12, y)) * (1.0 - smooth01(0.98, 1.22, y))
            pairs = [(b, w * (1.0 - w_leg)) for b, w in pairs] + [(leg, w_leg)]
        return normalize_pairs(pairs)
    if part_kind == "torso":
        if y < 1.22:
            return normalize_pairs(blend("Hips", "Chest", 0.98, 1.22, y))
        if y > 1.50:
            return normalize_pairs(blend("Chest", "Head", 1.50, 1.70, y))
        return [("Chest", 1.0)]
    if part_kind == "head":
        if y < 1.70:
            return normalize_pairs(blend("Chest", "Head", 1.50, 1.70, y))
        return [("Head", 1.0)]
    if part_kind in ("upperarm", "sleeve"):
        arm, hand = f"{side}Arm", f"{side}Hand"
        if y > 1.22:
            # Above the shoulder joint the arm box reaches into the torso:
            # weights hand over from the arm (at the joint) to the chest.
            return normalize_pairs(blend(arm, "Chest", 1.22, 1.54, y))
        if y < 1.24:
            return normalize_pairs(blend(hand, arm, 0.92, 1.24, y))
        return [(arm, 1.0)]
    if part_kind == "forearm":
        arm, hand = f"{side}Arm", f"{side}Hand"
        if y > 0.92:
            return normalize_pairs(blend(hand, arm, 0.92, 1.24, y))
        return [(hand, 1.0)]
    if part_kind in ("thigh", "shortleg"):
        leg, foot = f"{side}Leg", f"{side}Foot"
        if y > 0.70:
            return normalize_pairs(blend(leg, "Hips", 0.70, 1.12, y))
        if y < 0.64:
            return normalize_pairs(blend(foot, leg, 0.32, 0.64, y))
        return [(leg, 1.0)]
    if part_kind == "shin":
        leg, foot = f"{side}Leg", f"{side}Foot"
        if y > 0.32:
            return normalize_pairs(blend(foot, leg, 0.32, 0.64, y))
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
            y += 0.015
        if y0 < top < y1:
            ys.add(snap(top))
    # Merge rings closer than 8mm: the base 50mm grid, the fine band grid,
    # and extra heights can collide into 5mm sliver edges, and a short edge
    # turns the same weight gradient into a higher stretch ratio.
    merged = []
    for y in sorted(ys):
        if merged and y - merged[-1] < 0.008 and y != snap(y1):
            continue
        merged.append(y)
    return merged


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
         (sx * 0.175, sx * 0.305, 1.08, 1.48, -0.055, 0.055), [0.92, 1.22, 1.24, 1.54], [(0.92, 1.24), (1.22, 1.54)]),
        (f"{side}Sleeve", "shirt", "sleeve", side,
         (sx * 0.165, sx * 0.315, 1.28, 1.48, -0.065, 0.065), [1.22, 1.54], [(1.22, 1.54)]),
        (f"{side}Hand", "skin", "forearm", side,
         (sx * 0.20, sx * 0.32, 0.94, 1.08, -0.05, 0.05), [0.92, 1.24], [(0.92, 1.24)]),
        (f"{side}Thigh", "skin", "thigh", side,
         (sx * 0.045, sx * 0.175, 0.48, 1.04, -0.065, 0.065), [0.32, 0.64, 0.70, 1.12], [(0.32, 0.64), (0.70, 1.12)]),
        (f"{side}ShortLeg", "shorts", "shortleg", side,
         (sx * 0.03, sx * 0.19, 0.78, 0.98, -0.085, 0.085), [0.70, 1.12], [(0.70, 1.12)]),
        (f"{side}Shin", "skin", "shin", side,
         (sx * 0.055, sx * 0.165, 0.10, 0.48, -0.055, 0.055), [0.32, 0.64], [(0.32, 0.64)]),
        (f"{side}Shoe", "shoe", "shoe", side,
         (sx * 0.05, sx * 0.17, 0.02, 0.10, -0.06, 0.20), [], []),
    ]


PARTS = [
    ("pelvis", "shorts", "pelvis", "", (-0.17, 0.17, 0.82, 1.06, -0.10, 0.10),
     [0.98, 1.12, 1.22], [(0.70, 1.12), (0.98, 1.22)]),
    ("torso", "shirt", "torso", "", (-0.18, 0.18, 1.06, 1.58, -0.10, 0.10),
     [0.98, 1.22, 1.50, 1.70], [(0.98, 1.22), (1.50, 1.70)]),
    ("head", "skin", "head", "", (-0.11, 0.11, 1.58, 1.84, -0.11, 0.11),
     [1.50, 1.70], [(1.50, 1.70)]),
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
        # Phase-45 weight smoothing: relax the field weights across the
        # part's own edge graph (topology edges + coincident duplicates,
        # which share one weight vector so crisp-normal corners cannot
        # crack). A vertex's weights move 25% toward its neighbours'
        # average per iteration, 3 iterations — this spreads the residual
        # gradient at band edges that the field alone leaves behind.
        groups = {}
        group_of = []
        for v in positions:
            gkey = (round(v[0], 4), round(v[1], 4), round(v[2], 4))
            group_of.append(groups.setdefault(gkey, len(groups)))
        group_weights = [None] * len(groups)
        for vi, v in enumerate(positions):
            g = group_of[vi]
            if group_weights[g] is None:
                group_weights[g] = dict(weight_field(kind, side, v[0], vert_y[vi]))
        adjacency = [set() for _ in group_weights]
        for ti in range(0, len(indices), 3):
            ga, gb, gc = group_of[indices[ti]], group_of[indices[ti + 1]], group_of[indices[ti + 2]]
            for gu, gv in ((ga, gb), (gb, gc), (gc, ga)):
                if gu != gv:
                    adjacency[gu].add(gv)
                    adjacency[gv].add(gu)
        for _ in range(3):
            nxt = []
            for g in range(len(group_weights)):
                acc = {name: wt * 0.75 for name, wt in group_weights[g].items()}
                nbrs = adjacency[g]
                if nbrs:
                    share = 0.25 / len(nbrs)
                    for nb in nbrs:
                        for name, wt in group_weights[nb].items():
                            acc[name] = acc.get(name, 0.0) + wt * share
                total = sum(acc.values())
                nxt.append({name: wt / total for name, wt in acc.items()} if total > 0 else group_weights[g])
            group_weights = nxt
        for vi, v in enumerate(positions):
            pairs = list(group_weights[group_of[vi]].items())
            if len(pairs) > 4:
                pairs.sort(key=lambda p: -p[1])
                pairs = pairs[:4]
                keep = sum(w for _, w in pairs)
                pairs = [(b, w / keep) for b, w in pairs]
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


def _ss(u):
    return u * u * (3.0 - 2.0 * u)


def _qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def gait_clip(name, duration, amp_deg, stance_frac, bob_comp, shin_bend_deg, lean_deg):
    """Walk/run with authored root travel (phase 45).

    Stance is a LINEAR thigh sweep front->back at constant speed, which is
    what lets a constant root speed cancel the foot's world motion during
    contact; swing is a smoothstep return with shin (knee) bend. The hips
    translate forward at exactly the stride speed the stance sweep implies
    (sole travel / stance duration, measured with the same FK the keys
    use) and rise/fall so the stance sole stays planted (partially, by
    bob_comp). The runtime extracts this travel (measureRootMotion),
    strips the horizontal part for physics-driven bodies, and
    rate-matches playback to body speed, so treadmill-space foot slide
    measures ~0 at matched speed even before foot locking absorbs the
    residual.
    """
    hip_rest = local_rest("Hips")
    hip_drop = hip_rest[1] - JOINT["LeftLeg"][1]        # hips bone -> hip joint
    thigh_len = JOINT["LeftLeg"][1] - JOINT["LeftFoot"][1]
    shin_len = JOINT["LeftFoot"][1] - 0.02              # foot origin -> sole
    sole_y = 0.02

    def thigh_shin(phase):
        if phase < stance_frac:
            u = phase / stance_frac
            return -amp_deg + 2.0 * amp_deg * u, 0.0, True
        u = (phase - stance_frac) / (1.0 - stance_frac)
        return amp_deg - 2.0 * amp_deg * _ss(u), shin_bend_deg * math.sin(math.pi * u), False

    def sole_z(th_t, th_s):
        t = math.radians(th_t)
        s = math.radians(th_t + th_s)
        return -thigh_len * math.sin(t) - shin_len * math.sin(s)

    root_speed = (sole_z(-amp_deg, 0.0) - sole_z(amp_deg, 0.0)) / (stance_frac * duration)

    steps = 32
    rows = []
    for i in range(steps + 1):
        t = duration * i / steps
        p = (i / steps) % 1.0
        thL, shL, stL = thigh_shin(p)
        thR, shR, stR = thigh_shin((p + 0.5) % 1.0)
        req = None
        for th, sh, st in ((thL, shL, stL), (thR, shR, stR)):
            if st:
                need = sole_y + hip_drop \
                    + thigh_len * math.cos(math.radians(th)) \
                    + shin_len * math.cos(math.radians(th + sh))
                req = need if req is None else min(req, need)
        rows.append([t, p, thL, shL, thR, shR, req])
    # Fill flight-phase gaps (no stance leg) by cosine interpolation
    # between the surrounding planted heights, cyclically.
    known = [i for i, r in enumerate(rows) if r[6] is not None]
    for i, r in enumerate(rows):
        if r[6] is not None:
            continue
        prev_i = max((k for k in known if k < i), default=None)
        next_i = min((k for k in known if k > i), default=None)
        if prev_i is None:
            prev_at, v0 = known[-1] - steps, rows[known[-1]][6]
        else:
            prev_at, v0 = prev_i, rows[prev_i][6]
        if next_i is None:
            next_at, v1 = known[0] + steps, rows[known[0]][6]
        else:
            next_at, v1 = next_i, rows[next_i][6]
        span = next_at - prev_at
        u = (i - prev_at) / span if span else 0.0
        r[6] = v0 + (v1 - v0) * (0.5 - 0.5 * math.cos(math.pi * u))

    keys = []
    for t, p, thL, shL, thR, shR, req in rows:
        hip_y = hip_rest[1] + bob_comp * (req - hip_rest[1])
        yaw = 3.0 * math.sin(2 * math.pi * p)
        keys.append(key(t, "Hips", _qmul(quat_axis(Y, yaw), quat_axis(X, lean_deg)),
                        (hip_rest[0], hip_y, hip_rest[2] + root_speed * t)))
        chest_yaw = -4.5 * math.sin(2 * math.pi * p)
        keys.append(key(t, "Chest", _qmul(quat_axis(Y, chest_yaw), quat_axis(X, lean_deg * 0.5))))
        keys.append(key(t, "Head", quat_axis(Y, -yaw * 0.6 + chest_yaw * 0.3)))
        keys.append(key(t, "LeftLeg", quat_axis(X, thL)))
        keys.append(key(t, "RightLeg", quat_axis(X, thR)))
        keys.append(key(t, "LeftFoot", quat_axis(X, shL)))
        keys.append(key(t, "RightFoot", quat_axis(X, shR)))
        keys.append(key(t, "LeftArm", quat_axis(X, -20.0 - 0.5 * thL)))
        keys.append(key(t, "RightArm", quat_axis(X, -20.0 - 0.5 * thR)))
        keys.append(key(t, "LeftHand", quat_axis(X, -20.0)))
        keys.append(key(t, "RightHand", quat_axis(X, -20.0)))
    print(f"{name}: root_speed={root_speed:.3f} m/s displacement={root_speed * duration:.3f} m")
    events = [("footstep", 0.02 * duration), ("footstep", 0.52 * duration)] if name == "walk" else []
    return build_kanim(name, duration, True, keys, events)


def kick_clip():
    rows = [
        (0.00, 0.0, 0.0, 0.0, -15.0, -15.0),
        (0.25, 38.0, 25.0, 14.0, -30.0, 10.0),
        (0.38, -52.0, -8.0, -16.0, 8.0, -42.0),
        (0.55, -30.0, -20.0, -6.0, -5.0, -25.0),
        (0.72, 0.0, 0.0, 0.0, -15.0, -15.0),
    ]
    # Hips ride a small step into the kick (phase 45 root motion): z
    # advances through the strike so the action keeps its authored travel
    # when played in place, and the extraction measures it like any clip.
    hips_rows = [(0.0, 0.0), (0.05, 0.0), (0.13, -0.02), (0.15, -0.01), (0.07, 0.0)]
    hip_rest = local_rest("Hips")
    keys = []
    for (t, leg, foot, yaw, la, ra), (hz, hy) in zip(rows, hips_rows):
        keys.append(key(t, "Hips", IDENT,
                        (hip_rest[0], hip_rest[1] + hy, hip_rest[2] + hz)))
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
        "walk.kanim": gait_clip("walk", 0.8, 21.0, 0.55, 0.85, 28.0, 2.0),
        "run.kanim": gait_clip("run", 0.58, 38.0, 0.42, 0.55, 60.0, 7.0),
        "sprint.kanim": gait_clip("sprint", 0.5, 45.0, 0.40, 0.45, 70.0, 10.0),
        "kick.kanim": kick_clip(),
    }
    for name, clip_text in clips.items():
        with open(os.path.join(ANIM_DIR, name), "w") as f:
            f.write(clip_text)
    print(f"footballer.kchar (stage45 smoothed skin + root-motion gaits) + {len(clips)} kanim clips written "
          f"({len(PARTS)} parts, {verts} verts, {len(BONES)} bones)")


if __name__ == "__main__":
    main()
