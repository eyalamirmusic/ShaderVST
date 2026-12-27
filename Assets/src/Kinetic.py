"""Kinetic: a grid of polished steel spheres on wires in a concrete gallery.

Builds the scene from nothing and exports Kinetic.glb. Everything in it, the
textures included, is generated here (CC0). See ../Kinetic.md for the names,
axes and ranges the app relies on.

    blender -b --factory-startup -P Kinetic.py -- --output Kinetic.glb \
        [--preview DIR] [--cameras Hero,Low,Side] [--samples 96] [--direct]
        [--preview-only]

The preview re-imports the exported .glb, so it shows what the app receives,
with the balls posed in a wave. --direct leaves out bounced light, as a
rasteriser without global illumination would.

Blender is Z up, in metres. The exporter writes Y up: Blender (x, y, z)
becomes glTF (x, z, -y).
"""

import argparse
import atexit
import json
import math
import shutil
import struct
import sys
import tempfile
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

# --- Layout -------------------------------------------------------------------

COLUMNS, ROWS = 24, 12
SPACING = 0.45
BALL_RADIUS = 0.15
REST_HEIGHT = 1.6
TRAVEL = 2.0
WIRE_LENGTH = 6.1
WIRE_RADIUS = 0.003

LEFT, RIGHT = -8.5, 8.5
NEAR, FAR = -13.0, 7.0
CEILING = 8.0
SHELL = 0.4
UPSTAND = 9.0
SLOT_RIGHT = LEFT + 1.5

RIG_BOTTOM = 7.3
RIG_SLOT = 0.03

DOOR = (2.6, 4.8, 3.0)
DOOR_DEPTH = 3.0

GRID_HALF_X = (COLUMNS - 1) * SPACING / 2
GRID_HALF_Y = (ROWS - 1) * SPACING / 2

# --- Light, in the glTF units (lux, candela, nits) ----------------------------

LUMENS_PER_WATT = 683.0
SUN_LUX = 16.0
SUN_TRAVEL = Vector((0.72, 0.42, -1.0))
SKY = (0.80, 0.90, 1.0)
WARM = (1.0, 0.78, 0.55)
SKYLIGHT_NITS = 8.0
WASH_NITS = 11.0

WALL_TILE = 8.0
FLOOR_TILE = 8.5
JPEG_QUALITY = 82
TEXTURES = Path(tempfile.mkdtemp(prefix="kinetic-"))
atexit.register(shutil.rmtree, TEXTURES, ignore_errors=True)

# --- Textures -----------------------------------------------------------------


def spectral(size, seed, beta, along_u=1.0, along_v=1.0, low=1.0, high=1e9):
    """Tiling noise of unit deviation whose amplitude falls as f^-beta.
    along_u and along_v stretch it along that axis."""
    white = np.fft.fft2(np.random.default_rng(seed).standard_normal((size, size)))
    f = np.fft.fftfreq(size) * size
    radius = np.hypot(f[None, :] * along_u, f[:, None] * along_v)
    gain = np.where((radius >= low) & (radius <= high),
                    1.0 / np.maximum(radius, 1.0) ** beta, 0.0)
    noise = np.fft.ifft2(white * gain).real
    return (noise - noise.mean()) / noise.std()


def smoothstep(low, high, x):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def stamp(target, u, v, radius, value, soft=1.0):
    """Blends a disc of value into target, wrapping round its edges."""
    size = target.shape[0]
    reach = int(radius + soft + 2)
    rows = np.arange(int(v) - reach, int(v) + reach + 1)
    columns = np.arange(int(u) - reach, int(u) + reach + 1)
    distance = np.hypot(columns[None, :] - u, rows[:, None] - v)
    weight = 1.0 - smoothstep(radius - soft, radius + soft, distance)
    index = np.ix_(rows % size, columns % size)
    target[index] = target[index] * (1.0 - weight) + value * weight


