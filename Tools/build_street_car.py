#!/usr/bin/env python3
"""Generate the detailed street car for Map 3 (the KoocheAbuzar crossroads).

Replaces the seven cube parts (Car1Body/Cabin/Glass/Wheel0-3) that the
Blender world build left standing at the north edge of the court with a
properly modelled car, one OBJ per material-group so every part keeps
its own authored material in the .kimia file:

  car_body.obj    lofted body shell (front +Z, width X, ground Y=0)
  car_cabin.obj   roof panel + A/B/C pillars (body paint)
  car_glass.obj   glasshouse canopy (separate tinted surface)
  car_grille.obj  front intake panel
  car_chrome.obj  bumpers' bright strips, grille slats, exhaust tip
  car_bumper.obj  front/rear bumper volumes + wheel-arch liners
  car_light_head.obj / car_light_tail.obj  lamp housings (emissive)
  car_mirror.obj  door mirrors, stalks included
  car_wheel_tire.obj  lathed tyre with a centre tread groove
  car_wheel_rim.obj   symmetric rim: lip, disc and five spokes/side

Local space (before the entity transform): front +Z, length 4.1 m,
width 1.8 m, roof 1.46 m, wheels at (+-0.80, 0.335, +-1.15), radius
0.335. The Car1 entities in Worlds/kooche_abuzar.kimia carry the old
placement (centre -3.6, 0, -15.3, rotY +90deg so the nose faces +X);
this script only writes the meshes, apply_world.py-side wiring is a
manual entity edit documented in Documentation/CineRender.md.

Run:  python3 Tools/build_street_car.py   ->  Worlds/car/*.obj
"""

import math
import os

OUT = os.path.join(os.path.dirname(__file__), "..", "Worlds", "car")


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    l = math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
    return (a[0] / l, a[1] / l, a[2] / l) if l > 0 else (0.0, 0.0, 0.0)


class Mesh:
    def __init__(self):
        self.verts = []
        self.faces = []

    def add_vert(self, p):
        self.verts.append(p)
        return len(self.verts) - 1

    def tri(self, a, b, c):
        self.faces.append((a, b, c))

    def quad(self, a, b, c, d):
        self.tri(a, b, c)
        self.tri(a, c, d)

    def signed_volume(self):
        total = 0.0
        for a, b, c in self.faces:
            pa, pb, pc = self.verts[a], self.verts[b], self.verts[c]
            total += (pa[0] * (pb[1] * pc[2] - pb[2] * pc[1])
                      - pa[1] * (pb[0] * pc[2] - pb[2] * pc[0])
                      + pa[2] * (pb[0] * pc[1] - pb[1] * pc[0])) / 6.0
        return total

    def finish(self, path, check=True):
        if check and self.signed_volume() < 0:
            self.faces = [(a, c, b) for a, b, c in self.faces]
        # Smooth vertex normals (area weighted).
        normals = [[0.0, 0.0, 0.0] for _ in self.verts]
        for a, b, c in self.faces:
            pa, pb, pc = self.verts[a], self.verts[b], self.verts[c]
            n = cross(sub(pb, pa), sub(pc, pa))
            for idx in (a, b, c):
                normals[idx][0] += n[0]
                normals[idx][1] += n[1]
                normals[idx][2] += n[2]
        lines = ["# KIMIA detailed street car part (Tools/build_street_car.py)"]
        for v in self.verts:
            lines.append(f"v {v[0]:.5f} {v[1]:.5f} {v[2]:.5f}")
        for n in normals:
            nn = norm(tuple(n))
            lines.append(f"vn {nn[0]:.5f} {nn[1]:.5f} {nn[2]:.5f}")
        for a, b, c in self.faces:
            lines.append(f"f {a + 1}//{a + 1} {b + 1}//{b + 1} {c + 1}//{c + 1}")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as fh:
            fh.write("\n".join(lines) + "\n")
        print(f"wrote {path}: {len(self.verts)} verts, {len(self.faces)} faces")


# Closed-loop section template (x, y) walked from the bottom-left, up
# the left flank, over the crown, down the right flank and under the
# floor. Sections run front (+Z) to rear (-Z).
SECTION = [(-1.00, 0.00), (-1.00, 0.42), (-0.94, 0.72), (-0.70, 0.92),
           (-0.34, 1.00), (0.00, 1.02), (0.34, 1.00), (0.70, 0.92),
           (0.94, 0.72), (1.00, 0.42), (1.00, 0.00), (0.00, -0.10)]


