"""Builds DovahHeraldry's barding (DHR-42, DHR-58), a caparison for horses, from scratch and exports it as Skyrim SE NIFs
and its HDT-SMP physics.

    blender --background --factory-startup --python tools/blender/barding_model.py -- \\
        --skeleton <horse skeleton.nif> --out build/models --previews build/previews [--sample barding.png]

Needs PyNifly (io_scene_nifly) enabled in Blender, as banner_model.py does, and the game's horse skeleton
(meshes\\actors\\horse\\character assets\\skeleton.nif, read out of the game's own archive by tools/bsa_get.py when the
release is built). Only its bones' rest positions are read; nothing of it is written out but the bone names the drape
is skinned to.

A cloth drape of our own: two side panels from the back to just below the belly, joined over the croup behind the
saddle and over the withers in front of it, open where the saddle sits (the saddle goes on top, on its own slot), at
the chest and under the tail. Sized to the game's horse body at rest (measured, nothing kept), standing a few units off
it, and close to the saddle's flaps where the rider's legs hang. Skinned along the spine (pelvis, the four spine bones,
the ribcage), with a little of the thighs and upper forelegs at the hem so it follows the legs some way. No physics:
it moves with the horse's body.

Physics (DHR-58): BardingSMP.nif is the same drape with the cloth below the shoulder line hanging on chains of bones of
its own, six down each flank, three bones each, every chain's top bone a child of the spine bone nearest it (the horse
skeleton has no cloth bones; HDT-SMP adds a mesh's own bones to the skeleton it is worn on, as it does for hair). Above
the shoulder line, over the back and round the saddle, the drape stays on the spine. With HDT-SMP, BardingSMP.xml makes
the chains swing, each bone hanging from the one above, tied fore and aft to the chains beside it so a flank keeps its
shape, and the cloth collides with BardingBody, a plain barrel and leg tubes of our own (no shader: never drawn), each
inside the cloth at rest. Without SMP those bones would not move at all, so the DLL wears this mesh only when HDT-SMP is
loaded.

Its cloth is one shape, BardingCloth, mapped so the left flank fills the texture's left half and the right flank its
right half (the renderer's "barding" layout, 680 x 200), each read as it is seen from that side. The spine is the top
of the texture, the hem its foot. It ships with a plain dyed cloth; the DLL gives it the rider's arms.

Writes <out>/meshes/DovahHeraldry/Barding.nif, BardingSMP.nif and BardingSMP.xml, and previews in <previews>.
"""

from __future__ import annotations

import argparse
import math
import os
import sys

import addon_utils
import bmesh
import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh_detail import LEATHER, append_detail, solid_strip

BARDING_TEXTURE = r"textures\DovahHeraldry\barding.dds"
LINING_TEXTURE = r"textures\DovahHeraldry\banner.dds"
MATERIALS = {
    "Cloth": (BARDING_TEXTURE, r"textures\default_n.dds", (0.42, 0.14, 0.12, 1.0)),
    "Lining": (LINING_TEXTURE, r"textures\default_n.dds", (0.78, 0.72, 0.60, 1.0)),
    "Leather": LEATHER,
}
PARTITION = "SBP_47_DRAGON_BLOODTAIL_OR_MOD_BACK"  # slot 47, as the ARMO (46 is a mod saddle's saddlecloth)

# the drape runs from the croup (y -76) to the withers (y 58); the saddle sits between y -32 and 37
Y_REAR, Y_FRONT = -76.0, 58.0
SADDLE = (-32.0, 37.0)
SADDLE_TOP = 112.0  # in the saddle's stretch the drape stops below this, under the saddle's skirts
HEM_Z = 58.0
STATIONS, ROWS = 48, 22

