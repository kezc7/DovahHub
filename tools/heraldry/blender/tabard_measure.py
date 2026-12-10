"""Measures what the heraldic tabard (DHR-23, DHR-56) is worn over, and writes the numbers tabard_model.py builds it on.

    blender --background --factory-startup --python tools/blender/tabard_measure.py -- --out tools/blender/tabard_fit.json \\
        --female <body.nif> <outfit.nif> ... --male <body.nif> <outfit.nif> ...

Needs PyNifly (io_scene_nifly) enabled in Blender. The meshes are the game's bodies and outfits as BodySlide built them
(the body, clothes, light and heavy cuirasses), read at rest for their outline only: nothing of them is written but
numbers, rounded to a tenth of a unit, and never a vertex, a triangle or a texture.

For each sex, in columns across the body (|x| 0 to 17, a unit apart, the two sides as one), every two units of height
from 34 to 126: how far forward the furthest-forward point is, how far back the furthest-back, and the column's top.
Below 90 nothing outside |x| 18 counts, as the hands and forearms hang there. The belt's ring is the outline at the
waist (z 78 to 82), every 15 degrees round the body's centre line. The file names the outfits it was measured on.
An outfit given as upper:<path> counts only from the belt up: a dress's skirt is wider than the legs the tabard falls
over, and the tabard hangs over a skirt as it is.
"""

from __future__ import annotations

import argparse
import json
import math
import sys

import addon_utils
import bpy

COLUMNS = range(0, 18)       # |x|, a unit apart
ROWS = range(34, 128, 2)     # z
BELT_Z = (78.0, 82.0)
ARMS_BELOW = 90.0            # below this, only |x| <= 18 is the body (the arms hang outside it)


def points(path):
    upper = path.startswith("upper:")
    path = path[len("upper:"):] if upper else path
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    bpy.ops.import_scene.pynifly(filepath=path)
    bpy.context.view_layer.update()
    out = []
    for o in bpy.data.objects:
        if o.type != "MESH":
            continue
        m = o.matrix_world
        out.extend(tuple(m @ v.co) for v in o.data.vertices)
    return [p for p in out if (p[2] >= ARMS_BELOW or abs(p[0]) <= 18.0) and (not upper or p[2] >= BELT_Z[0])]


def profile(pts):
    """{x: {"front": [y per row or None], "back": [...], "top": z}} for the columns."""
    cols = {}
    for x in COLUMNS:
        near = [p for p in pts if abs(abs(p[0]) - x) <= 0.6]
        front, back = [], []
        for z in ROWS:
            band = [p[1] for p in near if abs(p[2] - z) <= 1.1]
            front.append(round(max(band), 1) if band else None)
            back.append(round(min(band), 1) if band else None)
        cols[str(x)] = {"front": front, "back": back, "top": round(max((p[2] for p in near), default=0.0), 1)}
    return cols


def ring(pts, centre_y):
    band = [p for p in pts if BELT_Z[0] <= p[2] <= BELT_Z[1]]
    out = []
    for k in range(24):
        a = 2 * math.pi * k / 24
        dx, dy = math.cos(a), math.sin(a)
        best = 0.0
        for p in band:
            rx, ry = p[0], p[1] - centre_y
            r = math.hypot(rx, ry)
            if r > 0 and (rx * dx + ry * dy) / r > math.cos(math.radians(7.5)):
                best = max(best, r)
        out.append(round(best, 1))
    return out


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--female", nargs="+", required=True)
    ap.add_argument("--male", nargs="+", required=True)
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    fit = {"columns": list(COLUMNS), "rows": list(ROWS), "belt_z": list(BELT_Z)}
    for sex, paths in (("female", args.female), ("male", args.male)):
        every, outfits = [], []
        for path in paths:
            pts = points(path)
            every.extend(pts)
            name = path.replace("\\", "/").split("/meshes/")[-1]
            outfits.append(name)
            print(f"MEASURED {sex} {name}: {len(pts)} points")
        centre_y = -2.0
        fit[sex] = {"all": profile(every), "ring_centre_y": centre_y, "ring": ring(every, centre_y), "outfits": outfits}
    with open(args.out, "w", newline="\r\n") as f:
        json.dump(fit, f, separators=(",", ":"))
        f.write("\n")
    print(f"WROTE {args.out}")


if __name__ == "__main__":
    main()
