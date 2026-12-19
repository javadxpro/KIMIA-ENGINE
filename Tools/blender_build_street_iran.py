# Builds the Street Iran crossroads map (Zone 1) in Blender from the user's
# eight reference photos (images/map-ref/, kept out of git). The scene is
# modeled by hand in real-world meters: X east, Z north, Y up. Run headless:
#   LD_LIBRARY_PATH=$PWD/.local/blender-libs python3 Tools/blender_build_street_iran.py
# Output: images/street-iran-cycles.png (Cycles hero) + build/street-iran/street_iran.obj
import bpy
import math
import os
import sys
from mathutils import Vector, Matrix

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDER_PATH = os.path.join(ROOT, 'images', 'street-iran-cycles.png')
EXPORT_DIR = os.path.join(ROOT, 'build', 'street-iran')

# ---------------------------------------------------------------- materials
def _nodes_mat(name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    return m, m.node_tree, m.node_tree.nodes['Principled BSDF']

def make_mat(name, color, rough=0.85, metal=0.0):
    m, _nt, bsdf = _nodes_mat(name)
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Roughness'].default_value = rough
    bsdf.inputs['Metallic'].default_value = metal
    m.diffuse_color = (*color, 1)  # what the OBJ/MTL exporter reads
    return m

def make_brick(name, c1, c2, mortar, scale=7.0):
    m, nt, bsdf = _nodes_mat(name)
    tex = nt.nodes.new('ShaderNodeTexBrick')
    tex.inputs['Color1'].default_value = (*c1, 1)
    tex.inputs['Color2'].default_value = (*c2, 1)
    tex.inputs['Mortar'].default_value = (*mortar, 1)
    tex.inputs['Scale'].default_value = scale
    tex.inputs['Mortar Size'].default_value = 0.012
    coord = nt.nodes.new('ShaderNodeTexCoord')
    nt.links.new(coord.outputs['Object'], tex.inputs['Vector'])
    nt.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
    bsdf.inputs['Roughness'].default_value = 0.92
    m.diffuse_color = (*(0.5 * (c1[i] + c2[i]) for i in range(3)), 1)
    return m

def make_noisy(name, c_dark, c_light, scale=6.0, rough=0.9):
    m, nt, bsdf = _nodes_mat(name)
    tex = nt.nodes.new('ShaderNodeTexNoise')
    tex.inputs['Scale'].default_value = scale
    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].color = (*c_dark, 1)
    ramp.color_ramp.elements[1].color = (*c_light, 1)
    coord = nt.nodes.new('ShaderNodeTexCoord')
    nt.links.new(coord.outputs['Object'], tex.inputs['Vector'])
    nt.links.new(tex.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    bsdf.inputs['Roughness'].default_value = rough
    m.diffuse_color = (*(0.5 * (c_dark[i] + c_light[i]) for i in range(3)), 1)
    return m

def make_corrugated(name, color):
    m, nt, bsdf = _nodes_mat(name)
    wave = nt.nodes.new('ShaderNodeTexWave')
    wave.inputs['Scale'].default_value = 24.0
    wave.bands_direction = 'Y'
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.35
    coord = nt.nodes.new('ShaderNodeTexCoord')
    nt.links.new(coord.outputs['Object'], wave.inputs['Vector'])
    nt.links.new(wave.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Roughness'].default_value = 0.55
    bsdf.inputs['Metallic'].default_value = 0.25
    return m

MATS = {}
MTL_TEX = {  # material -> seamless pattern PNG (near-white; Kd is the tint)
    'asphalt': 'asphalt.png', 'concrete': 'cement.png', 'plaster': 'cement.png',
    'paper': 'cement.png', 'ditch_dark': 'cement.png', 'blue_awning': 'cement.png',
    'green_awning': 'cement.png',
    'tank': 'metal.png', 'lamp_head': 'metal.png', 'white_metal': 'metal.png',
    'dark_trim': 'metal.png', 'gable_metal': 'metal.png', 'shutter': 'metal.png',
    'shutter_warm': 'metal.png', 'red_gate': 'metal.png',
    'gold': 'gold.png',
    'mosque_brick': 'brick.png', 'house_brick': 'brick.png',
    'turquoise': 'tile.png', 'tile_white': 'tile.png', 'navy_tile': 'tile.png',
    'blue_tile': 'tile.png',
    'wood': 'wood.png', 'trunk': 'wood.png',
    'foliage': 'foliage.png', 'glass_dark': 'glass.png',
}

def apply_image_textures():
    """Hook the seamless PNGs into every material's Base Color (the exporter
    then writes map_Kd and the game samples them; albedo = Kd x texel)."""
    texdir = os.path.join(EXPORT_DIR, 'textures')
    cache = {}
    for name, mat in MATS.items():
        fname = MTL_TEX.get(name)
        path = os.path.join(texdir, fname) if fname else None
        if not path or not os.path.exists(path):
            continue
        if fname not in cache:
            cache[fname] = bpy.data.images.load(path)
        nt = mat.node_tree
        bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
        texnode = nt.nodes.new('ShaderNodeTexImage')
        texnode.image = cache[fname]
        texnode.interpolation = 'Closest' if name in ('tile_white', 'turquoise', 'navy_tile', 'blue_tile') else 'Smart'
        nt.links.new(texnode.outputs['Color'], bsdf.inputs['Base Color'])
    print('image textures applied:', len(cache))

def build_materials():
    MATS['asphalt'] = make_noisy('asphalt', (0.30, 0.27, 0.23), (0.46, 0.42, 0.36), 9.0)
    MATS['concrete'] = make_noisy('concrete', (0.46, 0.43, 0.38), (0.60, 0.56, 0.50), 7.0)
    MATS['mosque_brick'] = make_brick('mosque_brick', (0.74, 0.60, 0.37), (0.66, 0.52, 0.31), (0.55, 0.46, 0.33))
    MATS['house_brick'] = make_brick('house_brick', (0.63, 0.46, 0.30), (0.55, 0.39, 0.25), (0.47, 0.36, 0.25))
    MATS['plaster'] = make_mat('plaster', (0.80, 0.76, 0.68))
    MATS['tile_white'] = make_mat('tile_white', (0.83, 0.80, 0.73), rough=0.35)
    MATS['navy_tile'] = make_mat('navy_tile', (0.11, 0.15, 0.30), rough=0.30)
    MATS['blue_tile'] = make_mat('blue_tile', (0.12, 0.37, 0.52), rough=0.30)
    MATS['turquoise'] = make_mat('turquoise', (0.18, 0.52, 0.52), rough=0.30)
    MATS['gold'] = make_mat('gold', (0.64, 0.48, 0.23), rough=0.5, metal=0.35)
    MATS['red_gate'] = make_mat('red_gate', (0.46, 0.13, 0.10), rough=0.55)
    MATS['white_metal'] = make_mat('white_metal', (0.73, 0.71, 0.66), rough=0.5)
    MATS['shutter'] = make_corrugated('shutter', (0.56, 0.54, 0.50))
    MATS['shutter_warm'] = make_corrugated('shutter_warm', (0.62, 0.54, 0.42))
    MATS['green_awning'] = make_mat('green_awning', (0.15, 0.25, 0.13), rough=0.7)
    MATS['blue_awning'] = make_mat('blue_awning', (0.17, 0.27, 0.41), rough=0.7)
    MATS['wood'] = make_noisy('wood', (0.28, 0.20, 0.13), (0.38, 0.28, 0.18), 14.0)
    MATS['foliage'] = make_noisy('foliage', (0.11, 0.19, 0.08), (0.20, 0.31, 0.13), 3.0, rough=0.95)
    MATS['trunk'] = make_mat('trunk', (0.21, 0.15, 0.10), rough=0.95)
    MATS['gable_metal'] = make_mat('gable_metal', (0.44, 0.17, 0.11), rough=0.5, metal=0.3)
    MATS['glass_dark'] = make_mat('glass_dark', (0.07, 0.09, 0.11), rough=0.25, metal=0.4)
    MATS['ditch_dark'] = make_mat('ditch_dark', (0.14, 0.12, 0.10), rough=0.95)
    MATS['tank'] = make_mat('tank', (0.74, 0.74, 0.71), rough=0.6)
    MATS['lamp_head'] = make_mat('lamp_head', (0.55, 0.55, 0.52), rough=0.4, metal=0.5)
    MATS['paper'] = make_mat('paper', (0.85, 0.82, 0.74), rough=0.8)
    MATS['dark_trim'] = make_mat('dark_trim', (0.22, 0.19, 0.16), rough=0.7)

# ---------------------------------------------------------------- helpers
ENV = []  # objects that belong to the exported environment

def box(name, cx, cy, cz, sx, sy, sz, mat, rot=None):
    bpy.ops.mesh.primitive_cube_add(size=1, location=(cx, cy, cz))
    o = bpy.context.object
    o.name = name
    o.scale = (sx, sy, sz)
    if rot:
        o.rotation_euler = rot
    o.data.materials.append(mat)
    ENV.append(o)
    return o

def cyl(name, cx, cy, cz, r, h, mat, verts=16, rot=None):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=h, vertices=verts, location=(cx, cy, cz))
    o = bpy.context.object
    o.name = name
    if rot:
        o.rotation_euler = rot
    o.data.materials.append(mat)
    ENV.append(o)
    return o

def cone(name, cx, cy, cz, r1, r2, h, mat, verts=16):
    bpy.ops.mesh.primitive_cone_add(radius1=r1, radius2=r2, depth=h, vertices=verts, location=(cx, cy, cz))
    o = bpy.context.object
    o.name = name
    o.data.materials.append(mat)
    ENV.append(o)
    return o

def sphere(name, cx, cy, cz, r, mat, sx=1, sy=1, sz=1):
    bpy.ops.mesh.primitive_ico_sphere_add(radius=r, subdivisions=2, location=(cx, cy, cz))
    o = bpy.context.object
    o.name = name
    o.scale = (sx, sy, sz)
    o.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    ENV.append(o)
    return o

def wire(p1, p2, r, mat):
    v = Vector(p2) - Vector(p1)
    mid = (Vector(p1) + Vector(p2)) / 2
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=v.length, vertices=6, location=mid)
    o = bpy.context.object
    o.name = f'wire_{p1[0]:.0f}_{p1[2]:.0f}_{p2[0]:.0f}_{p2[2]:.0f}_{mid[1]:.0f}'
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = v.to_track_quat('Z', 'Y')
    o.data.materials.append(mat)
    ENV.append(o)
    return o