# The physics (DHR-58): a chain of bones of our own hangs down each flank at each of these stations (y), with its bones'
# heads at these heights; the drape over the shoulder line stays on the spine, blending into the chains below it
XML_PATH = r"Data\Meshes\DovahHeraldry\BardingSMP.xml"  # as the nif names it for HDT-SMP
CHAIN_Y = (-66.0, -44.0, -22.0, 0.0, 22.0, 44.0)
CHAIN_Z = (102.0, 88.0, 74.0)
CHAIN_FROM, CHAIN_FULL = 106.0, 98.0
CHAIN_BLEND = 3.0
SPINE = [("HorsePelvis", -60.0), ("HorseSpine1", -33.0), ("HorseSpine2", -5.0), ("HorseSpine3", 11.0), ("HorseSpine4", 28.0), ("HorseRibcage", 54.0)]
BODY_CLEAR = 2.2  # how far inside the cloth the collision body stays at rest (both margins and a little)
# the collision tubes on the legs: (from bone, to bone, radius at each end, at most; made narrower to clear the cloth)
LEG_TUBES = [("HorseLFemur", "HorseLTibia", 14.0, 7.0), ("HorseLTibia", "HorseLLargeCannon", 6.0, 4.0),
             ("HorseLHumerus", "HorseLRadius", 12.0, 6.0), ("HorseLRadius", "HorseLMetacarpus", 6.0, 4.0),
             ("HorseRFemur", "HorseRTibia", 14.0, 7.0), ("HorseRTibia", "HorseRLargeCannon", 6.0, 4.0),
             ("HorseFrontRLegHumerus", "HorseFrontRLegRadius", 12.0, 6.0), ("HorseFrontRLegRadius", "HorseFrontRLegMetacarpus", 6.0, 4.0)]


def chain_bone(side, i, k):
    """Our bone k (0 at the top) of the chain at station i on this side."""
    return f"DovahBarding{side}{i + 1}_{k + 1:02d}"

# Measured at rest on the game's horse body, with the saddle on: the top of the back (z) and the barrel's half width,
# by y. The drape stands 3 to 4 units off the body; in the saddle's stretch, just outside the saddle's flaps (31).
TOP = [(-76, 122.0), (-60, 126.0), (-45, 127.5), (-30, 125.0), (0, 121.0), (20, 131.5), (40, 142.0), (58, 149.0)]
HALF_WIDTH = [(-76, 28.0), (-60, 31.0), (-45, 32.0), (-30, 31.8), (10, 31.8), (30, 29.5), (45, 27.5), (58, 22.0)]


def lerp_table(table, x):
    if x <= table[0][0]:
        return table[0][1]
    for (x0, v0), (x1, v1) in zip(table, table[1:]):
        if x0 <= x <= x1:
            return v0 + (v1 - v0) * (x - x0) / (x1 - x0)
    return table[-1][1]


def section(y, s):
    """The drape's point at y and s along its section, 0 at the spine to 1 at the hem, on the left (-x): over the back
    as a quarter ellipse down to the shoulder line (z 100), then straight down to the hem."""
    w = lerp_table(HALF_WIDTH, y) + 3.5
    top = lerp_table(TOP, y) + 3.0
    shoulder = 100.0
    arc = (math.pi / 2) * math.sqrt((w * w + (top - shoulder) ** 2) / 2)  # about the quarter ellipse's length
    drop = shoulder - HEM_Z
    d = s * (arc + drop)
    if d <= arc:
        a = (d / arc) * math.pi / 2
        x, z = -w * math.sin(a), shoulder + (top - shoulder) * math.cos(a)
    else:
        x, z = -w, shoulder - (d - arc)
    # a gentle flare towards the hem, and folds
    x -= 2.5 * max(0.0, s - 0.5) * 2 * (1 + 0.25 * math.cos(y / 9.0))
    lower = max(0.0, (shoulder - z) / drop)
    x -= lower * (0.8 + 0.7 * math.sin(y * 0.13 + 0.6))
    # Lift the lower front edge away from the foreleg and finish the rear corner with a smaller rise.
    z += lower ** 4 * (7.8 * max(0.0, (y - 12) / (Y_FRONT - 12)) ** 1.7 + 3.2 * max(0.0, (-y - 55) / 21))
    return Vector((x, y, z))


def start_of(y):
    """Where the drape's section starts at y: at the spine, except where the saddle sits, where it starts below the
    saddle's skirts (z SADDLE_TOP), easing in over 8 units at each end so the opening's edge is a smooth curve."""
    lo, hi = 0.0, 1.0
    for _ in range(30):  # the s where the section comes down to SADDLE_TOP
        mid = (lo + hi) / 2
        if section(y, mid).z > SADDLE_TOP:
            lo = mid
        else:
            hi = mid
    ease = 8.0
    inside = min(y - SADDLE[0], SADDLE[1] - y) / ease
    if inside <= 0:
        return 0.0
    t = min(1.0, inside)
    return hi * (t * t * (3 - 2 * t))


