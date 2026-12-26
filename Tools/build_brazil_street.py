#!/usr/bin/env python3
"""Build Worlds/brazil_street.kimia — «فوتبال خیابونی برزیل» (Brazil Street
Football), the Copacabana beach-court district of Street League.

The playable geometry is the KoocheAbuzar crossroads pitch (same goals,
lines, squad slots, ball and player spawn — the game rules carry over
unchanged); everything visible is rethemed for Rio: sand court and
ground, palms instead of street trees, pastel beachfront blocks,
Brazilian green/yellow/blue bands and banners, a yellow taxi (the
detailed Car1), Copacabana wave stripes along the east promenade,
beach umbrellas by the far goal, Brazilian flags on the far wall, and
the Corcovado + Christ silhouette and Sugarloaf over the bay beyond
the far side. Deterministic: rerunning rebuilds the same file.
"""
import pathlib
import re

SRC = pathlib.Path("Worlds/kooche_abuzar.kimia")
DST = pathlib.Path("Worlds/brazil_street.kimia")
F = r"-?\d+(?:\.\d+)?"


def set_color(line, rgb):
    out, n = re.subn(rf"color {F} {F} {F}",
                     "color {:.6f} {:.6f} {:.6f}".format(*rgb), line, count=1)
    assert n == 1, line
    return out


def set_kv(line, key, val):
    out, n = re.subn(rf"\b{key} {F}", f"{key} {val:.6f}", line, count=1)
    assert n == 1, (key, line)
    return out


def set_scale(line, sx, sy, sz):
    out, n = re.subn(rf"scale {F} {F} {F}",
                     f"scale {sx:.6f} {sy:.6f} {sz:.6f}", line, count=1)
    assert n == 1, line
    return out


def set_pos_y(line, y):
    out, n = re.subn(rf"(pos {F}) {F} ({F})", rf"\g<1> {y:.6f} \g<2>", line, count=1)
    assert n == 1, line
    return out


def drop_texture(line):
    return re.sub(r" texture \S+", "", line, count=1)


def trailing_digit(name):
    m = re.search(r"(\d+)$", name)
    return int(m.group(1)) if m else 0


BODIES = {
    "BldSWBody": (0.93, 0.86, 0.64), "BldSW2Body": (0.96, 0.72, 0.52),
    "BldSW3Body": (0.93, 0.68, 0.62), "BldSEBody": (0.58, 0.86, 0.70),
    "BldSE2Body": (0.54, 0.76, 0.92), "BldSE3Body": (0.94, 0.94, 0.91),
    "BldN1Body": (0.96, 0.81, 0.36), "BldN2Body": (0.58, 0.82, 0.46),
    "BldS1Body": (0.92, 0.62, 0.42), "BldS2Body": (0.42, 0.82, 0.80),
}
SIGNS = [(0.08, 0.60, 0.25), (0.97, 0.78, 0.10), (0.10, 0.30, 0.70)]
SHOPS = [(0.08, 0.55, 0.25), (0.95, 0.75, 0.12), (0.15, 0.35, 0.75), (0.92, 0.92, 0.92)]
CRATES = [(0.85, 0.70, 0.40), (0.20, 0.60, 0.30), (0.95, 0.75, 0.15)]
FANS = [(0.08, 0.55, 0.25), (0.97, 0.78, 0.10), (0.12, 0.32, 0.72), (0.94, 0.94, 0.94)]
LINE_COL = (0.99, 0.96, 0.66)

sign_i = shop_i = 0
out = []
stats = {}


def bump(key):
    stats[key] = stats.get(key, 0) + 1