def loft(mesh, sections, cap_front=True, cap_rear=True):
    """sections: [(z, half_width, y_bottom, y_top), ...] front -> rear."""
    rings = []
    for z, w, yb, yt in sections:
        ring = []
        for fx, fy in SECTION:
            y = yb + fy * (yt - yb) if fy >= 0 else yb + fy * (yt - yb)
            ring.append(mesh.add_vert((fx * w, y, z)))
        rings.append(ring)
    for i in range(len(rings) - 1):
        a_ring, b_ring = rings[i], rings[i + 1]
        k = len(a_ring)
        for j in range(k):
            jn = (j + 1) % k
            mesh.quad(a_ring[j], a_ring[jn], b_ring[jn], b_ring[j])
    for ring, front in ((rings[0], True), (rings[-1], False)):
        if front and not cap_front:
            continue
        if not front and not cap_rear:
            continue
        pts = [mesh.verts[i] for i in ring]
        cx = sum(p[0] for p in pts) / len(pts)
        cy = sum(p[1] for p in pts) / len(pts)
        cz = sum(p[2] for p in pts) / len(pts)
        c = mesh.add_vert((cx, cy, cz))
        k = len(ring)
        for j in range(k):
            jn = (j + 1) % k
            if front:
                mesh.tri(c, ring[jn], ring[j])
            else:
                mesh.tri(c, ring[j], ring[jn])


def surface_grid(mesh, rows):
    """Open surface from rows of points (row = cross-section). Used for
    the roof panel; winding faces +Y by construction (rows run +Z->-Z,
    points across run -X->+X)."""
    grid = [[mesh.add_vert(p) for p in row] for row in rows]
    for i in range(len(grid) - 1):
        for j in range(len(grid[i]) - 1):
            mesh.quad(grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j])