def normals(height, tile):
    texel = tile / height.shape[0]
    du = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * texel)
    dv = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2 * texel)
    n = np.stack([-du, -dv, np.ones_like(height)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n * 0.5 + 0.5


def halved(image):
    return (image[0::2, 0::2] + image[1::2, 0::2]
            + image[0::2, 1::2] + image[1::2, 1::2]) / 4


def save_texture(name, rgb, colour):
    """Saved as a JPEG and loaded back, so the exporter copies the file."""
    height, width = rgb.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=False)
    rgba = np.concatenate([np.clip(rgb, 0, 1), np.ones((height, width, 1))], 2)
    image.pixels.foreach_set(rgba.astype(np.float32).ravel())
    path = TEXTURES / f"{name}.jpg"
    image.file_format = "JPEG"
    image.save(filepath=str(path), quality=JPEG_QUALITY)
    bpy.data.images.remove(image)
    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    print(f"texture {name}: {width}x{height}, {path.stat().st_size // 1024} KB")
    return loaded


def roughness_map(name, roughness):
    zero = np.zeros_like(roughness)
    return save_texture(name, np.stack([roughness, roughness, zero], -1), False)


def board_marked_concrete():
    """8 x 8 m of concrete cast against 16 cm sawn boards laid along u."""
    size, boards = 2048, 50
    rng = np.random.default_rng(11)
    metres = WALL_TILE / size
    v = (np.arange(size) + 0.5) / size * boards
    board = v.astype(int)
    across = (v - board) * WALL_TILE / boards

    grain = spectral(size, 1, 0.75, along_u=0.035, along_v=1.0, low=6)
    fine = spectral(size, 2, 0.35, along_u=0.12, along_v=1.0, low=40)
    height = np.zeros((size, size))
    tone = np.zeros((size, size))
    seam = np.zeros((size, size))
    u = np.arange(size)

    for index in range(boards):
        rows = np.where(board == index)[0]
        cuts = np.cumsum(rng.uniform(2.2, 4.2, 3)) / metres
        cuts = np.sort((cuts + rng.uniform(0, size)) % size)
        length = np.searchsorted(cuts, u) % len(cuts)
        depth = rng.normal(0, 0.0011, len(cuts))[length]
        shade = np.clip(rng.normal(0, 0.9, len(cuts)), -1.4, 1.4)[length]
        cup = (across[rows] / 0.16 - 0.5) ** 2 * rng.uniform(-0.004, 0.004)
        shift = int(rng.integers(size))
        height[rows] = (depth[None, :] + cup[:, None]
                        + 0.00055 * np.roll(grain[rows], shift, 1)
                        + 0.00022 * np.roll(fine[rows], shift, 1))
        tone[rows] = shade[None, :] + 0.55 * np.roll(grain[rows], shift, 1)

        for cut in cuts:
            distance = np.abs((u - cut + size / 2) % size - size / 2)
            seam[rows] = np.maximum(seam[rows], (distance < 1.0)[None, :] * 0.7)

    # Grout that ran between the boards: a broken, slightly raised fin.
    edge = np.minimum(across, WALL_TILE / boards - across)
    run = smoothstep(-0.6, 0.8, spectral(size, 3, 0.9, along_u=0.2, low=3))
    fin = (1.0 - smoothstep(0.001, 0.006, edge))[:, None] * (0.35 + 0.65 * run)
    height += 0.0022 * fin - 0.0016 * seam

    # Every ten boards a pour ends, in a tighter, darker line.
    pour = np.zeros(size)
    for lift in range(0, boards, 10):
        distance = np.abs((v - lift + boards / 2) % boards - boards / 2)
        pour = np.maximum(pour, 1.0 - smoothstep(0.02, 0.09, distance))
    height -= 0.003 * pour[:, None]

    cloud = spectral(size, 4, 1.5, low=1, high=60)
    streak = spectral(size, 5, 1.0, along_u=1.0, along_v=0.08, low=5)
    speck = spectral(size, 6, 0.2, low=100)
    albedo = (0.395 + 0.022 * tone + 0.026 * cloud
              - 0.018 * np.maximum(streak - 0.4, 0) + 0.009 * speck
              + 0.02 * fin - 0.07 * seam - 0.09 * pour[:, None])
    roughness = 0.74 + 0.035 * cloud - 0.02 * tone + 0.03 * speck

    for _ in range(2600):
        at = rng.uniform(0, size, 2)
        radius = rng.uniform(0.6, 1.7)
        stamp(height, *at, radius, -0.0025, 0.6)
        stamp(albedo, *at, radius, 0.2, 0.6)

    # Tie holes: 1.6 m apart along the boards, two to a pour.
    for column in range(5):
        for row in range(10):
            at = ((column + 0.5) * size / 5, (row * 5 + 2.5) * size / boards)
            stamp(albedo, *at, 8.0, 0.34, 1.5)
            stamp(height, *at, 5.4, -0.012, 1.2)
            stamp(albedo, *at, 5.0, 0.10, 1.4)

    tint = np.array([1.02, 1.0, 0.965])
    warm = 0.012 * spectral(size, 7, 1.6, low=1, high=20)[..., None]
    rgb = albedo[..., None] * (tint + warm * np.array([1.0, 0.1, -1.2]))
    srgb = 1.055 * np.clip(rgb, 0.001, 1) ** (1 / 2.4) - 0.055
    return (save_texture("ConcreteColour", srgb, True),
            roughness_map("ConcreteRoughness", roughness),
            save_texture("ConcreteNormal", normals(height, WALL_TILE), False))


def polished_concrete():
    """8.5 x 8.5 m of ground and sealed slab with a sawn joint each 4.25 m."""
    size = 2048
    rng = np.random.default_rng(23)
    cloud = spectral(size, 31, 1.45, low=1, high=120)
    trowel = spectral(size, 32, 1.1, low=6, high=400)
    stain = smoothstep(0.7, 2.2, spectral(size, 33, 1.7, low=2, high=300))
    speck = spectral(size, 34, 0.25, low=120)

    albedo = (0.165 + 0.013 * cloud + 0.008 * trowel + 0.009 * speck
              - 0.022 * stain)
    roughness = 0.125 + 0.016 * cloud + 0.014 * trowel + 0.05 * stain
    height = 0.00002 * spectral(size, 35, 0.3, low=200)

    # Aggregate the grinding exposed.
    for _ in range(9000):
        at = rng.uniform(0, size, 2)
        stamp(albedo, *at, rng.uniform(0.6, 1.6),
              rng.choice([0.13, 0.17, 0.27, 0.31]), 0.8)

    # Hairline cracks, wandering from a joint.
    for _ in range(5):
        at = np.array([rng.choice([0, size / 2]), rng.uniform(0, size)])
        heading = rng.uniform(-0.6, 0.6) + rng.choice([0, math.pi])
        for _ in range(int(rng.uniform(250, 600))):
            heading += rng.normal(0, 0.16)
            at += 1.2 * np.array([math.cos(heading), math.sin(heading)])
            stamp(albedo, *(at % size), 0.45, 0.10, 0.6)

    edge = np.abs((np.arange(size) + size / 4) % (size / 2) - size / 4)
    line = 1.0 - smoothstep(0.6, 1.6, edge)
    joint = np.maximum(line[None, :], line[:, None])
    albedo = albedo * (1 - joint) + 0.035 * joint
    roughness = roughness * (1 - joint) + 0.8 * joint
    height = height - 0.004 * joint

    rgb = np.clip(albedo, 0.01, 1)[..., None] * np.array([1.02, 1.0, 0.955])
    srgb = 1.055 * rgb ** (1 / 2.4) - 0.055
    return (save_texture("FloorColour", srgb, True),
            roughness_map("FloorRoughness", np.clip(roughness, 0.07, 1)),
            save_texture("FloorNormal", halved(normals(height, FLOOR_TILE)),
                         False))


def oak():
    size = 512
    warp = spectral(size, 41, 1.6, along_u=0.12, low=1, high=40)
    v = np.arange(size)[:, None] / size
    rings = 0.5 + 0.5 * np.sin(2 * math.pi * (9 * v + 0.55 * warp))
    fibre = spectral(size, 42, 0.5, along_u=0.03, low=12)
    tone = 0.74 + 0.08 * rings ** 2 + 0.035 * fibre
    rgb = np.clip(tone, 0.2, 1)[..., None] * np.array([0.82, 0.68, 0.52])
    return save_texture("OakColour", rgb, True)


# --- Materials ----------------------------------------------------------------


def gltf_output_group():
    """The group the exporter reads the occlusion texture from."""
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupInput")
    group.nodes.new("NodeGroupOutput")
    return group


def make_material(name, colour=(0.5, 0.5, 0.5), roughness=0.5, metallic=0.0,
                  emission=None, colour_map=None, roughness_map_=None,
                  normal_map=None):
    material = bpy.data.materials.new(name)
    material.use_backface_culling = True
    if material.node_tree is None:
        material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic

    if emission:
        tint, strength = emission
        shader.inputs["Emission Color"].default_value = (*tint, 1)
        shader.inputs["Emission Strength"].default_value = strength

    def image_node(image):
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        return node

    if colour_map:
        links.new(image_node(colour_map).outputs["Color"],
                  shader.inputs["Base Color"])
    if roughness_map_:
        split = nodes.new("ShaderNodeSeparateColor")
        links.new(image_node(roughness_map_).outputs["Color"], split.inputs[0])
        links.new(split.outputs["Green"], shader.inputs["Roughness"])
        links.new(split.outputs["Blue"], shader.inputs["Metallic"])
    if normal_map:
        bump = nodes.new("ShaderNodeNormalMap")
        links.new(image_node(normal_map).outputs["Color"], bump.inputs["Color"])
        links.new(bump.outputs["Normal"], shader.inputs["Normal"])
    return material


def add_occlusion(material, image):
    """Occlusion on the second UV set."""
    nodes, links = material.node_tree.nodes, material.node_tree.links
    group = nodes.new("ShaderNodeGroup")
    group.node_tree = gltf_output_group()
    uv = nodes.new("ShaderNodeUVMap")
    uv.uv_map = "Occlusion"
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    split = nodes.new("ShaderNodeSeparateColor")
    links.new(uv.outputs["UV"], texture.inputs["Vector"])
    links.new(texture.outputs["Color"], split.inputs[0])
    links.new(split.outputs["Red"], group.inputs["Occlusion"])


# --- Geometry -----------------------------------------------------------------


def link(name, data, matrix=None):
    obj = bpy.data.objects.new(name, data)
    if matrix is not None:
        obj.matrix_world = matrix
    bpy.context.scene.collection.objects.link(obj)
    return obj


def world_uv(point, normal, tile):
    x, y, z = point
    if abs(normal.z) > 0.5:
        return y / tile, x / tile
    # Each wall starts elsewhere in the tile, by whole pours (0.2 of it) in
    # height, so the boards meet at the corners and no wall repeats another.
    if normal.x > 0.5:
        return y / tile, z / tile
    if normal.x < -0.5:
        return y / tile + 0.43, z / tile + 0.4
    return x / tile + 0.17, z / tile + 0.6


class Quads:
    """Flat rectangles with world-space UVs and an occlusion atlas."""

    WHITE = (0.98, 0.98)

    def __init__(self, tile):
        self.tile = tile
        self.points, self.faces, self.uvs, self.atlas = [], [], [], []

    def rect(self, origin, across, up, atlas=None):
        """Faces across x up. atlas maps a corner to the occlusion UV."""
        origin, across, up = Vector(origin), Vector(across), Vector(up)
        normal = across.cross(up).normalized()
        first = len(self.points)
        for corner in (origin, origin + across, origin + across + up,
                       origin + up):
            self.points.append(corner)
            self.uvs.append(world_uv(corner, normal, self.tile))
            self.atlas.append(atlas(corner) if atlas else self.WHITE)
        self.faces.append(range(first, first + 4))

    def build(self, name, material):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(self.points, [], [list(f) for f in self.faces])
        for layer, values in (("UVMap", self.uvs), ("Occlusion", self.atlas)):
            uv = mesh.uv_layers.new(name=layer)
            for loop in mesh.loops:
                uv.data[loop.index].uv = values[loop.vertex_index]
        mesh.materials.append(material)
        return link(name, mesh)


def boxes(name, material, items, bevel=0.0, uv_along=None):
    """items: (centre, size) pairs, merged into one mesh."""
    bm = bmesh.new()
    for centre, size in items:
        bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Translation(centre)
                              @ Matrix.Diagonal((*size, 1)))
    if bevel:
        bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=2,
                        profile=0.5, affect="EDGES")
    if uv_along:
        layer = bm.loops.layers.uv.new("UVMap")
        for face in bm.faces:
            for loop in face.loops:
                x, y, z = loop.vert.co
                loop[layer].uv = (x / uv_along, (y + z) / uv_along)
    return finish(name, bm, [material], smooth=bevel > 0)


