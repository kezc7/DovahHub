"""Builds DovahHeraldry's heraldic tabard (DHR-23, DHR-56, DHR-57) from scratch and exports it as Skyrim SE NIFs and
its HDT-SMP physics.

    blender --background --factory-startup --python tools/blender/tabard_model.py -- --skeleton <XPMSE.nif> --out build/models

Needs PyNifly (io_scene_nifly) enabled in Blender, as cape_model.py does, and XPMSE.nif from the XP32 Maximum Skeleton
Special Extended modders resource (Team XPMSE: Groovtama, Bakafactory, Blabba, xp32), read for its bones' rest positions
only; nothing of it is written out but the bone names the tabard is skinned to.

A herald's tabard of our own: a front and a back panel from the shoulders to just above the knee, joined over the
shoulders by short caps round a neck opening, open at the sides, and belted at the waist. It is built on what it is
worn over (DHR-56): tabard_fit.json holds the outline of the game's bodies and of common outfits over them (clothes,
iron and steel cuirasses), measured by tabard_measure.py as numbers only. Bulkier armour (daedric, say) would stand
the whole tabard off every other outfit, so it is left out: there the armour shows through in places. The cloth lies
on that outline as cloth hangs: from the shoulders it rests on the chest and the back, falls straight from what stands
out (the bust, the shoulder blades) to the belt, which holds it in to the waist, and below the belt it falls over the
hips and thighs and flares a little to the hem in folds. It never wraps round the body's sides by more than a little.
There is a mesh for each sex, Tabard.nif and TabardF.nif, each on its own outline.

Skinning: the caps and the upper panels to Spine2 and the clavicles, the middle to Spine1 and Spine, then the pelvis,
blending below it into the thighs so the hem follows the legs; each column takes from both thighs by how far it is
from the centre line. The belt goes with the cloth at its height. No physics: the panels follow the bones.

Physics (DHR-57): TabardSMP.nif and TabardFSMP.nif are the same tabard with the cloth below the belt skinned instead to
XPMSSE's skirt bones, as the cape is to its cloak bones: each panel to its own chain (SkirtF or SkirtB, three bones
from the hips down) and, towards its edges, to the side chain there (SkirtL or SkirtR). The belt and everything above
it stay on the spine. With HDT-SMP, Tabard.xml makes those bones swing, each hanging from the one above and tied across
to its neighbours so a panel keeps its width, and the cloth collides with TabardBody, plain tubes of our own on the
pelvis, thighs and calves (hidden in the NIF), each a little inside the cloth at rest so the physics only pushes
when a leg moves into it. Without SMP the skirt bones would ride stiffly with the pelvis and the legs would come
through, so the DLL wears these meshes only when HDT-SMP is loaded.

The cloth is the shape TabardCloth: the front panel (with the front half of each cap) maps to the left half of a square
texture, the back panel to the right half, each panel's top at the caps' crest and its foot at the hem. Its inside,
seen through the open sides, is in the same shape, a little inset and facing in, with all its UVs on one spot below the
arms where the field shows (LINING_UV), so the one texture dresses both and the inside reads as the tabard's own cloth.
It ships with a plain dyed cloth; the DLL gives it the bearer's arms (the "tabard" texture kind). The belt
(TabardBelt) is the game's leather and its buckle (TabardBuckle) the game's iron, both named by path only.

Writes <out>/meshes/DovahHeraldry/Tabard.nif and TabardF.nif (worn), TabardSMP.nif, TabardFSMP.nif and Tabard.xml (worn
with HDT-SMP) and TabardFolded.nif (the item in the world).
tabard_preview.py renders them on the game's own bodies and outfits for review.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys

import addon_utils
import bmesh
import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh_detail import BRONZE, append_detail, solid_strip, tint_bronze

TABARD_TEXTURE = r"textures\DovahHeraldry\tabard.dds"
# The inside is the same cloth in the field's colour: all its UVs are one spot of the texture below the arms, where the
# field shows, so the inside of a panel seen through the open sides reads as the tabard's own cloth. The renderer's
# "tabard" kind keeps the field there (Render.cpp).
LINING_UV = (0.25, 0.9)
# DHR-81: the cloth's own normal map (tools/texture/linen_normal.py), a linen weave with soft creases, so it shades as
# woven fabric and not as flat paper
MATERIALS = {
    "Cloth": (TABARD_TEXTURE, r"textures\DovahHeraldry\linen_n.dds", (0.42, 0.14, 0.12, 1.0)),
    "Leather": (r"textures\clutter\common\leather01.dds", r"textures\clutter\common\leather01_n.dds", (0.25, 0.16, 0.1, 1.0)),
    "Iron": (r"textures\clutter\common\iron01.dds", r"textures\clutter\common\iron01_n.dds", (0.22, 0.22, 0.23, 1.0)),
    "Bronze": BRONZE,
}
PARTITION = "SBP_46_DRAGON_BLOODWINGR_OR_MOD_CHEST_PRIMARY"  # slot 46, the cloak slot, as the cape
MESHES = {"male": "Tabard.nif", "female": "TabardF.nif"}
SMP_MESHES = {"male": "TabardSMP.nif", "female": "TabardFSMP.nif"}  # with HDT-SMP the DLL wears these (DHR-57)
XML_PATH = r"Data\Meshes\DovahHeraldry\Tabard.xml"  # as the nif names it for HDT-SMP
UPDATE_FLAGS = "SELECTIVE_UPDATE | SELECTIVE_UPDATE_TRANSF | SELECTIVE_UPDATE_CONTR | NO_ANIM_SYNC_S"

# XPMSSE's skirt chains, three bones each from the hips down, with their heads' heights at rest (checked against the
# skeleton on export); the side chains' names as Blender shows them, the nif's are SkirtLBone01 and so on
CHAINS = {
    "front": (("SkirtFBone01", 74.6), ("SkirtFBone02", 61.7), ("SkirtFBone03", 48.8)),
    "back": (("SkirtBBone01", 77.9), ("SkirtBBone02", 65.1), ("SkirtBBone03", 52.3)),
    "left": (("SkirtBone01.L", 76.2), ("SkirtBone02.L", 63.5), ("SkirtBone03.L", 50.6)),
    "right": (("SkirtBone01.R", 76.2), ("SkirtBone02.R", 63.5), ("SkirtBone03.R", 50.6)),
}
CHAIN_FROM, CHAIN_FULL = 78.5, 71.0  # the chains' share starts under the belt and is whole from the hips down
CHAIN_BLEND = 3.0                    # at each joint, this far either side, the cloth blends from one bone to the next
SIDE_SHARE = 0.45                    # at a panel's edge, how much of it goes to the side chain
BODY_CLEAR = 3.4                     # how far inside the cloth the collision body stays at rest (both margins, the cloth's
                                     # thickness and a little; margins 1.5 and 1, the inside 0.8 in)

COLS = 24                 # across each panel
FRONT_ROWS = BACK_ROWS = 40
CAP_ROWS = 16             # over the shoulder, front edge to back edge (the crest is the middle row)
HEM_Z = 40.0              # just above the knee: the knee joint (NPC Calf) is at z 33.5
NECK = 7.0                # the neck opening's half width
SHOULDER_Z = 112.0        # where the panels meet the caps at the neck opening's sides
CAP_HALF = 9.0            # about the length of half a cap, front edge to crest, for the texture's scale

MARGIN = 0.9              # how far the cloth stands off the outline it's built on
# DHR-81: the panels stand this much further off from the chest down, for armour bulkier than the measured iron and
# steel (plates, a pouch on the belt came through); none at the shoulder caps, where it rests, blending in below them
STANDOFF, STANDOFF_FULL, STANDOFF_NONE = 2.0, 100.0, 110.0
THICKNESS = 0.8           # thickness of the lined cloth, including its closed edges
BELT_Z = 80.0             # the belt's middle, at the waist
BELT_HALF = 1.3           # half its height
BELT_OUT = 0.45           # how far it stands off the cloth under it
WRAP_MAX = 2.5            # the most a panel's side curves back from its middle, towards the body
FLARE = 2.6               # how far the panels spread from the belt to the hem, beyond what they fall over
FIT = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "tabard_fit.json")))

# each panel's half width, from the top down: narrower for the female outline, gathered a little at the belt
HALF_WIDTH = {
    "male": [(116, 14.0), (104, 14.5), (90, 14.4), (80, 13.4), (70, 15.0), (40, 17.2)],
    "female": [(116, 12.5), (104, 13.0), (90, 12.9), (80, 11.9), (70, 13.5), (40, 15.7)],
}


def lerp_table(table, z):
    """Linear in a table of (z, value) from the top down."""
    if z >= table[0][0]:
        return table[0][1]
    for (z0, v0), (z1, v1) in zip(table, table[1:]):
        if z0 >= z >= z1:
            t = (z0 - z) / (z0 - z1)
            return v0 + (v1 - v0) * t
    return table[-1][1]


def smoothstep(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def upper_hull(points):
    """The upper hull of (t, y) points (the least concave function over them), as a sorted list of its corners."""
    pts = sorted(set(points))
    hull = []
    for p in pts:
        while len(hull) >= 2 and (hull[-1][0] - hull[-2][0]) * (p[1] - hull[-2][1]) - (hull[-1][1] - hull[-2][1]) * (p[0] - hull[-2][0]) >= 0:
            hull.pop()
        hull.append(p)
    return hull


def along(hull, t):
    """The hull's value at t, flat beyond its ends."""
    if t <= hull[0][0]:
        return hull[0][1]
    for (t0, y0), (t1, y1) in zip(hull, hull[1:]):
        if t0 <= t <= t1:
            return y0 + (y1 - y0) * (t - t0) / (t1 - t0) if t1 > t0 else max(y0, y1)
    return hull[-1][1]


