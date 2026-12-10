"""Builds DovahHub Keepsakes' meshes from primitives and exports them as Skyrim SE NIFs.

    blender --background --factory-startup --python tools/blender/keepsake_models.py -- \\
        --out build/models --previews build/previews

Needs PyNifly (io_scene_nifly) enabled in Blender. The meshes and their textures are made from code
(tools/texture/make_textures.py). The DLL can replace the paper and plaque face textures per object. The Parts helper,
the collision and the export follow DovahHeraldry's tools/blender/banner_model.py (same author and licence).

Wall pieces: the wall is the XZ plane, the piece stands out of it towards +Y (into the room), origin on the wall.

  Plaque.nif       a heater-shaped board 30 x 37 with a carved rim. Its inset face, PlaqueFace, takes the whole
                   heater from DovahHeraldry's "painted" texture (the 180 x 224 box).
  Poster.nif       a sheet 32 x 44, a little wavy, nailed at the corners. The shape PosterFace takes the poster.
  PosterTorn.nif   the top of that sheet, torn off ragged below, on its two top nails.
  PosterSheet.nif  the torn-down poster as a loose item: the sheet lying flat (+Z up), dynamic clutter collision.
  MaskMount.nif    a wall board with leather-lined temple and chin rests, for a dragon priest mask.
  ClubMount.nif    a long wall board with two bolted iron cradles, for a giant's club laid across them.
  PictureFrame.nif DKS-62: a moulded oak frame 30 x 38 on a cord over a nail. Its inset face, PortraitFace, takes a
                   portrait the DLL draws.
  CharterFrame.nif DKS-63: a thinner frame 44 x 56 round CharterFace, a ribbon and wax seal hanging from its foot.
  WritingBox.nif   DKS-64: a table piece (+Z up, origin at the bottom centre, its low front edge towards +Y): an oak
                   writing slope 34 x 22 x 12 with iron corner caps, an inkwell and a quill.

Writes <out>/meshes/DovahHubKeepsakes/*.nif and a preview of each in <previews> (Workbench render).

Concepts: designs still being weighed, built and rendered into the --concepts folder but never exported (the build
above is the same with or without them).

    blender --background --factory-startup --python tools/blender/keepsake_models.py -- \\
        --textures build/previews --concepts build/concepts [--concept-textures <folder>]

  FootprintSmall   the Plaque 160 up the wall, and on the floor in front of it the outline of the small pedestal,
  FootprintLarge   or of the large one: what the placing preview would show.

--concept-textures may hold portrait.png and charter.png for the two faces; without them the faces show the paper.
"""

from __future__ import annotations

import argparse
import math
import os
import random
import sys

import addon_utils
import bmesh
import bpy
from mathutils import Matrix, Vector

MATERIALS = {
    # name: (diffuse, normal, preview colour)
    "Paper": (r"textures\DovahHubKeepsakes\poster.dds", r"textures\DovahHubKeepsakes\poster_n.dds", (0.86, 0.79, 0.63, 1.0)),
    "Face": (r"textures\DovahHubKeepsakes\plaque.dds", r"textures\DovahHubKeepsakes\plaque_n.dds", (0.33, 0.27, 0.21, 1.0)),
    "Wood": (r"textures\DovahHubKeepsakes\oak.dds", r"textures\DovahHubKeepsakes\oak_n.dds", (0.33, 0.27, 0.21, 1.0)),
    "Iron": (r"textures\DovahHubKeepsakes\forged_iron.dds", r"textures\DovahHubKeepsakes\forged_iron_n.dds", (0.25, 0.24, 0.22, 1.0)),
    "Leather": (r"textures\DovahHubKeepsakes\leather.dds", r"textures\DovahHubKeepsakes\leather_n.dds", (0.24, 0.15, 0.11, 1.0)),
    "Pin": (r"textures\clutter\common\iron01.dds", r"textures\clutter\common\iron01_n.dds", (0.22, 0.22, 0.23, 1.0)),
}
# DKS-45: how shiny each surface is comes from its normal map's alpha (tools/texture/make_textures.py): the game's
# own wood level on the wood, leather and paper, a soft sheen on the iron. Before, every shape used the game's flat
# default_n.dds, whose alpha is full: shiny everywhere.
# the shapes the DLL finds by name to give each placed object its own texture (DKS-4)
SHAPE_NAMES = {"Paper": "PosterFace", "Face": "PlaqueFace"}
TILE = 32.0  # game units per repeat of the wood and iron textures


