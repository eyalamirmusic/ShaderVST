"""Generate Assets/NeonAlley.glb: a narrow city alley at night after rain (CC0).

Sixteen abstract neon signs line both walls and stand for a spectrum: bass
nearest the camera, treble furthest away. The app animates the scene by name;
the names, axes and ranges it may rely on are listed in Assets/NeonAlley.md.

Everything is made here: the meshes from primitives, the textures from numpy
noise. Nothing is downloaded. Textures are written as JPEGs, which the glTF
exporter copies into the file as they are.

    blender -b --factory-startup -P NeonAlley.py -- --export NeonAlley.glb
    blender -b --factory-startup -P NeonAlley.py -- --preview NeonAlley.glb \\
        --camera Hero --out hero.png

--preview imports the exported file and renders that, so that the picture
shows what the app is given, not what Blender was.

Axes: authored Z-up in metres, with the alley running along +Y; the exporter
turns that Y-up, so a Blender point (x, y, z) lands at glTF (x, z, -y).
"""

import argparse
import math
import random
import sys
import tempfile
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector, noise as mnoise
from mathutils.bvhtree import BVHTree

LUMENS_PER_WATT = 683.0

# The alley's walls are at x = -HALF and x = HALF.
HALF = 1.9
NEAR_Y = -7.0
FAR_Y = 25.0
EYE = 1.6

GROUND_TILE = 12.0
GROUND_SIZE = (4096, 2048)

SIGN_COUNT = 16
NEON_NITS = 30.0
GLOW_NITS = 0.8
NEON_LIGHT_CANDELA = 7.0
LAMP_CANDELA = 90.0
MOON_LUX = 0.5

RNG = random.Random(7)
TEXTURES = Path(tempfile.mkdtemp(prefix="neon-alley-"))


# --- Noise --------------------------------------------------------------------


def smoothstep(low, high, value):
    t = np.clip((value - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
    return a + (b - a) * t


def fractal(shape, seed, low=1.0, high=None, slope=1.0, stretch=(1.0, 1.0)):
    """Tiling noise of unit deviation: white noise shaped in the frequency
    domain. low and high are in cycles per texture width; slope is how fast the
    amplitude falls; stretch elongates the features along (rows, columns)."""
    rows, columns = shape
    spectrum = np.fft.rfft2(np.random.default_rng(seed).standard_normal(shape))
    fy = np.fft.fftfreq(rows)[:, None] * columns * stretch[0]
    fx = np.fft.rfftfreq(columns)[None, :] * columns * stretch[1]
    f = np.sqrt(fx * fx + fy * fy)
    f[0, 0] = 1.0
    gain = f ** (-slope - 0.5) / (1.0 + (low / f) ** 6)
    if high is not None:
        gain /= 1.0 + (f / high) ** 6
    gain[0, 0] = 0.0
    field = np.fft.irfft2(spectrum * gain, s=shape)
    return field / field.std()


def cells(shape, rows, columns, seed):
    """Tiling Worley noise: nearest and second-nearest distance in cells, and a
    random value per cell."""
    rng = np.random.default_rng(seed)
    jitter = rng.random((rows, columns, 2))
    value = rng.random((rows, columns))
    y = (np.arange(shape[0]) + 0.5)[:, None] / shape[0] * rows
    x = (np.arange(shape[1]) + 0.5)[None, :] / shape[1] * columns
    iy, ix = np.floor(y).astype(int), np.floor(x).astype(int)
    first = np.full(shape, 9.0)
    second = np.full(shape, 9.0)
    owner = np.zeros(shape)

    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            cy, cx = (iy + oy) % rows, (ix + ox) % columns
            point = jitter[cy, cx]
            d = np.hypot(iy + oy + point[..., 0] - y, ix + ox + point[..., 1] - x)
            closer = d < first
            second = np.where(closer, first, np.minimum(second, d))
            owner = np.where(closer, value[cy, cx], owner)
            first = np.where(closer, d, first)

    return first, second, owner


def slope_of(height, pixel):
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2.0 * pixel[1])
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2.0 * pixel[0])
    return dx, dy


def blur(field, radius):
    """Tiling Gaussian blur, radius in pixels."""
    fy = np.fft.fftfreq(field.shape[0])[:, None]
    fx = np.fft.rfftfreq(field.shape[1])[None, :]
    gain = np.exp(-2.0 * (math.pi * radius) ** 2 * (fx * fx + fy * fy))
    return np.fft.irfft2(np.fft.rfft2(field) * gain, s=field.shape)


def crack_lines(shape, seed, low, width, slope=1.0):
    """Wandering hairlines: the zero crossings of a noise field, width in
    pixels, 1 on the line."""
    field = fractal(shape, seed, low=low, slope=slope)
    dx, dy = slope_of(field, (1.0, 1.0))
    distance = np.abs(field) / (np.hypot(dx, dy) + 1e-3)
    return np.exp(-(distance / width) ** 2)


def tinted(colour, *factors):
    out = np.asarray(colour, dtype=float)
    out = np.broadcast_to(out, (*factors[0].shape, 3)).copy()
    for factor in factors:
        out *= factor[..., None]
    return out


def lerp3(a, b, t):
    return a + (np.asarray(b) - a) * t[..., None]


# --- Texture files ------------------------------------------------------------


def srgb(linear):
    linear = np.clip(linear, 0.0, 1.0)
    return np.where(linear <= 0.0031308, linear * 12.92,
                    1.055 * linear ** (1 / 2.4) - 0.055)


def save_jpeg(name, rgb, colour, quality):
    rows, columns = rgb.shape[:2]
    image = bpy.data.images.new(name, columns, rows, alpha=False)
    rgba = np.ones((rows, columns, 4), dtype=np.float32)
    rgba[..., :3] = np.clip(rgb, 0.0, 1.0)
    image.pixels.foreach_set(rgba.ravel())
    path = TEXTURES / f"{name}.jpg"
    image.file_format = "JPEG"
    image.save(filepath=str(path), quality=quality)
    bpy.data.images.remove(image)
    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    print(f"texture {name}: {columns}x{rows}, {path.stat().st_size / 1e6:.2f} MB")
    return loaded