def gable_roof(name, cx, cy, cz, sx, sy, sz, mat):
    # prism: ridge along X
    mesh = bpy.data.meshes.new(name)
    hx, hy = sx / 2, sy / 2
    verts = [(-hx, -hy, 0), (hx, -hy, 0), (hx, hy, 0), (-hx, hy, 0),
             (-hx, 0, sz), (hx, 0, sz)]
    faces = [(0, 1, 2, 3), (0, 1, 5, 4), (3, 2, 5, 4), (0, 4, 3), (1, 2, 5)]
    mesh.from_pydata(verts, [], faces)
    o = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(o)
    o.location = (cx, cy, cz)
    o.data.materials.append(mat)
    ENV.append(o)
    return o

# ---------------------------------------------------------------- ground
def build_ground():
    # The whole map footprint is ~60 x 50 m (owner's measurement): X in
    # [-30,30], Z in [-25,25]. Facades: north z=14 (the mosque row = the
    # backdrop), south z=-20 (LOW walls only - that side ends up behind the
    # broadcast camera in-game and must not block its pull-back).
    box('road', 0, -0.24, 0, 62, 0.5, 52, MATS['asphalt'])
    # sidewalks split per building front: each body is its own entity in the
    # game so it can be moved/scaled alone (e.g. the mosque wall and the
    # sidewalk in front of it stay independent).
    box('sidewalk_n_cafe', -21, 0.09, 19.3, 20, 0.18, 13.4, MATS['concrete'])
    box('sidewalk_n_mosque', 2.1, 0.09, 19.3, 26.2, 0.18, 13.4, MATS['concrete'])
    box('sidewalk_n_bakery', 23.1, 0.09, 19.3, 15.8, 0.18, 13.4, MATS['concrete'])
    box('sidewalk_s_porch', -18.5, 0.09, -22.3, 25, 0.18, 7.4, MATS['concrete'])
    box('sidewalk_s_east', 12.5, 0.09, -22.3, 37, 0.18, 7.4, MATS['concrete'])
    box('sidewalk_west', -21.8, 0.09, -3, 18.4, 0.18, 31.2, MATS['concrete'])
    box('sidewalk_east', 21.8, 0.09, -3, 18.4, 0.18, 31.2, MATS['concrete'])
    for name, cx, cz, sx, sz in [
        ('curb_N', 0, 13.6, 28, 0.5), ('curb_S', 0, -19.6, 28, 0.5),
        ('curb_W', -13.6, 0, 0.5, 18), ('curb_E', 13.6, 0, 0.5, 18)]:
        box(name, cx, 0.20, cz, sx, 0.16, sz, MATS['concrete'])
    # open drainage ditches (as in the photos)
    box('ditch_S', -2, 0.06, -18.9, 46, 0.35, 0.75, MATS['ditch_dark'])
    box('ditch_W', -12.9, 0.06, -2, 0.75, 0.35, 30, MATS['ditch_dark'])
    box('ditch_NE', 16, 0.06, 12.9, 12, 0.35, 0.75, MATS['ditch_dark'])