class Parts:
    """One bmesh per material, in game units."""

    def __init__(self):
        self.meshes = {name: bmesh.new() for name in MATERIALS}

    def box(self, mat, center, size, chamfer=0):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self.merge(mat, bm, chamfer)

    def cylinder(self, mat, center, radius, depth, segments=12, axis="Z", radius2=None):
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segments, radius1=radius,
                              radius2=radius if radius2 is None else radius2, depth=depth)
        rotation = {"Z": Matrix(), "X": Matrix.Rotation(math.pi / 2, 4, "Y"), "Y": Matrix.Rotation(-math.pi / 2, 4, "X")}[axis]
        bmesh.ops.transform(bm, matrix=rotation, verts=bm.verts)
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self.merge(mat, bm)

    def prism(self, mat, profile, start, end, *, axis="X", chamfer=0):
        """Extrude a YZ profile across X, or an XZ profile across Y."""
        rings = [[(at, u, z) if axis == "X" else (u, at, z) for u, z in profile] for at in (start, end)]
        self.loft(mat, rings, chamfer=chamfer)

    def loft(self, mat, rings, *, hollow=False, chamfer=0):
        """Join matching perimeter loops. Close a hollow rim by joining its last loop to its first."""
        bm = bmesh.new()
        loops = [[bm.verts.new(co) for co in ring] for ring in rings]
        if hollow:
            loops.append(loops[0])
        else:
            bm.faces.new(list(reversed(loops[0])))
            bm.faces.new(loops[-1])
        for back, front in zip(loops, loops[1:]):
            for i in range(len(back)):
                j = (i + 1) % len(back)
                bm.faces.new((back[i], back[j], front[j], front[i]))
        self.merge(mat, bm, chamfer)

    def merge(self, mat, part, chamfer=0):
        if chamfer:
            bmesh.ops.recalc_face_normals(part, faces=part.faces)
            bmesh.ops.bevel(part, geom=list(part.edges), offset=chamfer, segments=1, affect="EDGES", clamp_overlap=True)
        target = self.meshes[mat]
        mesh = bpy.data.meshes.new("tmp")
        part.to_mesh(mesh)
        part.free()
        target.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)

    def bounds(self):
        points = [v.co for bm in self.meshes.values() for v in bm.verts]
        lo = Vector(tuple(min(p[i] for p in points) for i in range(3)))
        hi = Vector(tuple(max(p[i] for p in points) for i in range(3)))
        return lo, hi


def sheet(parts, mat, cols, rows, place, uv_of, back_offset):
    """A two-sided grid: place(c, r) -> position, uv_of(c, r) -> (u, v). The front faces away from back_offset."""
    bm = bmesh.new()
    uv = bm.loops.layers.uv.new("UVMap")
    front = [[bm.verts.new(place(c, r)) for c in range(cols + 1)] for r in range(rows + 1)]
    back = [[bm.verts.new(Vector(place(c, r)) + Vector(back_offset)) for c in range(cols + 1)] for r in range(rows + 1)]
    for grid, reverse in ((front, False), (back, True)):
        for r in range(rows):
            for c in range(cols):
                quad = [grid[r][c], grid[r][c + 1], grid[r + 1][c + 1], grid[r + 1][c]]
                coords = [uv_of(c, r), uv_of(c + 1, r), uv_of(c + 1, r + 1), uv_of(c, r + 1)]
                if reverse:
                    quad.reverse()
                    coords.reverse()
                face = bm.faces.new(quad)
                for loop, co in zip(face.loops, coords):
                    loop[uv].uv = co
    # the front must face away from the back: flip both if the winding came out the other way
    bm.normal_update()
    out = -Vector(back_offset).normalized()
    front_faces = [f for f in bm.faces if all(v in {x for row in front for x in row} for v in f.verts)]
    if sum(f.normal.dot(out) for f in front_faces) < 0:
        bmesh.ops.reverse_faces(bm, faces=bm.faces)
    parts.merge(mat, bm)


# ---- the plaque ----------------------------------------------------------------------------------------------------

def bezier(p0, p1, p2, p3, t):
    s = 1 - t
    return tuple(s * s * s * a + 3 * s * s * t * b + 3 * s * t * t * c + t * t * t * d for a, b, c, d in zip(p0, p1, p2, p3))


CURVE = [bezier((190, 100), (190, 168), (150, 208), (100, 232), i / 200) for i in range(201)]


def half_width(sy):
    """DovahHeraldry's heater (Render.cpp): half its width at the renderer's height sy (8 at the top, 232 the point)."""
    if sy <= 100:
        return 90.0
    for (x0, y0), (x1, y1) in zip(CURVE, CURVE[1:]):
        if y0 <= sy <= y1:
            t = (sy - y0) / (y1 - y0) if y1 > y0 else 0
            return (x0 + (x1 - x0) * t) - 100
    return 0.0


PLAQUE_W = 30.0