class Drape:
    """Where a panel's cloth lies for one sex, front or back: how far out (forward for the front, back for the back) at
    each column |x| and height z, as cloth hangs over the measured outline."""

    def __init__(self, sex, front):
        self.xs = FIT["columns"]
        self.zs = FIT["rows"]
        sign = 1.0 if front else -1.0
        cols = FIT[sex]["all"]
        # the outline, outward positive, with the margin; None where nothing was measured. A lone point standing out
        # from the two heights either side of it (a buckle's edge, a stray vertex) is taken down to the larger of them.
        def standoff(z):
            base = STANDOFF * smoothstep((STANDOFF_NONE - z) / (STANDOFF_NONE - STANDOFF_FULL))
            # Extra upper-back clearance over heavy rear pauldron blades (z 98..110), and a slight waist cinch at the belt.
            pauldron = (1.15 if not front else 0.0) * smoothstep((z - 94.0) / 6.0) * (1.0 - smoothstep((z - 107.0) / 5.0))
            cinch = 0.45 * (1.0 - smoothstep(abs(z - BELT_Z) / 7.5))
            return max(0.0, base + pauldron - cinch)

        raw = {x: [None if v is None else sign * v + MARGIN + standoff(z) for v, z in zip(cols[str(x)]["front" if front else "back"], self.zs)]
               for x in self.xs}
        self.raw = {x: self.despike(raw[x]) for x in self.xs}
        out = {x: self.column(self.raw[x]) for x in self.xs}
        for _ in range(2):
            out = self.across(out)
            out = {x: self.column(out[x], keep=self.raw[x]) for x in self.xs}
        self.out = out

    @staticmethod
    def despike(values):
        out = list(values)
        for i in range(1, len(values) - 1):
            a, v, b = values[i - 1], values[i], values[i + 1]
            if v is not None and a is not None and b is not None and v > max(a, b) + 1.0:
                out[i] = max(a, b)
        return out

    def column(self, values, keep=None):
        """Down one column: over the belt, the hull from the shoulders to the belt (straight from what stands out to the
        belt); under it, from the belt the hull of what's below, and never back in going down (cloth hangs)."""
        keep = keep or values
        zs = self.zs
        # the panels lie on the outline below the shoulder line; above it the caps go over the shoulders
        known = [(z, max(v, k if k is not None else v)) for z, v, k in zip(zs, values, keep) if v is not None and z <= SHOULDER_Z - 2]
        if not known:
            return list(values)
        near_belt = [v for z, v in known if abs(z - BELT_Z) <= 2.1]
        belt = max(near_belt) if near_belt else max(v for _, v in known)
        above = upper_hull([(z, v) for z, v in known if z > BELT_Z] + [(BELT_Z, belt)])
        below = upper_hull([(z, v) for z, v in known if HEM_Z - 4 <= z < BELT_Z] + [(BELT_Z, belt)])
        result = []
        for z in zs:
            result.append(along(above, z) if z >= BELT_Z else along(below, z))
        # hanging: going down from the belt, the cloth stays as far out as anything above it
        top = zs.index(min((z for z in zs if z >= BELT_Z), key=lambda z: z - BELT_Z))
        for i in range(top - 1, -1, -1):
            result[i] = max(result[i], result[i + 1])
        return result

    def across(self, out):
        """Across each row: the hull over both sides (the cloth bridges the hollows between), its sides curving back no
        more than WRAP_MAX at the panel's edge."""
        res = {x: list(v) for x, v in out.items()}
        for i, _ in enumerate(self.zs):
            pts = [(s * x, out[x][i]) for x in self.xs for s in (-1, 1) if out[x][i] is not None]
            if not pts:
                continue
            hull = upper_hull(pts)
            peak = max(y for _, y in pts)
            for x in self.xs:
                res[x][i] = max(along(hull, x), peak - WRAP_MAX * (x / 14.0) ** 2)
        return res

    def at(self, x, z):
        x = min(abs(x), self.xs[-1])
        z = min(max(z, self.zs[0]), self.zs[-1])
        xi = min(int(x), len(self.xs) - 2)
        zi = min(max(0, int((z - self.zs[0]) // 2)), len(self.zs) - 2)
        tx, tz = x - self.xs[xi], (z - self.zs[zi]) / 2
        g = lambda a, b: self.out[self.xs[a]][b]  # noqa: E731
        return (g(xi, zi) * (1 - tx) + g(xi + 1, zi) * tx) * (1 - tz) + (g(xi, zi + 1) * (1 - tx) + g(xi + 1, zi + 1) * tx) * tz


class Tabard:
    """The tabard's shape for one sex."""

    def __init__(self, sex, smp=False):
        self.sex, self.smp = sex, smp
        self.front = Drape(sex, True)
        self.back = Drape(sex, False)
        self.half_width = HALF_WIDTH[sex]
        cols = FIT[sex]["all"]
        tops = {int(x): c["top"] for x, c in cols.items()}
        self.tops = {x: max(tops.get(x + d, 0) for d in (-1, 0, 1)) for x in tops}

    def hw(self, z):
        return lerp_table(self.half_width, z)

    def top_hw(self):
        return self.half_width[0][1]

    def front_top(self, x):
        """The front panel's top edge: a smooth U-scoop neckline; beyond the opening, sloping gently down the shoulder."""
        a = abs(x)
        if a < NECK:
            u = a / NECK
            return SHOULDER_Z - 3.2 * (1.0 - u * u) ** 1.35
        t = (a - NECK) / max(1.0, self.top_hw() - NECK)
        return SHOULDER_Z - 2.1 * (t ** 1.25)

    def back_top(self, x):
        a = abs(x)
        if a < NECK:
            u = a / NECK
            return SHOULDER_Z - 1.1 * (1.0 - u * u) ** 1.35
        t = (a - NECK) / max(1.0, self.top_hw() - NECK)
        return SHOULDER_Z - 2.1 * (t ** 1.25)

    @staticmethod
    def fold_wave(side, z, front):
        phase = 0.35 if front else 1.2
        if z < BELT_Z:
            t = min(1.0, (BELT_Z - z) / (BELT_Z - HEM_Z))
            return 0.50 + 0.34 * math.cos(side * math.pi * 3.5 + phase + 0.75 * t) + 0.16 * math.sin(side * 8.5 - 0.5 * t)
        return 0.5 + 0.5 * math.cos(side * math.pi * 3.5 + phase)

    @staticmethod
    def folds(side, z, front):
        """Outward only: soft gathers into the belt from above, and folds below it, deeper towards the hem and clear of
        underlying armour skirts."""
        phase = 0.35 if front else 1.2
        if z < BELT_Z:
            t = min(1.0, (BELT_Z - z) / (BELT_Z - HEM_Z))
            depth = 0.85 + 3.4 * t ** 1.12
            wave = Tabard.fold_wave(side, z, front)
            # Keep a positive base clearance in the fold troughs so underlying armour skirts never poke through.
            return depth * (0.28 + 0.72 * wave) + FLARE * (t ** 1.15)
        gather = 0.95 * (1.0 - smoothstep((z - BELT_Z) / 13.0))
        drape = smoothstep((z - 89.0) / 14.0) * (1.0 - smoothstep((z - 104.0) / 8.0))
        return gather * (0.5 + 0.5 * math.cos(side * math.pi * 3.5 + phase)) + drape * (0.4 + 0.4 * math.sin(side * 6 + phase))

    def hem(self, side, front):
        """The hem: raised at the sides, with a subtle medieval rider's split notch at the centre and wave under each fold."""
        phase = 0.35 if front else 1.2
        split = 2.4 * max(0.0, 1.0 - (abs(side) / 0.22) ** 1.6)
        return HEM_Z + 3.2 * (abs(side) ** 1.2) + split - 1.55 * (0.5 + 0.5 * math.cos(side * math.pi * 3.5 + phase + 0.75))

    def panel_point(self, side, z, front):
        """A point on the front (or back) panel: side runs -1 (the bearer's left, -X) to 1, at height z."""
        x = side * self.hw(z)
        drape = self.front if front else self.back
        out = drape.at(x, z) + self.folds(side, z, front)
        return Vector((x, out if front else -out, z))

    def crest(self, x):
        """The caps' crest over the shoulder at column x: sloping gently outward while clearing the inner pauldron ridge."""
        a = max(NECK, min(abs(x), self.top_hw()))
        t = (a - NECK) / max(1.0, self.top_hw() - NECK)
        inner_z = 117.9 if self.sex == "male" else 115.9
        outer_z = 116.9 if self.sex == "male" else 114.9
        z = inner_z - (inner_z - outer_z) * (t ** 1.15)
        y = (self.front.at(x, SHOULDER_Z - 2) - self.back.at(x, SHOULDER_Z - 2)) * 0.5
        return Vector((x, y, z))


def panel_v(z, hem=HEM_Z):
    """Down the panel's half of the texture: 0 at the caps' crest, 1 at the hem."""
    if z < BELT_Z:
        # Keep the belt line at its existing UV height, and take the hem trim to the cloth's curved edge.
        z = BELT_Z - (BELT_Z - HEM_Z) * (BELT_Z - z) / (BELT_Z - hem)
    return (CAP_HALF + SHOULDER_Z - z) / (CAP_HALF + SHOULDER_Z - HEM_Z)


def tex_u(side, front):
    """The front shows as seen from the front: the bearer's right (+X) on the left of its half. The back as from behind."""
    return (1 - side) / 4 if front else 0.5 + (side + 1) / 4


def along_chain(chain, z):
    """The bones of one skirt chain for height z: each bone from its head down to the next one's, blended at the joints;
    the top bone takes all above it, the last all below."""
    out = []
    for k, (name, head) in enumerate(chain):
        up = 1.0 if k == 0 else smoothstep((head + CHAIN_BLEND - z) / (2 * CHAIN_BLEND))
        down = 1.0 if k == len(chain) - 1 else smoothstep((z - chain[k + 1][1] + CHAIN_BLEND) / (2 * CHAIN_BLEND))
        if up * down > 1e-4:
            out.append((name, up * down))
    return out


def weights(p: Vector, smp=False):
    """The bones and weights for a point on the tabard; with smp, the cloth below the belt on the skirt chains."""
    x, z = p.x, p.z
    out = {}

    def add(name, w):
        if w > 0:
            out[name] = out.get(name, 0.0) + w

    if z >= 95:
        clav = min(1.0, max(0.0, (abs(x) - 8.0) / 6.0)) * 0.5 * min(1.0, max(0.0, (z - 100.0) / 10.0))
        add("NPC Spine2", 1 - clav)
        add("NPC Clavicle.L" if x < 0 else "NPC Clavicle.R", clav)
    elif z >= 86:
        t = (95 - z) / 9
        add("NPC Spine2", 1 - t)
        add("NPC Spine1", t)
    elif z >= 77:
        t = (86 - z) / 9
        add("NPC Spine1", 1 - t)
        add("NPC Spine", t)
    elif z >= 68:
        t = (77 - z) / 9
        add("NPC Spine", 1 - t)
        add("NPC Pelvis", t)
    else:
        add("NPC Pelvis", 1.0)
    if smp:
        # below the belt, the panel's own chain, and towards its edges the side chain there
        share = smoothstep((CHAIN_FROM - z) / (CHAIN_FROM - CHAIN_FULL))
        if share > 0:
            for name in out:
                out[name] *= 1 - share
            side = SIDE_SHARE * min(1.0, abs(x) / 15.0) ** 2
            own = CHAINS["front" if p.y > -1.3 else "back"]  # -1.3: the side chains' line, between the panels
            for chain, w in ((own, 1 - side), (CHAINS["left" if x < 0 else "right"], side)):
                for name, bw in along_chain(chain, z):
                    add(name, share * w * bw)
        total = sum(out.values())
        return {name: w / total for name, w in out.items() if w > 1e-4}
    # from the hips down the cloth follows the legs, part of the way, as cloth hanging from the hips does: each column
    # from both thighs by how far it is from the centre line
    legs = LEG_FOLLOW * smoothstep((LEG_TOP - z) / (LEG_TOP - LEG_FULL))
    if legs > 0:
        for name in out:
            out[name] *= 1 - legs
        right = smoothstep((x + LEG_SPREAD) / (2 * LEG_SPREAD))  # 0: wholly the left thigh, 1: the right
        add("NPC Thigh.L", legs * (1 - right))
        add("NPC Thigh.R", legs * right)
    total = sum(out.values())
    return {name: w / total for name, w in out.items() if w > 1e-4}


LEG_FOLLOW = 0.9         # how much of the thighs' swing the cloth below the hips takes
LEG_TOP, LEG_FULL = 76.0, 50.0  # the legs' share starts just above the hips and is whole from mid-thigh down
LEG_SPREAD = 6.0                  # across the centre, this far either side, the hem blends from one thigh to the other


class Shape:
    """One skinned shape as plain lists, made into a Blender mesh at the end."""

    def __init__(self, name, material):
        self.name, self.material = name, material
        self.verts, self.faces, self.groups, self.shades = [], [], [], []

    def vert(self, co, groups, shade=1.0):
        self.verts.append(tuple(co))
        self.groups.append(groups)
        self.shades.append(shade)
        return len(self.verts) - 1


def build_grid(tab: Tabard):
    """The tabard's surface as patches of points with their UVs: the front panel, the front half of each cap, the back
    half of each cap and the back panel. A patch is rows of (point, uv) from the top down across columns -1 to 1."""
    sides = [2 * c / COLS - 1 for c in range(COLS + 1)]
    top_hw = tab.top_hw()
    patches = []
    # the panels: from their top edge down to the hem, rows a little closer near the top, where they curve most
    for front, rows, top in ((True, FRONT_ROWS, tab.front_top), (False, BACK_ROWS, tab.back_top)):
        grid = []
        for r in range(rows + 1):
            row = []
            for s in sides:
                zt = top(s * top_hw)
                zh = tab.hem(s, front)
                z = zt - (zt - zh) * (r / rows) ** 1.1
                row.append((tab.panel_point(s, z, front), (tex_u(s, front), panel_v(z, zh))))
            grid.append(row)
        patches.append(("front" if front else "back", grid, list(range(COLS))))
    # the caps: from the front panel's top edge up over the crest on the shoulder and down to the back's, outside the
    # opening; a curve through the crest, lifted where it would come nearer the outline than the margin
    outer = [c for c in range(COLS) if abs(sides[c]) >= NECK / top_hw - 1e-6 and abs(sides[c + 1]) >= NECK / top_hw - 1e-6]
    half = CAP_ROWS // 2
    for front in (True, False):
        grid = []
        for k in range(half + 1):
            row = []
            for s in sides:
                x = s * top_hw
                f = tab.panel_point(s, tab.front_top(x), True)
                b = tab.panel_point(s, tab.back_top(x), False)
                pk = tab.crest(x)
                ctrl = 2 * pk - (f + b) / 2
                t = 0.5 * k / half if front else 1 - 0.5 * k / half  # t 0 at the front edge, 1 at the back edge
                p = (1 - t) ** 2 * f + 2 * (1 - t) * t * ctrl + t * t * b
                # Fade clearance into the panel's exact edge so the layers meet at the shoulder seam.
                p = p.lerp(clear_cap(tab, p), smoothstep(min(t, 1 - t) / 0.19))
                end_v = panel_v(tab.front_top(x) if front else tab.back_top(x))
                v = end_v * (1 - k / half)  # 0 at the crest, end_v at the panel's edge
                row.append((p, (tex_u(s, front), v)))
            grid.append(row)
        if front:
            grid.reverse()
        patches.append(("cap-front" if front else "cap-back", grid, outer))
    return patches


def clear_cap(tab: Tabard, p: Vector):
    """Lift the cap over the measured shoulder with a gradual falloff outside the armour, capped by the natural shoulder
    slope so outer pauldron flanges cannot raise the cap into horns."""
    column = min(abs(p.x), max(tab.tops))
    lower = min(int(column), max(tab.tops) - 1)
    cap_ceiling = tab.crest(p.x).z + 0.6

    def lift_at(x):
        cols = FIT[tab.sex]["all"][str(x)]
        lift = 0.0
        for z, f, b in zip(FIT["rows"], cols["front"], cols["back"]):
            z_capped = min(z, cap_ceiling - MARGIN)
            if f is None or b is None or z_capped + MARGIN <= p.z:
                continue
            distance = max(b - p.y, p.y - f, 0.0)
            lift = max(lift, (z_capped + MARGIN - p.z) * (1.0 - smoothstep((distance - MARGIN) / 2.0)))
        return lift

    t = column - lower
    lift = (1 - t) * lift_at(lower) + t * lift_at(lower + 1)
    return p + Vector((0, 0, lift))


def tabard_shade(tab: Tabard, p: Vector, outward: bool) -> float:
    """Per-vertex ambient occlusion in the skirt pleats, under the waist belt, and on the inner lining."""
    front = p.y >= -1.3
    hw = max(1.0, tab.hw(p.z))
    side = max(-1.0, min(1.0, p.x / hw))
    wave = Tabard.fold_wave(side, p.z, front)
    belt_Pinch = 0.11 * (1.0 - smoothstep(abs(p.z - BELT_Z) / 4.2))
    if p.z < BELT_Z:
        t = min(1.0, (BELT_Z - p.z) / (BELT_Z - HEM_Z))
        fold_ao = 0.16 * (1.0 - wave) * smoothstep(t / 0.18)
    else:
        gather = 1.0 - smoothstep((p.z - BELT_Z) / 11.0)
        fold_ao = 0.07 * (1.0 - wave) * gather
    if outward:
        return min(1.0, max(0.78, 1.0 - belt_Pinch - fold_ao))
    return min(0.92, max(0.74, 0.88 - 0.5 * belt_Pinch - 0.5 * fold_ao))


def build_cloth(tab: Tabard):
    cloth = Shape("TabardCloth", "Cloth")
    vertices = {}
    edges = {}

    def centre_axis(p):
        return Vector((0.0, -2.0, min(p.z, 100.0)))

    def pair(p, uv):
        key = (tuple(round(co, 4) for co in p), uv)
        if key not in vertices:
            inward = (centre_axis(p) - p).normalized()
            skin = weights(p, tab.smp)
            s_out = tabard_shade(tab, p, True)
            s_in = tabard_shade(tab, p, False)
            vertices[key] = (cloth.vert(p, skin, s_out), cloth.vert(p + inward * THICKNESS, skin, s_in))
        return vertices[key]

    for _, grid, cols in build_grid(tab):
        for r in range(len(grid) - 1):
            for c in cols:
                corners = [grid[a][b] for a, b in ((r, c), (r, c + 1), (r + 1, c + 1), (r + 1, c))]
                pts = [p for p, _ in corners]
                normal = (pts[1] - pts[0]).cross(pts[3] - pts[0])
                if normal.dot(sum(pts, Vector()) / 4 - centre_axis(pts[0])) < 0:
                    corners.reverse()
                outer, inner = zip(*(pair(p, uv) for p, uv in corners))
                uvs = [(u, 1 - v) for _, (u, v) in corners]
                cloth.faces.append((outer, uvs))
                cloth.faces.append((inner[::-1], [(LINING_UV[0], 1 - LINING_UV[1])] * 4))
                for a in range(4):
                    b = (a + 1) % 4
                    # Texture seams can use different vertices at the same position. Only the open edges need a hem.
                    edge = tuple(sorted(tuple(round(x, 4) for x in corners[i][0]) for i in (a, b)))
                    if edge in edges:
                        del edges[edge]
                    else:
                        edges[edge] = ((outer[b], outer[a], inner[a], inner[b]), (uvs[b], uvs[a], uvs[a], uvs[b]))
    cloth.faces.extend(edges.values())
    return cloth


def belt_ring(tab: Tabard, n=48):
    """The belt's outline round the waist: the measured ring, smoothed, with the margin, and over the cloth where the
    panels are."""
    ring = FIT[tab.sex]["ring"]
    cy = FIT[tab.sex]["ring_centre_y"]
    k = len(ring)
    med = [sorted((ring[(i - 1) % k], ring[i], ring[(i + 1) % k]))[1] for i in range(k)]
    smooth = [(med[(i - 1) % k] + 2 * med[i] + med[(i + 1) % k]) / 4 for i in range(k)]
    hw = tab.hw(BELT_Z)
    pts = []
    for j in range(n):
        a = 2 * math.pi * j / n
        f = a / (2 * math.pi) * k
        i0 = int(f) % k
        r = smooth[i0] * (1 - (f - int(f))) + smooth[(i0 + 1) % k] * (f - int(f)) + MARGIN + BELT_OUT
        x, y = r * math.cos(a), cy + r * math.sin(a)
        if abs(x) <= hw:
            side = x / hw
            if y > cy:
                y = max(y, tab.panel_point(side, BELT_Z, True).y + BELT_OUT)
            else:
                y = min(y, tab.panel_point(side, BELT_Z, False).y - BELT_OUT)
        else:
            # Hug the open side gap between front and back panels snugly to the waist.
            t_side = smoothstep((abs(x) - hw) / 2.5)
            x *= 1.0 - 0.07 * t_side
        pts.append(Vector((x, y, 0.0)))
    return pts


def build_belt(tab: Tabard):
    """The belt: a leather band round the waist over the cloth, and an iron buckle at the front."""
    belt = Shape("TabardBelt", "Leather")
    ring = belt_ring(tab)
    n = len(ring)
    centre = Vector((0.0, FIT[tab.sex]["ring_centre_y"], 0.0))
    lo, hi = BELT_Z - BELT_HALF, BELT_Z + BELT_HALF
    layers = []
    for inset, z in ((0.0, lo), (0.0, hi), (0.3, hi), (0.3, lo)):  # outer bottom, outer top, inner top, inner bottom
        layer = []
        for j, p in enumerate(ring):
            q = p - (p - centre).normalized() * inset
            q.z = z
            layer.append(belt.vert(q, weights(q)))
        layers.append(layer)
    length = sum((ring[(j + 1) % n] - ring[j]).length for j in range(n))
    run = 0.0
    for j in range(n):
        j1 = (j + 1) % n
        seg = (ring[j1] - ring[j]).length
        u0, u1 = run / 24.0, (run + seg) / 24.0  # the leather's texture every 24 units round
        run += seg
        for a, b, v0, v1 in ((0, 1, 0.0, 0.11), (1, 2, 0.11, 0.13), (2, 3, 0.13, 0.24), (3, 0, 0.24, 0.26)):
            belt.faces.append(([layers[a][j], layers[a][j1], layers[b][j1], layers[b][j]], [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]))
    del length
    buckle = Shape("TabardBuckle", "Iron")
    front = max(ring, key=lambda p: p.y)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector((3.4, 0.5, 3.4)), verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector((0.0, front.y + 0.2, BELT_Z)), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.18, segments=2, affect="EDGES")
    vid = {v.index: buckle.vert(v.co, weights(v.co)) for v in bm.verts}
    for f in bm.faces:
        buckle.faces.append(([vid[v.index] for v in f.verts], [(0.5 + v.co.x / 8, 0.5 + (v.co.z - BELT_Z) / 8) for v in f.verts]))
    bm.free()
    keepers = Shape("TabardKeepers", "Bronze")
    for x in (-2.18, 2.18):
        bm = bmesh.new()
        sections = []
        for i in range(12):
            a = 2 * math.pi * i / 12
            sections.append(tuple((x + dx, front.y - 0.18 + 0.58 * math.cos(a) * scale,
                                   BELT_Z + 1.54 * math.sin(a) * scale)
                                  for dx, scale in ((-0.17, 0.90), (0.17, 0.90), (0.17, 1.12), (-0.17, 1.12))))
        solid_strip(bm, sections, closed=True)
        append_detail(keepers, bm, weights, (0, 2))
    return belt, buckle, keepers


def build_body(bones, cloth: Shape):
    """TabardBody: what the cloth collides with under SMP (DHR-57). Plain tubes on the pelvis, the thighs and the calves,
    tapering as a leg does (LEG_TUBES), each made narrower if it would come nearer the cloth at rest than BODY_CLEAR, so
    the physics only pushes when a leg moves into the cloth. Returns the shape and each tube's radii, for the log."""
    body = Shape("TabardBody", None)
    pts = [Vector(v) for v in cloth.verts]
    tubes = [("pelvis", Vector((0.0, -1.0, 60.0)), Vector((0.0, -1.0, 77.0)), "NPC Pelvis", 9.0, 9.0)]
    for s in ("L", "R"):
        for name, (top, top_dz, foot, foot_dz, ra, rb) in LEG_TUBES.items():
            tubes.append((f"{name} {s}", bones[f"{top}.{s}"] + Vector((0, 0, top_dz)), bones[f"{foot}.{s}"] + Vector((0, 0, foot_dz)), f"{top}.{s}", ra, rb))
    radii = {}
    for name, a, b, bone, ra, rb in tubes:
        near = min(seg_distance(p, a, b, ra, rb) for p in pts)
        shrink = max(0.0, BODY_CLEAR - near)
        ra, rb = max(2.5, ra - shrink), max(2.5, rb - shrink)
        radii[name] = f"{ra:.1f}-{rb:.1f} ({near + shrink:.1f} clear)"
        tube(body, a, b, ra, rb, bone)
    return body, radii


# the leg tubes: from a bone's head (raised or lowered) to the next one's, with their radii there; about a leg's own
# size (narrower at the knee and the ankle), so the cloth isn't pushed further than the leg itself would push it
LEG_TUBES = {"thigh": ("NPC Thigh", -4.0, "NPC Calf", 0.0, 7.0, 5.0), "calf": ("NPC Calf", 0.0, "NPC Foot", 4.0, 5.0, 3.5)}


def seg_distance(p: Vector, a: Vector, b: Vector, ra=0.0, rb=0.0):
    """How far p is from the segment a-b, less the tube's radius there (ra at a to rb at b)."""
    ab = b - a
    t = min(1.0, max(0.0, (p - a).dot(ab) / ab.length_squared))
    return (p - (a + ab * t)).length - (ra + (rb - ra) * t)


def tube(shape: Shape, a: Vector, b: Vector, ra, rb, bone, segments=14):
    """A closed tube from a (radius ra) to b (radius rb), all on one bone, its faces turned outward (SMP's per-triangle
    collision pushes along their normals)."""
    n = (b - a).normalized()
    u = n.orthogonal().normalized()
    v = n.cross(u)
    rings = [[shape.vert(end + (u * math.cos(2 * math.pi * i / segments) + v * math.sin(2 * math.pi * i / segments)) * r, {bone: 1.0})
              for i in range(segments)] for end, r in ((a, ra), (b, rb))]
    caps = [shape.vert(a - n * ra * 0.5, {bone: 1.0}), shape.vert(b + n * rb * 0.5, {bone: 1.0})]
    faces = []
    for i in range(segments):
        j = (i + 1) % segments
        faces.append([rings[0][i], rings[0][j], rings[1][j], rings[1][i]])
        faces.append([caps[0], rings[0][j], rings[0][i]])
        faces.append([caps[1], rings[1][i], rings[1][j]])
    for f in faces:
        q = [Vector(shape.verts[k]) for k in f]
        centre = sum(q, Vector()) / len(q)
        normal = (q[1] - q[0]).cross(q[2] - q[0])
        t = min(1.0, max(0.0, (centre - a).dot(b - a) / (b - a).length_squared))
        if normal.dot(centre - (a + (b - a) * t)) < 0:
            f.reverse()
        shape.faces.append((f, None))


def build_folded():
    """The tabard lying folded, for the world: a soft flat bundle in its own plain cloth."""
    shape = Shape("TabardFolded", "Cloth")
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector((28, 20, 4)), verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector((0, 0, 2.0)), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=1.4, segments=3, affect="EDGES")
    bm.normal_update()
    vid = {}
    for v in bm.verts:
        vid[v.index] = shape.vert(v.co, {})
    for f in bm.faces:
        n = f.normal
        ax = max(range(3), key=lambda i: abs(n[i]))
        a, b = [(1, 2), (0, 2), (0, 1)][ax]
        # the top shows the front panel's upper middle, where the arms are; the rest the field
        shape.faces.append(([vid[v.index] for v in f.verts], [(0.25 + v.co[a] / 120, 0.75 + v.co[b] / 120) for v in f.verts]))
    bm.free()
    return shape


def make_material(name):
    diffuse, normal, colour = MATERIALS[name]
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = colour
    mat["BS_Shader_Block_Name"] = "BSLightingShaderProperty"
    mat["BSShaderTextureSet_Diffuse"] = diffuse
    mat["BSShaderTextureSet_Normal"] = normal
    if name == "Cloth":
        from io_scene_nifly.nif import pyn_props

        pyn_props.set_group(mat, "pyn_shader", Glossiness=8.0, Spec_Str=0.08)
    return mat


def to_object(shape: Shape, arma=None, smooth=True):
    mesh = bpy.data.meshes.new(shape.name)
    mesh.from_pydata(shape.verts, [], [f for f, _ in shape.faces])
    mesh.update()
    layer = mesh.uv_layers.new(name="UVMap")
    for poly, (_, uvs) in zip(mesh.polygons, shape.faces):
        poly.use_smooth = smooth
        for k in range(poly.loop_total):
            layer.data[poly.loop_start + k].uv = uvs[k] if uvs else (0.0, 0.0)
    if shape.material:
        mesh.materials.append(make_material(shape.material))
    if shape.material == "Bronze":
        tint_bronze(mesh)
    elif shape.name == "TabardCloth" and shape.shades:
        colors = mesh.color_attributes.new(name="VERTEX_COLOR", type="FLOAT_COLOR", domain="POINT")
        for item, s in zip(colors.data, shape.shades):
            item.color = (s, s, s, 1.0)
    obj = bpy.data.objects.new(shape.name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["pynBlockName"] = "BSTriShape"
    if arma is not None:
        obj["pynNodeFlags"] = f"{UPDATE_FLAGS} | HIDDEN" if shape.name == "TabardBody" else UPDATE_FLAGS
        names = sorted({n for g in shape.groups for n in g})
        missing = [n for n in names if n not in arma.data.bones]
        if missing:
            raise RuntimeError(f"{shape.name}: bones not in the skeleton: {missing}")
        groups = {n: obj.vertex_groups.new(name=n) for n in names}
        for i, g in enumerate(shape.groups):
            for n, w in g.items():
                groups[n].add([i], w, "REPLACE")
        part = obj.vertex_groups.new(name=PARTITION)
        part.add(list(range(len(shape.verts))), 1.0, "REPLACE")
        obj.parent = arma
        mod = obj.modifiers.new("Armature", "ARMATURE")
        mod.object = arma
    return obj


def new_empty(name, parent=None, **props):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    for key, value in props.items():
        obj[key] = value
    return obj


def import_skeleton(path):
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    # create_bones off: with it, PyNifly takes the bones it knows (the thighs and calves among them) from its own
    # vanilla skeleton instead of XPMSE.nif, a few degrees off XPMSSE's, and the meshes were bound to those (DHR-60;
    # smp_check.py checks every worn mesh against the skeleton)
    bpy.ops.import_scene.pynifly(filepath=path, create_bones=False)
    arma = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    root = next(o for o in bpy.data.objects if o.get("pynRoot"))
    for o in list(bpy.data.objects):
        if o is not arma and o is not root:
            bpy.data.objects.remove(o)
    bpy.context.view_layer.update()
    return root, arma


def export_worn(skeleton, out_dir, sex, smp=False):
    from io_scene_nifly.nif import pyn_props

    root, arma = import_skeleton(skeleton)
    # PyNifly auto-detects from the armature, whose rest skeleton is in the older Skyrim format.
    root["PYN_GAME"] = arma["PYN_GAME"] = "SKYRIMSE"
    root["pynNodeFlags"] = UPDATE_FLAGS
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    tab = Tabard(sex, smp)
    cloth = build_cloth(tab)
    belt, buckle, keepers = build_belt(tab)
    shapes = [cloth, belt, buckle, keepers]
    extra = []
    note = ""
    if smp:
        bones = {b.name: (arma.matrix_world @ b.head_local).copy() for b in arma.data.bones}
        for chain in CHAINS.values():
            for name, head in chain:
                if name not in bones or abs(bones[name].z - head) > 0.3:
                    raise RuntimeError(f"{name}: not in the skeleton at z {head}")
        body, radii = build_body(bones, cloth)
        shapes.append(body)
        # the physics, named on the root as HDT-SMP looks for it
        props = new_empty("NiStringExtraData:HDT Skinned Mesh Physics Object", root)
        pyn_props.set_group(props, "pyn_nistrdata", name="HDT Skinned Mesh Physics Object", value=XML_PATH)
        extra.append(props)
        note = f"; body tubes {radii}"
    objs = [to_object(s, arma) for s in shapes]
    for o in bpy.context.scene.objects:
        o.select_set(o in (root, arma, *objs, *extra))
    bpy.context.view_layer.objects.active = objs[0]
    mesh = (SMP_MESHES if smp else MESHES)[sex]
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", mesh)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE")
    if "CANCELLED" in result or not os.path.isfile(path):
        raise RuntimeError(f"{mesh}: NIF export failed")
    used = sorted({n for s in shapes for g in s.groups for n in g})
    print(f"EXPORT {mesh}: {result} -> {path} ({sum(len(o.data.polygons) for o in objs)} faces, {len(cloth.verts)} cloth vertices; "
          f"shapes {', '.join(s.name for s in shapes)}; on {len(used)} bones: {', '.join(used)}{note})")


def write_xml(out_dir):
    """Tabard.xml for HDT-SMP (DHR-57): the body's bones hold still (mass 0, they follow the animation); the skirt bones
    swing, each turning about its head where it hangs from the one above (the top one from the pelvis), with a pull
    back to hanging straight, and tied across to the chains beside it so each panel keeps about its width."""
    nif = {"front": "SkirtFBone", "back": "SkirtBBone", "left": "SkirtLBone", "right": "SkirtRBone"}
    # Every bone a collision shape here is skinned to must be declared: HDT-SMP gives an undeclared one the bone
    # defaults in force where the shape is read (the swinging ones, at the end), and an actor's spine and clavicles
    # left swinging stretched the neck (DHR-60). TabardCloth's caps and upper panels are on the spine and clavicles.
    kinematic = ["NPC Spine [Spn0]", "NPC Spine1 [Spn1]", "NPC Spine2 [Spn2]", "NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]",
                 "NPC Pelvis [Pelv]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]"]
    swinging = [f"{nif[c]}{k:02d}" for c in CHAINS for k in (1, 2, 3)]
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           "<!-- DovahHeraldry's tabard below the belt (DHR-57): written by tools/blender/tabard_model.py -->",
           '<system xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="description.xsd">',
           "\t<!-- what holds still: the spine, the clavicles, the pelvis and the legs, every bone the cloth and the body are on -->",
           "\t<bone-default>", "\t\t<mass>0</mass>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in kinematic]
    out += ["\t<!-- the skirt bones under the panels: light and well damped, so the cloth sways and settles rather than flaps -->",
            "\t<bone-default>", "\t\t<mass>0.1</mass>", '\t\t<inertia x="15" y="15" z="15"/>', "\t\t<linearDamping>0.9</linearDamping>",
            "\t\t<angularDamping>0.9</angularDamping>", "\t\t<friction>0.2</friction>", "\t\t<rollingFriction>0.1</rollingFriction>",
            "\t\t<restitution>0</restitution>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in swinging]

    def hanging(limit, twist, stiffness):
        # the joint at the lower bone's head; its local x points out from the body, so x is a turn sideways in the
        # panel's own plane, kept small; y and z (out and in, and round) the given limit
        return ["\t<generic-constraint-default>",
                '\t\t<frameInA><basis x="0" y="0" z="0" w="1"/><origin x="0" y="0" z="0"/></frameInA>',
                "\t\t<useLinearReferenceFrameA>false</useLinearReferenceFrameA>",
                '\t\t<linearLowerLimit x="0" y="0" z="0"/>', '\t\t<linearUpperLimit x="0" y="0" z="0"/>',
                f'\t\t<angularLowerLimit x="-{twist}" y="-{limit}" z="-{limit}"/>', f'\t\t<angularUpperLimit x="{twist}" y="{limit}" z="{limit}"/>',
                '\t\t<linearStiffness x="0" y="0" z="0"/>', f'\t\t<angularStiffness x="{stiffness}" y="{stiffness}" z="{stiffness}"/>',
                '\t\t<linearDamping x="0" y="0" z="0"/>', '\t\t<angularDamping x="0" y="0" z="0"/>',
                '\t\t<linearEquilibrium x="0" y="0" z="0"/>', '\t\t<angularEquilibrium x="0" y="0" z="0"/>',
                "\t</generic-constraint-default>"]

    out += ["\t<!-- each chain's top bone hangs from the pelvis: it swings out with a stride, firmly back to hanging -->"]
    # DHR-81, after DHR-CAPE-STUDY.md: as the SMP cloaks in the player's game hang, a little bend at each joint and no
    # spring, on light, slow, well damped bones; 0.4.44's 1.0 and 0.9 (55 degrees a joint) let a panel swing through a
    # leg or the armour over it. The skirt's three joints a chain take a stride at the top, less below.
    out += hanging(0.45, 0.15, 0)
    out += [f'\t<generic-constraint bodyA="{nif[c]}01" bodyB="NPC Pelvis [Pelv]"/>' for c in CHAINS]
    out += ["\t<!-- down each chain: each bone hangs from the one above, bending freely, never stretching -->"]
    out += hanging(0.3, 0.1, 0)
    out += [f'\t<generic-constraint bodyA="{nif[c]}{k:02d}" bodyB="{nif[c]}{k - 1:02d}"/>' for c in CHAINS for k in (2, 3)]
    out += ["\t<!-- across: each panel's chain to the side chains beside it, keeping about their distance, with some give -->",
            "\t<generic-constraint-default>",
            "\t\t<frameInLerp><translationLerp>0.5</translationLerp><rotationLerp>0.5</rotationLerp></frameInLerp>",
            '\t\t<linearLowerLimit x="-3" y="-3" z="-3"/>', '\t\t<linearUpperLimit x="3" y="3" z="3"/>',
            '\t\t<angularLowerLimit x="-0.6" y="-0.6" z="-0.6"/>', '\t\t<angularUpperLimit x="0.6" y="0.6" z="0.6"/>',
            '\t\t<linearStiffness x="15" y="15" z="15"/>', '\t\t<angularStiffness x="0" y="0" z="0"/>',
            '\t\t<linearDamping x="0.5" y="0.5" z="0.5"/>', '\t\t<angularDamping x="0" y="0" z="0"/>',
            "\t</generic-constraint-default>"]
    out += [f'\t<generic-constraint bodyA="{nif[p]}{k:02d}" bodyB="{nif[s]}{k:02d}"/>' for p in ("front", "back") for s in ("left", "right") for k in (1, 2, 3)]
    out += ["\t<!-- collisions: the cloth against the plain body, never against itself -->",
            '\t<per-triangle-shape name="TabardBody">', "\t\t<margin>1.5</margin>", "\t\t<penetration>1.5</penetration>",
            "\t\t<tag>DovahHeraldryTabardBody</tag>", "\t\t<no-collide-with-tag>DovahHeraldryTabardBody</no-collide-with-tag>", "\t</per-triangle-shape>",
            '\t<per-vertex-shape name="TabardCloth">', "\t\t<margin>1</margin>", "\t\t<tag>DovahHeraldryTabard</tag>",
            "\t\t<no-collide-with-tag>DovahHeraldryTabard</no-collide-with-tag>", "\t</per-vertex-shape>",
            "</system>", ""]
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", "Tabard.xml")
    with open(path, "w", encoding="utf-8", newline="\r\n") as f:
        f.write("\n".join(out))
    print(f"EXPORT Tabard.xml -> {path} ({len(kinematic)} still bones, {len(swinging)} swinging)")


def export_folded(out_dir):
    from io_scene_nifly.nif import pyn_props

    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    root = new_empty("TabardFolded", pynRoot=True, pynBlockName="BSFadeNode", pynNodeName="TabardFolded", PYN_GAME="SKYRIMSE")
    shape = build_folded()
    obj = to_object(shape, smooth=False)
    obj.parent = root
    lo = Vector(tuple(min(v[i] for v in shape.verts) for i in range(3)))
    hi = Vector(tuple(max(v[i] for v in shape.verts) for i in range(3)))
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=hi - lo, verts=bm.verts)
    bmesh.ops.translate(bm, vec=(hi + lo) / 2, verts=bm.verts)
    mesh = bpy.data.meshes.new("bhkBoxShape")
    bm.to_mesh(mesh)
    bm.free()
    coll = bpy.data.objects.new("bhkBoxShape", mesh)
    bpy.context.scene.collection.objects.link(coll)
    bpy.context.view_layer.objects.active = coll
    for o in bpy.context.scene.objects:
        o.select_set(o is coll)
    bpy.ops.rigidbody.object_add()
    coll["pynCollisionBlockname"] = "bhkCollisionObject"
    coll.rigid_body.type = "ACTIVE"
    coll.rigid_body.collision_shape = "CONVEX_HULL"
    coll.rigid_body.mass = 2.0
    pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="CLUTTER", motionSystem="SPHERE_STABILIZED", qualityType="MOVING")
    pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="CLOTH")
    constraint = root.constraints.new("COPY_TRANSFORMS")
    constraint.target = coll
    bsx = new_empty("BSXFlags", root)
    pyn_props.set_group(bsx, "pyn_bsxflags", name="BSX", value="HAVOC | DYNAMIC")
    for o in bpy.context.scene.objects:
        o.select_set(o in (root, obj, coll, bsx))
    bpy.context.view_layer.objects.active = root
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", "TabardFolded.nif")
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", preserve_hierarchy=True)
    print(f"EXPORT TabardFolded: {result} -> {path}")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--skeleton", required=True, help="XPMSE.nif from the XPMSSE modders resource")
    ap.add_argument("--out", required=True)
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    for sex in MESHES:
        export_worn(args.skeleton, args.out, sex)
        export_worn(args.skeleton, args.out, sex, smp=True)
    write_xml(args.out)
    export_folded(args.out)


if __name__ == "__main__":
    main()