def finish(name, bm, materials, smooth):
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    for material in materials:
        mesh.materials.append(material)
    if smooth:
        mesh.shade_smooth()
        mesh.set_sharp_from_angle(angle=math.radians(50))
    return link(name, mesh)


def build_hall(concrete, floor_material):
    """The atlas holds the walls and ceiling at 40 m to the unit square."""
    def at(u, v, du, dv):
        return lambda p: ((u + du(p)) / 40, (v + dv(p)) / 40)

    y_of, x_of, z_of = (lambda p: p.y - NEAR), (lambda p: p.x - LEFT), (lambda p: p.z)
    left = at(0.2, 0.2, y_of, z_of)
    right = at(20.5, 0.2, y_of, z_of)
    far = at(0.2, 9.0, x_of, z_of)
    near = at(20.5, 9.0, x_of, z_of)
    above = at(0.2, 18.0, y_of, x_of)

    width, depth = RIGHT - LEFT, FAR - NEAR
    hall = Quads(WALL_TILE)
    hall.rect((LEFT, NEAR, 0), (0, depth, 0), (0, 0, CEILING), left)
    hall.rect((LEFT, FAR, 0), (width, 0, 0), (0, 0, CEILING), far)
    hall.rect((RIGHT, NEAR, 0), (-width, 0, 0), (0, 0, CEILING), near)
    hall.rect((SLOT_RIGHT, FAR, CEILING), (RIGHT - SLOT_RIGHT, 0, 0),
              (0, -depth, 0), above)

    # The right wall, round its doorway, and the passage behind it.
    y0, y1, top = DOOR
    hall.rect((RIGHT, y0, 0), (0, NEAR - y0, 0), (0, 0, CEILING), right)
    hall.rect((RIGHT, FAR, 0), (0, y1 - FAR, 0), (0, 0, CEILING), right)
    hall.rect((RIGHT, y1, top), (0, y0 - y1, 0), (0, 0, CEILING - top), right)
    end = RIGHT + DOOR_DEPTH
    hall.rect((RIGHT, y1, 0), (DOOR_DEPTH, 0, 0), (0, 0, top))
    hall.rect((end, y0, 0), (-DOOR_DEPTH, 0, 0), (0, 0, top))
    hall.rect((end, y1, 0), (0, y0 - y1, 0), (0, 0, top))
    hall.rect((RIGHT, y1, top), (DOOR_DEPTH, 0, 0), (0, y0 - y1, 0))

    # The outside, which only the shadow maps see: it keeps the sun out.
    a, b, c, d = LEFT - SHELL, end + SHELL, NEAR - SHELL, FAR + SHELL
    hall.rect((a, c, -SHELL), (0, 0, UPSTAND + SHELL), (0, d - c, 0))
    hall.rect((b, c, -SHELL), (0, d - c, 0), (0, 0, UPSTAND + SHELL))
    hall.rect((a, c, -SHELL), (b - a, 0, 0), (0, 0, UPSTAND + SHELL))
    hall.rect((b, d, -SHELL), (a - b, 0, 0), (0, 0, UPSTAND + SHELL))
    hall.rect((SLOT_RIGHT, c, UPSTAND), (b - SLOT_RIGHT, 0, 0), (0, d - c, 0))
    hall.rect((a, c, UPSTAND), (LEFT - a, 0, 0), (0, d - c, 0))
    hall.build("Hall", concrete)

    floor = Quads(FLOOR_TILE)
    floor.rect((LEFT, NEAR, 0), (width, 0, 0), (0, depth, 0),
               lambda p: ((p.x - LEFT) / 20.5, (p.y - NEAR) / 20.5))
    floor.rect((RIGHT, y0, 0), (DOOR_DEPTH, 0, 0), (0, y1 - y0, 0))
    floor.build("FloorSlab", floor_material)