# ---------------------------------------------------------------- north row: cafe | gate | mosque | bakery
def build_north_row():
    z_f = 9.0  # facade line
    # --- cafe row (long, low, shutters + green awnings)
    box('cafe_body', -17, 2.1, 14.5, 16, 4.2, 11, MATS['house_brick'])
    box('cafe_parapet', -17, 4.45, 9.6, 16.4, 0.5, 0.5, MATS['plaster'])
    for i, x in enumerate([-23.5, -19.5, -15.5, -11.5]):
        box(f'cafe_shutter_{i}', x, 1.35, z_f - 0.15, 3.2, 2.6, 0.25,
            MATS['shutter_warm'] if i % 2 else MATS['shutter'])
    for i, x in enumerate([-21.5, -13.5]):
        box(f'cafe_awning_{i}', x, 3.0, z_f - 1.35, 5.6, 0.12, 2.4, MATS['green_awning'],
            rot=(math.radians(12), 0, 0))
    box('cafe_sign', -17, 3.7, z_f - 0.2, 7.0, 0.25, 0.9, MATS['dark_trim'])
    box('cafe_sign_gold', -17, 3.7, z_f - 0.34, 6.2, 0.1, 0.5, MATS['gold'])
    # --- red metal gate (between cafe and mosque)
    box('gate_red', -9.2, 1.6, z_f, 2.6, 3.2, 0.3, MATS['red_gate'])
    box('gate_red_bar1', -9.2, 1.7, z_f - 0.18, 2.2, 2.8, 0.06, MATS['dark_trim'])
    box('gate_pillar_L', -10.7, 1.9, z_f, 0.5, 3.8, 0.5, MATS['mosque_brick'])
    box('gate_pillar_R', -7.7, 1.9, z_f, 0.5, 3.8, 0.5, MATS['mosque_brick'])
    # --- mosque (ochre brick + tile panels + twin minarets)
    box('mosque_body', -0.5, 2.85, 15, 17, 5.7, 12, MATS['mosque_brick'])
    box('mosque_parapet', -0.5, 5.95, 9.6, 17.4, 0.55, 0.55, MATS['plaster'])
    # facade panels
    for i, x in enumerate([-5.2, 4.2]):
        box(f'mosque_panel_{i}', x, 3.1, z_f - 0.12, 3.0, 4.6, 0.22, MATS['blue_tile'])
        box(f'mosque_panel_border_{i}', x, 3.1, z_f - 0.24, 3.5, 5.1, 0.08, MATS['turquoise'])
    box('mosque_script_band', -0.5, 4.9, z_f - 0.12, 12.5, 0.95, 0.22, MATS['paper'])
    box('mosque_script_trim_top', -0.5, 5.45, z_f - 0.16, 12.8, 0.18, 0.28, MATS['navy_tile'])
    box('mosque_script_trim_bot', -0.5, 4.35, z_f - 0.16, 12.8, 0.18, 0.28, MATS['navy_tile'])
    # entrance recess + doors
    box('mosque_door_recess', -0.5, 1.6, z_f - 0.25, 3.4, 3.2, 0.35, MATS['dark_trim'])
    box('mosque_door', -0.5, 1.5, z_f - 0.5, 2.6, 2.9, 0.18, MATS['wood'])
    for i, x in enumerate([-2.4, 1.4]):
        box(f'mosque_window_{i}', x, 2.1, z_f - 0.12, 1.2, 1.5, 0.2, MATS['glass_dark'])
    # minarets
    for i, x in enumerate([-7.3, 6.3]):
        cyl(f'minaret_{i}', x, 4.0, z_f + 0.4, 0.62, 8.2, MATS['mosque_brick'], verts=20)
        cyl(f'minaret_balcony_{i}', x, 4.0, z_f + 4.6, 0.95, 0.28, MATS['turquoise'], verts=20)
        cyl(f'minaret_cap_{i}', x, 4.0, z_f + 8.5, 0.72, 1.1, MATS['turquoise'], verts=20)
        cone(f'minaret_tip_{i}', x, 4.0, z_f + 9.5, 0.55, 0.06, 1.2, MATS['gold'], verts=16)
        box(f'minaret_speaker_{i}', x + 0.7, 4.0, z_f + 8.0, 0.35, 0.35, 0.5, MATS['dark_trim'])
    # --- bakery with the golden relief
    box('bakery_body', 16, 2.35, 14, 13, 4.7, 10, MATS['plaster'])
    box('bakery_parapet', 16, 5.0, 9.55, 13.4, 0.5, 0.5, MATS['tile_white'])
    box('bakery_relief_frame', 14.5, 2.9, z_f - 0.14, 4.6, 2.3, 0.24, MATS['dark_trim'])
    box('bakery_relief', 14.5, 2.9, z_f - 0.28, 4.1, 1.85, 0.16, MATS['gold'])
    box('bakery_awning', 14.5, 3.4, z_f - 1.25, 5.6, 0.1, 2.2, MATS['paper'], rot=(math.radians(10), 0, 0))
    box('bakery_shutter', 19.5, 1.35, z_f - 0.15, 4.2, 2.6, 0.25, MATS['shutter'])
    box('bakery_window', 11.2, 1.6, z_f - 0.12, 1.6, 1.4, 0.2, MATS['glass_dark'])