def smoothstep(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def chain_weights(p: Vector, side: str):
    """Our chains for a point below the shoulder line: from the two stations either side of it by y, and down each
    chain each bone from its head to the next one's, blended at the joints."""
    y = min(max(p.y, CHAIN_Y[0]), CHAIN_Y[-1])
    i = min(len(CHAIN_Y) - 2, max(0, next((j for j in range(len(CHAIN_Y) - 1) if CHAIN_Y[j] <= y <= CHAIN_Y[j + 1]), 0)))
    t = (y - CHAIN_Y[i]) / (CHAIN_Y[i + 1] - CHAIN_Y[i])
    out = {}
    for station, ws in ((i, 1 - t), (i + 1, t)):
        for k, head in enumerate(CHAIN_Z):
            up = 1.0 if k == 0 else smoothstep((head + CHAIN_BLEND - p.z) / (2 * CHAIN_BLEND))
            down = 1.0 if k == len(CHAIN_Z) - 1 else smoothstep((p.z - CHAIN_Z[k + 1] + CHAIN_BLEND) / (2 * CHAIN_BLEND))
            if ws * up * down > 1e-4:
                name = chain_bone(side, station, k)
                out[name] = out.get(name, 0.0) + ws * up * down
    return out


def weights(p: Vector, side: str, smp=False):
    """Along the spine by y, and a little of the legs at the hem; with smp, below the shoulder line our chains."""
    chain = SPINE
    out = {}
    y = max(chain[0][1], min(chain[-1][1], p.y))
    for (a, ya), (b, yb) in zip(chain, chain[1:]):
        if ya <= y <= yb:
            t = (y - ya) / (yb - ya)
            out[a] = out.get(a, 0) + (1 - t)
            out[b] = out.get(b, 0) + t
            break
    if smp:
        share = smoothstep((CHAIN_FROM - p.z) / (CHAIN_FROM - CHAIN_FULL))
        if share > 0:
            out = {n: w * (1 - share) for n, w in out.items()}
            for n, w in chain_weights(p, side).items():
                out[n] = out.get(n, 0) + share * w
        total = sum(out.values())
        return {n: w / total for n, w in out.items() if w > 1e-4}
    hem = max(0.0, (100.0 - p.z) / (100.0 - HEM_Z))  # 0 at the shoulder line, 1 at the hem
    leg = None
    if p.y < -40:
        leg, k = ("HorseLFemur" if side == "L" else "HorseRFemur"), min(1.0, (-40 - p.y) / 20)
    elif p.y > 34:
        leg, k = ("HorseLHumerus" if side == "L" else "HorseFrontRLegHumerus"), min(1.0, (p.y - 34) / 16)
    if leg:
        share = 0.35 * hem * k
        out = {n: w * (1 - share) for n, w in out.items()}
        out[leg] = out.get(leg, 0) + share
    total = sum(out.values())
    return {n: w / total for n, w in out.items() if w > 1e-4}


class Shape:
    def __init__(self, name, material):
        self.name, self.material = name, material
        self.verts, self.faces, self.groups = [], [], []
        self.axes = []  # the collision body's tubes: each face's axis, to turn it outward

    def vert(self, co, groups):
        self.verts.append(tuple(co))
        self.groups.append(groups)
        return len(self.verts) - 1


def build(smp=False):
    """The drape's two sides, each its own grid (the texture's halves meet at the spine), with a linen lining."""
    cloth, lining = Shape("BardingCloth", "Cloth"), Shape("BardingLining", "Lining")
    binding = Shape("BardingSaddleBinding", "Leather")
    for side in ("L", "R"):
        sign = 1 if side == "L" else -1
        grid = []
        for i in range(STATIONS + 1):
            y = Y_FRONT + (Y_REAR - Y_FRONT) * i / STATIONS  # front to rear
            row = []
            s0 = start_of(y)
            for r in range(ROWS + 1):
                s = s0 + (1 - s0) * r / ROWS
                p = section(y, s)
                p.x *= sign
                # seen from this side the front is on the left for the left flank and on the right for the right one
                u = (i / STATIONS) * 0.5 if side == "L" else 1.0 - (i / STATIONS) * 0.5
                row.append((p, (u, s)))
            grid.append(row)
        add_saddle_binding(binding, grid, side, smp)
        for shape, inward in ((cloth, 0.0), (lining, 0.3)):
            ids = []
            for row in grid:
                line = []
                for p, uv in row:
                    q = p.copy()
                    q.x += inward if q.x < 0 else -inward  # the lining a little nearer the body
                    line.append(shape.vert(q, weights(p, side, smp)))
                ids.append(line)
            for i in range(STATIONS):
                for r in range(ROWS):
                    corners = [grid[i][r], grid[i + 1][r], grid[i + 1][r + 1], grid[i][r + 1]]
                    quad = [ids[i][r], ids[i + 1][r], ids[i + 1][r + 1], ids[i][r + 1]]
                    uvs = [(c[1][0], 1 - c[1][1]) for c in corners]
                    # face outwards: away from the body for the cloth, towards it for the lining
                    if (side == "L") == (shape is cloth):
                        quad.reverse()
                        uvs.reverse()
                    shape.faces.append((quad, uvs))
    return cloth, lining, binding


def add_saddle_binding(binding, grid, side, smp):
    """A leather welt around the saddle opening, on the same bones as the cloth edge."""
    direction = -1 if side == "L" else 1
    outside = Vector((direction * 0.19, 0, 0.05))
    inside = Vector((-direction * 0.34, 0, 0))
    sections = []
    for row in grid:
        edge = row[0][0]
        if not SADDLE[0] < edge.y < SADDLE[1]:
            continue
        inner = edge + (row[1][0] - edge).normalized() * 0.9
        sections.append((edge + outside, inner + outside, inner + inside, edge + inside))
    bm = bmesh.new()
    solid_strip(bm, sections)
    append_detail(binding, bm, lambda p: weights(p, side, smp), (1, 2))


def add_chains(arma):
    """Our chain bones in the armature (DHR-58): down each flank at each station, just inside the cloth, each top bone a
    child of the spine bone nearest its station, each pointing out from the body (as XPMSSE's skirt bones do), so in
    the nif its x axis points out. Returns their heads."""
    bpy.context.view_layer.objects.active = arma
    for o in bpy.context.scene.objects:
        o.select_set(o is arma)
    bpy.ops.object.mode_set(mode="EDIT")
    heads = {}
    edit = arma.data.edit_bones
    for side, sign in (("L", 1), ("R", -1)):
        for i, y in enumerate(CHAIN_Y):
            parent = edit[min(SPINE, key=lambda b: abs(b[1] - y))[0]]
            for k, z in enumerate(CHAIN_Z):
                p = section(y, 0.0)
                lo, hi = 0.0, 1.0
                for _ in range(30):  # the s where the section comes down to z
                    mid = (lo + hi) / 2
                    if section(y, mid).z > z:
                        lo = mid
                    else:
                        hi = mid
                p = section(y, hi)
                p.x = sign * (p.x + 1.5)  # just inside the cloth
                b = edit.new(chain_bone(side, i, k))
                b.head = p
                b.tail = p + Vector((-5.0 * sign, 0.0, 0.0))
                b.parent = parent
                parent = b
                heads[b.name] = p.copy()
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.context.view_layer.update()
    return heads


def build_body(arma, cloth: Shape):
    """BardingBody: what the cloth collides with under SMP (DHR-58). A plain barrel along the spine, under the drape's
    flanks, and tubes on the upper legs, each made narrower if it would come nearer the cloth at rest than BODY_CLEAR,
    so the physics only pushes when the horse moves into the cloth. Returns the shape and its sizes, for the log."""
    body = Shape("BardingBody", None)
    pts = [Vector(v) for v in cloth.verts]
    bone = {b.name: (arma.matrix_world @ b.head_local).copy() for b in arma.data.bones}
    sizes = {}
    # the barrel: an ellipse at each y, centred at z 96, as wide as the body less a little, from the croup to the chest
    ys = [-64.0 + 8.0 * j for j in range(16)]
    near = min(abs(p.x) - (lerp_table(HALF_WIDTH, p.y) - 1.5) for p in pts if p.z < 104 and ys[0] <= p.y <= ys[-1])
    shrink = max(0.0, BODY_CLEAR - near)
    rings = []
    for y in ys:
        rx, rz = lerp_table(HALF_WIDTH, y) - 1.5 - shrink, 25.0
        spine = min(SPINE, key=lambda b: abs(b[1] - y))[0]
        rings.append([body.vert(Vector((rx * math.cos(a), y, 96.0 + rz * math.sin(a))), {spine: 1.0})
                      for a in (2 * math.pi * j / 16 for j in range(16))])
    for r0, r1 in zip(rings, rings[1:]):
        for j in range(16):
            body.faces.append(([r0[j], r1[j], r1[(j + 1) % 16], r0[(j + 1) % 16]], None))
    for ring, end in ((rings[0], -1), (rings[-1], 1)):
        c = body.vert(sum((Vector(body.verts[v]) for v in ring), Vector()) / 16 + Vector((0, end * 6.0, 0)), body.groups[ring[0]])
        for j in range(16):
            body.faces.append(([c, ring[j], ring[(j + 1) % 16]], None))
    sizes["barrel"] = f"{near + shrink:.1f} clear"
    for top, foot, ra, rb in LEG_TUBES:
        a, b = bone[top], bone[foot]
        gap = min(seg_distance(p, a, b, ra, rb) for p in pts)
        cut = max(0.0, BODY_CLEAR - gap)
        ra, rb = max(2.5, ra - cut), max(2.5, rb - cut)
        sizes[top] = f"{ra:.1f}-{rb:.1f}"
        tube(body, a, b, ra, rb, top)
    # every face turned outward (SMP's per-triangle collision pushes along their normals): from the spine's line for the
    # barrel, from each tube's own axis for the legs
    for n, (f, _) in enumerate(body.faces):
        q = [Vector(body.verts[v]) for v in f]
        centre = sum(q, Vector()) / len(q)
        normal = (q[1] - q[0]).cross(q[2] - q[0])
        axis = body.axes[n] if n < len(body.axes) and body.axes[n] else None
        if axis:
            a, b = axis
            t = min(1.0, max(0.0, (centre - a).dot(b - a) / (b - a).length_squared))
            inside = a + (b - a) * t
        else:
            inside = Vector((0.0, min(max(centre.y, ys[0]), ys[-1]), 96.0))
        if normal.dot(centre - inside) < 0:
            f.reverse()
    return body, sizes


def seg_distance(p: Vector, a: Vector, b: Vector, ra=0.0, rb=0.0):
    """How far p is from the segment a-b, less the tube's radius there (ra at a to rb at b)."""
    ab = b - a
    t = min(1.0, max(0.0, (p - a).dot(ab) / ab.length_squared))
    return (p - (a + ab * t)).length - (ra + (rb - ra) * t)


def tube(shape: Shape, a: Vector, b: Vector, ra, rb, bone, segments=12):
    """A closed tube from a (radius ra) to b (radius rb), all on one bone."""
    n = (b - a).normalized()
    u = n.orthogonal().normalized()
    v = n.cross(u)
    rings = [[shape.vert(end + (u * math.cos(2 * math.pi * i / segments) + v * math.sin(2 * math.pi * i / segments)) * r, {bone: 1.0})
              for i in range(segments)] for end, r in ((a, ra), (b, rb))]
    caps = [shape.vert(a - n * ra * 0.5, {bone: 1.0}), shape.vert(b + n * rb * 0.5, {bone: 1.0})]
    while len(shape.axes) < len(shape.faces):
        shape.axes.append(None)
    for i in range(segments):
        j = (i + 1) % segments
        for f in ([rings[0][i], rings[0][j], rings[1][j], rings[1][i]], [caps[0], rings[0][j], rings[0][i]], [caps[1], rings[1][i], rings[1][j]]):
            shape.faces.append((f, None))
            shape.axes.append((a, b))


def write_xml(out_dir):
    """BardingSMP.xml for HDT-SMP (DHR-58): the horse's spine and legs hold still (mass 0, they follow the animation);
    our chain bones swing, each turning about its head where it hangs from the one above (the top one from its spine
    bone), with a pull back to hanging straight, and tied fore and aft to the chains beside it at the same height so a
    flank keeps about its shape."""
    kinematic = [b for b, _ in SPINE] + sorted({t for t, *_ in LEG_TUBES} | {f for _, f, *_ in LEG_TUBES})
    swinging = [chain_bone(s, i, k) for s in "LR" for i in range(len(CHAIN_Y)) for k in range(len(CHAIN_Z))]
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           "<!-- DovahHeraldry's barding (DHR-58): written by tools/blender/barding_model.py -->",
           '<system xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="description.xsd">',
           "\t<!-- what holds still: the horse's spine and legs -->",
           "\t<bone-default>", "\t\t<mass>0</mass>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in kinematic]
    out += ["\t<!-- our chains down the flanks: heavier cloth than a tabard, well damped, so it sways and settles -->",
            "\t<bone-default>", "\t\t<mass>0.8</mass>", '\t\t<inertia x="2" y="2" z="2"/>', "\t\t<linearDamping>0.6</linearDamping>",
            "\t\t<angularDamping>0.8</angularDamping>", "\t\t<friction>0.3</friction>", "\t\t<rollingFriction>0.1</rollingFriction>",
            "\t\t<restitution>0</restitution>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in swinging]

    def hanging(limit, twist, stiffness):
        # the joint at the lower bone's head; its local x points out from the body, so x is a turn in the flank's own
        # plane, kept small; y and z (out and in, and fore and aft) the given limit
        return ["\t<generic-constraint-default>",
                '\t\t<frameInA><basis x="0" y="0" z="0" w="1"/><origin x="0" y="0" z="0"/></frameInA>',
                "\t\t<useLinearReferenceFrameA>false</useLinearReferenceFrameA>",
                '\t\t<linearLowerLimit x="0" y="0" z="0"/>', '\t\t<linearUpperLimit x="0" y="0" z="0"/>',
                f'\t\t<angularLowerLimit x="-{twist}" y="-{limit}" z="-{limit}"/>', f'\t\t<angularUpperLimit x="{twist}" y="{limit}" z="{limit}"/>',
                '\t\t<linearStiffness x="0" y="0" z="0"/>', f'\t\t<angularStiffness x="{stiffness}" y="{stiffness}" z="{stiffness}"/>',
                '\t\t<linearDamping x="0" y="0" z="0"/>', '\t\t<angularDamping x="0.6" y="0.6" z="0.6"/>',
                '\t\t<linearEquilibrium x="0" y="0" z="0"/>', '\t\t<angularEquilibrium x="0" y="0" z="0"/>',
                "\t</generic-constraint-default>"]

    out += ["\t<!-- each chain's top bone hangs from its spine bone -->"]
    out += hanging(0.7, 0.25, 10)
    out += [f'\t<generic-constraint bodyA="{chain_bone(s, i, 0)}" bodyB="{min(SPINE, key=lambda b: abs(b[1] - y))[0]}"/>'
            for s in "LR" for i, y in enumerate(CHAIN_Y)]
    out += ["\t<!-- down each chain: each bone hangs from the one above, turning a little, never stretching -->"]
    out += hanging(0.6, 0.2, 6)
    out += [f'\t<generic-constraint bodyA="{chain_bone(s, i, k)}" bodyB="{chain_bone(s, i, k - 1)}"/>'
            for s in "LR" for i in range(len(CHAIN_Y)) for k in range(1, len(CHAIN_Z))]
    out += ["\t<!-- fore and aft: each chain to the next at the same height, keeping about their distance, with some give -->",
            "\t<generic-constraint-default>",
            "\t\t<frameInLerp><translationLerp>0.5</translationLerp><rotationLerp>0.5</rotationLerp></frameInLerp>",
            '\t\t<linearLowerLimit x="-3" y="-3" z="-3"/>', '\t\t<linearUpperLimit x="3" y="3" z="3"/>',
            '\t\t<angularLowerLimit x="-0.6" y="-0.6" z="-0.6"/>', '\t\t<angularUpperLimit x="0.6" y="0.6" z="0.6"/>',
            '\t\t<linearStiffness x="15" y="15" z="15"/>', '\t\t<angularStiffness x="0" y="0" z="0"/>',
            '\t\t<linearDamping x="0.5" y="0.5" z="0.5"/>', '\t\t<angularDamping x="0" y="0" z="0"/>',
            "\t</generic-constraint-default>"]
    out += [f'\t<generic-constraint bodyA="{chain_bone(s, i, k)}" bodyB="{chain_bone(s, i + 1, k)}"/>'
            for s in "LR" for i in range(len(CHAIN_Y) - 1) for k in range(len(CHAIN_Z))]
    out += ["\t<!-- collisions: the cloth against the plain body, never against itself -->",
            '\t<per-triangle-shape name="BardingBody">', "\t\t<margin>1</margin>", "\t\t<penetration>1</penetration>",
            "\t\t<tag>DovahHeraldryBardingBody</tag>", "\t\t<no-collide-with-tag>DovahHeraldryBardingBody</no-collide-with-tag>", "\t</per-triangle-shape>",
            '\t<per-vertex-shape name="BardingCloth">', "\t\t<margin>0.8</margin>", "\t\t<tag>DovahHeraldryBarding</tag>",
            "\t\t<no-collide-with-tag>DovahHeraldryBarding</no-collide-with-tag>", "\t</per-vertex-shape>",
            "</system>", ""]
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", "BardingSMP.xml")
    with open(path, "w", encoding="utf-8", newline="\r\n") as f:
        f.write("\n".join(out))
    print(f"EXPORT BardingSMP.xml -> {path} ({len(kinematic)} still bones, {len(swinging)} swinging)")


def make_material(name):
    diffuse, normal, colour = MATERIALS[name]
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = colour
    mat["BS_Shader_Block_Name"] = "BSLightingShaderProperty"
    mat["BSShaderTextureSet_Diffuse"] = diffuse
    mat["BSShaderTextureSet_Normal"] = normal
    return mat


def to_object(shape: Shape, arma):
    used = sorted({v for f, _ in shape.faces for v in f})
    remap = {old: new for new, old in enumerate(used)}
    mesh = bpy.data.meshes.new(shape.name)
    mesh.from_pydata([shape.verts[i] for i in used], [], [[remap[v] for v in f] for f, _ in shape.faces])
    mesh.update()
    layer = mesh.uv_layers.new(name="UVMap")
    for poly, (_, uvs) in zip(mesh.polygons, shape.faces):
        for k in range(poly.loop_total):
            layer.data[poly.loop_start + k].uv = uvs[k] if uvs else (0.0, 0.0)  # the collision body's are all zero
    if shape.material:
        mesh.materials.append(make_material(shape.material))
    obj = bpy.data.objects.new(shape.name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["pynBlockName"] = "BSTriShape"
    names = sorted({n for i in used for n in shape.groups[i]})
    missing = [n for n in names if n not in arma.data.bones]
    if missing:
        raise RuntimeError(f"{shape.name}: bones not in the skeleton: {missing}")
    groups = {n: obj.vertex_groups.new(name=n) for n in names}
    for i in used:
        for n, w in shape.groups[i].items():
            groups[n].add([remap[i]], w, "REPLACE")
    part = obj.vertex_groups.new(name=PARTITION)
    part.add(list(range(len(used))), 1.0, "REPLACE")
    obj.parent = arma
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arma
    return obj


def import_skeleton(path):
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    # its ragdoll's collision isn't ours to export. create_bones off: with it, PyNifly adds an "NPC" node above the horse
    # skeleton's own root, and BardingSMP.nif carried it, so HDT-SMP would not have found our bones' parents in the
    # horse's skeleton (DHR-60; smp_check.py checks every worn mesh against the skeleton)
    bpy.ops.import_scene.pynifly(filepath=path, import_collisions=False, create_bones=False)
    arma = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    root = next(o for o in bpy.data.objects if o.get("pynRoot"))
    for o in list(bpy.data.objects):
        if o is not arma and o is not root:
            bpy.data.objects.remove(o)
    bpy.context.view_layer.update()
    # The importer gives the horse skeleton a rest pose of its own and poses it to the file's node transforms. The
    # game binds to those transforms, so they become the rest here, and the drape is built round them.
    if any(pb.matrix_basis != Matrix.Identity(4) for pb in arma.pose.bones):
        bpy.context.view_layer.objects.active = arma
        for o in bpy.context.scene.objects:
            o.select_set(o is arma)
        bpy.ops.object.mode_set(mode="POSE")
        bpy.ops.pose.armature_apply(selected=False)
        bpy.ops.object.mode_set(mode="OBJECT")
        bpy.context.view_layer.update()
    return root, arma


def export(skeleton, out_dir, smp=False):
    from io_scene_nifly.nif import pyn_props

    root, arma = import_skeleton(skeleton)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    cloth, lining, binding = build(smp)
    shapes = [cloth, lining, binding]
    extra = []
    note = ""
    if smp:
        add_chains(arma)
        body, sizes = build_body(arma, cloth)
        shapes.append(body)
        props = new_empty("NiStringExtraData:HDT Skinned Mesh Physics Object", root)
        pyn_props.set_group(props, "pyn_nistrdata", name="HDT Skinned Mesh Physics Object", value=XML_PATH)
        extra.append(props)
        note = f"; body {sizes}"
    objs = [to_object(s, arma) for s in shapes]
    for o in bpy.context.scene.objects:
        o.select_set(o in (root, arma, *objs, *extra))
    bpy.context.view_layer.objects.active = objs[0]
    name = "BardingSMP" if smp else "Barding"
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", f"{name}.nif")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # with smp, our chain bones keep their parents in the nif, as HDT-SMP looks for them (under the spine bones); the
    # exporter keeps that only when told its settings are given (intuit_defaults off)
    extra_args = {"preserve_hierarchy": True, "intuit_defaults": False} if smp else {}
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", **extra_args)
    print(f"EXPORT {name}: {result} -> {path} ({sum(len(o.data.polygons) for o in objs)} faces{note})")
    return objs, arma


def new_empty(name, parent=None, **props):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    for key, value in props.items():
        obj[key] = value
    return obj


def render(objs, preview_dir, image=None, body=None):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE" if image else "MATERIAL"
    scene.display.shading.show_backface_culling = True
    scene.render.resolution_x, scene.render.resolution_y = 900, 600
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    if image:
        img = bpy.data.images.load(image)
        mat = next(o for o in objs if o.name == "BardingCloth").data.materials[0]
        mat.use_nodes = True
        nodes = mat.node_tree.nodes
        bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
        tex = nodes.new("ShaderNodeTexImage")
        tex.image = img
        mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if body:
        # the game's horse, for this preview only (it is never written anywhere)
        before = set(bpy.data.objects)
        bpy.ops.import_scene.pynifly(filepath=body)
        grey = bpy.data.materials.new("HorsePreview")
        grey.diffuse_color = (0.45, 0.4, 0.36, 1)
        for o in set(bpy.data.objects) - before:
            if o.type == "MESH":
                o.data.materials.clear()
                o.data.materials.append(grey)
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 230
    os.makedirs(preview_dir, exist_ok=True)
    target = Vector((0, -5, 90))
    for side, offset in (("left", Vector((-200, 40, 40))), ("right", Vector((200, -40, 40)))):
        location = target + offset
        forward = (target - location).normalized()
        right = forward.cross(Vector((0, 0, 1))).normalized()
        up = right.cross(forward)
        cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
        scene.render.filepath = os.path.join(preview_dir, f"Barding-{side}.png")
        bpy.ops.render.render(write_still=True)
        print(f"PREVIEW Barding {side}: {scene.render.filepath}")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--skeleton", required=True, help="the game's horse skeleton.nif")
    ap.add_argument("--out", required=True)
    ap.add_argument("--previews", required=True)
    ap.add_argument("--sample", help="a barding texture image for the preview only")
    ap.add_argument("--body", help="the game's horse.nif, to show the drape on it in the preview only")
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    export(args.skeleton, args.out, smp=True)
    write_xml(args.out)
    objs, _ = export(args.skeleton, args.out)
    render(objs, args.previews, os.path.abspath(args.sample) if args.sample else None, os.path.abspath(args.body) if args.body else None)


if __name__ == "__main__":
    main()
