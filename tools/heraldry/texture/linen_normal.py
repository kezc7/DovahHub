"""DHR-81: writes linen_n.dds, the cape's and tabard's cloth normal map: a fine linen weave with soft creases, so the
cloth catches the light as woven fabric does instead of shading flat like paper.

    python -I tools/texture/linen_normal.py <out.dds> [size] [linen|canvas]

DHR-82: "canvas" is the banners' cloth (canvas_n.dds): a coarser, deeper weave, like heavy wool or canvas, 128 thread
pairs across, matched to the 128 the DLL dyes into a banner's colours, and matter still (the moving flags in the
player's game keep their specular mask near 14 of 255).

Made from numbers alone (no image of anyone's), the same every time: a plain weave of threads, each thread a little
thicker or thinner along its length (the slubs real linen has), over a few broad, shallow creases. It tiles, so the
renderer's texture can sit on any UVs. The alpha is the specular mask, kept low: linen is matte.

An uncompressed 32-bit DDS (B8G8R8A8) with its mip chain, as the game reads it; the standard library only.
"""

import math
import random
import struct
import sys

# The weave is fine and faint: the texture spans the whole cape, so 0.4.44's 64 thread pairs across (8 pixels a pair at
# 512) were each half a unit wide in game, and the cloth read as knitwear, or ruled paper on the pale lining. Now 170
# pairs across a 1024 texture, a third as deep and half as steep: a woven grain up close, an even sheen further off.
PRESETS = {
    # THREAD: pixels per thread pair at 1024, across and down; WEAVE: the weave's height, in thread-heights; SLUB: how
    # much a thread's thickness wanders along it; CREASE: the creases' height (broad, so their slope stays small);
    # STRENGTH: how steep the bumps read; SPECULAR: alpha, the shine mask (matte)
    "linen": dict(THREAD=6, WEAVE=0.2, SLUB=0.35, CREASE=5.0, STRENGTH=1.1, SPECULAR=34),
    "canvas": dict(THREAD=8, WEAVE=0.5, SLUB=0.45, CREASE=4.0, STRENGTH=1.7, SPECULAR=14),
}
THREAD, WEAVE, SLUB, CREASE, STRENGTH, SPECULAR = (PRESETS["linen"][k] for k in ("THREAD", "WEAVE", "SLUB", "CREASE", "STRENGTH", "SPECULAR"))


def use(preset, size):
    """Set the weave's numbers for a preset; THREAD scales with the size so the thread count stays the same."""
    global THREAD, WEAVE, SLUB, CREASE, STRENGTH, SPECULAR
    p = PRESETS[preset]
    THREAD = max(2, p["THREAD"] * size // 1024)
    WEAVE, SLUB, CREASE, STRENGTH, SPECULAR = p["WEAVE"], p["SLUB"], p["CREASE"], p["STRENGTH"], p["SPECULAR"]


def heights(size, seed=81):
    rnd = random.Random(seed)
    threads = size // THREAD * 2
    # each thread's thickness along its length: a few low harmonics, so it tiles
    def wander():
        terms = [(k, rnd.uniform(0, 2 * math.pi), rnd.uniform(0.3, 1.0) / k) for k in range(1, 5)]
        return lambda t: sum(a * math.sin(2 * math.pi * k * t + p) for k, p, a in terms)
    warp = [wander() for _ in range(threads)]
    weft = [wander() for _ in range(threads)]
    creases = [(rnd.randint(1, 3), rnd.randint(-3, 3), rnd.uniform(0, 2 * math.pi), rnd.uniform(0.4, 1.0)) for _ in range(5)]
    h = [[0.0] * size for _ in range(size)]
    half = THREAD / 2
    for y in range(size):
        v = y / size
        for x in range(size):
            u = x / size
            i, j = int(x // half) % threads, int(y // half) % threads
            # a plain weave: over one, under one
            across = 0.5 - 0.5 * math.cos(2 * math.pi * (x % half) / half)  # the round of the thread across
            down = 0.5 - 0.5 * math.cos(2 * math.pi * (y % half) / half)
            warp_up = (i + j) % 2 == 0
            t_warp = across * (1 + SLUB * warp[i](v))
            t_weft = down * (1 + SLUB * weft[j](u))
            weave = max(t_warp, 0.6 * t_weft) if warp_up else max(t_weft, 0.6 * t_warp)
            crease = sum(a * math.sin(2 * math.pi * (fx * u + fy * v) + p) for fx, fy, p, a in creases)
            h[y][x] = WEAVE * weave + CREASE * crease / len(creases)
    return h


def normals(h):
    size = len(h)
    out = bytearray(size * size * 4)
    for y in range(size):
        for x in range(size):
            dx = (h[y][(x + 1) % size] - h[y][(x - 1) % size]) * 0.5 * STRENGTH
            dy = (h[(y + 1) % size][x] - h[(y - 1) % size][x]) * 0.5 * STRENGTH
            n = (-dx, -dy, 1.0)
            length = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2)
            r, g, b = (int(round((c / length * 0.5 + 0.5) * 255)) for c in n)
            k = (y * size + x) * 4
            out[k:k + 4] = bytes((b, g, r, SPECULAR))  # B8G8R8A8
    return out


def half_size(pixels, size):
    """The next mip: each 2x2 block averaged, its normal made unit length again."""
    small = size // 2
    out = bytearray(small * small * 4)
    for y in range(small):
        for x in range(small):
            acc = [0, 0, 0, 0]
            for oy in (0, 1):
                for ox in (0, 1):
                    k = ((2 * y + oy) * size + 2 * x + ox) * 4
                    for c in range(4):
                        acc[c] += pixels[k + c]
            b, g, r = ((acc[c] / 4) / 255 * 2 - 1 for c in range(3))
            length = math.sqrt(r * r + g * g + b * b) or 1.0
            k = (y * small + x) * 4
            out[k:k + 4] = bytes((int(round((b / length * 0.5 + 0.5) * 255)), int(round((g / length * 0.5 + 0.5) * 255)),
                                  int(round((r / length * 0.5 + 0.5) * 255)), acc[3] // 4))
    return out


def write_dds(path, size, levels):
    header = struct.pack("<4sIIIIIII44x", b"DDS ", 124, 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000, size, size, size * 4, 0, len(levels))
    pixel_format = struct.pack("<IIIIIIII", 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    caps = struct.pack("<IIIII", 0x1000 | 0x400000 | 0x8, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(header + pixel_format + caps)
        for level in levels:
            f.write(level)


def main():
    out = sys.argv[1]
    size = int(sys.argv[2]) if len(sys.argv) > 2 else 1024
    preset = sys.argv[3] if len(sys.argv) > 3 else "linen"
    if size < 16 or size & (size - 1):
        raise SystemExit("size must be a power of two, 16 or more")
    if preset not in PRESETS:
        raise SystemExit(f"preset must be one of {', '.join(PRESETS)}")
    use(preset, size)
    level = normals(heights(size))
    levels, s = [level], size
    while s > 1:
        level = half_size(level, s)
        s //= 2
        levels.append(level)
    write_dds(out, size, levels)
    print(f"{preset} normal map: {size}x{size}, {len(levels)} mips, {size // THREAD} thread pairs across -> {out}")


if __name__ == "__main__":
    main()