for line in SRC.read_text().splitlines():
    # Header / profile.
    if line.startswith("# world name"):
        line = "# world name BrazilStreet"; bump("header"); out.append(line); continue
    if line.startswith("# profile title"):
        line = "# profile title فوتبال خیابونی برزیل: ساحل کوباکابانا"; bump("header"); out.append(line); continue
    if line.startswith("# profile environment"):
        line = "# profile environment sand"; bump("header"); out.append(line); continue
    if line.startswith("# profile surface"):
        line = "# profile surface sand"; bump("header"); out.append(line); continue
    if line.startswith("# profile time"):
        line = "# profile time 17.600000"; bump("header"); out.append(line); continue
    if line.startswith("# profile weather"):
        line = "# profile weather 0.050000 0.200000"; bump("header"); out.append(line); continue
    m = re.match(r'e "([^"]+)"', line)
    if not m:
        out.append(line); continue
    name = m.group(1)
    if name == "Ground":
        line = set_scale(line, 240, 1, 200)
        line = set_color(line, (0.55, 0.46, 0.31))
        line = set_kv(line, "rough", 1.0); line = set_kv(line, "wet", 0.0); line = set_kv(line, "refl", 0.0)
        bump("ground")
    elif name == "Court":
        line = drop_texture(line)
        line = set_color(line, (0.58, 0.48, 0.32))
        line = set_kv(line, "rough", 0.95); line = set_kv(line, "wet", 0.0); line = set_kv(line, "refl", 0.0)
        bump("court")
    elif name.startswith("Sidewalk"):
        line = drop_texture(line)
        line = set_color(line, (0.52, 0.43, 0.29)); bump("sidewalk")
    elif name in ("CurbW", "CurbE"):
        line = set_color(line, (0.92, 0.90, 0.84)); bump("curb")
    elif name.startswith("Wall_"):
        col = {"Wall_S": (0.86, 0.73, 0.53), "Wall_N": (0.80, 0.66, 0.46),
               "Wall_E": (0.84, 0.71, 0.51), "Wall_W": (0.78, 0.64, 0.44)}[name]
        line = set_color(line, col); bump("wall")
    elif name.startswith("Band_"):
        col = {"Band_S": (0.07, 0.52, 0.24), "Band_N": (0.95, 0.74, 0.10),
               "Band_E": (0.10, 0.30, 0.65), "Band_W": (0.07, 0.52, 0.24)}[name]
        line = set_color(line, col); bump("band")
    elif name.startswith("Circle"):
        line = set_color(line, (0.96, 0.74, 0.10)); bump("circle")
    elif name.startswith(("Line", "Box", "PenaltyBox")):
        line = set_color(line, (0.09, 0.48, 0.22)); bump("lines")
    elif name in ("CenterSpot", "SpotS", "SpotN"):
        line = set_color(line, (0.98, 0.80, 0.12)); bump("spots")
    elif name in ("GoalSPostLeft", "GoalSPostRight", "GoalSBar",
                "GoalNPostLeft", "GoalNPostRight", "GoalNBar"):
        line = set_color(line, (0.42, 0.24, 0.14))
        line = set_kv(line, "rough", 0.72); line = set_kv(line, "metal", 0.55); bump("rustgoal")
    elif name in ("FlagGoalSL", "FlagGoalSR", "FlagGoalNL", "FlagGoalNR"):
        line = set_color(line, (0.08, 0.40, 0.18)); bump("flagpole")
    elif name in ("FlagGoalSLC", "FlagGoalSRC"):
        line = set_color(line, (0.06, 0.55, 0.22)); line += " wind 0.800000"; bump("flagclothS")
    elif name in ("FlagGoalNLC", "FlagGoalNRC"):
        line = set_color(line, (0.97, 0.78, 0.10)); line += " wind 0.800000"; bump("flagclothN")
    elif re.fullmatch(r"Tree\dTrunk", name):
        line = set_color(line, (0.45, 0.34, 0.20))
        line = set_pos_y(line, 1.5); line = set_scale(line, 0.16, 3.0, 0.16); bump("palmtrunk")
    elif re.fullmatch(r"Tree\dLeaf0", name):
        line = set_color(line, (0.14, 0.52, 0.20))
        line = set_pos_y(line, 2.95); line = set_scale(line, 1.5, 0.50, 1.5); line += " wind 0.550000"; bump("palmleaf")
    elif re.fullmatch(r"Tree\dLeaf[12]", name):
        col = (0.18, 0.58, 0.24) if name.endswith("1") else (0.12, 0.48, 0.18)
        line = set_color(line, col)
        line = set_pos_y(line, 2.75); line = set_scale(line, 1.1, 0.42, 1.1); line += " wind 0.450000"; bump("palmleaf")
    elif name in BODIES:
        line = set_color(line, BODIES[name]); bump("bodies")
    elif re.fullmatch(r"Bld.*BalR?\d*", name):
        line = set_color(line, (0.93, 0.93, 0.90)); bump("balconies")
    elif name.endswith("ParapetF"):
        line = set_color(line, (0.08, 0.50, 0.24)); bump("parapets")
    elif re.fullmatch(r"Bld.*Sign\d*", name):
        line = set_color(line, SIGNS[sign_i % 3]); sign_i += 1; bump("signs")
    elif re.fullmatch(r"Bld.*Shop\d*", name):
        line = set_color(line, SHOPS[shop_i % 4]); shop_i += 1; bump("shops")
    elif name in ("BazaarPillarL", "BazaarPillarR"):
        line = set_color(line, (0.92, 0.90, 0.85)); bump("bazaar")
    elif name == "BazaarLintel":
        line = set_color(line, (0.08, 0.50, 0.24)); bump("bazaar")
    elif name == "BazaarBand":
        line = set_color(line, (0.95, 0.74, 0.10)); bump("bazaar")
    elif name.startswith("Lamp") and (name.endswith("Pole") or name.endswith("Arm")):
        line = set_color(line, (0.12, 0.30, 0.20)); bump("lamps")
    elif name == "TeaFloor":
        line = set_color(line, (0.70, 0.60, 0.42)); bump("kiosk")
    elif name == "TeaCounter":
        line = set_color(line, (0.93, 0.92, 0.88)); bump("kiosk")
    elif name == "TeaSamovar":
        line = set_color(line, (0.92, 0.72, 0.16)); bump("kiosk")
    elif name == "Carpet":
        line = set_color(line, (0.08, 0.55, 0.26)); bump("banner")
    elif name == "CarpetBorder":
        line = set_color(line, (0.97, 0.78, 0.10)); bump("banner")
    elif name == "BikeFrame":
        line = set_color(line, (0.08, 0.50, 0.25)); bump("bike")
    elif name == "BikeSeat":
        line = set_color(line, (0.35, 0.22, 0.14)); bump("bike")
    elif name in ("BenchW", "BenchE"):
        line = set_color(line, (0.15, 0.45, 0.30)); bump("bench")
    elif name.startswith("Crate_"):
        line = set_color(line, CRATES[trailing_digit(name) % 3]); bump("crates")
    elif name.startswith("Bin"):
        line = set_color(line, (0.12, 0.35, 0.75)); bump("bins")
    elif name.startswith("TeaStool"):
        line = set_color(line, (0.95, 0.75, 0.15)); bump("stools")
    elif re.fullmatch(r"Fan\dBody", name):
        line = set_color(line, FANS[(trailing_digit(name) - 1) % 4]); bump("fans")
    elif name == "Player" or name.startswith("Team1Slot") or name.startswith("Team2Slot"):
        line += " sss 0.550000 sheen 0.500000"; bump("playersss")
    elif name == "Ball":
        line += " sheen 0.250000"; bump("ballsheen")
    elif name == "Car1Body":
        line = set_color(line, (0.88, 0.64, 0.08)); bump("taxi")
    elif name == "Car2Body":
        line = set_color(line, (0.08, 0.50, 0.25)); bump("cars")
    elif name == "Car3Body":
        line = set_color(line, (0.10, 0.30, 0.70)); bump("cars")
    elif name.startswith("Ridge"):
        line = set_color(line, (0.32, 0.50, 0.40)); bump("hills")
    elif name.startswith("Far"):
        line = set_color(line, (0.35, 0.52, 0.45)); bump("hills")
    out.append(line)

