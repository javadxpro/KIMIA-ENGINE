#!/usr/bin/env python3
"""Writes a simple skinned street-footballer whose rig is a Mixamo clone.

The engine retargets clips by bone name and copies the clip's LOCAL
transforms onto same-named bones, so a generated character only deforms
exactly as authored when its rest pose equals the clip rig's rest pose,
bone for bone. This script therefore does not invent a rig: it reads the
JSON that `kimia_assets --skeleton <clip.fbx> <out.json>` wrote for a Mixamo
clip (any of assets/animations/**/*.fbx) and rebuilds those bones verbatim,
then hangs a deliberately simple boxy body on the main bones — one rigid box
per limb, skinned 100% to its bone.

Usage:
    ./build-review/bin/kimia_assets_cli --skeleton "assets/animations/pleyer move/walk.fbx" /tmp/rest.json
    python3 Tools/make_street_character.py /tmp/rest.json assets/characters/kid_simple.fbx

The output is a tiny ASCII FBX (a few KB): 65 named bones, ~17 boxes, no
animation of its own. The animation comes from the clip files; this file is
only the body they move.
"""
import json
import math
import sys


def quat_to_euler_deg(x, y, z, w):
    """Quaternion to FBX Lcl Rotation (intrinsic XYZ, degrees)."""
    sinp = 2.0 * (w * x - y * z)
    sinp = max(-1.0, min(1.0, sinp))
    px = math.asin(sinp)
    py = math.atan2(2.0 * (w * y + x * z), 1.0 - 2.0 * (x * x + y * y))
    pz = math.atan2(2.0 * (w * z + x * y), 1.0 - 2.0 * (x * x + z * z))
    return math.degrees(px), math.degrees(py), math.degrees(pz)


class Mat4:
    def __init__(self, rows):
        self.m = [list(r) for r in rows]

    @staticmethod
    def identity():
        return Mat4([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]])

    @staticmethod
    def from_trs(pos, quat):
        x, y, z, w = quat
        tx, ty, tz = pos
        xx, yy, zz = x * x, y * y, z * z
        xy, xz, yz = x * y, x * z, y * z
        wx, wy, wz = w * x, w * y, w * z
        r = Mat4.identity()
        r.m[0][0] = 1 - 2 * (yy + zz); r.m[0][1] = 2 * (xy - wz); r.m[0][2] = 2 * (xz + wy)
        r.m[1][0] = 2 * (xy + wz); r.m[1][1] = 1 - 2 * (xx + zz); r.m[1][2] = 2 * (yz - wx)
        r.m[2][0] = 2 * (xz - wy); r.m[2][1] = 2 * (yz + wx); r.m[2][2] = 1 - 2 * (xx + yy)
        r.m[0][3] = tx; r.m[1][3] = ty; r.m[2][3] = tz
        return r

    def mul(self, o):
        out = Mat4.identity()
        for i in range(4):
            for j in range(4):
                out.m[i][j] = sum(self.m[i][k] * o.m[k][j] for k in range(4))
        return out

    def colmaj(self):
        """FBX stores matrices column-major."""
        return [self.m[j][i] for i in range(4) for j in range(4)]

    def inverse_rigid(self):
        # rotation transpose + translated origin: enough for rest bind matrices
        r = Mat4.identity()
        for i in range(3):
            for j in range(3):
                r.m[i][j] = self.m[j][i]
        t = [self.m[0][3], self.m[1][3], self.m[2][3]]
        for i in range(3):
            r.m[i][3] = -(r.m[i][0] * t[0] + r.m[i][1] * t[1] + r.m[i][2] * t[2])
        return r

    def point(self, p):
        x, y, z = p
        return [
            self.m[0][0] * x + self.m[0][1] * y + self.m[0][2] * z + self.m[0][3],
            self.m[1][0] * x + self.m[1][1] * y + self.m[1][2] * z + self.m[1][3],
            self.m[2][0] * x + self.m[2][1] * y + self.m[2][2] * z + self.m[2][3],
        ]