def build_plaque() -> Parts:
    p = Parts()
    cols, rows = 20, 24
    scale = PLAQUE_W / 180.0

    def point(c, r):
        sy = 8 + 224 * r / rows
        hw = half_width(sy)
        sx = 100 - hw + 2 * hw * c / cols
        # seen from the room (looking towards -Y), the texture's left is +X
        return ((100 - sx) * scale, (120 - sy) * scale)

    def uv(c, r):
        sy = 8 + 224 * r / rows
        hw = half_width(sy)
        sx = 100 - hw + 2 * hw * c / cols
        return ((sx - 10) / 180, 1 - (sy - 8) / 224)

    outline = [point(c, 0) for c in range(cols + 1)]
    outline += [point(cols, r) for r in range(1, rows + 1)]
    outline += [point(0, r) for r in range(rows - 1, 0, -1)]
    # Full-size back, softened outer edge, raised lip, then the bevel down to the face.
    profile = ((1.0, 0.0), (1.0, 1.85), (0.977, 2.9), (0.929, 2.9), (0.9, 2.25))
    p.loft("Wood", [[(x * width, y, z * width) for x, z in outline] for width, y in profile])

    def place_face(c, r):
        x, z = point(c, r)
        # Map the whole heraldic image to the inset. The slight overlap hides the seam at the foot of the bevel.
        return (x * 0.906, 2.3, z * 0.906)

    sheet(p, "Face", cols, rows, place_face, uv, (0, -0.05, 0))
    return p


# ---- posters -------------------------------------------------------------------------------------------------------

POSTER_W, POSTER_H = 32.0, 44.0


def wave(u, v):
    """How far the paper stands off the wall: flat at the nails, curling a little between them and at the edges."""
    return 0.25 + 0.35 * math.sin(u * math.pi) * math.sin(v * math.pi) + 0.25 * (abs(u - 0.5) * 2) ** 3 * math.sin(v * math.pi * 3) ** 2


def nail(p, x, z, y=0.0):
    p.cylinder("Pin", (x, y + 0.6, z), 0.18, 1.2, segments=6, axis="Y")     # the shank, into the wall
    p.cylinder("Pin", (x, y + 1.25, z), 0.65, 0.25, segments=10, axis="Y")  # the head, on the paper


def build_poster() -> Parts:
    p = Parts()
    cols, rows = 16, 22

    def place(c, r):
        u, v = c / cols, r / rows
        return ((0.5 - u) * POSTER_W, wave(u, v), POSTER_H / 2 - v * POSTER_H)

    sheet(p, "Paper", cols, rows, place, lambda c, r: (c / cols, 1 - r / rows), (0, -0.08, 0))
    inset = 2.2
    for sx in (-1, 1):
        for sz in (-1, 1):
            nail(p, sx * (POSTER_W / 2 - inset), sz * (POSTER_H / 2 - inset), 0.0)
    return p


def build_poster_torn() -> Parts:
    """The top of the sheet, ragged where it tore. Each column ends at its own depth, and the rows spread down to it,
    so the texture stays where it was (the top of the poster, as it hung)."""
    p = Parts()
    cols, rows = 28, 8
    rng = random.Random(7)
    # a random walk along the tear, so it wanders rather than zigzags; torn away high at one corner
    depth, d = [], 0.16
    for c in range(cols + 1):
        depth.append(d)
        d = min(0.46, max(0.24, d + rng.uniform(-0.035, 0.05))) if c > 1 else d + 0.07

    def place(c, r):
        u = c / cols
        v = depth[c] * r / rows
        return ((0.5 - u) * POSTER_W, wave(u, v), POSTER_H / 2 - v * POSTER_H)

    sheet(p, "Paper", cols, rows, place, lambda c, r: (c / cols, 1 - depth[c] * r / rows), (0, -0.08, 0))
    inset = 2.2
    for sx in (-1, 1):
        nail(p, sx * (POSTER_W / 2 - inset), POSTER_H / 2 - inset, 0.0)
    return p


def build_poster_sheet() -> Parts:
    """Lying flat, face up, a little curled at the long edges."""
    p = Parts()
    cols, rows = 12, 16

    def place(c, r):
        u, v = c / cols, r / rows
        return ((u - 0.5) * POSTER_W, (0.5 - v) * POSTER_H, 0.6 * (abs(u - 0.5) * 2) ** 2 + 0.15)

    sheet(p, "Paper", cols, rows, place, lambda c, r: (c / cols, 1 - r / rows), (0, 0, -0.08))
    return p


# ---- mounts --------------------------------------------------------------------------------------------------------