# --- Appended Rio landmarks & dressing ---
extra = [
    'e "OceanE" mesh plane pos 42.000000 0.020000 0.000000 scale 56.000000 1.000000 120.000000 color 0.050000 0.360000 0.580000 rough 0.120000 metal 0.000000 wet 1.000000 refl 0.550000',
    'e "OceanFar" mesh plane pos 0.000000 0.018000 -80.000000 scale 260.000000 1.000000 52.000000 color 0.060000 0.380000 0.600000 rough 0.120000 metal 0.000000 wet 1.000000 refl 0.550000',
    'e "MtnWest" mesh cube pos -24.000000 3.500000 -42.000000 scale 34.000000 7.000000 13.000000 color 0.300000 0.500000 0.400000 rough 1.000000 metal 0.000000',
    'e "MtnBase" mesh cube pos 0.000000 2.000000 -46.000000 scale 84.000000 4.000000 15.000000 color 0.260000 0.470000 0.360000 rough 1.000000 metal 0.000000',
    'e "MtnMid" mesh cube pos 22.000000 3.500000 -33.000000 scale 18.000000 7.000000 10.000000 color 0.240000 0.490000 0.380000 rough 1.000000 metal 0.000000',
    'e "MtnPeak" mesh cube pos 10.000000 4.000000 -26.000000 scale 13.000000 8.000000 9.000000 color 0.200000 0.490000 0.350000 rough 1.000000 metal 0.000000',
    'e "MtnPeak2" mesh cube pos 10.000000 8.200000 -26.000000 scale 7.000000 3.600000 6.000000 color 0.220000 0.500000 0.370000 rough 1.000000 metal 0.000000',
    'e "ChristPed" mesh cube pos 10.000000 10.400000 -26.000000 scale 1.800000 0.900000 1.800000 color 0.870000 0.850000 0.780000 rough 0.900000 metal 0.000000',
    'e "ChristBody" mesh cube pos 10.000000 12.100000 -26.000000 scale 0.800000 2.600000 0.600000 color 0.900000 0.880000 0.800000 rough 0.900000 metal 0.000000 emissive 0.350000 0.340000 0.300000',
    'e "ChristArms" mesh cube pos 10.000000 12.700000 -26.000000 scale 4.000000 0.550000 0.550000 color 0.900000 0.880000 0.800000 rough 0.900000 metal 0.000000 emissive 0.350000 0.340000 0.300000',
    'e "Sugarloaf1" mesh sphere pos 24.000000 2.000000 -33.000000 scale 9.000000 4.000000 9.000000 color 0.420000 0.540000 0.440000 rough 1.000000 metal 0.000000',
    'e "Sugarloaf2" mesh sphere pos 24.000000 5.000000 -33.000000 scale 6.000000 5.000000 6.000000 color 0.440000 0.550000 0.450000 rough 1.000000 metal 0.000000',
    'e "Sugarloaf3" mesh sphere pos 24.000000 8.500000 -33.000000 scale 3.200000 4.500000 3.200000 color 0.460000 0.560000 0.460000 rough 1.000000 metal 0.000000',
]
# Copacabana wave promenade: diagonal black/white bands on the east sidewalk.
for i in range(25):
    z = -13.2 + i * 1.1
    sgn = 1.0 if i % 2 == 0 else -1.0
    col = "0.080000 0.080000 0.090000" if i % 2 == 0 else "0.930000 0.920000 0.890000"
    extra.append(
        f'e "CopaStripe{i:02d}" mesh cube rot 0.000000 {sgn * 0.271944:.6f} 0.000000 0.962418 '
        f'pos 7.450000 0.128000 {z:.6f} scale 2.050000 0.030000 0.620000 color {col} '
        f'rough 0.900000 metal 0.000000')