def box(mesh, cx, cy, cz, sx, sy, sz):
    x0, x1 = cx - sx / 2, cx + sx / 2
    y0, y1 = cy - sy / 2, cy + sy / 2
    z0, z1 = cz - sz / 2, cz + sz / 2
    v = [mesh.add_vert(p) for p in [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
                                    (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]]
    faces = [(0, 1, 2, 3), (5, 4, 7, 6), (4, 0, 3, 7), (1, 5, 6, 2), (3, 2, 6, 7), (4, 5, 1, 0)]
    for a, b, c, d in faces:
        mesh.quad(v[a], v[b], v[c], v[d])


def tapered_box(mesh, p1, p2, w1, w2, d1, d2, ref=(1.0, 0.0, 0.0)):
    """A strut between two points (pillars, mirror stalks), widths
    across `ref`, depths perpendicular to the strut axis."""
    axis = norm(sub(p2, p1))
    side = cross(axis, ref)
    if math.sqrt(side[0] ** 2 + side[1] ** 2 + side[2] ** 2) < 1e-6:
        side = cross(axis, (0.0, 0.0, 1.0))
    side = norm(side)
    up = norm(cross(side, axis))
    rings = []
    for p, w, d in ((p1, w1, d1), (p2, w2, d2)):
        ring = []
        for sw, uw in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            q = (p[0] + side[0] * sw * w / 2 + up[0] * uw * d / 2,
                 p[1] + side[1] * sw * w / 2 + up[1] * uw * d / 2,
                 p[2] + side[2] * sw * w / 2 + up[2] * uw * d / 2)
            ring.append(mesh.add_vert(q))
        rings.append(ring)
    for i in range(4):
        j = (i + 1) % 4
        mesh.quad(rings[0][i], rings[0][j], rings[1][j], rings[1][i])
    mesh.quad(rings[0][3], rings[0][2], rings[0][1], rings[0][0])
    mesh.quad(rings[1][0], rings[1][1], rings[1][2], rings[1][3])


def cylinder(mesh, center, axis, radius, length, seg=20, radius2=None):
    """Cylinder with caps; axis 'x' or 'z'; radius tapers to radius2."""
    r2 = radius if radius2 is None else radius2
    cx, cy, cz = center
    rings = []
    for t, r in ((-length / 2, radius), (length / 2, r2)):
        ring = []
        for i in range(seg):
            a = 2 * math.pi * i / seg
            ca, sa = math.cos(a) * r, math.sin(a) * r
            if axis == "x":
                ring.append(mesh.add_vert((cx + t, cy + ca, cz + sa)))
            else:
                ring.append(mesh.add_vert((cx + ca, cy + sa, cz + t)))
        rings.append(ring)
    for i in range(seg):
        j = (i + 1) % seg
        mesh.quad(rings[0][i], rings[0][j], rings[1][j], rings[1][i])
    for ring, off in ((rings[0], -length / 2), (rings[1], length / 2)):
        ctr = (center[0] + (off if axis == "x" else 0),
               center[1] + (off if axis == "z" else 0),
               center[2] + (off if axis == "z" else 0) + (0 if axis == "z" else 0))
        if axis == "x":
            ctr = (center[0] + off, center[1], center[2])
        else:
            ctr = (center[0], center[1], center[2] + off)
        c = mesh.add_vert(ctr)
        for i in range(seg):
            j = (i + 1) % seg
            if off < 0:
                mesh.tri(c, ring[j], ring[i])
            else:
                mesh.tri(c, ring[i], ring[j])


def lathe_x(mesh, profile, seg=28):
    """Revolve an (x, radius) profile around the X axis (a wheel)."""
    rings = []
    for x, r in profile:
        ring = []
        for i in range(seg):
            a = 2 * math.pi * i / seg
            ring.append(mesh.add_vert((x, math.cos(a) * r, math.sin(a) * r)))
        rings.append(ring)
    for k in range(len(rings) - 1):
        for i in range(seg):
            j = (i + 1) % seg
            mesh.quad(rings[k][i], rings[k][j], rings[k + 1][j], rings[k + 1][i])


def build_body():
    m = Mesh()
    sections = [
        (2.05, 0.76, 0.20, 0.60),   # nose tip
        (1.88, 0.84, 0.15, 0.76),   # leading edge
        (1.50, 0.88, 0.14, 0.86),   # hood
        (1.10, 0.90, 0.15, 0.90),   # cowl
        (0.55, 0.90, 0.16, 0.92),   # front door
        (-0.35, 0.90, 0.16, 0.92),  # rear door
        (-1.05, 0.91, 0.16, 0.93),  # rear quarter
        (-1.55, 0.90, 0.17, 0.92),  # trunk shoulder
        (-1.90, 0.87, 0.19, 0.85),  # trunk rear
        (-2.05, 0.82, 0.24, 0.76),  # rear face
    ]
    loft(m, sections)
    m.finish(os.path.join(OUT, "car_body.obj"))


def build_glass():
    m = Mesh()
    sections = [
        (1.02, 0.58, 0.84, 0.98),   # windshield base
        (0.62, 0.73, 0.86, 1.26),   #                windshield
        (0.22, 0.76, 0.88, 1.40),   #                roof front
        (-0.60, 0.75, 0.88, 1.40),  #                roof rear
        (-1.02, 0.72, 0.88, 1.30),  #                rear glass top
        (-1.32, 0.62, 0.88, 1.00),  #                rear glass base
    ]
    loft(m, sections)
    m.finish(os.path.join(OUT, "car_glass.obj"))


def build_cabin():
    m = Mesh()
    # Roof panel: shallow crowned surface from windshield header to the
    # rear-glass header, slightly wider than the glass beneath it.
    rows = []
    for z, w, y in ((0.30, 0.66, 1.405), (0.05, 0.70, 1.44), (-0.35, 0.70, 1.45),
                    (-0.70, 0.68, 1.415), (-0.95, 0.63, 1.36)):
        row = []
        for fx in (-1.0, -0.7, -0.35, 0.0, 0.35, 0.7, 1.0):
            crown = 1.0 - fx * fx
            row.append((fx * w, y + crown * 0.035, z))
        rows.append(row)
    surface_grid(m, rows)
    # Pillars: A (sloping), B (thin, upright), C (broad, sloping in).
    for sx in (-1, 1):
        tapered_box(m, (sx * 0.70, 0.90, 0.92), (sx * 0.68, 1.40, 0.30), 0.07, 0.06, 0.16, 0.10)
        tapered_box(m, (sx * 0.74, 0.88, -0.05), (sx * 0.71, 1.42, -0.18), 0.045, 0.045, 0.10, 0.10)
        tapered_box(m, (sx * 0.72, 0.88, -1.02), (sx * 0.66, 1.38, -0.68), 0.20, 0.16, 0.14, 0.10)
    m.finish(os.path.join(OUT, "car_cabin.obj"), check=False)


def build_grille():
    m = Mesh()
    box(m, 0.0, 0.47, 2.04, 1.14, 0.22, 0.10)
    m.finish(os.path.join(OUT, "car_grille.obj"))


def build_chrome():
    m = Mesh()
    # Grille slats (3 bright bars over the intake).
    for y in (0.41, 0.47, 0.53):
        box(m, 0.0, y, 2.095, 1.02, 0.028, 0.02)
    # Front / rear bumper bright strips.
    box(m, 0.0, 0.34, 2.11, 1.66, 0.05, 0.03)
    box(m, 0.0, 0.40, -2.10, 1.62, 0.05, 0.03)
    # Exhaust tip.
    cylinder(m, (0.48, 0.16, -2.10), "z", 0.045, 0.20, 14)
    m.finish(os.path.join(OUT, "car_chrome.obj"))


def build_bumpers():
    m = Mesh()
    box(m, 0.0, 0.30, 2.02, 1.74, 0.24, 0.20)   # front bumper volume
    box(m, 0.0, 0.34, -2.02, 1.70, 0.26, 0.20)  # rear bumper volume
    # Wheel-arch liners: dark discs behind the tyres so the body reads
    # as made, not booleaned, at the wells.
    for sx in (-1, 1):
        for sz in (1.15, -1.15):
            cylinder(m, (sx * 0.84, 0.38, sz), "x", 0.405, 0.10, 24)
    m.finish(os.path.join(OUT, "car_bumper.obj"))


def build_lights():
    head = Mesh()
    for sx in (-1, 1):
        cylinder(head, (sx * 0.58, 0.64, 2.06), "z", 0.115, 0.07, 18)
        cylinder(head, (sx * 0.58, 0.64, 2.10), "z", 0.085, 0.03, 18)
    head.finish(os.path.join(OUT, "car_light_head.obj"))
    tail = Mesh()
    for sx in (-1, 1):
        box(tail, sx * 0.58, 0.68, -2.07, 0.44, 0.11, 0.06)
    tail.finish(os.path.join(OUT, "car_light_tail.obj"))


def build_mirrors():
    m = Mesh()
    for sx in (-1, 1):
        tapered_box(m, (sx * 0.82, 1.00, 0.62), (sx * 0.97, 1.08, 0.58), 0.035, 0.03, 0.05, 0.045)
        box(m, sx * 1.00, 1.10, 0.58, 0.07, 0.13, 0.20)
    m.finish(os.path.join(OUT, "car_mirror.obj"))


def build_wheels():
    tyre = Mesh()
    # (x, radius): bead -> shoulder -> tread (centre groove) -> shoulder.
    profile = [(-0.075, 0.190), (-0.115, 0.255), (-0.125, 0.300), (-0.110, 0.328),
               (-0.055, 0.338), (0.000, 0.330), (0.055, 0.338), (0.110, 0.328),
               (0.125, 0.300), (0.115, 0.255), (0.075, 0.190)]
    lathe_x(tyre, profile, 30)
    tyre.finish(os.path.join(OUT, "car_wheel_tire.obj"))

    rim = Mesh()
    # Symmetric so one mesh serves both sides of the car: lip rings,
    # inset disc, five spokes and hub caps on each face.
    lathe_x(rim, [(-0.085, 0.185), (-0.095, 0.150), (-0.020, 0.145), (0.020, 0.145),
                  (0.095, 0.150), (0.085, 0.185)], 24)
    for face in (-1, 1):
        for k in range(5):
            a = 2 * math.pi * k / 5 + 0.35
            ca, sa = math.cos(a), math.sin(a)
            p1 = (face * 0.105, ca * 0.035, sa * 0.035)
            p2 = (face * 0.105, ca * 0.165, sa * 0.165)
            tapered_box(rim, p1, p2, 0.045, 0.065, 0.032, 0.032)
        cylinder(rim, (face * 0.10, 0.0, 0.0), "x", 0.052, 0.05, 16)
    rim.finish(os.path.join(OUT, "car_wheel_rim.obj"))


def main():
    build_body()
    build_glass()
    build_cabin()
    build_grille()
    build_chrome()
    build_bumpers()
    build_lights()
    build_mirrors()
    build_wheels()


if __name__ == "__main__":
    main()
