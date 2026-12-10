"""Builds DovahHeraldry's banners from scratch and exports them as Skyrim SE NIFs: the home banner (DHR-30), the
standing banner and its packed form (DHR-34).

    blender --background --factory-startup --python tools/blender/banner_model.py -- \
        --out build/models --previews build/previews

Every vertex comes from the primitives below; no game mesh is read. The iron parts name a vanilla texture by path
(the game supplies it), so nothing game-derived is written. The cloth names DovahHeraldry's own texture: the plain
linen one shipped with the mod, which the DLL replaces with the player's design once the banner is in the world.

The design is ours and deliberately unlike the hold banners (long cloth from a wooden crossbar on cords, with a
fringe): a 5:6 cloth, nearly square, hanging from an iron rod with ball finials, held off the wall by two iron
brackets on wall plates, with soft folds that deepen towards a straight hem.

The origin is on the wall at the rod's height; the wall is the XZ plane and the banner hangs in front of it, towards
+Y (the side the ESP turns into the room). One box collision (static layer) and BSXFlags HAVOC.

The standing banner is the same cloth on an iron pole with a weighted round foot, origin on the ground at the pole,
front towards +Y; the DLL turns it to face the player who sets it down. Its packed form, the item in the inventory, is
the pole with the cloth rolled round it and bound, lying along X: dynamic clutter collision, as the game's own loose
items have.

The hanging cloth moves (DHR-82): it and its binding are skinned to a few bones of the mesh's own, which looping
sequences on the root's controller manager drift a little, as the game's own moving flags are made; see add_sway.

Writes <out>/meshes/DovahHeraldry/{Banner,StandingBanner,BannerPacked}.nif and a preview of each in <previews>
(Workbench render, flat colours).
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
from mesh_detail import BRONZE, IRON, LEATHER, solid_strip, tint_bronze

CLOTH_TEXTURE = r"textures\DovahHeraldry\banner.dds"
MATERIALS = {
    # name: (diffuse, normal, preview colour)
    # DHR-82: its own normal map, a canvas weave (tools/texture/linen_normal.py, "canvas"): heavy woven cloth, matte,
    # where the game's flat default_n.dds shone like a board
    "Cloth": (CLOTH_TEXTURE, r"textures\DovahHeraldry\canvas_n.dds", (0.78, 0.72, 0.60, 1.0)),
    "Iron": IRON,
    "Leather": LEATHER,
    "Bronze": BRONZE,
}
TILE = 32.0  # game units per repeat of the iron texture

# the cloth, in game units (about 1.43 cm each): 60 wide, 72 tall, 7 in front of the wall
CLOTH_W, CLOTH_H, CLOTH_Y = 60.0, 72.0, 7.0
ROD_R = 1.1
COLS, ROWS = 24, 28
STANDING_ROD_Z, STANDING_ROD_Y = 186.0, 3.4  # the standing banner's crossbar: its height, and how far before the pole


class Parts:
    """One bmesh per material, in game units: X along the wall, Y out of it, Z up."""

    def __init__(self, dressable=True):
        self.meshes = {name: bmesh.new() for name in MATERIALS}
        self.dressable = dressable

    def box(self, mat, center, size, bevel=0.0):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
        if bevel > 0:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel, segments=1, affect="EDGES")
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self._merge(mat, bm)

    def bar(self, mat, a, b, thickness):
        """A square bar from point a to point b."""
        a, b = Vector(a), Vector(b)
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        bmesh.ops.scale(bm, vec=Vector((thickness, thickness, (b - a).length)), verts=bm.verts)
        rotation = (b - a).to_track_quat("Z", "Y").to_matrix().to_4x4()
        bmesh.ops.transform(bm, matrix=rotation, verts=bm.verts)
        bmesh.ops.translate(bm, vec=(a + b) / 2, verts=bm.verts)
        self._merge(mat, bm)

    def cylinder(self, mat, center, radius, depth, segments=12, axis="Z", radius2=None):
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segments, radius1=radius,
                              radius2=radius if radius2 is None else radius2, depth=depth)
        rotation = {"Z": Matrix(), "X": Matrix.Rotation(math.pi / 2, 4, "Y"), "Y": Matrix.Rotation(math.pi / 2, 4, "X")}[axis]
        bmesh.ops.transform(bm, matrix=rotation, verts=bm.verts)
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self._merge(mat, bm)

    def ball(self, mat, center, radius, u=10, v=6):
        """A UV sphere, built here vertex by vertex: Blender's create_uvsphere lists the same sphere's vertices in a
        different order on each call, so the meshes came out different bytes from build to build."""
        bm = bmesh.new()
        top = bm.verts.new((0, 0, radius))
        rings = []
        for k in range(1, v):
            t = math.pi * k / v
            rings.append([bm.verts.new((radius * math.sin(t) * math.cos(2 * math.pi * j / u), radius * math.sin(t) * math.sin(2 * math.pi * j / u),
                                        radius * math.cos(t))) for j in range(u)])
        bottom = bm.verts.new((0, 0, -radius))
        for j in range(u):
            n = (j + 1) % u
            bm.faces.new((top, rings[0][j], rings[0][n]))
            for k in range(len(rings) - 1):
                bm.faces.new((rings[k][j], rings[k + 1][j], rings[k + 1][n], rings[k][n]))
            bm.faces.new((rings[-1][j], bottom, rings[-1][n]))
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self._merge(mat, bm)

    def _merge(self, mat, part):
        target = self.meshes[mat]
        mesh = bpy.data.meshes.new("tmp")
        part.to_mesh(mesh)
        part.free()
        target.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)

    def bounds(self):
        points = [v.co for bm in self.meshes.values() for v in bm.verts]
        lo = Vector((min(p.x for p in points), min(p.y for p in points), min(p.z for p in points)))
        hi = Vector((max(p.x for p in points), max(p.y for p in points), max(p.z for p in points)))
        return lo, hi


def cloth_depth(u, t):
    """How far a point of the cloth stands out from its plane: u across (0..1), t down (0 at the rod, 1 at the hem).
    Soft folds that start where the cloth leaves the rod and deepen towards the hem."""
    folds = math.sin(u * math.pi * 5.0) * 0.9 + math.sin(u * math.pi * 2.0 + 0.6) * 0.5
    folds *= (0.15 + 0.85 * t) * 1.6
    return folds + (0.94 * math.sin(7 * math.pi * u + 0.5) + 0.45 * math.sin(3 * math.pi * u)) * t ** 1.6


LOOP_SPACING = 11.0  # the leather loops hang the cloth at x = 0, +-11 and +-22 (add_hangers)
SAG = 0.9            # DHR-82: how far the top edge dips between two loops, as heavy cloth does


def top_sag(x):
    """How far the cloth's top dips at x: nothing at a loop, SAG midway between two, and a little at the corners,
    which hang from the outer loops."""
    ax = abs(x)
    if ax <= 2 * LOOP_SPACING:
        return SAG * math.sin(math.pi * ax / LOOP_SPACING) ** 2
    return 0.6 * SAG * math.sin(min(1.0, (ax - 2 * LOOP_SPACING) / (CLOTH_W / 2 - 2 * LOOP_SPACING)) * math.pi / 2)


def cloth_point(u, t, y0, rod_z):
    x = (0.5 - u) * CLOTH_W * (1 - 0.02 * t)
    z = rod_z - ROD_R - 0.4 - t * CLOTH_H - 4.2 * t ** 5 * (1 - abs(2 * u - 1))
    # DHR-82: the sag between the loops fades out a fifth of the way down, where the cloth's own weight evens it
    z -= top_sag(x) * (1 - min(1.0, t / 0.2)) ** 2
    return Vector((x, y0 + cloth_depth(u, t), z))


def add_binding(p, y0, rod_z):
    """Leather sewn around the outer edge of both faces."""
    perimeter = [(i / COLS, 0) for i in range(COLS)]
    perimeter += [(1, i / ROWS) for i in range(ROWS)]
    perimeter += [(1 - i / COLS, 1) for i in range(COLS)]
    perimeter += [(0, 1 - i / ROWS) for i in range(ROWS)]
    inset_u, inset_t = 0.014, 0.012
    front, back = Vector((0, 0.10, 0)), Vector((0, -0.25, 0))
    sections = []
    for u, t in perimeter:
        edge = cloth_point(u, t, y0, rod_z)
        inner = cloth_point(inset_u + (1 - 2 * inset_u) * u, inset_t + (1 - 2 * inset_t) * t, y0, rod_z)
        sections.append((edge + front, inner + front, inner + back, edge + back))
    solid_strip(p.meshes["Leather"], sections, closed=True)


def add_hangers(p, y, z):
    """Five leather loops from the crossbar down onto the bound cloth."""
    for x in (-22, -11, 0, 11, 22):
        sections = []
        for i in range(19):
            a = math.radians(-75 + 330 * i / 18)
            vec = Vector((0, math.cos(a), math.sin(a)))
            centre = Vector((x, y, z))
            sections.append(tuple(centre + Vector((dx, 0, 0)) + r * vec
                                  for dx, r in ((-0.95, 1.18), (0.95, 1.18), (0.95, 1.55), (-0.95, 1.55))))
        drop = Vector((0, 0, -3.7))
        sections = [tuple(v + drop for v in sections[0]), *sections, tuple(v + drop for v in sections[-1])]
        solid_strip(p.meshes["Leather"], sections)
    for x in (-34.2, 34.2):
        p.cylinder("Bronze", (x, y, z), 1.98, 0.4, axis="X")


def add_cloth(p: Parts, y0=CLOTH_Y, rod_z=0.0):
    """The cloth as a grid with its own UVs: the whole square texture over the whole cloth, top of the texture at the
    rod (y0 out from the wall or pole, the rod at rod_z). A back face (the same grid, reversed) so it never shows
    through from a side angle, and so a standing banner shows the design from behind too."""
    bm = bmesh.new()
    uv = bm.loops.layers.uv.new("UVMap")
    grid = []
    for r in range(ROWS + 1):
        t = r / ROWS
        row = []
        for c in range(COLS + 1):
            u = c / COLS
            row.append(bm.verts.new(cloth_point(u, t, y0, rod_z)))
        grid.append(row)
    for back in (False, True):
        for r in range(ROWS):
            for c in range(COLS):
                quad = [grid[r][c], grid[r + 1][c], grid[r + 1][c + 1], grid[r][c + 1]]
                coords = [(c / COLS, 1 - r / ROWS), (c / COLS, 1 - (r + 1) / ROWS), ((c + 1) / COLS, 1 - (r + 1) / ROWS), ((c + 1) / COLS, 1 - r / ROWS)]
                # with x running from +X, this order winds towards the wall: the front (into the room) is the reverse
                if not back:
                    quad.reverse()
                    coords.reverse()
                try:
                    face = bm.faces.new(quad)
                except ValueError:  # the back face of a quad already used: duplicate its verts
                    quad = [bm.verts.new(v.co - Vector((0, 0.15, 0))) for v in quad]
                    face = bm.faces.new(quad)
                for loop, co in zip(face.loops, coords):
                    loop[uv].uv = co
    # the front faces +Y (into the room); the back faces the wall
    for face in bm.faces:
        face.normal_update()
    p._merge("Cloth", bm)
    add_binding(p, y0, rod_z)


# ---- DHR-82: the banners move ---------------------------------------------------------------------------------------
# HDT-SMP moves cloth on actors only (the player's build hooks worn armour, never a placed object), so a banner in the
# world moves the way every moving flag in the player's game does (DHR-BANNER-PHYSICS.md in the PO folder): its cloth is
# skinned to a few bones in the mesh, and a looping keyframed sequence on the mesh's own controller manager moves them.
# As the game's indoor banners do, the bones only drift (no turning), so nothing here depends on an axis convention.
# The bone at the rod never moves; the one mid-cloth a little; the two at the hem the most, out of step, so a slow
# ripple crosses the cloth. They only ever move out from the cloth's front, away from the wall or the pole behind it.
# Two sequences: "SpecialIdle", a breeze outdoors, and "IndoorIdle", air moving in a room, almost still. The DLL
# plays the one for where the banner is.
SWAY_MID = 0.45  # how far down the cloth (0 at the rod, 1 at the hem) the middle bone sits
SWAY_BONES = ("BannerSwayRod", "BannerSwayMid", "BannerSwayHemL", "BannerSwayHemR")
SWAY_FPS = 30
SEQUENCES = {
    # name: (loop seconds, how far the middle moves out, how far the hem moves out); the hem at most a twentieth of
    # the cloth's 72 units outdoors, and under a hundredth indoors
    "SpecialIdle": (6.0, 1.0, 3.4),
    "IndoorIdle": (10.0, 0.15, 0.6),
}
# each bone's place in the loop (radians), so the hem lags the middle and its two halves differ
SWAY_PHASE = {"BannerSwayMid": 0.0, "BannerSwayHemL": 0.9, "BannerSwayHemR": 1.8}


def smoothstep(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def sway_place(x, z, rod_z):
    """Where a point lies on the cloth: (u across, 0 at +X; t down, 0 at the rod), clamped to the cloth."""
    u = min(1.0, max(0.0, 0.5 - x / CLOTH_W))
    t = min(1.0, max(0.0, (rod_z - ROD_R - 0.4 - z) / CLOTH_H))
    return u, t


def sway_weights(x, z, rod_z):
    """The bones a point of the cloth (or its binding, or a loop at the rod) follows, and how much."""
    u, t = sway_place(x, z, rod_z)
    if t <= SWAY_MID:
        a = smoothstep(t / SWAY_MID)
        out = {"BannerSwayRod": 1 - a, "BannerSwayMid": a}
    else:
        a = smoothstep((t - SWAY_MID) / (1 - SWAY_MID))
        side = smoothstep((u - 0.2) / 0.6)  # 0 on the +X half, 1 on the -X half, blended across the middle
        out = {"BannerSwayMid": 1 - a, "BannerSwayHemL": a * (1 - side), "BannerSwayHemR": a * side}
    return {k: v for k, v in out.items() if v > 1e-4}


def sway_heads(y0, rod_z):
    return {"BannerSwayRod": Vector((0, y0, rod_z - ROD_R)), "BannerSwayMid": cloth_point(0.5, SWAY_MID, y0, rod_z),
            "BannerSwayHemL": cloth_point(0.25, 1.0, y0, rod_z), "BannerSwayHemR": cloth_point(0.75, 1.0, y0, rod_z)}


def sway_offset(bone, seconds, loop, mid, hem):
    """How far a bone has drifted at a moment of the loop: out from the cloth's front (+Y) and a little sideways. Whole
    numbers of cycles per loop, so it joins up without a jump."""
    if bone == "BannerSwayRod":
        return Vector((0, 0, 0))
    amp = mid if bone == "BannerSwayMid" else hem
    phase = SWAY_PHASE[bone]
    w = 2 * math.pi * seconds / loop
    out = 0.5 - 0.5 * math.cos(w + phase)                      # 0..1, once a loop
    out = 0.8 * out + 0.2 * (0.5 - 0.5 * math.cos(2 * w + 2 * phase + 0.4))  # a little gust within it
    side = 0.25 * math.sin(w + phase + 0.7)
    return Vector((side * amp, out * amp, 0.0))


def add_sway(meshes, parent, y0, rod_z):
    """The bones, the cloth and binding skinned to them, and the two looping sequences. Returns the armature."""
    arm_data = bpy.data.armatures.new("BannerSway")
    arma = bpy.data.objects.new("BannerSway", arm_data)
    bpy.context.scene.collection.objects.link(arma)
    arma.parent = parent
    bpy.context.view_layer.objects.active = arma
    for o in bpy.context.view_layer.objects:
        o.select_set(o is arma)
    bpy.ops.object.mode_set(mode="EDIT")
    heads = sway_heads(y0, rod_z)
    for name in SWAY_BONES:
        bone = arm_data.edit_bones.new(name)
        # along +Y with no roll: the bone's rest frame is the banner's own, so a drift is written as it is meant
        bone.head = heads[name]
        bone.tail = heads[name] + Vector((0, 4, 0))
        bone.roll = 0.0
    bpy.ops.object.mode_set(mode="OBJECT")
    for obj in meshes:
        if obj.name not in ("BannerCloth", "BannerLeather"):
            continue
        groups = {n: obj.vertex_groups.new(name=n) for n in SWAY_BONES}
        for v in obj.data.vertices:
            for n, w in sway_weights(v.co.x, v.co.z, rod_z).items():
                groups[n].add([v.index], w, "REPLACE")
        obj.parent = arma
        mod = obj.modifiers.new("Armature", "ARMATURE")
        mod.object = arma
    bpy.context.scene.render.fps = SWAY_FPS
    arma.animation_data_create()
    for name, (loop, mid, hem) in SEQUENCES.items():
        act = bpy.data.actions.new(name)
        act["pynController"] = "NiControllerSequence"
        arma.animation_data.action = act
        last = int(round(loop * SWAY_FPS)) + 1
        for frame in sorted(set(range(1, last, 3)) | {last}):  # ten keys a second, and the last equal to the first
            seconds = (frame - 1) / SWAY_FPS
            for n in SWAY_BONES:
                pb = arma.pose.bones[n]
                pb.location = sway_offset(n, seconds % loop, loop, mid, hem)
                pb.keyframe_insert("location", frame=frame)
        act.use_frame_range = True
        act.frame_start, act.frame_end = 1, last
        act.use_cyclic = True
    # one of the sequences stays assigned: PyNifly 29.1 exports an armature with animation data but no action as a loose
    # animation and fails; with a named sequence assigned it leaves it to the controller manager. The bones and the
    # mesh are written at rest either way.
    arma.animation_data.action = bpy.data.actions["IndoorIdle"]
    return arma


def build_wall() -> Parts:
    p = Parts()
    add_cloth(p)
    # the rod, a little longer than the cloth, with a ball and collar at each end
    rod_len = CLOTH_W + 10
    p.cylinder("Iron", (0, CLOTH_Y, 0), ROD_R, rod_len, segments=10, axis="X")
    for side in (-1, 1):
        x = side * rod_len / 2
        p.cylinder("Iron", (x - side * 0.8, CLOTH_Y, 0), 1.9, 1.6, segments=10, axis="X")   # collar
        p.ball("Iron", (x + side * 1.6, CLOTH_Y, 0), 2.3)                                      # finial
    # two brackets inside the ends of the cloth: wall plate, arm out to the rod, brace below, and a cradle
    for side in (-1, 1):
        x = side * (CLOTH_W / 2 - 4)
        p.box("Iron", (x, 0.5, -3), (5, 1, 12), bevel=0.3)                                     # wall plate
        p.bar("Iron", (x, 0.5, 0), (x, CLOTH_Y + 1.5, 0), 1.5)                                 # arm
        p.bar("Iron", (x, 0.5, -8), (x, CLOTH_Y - 1.5, -0.6), 1.2)                             # brace
        p.box("Iron", (x, CLOTH_Y, -ROD_R - 0.5), (2.2, 3.4, 1.0))                             # cradle under the rod
        p.cylinder("Iron", (x, CLOTH_Y + 2.3, 0.5), 0.6, 3, segments=6)                        # keeper pin
    add_hangers(p, CLOTH_Y, 0.0)
    return p


def build_standing() -> Parts:
    """A banner that stands anywhere: a round iron foot, a pole, a finial, and the cloth from a crossbar at the top."""
    p = Parts()
    rod_z, rod_y = STANDING_ROD_Z, STANDING_ROD_Y
    add_cloth(p, rod_y, rod_z)
    p.cylinder("Iron", (0, 0, 1.6), 17, 3.2, segments=16)                       # the weighted foot
    for z in (0.65, 2.55):
        p.cylinder("Bronze", (0, 0, z), 17.22, 0.36, segments=16)
    p.cylinder("Iron", (0, 0, 4.6), 7, 2.8, segments=12, radius2=4)              # a boss on it
    p.cylinder("Iron", (0, 0, 100), 1.6, 192, segments=10)                       # the pole
    p.ball("Iron", (0, 0, 198.5), 3.0)                                          # its finial
    rod_len = CLOTH_W + 10
    p.cylinder("Iron", (0, rod_y, rod_z), ROD_R, rod_len, segments=10, axis="X")  # the crossbar, just in front of the pole
    p.cylinder("Iron", (0, 1.6, rod_z), 2.4, 4.2, segments=10)                  # its collar on the pole
    for side in (-1, 1):
        x = side * rod_len / 2
        p.cylinder("Iron", (x - side * 0.8, rod_y, rod_z), 1.9, 1.6, segments=10, axis="X")
        p.ball("Iron", (x + side * 1.6, rod_y, rod_z), 2.3)
    add_hangers(p, rod_y, rod_z)
    return p


def add_roll_layers(p, x, sign):
    """Raised rolled layers exposed on the cut end of the cloth."""
    for radius in (1.6, 2.6, 3.5, 4.45):
        sections = []
        for i in range(20):
            a = 2 * math.pi * i / 20
            sections.append(tuple((x + sign * dx, r * math.cos(a), 5.2 + r * math.sin(a))
                                  for dx, r in ((-0.1, radius), (0.15, radius), (0.15, radius + 0.14), (-0.1, radius + 0.14))))
        solid_strip(p.meshes["Leather"], sections, closed=True)


def build_packed() -> Parts:
    """The standing banner packed for carrying: the pole lying along X with the cloth rolled round it and bound."""
    p = Parts(dressable=False)
    p.cylinder("Iron", (0, 0, 2.2), 1.6, 110, segments=10, axis="X")             # the pole
    p.ball("Iron", (55.5, 0, 2.2), 2.6)                                         # its finial
    p.cylinder("Iron", (-55.5, 0, 2.2), 4.5, 2.2, segments=12, axis="X")         # the foot, taken off and slid on
    p.cylinder("Cloth", (8, 0, 5.2), 5.2, 64, segments=20, axis="X")             # the rolled cloth
    add_roll_layers(p, -24, -1)
    add_roll_layers(p, 40, 1)
    p.bar("Leather", (-23.6, 4.62, 7.55), (39.6, 4.62, 7.55), 0.32)              # the rolled-over lip
    for x in (-14, 8, 30):
        p.cylinder("Leather", (x, 0, 5.2), 5.46, 1.7, segments=20, axis="X")
        # The buckles sit on the near shoulder of the roll, following its tangent.
        a, b = (3.12, 9.95), (4.12, 9.10)
        for dx in (-0.92, 0.92):
            p.bar("Bronze", (x + dx, *a), (x + dx, *b), 0.24)
        for y, z in (a, b):
            p.bar("Bronze", (x - 0.92, y, z), (x + 0.92, y, z), 0.24)
        p.bar("Bronze", (x, *a), (x, *b), 0.13)
    return p


def box_uvs(bm):
    """Box projection by face normal, TILE units per repeat, for the iron."""
    uv = bm.loops.layers.uv.verify()
    for face in bm.faces:
        n = face.normal
        axis = max(range(3), key=lambda i: abs(n[i]))
        a, b = [(1, 2), (0, 2), (0, 1)][axis]
        for loop in face.loops:
            loop[uv].uv = (loop.vert.co[a] / TILE, loop.vert.co[b] / TILE)


def make_material(name):
    diffuse, normal, colour = MATERIALS[name]
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    mat.diffuse_color = colour
    mat["BS_Shader_Block_Name"] = "BSLightingShaderProperty"
    mat["BSShaderTextureSet_Diffuse"] = diffuse
    mat["BSShaderTextureSet_Normal"] = normal
    return mat


def build_objects(parts: Parts, parent):
    objects = []
    for mat_name, bm in parts.meshes.items():
        if not bm.verts:
            continue
        if not bm.loops.layers.uv:
            bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
            bm.normal_update()
            box_uvs(bm)
        mesh = bpy.data.meshes.new(f"Banner:{mat_name}")
        bm.to_mesh(mesh)
        bm.free()
        if mat_name == "Bronze":
            tint_bronze(mesh)
        mesh.materials.append(make_material(mat_name))
        # the cloth's shape is named so the DLL can find it and give it the player's design (DHR-32); a rolled cloth
        # stays plain
        cloth_name = "BannerCloth" if parts.dressable else "BannerRoll"
        obj = bpy.data.objects.new(cloth_name if mat_name == "Cloth" else f"Banner{mat_name}", mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = parent
        obj["pynBlockName"] = "BSTriShape"
        objects.append(obj)
    return objects


def add_collision(parts: Parts, target, dynamic=False):
    """One box round it all: fixed for the hanging banners, or dynamic clutter for the packed banner."""
    from io_scene_nifly.nif import pyn_props
    from io_scene_nifly.pyn.nifconstants import HAVOC_SCALE_FACTOR

    lo, hi = parts.bounds()
    size, centre = hi - lo, (hi + lo) / 2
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
        coll.rigid_body.collision_shape = "BOX"
        coll.rigid_body.mass = 4.0
        pyn_props.set_group(coll, "pyn_collisionobj", flags="ACTIVE | SYNC_ON_UPDATE")
        # Both filters apply to loose items. Havok stores the box's inertia as a padded 3x4 matrix.
        hx, hy, hz = size / (2 * HAVOC_SCALE_FACTOR)
        mass = coll.rigid_body.mass
        ix, iy, iz = (mass / 3 * (hy * hy + hz * hz),
                      mass / 3 * (hx * hx + hz * hz),
                      mass / 3 * (hx * hx + hy * hy))
        pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="CLUTTER", collisionFilterCopy_layer="CLUTTER",
                            motionSystem="SPHERE_STABILIZED", qualityType="MOVING", solverDeactivation="LOW",
                            inertiaMatrix=(ix, 0, 0, 0, 0, iy, 0, 0, 0, 0, iz, 0))
        pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="WOOD")
    else:
        coll.rigid_body.type = "PASSIVE"
        coll.rigid_body.collision_shape = "BOX"
        coll.rigid_body.mass = 0.0
        pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="STATIC", motionSystem="FIXED", qualityType="FIXED")
        pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="CLOTH")
    constraint = target.constraints.new("COPY_TRANSFORMS")
    constraint.target = coll
    return coll


def new_empty(name, parent=None, **props):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    for key, value in props.items():
        obj[key] = value
    return obj


def export(name, parts: Parts, out_dir, dynamic=False, sway=None):
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    # fresh materials for every model: a preview's sample design must never reach the next export
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    # and fresh sequences (DHR-82): PyNifly takes every action whose slot names an armature of this name, so the last
    # model's would be written into this one too, renamed
    for a in list(bpy.data.actions):
        bpy.data.actions.remove(a)
    for a in list(bpy.data.armatures):
        bpy.data.armatures.remove(a)
    root = new_empty(name, pynRoot=True, pynBlockName="BSFadeNode", pynNodeName=name, PYN_GAME="SKYRIMSE")
    body = new_empty("Body", root, pynBlockName="NiNode", pynNodeName="Body")
    lo, hi = parts.bounds()
    # The loose item's collision belongs to the reference root so the whole bundle moves with it.
    coll = add_collision(parts, root if dynamic else body, dynamic)
    meshes = build_objects(parts, body)
    # DHR-82: a banner's cloth sways: its (y out from the wall or pole, z of the rod)
    arma = add_sway(meshes, body, *sway) if sway else None
    from io_scene_nifly.nif import pyn_props
    bsx = new_empty("BSXFlags", root)
    pyn_props.set_group(bsx, "pyn_bsxflags", name="BSX", value="HAVOC | DYNAMIC" if dynamic else ("ANIMATED | HAVOC" if sway else "HAVOC"))

    for o in bpy.context.view_layer.objects:
        o.select_set(o in (root, body, coll, bsx, *meshes, *([arma] if arma else [])))
    bpy.context.view_layer.objects.active = root
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", f"{name}.nif")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", preserve_hierarchy=True)
    tris = sum(len(m.data.polygons) for m in meshes)
    print(f"EXPORT {name}: {result} -> {path} ({tris} faces, {len(meshes)} shapes, bounds {tuple(round(v, 1) for v in lo)} {tuple(round(v, 1) for v in hi)})")
    return meshes, coll


def render(name, meshes, coll, preview_dir, cloth_image=None, target=(0, 4, -36), scale=95, wall=True):
    coll.hide_render = True
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE" if cloth_image else "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_backface_culling = True  # as the game draws it: a wrong winding shows as a hole
    scene.render.resolution_x, scene.render.resolution_y = 800, 900
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    if cloth_image:
        # a preview with a sample design on the cloth (the game shows the player's own)
        image = bpy.data.images.load(cloth_image)
        for obj in meshes:
            mat = obj.data.materials[0]
            mat.use_nodes = True
            nodes = mat.node_tree.nodes
            tex = nodes.new("ShaderNodeTexImage")
            tex.image = image if obj.name == "BannerCloth" else None
            bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
            if obj.name == "BannerCloth":
                mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    # a wall behind it, for the shadow of depth
    if wall:
        add_wall(scene)
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = scale
    target = Vector(target)
    cam.location = target + Vector((70, 160, 30))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    os.makedirs(preview_dir, exist_ok=True)
    scene.render.filepath = os.path.join(preview_dir, f"{name}.png")
    bpy.ops.render.render(write_still=True)
    print(f"PREVIEW {name}: {scene.render.filepath}")


def add_wall(scene):
    wall = bpy.data.objects.new("Wall", bpy.data.meshes.new("Wall"))
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=60)
    bmesh.ops.transform(bm, matrix=Matrix.Rotation(-math.pi / 2, 4, "X"), verts=bm.verts)  # facing the room
    bmesh.ops.translate(bm, vec=(0, -0.2, -30), verts=bm.verts)
    bm.to_mesh(wall.data)
    bm.free()
    wall_mat = bpy.data.materials.new("WallPreview")
    wall_mat.diffuse_color = (0.42, 0.38, 0.33, 1.0)
    wall.data.materials.append(wall_mat)
    scene.collection.objects.link(wall)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    parser.add_argument("--previews", required=True)
    parser.add_argument("--sample", help="an image to put on the cloth in the preview only")
    args = parser.parse_args(argv)
    # Blender reads a relative render path against the (unsaved) blend file, so make both absolute
    args.out, args.previews = os.path.abspath(args.out), os.path.abspath(args.previews)
    addon_utils.enable("io_scene_nifly", default_set=True)
    sample = os.path.abspath(args.sample) if args.sample else None
    meshes, coll = export("Banner", build_wall(), args.out, sway=(CLOTH_Y, 0.0))
    render("Banner", meshes, coll, args.previews, sample)
    meshes, coll = export("StandingBanner", build_standing(), args.out, sway=(STANDING_ROD_Y, STANDING_ROD_Z))
    render("StandingBanner", meshes, coll, args.previews, sample, target=(0, 0, 100), scale=230, wall=False)
    meshes, coll = export("BannerPacked", build_packed(), args.out, dynamic=True)
    render("BannerPacked", meshes, coll, args.previews, None, target=(0, 0, 4), scale=130, wall=False)


if __name__ == "__main__":
    main()