# Brazilian flags on the far wall, above the far goal.
for i, x in enumerate((-5.8, 0.0, 5.8), start=1):
    extra.append(f'e "FlagBR{i}" mesh cube pos {x:.6f} 3.100000 -12.400000 scale 1.700000 1.100000 0.060000 '
                 f'color 0.070000 0.520000 0.240000 rough 0.800000 metal 0.000000 wind 1.000000')
    extra.append(f'e "FlagBR{i}Dia" mesh cube rot 0.000000 0.000000 0.382683 0.923880 '
                 f'pos {x:.6f} 3.100000 -12.360000 scale 0.660000 0.660000 0.070000 '
                 f'color 0.970000 0.780000 0.100000 rough 0.800000 metal 0.000000 wind 1.000000')
    extra.append(f'e "FlagBR{i}Dot" mesh sphere pos {x:.6f} 3.100000 -12.340000 '
                 f'scale 0.360000 0.360000 0.090000 color 0.100000 0.250000 0.650000 '
                 f'rough 0.600000 metal 0.000000')
# Beach umbrellas and towels in front of the far wall.
extra += [
    'e "UmbrellaW" mesh sphere pos -7.400000 1.550000 -12.000000 scale 1.900000 0.550000 1.900000 color 0.960000 0.780000 0.100000 rough 0.800000 metal 0.000000 wind 1.000000',
    'e "UmbrellaWPole" mesh cube pos -7.400000 0.750000 -12.000000 scale 0.060000 1.500000 0.060000 color 0.850000 0.850000 0.850000 rough 0.600000 metal 0.300000',
    'e "UmbrellaE" mesh sphere pos 7.200000 1.550000 -12.000000 scale 1.900000 0.550000 1.900000 color 0.070000 0.520000 0.240000 rough 0.800000 metal 0.000000 wind 1.000000',
    'e "UmbrellaEPole" mesh cube pos 7.200000 0.750000 -12.000000 scale 0.060000 1.500000 0.060000 color 0.850000 0.850000 0.850000 rough 0.600000 metal 0.300000',
    'e "TowelW" mesh cube pos -7.300000 0.130000 -11.200000 scale 1.300000 0.030000 0.650000 color 0.100000 0.300000 0.700000 rough 0.900000 metal 0.000000',
    'e "TowelE" mesh cube pos 7.100000 0.130000 -11.200000 scale 1.300000 0.030000 0.650000 color 0.940000 0.940000 0.940000 rough 0.900000 metal 0.000000',
]