def build_mask_mount() -> Parts:
    p = Parts()
    p.box("Wood", (0, 0.95, 0), (22, 1.9, 28), chamfer=0.45)
    p.box("Wood", (0, 1.95, 0), (19.2, 0.6, 25.2), chamfer=0.24)
    for sign in (-1, 1):
        temple = [(2.75, 5.7), (4.0, 7.0), (5.4, 5.1), (5.4, 0.0), (4.0, -1.7), (2.75, 0.0)]
        # Taper from the broad foot to the pads, inside the old support's envelope near the mask.
        p.loft("Wood", [[(sign * (x * scale + shift), y, z) for x, z in temple]
                       for scale, shift, y in ((1.12, 0.2, 2.1), (1.0, 0.0, 10.95), (0.89, 0.44, 12.2))])
        pad = [(sign * (x * 0.75 + 1.0), z * 0.83) for x, z in temple]
        p.prism("Leather", pad, 12.0, 12.6, axis="Y", chamfer=0.22)
        brace = [(3.85, -0.5), (5.0, -1.0), (2.75, -6.2), (1.5, -6.3)]
        p.prism("Wood", [(sign * x, z) for x, z in brace], 2.1, 4.1, axis="Y", chamfer=0.25)
    # The shallow curved chin seat cups the lower edge. The leather follows the same profile.
    p.prism("Wood", [(2.1, -5.3), (8.8, -6.6), (12.1, -5.9), (12.65, -4.6), (8.5, -4.9), (2.1, -4.4)],
            -3.35, 3.35, chamfer=0.3)
    p.prism("Leather", [(8.9, -5.1), (12.2, -5.0), (12.55, -4.55), (12.05, -4.25), (8.85, -4.7)],
            -2.9, 2.9, chamfer=0.12)
    return p


def build_club_mount() -> Parts:
    p = Parts()
    p.box("Wood", (0, 1.05, 0), (80, 2.1, 12), chamfer=0.48)
    p.box("Wood", (0, 2.12, 0), (77.6, 0.65, 9.6), chamfer=0.28)
    for x in (-26, 26):
        p.box("Iron", (x, 2.65, -0.2), (8.2, 0.65, 8.4), chamfer=0.2)
        for dx in (-2.9, 2.9):
            for z in (-3.2, 2.8):
                p.cylinder("Iron", (x + dx, 3.12, z), 0.56, 0.46, segments=9, axis="Y", radius2=0.39)
        # Inside of the cradle meets the original hook's seat, about two units below the mount origin.
        profile = [(2.8, 0.25), (3.9, -1.25), (5.1, -2.05), (6.1, -2.0), (7.1, -1.1),
                   (7.8, 0.7), (8.05, 2.9), (9.0, 2.9), (8.95, 0.5), (8.35, -1.6),
                   (7.25, -3.0), (6.0, -3.6), (4.7, -3.55), (3.5, -3.0), (2.8, -2.15)]
        p.prism("Iron", profile, x - 1.65, x + 1.65, chamfer=0.25)
    return p



def front_rectangle(y, width, height, z):
    """A loop facing the room, described by half its width and height."""
    return [(-width, y, z - height), (width, y, z - height), (width, y, z + height), (-width, y, z + height)]


def along(a, b):
    """A frame at a whose +Z points to b. Its +Y stays the world's +Y for a direction in the XZ plane (on the wall)."""
    a, b = Vector(a), Vector(b)
    z = (b - a).normalized()
    x = Vector((0, 1, 0)).cross(z).normalized()
    m = Matrix((x, z.cross(x), z)).transposed().to_4x4()
    m.translation = a
    return m


def turned(p, matrix, build):
    """build(parts) in a frame of its own, then moved by matrix into p."""
    part = Parts()
    build(part)
    for mat, bm in part.meshes.items():
        bmesh.ops.transform(bm, matrix=matrix, verts=bm.verts)
        p.merge(mat, bm)


def rod(p, mat, a, b, radius, segments=6):
    length = (Vector(b) - Vector(a)).length
    turned(p, along(a, b), lambda q: q.cylinder(mat, (0, 0, length / 2), radius, length, segments=segments))


def strip(p, mat, a, b, width, thickness):
    """A flat band from a to b, its face to the room."""
    length = (Vector(b) - Vector(a)).length
    turned(p, along(a, b), lambda q: q.box(mat, (0, 0, length / 2), (width, thickness, length)))


def frame(p, width, height, profile):
    """An oak frame width x height outside. profile runs (in from the outer edge, out from the wall) from the outer
    back corner over the moulding to the inner back corner; the last loop joins the first across the back."""
    p.loft("Wood", [front_rectangle(y, width / 2 - d, height / 2 - d, 0) for d, y in profile], hollow=True)


def frame_face(p, width, height, y):
    """The face in the frame's opening, its edges a little under the frame. UVs 0..1 across it, the top at v = 1."""
    cols, rows = 8, 10
    sheet(p, "Paper", cols, rows, lambda c, r: ((0.5 - c / cols) * width, y, height / 2 - r / rows * height),
          lambda c, r: (c / cols, 1 - r / rows), (0, -0.05, 0))


