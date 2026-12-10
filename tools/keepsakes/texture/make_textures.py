"""Draws Keepsakes' plain textures in code and writes them as DDS: nothing is read from the game or any picture.

    python tools/texture/make_textures.py --out build/models [--previews build/previews]

  textures/DovahHubKeepsakes/poster.dds   blank parchment: what a poster shows before the DLL draws the player's
                                          poster on it, and the torn-down keepsake's sheet
  textures/DovahHubKeepsakes/plaque.dds   a plain carved board for the plaque's face, mapped like DovahHeraldry's
                                          "painted" texture (the heater's 180 x 224 box fills it), so a player
                                          without DovahHeraldry, or without arms yet, sees carved wood
  textures/DovahHubKeepsakes/oak.dds      oak with the grain along V, on the frames, planks and mounts
  textures/DovahHubKeepsakes/forged_iron.dds and leather.dds   the hardware and the mask's pads
  textures/DovahHubKeepsakes/<each>_n.dds  its normal map: the grain's relief, and in its alpha how shiny it is (DKS-45)

Uncompressed 32-bit BGRA with a full mip chain, which the game reads as is. --previews also writes each as texture-<name>.png to
look at (never packed).
"""
from __future__ import annotations

import argparse
import os
import struct
import zlib

import numpy as np

SIZE = 512


def value_noise(size, cells, seed):
    """Smooth noise in 0..1: random values on a cells x cells lattice, interpolated with smoothstep, tiling."""
    rng = np.random.default_rng(seed)
    lattice = rng.random((cells, cells))
    coords = np.arange(size) * cells / size
    i0 = np.floor(coords).astype(int) % cells
    i1 = (i0 + 1) % cells
    f = coords - np.floor(coords)
    f = f * f * (3 - 2 * f)
    top = lattice[i0][:, i0] * (1 - f)[None, :] + lattice[i0][:, i1] * f[None, :]
    bottom = lattice[i1][:, i0] * (1 - f)[None, :] + lattice[i1][:, i1] * f[None, :]
    return top * (1 - f)[:, None] + bottom * f[:, None]


def fractal(size, seed, octaves=5, base=4):
    total, amp, norm = np.zeros((size, size)), 1.0, 0.0
    for o in range(octaves):
        total += value_noise(size, base * 2 ** o, seed + o) * amp
        norm += amp
        amp *= 0.5
    return total / norm


def parchment(size=SIZE, seed=11):
    """Cream paper: fibrous noise, a few soft stains, edges a little darker and browner."""
    n = fractal(size, seed)
    fibre = value_noise(size, 96, seed + 40)
    yy, xx = np.mgrid[0:size, 0:size] / (size - 1)
    edge = np.minimum.reduce([xx, 1 - xx, yy, 1 - yy])
    darken = np.clip(1 - edge / 0.08, 0, 1) ** 2 * 0.22
    # blotches, not rings: soft patches whose edges wander with the noise
    stains = np.zeros((size, size))
    rng = np.random.default_rng(seed + 7)
    wobble = fractal(size, seed + 20, octaves=3, base=6)
    for _ in range(3):
        cx, cy, r = rng.random(), rng.random(), 0.10 + rng.random() * 0.15
        d = np.hypot(xx - cx, yy - cy) / r + (wobble - 0.5) * 0.9
        stains += np.clip(1 - d, 0, 1) ** 1.5 * 0.07
    shade = 0.93 - (n - 0.5) * 0.16 - (fibre - 0.5) * 0.05 - darken - stains
    base = np.array([0.87, 0.80, 0.64])
    brown = np.array([0.55, 0.40, 0.22])
    t = np.clip(darken * 2.5 + stains * 2.0, 0, 1)[..., None]
    rgb = (base * (1 - t) + brown * t) * shade[..., None] / 0.93
    return np.clip(rgb, 0, 1)


# DKS-45: each material comes with its height (for its normal map) as well as its colour. The wood is weathered oak in
# the brightness of the game's own house wood (its farmhouse walls and posts average a luminance of 69 to 79 of 255, a
# grey brown); before, our oak was a bright orange (95) and read as lit up beside them.
OAK = np.array([0.34, 0.29, 0.24])
WEATHERED = np.array([0.31, 0.30, 0.28])


def oak(size=SIZE, seed=23, contrast=1.0):
    """Tiling growth lines and pores, with longer features along the grain, greyed where it has weathered."""
    u = np.arange(size) / size
    warp = value_noise(size, 3, seed) * 1.8 + value_noise(size, 9, seed + 1) * 0.38
    rings = (np.cos(2 * np.pi * (u * 21 + warp)) * 0.5 + 0.5) ** 5
    fine = np.sin(2 * np.pi * (u * 86 + warp * 3.1)) * 0.5 + 0.5
    pores = value_noise(size, 112, seed + 3)
    stain = fractal(size, seed + 10, octaves=4, base=4)
    relief = (stain - 0.5) * 0.25 - rings * 0.20 + fine * 0.09 - np.maximum(0, pores - 0.67) * 0.28
    shade = 1 + relief * contrast
    weather = np.clip((fractal(size, seed + 20, octaves=3, base=3) - 0.35) * 1.4, 0, 1)[..., None] * 0.55
    rgb = (OAK * (1 - weather) + WEATHERED * weather) * shade[..., None]
    # the grooves of the grain are what the normal map raises: rings and pores sit lower
    height = -rings * 0.8 + fine * 0.3 - np.maximum(0, pores - 0.67) * 1.2
    return np.clip(rgb, 0, 1), height