# ---------------------------------------------------------------- tree at the NE corner
def build_tree():
    x, z = 25.5, 8.2
    box('tree_planter', x, 0.35, z, 3.2, 0.7, 3.2, MATS['concrete'])
    box('tree_planter_soil', x, 0.62, z, 2.6, 0.25, 2.6, MATS['ditch_dark'])
    cyl('tree_trunk', x, 2.3, z, 0.28, 3.6, MATS['trunk'], verts=10)
    cyl('tree_trunk2', x + 0.15, 4.2, z - 0.1, 0.18, 1.8, MATS['trunk'], verts=8,
        rot=(math.radians(-12), 0, math.radians(15)))
    sphere('tree_fol1', x, 5.4, z, 2.6, MATS['foliage'], 1.0, 0.85, 1.0)
    sphere('tree_fol2', x - 1.6, 4.7, z + 1.0, 1.7, MATS['foliage'])
    sphere('tree_fol3', x + 1.7, 4.8, z - 1.1, 1.6, MATS['foliage'])
    sphere('tree_fol4', x + 0.2, 6.6, z - 0.2, 1.9, MATS['foliage'], 1.0, 0.8, 1.0)

# ---------------------------------------------------------------- east block: brick house + walls
def build_east_block():
    x_f = 9.0  # facade line facing west
    # the two-story brick house with the red gable
    box('house_body', 15.5, 3.6, -1.5, 11, 7.2, 13, MATS['house_brick'])
    gable_roof('house_gable', 15.5, 7.2, -1.5, 11.8, 13.8, 2.6, MATS['gable_metal'])
    # gable decoration (lighter brick panel on the west face)
    box('house_gable_panel', 10.05, 6.6, -1.5, 0.16, 1.6, 9.5, MATS['mosque_brick'])
    box('house_balcony_slab', 10.0, 3.9, -1.5, 1.4, 0.22, 11, MATS['concrete'])
    for i, z in enumerate([-5.6, -1.5, 2.6]):
        box(f'house_window_{i}', x_f - 0.1, 5.4, z, 0.22, 1.5, 1.3, MATS['glass_dark'])
        box(f'house_window_frame_{i}', x_f - 0.22, 5.4, z, 0.1, 1.8, 1.6, MATS['plaster'])
    for i, z in enumerate([-5.6, 2.6]):
        box(f'house_window_low_{i}', x_f - 0.1, 1.7, z, 0.22, 1.4, 1.2, MATS['glass_dark'])
    box('house_door', x_f - 0.1, 1.5, -1.5, 0.22, 2.6, 1.3, MATS['wood'])
    box('house_door_awning', x_f - 0.8, 3.1, -1.5, 1.6, 0.12, 2.2, MATS['green_awning'],
        rot=(0, 0, math.radians(90)))
    # AC unit + sign (as in the photos)
    box('house_ac', x_f - 0.35, 3.4, 3.8, 0.7, 0.9, 0.55, MATS['tank'])
    box('house_sign', x_f - 0.2, 3.2, -4.2, 0.16, 2.6, 1.1, MATS['blue_awning'])
    # walls + white diamond gates further south (the photo-1 wall)
    box('wall_E1', x_f + 0.15, 1.3, -10.5, 0.35, 2.6, 10, MATS['house_brick'])
    box('gate_diamond_E', x_f + 0.05, 1.45, -7.2, 0.22, 2.9, 3.2, MATS['white_metal'])
    box('gate_diamond_E2', x_f + 0.05, 1.45, -13.8, 0.22, 2.9, 3.2, MATS['white_metal'])
    box('wall_E_cap', x_f + 0.15, 2.75, -10.5, 0.55, 0.25, 10.4, MATS['plaster'])
    # low shutter buildings further south on the east street
    box('east_row', 15, 2.1, -19, 12, 4.2, 10, MATS['mosque_brick'])
    box('east_row_shutter', 8.85, 1.35, -19, 0.25, 2.6, 5.5, MATS['shutter'])
    box('east_row_awning', 8.3, 3.0, -19, 1.6, 0.12, 5.0, MATS['blue_awning'],
        rot=(0, math.radians(-12), 0))