def build_picture_frame() -> Parts:
    p = Parts()
    width, height, rim = 30.0, 38.0, 3.0
    frame(p, width, height, ((0.0, 0.0), (0.0, 1.5), (0.3, 2.25), (0.8, 2.5), (1.4, 2.3), (1.8, 1.9), (2.2, 2.1),
                             (2.6, 1.95), (3.0, 1.3), (3.0, 0.0)))
    p.box("Wood", (0, 0.3, 0), (width - 2 * rim + 0.4, 0.6, height - 2 * rim + 0.4))  # the backing board
    frame_face(p, width - 2 * rim + 0.4, height - 2 * rim + 0.4, 0.8)
    # hung on a cord over a nail: the cord comes up out of the top rail to the shank, under the head
    nail(p, 0, 27.0)
    for x in (-8.0, 8.0):
        rod(p, "Leather", (x, 0.9, 18.6), (0, 0.9, 27.3), 0.15)
    return p


def build_charter_frame() -> Parts:
    p = Parts()
    width, height, rim = 44.0, 56.0, 2.0
    frame(p, width, height, ((0.0, 0.0), (0.0, 1.2), (0.3, 1.8), (1.0, 1.8), (1.5, 1.5), (2.0, 1.0), (2.0, 0.0)))
    p.box("Wood", (0, 0.25, 0), (width - 2 * rim + 0.4, 0.5, height - 2 * rim + 0.4))
    frame_face(p, width - 2 * rim + 0.4, height - 2 * rim + 0.4, 0.6)
    # the ribbon comes out of the bottom rail, through the seal, and ends in two tails
    foot = -height / 2
    for side in (-1, 1):
        strip(p, "Leather", (side * 1.0, 0.45, foot + 1.0), (side * 0.5, 0.45, foot - 6.5), 1.3, 0.15)
        strip(p, "Leather", (side * 0.6, 0.45, foot - 9.0), (side * 2.2, 0.45, foot - 14.5), 1.3, 0.15)
    p.cylinder("Leather", (0, 0.9, foot - 7.5), 2.6, 0.9, segments=18, axis="Y")
    p.cylinder("Leather", (0, 1.45, foot - 7.5), 1.6, 0.25, segments=16, axis="Y", radius2=1.4)
    return p


def build_writing_box() -> Parts:
    """On a table: +Z up, origin at the bottom centre, the low front edge towards +Y. A writing slope with a flat strip
    behind it for the inkwell."""
    p = Parts()
    p.prism("Wood", [(-11.0, 0.0), (11.0, 0.0), (11.0, 7.0), (-4.0, 11.5), (-4.0, 12.0), (-11.0, 12.0)],
            -17.0, 17.0, chamfer=0.2)
    p.prism("Wood", [(11.3, 6.9), (11.3, 7.45), (-4.0, 12.0), (-4.0, 11.5)], -17.15, 17.15, chamfer=0.1)  # the lid
    for x in (-9.0, 9.0):
        p.cylinder("Iron", (x, -4.0, 12.0), 0.45, 4.0, segments=10, axis="X")  # its hinges
    for sx in (-1, 1):
        for sy in (-1, 1):
            top = 6.95 if sy > 0 else 12.15
            for z0, z1 in ((0.0, 2.2), (top - 2.35, top)):
                p.box("Iron", (sx * 15.9, sy * 9.9, (z0 + z1) / 2), (2.6, 2.6, z1 - z0), chamfer=0.12)
    p.box("Iron", (0, 11.15, 4.6), (3.2, 0.3, 2.4), chamfer=0.08)  # the lock plate
    p.box("Leather", (0, 11.32, 4.5), (0.35, 0.1, 0.9))  # its keyhole
    p.cylinder("Iron", (10.0, -7.5, 13.3), 2.0, 2.6, segments=14, radius2=1.5)  # the inkwell
    p.cylinder("Iron", (10.0, -7.5, 14.85), 0.95, 0.5, segments=12)
    root = Vector((10.0, -7.5, 14.0))
    tip = root + Vector((-0.45, -0.12, 0.88)).normalized() * 19.0
    rod(p, "Paper", root, tip, 0.14)

    def vane(q):
        # DKS-64: wide enough to read as a feather from the front
        profile = [(0.15, 6.0), (1.6, 8.0), (2.4, 12.0), (2.1, 16.5), (0.8, 18.8), (0.0, 19.2),
                   (-1.0, 17.5), (-1.5, 13.0), (-1.1, 9.0), (-0.15, 6.5)]
        q.prism("Paper", profile, -0.04, 0.04, axis="Y")

    turned(p, along(root, tip), vane)
    return p