def build_skylight(material):
    """The slot's glowing lining. The slot is open above, to let in the sun."""
    rise = UPSTAND - CEILING
    lining = Quads(1.0)
    lining.rect((LEFT, FAR, CEILING), (0, NEAR - FAR, 0), (0, 0, rise))
    lining.rect((SLOT_RIGHT, NEAR, CEILING), (0, FAR - NEAR, 0), (0, 0, rise))
    lining.rect((LEFT, FAR, CEILING), (SLOT_RIGHT - LEFT, 0, 0), (0, 0, rise))
    lining.rect((SLOT_RIGHT, NEAR, CEILING), (LEFT - SLOT_RIGHT, 0, 0),
                (0, 0, rise))
    lining.build("SkylightSlot", material)


def build_washes(material, dark):
    gap, thick = 0.05, 0.03
    x0, x1, y0, y1 = LEFT + gap, RIGHT - gap, NEAR + 0.1, FAR - 0.1

    def run(name, start, end, inward):
        start, end, inward = Vector(start), Vector(end), Vector(inward)
        centre, span = (start + end) / 2, end - start
        size = [max(abs(span.x), thick), max(abs(span.y), thick), 0.02]
        lip = [max(abs(span.x), 0.008), max(abs(span.y), 0.008), 0.035]
        boxes(name, material, [(centre + Vector((0, 0, 0.012)), size)])
        return centre + inward * 0.03 + Vector((0, 0, 0.0175)), lip

    lips = [
        run("FloorWash_L", (x0, y0, 0), (x0, y1, 0), (1, 0, 0)),
        run("FloorWash_R", (x1, y0, 0), (x1, DOOR[0] - 0.1, 0), (-1, 0, 0)),
        run("FloorWash_R2", (x1, DOOR[1] + 0.1, 0), (x1, y1, 0), (-1, 0, 0)),
        run("FloorWash_Back", (LEFT + 0.1, FAR - gap, 0),
            (RIGHT - 0.1, FAR - gap, 0), (0, -1, 0)),
        run("FloorWash_Passage", (RIGHT + 0.5, DOOR[1] - gap, 0),
            (RIGHT + DOOR_DEPTH - 0.1, DOOR[1] - gap, 0), (0, -1, 0)),
    ]
    boxes("WashChannels", dark, lips)