# ---------------------------------------------------------------- south block: porch + walls (LOW - this side is behind the
# broadcast camera in-game and must not block its pull-back)
def build_south_block():
    z_f = -9.0
    # porch + gates (photo 1: white posts + metal roof + diamond gates)
    box('porch_S_body', -16, 2.2, -11.5, 12, 4.4, 5, MATS['house_brick'])
    for i, x in enumerate([-20.5, -17.5, -14.5, -11.5]):
        cyl(f'porch_S_post_{i}', x, 1.5, z_f - 1.7, 0.14, 3.0, MATS['white_metal'], verts=10)
    box('porch_S_roof', -16, 3.15, z_f - 1.7, 12.5, 0.18, 3.6, MATS['white_metal'],
        rot=(math.radians(6), 0, 0))
    box('wall_S1', -16, 1.3, z_f - 0.2, 12, 2.6, 0.4, MATS['house_brick'])
    box('gate_diamond_S1', -19.5, 1.45, z_f - 0.42, 3.2, 2.9, 0.16, MATS['white_metal'])
    box('gate_diamond_S2', -13.2, 1.45, z_f - 0.42, 3.2, 2.9, 0.16, MATS['white_metal'])
    box('wall_S_cap', -16, 2.75, z_f - 0.2, 12.4, 0.25, 0.6, MATS['plaster'])
    box('wall_S2', 13, 1.3, z_f - 0.2, 12, 2.6, 0.4, MATS['house_brick'])
    box('gate_diamond_S3', 13, 1.45, z_f - 0.42, 3.2, 2.9, 0.16, MATS['white_metal'])
    box('wall_S2_cap', 13, 2.75, z_f - 0.2, 12.4, 0.25, 0.6, MATS['plaster'])

# ---------------------------------------------------------------- husayniyya on the WEST block (photo 2/3), facing east so the
# broadcast camera still sees its tiled facade at the frame edge
def build_husayniyya_west():
    x_f = -14.0  # facade line facing east toward the intersection
    box('husayniyya_body', -20, 2.9, 1, 12, 5.8, 17, MATS['tile_white'])
    box('husayniyya_band', x_f + 0.14, 4.55, 1, 0.24, 1.15, 17.2, MATS['navy_tile'])
    box('husayniyya_script', x_f + 0.28, 4.55, 1, 0.12, 0.75, 15.5, MATS['paper'])
    box('husayniyya_base', x_f + 0.12, 0.55, 1, 0.22, 1.1, 17.2, MATS['navy_tile'])
    box('husayniyya_porch_slab', x_f + 1.6, 3.2, 1, 3.2, 0.28, 16, MATS['tile_white'])
    for i, z in enumerate([-4.7, -1.2, 2.3, 5.8]):
        cyl(f'hus_porch_col_{i}', x_f + 1.6, 1.55, z, 0.28, 3.1, MATS['tile_white'], verts=12)
    box('husayniyya_door', x_f + 0.2, 1.7, 1, 0.3, 3.2, 2.8, MATS['wood'])
    for i, z in enumerate([-1.6, 4.4]):
        box(f'hus_window_{i}', x_f + 0.12, 2.0, z, 0.2, 1.4, 1.5, MATS['glass_dark'])
    # mosaic-tile sidewalk strip in front (photo 3's colorful tiles)
    for i in range(8):
        mat = MATS['tile_white'] if i % 2 else MATS['concrete']
        box(f'mosaic_{i}', x_f + 4.3, 0.20, -5.6 + i * 2.1, 2.2, 0.06, 1.95,
            MATS['gold'] if i % 3 == 0 else mat)