def footprint(x0, x1, y0, y1):
    """The Plaque 160 up the wall, and a pedestal's footprint marked on the floor in front of it by four iron bars."""
    def build() -> Parts:
        p = build_plaque()
        for bm in p.meshes.values():
            bmesh.ops.translate(bm, vec=Vector((0, 0, 160.0)), verts=bm.verts)
        for y in (y0, y1):
            p.box("Iron", ((x0 + x1) / 2, y, 0.5), (x1 - x0 + 1.0, 1.0, 1.0))
        for x in (x0, x1):
            p.box("Iron", (x, (y0 + y1) / 2, 0.5), (1.0, y1 - y0 - 1.0, 1.0))
        return p
    return build


# ---- export (after DovahHeraldry's banner_model.py) ----------------------------------------------------------------

def box_uvs(bm, across=False):
    uv = bm.loops.layers.uv.verify()
    for face in bm.faces:
        n = face.normal
        axis = max(range(3), key=lambda i: abs(n[i]))
        a, b = [(1, 2), (0, 2), (0, 1)][axis]
        if across and axis != 0:
            a, b = b, a
        for loop in face.loops:
            loop[uv].uv = (loop.vert.co[a] / TILE, loop.vert.co[b] / TILE)


def make_material(name):
    diffuse, normal, colour = MATERIALS[name]
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = colour
    mat["BS_Shader_Block_Name"] = "BSLightingShaderProperty"
    mat["BSShaderTextureSet_Diffuse"] = diffuse
    mat["BSShaderTextureSet_Normal"] = normal
    return mat


def canonical_order(bm):
    """Vertices and faces in one fixed order, by position, so the same model is written with the same bytes on every
    build. Blender handed PyNifly MaskMount's faces in a different order between runs: the same triangles, reordered."""
    def at(co):
        return tuple(round(c, 4) for c in co)

    # bmesh sorts by a number: each element's rank in the order wanted
    verts = sorted(bm.verts, key=lambda v: (at(v.co), v.index))
    vrank = {v: i for i, v in enumerate(verts)}
    bm.verts.sort(key=lambda v: vrank[v])
    bm.verts.index_update()
    faces = sorted(bm.faces, key=lambda f: (at(f.calc_center_median()), tuple(sorted(v.index for v in f.verts)), tuple(v.index for v in f.verts)))
    frank = {f: i for i, f in enumerate(faces)}
    bm.faces.sort(key=lambda f: frank[f])
    bm.faces.index_update()


def build_objects(parts: Parts, model, parent, shape_names=SHAPE_NAMES, own_uvs=None):
    """own_uvs: the materials whose shapes bring their own UVs and winding (sheet()), by default the named shapes."""
    own_uvs = shape_names.keys() if own_uvs is None else own_uvs
    objects = []
    for mat_name, bm in parts.meshes.items():
        if not bm.verts:
            continue
        if mat_name not in own_uvs:
            bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
            bm.normal_update()
            box_uvs(bm, across=(model == "ClubMount" and mat_name == "Wood"))
        canonical_order(bm)
        mesh = bpy.data.meshes.new(f"{model}:{mat_name}")
        bm.to_mesh(mesh)
        bm.free()
        mesh.materials.append(make_material(mat_name))
        suffix = "Iron" if mat_name == "Pin" else mat_name
        obj = bpy.data.objects.new(shape_names.get(mat_name, f"{model}{suffix}"), mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = parent
        obj["pynBlockName"] = "BSTriShape"
        objects.append(obj)
    return objects


def add_collision(parts: Parts, body, dynamic=False, min_depth=1.5):
    """One box round it all (at least min_depth deep, so the crosshair finds a sheet of paper): static, or loose
    clutter for the item lying on the ground."""
    from io_scene_nifly.nif import pyn_props

    lo, hi = parts.bounds()
    size, centre = hi - lo, (hi + lo) / 2
    size = Vector((max(size.x, min_depth), max(size.y, min_depth), max(size.z, min_depth)))
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=size, verts=bm.verts)
    bmesh.ops.translate(bm, vec=centre, verts=bm.verts)
    mesh = bpy.data.meshes.new("bhkBoxShape")
    bm.to_mesh(mesh)
    bm.free()
    coll = bpy.data.objects.new("bhkBoxShape", mesh)
    bpy.context.scene.collection.objects.link(coll)
    bpy.context.view_layer.objects.active = coll
    for o in bpy.context.view_layer.objects:
        o.select_set(o is coll)
    bpy.ops.rigidbody.object_add()
    coll["pynCollisionBlockname"] = "bhkCollisionObject"
    if dynamic:
        coll.rigid_body.type = "ACTIVE"
        coll.rigid_body.collision_shape = "CONVEX_HULL"
        coll.rigid_body.mass = 0.5
        pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="CLUTTER", motionSystem="SPHERE_STABILIZED", qualityType="MOVING")
        pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="CLOTH")
    else:
        coll.rigid_body.type = "PASSIVE"
        coll.rigid_body.collision_shape = "BOX"
        coll.rigid_body.mass = 0.0
        pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="STATIC", motionSystem="FIXED", qualityType="FIXED")
        pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="WOOD")
    constraint = body.constraints.new("COPY_TRANSFORMS")
    constraint.target = coll
    return coll