def build_rig(dark):
    """A tray flush with the ceiling: a slat each side of each row's slot."""
    margin = 0.45
    half_x = GRID_HALF_X + margin
    slats, thick = [], 0.12
    edges = [-GRID_HALF_Y - margin]
    for row in range(ROWS):
        y = -GRID_HALF_Y + row * SPACING
        edges += [y - RIG_SLOT / 2, y + RIG_SLOT / 2]
    edges.append(GRID_HALF_Y + margin)

    for near, far in zip(edges[0::2], edges[1::2]):
        slats.append(((0, (near + far) / 2, RIG_BOTTOM + thick / 2),
                      (2 * half_x, far - near, thick)))
    boxes("RigSlats", dark, slats, bevel=0.006)

    # Closes the slots from above and carries the tray up to the ceiling.
    top = CEILING - RIG_BOTTOM
    half_y = GRID_HALF_Y + margin
    boxes("RigHousing", dark, [((0, 0, RIG_BOTTOM + 0.2 + (top - 0.2) / 2),
                                (2 * half_x - 0.1, 2 * half_y - 0.1, top - 0.2)),
                               ((0, 0, RIG_BOTTOM + 0.16),
                                (2 * half_x - 0.16, 2 * half_y - 0.16, 0.08))])


def build_balls(steel, wire):
    """One mesh for all: the sphere about the origin, its ferrule and wire."""
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=4, radius=BALL_RADIUS)

    def tube(radius, low, high, sides, capped):
        before = set(bm.faces)
        bmesh.ops.create_cone(bm, segments=sides, radius1=radius, radius2=radius,
                              depth=high - low, cap_ends=capped, cap_tris=capped,
                              matrix=Matrix.Translation((0, 0, (low + high) / 2)))
        return set(bm.faces) - before

    tube(0.013, BALL_RADIUS - 0.004, BALL_RADIUS + 0.045, 10, True)
    for face in tube(WIRE_RADIUS, BALL_RADIUS + 0.04, WIRE_LENGTH, 6, False):
        face.material_index = 1

    first = finish("Ball_00_00", bm, [steel, wire], smooth=True)
    mesh = first.data
    mesh.name = "Ball"
    for column in range(COLUMNS):
        for row in range(ROWS):
            name = f"Ball_{column:02d}_{row:02d}"
            obj = first if (column, row) == (0, 0) else link(name, mesh)
            obj.location = (column * SPACING - GRID_HALF_X,
                            row * SPACING - GRID_HALF_Y, REST_HEIGHT)