# ---------------------------------------------------------------- west block: shutter shops + green cloth
def build_west_block():
    x_f = -9.0
    box('west_row', -15.5, 2.1, -1, 13, 4.2, 16, MATS['plaster'])
    for i, z in enumerate([-6.5, -2.5, 1.5, 5.5]):
        box(f'west_shutter_{i}', x_f + 0.15, 1.35, z, 0.25, 2.6, 3.4,
            MATS['shutter'] if i % 2 else MATS['shutter_warm'])
    box('west_green_cloth', x_f - 1.2, 3.1, -2.5, 2.4, 0.1, 5.5, MATS['green_awning'],
        rot=(0, math.radians(14), 0))
    box('west_blue_awning', x_f - 0.9, 3.0, 4.2, 1.8, 0.1, 3.2, MATS['blue_awning'],
        rot=(0, math.radians(-12), 0))
    box('west_sign', x_f + 0.1, 3.4, -2.5, 0.18, 2.8, 0.8, MATS['dark_trim'])
    # low walls north on the west street
    box('wall_W1', x_f + 0.15, 1.3, 12, 0.35, 2.6, 10, MATS['house_brick'])
    box('gate_diamond_W', x_f + 0.05, 1.45, 10.2, 0.22, 2.9, 3.2, MATS['white_metal'])

# ---------------------------------------------------------------- poles, wires, lamps
def build_poles():
    # wooden pole SW (photo 7/8 foreground)
    cyl('pole_SW', -15, 3.4, -17, 0.17, 6.8, MATS['wood'], verts=10)
    box('pole_SW_arm1', -15, 6.2, -17, 2.6, 0.14, 0.14, MATS['wood'])
    box('pole_SW_arm2', -15, 5.5, -17, 2.2, 0.14, 0.14, MATS['wood'])
    # concrete pole SE with yellow base + street lamp (photo 3)
    cyl('pole_SE', 15, 2.6, -17, 0.19, 5.2, MATS['concrete'], verts=12)
    cyl('pole_SE_base', 15, 0.65, -17, 0.26, 1.3, MATS['gold'], verts=12)
    box('pole_SE_lamp_arm', 14.1, 5.0, -17, 2.2, 0.12, 0.12, MATS['lamp_head'])
    box('pole_SE_lamp', 13.2, 4.95, -17, 0.7, 0.16, 0.35, MATS['lamp_head'])
    # wooden pole NE by the tree (photo 6)
    cyl('pole_NE', 26.5, 3.6, 9.5, 0.17, 7.2, MATS['wood'], verts=10)
    box('pole_NE_arm1', 26.5, 6.6, 9.5, 2.6, 0.14, 0.14, MATS['wood'])
    box('pole_NE_arm2', 26.5, 5.9, 9.5, 2.2, 0.14, 0.14, MATS['wood'])
    box('pole_NE_box', 26.3, 5.2, 9.2, 0.3, 0.5, 0.3, MATS['tank'])
    # wooden pole NW
    cyl('pole_NW', -19, 3.4, 10, 0.17, 6.8, MATS['wood'], verts=10)
    box('pole_NW_arm1', -19, 6.2, 10, 2.6, 0.14, 0.14, MATS['wood'])
    # wires
    spans = [
        ((-15, 6.2, -17), (15, 5.1, -17)),
        ((-15, 5.5, -17), (-19, 6.2, 10)),
        ((-19, 6.2, 10), (-6, 6.0, 13.5)),
        ((-6, 6.0, 13.5), (26.5, 6.6, 9.5)),
        ((26.5, 6.6, 9.5), (15, 5.1, -17)),
        ((-14.6, 6.0, -16.5), (15, 4.9, -16.5)),
        ((-18.6, 5.9, 10.5), (-6.2, 5.7, 13.9)),
    ]
    for i, (p1, p2) in enumerate(spans):
        wire(p1, p2, 0.028, MATS['dark_trim'])
        p1b = (p1[0], p1[1] - 0.35, p1[2] + 0.4)
        p2b = (p2[0], p2[1] - 0.35, p2[2] + 0.4)
        wire(p1b, p2b, 0.022, MATS['dark_trim'])

# ---------------------------------------------------------------- roof props
def build_roof_props():
    for i, (x, y, z) in enumerate([(-20.5, 4.3, 20), (-26, 4.3, 17), (6, 6.3, 21), (11, 6.3, 17),
                                   (22, 5.5, 19), (20.5, 8.4, -4), (-18, 3.8, -22)]):
        cyl(f'water_tank_{i}', x, y, z, 0.75, 1.3, MATS['tank'], verts=12)
    for i, (x, y, z) in enumerate([(-27, 4.6, 16.5), (9, 6.9, 24.5), (22, 8.6, -6), (-14, 3.9, -21.5)]):
        cyl(f'sat_stick_{i}', x, y, z, 0.035, 1.1, MATS['dark_trim'], verts=6)
        bpy.ops.mesh.primitive_uv_sphere_add(radius=0.42, segments=12, ring_count=8, location=(x, y + 0.55, z))
        o = bpy.context.object
        o.name = f'sat_dish_{i}'
        o.scale = (1, 0.35, 1)
        o.rotation_euler = (math.radians(55), 0, math.radians(30 * i))
        o.data.materials.append(MATS['white_metal'])
        ENV.append(o)