# Posters and graffiti (geometry decals): vivid flats on the far and side
# walls, plus sprayed stripes low on the far wall.
extra += [
    'e "PosterWBack" mesh cube pos -8.700000 2.300000 -12.410000 scale 1.300000 1.700000 0.050000 color 0.940000 0.930000 0.880000 rough 0.850000 metal 0.000000',
    'e "PosterW" mesh cube pos -8.700000 2.300000 -12.390000 scale 1.150000 1.500000 0.060000 color 0.850000 0.150000 0.450000 rough 0.800000 metal 0.000000',
    'e "PosterWSun" mesh sphere pos -8.700000 2.600000 -12.360000 scale 0.500000 0.500000 0.080000 color 0.970000 0.780000 0.100000 rough 0.700000 metal 0.000000',
    'e "PosterEBack" mesh cube pos 8.700000 2.300000 -12.410000 scale 1.300000 1.700000 0.050000 color 0.940000 0.930000 0.880000 rough 0.850000 metal 0.000000',
    'e "PosterE" mesh cube pos 8.700000 2.300000 -12.390000 scale 1.150000 1.500000 0.060000 color 0.950000 0.450000 0.080000 rough 0.800000 metal 0.000000',
    'e "PosterESeo" mesh sphere pos 8.700000 2.600000 -12.360000 scale 0.500000 0.500000 0.080000 color 0.100000 0.350000 0.750000 rough 0.700000 metal 0.000000',
    'e "PosterSideE1" mesh cube pos 8.030000 2.200000 -6.000000 scale 0.060000 1.500000 1.150000 color 0.080000 0.650000 0.750000 rough 0.800000 metal 0.000000',
    'e "PosterSideE2" mesh cube pos 8.030000 2.200000 4.500000 scale 0.060000 1.500000 1.150000 color 0.900000 0.750000 0.100000 rough 0.800000 metal 0.000000',
    'e "PosterSideW1" mesh cube pos -8.030000 2.200000 -3.000000 scale 0.060000 1.500000 1.150000 color 0.900000 0.300000 0.550000 rough 0.800000 metal 0.000000',
    'e "PosterSideW2" mesh cube pos -8.030000 2.200000 6.000000 scale 0.060000 1.500000 1.150000 color 0.120000 0.350000 0.800000 rough 0.800000 metal 0.000000',
]
graffiti_cols = ["0.070000 0.520000 0.240000", "0.970000 0.780000 0.100000",
                 "0.850000 0.200000 0.550000", "0.080000 0.650000 0.750000",
                 "0.950000 0.450000 0.080000"]