def build_bench(oak_material, dark):
    x, y = 3.4, -4.2
    boxes("BenchSeat", oak_material,
          [((x, y + dy, 0.42), (2.4, 0.135, 0.06)) for dy in (-0.142, 0, 0.142)],
          bevel=0.006, uv_along=1.2)
    legs = []
    for side in (-0.95, 0.95):
        legs += [((x + side, y, 0.383), (0.05, 0.40, 0.012)),
                 ((x + side, y - 0.19, 0.19), (0.05, 0.012, 0.38)),
                 ((x + side, y + 0.19, 0.19), (0.05, 0.012, 0.38)),
                 ((x + side, y, 0.006), (0.05, 0.40, 0.012))]
    boxes("BenchFrame", dark, legs, bevel=0.002)


# --- Lights and cameras -------------------------------------------------------


def aimed(eye, target):
    eye = Vector(eye)
    turn = (Vector(target) - eye).to_track_quat("-Z", "Y")
    return Matrix.LocRotScale(eye, turn, None)


def add_light(name, kind, colour, energy, matrix, shadows=True, radius=0.0):
    light = bpy.data.lights.new(name, kind)
    light.color, light.energy = colour, energy
    obj = link(name, light, matrix)
    obj["castsShadows"] = shadows
    obj["shadowRadius"] = radius
    return obj


def add_spot(name, colour, candela, eye, target, cone, blend, **options):
    spot = add_light(name, "SPOT", colour,
                     candela * 4 * math.pi / LUMENS_PER_WATT,
                     aimed(eye, target), **options)
    spot.data.spot_size = math.radians(cone)
    spot.data.spot_blend = blend
    return spot


def add_area(name, colour, nits, centre, direction, along, width, height):
    """An area light: glTF has none, so the node carries eacpRectLight."""
    light = bpy.data.lights.new(name, "AREA")
    light.shape, light.size, light.size_y = "RECTANGLE", width, height
    light.color = colour
    back, right = -Vector(direction), Vector(along)
    up = back.cross(right)
    matrix = Matrix((right, up, back)).transposed().to_4x4()
    matrix.translation = Vector(centre)
    obj = link(name, light, matrix)
    obj["eacpRectLight"] = {"width": width, "height": height,
                            "color": list(colour), "intensity": nits}


def build_lights(dark):
    add_light("Sun", "SUN", (1.0, 0.93, 0.82), SUN_LUX / LUMENS_PER_WATT,
              aimed((-9.5, -4, 11), Vector((-9.5, -4, 11)) + SUN_TRAVEL)
              ).data.angle = math.radians(0.5)

    for name, side in (("Wash_L", -1), ("Wash_R", 1)):
        add_spot(name, WARM, 9.0, (side * 6.6, -2.5, 0.25), (side * 8.5, -2.5, 2.4),
                 150, 1.0, shadows=False)

    fixtures = []
    for index, (x, y, target) in enumerate([(-5.0, -6.5, (-3.0, 0, 2.2)),
                                            (0.0, -7.5, (0.0, 0, 2.2)),
                                            (5.0, -6.5, (3.0, 0, 2.2))]):
        eye = Vector((x, y, CEILING - 0.35))
        add_spot(f"Spot_{index}", (1.0, 0.88, 0.74), 110.0, eye, target, 48, 0.6,
                 radius=0.04)
        fixtures.append((eye, target))

    bm = bmesh.new()
    for eye, target in fixtures:
        body = aimed(eye, target) @ Matrix.Translation((0, 0, 0.11))
        bmesh.ops.create_cone(bm, segments=24, radius1=0.055, radius2=0.055,
                              depth=0.2, cap_ends=True, matrix=body)
        bmesh.ops.create_cone(
            bm, segments=10, radius1=0.012, radius2=0.012, depth=0.3,
            cap_ends=True, matrix=Matrix.Translation(
                body.translation + Vector((0, 0, 0.15))))
    bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Translation(
        (0, -6.95, CEILING - 0.02)) @ Matrix.Diagonal((11, 0.04, 0.04, 1)))
    finish("SpotFixtures", bm, [dark], smooth=True)

    middle = (NEAR + FAR) / 2
    add_area("Area_Skylight", SKY, SKYLIGHT_NITS,
             ((LEFT + SLOT_RIGHT) / 2, middle, CEILING - 0.01), (0, 0, -1),
             (0, 1, 0), FAR - NEAR, SLOT_RIGHT - LEFT)
    for name, x in (("Area_Wash_L", LEFT + 0.05), ("Area_Wash_R", RIGHT - 0.05)):
        add_area(name, WARM, WASH_NITS, (x, middle, 0.03), (0, 0, 1), (0, 1, 0),
                 FAR - NEAR - 0.2, 0.04)
    add_area("Area_Wash_Back", WARM, WASH_NITS, (0, FAR - 0.05, 0.03), (0, 0, 1),
             (1, 0, 0), RIGHT - LEFT - 0.2, 0.04)