# ---------------------------------------------------------------- scene: light, sky, camera
def build_scene():
    # sun: late afternoon (photo time ~16:30), from the SW
    bpy.ops.object.light_add(type='SUN', location=(20, 30, -30))
    sun = bpy.context.object
    sun.data.energy = 3.2
    sun.data.angle = math.radians(2.5)
    sun.rotation_euler = (math.radians(52), 0, math.radians(232))
    # world sky
    world = bpy.data.worlds.new('World') if not bpy.context.scene.world else bpy.context.scene.world
    bpy.context.scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    bg = nt.nodes['Background']
    sky = nt.nodes.new('ShaderNodeTexSky')
    sky.sky_type = 'NISHITA'
    sky.sun_elevation = math.radians(38)
    sky.sun_rotation = math.radians(232)
    sky.altitude = 900
    sky.air_density = 1.6
    sky.dust_density = 3.0
    nt.links.new(sky.outputs['Color'], bg.inputs['Color'])
    bg.inputs['Strength'].default_value = 0.35
    # camera: standing in the intersection, looking north at the mosque row
    # (photo 7/8 feel) — the mosque facade now sits at z=14, centered near x=6
    bpy.ops.object.camera_add(location=(2.0, 1.65, -5.0))
    cam = bpy.context.object
    cam.data.lens = 22
    direction = Vector((6, 4.2, 14.0)) - cam.location
    cam.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    bpy.context.scene.camera = cam

# ---------------------------------------------------------------- game world
MTL_COLORS = {  # what the OBJ exporter should have written (it falls back to
    # a flat 0.8 gray when Base Color is texture-linked)
    'asphalt': (0.42, 0.38, 0.33), 'concrete': (0.55, 0.51, 0.45),
    'mosque_brick': (0.70, 0.56, 0.34), 'house_brick': (0.59, 0.42, 0.27),
    'wood': (0.33, 0.24, 0.15), 'foliage': (0.15, 0.25, 0.10),
    'trunk': (0.21, 0.15, 0.10), 'shutter': (0.56, 0.54, 0.50),
    'shutter_warm': (0.62, 0.54, 0.42),
}

def fix_mtl_colors():
    mtl_path = os.path.join(EXPORT_DIR, 'street_iran.mtl')
    if not os.path.exists(mtl_path):
        return
    lines = open(mtl_path).read().splitlines()
    out = []
    current = None
    for line in lines:
        if line.startswith('newmtl '):
            current = line.split(None, 1)[1].strip()
            out.append(line)
            if current in MTL_COLORS:
                r, g, b = MTL_COLORS[current]
                out.append(f'Kd {r:.6f} {g:.6f} {b:.6f}')
            tex = MTL_TEX.get(current)
            if tex:
                out.append(f'map_Kd street-iran-parts/{tex}')
            continue
        if line.startswith('map_Kd') or line.startswith('Kd '):
            continue  # both are fully re-emitted after each newmtl
        out.append(line)
    open(mtl_path, 'w').write('\n'.join(out) + '\n')
    print('mtl colors fixed')


def split_parts():
    """Write every named body as its own OBJ + single-material MTL so the game
    world can place each part as a separate entity (independent pos/scale/rot
    and material, e.g. the mosque wall alone)."""
    src = os.path.join(EXPORT_DIR, 'street_iran.obj')
    mtl_path = os.path.join(EXPORT_DIR, 'street_iran.mtl')
    mats = {}
    cur = None
    for line in open(mtl_path):
        if line.startswith('newmtl '):
            cur = line.split(None, 1)[1].strip()
            mats[cur] = []
        elif cur is not None and line.strip():
            mats[cur].append(line.rstrip())
    out_dir = os.path.join(EXPORT_DIR, 'street-iran-parts')
    os.makedirs(out_dir, exist_ok=True)
    for f in os.listdir(out_dir):
        os.remove(os.path.join(out_dir, f))
    # textures travel with the parts so every per-part MTL can reference them
    # by bare filename (resolved next to the MTL by the engine)
    texdir = os.path.join(EXPORT_DIR, 'textures')
    if os.path.isdir(texdir):
        for f in os.listdir(texdir):
            if f.endswith('.png'):
                with open(os.path.join(texdir, f), 'rb') as tin, \
                        open(os.path.join(out_dir, f), 'wb') as tout:
                    tout.write(tin.read())
    blocks = []
    name = None
    buf = []
    for line in open(src):
        if line.startswith('o '):
            if name is not None:
                blocks.append((name, buf))
            name = line[2:].strip()
            buf = [line]
        elif name is not None:
            buf.append(line)
    if name is not None:
        blocks.append((name, buf))
    n = 0
    for bname, lines in blocks:
        safe = bname.replace(' ', '_')
        usemtl = next((l.split(None, 1)[1].strip() for l in lines if l.startswith('usemtl ')), None)
        if usemtl is None:
            continue
        with open(os.path.join(out_dir, safe + '.obj'), 'w') as f:
            f.write(f'mtllib {safe}.mtl\n')
            for l in lines:
                f.write(('usemtl ' + safe + '\n') if l.startswith('usemtl ') else l)
        with open(os.path.join(out_dir, safe + '.mtl'), 'w') as f:
            f.write('newmtl ' + safe + '\n')
            for l in mats.get(usemtl, []):
                if l.startswith('map_Kd '):
                    l = 'map_Kd ' + os.path.basename(l.split(None, 1)[1].strip())
                f.write(l + '\n')
        n += 1
    print('parts exported:', n)