# bone name -> (half width x, half depth z): a box from the bone origin along
# its local +Y to the child origin. Chosen so the kid reads as a kid, not a
# refrigerator: limbs thin, torso short, head a touch big.
BOXES = {
    "Hips": (0.11, 0.09),
    "Spine": (0.10, 0.08),
    "Spine2": (0.12, 0.09),
    "Neck": (0.045, 0.045),
    "Head": (0.09, 0.10),
    "LeftArm": (0.045, 0.045),
    "RightArm": (0.045, 0.045),
    "LeftForeArm": (0.04, 0.04),
    "RightForeArm": (0.04, 0.04),
    "LeftHand": (0.04, 0.02),
    "RightHand": (0.04, 0.02),
    "LeftUpLeg": (0.06, 0.06),
    "RightUpLeg": (0.06, 0.06),
    "LeftLeg": (0.05, 0.05),
    "RightLeg": (0.05, 0.05),
    "LeftFoot": (0.045, 0.055),
    "RightFoot": (0.045, 0.055),
}


def main(argv):
    if len(argv) != 3:
        raise SystemExit(__doc__)
    rest = json.load(open(argv[1], encoding="utf-8"))
    out_path = argv[2]

    bones = rest["bones"]
    index = {b["name"]: i for i, b in enumerate(bones)}
    # The dump carries the exporter's prefix ("mixamorig6:Hips"); the body
    # table uses the bare bone names, so match on the suffix.
    stripped = {b["name"].split(":")[-1]: i for i, b in enumerate(bones)}

    # World matrices, parent-first (the dump orders parents before children).
    world = [None] * len(bones)
    for i, b in enumerate(bones):
        local = Mat4.from_trs(b["pos"], b["rot"])
        world[i] = local if b["parent"] < 0 else world[b["parent"]].mul(local)

    # Bone length = distance to the first child that carries the limb onward;
    # leaves measure their own rest offset.
    child_len = {}
    for i, b in enumerate(bones):
        if b["parent"] >= 0:
            length = math.sqrt(sum(v * v for v in b["pos"]))
            if length > 0.0 and (b["parent"] not in child_len or length > child_len[b["parent"]][0]):
                child_len[b["parent"]] = (length, i)

    verts = []
    faces = []          # (start, count, bone_index)
    clusters = {}       # bone index -> list of vertex indices
    for name, (hx, hz) in BOXES.items():
        if name not in stripped:
            continue
        bi = stripped[name]
        length = child_len.get(bi, (None, None))[0]
        if length is None:
            length = math.sqrt(sum(v * v for v in bones[bi]["pos"])) or 10.0
        if name == "Head":
            length = max(length, 20.0)
        base = len(verts)
        # The skeleton lives in centimetres (Mixamo unit scale), so the body
        # half-widths — written in metres for readability — move up ×100.
        for cy in (0.0, length):
            for sx in (-1.0, 1.0):
                for sz in (-1.0, 1.0):
                    verts.append(world[bi].point((sx * hx * 100.0, cy, sz * hz * 100.0)))
        quad = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 2, 6, 4), (1, 5, 7, 3), (2, 3, 7, 6), (0, 4, 5, 1)]
        for f in quad:
            faces.append(tuple(base + k for k in f))
        clusters.setdefault(bi, []).extend(range(base, base + 8))

    bone_ids = [1000 + i for i in range(len(bones))]
    cluster_id = {bi: 5000 + n for n, bi in enumerate(sorted(clusters))}
    geom_id, model_id, deformer_id = 900, 2000, 3000

    out = []
    w = out.append
    w("; FBX 7.4.0 project file - KIMIA simple street footballer")
    w("FBXHeaderExtension:  {")
    w("\tFBXHeaderVersion: 1003")
    w("\tFBXVersion: 7400")
    w("\tCreator: \"KIMIA make_street_character\"")
    w("}")
    w("GlobalSettings:  {")
    w("\tVersion: 1000")
    w("\tProperties70:  {")
    w("\t\tP: \"UpAxis\", \"int\", \"Integer\", \"\",1")
    w("\t\tP: \"UpAxisSign\", \"int\", \"Integer\", \"\",1")
    w("\t\tP: \"FrontAxis\", \"int\", \"Integer\", \"\",2")
    w("\t\tP: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1")
    w("\t\tP: \"CoordAxis\", \"int\", \"Integer\", \"\",0")
    w("\t\tP: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1")
    w("\t\tP: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100")
    w("\t}")
    w("}")

    model_count = 1 + len(bones)
    deformer_count = 1 + len(clusters)
    w("Definitions:  {")
    w("\tVersion: 100")
    w("\tCount: %d" % (2 + model_count + 1 + deformer_count))
    for t, c in [("GlobalSettings", 1), ("Model", model_count), ("Geometry", 1),
                 ("Deformer", deformer_count)]:
        w("\tObjectType: \"%s\" {" % t)
        w("\t\tCount: %d" % c)
        w("\t}")
    w("}")

    w("Objects:  {")
    flat = []
    for v in verts:
        flat.extend(v)
    w("\tGeometry: %d, \"Geometry::Kid\", \"Mesh\" {" % geom_id)
    w("\t\tVertices: *%d {" % len(flat))
    w("\t\t\ta: %s" % ",".join("%.6f" % v for v in flat))
    w("\t\t} ")
    pvi = []
    for f in faces:
        pvi += [f[0], f[1], f[2], -(f[3] + 1)]
    w("\t\tPolygonVertexIndex: *%d {" % len(pvi))
    w("\t\t\ta: %s" % ",".join(str(i) for i in pvi))
    w("\t\t} ")
    w("\t\tGeometryVersion: 124")
    w("\t}")

    w("\tModel: %d, \"Model::Kid\", \"Mesh\" {" % model_id)
    w("\t\tVersion: 232")
    w("\t\tProperties70:  {")
    w("\t\t\tP: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0")
    w("\t\t}")
    w("\t}")
    for i, b in enumerate(bones):
        ex, ey, ez = quat_to_euler_deg(*b["rot"])
        w("\tModel: %d, \"Model::%s\", \"LimbNode\" {" % (bone_ids[i], b["name"]))
        w("\t\tVersion: 232")
        w("\t\tProperties70:  {")
        w("\t\t\tP: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",%.6f,%.6f,%.6f" % tuple(b["pos"]))
        w("\t\t\tP: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",%.6f,%.6f,%.6f" % (ex, ey, ez))
        w("\t\t}")
        w("\t}")

    w("\tDeformer: %d, \"Deformer::Skin\", \"Skin\" {" % deformer_id)
    w("\t\tVersion: 101")
    w("\t\tLink_DeformAcuracy: 50")
    w("\t}")
    for bi in sorted(clusters):
        idx = clusters[bi]
        inv = world[bi].inverse_rigid()
        link = world[bi]
        w("\tDeformer: %d, \"SubDeformer::Cluster%d\", \"Cluster\" {" % (cluster_id[bi], bi))
        w("\t\tVersion: 100")
        w("\t\tUserData: \"\", \"\"")
        w("\t\tIndexes: *%d {" % len(idx))
        w("\t\t\ta: %s" % ",".join(str(i) for i in idx))
        w("\t\t} ")
        w("\t\tWeights: *%d {" % len(idx))
        w("\t\t\ta: %s" % ",".join("1" for _ in idx))
        w("\t\t} ")
        w("\t\tTransform: *16 {")
        w("\t\t\ta: %s" % ",".join("%.6f" % v for v in inv.colmaj()))
        w("\t\t} ")
        w("\t\tTransformLink: *16 {")
        w("\t\t\ta: %s" % ",".join("%.6f" % v for v in link.colmaj()))
        w("\t\t} ")
        w("\t}")
    w("}")

    w("Connections:  {")
    w("\tC: \"OO\",%d,0" % model_id)
    for i, b in enumerate(bones):
        target = bone_ids[b["parent"]] if b["parent"] >= 0 else 0
        w("\tC: \"OO\",%d,%d" % (bone_ids[i], target))
    w("\tC: \"OO\",%d,%d" % (geom_id, model_id))
    w("\tC: \"OO\",%d,%d" % (deformer_id, geom_id))
    for bi in sorted(clusters):
        w("\tC: \"OO\",%d,%d" % (cluster_id[bi], deformer_id))
        w("\tC: \"OO\",%d,%d" % (bone_ids[bi], cluster_id[bi]))
    w("}")

    open(out_path, "w").write("\n".join(out) + "\n")
    print("wrote %s: %d bones, %d verts, %d skinned boxes" %
          (out_path, len(bones), len(verts), len(clusters)))


if __name__ == "__main__":
    main(sys.argv)