CAMERAS = {
    "Hero": ((-1.6, -11.4, 5.3), (0.0, 0.4, 3.0), 48),
    "Low": ((0.6, -8.2, 0.8), (-0.5, 1.0, 3.0), 52),
    "Side": ((7.9, -4.6, 4.4), (-1.0, 0.9, 2.3), 48),
}


def build_cameras():
    for name, (eye, target, view) in CAMERAS.items():
        camera = bpy.data.cameras.new(name)
        camera.sensor_fit = "VERTICAL"
        camera.angle_y = math.radians(view)
        camera.clip_start, camera.clip_end = 0.05, 60.0
        link(name, camera, aimed(eye, target))


# --- Occlusion ----------------------------------------------------------------


def bake_occlusion(name, object_name, size):
    """Bakes to the Occlusion UVs, without the balls, which move."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 256
    scene.world.light_settings.distance = 3.0
    obj = bpy.data.objects[object_name]

    for other in scene.objects:
        other.hide_render = other.name.startswith("Ball_")

    image = bpy.data.images.new(name + "Bake", size, size, alpha=False,
                                float_buffer=True)
    plain = bpy.data.materials.new("Bake")
    if plain.node_tree is None:
        plain.use_nodes = True
    node = plain.node_tree.nodes.new("ShaderNodeTexImage")
    node.image = image
    plain.node_tree.nodes.active = node
    kept = obj.data.materials[0]
    obj.data.materials[0] = plain
    obj.data.uv_layers.active = obj.data.uv_layers["Occlusion"]

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.bake(type="AO", margin=6, use_clear=True)

    obj.data.materials[0] = kept
    obj.data.uv_layers.active = obj.data.uv_layers["UVMap"]
    for other in scene.objects:
        other.hide_render = False

    pixels = np.empty(size * size * 4, np.float32)
    image.pixels.foreach_get(pixels)
    ao = pixels.reshape(size, size, 4)[..., :3].mean(-1, keepdims=True)
    ao[int(size * 0.96):, int(size * 0.96):] = 1.0
    bpy.data.materials.remove(plain)
    bpy.data.images.remove(image)
    add_occlusion(kept, save_texture(name, np.repeat(ao, 3, 2), False))


# --- Building, exporting, checking --------------------------------------------


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.world = bpy.data.worlds.new("World")
    scene.render.resolution_x, scene.render.resolution_y = 1280, 720

    colour, rough, bump = board_marked_concrete()
    concrete = make_material("Concrete", colour_map=colour, roughness_map_=rough,
                             normal_map=bump)
    colour, rough, bump = polished_concrete()
    floor = make_material("Floor", colour_map=colour, roughness_map_=rough,
                          normal_map=bump)
    dark = make_material("DarkMetal", (0.022, 0.022, 0.024), 0.42)
    steel = make_material("Ball", (0.80, 0.79, 0.77), 0.07, 1.0)
    wire = make_material("Wire", (0.42, 0.42, 0.43), 0.35, 1.0)
    timber = make_material("Oak", roughness=0.5, colour_map=oak())
    skylight = make_material("Skylight", (0, 0, 0), 1.0,
                             emission=(SKY, SKYLIGHT_NITS))
    wash = make_material("FloorWash", (0, 0, 0), 1.0, emission=(WARM, WASH_NITS))

    build_hall(concrete, floor)
    build_skylight(skylight)
    build_washes(wash, dark)
    build_rig(dark)
    build_balls(steel, wire)
    build_bench(timber, dark)
    build_lights(dark)
    build_cameras()
    bpy.context.view_layer.update()
    # Not the roughness maps' size: the exporter packs occlusion and roughness
    # maps of one size into one image, though these use different UV sets.
    bake_occlusion("ConcreteOcclusion", "Hall", 1024)
    bake_occlusion("FloorOcclusion", "FloorSlab", 512)


def export(path):
    bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", export_yup=True,
        export_apply=False, export_draco_mesh_compression_enable=False,
        export_image_format="AUTO", export_lights=True, export_cameras=True,
        export_import_convert_lighting_mode="SPEC", export_extras=True,
        export_animations=False, export_tangents=False)


def verify(path):
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + length])
    nodes = {n.get("name"): n for n in doc["nodes"]}
    balls = [nodes[f"Ball_{c:02d}_{r:02d}"]
             for c in range(COLUMNS) for r in range(ROWS)]
    assert len({n["mesh"] for n in balls}) == 1, "the balls share no mesh"
    assert len({n["translation"][1] for n in balls}) == 1, "rest heights differ"
    assert not any("rotation" in n or "scale" in n for n in balls)
    materials = [m["name"] for m in doc["materials"]]
    assert {"Ball", "Skylight", "FloorWash", "Concrete", "Floor"} <= set(materials)
    for name in ("Sun", "Wash_L", "Wash_R", "Spot_0", "Spot_1", "Spot_2"):
        assert "KHR_lights_punctual" in nodes[name]["extensions"], name
    for name in CAMERAS:
        assert "camera" in nodes[name], name

    def triangles(mesh):
        return sum(doc["accessors"][p["indices"]]["count"] // 3
                   for p in mesh["primitives"])

    ball = triangles(doc["meshes"][balls[0]["mesh"]])
    total = sum(triangles(doc["meshes"][n["mesh"]])
                for n in doc["nodes"] if "mesh" in n)
    print(f"verified {path.name}: {len(data) / 1e6:.2f} MB, {len(balls)} balls, "
          f"ball {ball} triangles, scene {total}")
    print("materials", materials)
    print("other nodes", [n for n in nodes if not n.startswith("Ball_")])
    print("lights", json.dumps(doc["extensions"]["KHR_lights_punctual"]))
    print("images", [(i["name"], i["mimeType"],
                      doc["bufferViews"][i["bufferView"]]["byteLength"] // 1024)
                     for i in doc["images"]])
    print("occlusion", [(m["name"], m["occlusionTexture"])
                        for m in doc["materials"] if "occlusionTexture" in m])
    print("extensions", doc.get("extensionsUsed"))
    print("Ball_00_00", nodes["Ball_00_00"], "Ball_23_11", nodes["Ball_23_11"])


# --- Preview ------------------------------------------------------------------


def wave(column, row):
    """A made-up spectrum: a few peaks that drift and fade with age."""
    c = column / (COLUMNS - 1)
    age = row / (ROWS - 1)
    peaks = ((0.12, 0.13, 1.0, 3.0), (0.45, 0.13, 0.75, 4.0), (0.80, 0.14, 0.5, 3.5))
    level = sum(gain * math.exp(-((c - at) / width) ** 2)
                * (0.62 + 0.38 * math.cos(rate * age + at * 4))
                for at, width, gain, rate in peaks)
    return min(1.0, level * (1 - 0.35 * age) + 0.05)


def preview(path, directory, cameras, samples, direct):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(path))
    scene = bpy.context.scene

    for obj in list(scene.objects):
        if obj.name.startswith("Ball_"):
            _, column, row = obj.name.split("_")
            obj.location.z += TRAVEL * wave(int(column), int(row))
        elif obj.type == "LIGHT":
            # Blender's watts to the glTF units, so exposure 0 is the app's 1.
            obj.data.energy *= LUMENS_PER_WATT
        elif "eacpRectLight" in obj:
            rect = obj["eacpRectLight"]
            light = bpy.data.lights.new(obj.name, "AREA")
            light.shape = "RECTANGLE"
            light.size, light.size_y = rect["width"], rect["height"]
            light.color = rect["color"][:]
            light.energy = (rect["intensity"] * math.pi * rect["width"]
                            * rect["height"])
            link(obj.name + "_Preview", light, obj.matrix_world
                 ).visible_camera = False

    world = bpy.data.worlds.new("Sky")
    if world.node_tree is None:
        world.use_nodes = True
    background = world.node_tree.nodes["Background"]
    background.inputs[0].default_value = (*SKY, 1)
    background.inputs[1].default_value = 0.8
    scene.world = world

    render = scene.render
    render.engine = "CYCLES"
    render.resolution_x, render.resolution_y = 1280, 720
    render.image_settings.file_format = "JPEG"
    render.image_settings.quality = 88
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.cycles.sample_clamp_indirect = 6.0
    if direct:
        scene.cycles.diffuse_bounces = 0
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"

    for name in cameras:
        scene.camera = bpy.data.objects[name]
        render.filepath = str(directory / f"{name}{'-direct' if direct else ''}.jpg")
        bpy.ops.render.render(write_still=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=Path("Kinetic.glb"))
    parser.add_argument("--preview", type=Path)
    parser.add_argument("--preview-only", action="store_true")
    parser.add_argument("--cameras", default="Hero")
    parser.add_argument("--samples", type=int, default=96)
    parser.add_argument("--direct", action="store_true")
    given = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    args = parser.parse_args(given)
    output = args.output.resolve()

    if not args.preview_only:
        build()
        export(output)
        verify(output)

    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        preview(output, args.preview.resolve(), args.cameras.split(","),
                args.samples, args.direct)


try:
    main()
except BaseException as error:
    if isinstance(error, SystemExit) and not error.code:
        raise
    import traceback
    traceback.print_exc()
    sys.exit(1)