def write_world():
    """Emit a playable world for the game dir, following the tested ifs_full
    pattern (pitch + goals + IFS teams + sounds) with this map as environment."""
    src = os.path.join(ROOT, 'build', 'ifs-full-native', 'Worlds', 'ifs_full.kimia')
    out = os.path.join(EXPORT_DIR, 'street_iran.kimia')
    if not os.path.exists(src):
        print('world skipped: built game ifs_full.kimia not found at', src)
        return
    lines = []
    for line in open(src):
        if line.startswith('# world name '):
            line = '# world name StreetIran\n'
        elif line.startswith('# profile title '):
            line = '# profile title فوتبال خیابونی ایران: چهارراه\n'
        elif line.startswith('# profile time '):
            line = '# profile time 15.000000\n'  # bright afternoon, like the photos
        elif line.startswith('# profile weather '):
            line = '# profile weather 0.050000 0.150000\n'  # light haze, no rain
        elif line.startswith('e "Court"'):
            # the stock court texture x 0.26 color is near-black; brighten it
            line = line.replace('color 0.260000 0.250000 0.240000', 'color 0.620000 0.590000 0.550000')
        elif line.startswith('e "AbuzarMap"'):
            parts_dir = os.path.join(EXPORT_DIR, 'street-iran-parts')
            names = []
            if os.path.isdir(parts_dir):
                names = sorted(f[:-4] for f in os.listdir(parts_dir) if f.endswith('.obj'))
            if names:
                # one entity per body: each part is independently movable/scalable
                line = ''.join(
                    f'e "{n_}" mesh cube meshfile "derived/street-iran-parts/{n_}.obj" '
                    f'pos 0 0 0 scale 1 1 1 rough 0.9\n' for n_ in names)
            else:
                line = ('e "StreetIranMap" mesh cube meshfile "derived/street_iran.obj" '
                        'pos 0 0 0 scale 1 1 1 rough 0.9\n')
        lines.append(line)
    os.makedirs(EXPORT_DIR, exist_ok=True)
    open(out, 'w').write(''.join(lines))
    print('world', out)


def main():
    if '--' in sys.argv:
        args = sys.argv[sys.argv.index('--') + 1:]
    else:
        args = []
    do_render = 'norender' not in args
    # clean default scene
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete()
    texdir = os.path.join(EXPORT_DIR, 'textures')
    if not os.path.exists(os.path.join(texdir, 'cement.png')):
        sys.path.insert(0, os.path.join(ROOT, 'Tools'))
        import make_street_iran_textures
        make_street_iran_textures.generate_all(texdir)
    build_materials()
    apply_image_textures()

    def shifted(builder, dx, dz):
        # Blocks are placed around a wide intersection: facades at |z|>=20 so
        # the match (goals at z=±11) and the broadcast camera (up to 18m at
        # +Z) never sit inside scenery. The game world yaws the map 180° so
        # the mosque row (authored +Z) lands at -Z = the backdrop the camera
        # actually sees.
        n0 = len(ENV)
        builder()
        for o in ENV[n0:]:
            o.location.x += dx
            o.location.z += dz

    build_ground()
    shifted(build_north_row, 6.5, 5)
    shifted(build_tree, -2.5, 3.8)
    shifted(build_east_block, 5, 0)
    shifted(build_south_block, 0, -11)
    shifted(build_west_block, -5, 0)
    build_husayniyya_west()
    build_poles()
    build_roof_props()
    build_scene()
    # export environment mesh (game meshfile convention, like derived/abuzar.obj)
    os.makedirs(EXPORT_DIR, exist_ok=True)
    bpy.ops.object.select_all(action='DESELECT')
    for o in ENV:
        o.select_set(True)
    bpy.context.view_layer.objects.active = ENV[0]
    # Game orientation, baked into the mesh: yaw 180° about the authored
    # vertical so the mosque row lands at -Z (where the broadcast camera
    # looks), then +90° about X so the default OBJ export (Blender Z-up ->
    # OBJ Y-up: (x,y,z)->(x,z,-y)) reproduces engine Y-up coordinates
    # exactly: (x,y,z)_authored -> (-x, y, z)_obj.
    R = Matrix.Rotation(math.pi / 2, 4, 'X') @ Matrix.Rotation(math.pi, 4, 'Y')
    for o in ENV:
        o.matrix_world = R @ o.matrix_world
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    # world-scaled box UVs: one texture tile every 2 m on every body, so the
    # tiling patterns (cement/brick/tile) keep one texel density everywhere
    for o in ENV:
        bpy.ops.object.select_all(action='DESELECT')
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.uv.cube_project(cube_size=2.0)
        bpy.ops.object.mode_set(mode='OBJECT')
    bpy.ops.object.select_all(action='DESELECT')
    for o in ENV:
        o.select_set(True)
    bpy.context.view_layer.objects.active = ENV[0]
    obj_path = os.path.join(EXPORT_DIR, 'street_iran.obj')
    bpy.ops.wm.obj_export(filepath=obj_path, export_selected_objects=True,
                          export_materials=True, export_uv=True, export_normals=True,
                          export_triangulated_mesh=True)
    print('exported', obj_path)
    fix_mtl_colors()
    split_parts()
    write_world()
    if do_render:
        scene = bpy.context.scene
        scene.render.engine = 'CYCLES'
        preview = 'preview' in args
        scene.cycles.samples = 4 if preview else 32
        scene.cycles.use_denoising = True
        # phone-photo feel (the reference shots are vivid, not filmic-muted)
        scene.view_settings.view_transform = 'Standard'
        scene.view_settings.exposure = 0.3
        scene.render.resolution_x = 480 if preview else 960
        scene.render.resolution_y = 270 if preview else 540
        scene.render.filepath = os.path.join(ROOT, 'images', 'street-iran-preview.png') if preview else RENDER_PATH
        scene.render.image_settings.file_format = 'PNG'
        bpy.ops.render.render(write_still=True)
        print('rendered', RENDER_PATH)

main()