def texture_set(name, metres, albedo, roughness, metallic, height, qualities,
                cavity=60.0):
    """height is in metres; metres is the size the texture covers (rows,
    columns)."""
    pixel = (metres[0] / height.shape[0], metres[1] / height.shape[1])
    dx, dy = slope_of(height, pixel)
    normal = np.stack([-dx, -dy, np.ones_like(dx)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    depth = blur(height, 0.012 / pixel[1]) - height
    occlusion = np.clip(1.0 - np.maximum(depth, 0.0) * cavity, 0.25, 1.0)
    orm = np.stack([occlusion, np.clip(roughness, 0.02, 1.0),
                    np.broadcast_to(metallic, height.shape)], axis=2)
    return {
        "albedo": save_jpeg(f"{name}_Albedo", srgb(albedo), True, qualities[0]),
        "normal": save_jpeg(f"{name}_Normal", normal * 0.5 + 0.5, False, qualities[1]),
        "orm": save_jpeg(f"{name}_ORM", orm, False, qualities[2]),
        "tile": metres[1],
    }


# --- Surfaces -----------------------------------------------------------------


def brick_set():
    size, metres = 2048, 3.6
    shape = (size, size)
    rows, columns = 48, 16
    rng = np.random.default_rng(11)
    wobble = fractal(shape, 1, low=30, slope=0.8)
    wobble_y = fractal(shape, 2, low=30, slope=0.8)
    axis = (np.arange(size) + 0.5) / size
    y = axis[:, None] * rows + wobble_y * 0.012
    row = np.floor(y).astype(int)
    x = axis[None, :] * columns + (row % 2) * 0.5 + wobble * 0.005
    column = np.floor(x).astype(int)
    r, c = row % rows, column % columns

    def per_brick(low, high):
        return rng.uniform(low, high, (rows, columns))[r, c]

    lx = (x - column - 0.5) * 225.0 + per_brick(-2.5, 2.5)
    ly = (y - row - 0.5) * 75.0 + per_brick(-1.5, 1.5)
    chips = np.maximum(fractal(shape, 3, low=25, slope=0.9) - 0.7, 0.0)
    edge = np.maximum(np.abs(lx) - 107.0, np.abs(ly) - 32.0) + chips * 5.0
    face = 1.0 - smoothstep(-5.0, 1.0, edge)

    grain = fractal(shape, 4, low=120, slope=0.2)
    lumps = fractal(shape, 5, low=20, slope=1.0)
    spalled = (per_brick(0.0, 1.0) > 0.9) * smoothstep(-0.4, 0.3, lumps)
    tilt = lx / 107.0 * per_brick(-0.7, 0.7) + ly / 32.0 * per_brick(-0.6, 0.6)
    brick_height = (per_brick(-1.6, 1.6) + tilt + grain * 0.16 + lumps * 0.35
                    - spalled * 4.5)
    eroded = np.maximum(fractal(shape, 6, low=6, slope=1.0) - 0.9, 0.0)
    mortar_height = -6.5 + grain * 0.45 + lumps * 0.7 - eroded * 7.0
    height = mix(mortar_height, brick_height, face) * 0.001

    tone = per_brick(0.0, 1.0)
    colour = tinted((0.155, 0.058, 0.038), np.ones(shape))
    colour = lerp3(colour, (0.225, 0.092, 0.052), (tone > 0.65) * 0.9)
    colour = lerp3(colour, (0.060, 0.036, 0.032), (tone < 0.18) * 0.85)
    colour *= (per_brick(0.72, 1.25) * (1.0 + grain * 0.09 + lumps * 0.13))[..., None]
    colour = lerp3(colour, (0.27, 0.13, 0.085), spalled * 0.6)
    mortar = tinted((0.135, 0.122, 0.105), 1.0 + grain * 0.12 + lumps * 0.12)
    colour = lerp3(mortar, colour, face)

    soot = smoothstep(-0.6, 1.8, fractal(shape, 7, low=1.5, slope=1.1,
                                         stretch=(0.45, 1.0)))
    salt = smoothstep(1.0, 2.6, fractal(shape, 8, low=2.5, slope=0.9))
    colour = lerp3(colour, (0.36, 0.345, 0.32), salt * 0.45)
    colour *= (1.0 - 0.62 * soot)[..., None]

    damp = smoothstep(-0.2, 1.4, fractal(shape, 9, low=1.5, slope=1.0,
                                         stretch=(0.5, 1.0)))
    colour *= (1.0 - 0.35 * damp)[..., None]
    roughness = mix(0.88, 0.5, damp) + grain * 0.03 + (1.0 - face) * 0.06
    return texture_set("Brick", (metres, metres), colour, roughness, 0.0, height,
                       (70, 66, 60))


def concrete_set():
    size, metres = 2048, 4.0
    shape = (size, size)
    pixel = metres / size
    axis = (np.arange(size) + 0.5) * pixel
    bend = fractal(shape, 20, low=8, slope=1.0) * 0.0012
    seam_x = np.abs((axis[None, :] + bend) % 2.0 - 1.0)
    seam_y = np.abs((axis[:, None] + bend) % 1.3333 - 0.66667)
    seam = np.maximum(np.exp(-(seam_x / 0.0035) ** 2), np.exp(-(seam_y / 0.0035) ** 2))
    hole = np.hypot((axis[None, :] % 1.0) - 0.5, (axis[:, None] % 1.3333) - 0.3)
    hole = 1.0 - smoothstep(0.012, 0.016, hole)

    panel_rng = np.random.default_rng(21)
    panels = panel_rng.uniform(0.86, 1.12, (3, 2))
    px = np.floor((axis[None, :] + 1.0) / 2.0).astype(int) % 2
    py = np.floor((axis[:, None] + 0.66667) / 1.3333).astype(int) % 3
    panel_tone = panels[py, px]

    broad = fractal(shape, 22, low=2, slope=1.1)
    grain = fractal(shape, 23, low=150, slope=0.1)
    mottled = fractal(shape, 24, low=16, slope=0.8)
    streaks = fractal(shape, 25, low=8, slope=0.7, stretch=(14.0 ** -1 * 1.0, 1.0))
    first, _, value = cells(shape, 150, 150, 26)
    pits = (value > 0.93) * (1.0 - smoothstep(0.06, 0.20, first))
    broken = smoothstep(1.35, 1.6, fractal(shape, 27, low=3, slope=1.0)
                        + seam * 0.45)
    cracks = crack_lines(shape, 28, 2, 1.1) * smoothstep(0.2, 0.9, broad)
    rubble = fractal(shape, 29, low=60, slope=0.6)

    height = (broad * 0.0006 + mottled * 0.00022 + grain * 0.00008 - pits * 0.0025
              - seam * 0.004 - hole * 0.012 - cracks * 0.003
              + broken * (-0.008 + rubble * 0.0014))
    colour = tinted((0.190, 0.184, 0.172), panel_tone,
                    1.0 + mottled * 0.07 + grain * 0.04 + broad * 0.10)
    colour = lerp3(colour, (0.225, 0.205, 0.175), broken * 0.7)
    dirt = smoothstep(-0.3, 2.2, streaks + broad * 0.5)
    colour = lerp3(colour, (0.030, 0.029, 0.025), dirt * 0.8)
    rust = smoothstep(1.6, 3.0, fractal(shape, 30, low=6, slope=0.7,
                                        stretch=(0.08, 1.0)))
    colour = lerp3(colour, (0.115, 0.052, 0.022), rust * 0.55)
    colour *= (1.0 - np.maximum(np.maximum(pits, cracks * 0.8), seam * 0.6) * 0.7
               )[..., None]
    colour *= (1.0 - hole * 0.85)[..., None]
    roughness = 0.80 - dirt * 0.36 + grain * 0.03 + mottled * 0.03 + broken * 0.1
    return texture_set("Concrete", (metres, metres), colour, roughness, 0.0, height,
                       (70, 66, 60))


def blob(rows, columns, centre, radii):
    """1 at centre, falling to 0 at radii; all in metres on the ground tile."""
    d = np.sqrt(((rows - centre[0]) / radii[0]) ** 2
                + ((columns - centre[1]) / radii[1]) ** 2)
    return np.exp(-d * d)


def ground_set():
    """Asphalt flooded up to a level: water lies wherever the surface, stones
    and all, is below it, so stones break through at the puddles' edges."""
    shape = GROUND_SIZE
    metres = (GROUND_TILE, 2.0 * (HALF + 0.1))
    along = ((np.arange(shape[0]) + 0.5) / shape[0] * metres[0])[:, None]
    across = ((np.arange(shape[1]) + 0.5) / shape[1] * metres[1])[None, :]
    centred = across - metres[1] / 2.0
    # Square texels are assumed by fractal(); this makes up for the stretch.
    ratio = (metres[1] / shape[1]) / (metres[0] / shape[0])
    stretch = (ratio, 1.0)

    first, second, value = cells(shape, 1300, 430, 40)
    small, _, small_value = cells(shape, 2600, 860, 41)
    stones = (1.0 - smoothstep(0.1, 0.75, first)) * (0.35 + 0.65 * value)
    chippings = (1.0 - smoothstep(0.1, 0.8, small)) * (0.3 + 0.7 * small_value)
    grain = fractal(shape, 42, low=200, slope=0.1, stretch=stretch)
    lumps = fractal(shape, 43, low=9, slope=0.9, stretch=stretch)
    broad = fractal(shape, 44, low=1.2, high=14, slope=1.4, stretch=stretch)

    # A trench dug up and filled again, sealed with tar along its edges.
    wander = lumps * 0.007
    patch_d = np.maximum(np.abs(centred + 0.85 + wander) - 0.42,
                         np.abs(along - 9.3 + wander) - 2.2)
    patch = 1.0 - smoothstep(-0.006, 0.006, patch_d)
    tar = np.exp(-((patch_d + lumps * 0.004) / 0.022) ** 2)

    cracks = (crack_lines(shape, 45, 2.0, 1.8)
              * smoothstep(-0.1, 0.7, fractal(shape, 46, low=1.5, slope=1.2,
                                              stretch=stretch)))
    c1, c2, _ = cells(shape, 60, 20, 47)
    alligator = (1.0 - smoothstep(0.0, 0.07, c2 - c1 + lumps * 0.02))
    alligator *= smoothstep(0.7, 1.3, fractal(shape, 48, low=1.6, slope=1.2,
                                              stretch=stretch))
    cracks = np.maximum(cracks, alligator) * (1.0 - patch)

    macro = broad * 0.0040 + lumps * 0.0011
    macro += 0.0045 * (centred / 1.9) ** 2
    for centre, radii, depth in [
            ((8.0, 2.35), (1.5, 0.75), 0.011),
            ((5.9, 1.25), (1.0, 0.55), 0.008),
            ((10.9, 2.9), (0.9, 0.5), 0.008),
            ((3.4, 2.7), (1.3, 0.55), 0.009),
            ((1.2, 1.5), (0.8, 0.7), 0.008)]:
        macro -= depth * blob(along, across, centre, radii)
    micro = stones * 0.0017 + chippings * 0.0005 + grain * 0.00006
    height = (macro + micro * (1.0 - patch * 0.45) - patch * 0.0015
              + tar * 0.0025 - cracks * 0.007)
    level = np.quantile(macro, 0.24) + 0.0008
    depth = level - height
    water = smoothstep(-0.0002, 0.0005, depth)
    film = smoothstep(-0.0045, 0.0002, level - macro - micro * 0.35)

    tone = 0.7 + 0.6 * value
    colour = tinted((0.060, 0.059, 0.060), tone, 1.0 + lumps * 0.10 + grain * 0.10)
    pale = (value > 0.90) * (1.0 - smoothstep(0.25, 0.55, first))
    colour = lerp3(colour, (0.17, 0.165, 0.155), pale * 0.7)
    colour = lerp3(colour, colour * 0.62, patch)
    colour = lerp3(colour, (0.012, 0.012, 0.013), np.clip(tar * 1.1, 0, 1) * 0.9)
    colour *= (1.0 - 0.75 * cracks)[..., None]
    silt = smoothstep(1.05, 1.9, np.abs(centred) + lumps * 0.10)
    colour = lerp3(colour, (0.050, 0.043, 0.034), silt * 0.65)
    rim = np.exp(-((depth + 0.0012) / 0.0011) ** 2)
    colour = lerp3(colour, (0.070, 0.062, 0.050), rim * 0.25)
    colour *= mix(1.0, 0.5, film)[..., None]
    colour = lerp3(colour, colour * 0.45 + np.array((0.004, 0.0038, 0.003)), water)
    gum_first, _, gum_value = cells(shape, 36, 12, 49)
    gum = (gum_value > 0.6) * (1.0 - smoothstep(0.035, 0.05, gum_first
                                                + lumps * 0.004))
    colour = lerp3(colour, (0.10, 0.098, 0.092), gum * 0.6 * (1.0 - water))

    drying = smoothstep(-1.0, 1.4, fractal(shape, 50, low=2.5, slope=0.9,
                                           stretch=stretch))
    roughness = mix(0.30, 0.52, drying) + grain * 0.03 + silt * 0.12
    roughness = mix(roughness, roughness * 0.55, film)
    roughness = mix(roughness, 0.20, tar * 0.7)
    roughness = mix(roughness, 0.03, water)

    ripple = fractal(shape, 51, low=10, high=60, slope=1.0, stretch=stretch) * 0.000022
    surface = mix(height, level + ripple, water)
    return texture_set("Ground", metres, colour, roughness, 0.0, surface,
                       (70, 66, 64), cavity=70.0)


def painted_metal_set():
    shape, metres = (1024, 1024), 1.4
    chips = fractal(shape, 60, low=5, slope=0.75)
    flakes = smoothstep(1.55, 1.68, chips)
    halo = smoothstep(1.1, 1.65, chips)
    streaks = fractal(shape, 61, low=10, slope=0.6, stretch=(0.06, 1.0))
    grain = fractal(shape, 62, low=90, slope=0.3)
    broad = fractal(shape, 63, low=2, slope=1.2)
    runs = smoothstep(1.2, 2.8, streaks)
    grime = smoothstep(-0.8, 2.2, broad + streaks * 0.6)
    scratch = fractal(shape, 64, low=40, slope=0.3, stretch=(1.0, 0.04))
    scratch = smoothstep(3.0, 3.6, scratch)
    colour = tinted((0.62, 0.62, 0.60), 1.0 + grain * 0.02 + broad * 0.05)
    colour = lerp3(colour, (0.085, 0.078, 0.066), grime * 0.62)
    colour = lerp3(colour, (0.17, 0.068, 0.026), np.maximum(runs * 0.6, halo * 0.45))
    rusty = tinted((0.085, 0.034, 0.016), 1.0 + grain * 0.3)
    colour = colour + (rusty - colour) * flakes[..., None]
    colour = lerp3(colour, (0.30, 0.30, 0.29), scratch * 0.6)
    roughness = 0.34 + grime * 0.24 + grain * 0.025 + flakes * 0.4 + runs * 0.1
    height = (grain * 0.00004 + broad * 0.0005
              + flakes * (-0.0005 + grain * 0.00025) + halo * 0.0002)
    return texture_set("PaintedMetal", (metres, metres), colour, roughness, 0.0,
                       height, (76, 82, 74))


def rusty_iron_set():
    shape, metres = (1024, 1024), 1.0
    broad = fractal(shape, 70, low=3, slope=0.9)
    grain = fractal(shape, 71, low=60, slope=0.4)
    rust = smoothstep(-0.1, 0.5, broad + grain * 0.15)
    deep = smoothstep(0.4, 1.8, fractal(shape, 72, low=8, slope=0.8))
    colour = tinted((0.026, 0.027, 0.028), 1.0 + grain * 0.1)
    orange = tinted((0.125, 0.049, 0.020), 1.0 + grain * 0.22)
    orange = lerp3(orange, (0.038, 0.017, 0.011), deep)
    colour = colour + (orange - colour) * rust[..., None]
    roughness = mix(0.36, 0.82, rust) + grain * 0.04
    height = rust * (0.0002 + grain * 0.00022 + deep * 0.0003)
    return texture_set("RustyIron", (metres, metres), colour, roughness, 0.0, height,
                       (74, 80, 72))


def wood_set():
    shape, metres = (512, 512), 0.8
    fibre = fractal(shape, 80, low=8, slope=0.6, stretch=(1.0, 0.05))
    broad = fractal(shape, 81, low=2, slope=1.0)
    grain = fractal(shape, 82, low=60, slope=0.2)
    colour = tinted((0.155, 0.112, 0.072), 1.0 + fibre * 0.22 + grain * 0.05)
    colour = lerp3(colour, (0.05, 0.043, 0.036), smoothstep(-0.8, 1.8, broad) * 0.7)
    roughness = 0.66 + fibre * 0.05 - smoothstep(0.0, 1.5, broad) * 0.2
    return texture_set("Wood", (metres, metres), colour, roughness, 0.0,
                       fibre * 0.0003 + grain * 0.00006, (70, 66, 60))


def crumple_normal():
    """Creased plastic, for the bin bags."""
    shape = (512, 512)
    creases = np.abs(fractal(shape, 90, low=3, high=40, slope=1.9))
    creases += 0.35 * np.abs(fractal(shape, 91, low=8, high=60, slope=1.7))
    dx, dy = slope_of(creases * 0.0055, (0.7 / 512, 0.7 / 512))
    normal = np.stack([-dx, -dy, np.ones(shape)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    return save_jpeg("Crumple_Normal", normal * 0.5 + 0.5, False, 82)


def window_atlas():
    """Six rooms seen through curtains and blinds: a 3 x 2 atlas of light."""
    rng = np.random.default_rng(100)
    size = 384
    cell = (size, size)
    v = ((np.arange(size) + 0.5) / size)[:, None] * np.ones((1, size))
    u = ((np.arange(size) + 0.5) / size)[None, :] * np.ones((size, 1))
    tones = [(1.0, 0.62, 0.30), (1.0, 0.74, 0.46), (0.62, 0.80, 1.0),
             (1.0, 0.55, 0.24), (0.86, 0.92, 0.80), (1.0, 0.68, 0.38)]
    atlas = np.zeros((size * 2, size * 3, 3))

    for index, tone in enumerate(tones):
        lamp = np.exp(-(((u - rng.uniform(0.25, 0.75)) / 0.42) ** 2
                        + ((v - rng.uniform(0.45, 0.8)) / 0.5) ** 2))
        light = 0.16 + 0.84 * lamp
        dirt = 1.0 - 0.22 * smoothstep(0.0, 2.0, fractal(cell, 110 + index, low=3))

        if index % 3 == 0:
            folds = fractal(cell, 120 + index, low=9, high=40, slope=0.6,
                            stretch=(0.03, 1.0))
            open_edge = np.abs(u - 0.52) - 0.10 - 0.05 * (1.0 - v)
            curtain = smoothstep(0.0, 0.01, open_edge)
            light = light * mix(1.0, 0.42 * (1.0 + 0.32 * folds), curtain)
        elif index % 3 == 1:
            slats = (v * 34.0) % 1.0
            drop = smoothstep(0.279, 0.281, v + 0.03 * (u - 0.5))
            blind = 0.24 + 0.55 * smoothstep(0.55, 0.95, slats)
            light = light * mix(1.0, blind, drop)
        else:
            nets = 1.0 + 0.2 * fractal(cell, 130 + index, low=12, high=50, slope=0.6,
                                       stretch=(0.04, 1.0))
            light = light * 0.6 * nets

        # Things standing on the sill, in silhouette.
        top = np.zeros(size)
        for _ in range(5):
            at, width = rng.uniform(0.08, 0.92), rng.uniform(0.02, 0.06)
            inside = np.abs(np.arange(size) / size - at) < width
            top = np.where(inside, np.maximum(top, rng.uniform(0.06, 0.24)), top)
        light = light * mix(1.0, 0.07, (v < top[None, :]) * 1.0)
        x, y = index % 3 * size, index // 3 * size
        atlas[y:y + size, x:x + size] = tinted(tone, light * dirt)

    return save_jpeg("Window_Emissive", srgb(atlas), True, 84)


def poster_atlas():
    """Layers of torn posters: flat shapes and stripes, no words."""
    rng = np.random.default_rng(140)
    size = 768
    shape = (size, size)
    axis = (np.arange(size) + 0.5) / size
    v, u = axis[:, None] * np.ones((1, size)), axis[None, :] * np.ones((size, 1))
    tear = fractal(shape, 141, low=4, slope=1.0)
    colour = tinted((0.20, 0.19, 0.165), 1.0 + 0.06 * tear)
    inks = [(0.32, 0.035, 0.03), (0.03, 0.09, 0.19), (0.36, 0.25, 0.05),
            (0.03, 0.03, 0.03), (0.30, 0.28, 0.24), (0.05, 0.16, 0.12)]

    for layer in range(9):
        cu, cv = rng.uniform(0.1, 0.9, 2)
        wu, wv = rng.uniform(0.15, 0.28), rng.uniform(0.2, 0.36)
        inside = np.maximum(np.abs(u - cu) - wu, np.abs(v - cv) - wv)
        torn = 0.05 * np.maximum(fractal(shape, 150 + layer, low=4, slope=1.0), 0.0)
        sheet = inside + torn < 0.0
        rim = (inside + torn < 0.0) & (inside + torn > -0.006) & (torn > 0.01)
        ground, ink = inks[rng.integers(6)], inks[rng.integers(6)]
        kind = rng.integers(3)
        if kind == 0:
            drawn = np.hypot(u - cu, v - cv) < wu * 0.6
        elif kind == 1:
            drawn = ((u + v) * 14.0) % 1.0 < 0.5
        else:
            drawn = np.abs(v - cv) < wv * 0.25
        art = np.where(drawn[..., None], ink, ground)
        colour = np.where(sheet[..., None], art, colour)
        colour = np.where(rim[..., None], (0.42, 0.40, 0.36), colour)

    grime = smoothstep(-0.8, 2.0, fractal(shape, 142, low=3, slope=0.9,
                                          stretch=(0.3, 1.0)))
    colour *= (1.0 - 0.6 * grime)[..., None]
    return save_jpeg("Poster_Albedo", srgb(colour), True, 80)


# --- Neon shapes --------------------------------------------------------------


def ring(radius, count=64, squash=1.0, phase=0.0):
    return [(radius * math.sin(phase + 2 * math.pi * i / count),
             radius * squash * math.cos(phase + 2 * math.pi * i / count))
            for i in range(count)]


def polygon(sides, radius, phase=0.0):
    return ring(radius, sides, phase=phase)


def curve(function, start, end, count=60):
    return [function(start + (end - start) * i / (count - 1)) for i in range(count)]


def neon_shapes():
    """Per sign, its tubes as (points, closed) in a frame 1 wide and up to 1.3
    tall. Large plain shapes for the bass, finer ones for the treble."""
    star = [(0.44 * (1.0 if i % 2 == 0 else 0.42) * math.sin(math.pi * i / 5),
             0.46 * (1.0 if i % 2 == 0 else 0.42) * math.cos(math.pi * i / 5))
            for i in range(10)]
    cross = [(-0.14, 0.42), (0.14, 0.42), (0.14, 0.14), (0.42, 0.14), (0.42, -0.14),
             (0.14, -0.14), (0.14, -0.42), (-0.14, -0.42), (-0.14, -0.14),
             (-0.42, -0.14), (-0.42, 0.14), (-0.14, 0.14)]

    def wave(offset):
        return curve(lambda t: (t, offset + 0.11 * math.sin(t * 13.0)), -0.42, 0.42)

    def zigzag(offset):
        return [(-0.42 + 0.14 * i, offset + (0.10 if i % 2 else -0.10))
                for i in range(7)]

    def flower(t):
        r = 0.30 + 0.13 * math.cos(6 * t)
        return r * math.sin(t), r * math.cos(t)

    return [
        [(ring(0.43), True), (ring(0.29), True)],
        [([(x, y - 0.13) for x, y in polygon(3, r)], True) for r in (0.52, 0.29)],
        [([(0.16, 0.60), (-0.26, 0.02), (0.02, 0.02), (-0.16, -0.60), (0.30, 0.10),
           (0.04, 0.10)], True)],
        [(polygon(6, 0.46), True), (polygon(6, 0.30), True)],
        [(polygon(4, 0.60), True), (polygon(4, 0.42), True), (polygon(4, 0.24), True)],
        [(wave(0.30), False), (wave(0.0), False), (wave(-0.30), False)],
        [(curve(lambda t: (0.075 * t * math.sin(t * 3.2), 0.075 * t * math.cos(t * 3.2)),
                0.7, 5.8, 110), False)],
        [(star, True)],
        [(curve(lambda t: (0.42 * math.sin(t), 0.44 * math.cos(t)), 0.5, 5.8)
          + curve(lambda t: (0.13 + 0.33 * math.sin(t), 0.35 * math.cos(t)),
                  5.55, 0.75), True)],
        [([(-0.38, 0.12 + o), (0.0, -0.20 + o), (0.38, 0.12 + o)], False)
         for o in (0.36, 0.12, -0.12, -0.36)],
        [(curve(lambda t: (0.44 * math.sin(t), 0.30 * math.sin(2 * t)),
                0.05, 2 * math.pi - 0.05, 90), False), (ring(0.09, 24), True)],
        [(cross, True), (ring(0.09, 24), True)],
        [(curve(lambda t, r=r: (r * math.sin(t), -0.30 + r * math.cos(t)), -1.35, 1.35),
          False) for r in (0.44, 0.33, 0.22, 0.11)],
        [(curve(flower, 0.0, 2 * math.pi * 0.995, 120), True), (ring(0.10, 24), True)],
        [(zigzag(o), False) for o in (0.36, 0.12, -0.12, -0.36)],
        [([(-0.40 + 0.16 * i, -h), (-0.40 + 0.16 * i, h)], False)
         for i, h in enumerate((0.20, 0.42, 0.30, 0.52, 0.34, 0.16))],
    ]


def round_corners(points, closed, radius=0.035):
    """Replaces the sharp corners of a line with short arcs, as a glass bender
    has to."""
    count = len(points)
    out = []
    for i, point in enumerate(points):
        p = Vector(point)
        if not closed and i in (0, count - 1):
            out.append(p)
            continue
        a, b = Vector(points[i - 1]) - p, Vector(points[(i + 1) % count]) - p
        if a.length < 1e-6 or b.length < 1e-6:
            continue
        turn = math.pi - a.angle(b)
        if turn < 0.35:
            out.append(p)
            continue
        cut = min(radius * math.tan(turn / 2), a.length * 0.45, b.length * 0.45)
        start, end = p + a.normalized() * cut, p + b.normalized() * cut
        for k in range(7):
            t = k / 6
            out.append(start * (1 - t) ** 2 + p * 2 * t * (1 - t) + end * t * t)
    return out


def neon_colour(index):
    """Amber through red, pink and violet to blue, cyan and mint."""
    stops = [(1.0, 0.30, 0.03), (1.0, 0.11, 0.02), (1.0, 0.025, 0.03),
             (1.0, 0.03, 0.16), (1.0, 0.05, 0.50), (0.62, 0.06, 1.0),
             (0.13, 0.12, 1.0), (0.03, 0.36, 1.0), (0.02, 0.78, 1.0),
             (0.06, 1.0, 0.62)]
    at = index / (SIGN_COUNT - 1) * (len(stops) - 1)
    k = min(int(at), len(stops) - 2)
    return tuple(mix(a, b, at - k) for a, b in zip(stops[k], stops[k + 1]))


def sign_size(index):
    """Width of the unit frame, and the panel's height in units of it."""
    return mix(0.78, 1.0, index / (SIGN_COUNT - 1)), 1.32


def glow_atlas(shapes):
    """The light each sign's tubes throw on its own panel, one cell a sign."""
    size = 256
    atlas = np.zeros((size * 4, size * 4, 3))
    for index, tubes in enumerate(shapes):
        width, tall = sign_size(index)
        y = ((np.arange(size) + 0.5) / size - 0.5)[:, None] * width * tall
        x = ((np.arange(size) + 0.5) / size - 0.5)[None, :] * width
        glow = np.zeros((size, size))
        for points, closed in tubes:
            line = round_corners(points, closed)
            if closed:
                line.append(line[0])
            for a, b in zip(line, line[1:]):
                steps = max(1, int((b - a).length * width / 0.012))
                for k in range(steps):
                    p = a.lerp(b, (k + 0.5) / steps) * width
                    d2 = (x - p.x) ** 2 + (y - p.y) ** 2 + 0.045 ** 2
                    glow += (b - a).length * width / steps / d2 ** 1.5
        glow = glow * 0.045 ** 2 / 2.0
        col, row = index % 4 * size, index // 4 * size
        atlas[row:row + size, col:col + size] = np.clip(glow, 0, 1)[..., None]
    return save_jpeg("NeonGlow_Emissive", srgb(atlas), True, 86)


# --- Materials ----------------------------------------------------------------


def output_group():
    """The group the glTF exporter reads occlusion from."""
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


def material(name, colour=(0.8, 0.8, 0.8), roughness=0.5, metallic=0.0, maps=None,
             albedo=None, normal=None, emission=None, emission_map=None, nits=0.0,
             inputs=None, vertex_colour=True, double_sided=False):
    """Metallic-roughness material whose base colour is multiplied by the
    mesh's vertex colour, which carries tints, grime and occlusion."""
    made = bpy.data.materials.new(name)
    made.use_backface_culling = not double_sided
    if made.node_tree is None:
        made.use_nodes = True
    nodes, links = made.node_tree.nodes, made.node_tree.links
    shader = nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic
    for key, value in (inputs or {}).items():
        shader.inputs[key].default_value = value

    def picture(image):
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        return node.outputs["Color"]

    if maps is not None:
        albedo, normal = maps["albedo"], maps["normal"]
        split = nodes.new("ShaderNodeSeparateColor")
        links.new(picture(maps["orm"]), split.inputs["Color"])
        group = nodes.new("ShaderNodeGroup")
        group.node_tree = output_group()
        links.new(split.outputs["Red"], group.inputs["Occlusion"])
        links.new(split.outputs["Green"], shader.inputs["Roughness"])
        links.new(split.outputs["Blue"], shader.inputs["Metallic"])
    if normal is not None:
        bump = nodes.new("ShaderNodeNormalMap")
        links.new(picture(normal), bump.inputs["Color"])
        links.new(bump.outputs["Normal"], shader.inputs["Normal"])
    if vertex_colour:
        product = nodes.new("ShaderNodeMix")
        product.data_type, product.blend_type = "RGBA", "MULTIPLY"
        product.inputs["Factor"].default_value = 1.0
        a, b = [s for s in product.inputs if s.type == "RGBA"]
        a.default_value = (*colour, 1.0)
        if albedo is not None:
            links.new(picture(albedo), a)
        attribute = nodes.new("ShaderNodeVertexColor")
        attribute.layer_name = "Col"
        links.new(attribute.outputs["Color"], b)
        result = next(s for s in product.outputs if s.type == "RGBA")
        links.new(result, shader.inputs["Base Color"])
    elif albedo is not None:
        links.new(picture(albedo), shader.inputs["Base Color"])

    if nits > 0.0:
        shader.inputs["Emission Strength"].default_value = nits
        tint = (*(emission or (1.0, 1.0, 1.0)), 1.0)
        shader.inputs["Emission Color"].default_value = tint
        if emission_map is not None and emission is None:
            links.new(picture(emission_map), shader.inputs["Emission Color"])
        elif emission_map is not None:
            product = nodes.new("ShaderNodeMix")
            product.data_type, product.blend_type = "RGBA", "MULTIPLY"
            product.inputs["Factor"].default_value = 1.0
            a, b = [s for s in product.inputs if s.type == "RGBA"]
            links.new(picture(emission_map), a)
            b.default_value = tint
            result = next(s for s in product.outputs if s.type == "RGBA")
            links.new(result, shader.inputs["Emission Color"])
    return made


class Palette:
    def __init__(self, shapes):
        self.tiles = {}
        self.brick = self.textured("Brick", brick_set())
        self.concrete = self.textured("Concrete", concrete_set())
        self.ground = self.textured("Ground", ground_set())
        self.paint = self.textured("PaintedMetal", painted_metal_set())
        self.iron = self.textured("RustyIron", rusty_iron_set())
        self.wood = self.textured("Wood", wood_set())
        self.rubber = material("Rubber", (0.022, 0.022, 0.023), 0.5)
        self.plastic = material("Plastic", (1.0, 1.0, 1.0), 0.42)
        self.steel = material("Steel", (0.50, 0.50, 0.49), 0.38, 1.0)
        self.bag = material("BinBag", (0.012, 0.012, 0.013), 0.24,
                            normal=crumple_normal())
        self.tiles["BinBag"] = 0.7
        self.paper = material("Paper", (1.0, 1.0, 1.0), 0.55, double_sided=True)
        self.poster = material("Poster", roughness=0.62, albedo=poster_atlas(),
                               double_sided=True)
        self.dark_glass = material("DarkGlass", (0.010, 0.012, 0.014), 0.07)
        self.bottle = material("BottleGlass", (0.012, 0.05, 0.022), 0.06)
        self.void = material("Void", (0.002, 0.002, 0.002), 0.9)
        rooms = window_atlas()
        self.windows = [material(f"Window_{i}", (0.012, 0.012, 0.014), 0.08,
                                 emission_map=rooms, nits=1.5, vertex_colour=False)
                        for i in range(6)]
        self.neon = [material(f"Neon_{i:02d}", (0.55, 0.55, 0.55), 0.12,
                              emission=neon_colour(i), nits=NEON_NITS,
                              vertex_colour=False) for i in range(SIGN_COUNT)]
        halo = glow_atlas(shapes)
        self.glow = [material(f"NeonGlow_{i:02d}", (0.018, 0.018, 0.020), 0.38,
                              emission=neon_colour(i), emission_map=halo,
                              nits=GLOW_NITS, vertex_colour=False)
                     for i in range(SIGN_COUNT) if i not in OPEN_SIGNS]
        self.glow = {made.name: made for made in self.glow}
        self.lamp = material("StreetLamp", (0.8, 0.8, 0.8), 0.3,
                             emission=(1.0, 0.76, 0.48), nits=60.0, vertex_colour=False)

    def textured(self, name, maps):
        self.tiles[name] = maps["tile"]
        return material(name, maps=maps)


# --- Meshes -------------------------------------------------------------------


class Builder:
    """Collects primitives, in world axes, into one mesh object."""

    def __init__(self):
        self.vertices, self.faces, self.uvs = [], [], []
        self.tints, self.materials, self.slots = [], [], []
        # Vertex normals that override the ones worked out from the faces.
        self.normals = {}

    def add(self, vertices, faces, mat, tint=1.0, uvs=None, matrix=None, tiles=None):
        """uvs: one (u, v) per face corner, per face; else box mapped at the
        material's own scale, shifted at random so that repeats don't show. An
        untextured material gets none, so that vertices can be shared."""
        if uvs is None and mat.name not in TILES:
            uvs = [[(0.0, 0.0)] * len(face) for face in faces]
        base = len(self.vertices)
        points = [Vector(v) for v in vertices]
        if matrix is not None:
            points = [matrix @ p for p in points]
        self.vertices.extend(points)
        if mat not in self.materials:
            self.materials.append(mat)
        slot = self.materials.index(mat)
        tint = (tint,) * 3 if isinstance(tint, (int, float)) else tint
        self.tints.extend([tint] * len(points))
        scale = 1.0 / (tiles or {}).get(mat.name, TILES.get(mat.name, 1.0))
        shift = (RNG.random(), RNG.random()) if tiles is None else (0.0, 0.0)

        for index, face in enumerate(faces):
            self.faces.append([base + i for i in face])
            self.slots.append(slot)
            if uvs is not None:
                self.uvs.extend(uvs[index])
                continue
            corners = [points[i] for i in face]
            normal = (corners[1] - corners[0]).cross(corners[2] - corners[0])
            axis = max(range(3), key=lambda k: abs(normal[k]))
            u, v = ((1, 2), (0, 2), (0, 1))[axis]
            self.uvs.extend((p[u] * scale + shift[0], p[v] * scale + shift[1])
                            for p in corners)

    def shape(self, bm, mat, tint=1.0, matrix=None, weighted=False):
        """weighted: each vertex takes its normal and its texture mapping from
        the largest face it touches, so that a bevel is shaded round and costs
        no more vertices than the box."""
        bm.verts.index_update()
        points = [v.co.copy() for v in bm.verts]
        faces = [[v.index for v in f.verts] for f in bm.faces]
        uvs = None
        if weighted:
            matrix = matrix or Matrix()
            turn = matrix.to_3x3()
            bm.normal_update()
            scale = 1.0 / TILES.get(mat.name, 1.0)
            shift = (RNG.random(), RNG.random())
            mapped = []
            for v in bm.verts:
                normal = max(v.link_faces, key=lambda f: f.calc_area()).normal
                self.normals[len(self.vertices) + v.index] = (turn @ normal).normalized()
                axis = max(range(3), key=lambda k: abs(normal[k]))
                a, b = ((1, 2), (0, 2), (0, 1))[axis]
                mapped.append((v.co[a] * scale + shift[0], v.co[b] * scale + shift[1])
                              if mat.name in TILES else (0.0, 0.0))
            uvs = [[mapped[i] for i in face] for face in faces]
        self.add(points, faces, mat, tint, uvs=uvs, matrix=matrix)
        bm.free()

    def box(self, centre, size, mat, tint=1.0, bevel=0.004, turn=None, warp=None):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector(v.co[k] * size[k] for k in range(3))
        bevel = min(bevel, min(size) * 0.3)
        if bevel > 0.0:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel, segments=1,
                            affect="EDGES")
        if warp is not None:
            for v in bm.verts:
                v.co = warp(v.co)
        matrix = Matrix.Translation(centre)
        if turn is not None:
            matrix = matrix @ turn.to_4x4()
        self.shape(bm, mat, tint, matrix, weighted=bevel > 0.0)

    def chipped(self, centre, size, mat, tint=1.0, step=0.06, depth=0.022, seed=0,
                turn=None):
        """A stone block whose edges are worn and broken away."""
        longest = max(range(3), key=lambda k: size[k])
        counts = [max(1, min(90, int(size[k] / (step if k == longest else 0.2))))
                  for k in range(3)]
        lines = [[-size[k] / 2 + size[k] * i / counts[k] for i in range(counts[k] + 1)]
                 for k in range(3)]
        for line, extent in zip(lines, size):
            inset = min(0.012, extent * 0.2)
            line[1:1] = [line[0] + inset]
            line[-1:-1] = [line[-1] - inset]
        index, points, faces = {}, [], []

        def corner(p):
            key = tuple(round(c, 5) for c in p)
            if key not in index:
                index[key] = len(points)
                points.append(Vector(p))
            return index[key]

        for axis in range(3):
            a, b = (axis + 1) % 3, (axis + 2) % 3
            for sign in (-1, 1):
                for i in range(len(lines[a]) - 1):
                    for j in range(len(lines[b]) - 1):
                        quad = []
                        for da, db in ((0, 0), (1, 0), (1, 1), (0, 1)):
                            p = [0.0] * 3
                            p[axis] = sign * size[axis] / 2
                            p[a], p[b] = lines[a][i + da], lines[b][j + db]
                            quad.append(corner(p))
                        faces.append(quad if sign > 0 else quad[::-1])
        for p in points:
            near = [size[k] / 2 - abs(p[k]) < 1e-4 for k in range(3)]
            if sum(near) < 2:
                continue
            where = Vector(centre) + p
            wear = 0.003 + max(0.0, mnoise.noise(where * 7.0 + Vector((seed, 0, 0))) * 1.5
                               + mnoise.noise(where * 19.0) * 0.6 - 0.12) * depth * 2.0
            for k in range(3):
                if near[k]:
                    p[k] -= math.copysign(min(wear, size[k] * 0.3), p[k])
        matrix = Matrix.Translation(centre)
        if turn is not None:
            matrix = matrix @ turn.to_4x4()
        self.add(points, faces, mat, tint, matrix=matrix)

    def tube(self, points, radius, mat, tint=1.0, sides=10, closed=False, caps=True):
        points = [Vector(p) for p in points]
        count = len(points)
        tangents = []
        for i in range(count):
            a = points[i - 1] if closed or i > 0 else points[i]
            b = points[(i + 1) % count] if closed or i < count - 1 else points[i]
            tangents.append((b - a).normalized())
        side = tangents[0].orthogonal().normalized()
        frames = []
        for i, t in enumerate(tangents):
            if i > 0:
                side = tangents[i - 1].rotation_difference(t) @ side
                side = (side - t * side.dot(t)).normalized()
            frames.append((side.copy(), t.cross(side)))
        twist = 0.0
        if closed:
            last = tangents[-1].rotation_difference(tangents[0]) @ side
            twist = math.atan2(last.dot(frames[0][1]), last.dot(frames[0][0]))
        vertices, faces, uvs = [], [], []
        scale = 1.0 / TILES.get(mat.name, 1.0) if mat.name in TILES else 0.0
        shift = (RNG.random(), RNG.random()) if scale else (0.0, 0.0)
        lengths = [0.0]
        for i in range(count):
            lengths.append(lengths[-1] + (points[(i + 1) % count] - points[i]).length)
        girth = 2 * math.pi * radius * scale / sides
        for i, (p, (a, b)) in enumerate(zip(points, frames)):
            for k in range(sides):
                angle = 2 * math.pi * k / sides - twist * i / count
                vertices.append(p + (a * math.cos(angle) + b * math.sin(angle)) * radius)
        for i in range(count if closed else count - 1):
            j = (i + 1) % count
            for k in range(sides):
                m = (k + 1) % sides
                faces.append((i * sides + k, i * sides + m, j * sides + m, j * sides + k))
                uvs.append([(shift[0] + across * girth, shift[1] + lengths[along] * scale)
                            for across, along in ((k, i), (k + 1, i), (k + 1, i + 1), (k, i + 1))])
        if caps and not closed:
            faces.append(tuple(range(sides))[::-1])
            faces.append(tuple(range((count - 1) * sides, count * sides)))
            uvs.extend([[shift] * sides] * 2)
        self.add(vertices, faces, mat, tint, uvs=uvs)

    def lathe(self, profile, mat, tint=1.0, matrix=None, sides=24):
        """profile: (radius, z) from bottom to top."""
        vertices, faces = [], []
        for radius, z in profile:
            for k in range(sides):
                a = 2 * math.pi * k / sides
                vertices.append((radius * math.cos(a), radius * math.sin(a), z))
        for i in range(len(profile) - 1):
            for k in range(sides):
                m = (k + 1) % sides
                faces.append((i * sides + k, i * sides + m,
                              (i + 1) * sides + m, (i + 1) * sides + k))
        self.add(vertices, faces, mat, tint, matrix=matrix)

    def quad(self, corners, mat, tint=1.0, uv=None):
        self.add(corners, [(0, 1, 2, 3)], mat, tint, uvs=[uv] if uv else None)

    def finish(self, name, origin=(0.0, 0.0, 0.0), angle=40.0):
        origin = Vector(origin)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([v - origin for v in self.vertices], [], self.faces)
        for mat in self.materials:
            mesh.materials.append(mat)
        mesh.polygons.foreach_set("material_index", self.slots)
        mesh.polygons.foreach_set("use_smooth", [True] * len(self.faces))
        layer = mesh.uv_layers.new(name="UVMap")
        layer.data.foreach_set("uv", np.asarray(self.uvs, dtype=np.float32).ravel())
        mesh.set_sharp_from_angle(angle=math.radians(angle))
        colours = mesh.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
        rgba = np.ones((len(self.vertices), 4), dtype=np.float32)
        rgba[:, :3] = np.asarray(self.tints, dtype=np.float32)
        colours.data.foreach_set("color", rgba.ravel())
        mesh.color_attributes.active_color = colours
        if self.normals:
            corners = [n.vector.copy() for n in mesh.corner_normals]
            for loop in mesh.loops:
                corners[loop.index] = self.normals.get(loop.vertex_index, corners[loop.index])
            mesh.normals_split_custom_set(corners)
        obj = bpy.data.objects.new(name, mesh)
        obj.location = origin
        bpy.context.scene.collection.objects.link(obj)
        return obj


TILES = {}


def rounded_path(points, radius):
    """A pipe's run in space, with its corners turned into elbows."""
    out = [Vector(points[0])]
    for a, p, b in zip(points, points[1:], points[2:]):
        a, p, b = Vector(a), Vector(p), Vector(b)
        start = p + (a - p).normalized() * radius
        end = p + (b - p).normalized() * radius
        for k in range(7):
            t = k / 6
            out.append(start * (1 - t) ** 2 + p * 2 * t * (1 - t) + end * t * t)
    out.append(Vector(points[-1]))
    return out


def hanging(a, b, sag, count=24):
    a, b = Vector(a), Vector(b)
    return [a.lerp(b, i / count) - Vector((0, 0, sag * 4 * (i / count) * (1 - i / count)))
            for i in range(count + 1)]


# --- The alley ----------------------------------------------------------------


def lines_between(start, end, step, extra):
    """Grid lines about step apart that also pass through every extra."""
    fixed = sorted({round(v, 4) for v in [start, end, *extra] if start <= v <= end})
    out = []
    for a, b in zip(fixed, fixed[1:]):
        count = max(1, round((b - a) / step))
        out.extend(a + (b - a) * i / count for i in range(count))
    return out + [fixed[-1]]


def build_wall(name, mat, place, along, height, openings):
    """A wall gridded finely enough to carry occlusion, with recessed openings.
    place(s, z, depth) gives the world point s metres along and depth behind the
    face; openings are (s0, s1, z0, z1, depth)."""
    out = Builder()
    ss = lines_between(along[0], along[1], 0.22, [v for o in openings for v in o[:2]])
    zs = lines_between(0.0, height, 0.22, [v for o in openings for v in o[2:4]])
    flip = (place(1, 0, 0) - place(0, 0, 0)).cross(Vector((0, 0, 1))).dot(
        place(0, 0, 0) - place(0, 0, 1)) < 0
    points = [place(s, z, 0.0) for z in zs for s in ss]
    faces = []
    for j in range(len(zs) - 1):
        for i in range(len(ss) - 1):
            s, z = (ss[i] + ss[i + 1]) / 2, (zs[j] + zs[j + 1]) / 2
            if any(o[0] < s < o[1] and o[2] < z < o[3] for o in openings):
                continue
            a = j * len(ss) + i
            quad = (a, a + 1, a + 1 + len(ss), a + len(ss))
            faces.append(quad[::-1] if flip else quad)
    used = sorted({i for f in faces for i in f})
    remap = {old: new for new, old in enumerate(used)}
    out.add([points[i] for i in used], [[remap[i] for i in f] for f in faces], mat,
            tiles={mat.name: TILES[mat.name]})
    for s0, s1, z0, z1, depth in openings:
        for (sa, za), (sb, zb) in (((s0, z0), (s1, z0)), ((s1, z0), (s1, z1)),
                                   ((s1, z1), (s0, z1)), ((s0, z1), (s0, z0))):
            quad = [place(sa, za, 0), place(sb, zb, 0), place(sb, zb, depth),
                    place(sa, za, depth)]
            out.quad(quad[::-1] if flip else quad, mat, 0.8)
    return out.finish(name)


def side_place(side, offset=0.0):
    x = side * (HALF + offset)
    return lambda s, z, depth: Vector((x + side * depth, s, z))


def end_place(y, facing):
    return lambda s, z, depth: Vector((s, y + facing * depth, z))


def build_window(out, m, place, s, z, width, height, depth, pane, cell=None,
                 frame_tint=(0.16, 0.17, 0.17), mullions=(1, 1)):
    """Frame, glass and sill in an opening whose centre is (s, z)."""
    s0, s1, z0, z1 = s - width / 2, s + width / 2, z - height / 2, z + height / 2

    def bar(sa, sb, za, zb, front, back):
        a, b = place(sa, za, front), place(sb, zb, back)
        out.box((a + b) / 2, [abs(c) for c in (b - a)], m.paint, frame_tint, 0.004)

    inset = depth - 0.07
    for sa, sb, za, zb in ((s0, s0 + 0.06, z0, z1), (s1 - 0.06, s1, z0, z1),
                           (s0, s1, z0, z0 + 0.06), (s0, s1, z1 - 0.06, z1)):
        bar(sa, sb, za, zb, inset, depth)
    for i in range(mullions[0]):
        at = s0 + width * (i + 1) / (mullions[0] + 1)
        bar(at - 0.018, at + 0.018, z0, z1, inset + 0.015, depth)
    for i in range(mullions[1]):
        at = z0 + height * (i + 1) / (mullions[1] + 1)
        bar(s0, s1, at - 0.018, at + 0.018, inset + 0.018, depth)

    corners = [(s0, z0), (s1, z0), (s1, z1), (s0, z1)]
    quad = [place(a, b, depth - 0.02) for a, b in corners]
    uv = [(0, 0), (1, 0), (1, 1), (0, 1)]
    if cell is not None:
        uv = [((cell % 3 + 0.02 + 0.96 * a) / 3, (cell // 3 + 0.02 + 0.96 * b) / 2)
              for a, b in uv]
    normal = (quad[1] - quad[0]).cross(quad[2] - quad[0])
    if normal.dot(place(s, z, 0) - place(s, z, 1)) < 0:
        quad, uv = quad[::-1], uv[::-1]
    out.quad(quad, pane, uv=uv)

    for (low, high, extra, thick) in ((z0 - 0.09, z0, 0.09, 0.07), (z1, z1 + 0.16, 0.12, 0.02)):
        a = place(s0 - extra, low, -thick)
        b = place(s1 + extra, high, 0.06 if thick > 0.05 else 0.04)
        out.chipped((a + b) / 2, [abs(c) for c in (b - a)], m.concrete, 0.95, seed=s)


def build_ground(m):
    out = Builder()
    width = HALF + 0.1
    xs = lines_between(-width, width, 0.14, [])
    ys = lines_between(NEAR_Y, FAR_Y, 0.14, [NEAR_Y + GROUND_TILE, NEAR_Y + 2 * GROUND_TILE])

    def uv(x, y):
        # The tile is mirrored each time it repeats, so that it never seams.
        v = (y - NEAR_Y) / GROUND_TILE
        v = abs((v + 1.0) % 2.0 - 1.0)
        return (x + width) / (2 * width), v

    points = [(x, y, 0.0) for y in ys for x in xs]
    faces, uvs = [], []
    for j in range(len(ys) - 1):
        for i in range(len(xs) - 1):
            a = j * len(xs) + i
            face = (a, a + 1, a + 1 + len(xs), a + len(xs))
            faces.append(face)
            uvs.append([uv(points[k][0], points[k][1]) for k in face])
    out.add(points, faces, m.ground, uvs=uvs)
    return out.finish("Ground")


def build_drain(m):
    out = Builder()
    x, y, half = 0.42, 1.25, 0.24
    out.quad([(x - half, y - half, 0.002), (x + half, y - half, 0.002),
              (x + half, y + half, 0.002), (x - half, y + half, 0.002)], m.void)
    for dx, dy, sx, sy in ((-1, 0, 0.05, 2 * half + 0.05), (1, 0, 0.05, 2 * half + 0.05),
                           (0, -1, 2 * half - 0.05, 0.05), (0, 1, 2 * half - 0.05, 0.05)):
        out.box((x + dx * half, y + dy * half, 0.004), (sx, sy, 0.026), m.iron, 1.3, 0.004)
    for i in range(9):
        at = x - half + 0.053 + i * 0.0467
        out.box((at, y, 0.004), (0.02, 2 * half - 0.05, 0.016), m.iron, 1.3, 0.003)
    out.box((x, y, 0.003), (2 * half - 0.05, 0.03, 0.016), m.iron, 1.3, 0.003)
    # An access cover further down.
    cover = Matrix.Translation((-0.55, 7.4, 0.0))
    out.lathe([(0.36, 0.0), (0.355, 0.010), (0.325, 0.011), (0.322, 0.005),
               (0.315, 0.005), (0.312, 0.011), (0.0, 0.012)], m.iron, 1.2, cover, 48)
    for i in range(-4, 5):
        for j in range(-4, 5):
            if math.hypot(i, j) < 4.1:
                out.box((-0.55 + i * 0.065, 7.4 + j * 0.065, 0.013),
                        (0.036, 0.036, 0.010), m.iron, 1.3, 0.003)
    out.finish("DrainCovers")


def build_shell(m):
    """Walls, windows, plinths, the shutter and the doors."""
    trim = Builder()
    windows = []

    def section(name, side, mat, y0, y1, height, offset, holes):
        place = side_place(side, offset)
        openings = [(s - w / 2, s + w / 2, z - h / 2, z + h / 2, 0.20)
                    for s, z, w, h, _ in holes]
        build_wall(name, mat, place, (y0, y1), height, openings)
        for s, z, w, h, lit in holes:
            pane = m.dark_glass if lit is None else m.windows[lit]
            if lit is not None:
                windows.append(lit)
            if lit != "skip":
                build_window(trim, m, place, s, z, w, h, 0.20, pane, lit)

    shutter = (5.4, 1.22, 2.7, 2.44)
    section("WallLeftBrick", -1, m.brick, NEAR_Y, 9.0, 8.4, 0.0,
            [(1.6, 5.7, 0.95, 1.35, 0), (4.0, 5.7, 0.95, 1.35, None),
             (6.4, 5.7, 0.95, 1.35, None), (-2.5, 5.7, 0.95, 1.35, None)])
    section("WallLeftConcrete", -1, m.concrete, 9.0, FAR_Y, 9.4, 0.06,
            [(11.0, 3.0, 1.0, 1.2, None), (13.6, 6.2, 1.1, 1.3, 2),
             (17.0, 6.2, 1.1, 1.3, None), (20.4, 6.2, 1.1, 1.3, None)])
    section("WallRightConcrete", 1, m.concrete, NEAR_Y, 3.6, 9.0, 0.0,
            [(0.2, 6.0, 1.2, 1.1, None), (-3.4, 3.2, 1.2, 1.1, None)])
    section("WallRightBrick", 1, m.brick, 3.6, 15.5, 8.0, 0.07,
            [(5.6, 5.6, 0.95, 1.35, 1), (8.4, 5.6, 0.95, 1.35, None),
             (11.4, 5.6, 0.95, 1.35, 3), (13.6, 2.9, 0.95, 1.35, None)])
    section("WallRightFar", 1, m.concrete, 15.5, FAR_Y, 9.8, -0.05,
            [(17.6, 6.6, 1.1, 1.3, None), (21.0, 6.6, 1.1, 1.3, None)])

    far = end_place(FAR_Y, 1)
    build_wall("WallFar", m.brick, far, (-2.2, 2.2), 7.2,
               [(-1.45, -0.55, 3.7, 5.0, 0.2), (0.55, 1.45, 3.7, 5.0, 0.2)])
    build_window(trim, m, far, -1.0, 4.35, 0.9, 1.3, 0.2, m.windows[4], 4)
    build_window(trim, m, far, 1.0, 4.35, 0.9, 1.3, 0.2, m.windows[5], 5)
    near = end_place(NEAR_Y, -1)
    build_wall("WallNear", m.concrete, near, (-2.2, 2.2), 7.6, [])

    for side, y0, y1, offset in ((-1, NEAR_Y, 3.85, 0.0), (-1, 6.95, 12.3, 0.03),
                                 (-1, 13.7, FAR_Y, 0.06), (1, NEAR_Y, 3.6, 0.0),
                                 (1, 3.6, 9.0, 0.07), (1, 10.2, 15.5, 0.07),
                                 (1, 15.5, FAR_Y, -0.05)):
        length = y1 - y0
        pieces = max(1, round(length / 2.4))
        for i in range(pieces):
            a = y0 + length * i / pieces
            trim.chipped((side * (HALF + offset - 0.02), a + length / pieces / 2, 0.10),
                         (0.16, length / pieces - 0.008, 0.26 + 0.02 * (i % 2)),
                         m.concrete, 0.72, step=0.08, depth=0.03, seed=i + y0)

    # Copings along the tops, and piers where one building meets the next.
    for side, y0, y1, height, offset in (
            (-1, NEAR_Y, 9.0, 8.4, 0.0), (-1, 9.0, FAR_Y, 9.4, 0.06),
            (1, NEAR_Y, 3.6, 9.0, 0.0), (1, 3.6, 15.5, 8.0, 0.07),
            (1, 15.5, FAR_Y, 9.8, -0.05)):
        trim.chipped((side * (HALF + offset + 0.06), (y0 + y1) / 2, height + 0.06),
                     (0.36, y1 - y0, 0.14), m.concrete, 0.8, step=0.18)
        trim.chipped((side * (HALF + offset), (y0 + y1) / 2, 4.62),
                     (0.12, y1 - y0 - 0.01, 0.13), m.concrete, 0.75, step=0.18)
    trim.chipped((0.0, FAR_Y, 7.25), (4.4, 0.3, 0.14), m.concrete, 0.8)

    # The roller shutter: curved slats between two guide rails.
    y, half = shutter[0], shutter[2] / 2
    x = -HALF + 0.035
    top = shutter[3]
    slat = 0.075
    rows = int(top / slat)
    profile = [(0.0, 0.0), (0.012, 0.012), (0.018, 0.034), (0.012, 0.058), (0.0, 0.068),
               (0.0, 0.075)]
    points, faces = [], []
    lines = lines_between(y - half, y + half, 0.27, [])
    for r in range(rows):
        for px, pz in profile:
            for s in lines:
                dent = 0.012 * max(0.0, mnoise.noise(Vector((s * 1.7, r * slat * 2.0, 3.0))))
                points.append((x + px - dent, s, 0.03 + r * slat + pz))
    per_row = len(lines)
    for j in range(rows * len(profile) - 1):
        for i in range(per_row - 1):
            a = j * per_row + i
            faces.append((a, a + 1, a + 1 + per_row, a + per_row))
    trim.add(points, faces, m.paint, (0.42, 0.50, 0.52))
    for s in (y - half - 0.03, y + half + 0.03):
        trim.box((-HALF + 0.045, s, top / 2 + 0.05), (0.10, 0.09, top + 0.1), m.paint,
                 (0.28, 0.32, 0.33))
    trim.box((-HALF + 0.14, y, top + 0.17), (0.30, shutter[2] + 0.18, 0.34), m.paint,
             (0.34, 0.40, 0.42), 0.012)
    trim.box((-HALF + 0.06, y, 0.045), (0.05, shutter[2], 0.07), m.steel, 0.7)
    for s in (-0.3, 0.3):
        trim.box((-HALF + 0.085, y + s, 0.12), (0.03, 0.11, 0.05), m.steel, 0.6)

    # Steel doors, each in a frame over a step.
    for side, s, offset, tint in ((-1, 13.0, 0.06, (0.17, 0.24, 0.22)),
                                  (1, 9.6, 0.07, (0.30, 0.10, 0.07))):
        x = side * (HALF + offset)
        inward = -side
        trim.box((x + inward * 0.02, s, 1.15), (0.05, 0.94, 2.06), m.paint, tint, 0.006)
        for dz in (0.65, 1.6):
            trim.box((x + inward * 0.05, s, dz), (0.02, 0.68, 0.72 if dz < 1 else 0.8),
                     m.paint, tint, 0.008)
        for ds in (-0.52, 0.52):
            trim.box((x + inward * 0.03, s + ds, 1.16), (0.12, 0.10, 2.2), m.paint,
                     (0.12, 0.12, 0.12))
        trim.box((x + inward * 0.03, s, 2.24), (0.12, 1.14, 0.10), m.paint, 0.12)
        trim.chipped((x + inward * 0.14, s, 0.06), (0.36, 1.2, 0.14), m.concrete, 0.8)
        trim.tube([(x + inward * 0.05, s + 0.38, 1.0), (x + inward * 0.10, s + 0.38, 1.0),
                   (x + inward * 0.10, s + 0.38, 1.18), (x + inward * 0.05, s + 0.38, 1.18)],
                  0.009, m.steel, 0.9)

    # The door the End camera sees behind the Hero camera.
    trim.box((0.5, NEAR_Y + 0.03, 1.1), (1.0, 0.06, 2.1), m.paint, (0.12, 0.16, 0.22), 0.006)
    trim.box((0.5, NEAR_Y + 0.05, 2.2), (1.2, 0.12, 0.12), m.paint, 0.12)
    trim.finish("Joinery")


def build_pipes(m):
    out = Builder()

    def downpipe(side, y, offset, radius, height, tint, mat):
        x = side * (HALF + offset - radius - 0.03)
        run = [(x, y, height), (x, y, 0.32), (x - side * 0.16, y, 0.16)]
        out.tube(rounded_path(run, 0.09), radius, mat, tint, 16)
        z = 0.7
        while z < height:
            out.lathe([(radius, -0.05), (radius + 0.010, -0.045), (radius + 0.010, 0.045),
                       (radius, 0.05)], mat, tint, Matrix.Translation((x, y, z)), 16)
            out.box((side * (HALF + offset - 0.02), y, z), (0.07, radius * 2 + 0.09, 0.03),
                    m.iron, 1.2, 0.003)
            z += 1.85

    downpipe(-1, 0.35, 0.0, 0.050, 8.3, (0.16, 0.17, 0.17), m.paint)
    downpipe(-1, 8.75, 0.0, 0.060, 8.3, 1.2, m.iron)
    downpipe(1, 3.35, 0.0, 0.055, 8.9, (0.30, 0.31, 0.30), m.paint)
    downpipe(1, 15.2, 0.07, 0.055, 7.9, 1.3, m.iron)
    downpipe(-1, 19.0, 0.06, 0.060, 9.3, (0.22, 0.22, 0.21), m.paint)
    downpipe(1, 19.8, -0.05, 0.055, 9.6, (0.2, 0.2, 0.2), m.paint)
    downpipe(1, -4.6, 0.0, 0.055, 8.9, 1.3, m.iron)

    # Conduit along the walls, with boxes and saddles.
    x = HALF - 0.035
    for k, (z, r) in enumerate(((2.02, 0.016), (1.94, 0.011), (2.09, 0.011))):
        out.tube(rounded_path([(x, -6.5, z), (x, 0.9 + 0.09 * k, z), (x, 0.9 + 0.09 * k, 4.3),
                               (x, 3.45, 4.3)], 0.07), r, m.paint, (0.36, 0.37, 0.36), 10)
    for i in range(9):
        out.box((x + 0.012, -6.0 + i * 0.8, 2.02), (0.045, 0.025, 0.21), m.steel, 0.6, 0.003)
    left = -HALF + 0.035
    out.tube(rounded_path([(left, -6.4, 3.35), (left, 3.4, 3.35), (left, 3.4, 2.95),
                           (left, 7.6, 2.95), (left, 7.6, 1.55)], 0.08), 0.017, m.paint,
             (0.30, 0.30, 0.28), 10)
    for z, r, tint in ((3.55, 0.045, 1.3), (3.70, 0.028, 1.2)):
        out.tube(rounded_path([(HALF - 0.01, 3.75, z), (HALF - 0.01, 14.8, z)], 0.1), r,
                 m.iron, tint, 14)
        for i in range(7):
            out.box((HALF + 0.02, 4.3 + i * 1.6, z), (0.12, 0.035, 0.12), m.iron, 1.1, 0.004)

    def cabinet(side, y, z, size, tint, offset=0.0):
        depth, width, tall = size
        x = side * (HALF + offset - depth / 2)
        out.box((x, y, z), size, m.paint, tint, 0.008)
        out.box((x - side * (depth / 2 + 0.004), y, z), (0.012, width - 0.05, tall - 0.05),
                m.paint, tint, 0.004)
        out.box((x - side * (depth / 2 + 0.014), y + width * 0.36, z), (0.02, 0.025, 0.07),
                m.steel, 0.7, 0.003)

    cabinet(-1, 7.6, 1.25, (0.16, 0.42, 0.60), (0.44, 0.45, 0.42))
    cabinet(1, -0.5, 1.45, (0.14, 0.40, 0.55), (0.38, 0.42, 0.40))
    cabinet(1, 0.95, 1.52, (0.10, 0.22, 0.30), (0.50, 0.50, 0.47))
    cabinet(-1, 10.0, 1.45, (0.22, 0.62, 0.85), (0.32, 0.36, 0.32), 0.06)
    cabinet(1, 12.4, 1.3, (0.18, 0.50, 0.75), (0.40, 0.40, 0.36), 0.07)

    # A louvred vent with a cowl, and the kitchen duct beyond it.
    for i in range(8):
        out.box((-HALF + 0.05, 2.75, 1.95 + i * 0.045), (0.07, 0.50, 0.006), m.paint, 0.4,
                0.002, turn=Matrix.Rotation(0.6, 3, "Y"))
    for dy, dz, sy, sz in ((-0.27, 0, 0.04, 0.46), (0.27, 0, 0.04, 0.46),
                           (0, -0.21, 0.58, 0.04), (0, 0.21, 0.58, 0.04)):
        out.box((-HALF + 0.05, 2.75 + dy, 2.11 + dz), (0.10, sy, sz), m.paint, 0.4)
    duct_x = HALF - 0.17
    out.box((duct_x, 7.1, 4.9), (0.36, 0.36, 5.4), m.steel, 0.5, 0.008)
    for i in range(6):
        out.box((duct_x, 7.1, 2.35 + i * 1.0), (0.42, 0.42, 0.045), m.steel, 0.42, 0.005)
    out.box((duct_x - 0.02, 7.1, 2.12), (0.46, 0.46, 0.18), m.steel, 0.4, 0.01)

    # Cables: loose along the walls, and slung across.
    dark = m.rubber
    for z, sag, r in ((4.40, 0.05, 0.010), (4.45, 0.09, 0.007), (4.36, 0.12, 0.012)):
        for side in (-1, 1):
            y = -6.0
            while y < 23.0:
                step = 1.7 + 0.5 * math.sin(y * 3.1 + z)
                x = side * (HALF - 0.03)
                out.tube(hanging((x, y, z), (x, y + step, z), sag, 8), r, dark, 1.0, 6,
                         caps=False)
                y += step
    for a, b, sag, r in (((-1.85, 3.2, 6.7), (1.9, 5.0, 6.3), 0.45, 0.011),
                         ((-1.85, 3.3, 6.7), (1.9, 7.6, 6.9), 0.60, 0.008),
                         ((-1.8, 10.8, 7.4), (1.95, 9.6, 6.6), 0.40, 0.012),
                         ((-1.8, 15.0, 7.0), (1.9, 13.2, 7.2), 0.50, 0.010),
                         ((-1.8, 15.1, 7.0), (1.8, 18.0, 6.6), 0.45, 0.008),
                         ((-1.8, 20.0, 6.4), (1.8, 21.5, 6.7), 0.35, 0.010),
                         ((-1.85, 0.6, 6.5), (1.85, -1.8, 6.9), 0.40, 0.010)):
        out.tube(hanging(a, b, sag), r, dark, 1.0, 8)
    # A coil hung on a hook, and a cable dropping out of it.
    for i in range(5):
        r = 0.15 + 0.012 * i
        out.tube([(HALF - 0.04 - 0.012 * i, -1.35 + r * math.sin(a), 1.75 + r * 1.15 * math.cos(a))
                  for a in (2 * math.pi * k / 28 for k in range(28))], 0.009, dark, 1.0, 8,
                 closed=True)
    out.finish("Services")


def fire_escape(m):
    out = Builder()
    iron, tint = m.iron, 1.25
    inner, outer = -HALF + 0.02, -HALF + 1.0
    y0, y1 = 9.6, 13.4

    def bar(a, b, r=0.014):
        out.tube([a, b], r, iron, tint, 8)

    for level in (5.05, 7.75):
        for x in (inner, outer):
            out.box((x, (y0 + y1) / 2, level), (0.05, y1 - y0, 0.09), iron, tint)
        for y in (y0, y1):
            out.box(((inner + outer) / 2, y, level), (outer - inner, 0.05, 0.09), iron, tint)
        count = 58
        for i in range(count):
            y = y0 + (y1 - y0) * (i + 0.5) / count
            out.box(((inner + outer) / 2, y, level + 0.02), (outer - inner, 0.007, 0.032),
                    iron, tint, 0.0)
        for h in (0.52, 1.02):
            r = 0.017 if h > 1 else 0.011
            bar((outer, y0, level + h), (outer, y1, level + h), r)
            for y in (y0, y1):
                bar((inner, y, level + h), (outer, y, level + h), r)
        for i in range(30):
            y = y0 + (y1 - y0) * i / 29
            bar((outer, y, level), (outer, y, level + 1.02), 0.013 if i % 7 == 0 else 0.007)
        for i in range(8):
            x = inner + (outer - inner) * i / 7
            for y in (y0, y1):
                bar((x, y, level), (x, y, level + 1.02), 0.007)
        for y in (y0 + 0.4, y1 - 0.4):
            bar((outer - 0.05, y, level - 0.03), (inner, y, level - 0.85), 0.020)
    # The stair between them, and the drop ladder, drawn up.
    a, b = Vector((-HALF + 0.35, 10.2, 5.1)), Vector((-HALF + 0.35, 12.6, 7.75))
    for dx in (-0.25, 0.25):
        rail = Vector((dx, 0, 0))
        bar(a + rail, b + rail, 0.022)
        lift = Vector((dx, 0, 0.85))
        bar(a + lift, b + lift, 0.014)
    for i in range(1, 12):
        p = a.lerp(b, i / 12)
        out.box(p, (0.50, 0.20, 0.018), iron, tint)
    for dy in (-0.2, 0.2):
        bar((outer - 0.06, 10.4 + dy, 2.9), (outer - 0.06, 10.4 + dy, 6.1), 0.018)
    for i in range(11):
        z = 2.98 + i * 0.29
        bar((outer - 0.06, 10.2, z), (outer - 0.06, 10.6, z), 0.011)
    out.finish("FireEscape")


def condenser(out, m, matrix, blades):
    """An outdoor air-conditioning unit, its fan facing local -Y, its base at
    the origin. Returns the fan's centre in local axes."""
    width, depth, tall = 0.84, 0.32, 0.60
    tint = (0.92, 0.90, 0.82)
    local = Builder()
    fan = Vector((-0.13, -depth / 2 + 0.055, tall / 2))
    radius = 0.235
    # The front is a plate with a round hole: a ring of quads from the hole's
    # edge out to the rectangle's.
    corners = []
    count = 64
    for i in range(count):
        a = 2 * math.pi * (i + 0.5) / count
        c, s = math.cos(a), math.sin(a)
        limits = []
        if abs(c) > 1e-6:
            limits.append(((width / 2 if c > 0 else -width / 2) - fan.x) / c)
        if abs(s) > 1e-6:
            limits.append((tall / 2 if s > 0 else -tall / 2) / s)
        reach = min(l for l in limits if l > 0)
        corners.append(((fan.x + radius * c, -depth / 2, fan.z + radius * s),
                        (fan.x + reach * c, -depth / 2, fan.z + reach * s)))
    points = [p for pair in corners for p in pair]
    faces = [(2 * i, 2 * i + 1, 2 * ((i + 1) % count) + 1, 2 * ((i + 1) % count))
             for i in range(count)]
    local.add(points, faces, m.paint, tint)
    shroud = Matrix.Translation(fan + Vector((0, 0.10, 0))) @ Matrix.Rotation(math.pi / 2, 4, "X")
    local.lathe([(0.0, -0.02), (radius, -0.02), (radius, 0.155), (radius + 0.02, 0.165),
                 (radius + 0.025, 0.155)][::-1], m.paint, 0.10, shroud, 48)
    for centre, size in (((0, 0.0, tall - 0.012), (width + 0.012, depth + 0.012, 0.028)),
                         ((0, 0.0, 0.012), (width, depth, 0.024)),
                         ((0, depth / 2 - 0.006, tall / 2), (width, 0.012, tall)),
                         ((-width / 2 + 0.006, 0, tall / 2), (0.012, depth - 0.002, tall)),
                         ((width / 2 - 0.006, 0, tall / 2), (0.012, depth - 0.002, tall))):
        local.box(centre, size, m.paint, tint, 0.005)
    for i in range(12):
        local.box((width / 2 + 0.003, 0.0, 0.12 + i * 0.034), (0.008, depth - 0.08, 0.012),
                  m.paint, 0.25, 0.002)
        local.box((width / 2 - 0.10, -depth / 2 - 0.002, 0.12 + i * 0.034),
                  (0.15, 0.008, 0.012), m.paint, 0.5, 0.002)
    # The guard: rings on spokes, just proud of the front.
    guard_y = -depth / 2 - 0.018
    for i in range(9):
        r = 0.035 + i * 0.0255
        local.tube([(fan.x + r * math.cos(a), guard_y, fan.z + r * math.sin(a))
                    for a in (2 * math.pi * k / 40 for k in range(40))], 0.0026, m.plastic,
                   (0.10, 0.10, 0.10), 5, closed=True)
    for i in range(6):
        a = math.pi * i / 6 + 0.2
        c, s = math.cos(a) * 0.245, math.sin(a) * 0.245
        local.tube([(fan.x - c, guard_y + 0.004, fan.z - s),
                    (fan.x + c, guard_y + 0.004, fan.z + s)], 0.0034, m.plastic,
                   (0.10, 0.10, 0.10), 6)
    if blades:
        fan_blades(local, m, Matrix.Translation(fan) @ Matrix.Rotation(math.pi / 2, 4, "X"))
    copy_into(out, local, matrix)
    return fan


def fan_blades(out, m, matrix):
    """Three swept blades about local Z."""
    out.lathe([(0.0, -0.03), (0.050, -0.03), (0.052, 0.022), (0.040, 0.034), (0.0, 0.036)],
              m.plastic, (0.16, 0.17, 0.18), matrix, 24)
    for blade in range(3):
        points, faces = [], []
        for thick in (0.0015, -0.0015):
            for i in range(9):
                t = i / 8
                r = 0.045 + 0.178 * t
                for j in range(7):
                    s = j / 6 - 0.5
                    a = (2 * math.pi * blade / 3 + 0.5 * t * t
                         + s * (0.75 + 0.45 * math.sin(t * math.pi * 0.8)))
                    points.append((r * math.cos(a), r * math.sin(a),
                                   -s * 0.055 * (1.0 - 0.3 * t) + thick))
        for i in range(8):
            for j in range(6):
                a = i * 7 + j
                quad = (a, a + 7, a + 8, a + 1)
                faces.append(quad)
                faces.append(tuple(63 + k for k in quad[::-1]))
        border = ([(0, j) for j in range(7)] + [(i, 6) for i in range(1, 9)]
                  + [(8, j) for j in range(5, -1, -1)] + [(i, 0) for i in range(7, 0, -1)])
        for (i0, j0), (i1, j1) in zip(border, border[1:] + border[:1]):
            a, b = i0 * 7 + j0, i1 * 7 + j1
            faces.append((a, b, b + 63, a + 63))
        out.add(points, faces, m.plastic, (0.16, 0.17, 0.18), matrix=matrix)


def build_air_conditioning(m):
    out = Builder()
    where = Matrix.Translation((HALF - 0.52, 2.05, 0.98))
    fan = condenser(out, m, where, False)
    for dx in (-0.30, 0.30):
        out.box((HALF - 0.52 + dx, 2.05, 0.955), (0.045, 0.40, 0.045), m.iron, 1.2)
    for dy in (-0.16, 0.16):
        out.box((HALF - 0.50, 2.05 + dy, 0.92), (0.98, 0.04, 0.04), m.iron, 1.2)
        out.tube([(HALF - 0.95, 2.05 + dy, 0.91), (HALF - 0.01, 2.05 + dy, 0.45)], 0.016,
                 m.iron, 1.2, 8)
    for k in range(2):
        out.tube(rounded_path([(HALF - 0.09, 2.10 + 0.05 * k, 1.12 + 0.07 * k),
                               (HALF - 0.05, 2.32 + 0.05 * k, 1.12 + 0.07 * k),
                               (HALF - 0.05, 2.36 + 0.05 * k, 1.9)], 0.05), 0.018,
                 m.rubber, (6.0, 6.0, 5.6), 10)
    # Two more, higher up and further away.
    for x, y, z, turn in ((-HALF + 0.24, 14.9, 4.9, -math.pi / 2),
                          (HALF - 0.24, 13.0, 4.75, math.pi / 2)):
        condenser(out, m, Matrix.Translation((x, y, z)) @ Matrix.Rotation(-turn, 4, "Z"),
                  True)
        for dy in (-0.3, 0.3):
            out.box((x, y + dy, z - 0.03), (0.46, 0.045, 0.045), m.iron, 1.2)
    out.finish("AirConditioning")

    blades = Builder()
    fan_blades(blades, m, None)
    obj = blades.finish("Fan")
    obj.matrix_world = where @ Matrix.Translation(fan) @ Matrix.Rotation(math.pi / 2, 4, "X")


def build_lamp(m):
    """A swan-necked lamp on the right wall."""
    out = Builder()
    y, z = 7.75, 5.0
    tip = Vector((HALF - 0.85, y, z - 0.05))
    out.tube(rounded_path([(HALF + 0.05, y, z), (HALF - 0.25, y, z + 0.35),
                           (HALF - 0.85, y, z + 0.35), tip], 0.2), 0.022, m.paint, 0.16, 12)
    out.box((HALF + 0.04, y, z), (0.06, 0.2, 0.3), m.paint, 0.16)
    place = Matrix.Translation(tip)
    out.lathe([(0.205, -0.17), (0.20, -0.165), (0.14, -0.06), (0.06, 0.0), (0.04, 0.05),
               (0.0, 0.055)], m.paint, (0.10, 0.17, 0.14), place, 32)
    out.lathe([(0.0, -0.03), (0.055, -0.03), (0.13, -0.07), (0.197, -0.168),
               (0.205, -0.17)], m.paint, 0.9, place, 32)
    out.lathe([(0.0, -0.170), (0.035, -0.160), (0.052, -0.13), (0.045, -0.09),
               (0.03, -0.05)], m.lamp, 1.0, place, 20)
    out.finish("LampFixture")
    return tip + Vector((0, 0, -0.22))


# Heights by position along one wall, chosen so that no sign hides another from
# the Hero camera.
SIGN_HEIGHTS = {-1: (2.55, 3.40, 2.50, 4.20, 2.95, 4.10, 2.20, 5.60),
                1: (2.62, 3.90, 2.62, 4.45, 3.05, 4.20, 2.30, 5.70)}
# Signs whose tubes stand on a bare frame rather than a panel, and signs whose
# panel is a drum.
OPEN_SIGNS = (2, 4, 7, 11, 14)
ROUND_SIGNS = (0, 8, 13)


def sign_mount(index):
    side = -1 if index % 2 == 0 else 1
    return Vector((side * HALF, 1.2 + 1.2 * index, SIGN_HEIGHTS[side][index // 2]))


def build_sign(m, index, tubes):
    """A blade sign: a panel square to the wall with neon on both faces. The
    origin is where its bracket meets the wall."""
    out = Builder()
    mount = sign_mount(index)
    inward = 1.0 if mount.x < 0 else -1.0
    width, tall = sign_size(index)
    height = width * tall
    centre = mount + Vector((inward * (0.20 + width / 2), 0, 0))
    neon, glow = m.neon[index], m.glow.get(f"NeonGlow_{index:02d}")
    casing = [(0.10, 0.10, 0.11), (0.16, 0.05, 0.05), (0.05, 0.09, 0.13),
              (0.13, 0.12, 0.10)][index % 4]

    # The panel is cut to the shape it carries.
    cell_height = height
    extent = [max(abs(p[k]) for points, _ in tubes for p in points) for k in (0, 1)]
    half_x, half_z = extent[0] * width + 0.07, extent[1] * width + 0.07
    height = 2 * half_z
    is_open, is_round = index in OPEN_SIGNS, index in ROUND_SIGNS
    rim = 0.024
    if is_open:
        # No panel: the tubes stand on a welded frame.
        y = -0.024
        for dx in (-1, 1):
            out.box(centre + Vector((dx * half_x, y, 0)), (rim, rim, height + rim), m.iron, 1.2)
        for dz in (-0.98, -0.42, 0.42, 0.98):
            out.box(centre + Vector((0, y, dz * half_z)), (2 * half_x, 0.014, 0.024), m.iron,
                    1.2, 0.003)
    else:
        a, b = half_x - rim / 2, half_z - rim / 2
        corners = [(-a, -b), (a, -b), (a, b), (-a, b)]
        if is_round:
            radius = max(half_x, half_z)
            half_z = radius
            corners = [((radius - 0.005) * math.cos(2 * math.pi * k / 64),
                        (radius - 0.005) * math.sin(2 * math.pi * k / 64)) for k in range(64)]
            drum = Matrix.Translation(centre) @ Matrix.Rotation(math.pi / 2, 4, "X")
            out.lathe([(0.0, -0.034), (radius, -0.034), (radius, -0.058), (radius + 0.014, -0.060),
                       (radius + 0.018, -0.056), (radius + 0.018, 0.056),
                       (radius + 0.014, 0.060), (radius, 0.058), (radius, 0.034),
                       (0.0, 0.034)], m.paint, casing, drum, 64)
        else:
            out.box(centre, (2 * a, 0.07, 2 * b), m.paint, casing, 0.004)
            for dx in (-1, 1):
                out.box(centre + Vector((dx * half_x, 0, 0)), (rim, 0.115, height + rim),
                        m.paint, casing, 0.005)
            for dz in (-1, 1):
                out.box(centre + Vector((0, 0, dz * half_z)), (2 * half_x - rim, 0.115, rim),
                        m.paint, casing, 0.005)
        for face in (-1, 1):
            y = centre.y + face * 0.0365
            # The atlas is drawn as seen from the front, so the back is mirrored.
            quad = [(centre.x + s, y, centre.z + t) for s, t in corners]
            uv = [((index % 4 + 0.5 + s / width) / 4,
                   (index // 4 + 0.5 + t / cell_height) / 4) for s, t in corners]
            if face > 0:
                quad, uv = quad[::-1], uv[::-1]
            out.add(quad, [tuple(range(len(quad)))], glow, uvs=[uv])
    # Bracket: a wall plate, two arms and a stay.
    out.box(mount + Vector((inward * 0.008, 0, 0)), (0.016, 0.12, height * 0.8), m.iron, 1.2)
    for dz in (-0.28, 0.28):
        reach = 0.20 + width / 2 - half_x * (0.78 if is_round else 0.97)
        out.box(mount + Vector((inward * reach / 2, 0, dz * height)), (reach, 0.03, 0.03),
                m.iron, 1.2)
    stay = 0.0 if is_round else half_x * 0.6
    out.tube([mount + Vector((inward * 0.01, 0, half_z + 0.35)),
              centre + Vector((inward * stay, 0, half_z))], 0.006, m.iron, 1.2, 6)
    foot = Vector((0, 0.03, -half_z)) if is_round else Vector((-inward * half_x, 0.03, -half_z * 0.9))
    out.tube(hanging(mount + Vector((0, 0.03, -half_z * 0.6)), centre + foot, 0.10, 10),
             0.008, m.rubber, 1.0, 6)

    radius = 0.0095
    for face in (-1,) if is_open else (-1, 1):
        stand = 0.0365 + 0.042

        def lift(p, off=stand):
            return Vector((centre.x + p.x * width, centre.y + face * off, centre.z + p.y * width))

        for points, closed in tubes:
            line = round_corners(points, closed)
            if closed:
                # A tube can't close on itself: leave a gap where its two ends
                # turn back into the panel.
                line = line + [line[0].copy()]
                gap = 0.022 / width
                line[0] = line[0] + (line[1] - line[0]).normalized() * min(
                    gap, (line[1] - line[0]).length * 0.4)
                line[-1] = line[-1] + (line[-2] - line[-1]).normalized() * min(
                    gap, (line[-2] - line[-1]).length * 0.4)
            path = [lift(p) for p in line]
            ends = [(path[0], path[1]), (path[-1], path[-2])]
            bends = []
            for end, before in ends:
                away = (end - before).normalized() * 0.012
                bends.append([end + away * 0.8 + Vector((0, -face * 0.006, 0)),
                              end + away + Vector((0, -face * 0.018, 0)),
                              end + away + Vector((0, -face * 0.030, 0))])
            full = bends[0][::-1] + path + bends[1]
            out.tube(full, radius, neon, 1.0, 8 if index < 6 else 6)
            for bend in bends:
                out.tube([bend[2] + Vector((0, face * 0.008, 0)),
                          bend[2] + Vector((0, -face * 0.016, 0))], 0.0125, m.rubber, 1.0, 10)
            # Glass stand-offs.
            total = sum((b - a).length for a, b in zip(path, path[1:]))
            wanted = max(2, int(total / 0.28))
            travelled, due = 0.0, total / wanted / 2
            for a, b in zip(path, path[1:]):
                travelled += (b - a).length
                if travelled >= due:
                    due += total / wanted
                    out.tube([b + Vector((0, -face * radius * 0.6, 0)),
                              b + Vector((0, -face * 0.042, 0))], 0.0035, m.plastic,
                             (0.35, 0.35, 0.35), 6, caps=False)
    return out.finish(f"Sign_{index:02d}", mount)


def wheeled_bin(out, m, x, y, turn, tint, ajar=0.0):
    place = Matrix.Translation((x, y, 0)) @ Matrix.Rotation(turn, 4, "Z")
    local = Builder()

    def taper(v):
        k = 0.80 + 0.20 * (v.z + 0.45) / 0.9
        return Vector((v.x * k, v.y * k, v.z))

    local.box((0, 0, 0.55), (0.56, 0.66, 0.90), m.plastic, tint, 0.025, warp=taper)
    for dx in (-0.17, 0.0, 0.17):
        local.box((dx, -0.305, 0.56), (0.035, 0.03, 0.70), m.plastic, tint, 0.008,
                  warp=lambda v: Vector((v.x, v.y - 0.075 * v.z - 0.004, v.z)))
    local.box((0, 0, 1.00), (0.60, 0.70, 0.05), m.plastic, tint, 0.012)
    lid = Matrix.Rotation(-ajar, 3, "X")
    hinge = Vector((0, 0.36, 1.03))
    local.box(hinge + lid @ Vector((0, -0.37, 0.035)), (0.60, 0.76, 0.05), m.plastic, tint,
              0.018, turn=lid)
    local.box(hinge + lid @ Vector((0, -0.37, 0.065)), (0.46, 0.60, 0.03), m.plastic, tint,
              0.012, turn=lid)
    local.tube([(-0.25, 0.42, 0.97), (0.25, 0.42, 0.97)], 0.016, m.plastic, tint, 10)
    for dx in (-0.23, 0.23):
        local.box((dx, 0.38, 0.97), (0.035, 0.10, 0.04), m.plastic, tint)
        wheel = Matrix.Translation((dx * 1.12, 0.27, 0.10)) @ Matrix.Rotation(math.pi / 2, 4, "Y")
        local.lathe([(0.0, -0.022), (0.055, -0.024), (0.092, -0.024), (0.10, -0.015),
                     (0.10, 0.015), (0.092, 0.024), (0.055, 0.024), (0.0, 0.022)], m.rubber,
                    1.0, wheel, 28)
    copy_into(out, local, place)


def copy_into(out, local, matrix):
    base = len(out.vertices)
    turn = matrix.to_3x3()
    out.normals.update({base + i: turn @ n for i, n in local.normals.items()})
    out.vertices.extend(matrix @ v for v in local.vertices)
    out.tints.extend(local.tints)
    out.uvs.extend(local.uvs)
    for face, slot in zip(local.faces, local.slots):
        mat = local.materials[slot]
        if mat not in out.materials:
            out.materials.append(mat)
        out.faces.append([base + i for i in face])
        out.slots.append(out.materials.index(mat))


def bin_bag(out, m, x, y, size, seed):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=5, radius=1.0)
    shift = Vector((seed * 3.7, seed * 1.3, 0))
    for v in bm.verts:
        d = v.co.normalized()
        neck = max(0.0, d.z - 0.55) / 0.45
        r = 1.0 - 0.45 * neck ** 1.5
        around = math.atan2(d.y, d.x)
        gather = max(0.0, d.z) ** 1.5
        r += 0.05 * gather * math.sin(around * 11 + seed) * (1 - neck * 0.5)
        r += 0.18 * mnoise.noise(d * 1.4 + shift)
        r += 0.09 * (0.5 - abs(mnoise.noise(d * 3.6 + shift)) * 2)
        r += 0.03 * (0.5 - abs(mnoise.noise(d * 8.0 + shift)) * 2)
        p = d * r
        p.z = p.z * 0.80 + 0.45 * neck ** 3
        if p.z < -0.58:
            p.x *= 1.0 + (-0.58 - p.z) * 0.5
            p.y *= 1.0 + (-0.58 - p.z) * 0.5
            p.z = -0.58 + (p.z + 0.58) * 0.05
        v.co = p * size
    out.shape(bm, m.bag, 1.0, Matrix.Translation((x, y, 0.59 * size)))


def crate(out, m, x, y, z, turn, tint):
    place = Matrix.Translation((x, y, z)) @ Matrix.Rotation(turn, 4, "Z")
    local = Builder()
    w, d, h = 0.40, 0.33, 0.27
    local.box((0, 0, 0.012), (w - 0.02, d - 0.02, 0.012), m.plastic, tint)
    for sx in (-1, 1):
        for sy in (-1, 1):
            local.box((sx * (w / 2 - 0.018), sy * (d / 2 - 0.018), h / 2), (0.036, 0.036, h),
                      m.plastic, tint, 0.006)
    for z0, tall in ((0.022, 0.044), (0.115, 0.014), (0.165, 0.014), (h - 0.025, 0.050)):
        for sy in (-1, 1):
            local.box((0, sy * (d / 2 - 0.008), z0), (w - 0.05, 0.012, tall), m.plastic, tint, 0.003)
        for sx in (-1, 1):
            local.box((sx * (w / 2 - 0.008), 0, z0), (0.012, d - 0.05, tall), m.plastic, tint, 0.003)
    for i in range(1, 6):
        for sy in (-1, 1):
            local.box((-w / 2 + w * i / 6, sy * (d / 2 - 0.008), h / 2), (0.012, 0.010, h - 0.06),
                      m.plastic, tint, 0.002)
        for sx in (-1, 1):
            local.box((sx * (w / 2 - 0.008), -d / 2 + d * i / 6, h / 2), (0.010, 0.012, h - 0.06),
                      m.plastic, tint, 0.002)
    copy_into(out, local, place)


def build_clutter(m):
    out = Builder()
    wheeled_bin(out, m, -1.42, 1.75, math.radians(82), (0.045, 0.095, 0.065))
    wheeled_bin(out, m, -1.45, 2.55, math.radians(97), (0.075, 0.078, 0.085), 0.22)
    wheeled_bin(out, m, 1.52, 11.3, math.radians(-88), (0.020, 0.045, 0.075))
    bin_bag(out, m, -1.40, 0.92, 0.29, 1.0)
    bin_bag(out, m, -1.02, 1.12, 0.22, 2.0)
    bin_bag(out, m, 1.50, 10.5, 0.30, 3.0)
    bin_bag(out, m, -1.45, 8.1, 0.27, 4.0)

    red, blue, yellow = (0.30, 0.030, 0.022), (0.025, 0.070, 0.22), (0.36, 0.20, 0.025)
    crate(out, m, 1.55, 4.30, 0.0, 0.08, red)
    crate(out, m, 1.53, 4.32, 0.275, -0.12, blue)
    crate(out, m, 1.56, 4.29, 0.55, 0.20, red)
    crate(out, m, 1.50, 4.78, 0.0, 0.35, yellow)
    crate(out, m, 1.52, 6.2, 0.0, -0.2, blue)
    crate(out, m, -1.5, 15.6, 0.0, 0.2, red)
    crate(out, m, -1.5, 15.6, 0.275, 0.05, yellow)

    # A pallet leaning on the wall.
    local = Builder()
    for i in range(7):
        local.box((0, 0.06, 0.07 + i * 0.165), (1.0, 0.02, 0.10), m.wood,
                  RNG.uniform(0.7, 1.15), 0.004)
    for dx in (-0.45, 0.0, 0.45):
        local.box((dx, 0.0, 0.575), (0.09, 0.10, 1.15), m.wood, 0.85, 0.006)
    for i in range(3):
        local.box((0, -0.06, 0.07 + i * 0.5), (1.0, 0.02, 0.10), m.wood, 0.8, 0.004)
    lean = (Matrix.Translation((1.54, 5.55, 0.02)) @ Matrix.Rotation(math.pi / 2, 4, "Z")
            @ Matrix.Rotation(math.radians(12), 4, "X"))
    copy_into(out, local, lean)

    # Sodden cardboard, flattened and folded.
    card = (0.92, 0.72, 0.50)
    for i in range(5):
        out.box((-1.55 + 0.03 * i, 3.45, 0.30 + 0.01 * i), (0.012, 0.75 - 0.05 * i, 0.58), m.wood,
                card, 0.002, turn=Matrix.Rotation(math.radians(9 + 1.4 * i), 3, "Y"))
    out.box((1.42, 6.75, 0.17), (0.42, 0.36, 0.33), m.wood, card, 0.004,
            turn=Matrix.Rotation(0.3, 3, "Z"))
    out.box((-1.35, 14.6, 0.20), (0.5, 0.42, 0.40), m.wood, card, 0.004,
            turn=Matrix.Rotation(-0.2, 3, "Z"))

    # Litter: scraps of paper and leaves, bottles and cans.
    for i in range(80):
        y = RNG.uniform(-2.0, 18.0)
        x = math.copysign(min(1.72, 0.55 + abs(RNG.gauss(0.75, 0.4))), RNG.random() - 0.5)
        size = RNG.choice((0.035, 0.04, 0.05, 0.05, 0.10))
        turn = Matrix.Rotation(RNG.uniform(0, 6.28), 3, "Z")
        paper = size > 0.06 or RNG.random() < 0.2
        tint = (0.42, 0.40, 0.36) if paper else RNG.choice(
            ((0.10, 0.055, 0.018), (0.065, 0.032, 0.014), (0.13, 0.085, 0.022)))
        n, points, faces = 5, [], []
        for a in range(n):
            for b in range(n):
                s, t = a / (n - 1) - 0.5, b / (n - 1) - 0.5
                waist = 1.0 if paper else max(0.08, math.cos(s * math.pi) ** 0.7)
                p = turn @ Vector((s * size * 1.5, t * size * waist, 0))
                lift = 0.10 * size * (1 + mnoise.noise(Vector((s * 4, t * 4, i))))
                points.append((x + p.x, y + p.y, 0.003 + lift + 0.5 * size * s * s * (i % 3) / 2))
        for a in range(n - 1):
            for b in range(n - 1):
                k = a * n + b
                faces.append((k, k + n, k + n + 1, k + 1))
        out.add(points, faces, m.paper, tint)
    bottle = [(0.0, 0.0), (0.030, 0.002), (0.033, 0.010), (0.033, 0.135), (0.026, 0.165),
              (0.014, 0.190), (0.0125, 0.235), (0.0145, 0.237), (0.0145, 0.248), (0.0, 0.248)]
    can = [(0.0, 0.003), (0.024, 0.0), (0.033, 0.010), (0.033, 0.106), (0.027, 0.115),
           (0.026, 0.112), (0.0, 0.111)]
    for x, y, lying, turn in ((-1.62, 4.02, False, 0), (-1.55, 4.13, False, 0),
                              (1.28, 3.95, True, 0.7), (-1.1, 7.7, True, 2.2)):
        place = Matrix.Translation((x, y, 0.033 if lying else 0.0)) @ Matrix.Rotation(turn, 4, "Z")
        if lying:
            place = place @ Matrix.Rotation(math.pi / 2, 4, "Y")
        out.lathe(bottle, m.bottle, 1.0, place, 20)
    for x, y, turn in ((0.95, 1.95, 0.4), (-0.95, 3.0, 1.9), (1.2, 8.0, 2.7)):
        place = (Matrix.Translation((x, y, 0.034)) @ Matrix.Rotation(turn, 4, "Z")
                 @ Matrix.Rotation(math.pi / 2, 4, "Y"))
        out.lathe(can, m.steel, 0.9, place, 24)
    out.finish("Clutter")

    posters = Builder()
    for side, y, z, w, h, u0, v0 in ((1, -1.9, 1.6, 0.9, 1.2, 0.0, 0.0), (1, 14.4, 1.7, 1.0, 1.2, 0.4, 0.3),
                                     (-1, -1.2, 1.7, 1.2, 1.3, 0.3, 0.1),
                                     (-1, 17.2, 1.6, 1.6, 1.3, 0.1, 0.35)):
        offset = 0.07 if side > 0 and y > 3 else (0.06 if y > 9 else 0.0)
        n, points, faces, uvs = 14, [], [], []
        for a in range(n + 1):
            for b in range(n + 1):
                s, t = a / n, b / n
                rough = mnoise.noise(Vector((s * 9, t * 9, y)))
                edge = 0.03 * rough if a in (0, n) or b in (0, n) else 0.0
                points.append((side * (HALF + offset - 0.008 - 0.006 * abs(rough)),
                               y + (s - 0.5) * w + edge, z + (t - 0.5) * h + edge))
        for a in range(n):
            for b in range(n):
                k = a * (n + 1) + b
                face = (k, k + n + 1, k + n + 2, k + 1)
                corner = [(a, b), (a + 1, b), (a + 1, b + 1), (a, b + 1)]
                uv = [(u0 + 0.6 * p / n, v0 + 0.6 * q / n) for p, q in corner]
                faces.append(face if side < 0 else face[::-1])
                uvs.append(uv if side < 0 else uv[::-1])
        posters.add(points, faces, m.poster, 0.9, uvs=uvs)
    posters.finish("Posters", angle=80)


# --- Occlusion and grime ------------------------------------------------------


def hemisphere(count):
    """Directions about +Z, dense where the cosine is."""
    out = []
    for i in range(count):
        r = math.sqrt((i + 0.5) / count)
        a = i * 2.399963
        out.append(Vector((r * math.cos(a), r * math.sin(a), math.sqrt(1 - r * r))))
    return out


def shade_vertices():
    """Multiplies occlusion, and the dirt that gathers low on walls, into every
    vertex colour."""
    objects = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    vertices, faces = [], []
    for obj in objects:
        base = len(vertices)
        matrix = obj.matrix_world
        vertices.extend(matrix @ v.co for v in obj.data.vertices)
        faces.extend([base + i for i in p.vertices] for p in obj.data.polygons)
    tree = BVHTree.FromPolygons(vertices, faces)

    for obj in objects:
        surface = obj.name.startswith("Wall") or obj.name == "Ground"
        rays = hemisphere(48 if surface else 12)
        reach = 1.6 if surface else 0.5
        attribute = obj.data.color_attributes["Col"]
        rgba = np.empty(len(obj.data.vertices) * 4, dtype=np.float32)
        attribute.data.foreach_get("color", rgba)
        rgba = rgba.reshape(-1, 4)
        turn = obj.matrix_world.to_3x3()
        for i, v in enumerate(obj.data.vertices):
            normal = (turn @ v.normal).normalized()
            point = obj.matrix_world @ v.co
            start = point + normal * 0.006
            basis = normal.to_track_quat("Z", "Y")
            open_sky = 0.0
            for ray in rays:
                hit = tree.ray_cast(start, basis @ ray, reach)
                open_sky += 1.0 if hit[0] is None else min(1.0, (hit[3] / reach) ** 0.7)
            value = open_sky / len(rays)
            if surface:
                value = value ** 1.15
            else:
                value = 0.35 + 0.65 * value
            if obj.name.startswith("Wall"):
                blotch = mnoise.noise(point * 0.9) * 0.35 + mnoise.noise(point * 2.7) * 0.2
                low = max(0.0, 1.0 - point.z / (1.1 + blotch))
                value *= (1.0 - 0.6 * low) * (0.92 + 0.35 * blotch)
            rgba[i, :3] *= max(0.0, value)
        attribute.data.foreach_set("color", np.clip(rgba, 0.0, 1.0).ravel())


# --- Lights and cameras -------------------------------------------------------


def aim(obj, target):
    obj.rotation_mode = "QUATERNION"
    direction = Vector(target) - obj.location
    obj.rotation_quaternion = direction.to_track_quat("-Z", "Y")


def add_light(name, kind, colour, energy, location):
    light = bpy.data.lights.new(name, kind)
    light.color, light.energy = colour, energy
    obj = bpy.data.objects.new(name, light)
    obj.location = location
    bpy.context.scene.collection.objects.link(obj)
    return obj


def watts_for_candela(candela):
    return candela * 4.0 * math.pi / LUMENS_PER_WATT


def build_lights(lamp_at):
    for pair in range(SIGN_COUNT // 2):
        a, b = 2 * pair, 2 * pair + 1
        colour = [(x + y) / 2 for x, y in zip(neon_colour(a), neon_colour(b))]
        peak = max(colour)
        middle = (sign_mount(a) + sign_mount(b)) / 2
        # Ahead of the panels, so that it lights what faces the Hero camera.
        light = add_light(f"NeonLight_{pair}", "POINT", [c / peak for c in colour],
                          watts_for_candela(NEON_LIGHT_CANDELA),
                          (0.0, middle.y - 1.5, middle.z))
        light.data.shadow_soft_size = 0.35
    lamp = add_light("Lamp", "SPOT", (1.0, 0.78, 0.52), watts_for_candela(LAMP_CANDELA), lamp_at)
    lamp.data.spot_size = math.radians(130)
    lamp.data.spot_blend = 0.6
    lamp.data.shadow_soft_size = 0.06
    aim(lamp, lamp_at + Vector((-0.12, 0, -1)))
    moon = add_light("Moon", "SUN", (0.55, 0.70, 1.0), MOON_LUX / LUMENS_PER_WATT,
(0.0, 4.0, 12.0))
    moon.data.angle = math.radians(1.0)
    aim(moon, moon.location + Vector((0.28, 0.35, -1.0)))


def build_cameras():
    for name, eye, target, lens in (
            ("Hero", (0.12, -3.2, EYE), (0.0, 12.0, 1.95), 25.0),
            ("Low", (-0.25, -1.9, 0.26), (0.10, 9.0, 1.75), 24.0),
            ("End", (-0.15, 22.8, EYE), (0.05, 8.0, 2.15), 30.0)):
        data = bpy.data.cameras.new(name)
        data.lens, data.sensor_width = lens, 36.0
        data.clip_start, data.clip_end = 0.05, 100.0
        camera = bpy.data.objects.new(name, data)
        camera.location = eye
        bpy.context.scene.collection.objects.link(camera)
        aim(camera, target)
        if name == "Hero":
            bpy.context.scene.camera = camera


def empty_scene():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj)


def build_scene():
    empty_scene()
    scene = bpy.context.scene
    scene.render.resolution_x, scene.render.resolution_y = 1280, 720
    shapes = neon_shapes()
    m = Palette(shapes)
    TILES.update(m.tiles)
    build_ground(m)
    build_drain(m)
    build_shell(m)
    build_pipes(m)
    fire_escape(m)
    build_air_conditioning(m)
    lamp_at = build_lamp(m)
    for index, tubes in enumerate(shapes):
        build_sign(m, index, tubes)
    build_clutter(m)
    bpy.context.view_layer.update()
    shade_vertices()
    build_lights(lamp_at)
    build_cameras()


def export(path):
    bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", export_yup=True, export_apply=True,
        export_image_format="AUTO", export_lights=True, export_cameras=True,
        export_import_convert_lighting_mode="SPEC", export_animations=False,
        export_tangents=False, export_draco_mesh_compression_enable=False,
        # Lossless; eacpmodels reads the EXT_ form.
        export_meshopt_compression_enable=True,
        export_meshopt_extension="EXT_meshopt_compression")
    triangles = sum(len(p.vertices) - 2 for o in bpy.context.scene.objects
                    if o.type == "MESH" for p in o.data.polygons)
    print(f"exported {path}: {path.stat().st_size / 1e6:.2f} MB, {triangles} triangles")


# --- Preview ------------------------------------------------------------------


def use_gpu(scene):
    preferences = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("METAL", "OPTIX", "CUDA", "HIP"):
        try:
            preferences.compute_device_type = kind
        except TypeError:
            continue
        preferences.get_devices()
        for device in preferences.devices:
            device.use = True
        scene.cycles.device = "GPU"
        return


def bloom(path_in, path_out, exposure):
    """The app adds bloom; this stands in for it."""
    image = bpy.data.images.load(str(path_in))
    columns, rows = image.size
    pixels = np.empty(columns * rows * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    rgb = pixels.reshape(rows, columns, 4)[..., :3].astype(float)
    bright = np.minimum(rgb, 12.0)
    padded = np.pad(bright, ((160, 160), (160, 160), (0, 0)))
    spread = sum(weight * np.stack([blur(padded[..., k], radius) for k in range(3)], axis=2)
                 for radius, weight in ((3, 0.05), (12, 0.035), (50, 0.03)))
    rgb = rgb * 0.92 + np.maximum(spread[160:-160, 160:-160], 0.0)
    out = np.ones((rows, columns, 4), dtype=np.float32)
    out[..., :3] = rgb
    made = bpy.data.images.new("Bloom", columns, rows, float_buffer=True)
    made.pixels.foreach_set(out.ravel())
    scene = bpy.context.scene
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.view_settings.exposure = exposure
    scene.render.image_settings.file_format = "PNG"
    made.save_render(str(path_out), scene=scene)


def preview(path, camera, out, samples, exposure):
    empty_scene()
    bpy.ops.import_scene.gltf(filepath=str(path),
                              export_import_convert_lighting_mode="COMPAT")
    # The importer brings vertex colours in without using them.
    for made in bpy.data.materials:
        nodes, links = made.node_tree.nodes, made.node_tree.links
        shader = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
        users = [o for o in bpy.data.objects if o.type == "MESH"
                 and made.name in o.data.materials]
        if shader is None or not users or not users[0].data.color_attributes:
            continue
        socket = shader.inputs["Base Color"]
        already = any(n.type in ("VERTEX_COLOR", "ATTRIBUTE") for n in nodes)
        if already or made.name.startswith(("Neon", "Window", "StreetLamp")):
            continue
        product = nodes.new("ShaderNodeMix")
        product.data_type, product.blend_type = "RGBA", "MULTIPLY"
        product.inputs["Factor"].default_value = 1.0
        a, b = [s for s in product.inputs if s.type == "RGBA"]
        a.default_value = socket.default_value
        if socket.links:
            links.new(socket.links[0].from_socket, a)
        attribute = nodes.new("ShaderNodeVertexColor")
        attribute.layer_name = users[0].data.color_attributes[0].name
        links.new(attribute.outputs["Color"], b)
        links.new(next(s for s in product.outputs if s.type == "RGBA"), socket)

    # In the app emission lights nothing: the punctual lights stand for it.
    for obj in bpy.data.objects:
        if obj.name.startswith(("Sign_", "LampFixture")):
            obj.visible_diffuse = False

    scene = bpy.context.scene
    world = bpy.data.worlds.new("Night")
    if world.node_tree is None:
        world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.010, 0.014, 0.026, 1.0)
    scene.world = world
    scene.camera = next(o for o in bpy.data.objects
                        if o.type == "CAMERA" and o.name.split(".")[0] == camera)
    scene.render.engine = "CYCLES"
    use_gpu(scene)
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 6
    scene.cycles.sample_clamp_indirect = 4.0
    scene.render.resolution_x, scene.render.resolution_y = 1280, 720
    scene.render.image_settings.file_format = "OPEN_EXR"
    raw = TEXTURES / "raw.exr"
    scene.render.filepath = str(raw)
    bpy.ops.render.render(write_still=True)
    bloom(raw, out, exposure)


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--export", type=Path)
    parser.add_argument("--preview", type=Path)
    parser.add_argument("--camera", default="Hero")
    parser.add_argument("--out", type=Path, default=Path("preview.png"))
    parser.add_argument("--samples", type=int, default=128)
    parser.add_argument("--exposure", type=float, default=0.0)
    options, _ = parser.parse_known_args(arguments)

    if options.preview:
        preview(options.preview.resolve(), options.camera, options.out.resolve(),
                options.samples, options.exposure)
        return
    build_scene()
    if options.export:
        export(options.export.resolve())


if __name__ == "__main__":
    main()