graffiti_pos = [(-7.4, 0.8), (-6.2, 1.3), (-4.9, 0.7), (-3.4, 1.5), (-2.0, 0.9),
                (-0.6, 1.4), (0.9, 0.75), (2.3, 1.35), (3.8, 0.85), (5.1, 1.45),
                (6.4, 0.7), (7.5, 1.25), (-5.6, 1.9), (4.5, 2.0)]
for i, (gx, gy) in enumerate(graffiti_pos):
    gw = 0.55 + (i * 37 % 40) / 100.0
    extra.append(
        f'e "Graffiti{i:02d}" mesh cube pos {gx:.6f} {gy:.6f} -12.440000 '
        f'scale {gw:.6f} 0.180000 0.050000 color {graffiti_cols[i % 5]} '
        f'rough 0.750000 metal 0.000000')
# Street clutter: bottles, cans and cardboard by the kiosk and walls.
bottle_cols = ["0.080000 0.450000 0.180000", "0.550000 0.300000 0.060000", "0.100000 0.300000 0.700000"]
for i, (bx, bz) in enumerate([(-8.9, -5.2), (-9.1, -4.7), (-8.8, -6.0), (-9.0, 3.5), (9.0, -11.6), (8.9, -11.3)]):
    extra.append(
        f'e "ClutterBottle{i}" mesh cube pos {bx:.6f} 0.130000 {bz:.6f} '
        f'scale 0.080000 0.260000 0.080000 color {bottle_cols[i % 3]} rough 0.250000 metal 0.100000')
for i, (cx, cz) in enumerate([(-8.6, -4.4), (8.7, -11.9), (-8.7, 4.1), (9.2, 2.2), (-9.3, -5.8)]):
    extra.append(
        f'e "ClutterCan{i}" mesh cube pos {cx:.6f} 0.060000 {cz:.6f} '
        f'scale 0.090000 0.120000 0.090000 color 0.780000 0.780000 0.800000 rough 0.350000 metal 0.900000')
extra += [
    'e "ClutterBox0" mesh cube pos 9.300000 0.180000 -3.000000 scale 0.500000 0.350000 0.500000 color 0.620000 0.480000 0.300000 rough 0.950000 metal 0.000000',
    'e "ClutterBox1" mesh cube pos 9.250000 0.150000 7.000000 scale 0.450000 0.300000 0.450000 color 0.580000 0.450000 0.280000 rough 0.950000 metal 0.000000',
]
# Distant clouds over the bay and foam lines where sea meets sand.
for ci, (ccx, ccz, ccy) in enumerate([(-35, -85, 44), (5, -95, 47), (45, -80, 42), (72, -100, 46)]):
    for j, (ox, oy, sx, sy) in enumerate([(0, 0, 13, 3.2), (-7, -0.8, 8, 2.4), (8, -0.5, 9, 2.8)]):
        extra.append(
            f'e "Cloud{ci}{j}" mesh sphere pos {ccx + ox:.6f} {ccy + oy:.6f} {ccz:.6f} '
            f'scale {sx:.6f} {sy:.6f} 5.500000 color 0.970000 0.960000 0.940000 '
            f'rough 1.000000 metal 0.000000 emissive 0.220000 0.210000 0.200000')
extra += [
    'e "FoamE" mesh cube pos 14.200000 0.030000 0.000000 scale 1.500000 0.040000 110.000000 color 0.950000 0.970000 0.960000 rough 0.500000 metal 0.000000 wet 0.500000',
    'e "FoamFar" mesh cube pos 0.000000 0.030000 -52.500000 scale 220.000000 0.040000 1.800000 color 0.950000 0.970000 0.960000 rough 0.500000 metal 0.000000 wet 0.500000',
]


ball_at = next(i for i, l in enumerate(out) if l.startswith('e "Ball"'))
out[ball_at:ball_at] = extra
DST.write_text("\n".join(out) + "\n")
print("wrote", DST, "entities:", sum(1 for l in out if l.startswith('e "')), "+extra", len(extra))
print("transforms:", dict(sorted(stats.items())))