def new_empty(name, parent=None, **props):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    for key, value in props.items():
        obj[key] = value
    return obj


# shapes a model ships with its own names (DKS-62, DKS-63: the face the DLL dresses), and any it ships hidden for the DLL
# to show (none since DKS-70 took the mailbox's envelope out)
EXPORT_SHAPES = {
    # DKS-62, DKS-63, DKS-64: the face the DLL dresses with the portrait or the charter; the box has none
    "PictureFrame": ({"Paper": "PortraitFace"}, None, ()),
    "CharterFrame": ({"Paper": "CharterFace"}, None, ()),
    "WritingBox": ({}, None, ()),
}
HIDDEN_FLAGS = "HIDDEN"  # the other shapes ship with no flags; this is theirs with the cull bit


def export(name, parts: Parts, out_dir, dynamic=False):
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    root = new_empty(name, pynRoot=True, pynBlockName="BSFadeNode", pynNodeName=name, PYN_GAME="SKYRIMSE")
    body = new_empty("Body", root, pynBlockName="NiNode", pynNodeName="Body")
    lo, hi = parts.bounds()
    coll = add_collision(parts, body, dynamic)
    shape_names, own_uvs, hidden = EXPORT_SHAPES.get(name, (SHAPE_NAMES, None, ()))
    meshes = build_objects(parts, name, body, shape_names, own_uvs)
    for obj in meshes:
        if obj.name in hidden:
            obj["pynNodeFlags"] = HIDDEN_FLAGS
    from io_scene_nifly.nif import pyn_props
    bsx = new_empty("BSXFlags", root)
    pyn_props.set_group(bsx, "pyn_bsxflags", name="BSX", value="HAVOC | DYNAMIC" if dynamic else "HAVOC")
    for o in bpy.context.view_layer.objects:
        o.select_set(o in (root, body, coll, bsx, *meshes))
    bpy.context.view_layer.objects.active = root
    path = os.path.join(out_dir, "meshes", "DovahHubKeepsakes", f"{name}.nif")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", preserve_hierarchy=True)
    faces = sum(len(m.data.polygons) for m in meshes)
    print(f"EXPORT {name}: {result} -> {path} ({faces} faces, {len(meshes)} shapes, bounds "
          f"{tuple(round(v, 1) for v in lo)} {tuple(round(v, 1) for v in hi)})")
    return meshes, coll


def stage(name, parts: Parts, shape_names, own_uvs):
    """A concept: its shapes made as export() makes them, for render() only. Nothing is written."""
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    lo, hi = parts.bounds()
    meshes = build_objects(parts, name, None, shape_names, own_uvs)
    faces = sum(len(m.data.polygons) for m in meshes)
    print(f"CONCEPT {name}: {faces} faces, shapes {', '.join(sorted(m.name for m in meshes))}, bounds "
          f"{tuple(round(v, 1) for v in lo)} {tuple(round(v, 1) for v in hi)}")
    return meshes