def carved_board():
    # The mesh supplies the rim. The fallback face is the same weathered oak, its grain as clear as on the frame.
    return oak(seed=26, contrast=0.9)


def forged_iron(size=SIZE, seed=42):
    hammer = fractal(size, seed, octaves=5, base=7)
    pits = value_noise(size, 120, seed + 6)
    patina = value_noise(size, 6, seed + 7)
    shade = 0.75 + hammer * 0.36 + patina * 0.13 - np.maximum(0, pits - 0.68) * 0.38
    return shade[..., None] * np.array([0.31, 0.30, 0.28]), hammer - np.maximum(0, pits - 0.68) * 2.0


def leather(size=SIZE, seed=55):
    mottling = fractal(size, seed, octaves=4, base=5)
    pores = value_noise(size, 144, seed + 5)
    shade = 0.79 + mottling * 0.33 - np.maximum(0, pores - 0.68) * 0.35
    return shade[..., None] * np.array([0.29, 0.20, 0.14]), mottling * 0.6 - np.maximum(0, pores - 0.68) * 1.5


def paper(size=SIZE, seed=11):
    return parchment(size, seed), value_noise(size, 96, seed + 40) * 0.5


def normal_map(height, strength, specular):
    """A tangent-space normal map from a tiling height field, the specular mask in its alpha (the game reads how shiny
    a surface is from the normal map's alpha, 0 matte to 1 mirror: the game's wood is about 0.06, its iron 0.2).
    Before (DKS-45) every piece used the game's flat default_n.dds, whose alpha is 1: fully shiny everywhere."""
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
    n = np.stack([-dx, dy, np.ones_like(height)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    rgb = n * 0.5 + 0.5
    alpha = np.full(height.shape + (1,), specular)
    return np.concatenate([rgb, alpha], axis=-1)


def mips(rgb):
    levels = [rgb]
    while levels[-1].shape[0] > 1:
        a = levels[-1]
        levels.append((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) / 4)
    return levels


def write_dds(path, rgb):
    """DDS, uncompressed A8R8G8B8 (stored B, G, R, A), with mips."""
    levels = mips(rgb)
    h, w = rgb.shape[:2]
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x8 | 0x20000  # caps, height, width, pixelformat, pitch, mipmapcount
    header = struct.pack("<4sIIIIIII44x", b"DDS ", 124, flags, h, w, w * 4, 0, len(levels))
    pixel_format = struct.pack("<IIIIIIII", 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    caps = struct.pack("<IIII4x", 0x1000 | 0x8 | 0x400000, 0, 0, 0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(header + pixel_format + caps)
        for level in levels:
            px = (np.clip(level, 0, 1) * 255 + 0.5).astype(np.uint8)
            alpha = px[..., 3:4] if px.shape[2] == 4 else np.full(px.shape[:2] + (1,), 255, np.uint8)
            bgra = np.concatenate([px[..., 2::-1], alpha], axis=2)
            f.write(bgra.tobytes())


def write_png(path, rgb):
    px = (np.clip(rgb, 0, 1) * 255 + 0.5).astype(np.uint8)
    h, w = px.shape[:2]
    raw = b"".join(b"\0" + px[y].tobytes() for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


# name: (draw, how strongly the height shows in the normal map, specular mask). Each writes <name>.dds and <name>_n.dds.
# The masks follow the game's own: its house wood about 0.06, its iron 0.2. Only the iron keeps a soft sheen. The
# strengths give the wood the relief of the game's farmhouse walls (their normals lean about 13 degrees on average).
TEXTURES = {
    "poster": (paper, 1.5, 0.03),
    "plaque": (carved_board, 2.3, 0.06),
    "oak": (oak, 2.3, 0.06),
    "forged_iron": (forged_iron, 6.0, 0.20),
    "leather": (leather, 3.0, 0.08),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    parser.add_argument("--previews")
    args = parser.parse_args()
    for name, (draw, strength, specular) in TEXTURES.items():
        rgb, height = draw()
        folder = os.path.join(args.out, "textures", "DovahHubKeepsakes")
        write_dds(os.path.join(folder, f"{name}.dds"), rgb)
        write_dds(os.path.join(folder, f"{name}_n.dds"), normal_map(height, strength, specular))
        print(f"TEXTURE {name}: {os.path.join(folder, name + '.dds')} and {name}_n.dds (specular {specular})")
        if args.previews:
            write_png(os.path.join(args.previews, f"texture-{name}.png"), rgb)  # not {name}.png: the mesh previews use those names


if __name__ == "__main__":
    main()