def render(name, meshes, coll, preview_dir, target, scale, flat=False, textures=None, view=None, floor=False):
    """textures: a PNG per shape name or material name. view: the camera's offset from the target, if not the usual.
    floor: a floor at z = 0 as well (in front of the wall for a wall piece)."""
    if coll:
        coll.hide_render = True
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE" if textures else "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_backface_culling = True  # as the game draws it: a wrong winding shows as a hole
    scene.render.resolution_x, scene.render.resolution_y = 700, 700
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    if textures:
        for obj in meshes:
            mat = obj.data.materials[0]
            image_path = textures.get(obj.name) or textures.get(mat.name)
            if not image_path:
                continue
            mat.use_nodes = True
            tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
            tex.image = bpy.data.images.load(image_path)
            bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
            mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if not flat:
        wall = bpy.data.objects.new("Wall", bpy.data.meshes.new("Wall"))
        bm = bmesh.new()
        bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=scale)
        bmesh.ops.transform(bm, matrix=Matrix.Rotation(-math.pi / 2, 4, "X"), verts=bm.verts)
        bmesh.ops.translate(bm, vec=(target[0], -0.3, target[2]), verts=bm.verts)
        bm.to_mesh(wall.data)
        bm.free()
        wall_mat = bpy.data.materials.new("WallPreview")
        wall_mat.diffuse_color = (0.42, 0.38, 0.33, 1.0)
        wall.data.materials.append(wall_mat)
        scene.collection.objects.link(wall)
    if floor:
        x0, x1 = target[0] - 3 * scale, target[0] + 3 * scale
        y0, y1 = (target[1] - 3 * scale, target[1] + 3 * scale) if flat else (-0.3, 3 * scale)
        ground = bpy.data.objects.new("Floor", bpy.data.meshes.new("Floor"))
        ground.data.from_pydata([(x0, y0, 0), (x1, y0, 0), (x1, y1, 0), (x0, y1, 0)], [], [(0, 1, 2, 3)])
        floor_mat = bpy.data.materials.new("FloorPreview")
        floor_mat.diffuse_color = (0.52, 0.49, 0.44, 1.0)
        ground.data.materials.append(floor_mat)
        scene.collection.objects.link(ground)
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = scale
    target = Vector(target)
    cam.location = target + (Vector(view) if view else Vector((40, 60, 120)) if flat else Vector((60, 150, 25)))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    os.makedirs(preview_dir, exist_ok=True)
    scene.render.filepath = os.path.join(preview_dir, f"{name}.png")
    bpy.ops.render.render(write_still=True)
    print(f"PREVIEW {name}: {scene.render.filepath}")


MODELS = [
    # name, builder, dynamic, preview target, preview scale, lying flat
    ("Plaque", build_plaque, False, (0, 1, 0), 52, False),
    ("Poster", build_poster, False, (0, 0.5, 0), 60, False),
    ("PosterTorn", build_poster_torn, False, (0, 0.5, 14), 60, False),
    ("PosterSheet", build_poster_sheet, True, (0, 0, 0), 60, True),
    ("MaskMount", build_mask_mount, False, (0, 4, 0), 44, False),
    ("ClubMount", build_club_mount, False, (0, 3, 0), 95, False),
    ("PictureFrame", build_picture_frame, False, (0, 1, 4), 62, False),  # DKS-62
    ("CharterFrame", build_charter_frame, False, (0, 1, -7), 90, False),  # DKS-63
    ("WritingBox", build_writing_box, False, (0, 0, 12), 52, True),  # DKS-64: a table piece
]

CONCEPTS = [
    # name, builder, shape names, materials keeping their own UVs (None: the named ones), preview target, preview scale,
    # a table piece, camera offset (None: as for the models), a floor
    ("FootprintSmall", footprint(-40.4, 41.2, 2.0, 91.3), SHAPE_NAMES, None, (0, 50, 84), 250, False,
     (70, 260, 200), True),
    ("FootprintLarge", footprint(-80.0, 80.9, 2.0, 101.3), SHAPE_NAMES, None, (0, 50, 84), 250, False,
     (70, 260, 200), True),
]


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out")
    parser.add_argument("--previews")
    parser.add_argument("--textures", help="a folder of PNGs from make_textures.py --previews, for the previews only")
    parser.add_argument("--concepts", help="a folder for previews of the concept models, which are never exported")
    parser.add_argument("--concept-textures", help="a folder with portrait.png and charter.png for the concepts' faces")
    args = parser.parse_args(argv)
    if (args.out or not args.concepts) and not (args.out and args.previews):
        parser.error("the models need --out and --previews (--concepts alone builds only the concepts)")
    addon_utils.enable("io_scene_nifly", default_set=True)
    textures = None
    if args.textures:
        textures = {material: os.path.join(os.path.abspath(args.textures), f"texture-{texture}.png")
                    for material, texture in (("Paper", "poster"), ("Face", "plaque"), ("Wood", "oak"),
                                              ("Iron", "forged_iron"), ("Leather", "leather"))}
    if args.out:
        args.out, args.previews = os.path.abspath(args.out), os.path.abspath(args.previews)
        for name, builder, dynamic, target, scale, flat in MODELS:
            meshes, coll = export(name, builder(), args.out, dynamic)
            render(name, meshes, coll, args.previews, target, scale, flat, textures)
    if args.concepts:
        faces = dict(textures or {})
        for shape, file in (("PortraitFace", "portrait.png"), ("CharterFace", "charter.png")):
            path = os.path.join(os.path.abspath(args.concept_textures), file) if args.concept_textures else ""
            if os.path.isfile(path):
                faces[shape] = path
        for name, builder, shape_names, own_uvs, target, scale, flat, view, floor in CONCEPTS:
            meshes = stage(name, builder(), shape_names, own_uvs)
            render(name, meshes, None, os.path.abspath(args.concepts), target, scale, flat, faces or None, view, floor)


if __name__ == "__main__":
    main()
