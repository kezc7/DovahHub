"""Builds DovahHeraldry's heraldic shield (DHR-35) from scratch and exports it as Skyrim SE NIFs.

    blender --background --factory-startup --python tools/blender/shield_model.py -- \\
        --out build/models --previews build/previews [--sample face.png]

Needs PyNifly (io_scene_nifly) enabled in Blender, as banner_model.py does. Nothing is read from the game: the shape
is the renderer's heater (src/core/heraldry/Render.cpp, "M10 8H190V100C190 168 150 208 100 232C50 208 10 168 10 100Z"),
and the game's own textures are named by path only.

A heater shield 48 wide and 60 tall, its face curved round the upright axis, of planks (the back) with an iron edge and
two leather straps behind. Its face is one shape, ShieldFace, mapped so the heater's box (180 x 224 in the renderer)
fills the texture: the DLL gives it the player's arms painted for a shield. It ships with a plain painted face.

As the game's own shields, the mesh is not skinned: the whole model hangs from the skeleton's SHIELD node, named by a
"Prn" string on the root, with its grip at the origin, up along +Y and the face towards -Z. A box collision (a loose
item when dropped, on the weapon layer) and an inventory marker that turns the face to the camera, as theirs have.

Writes <out>/meshes/DovahHeraldry/Shield.nif (the world and third-person model), 1stPersonShield.nif (the same
shield for the first-person skeleton), ShieldOnBack.nif (the same shield hung from XPMSSE's ShieldBack node, for
setups that swap in an OnBack model; Simple Dual Sheath and XPMSSE's own shield-on-back move the normal model instead)
and a preview in <previews>.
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
from mesh_detail import BRONZE, IRON, LEATHER, disc, solid_strip, tint_bronze, tint_mesh

FACE_TEXTURE = r"textures\DovahHeraldry\shield.dds"
MATERIALS = {
    # name: (diffuse, normal, preview colour)
    "Face": (FACE_TEXTURE, r"textures\default_n.dds", (0.80, 0.74, 0.61, 1.0)),
    "Iron": IRON,
    "Wood": (r"textures\clutter\furniturewood01.dds", r"textures\clutter\furniturewood01_n.dds", (0.36, 0.25, 0.16, 1.0)),
    "Leather": LEATHER,
    "Bronze": BRONZE,
    "Joints": (r"textures\clutter\furniturewood01.dds", r"textures\clutter\furniturewood01_n.dds", (0.18, 0.11, 0.07, 1.0)),
}
SHAPE_NAMES = {"Face": "ShieldFace", "Iron": "ShieldIron", "Wood": "ShieldBack", "Leather": "ShieldStraps",
               "Bronze": "ShieldRivets", "Joints": "ShieldPlankJoints"}
TILE = 24.0  # game units per repeat of the iron, wood and leather textures

# the renderer's heater, in its own units (y down)
BOX_X0, BOX_Y0, BOX_W, BOX_H = 10.0, 8.0, 180.0, 224.0
# the shield, in game units: 48 wide, 60 tall (the box's 180:224), the grip a little above the middle
W = 48.0
H = W * BOX_H / BOX_W
TOP = 24.0
DEPTH = 6.0      # how far the middle of the face stands out in front of the grip
BOW = 4.5        # how much the face curves back towards its sides
THICK = 1.3      # the planks
COLS, ROWS = 24, 30
INV_ROTATION = (4712, 0, 0)  # the game's shields: the face to the inventory's camera


def bezier(p0, p1, p2, p3, t):
    s = 1 - t
    return tuple(s * s * s * a + 3 * s * s * t * b + 3 * s * t * t * c + t * t * t * d for a, b, c, d in zip(p0, p1, p2, p3))


# the heater's right-hand curve, sampled: (x, y) in the renderer's units, from the side down to the point
CURVE = [bezier((190, 100), (190, 168), (150, 208), (100, 232), i / 200) for i in range(201)]


def half_width(sy):
    """Half the heater's width at the renderer's height sy (8 at the top, 232 at the point)."""
    if sy <= 100:
        return 90.0
    for (x0, y0), (x1, y1) in zip(CURVE, CURVE[1:]):
        if y0 <= sy <= y1:
            t = (sy - y0) / (y1 - y0) if y1 > y0 else 0
            return (x0 + (x1 - x0) * t) - 100
    return 0.0


def to_game(sx, sy):
    """The renderer's (x, y) on the shield: u across the box (0 on the viewer's left, which is +X seen from the front,
    -Z), v down it."""
    u = (sx - BOX_X0) / BOX_W
    v = (sy - BOX_Y0) / BOX_H
    return (0.5 - u) * W, TOP - v * H, u, v


def front_z(x):
    return -DEPTH + BOW * (x / (W / 2)) ** 2


class Parts:
    def __init__(self):
        self.meshes = {name: bmesh.new() for name in MATERIALS}

    def _merge(self, mat, part):
        target = self.meshes[mat]
        mesh = bpy.data.meshes.new("tmp")
        part.to_mesh(mesh)
        part.free()
        target.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)

    def box(self, mat, center, size):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
        bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
        self._merge(mat, bm)

    def bounds(self):
        pts = [v.co for bm in self.meshes.values() for v in bm.verts]
        lo = Vector(tuple(min(p[i] for p in pts) for i in range(3)))
        hi = Vector(tuple(max(p[i] for p in pts) for i in range(3)))
        return lo, hi


def face_grid():
    """Rows across the heater from the top to the point, each spread over the heater's width at its height: the grid
    follows the outline exactly. Returns rows of (x, y, u, v)."""
    rows = []
    for r in range(ROWS + 1):
        sy = BOX_Y0 + BOX_H * r / ROWS
        hw = half_width(sy)
        row = []
        for c in range(COLS + 1):
            sx = 100 - hw + 2 * hw * c / COLS
            row.append(to_game(sx, sy))
        rows.append(row)
    return rows


def add_face_and_back(p: Parts):
    """The painted face (UVs from the renderer's box, so the texture lands exactly on the outline), the planks behind
    it, and the iron edge round both."""
    rows = face_grid()
    face = bmesh.new()
    uv = face.loops.layers.uv.new("UVMap")
    back = bmesh.new()
    fv = [[face.verts.new((x, y, front_z(x))) for (x, y, u, v) in row] for row in rows]
    bv = [[back.verts.new((x, y, front_z(x) + THICK)) for (x, y, u, v) in row] for row in rows]
    for r in range(ROWS):
        for c in range(COLS):
            quad = [fv[r][c], fv[r][c + 1], fv[r + 1][c + 1], fv[r + 1][c]]
            uvs = [rows[r][c], rows[r][c + 1], rows[r + 1][c + 1], rows[r + 1][c]]
            if r == ROWS - 1:
                quad, uvs = quad[:3], uvs[:3]  # the last row ends at the point: one vertex, so triangles
                quad = [fv[r][c], fv[r][c + 1], fv[r + 1][0]]
                uvs = [rows[r][c], rows[r][c + 1], rows[r + 1][0]]
            f = face.faces.new(quad)
            for loop, (_, _, u, v) in zip(f.loops, uvs):
                loop[uv].uv = (u, 1 - v)
            bquad = [bv[r][c], bv[r][c + 1], bv[r + 1][c + 1], bv[r + 1][c]] if r < ROWS - 1 else [bv[r][c], bv[r][c + 1], bv[r + 1][0]]
            back.faces.new(list(reversed(bquad)))
    # the face looks towards -Z, the planks' back towards +Z
    face.normal_update()
    if sum(f.normal.z for f in face.faces) > 0:
        bmesh.ops.reverse_faces(face, faces=face.faces)
    back.normal_update()
    if sum(f.normal.z for f in back.faces) < 0:
        bmesh.ops.reverse_faces(back, faces=back.faces)
    bmesh.ops.remove_doubles(face, verts=face.verts, dist=0.001)
    bmesh.ops.remove_doubles(back, verts=back.verts, dist=0.001)
    p._merge("Face", face)
    p._merge("Wood", back)
    add_plank_joints(p, rows)

    # the outline, in order round the shield: the top row, down the right, the point, up the left
    outline = [(x, y) for (x, y, _, _) in rows[0]]
    outline += [(rows[r][COLS][0], rows[r][COLS][1]) for r in range(1, ROWS)]
    outline += [(rows[ROWS][0][0], rows[ROWS][0][1])]
    outline += [(rows[r][0][0], rows[r][0][1]) for r in range(ROWS - 1, 0, -1)]
    add_edge(p, outline)


def add_plank_joints(p, rows):
    """Fine, dark joints running along the grain of the back boards."""
    bm = p.meshes["Joints"]
    for x in (-16.5, -8.1, 0.3, 8.7, 17.1):
        half = 0.09
        width = abs(x) + half + 0.50
        runs = [row[0][1] for row in rows if row[0][0] >= width]
        last, next_row = rows[len(runs) - 1][0], rows[len(runs)][0]
        ratio = (last[0] - width) / (last[0] - next_row[0])
        runs.append(last[1] + (next_row[1] - last[1]) * ratio)
        lines = [[bm.verts.new((x + dx, y, front_z(x + dx) + THICK + 0.04)) for dx in (-half, half)] for y in runs]
        for a, b in zip(lines, lines[1:]):
            bm.faces.new((a[0], b[0], b[1], a[1]))


def add_edge(p: Parts, outline):
    """An iron band round the outline: a lip over the face's border, the shield's side, and a lip behind."""
    n = len(outline)
    cx = sum(x for x, _ in outline) / n
    cy = sum(y for _, y in outline) / n
    lip, proud = 1.1, 0.35

    def inward(i):
        (x0, y0), (x1, y1) = outline[i - 1], outline[(i + 1) % n]
        tx, ty = x1 - x0, y1 - y0
        length = math.hypot(tx, ty) or 1.0
        nx, ny = -ty / length, tx / length
        x, y = outline[i]
        if (cx - x) * nx + (cy - y) * ny < 0:
            nx, ny = -nx, -ny
        return nx, ny

    rings = []
    for i, (x, y) in enumerate(outline):
        nx, ny = inward(i)
        out = 0.25  # the band stands a little outside the face's own edge
        ox, oy = x - nx * out, y - ny * out
        ix, iy = x + nx * lip, y + ny * lip
        rings.append([
            (ix, iy, front_z(ix) - proud),           # the front lip's inner edge, over the face
            (ox, oy, front_z(ox) - proud),           # its outer edge
            (ox, oy, front_z(ox) + THICK + proud),   # the back lip's outer edge
            (ix, iy, front_z(ix) + THICK + proud),   # its inner edge, over the planks
        ])
    bm = bmesh.new()
    verts = [[bm.verts.new(c) for c in ring] for ring in rings]
    for i in range(n):
        a, b = verts[i], verts[(i + 1) % n]
        for k in range(3):
            bm.faces.new([a[k], b[k], b[k + 1], a[k + 1]])
        # the lips' inner sides, so nothing shows through between the lip and the face or the planks
        bm.faces.new([a[3], b[3], b[0], a[0]])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    p._merge("Iron", bm)

    # The bead follows the front lip. Rivets sit in its middle, clear of the painted face.
    bead, centres = [], []
    for i, (x, y) in enumerate(outline):
        nx, ny = inward(i)
        px, py = x + 0.44 * nx, y + 0.44 * ny
        z = front_z(px) - proud
        bead.append(tuple((px + nx * dx, py + ny * dx, z + dz)
                          for dx, dz in ((-0.12, 0.03), (0.12, 0.03), (0.09, -0.13), (-0.09, -0.13))))
        centres.append(Vector((px, py, z - 0.07)))
    solid_strip(p.meshes["Iron"], bead, closed=True)
    stops = [0.0]
    ring = centres + centres[:1]
    for a, b in zip(ring, ring[1:]):
        stops.append(stops[-1] + (b - a).length)
    for j in range(22):
        dist = (j + 0.3) * stops[-1] / 22
        i = next(i for i, end in enumerate(stops[1:]) if end > dist)
        centre = ring[i].lerp(ring[i + 1], (dist - stops[i]) / (stops[i + 1] - stops[i]))
        disc(p.meshes["Bronze"], centre, (0, 0, -1), 0.38, 0.24, segments=10)


def add_straps(p: Parts):
    """Curved leather loops at the existing grip, on peened iron plates."""
    for y in (6.0, -6.0):
        sections = []
        for i in range(21):
            t = i / 10 - 1
            x = 10.5 * t
            z = front_z(x) + THICK + 0.48 + 2.12 * (1 - t * t) ** 1.2
            sections.append(tuple((x, y + dy, z + dz)
                                  for dy, dz in ((-1.30, -0.24), (1.30, -0.24), (1.30, 0.24),
                                                 (1.02, 0.38), (-1.02, 0.38), (-1.30, 0.24))))
        solid_strip(p.meshes["Leather"], sections)
        for x in (-10.25, 10.25):
            z = front_z(x) + THICK
            p.box("Iron", (x, y, z + 0.18), (2.0, 3.25, 0.55))
            disc(p.meshes["Bronze"], (x, y, z + 0.8), (0, 0, 1), 0.45, 0.27, segments=10)


def build() -> Parts:
    p = Parts()
    add_face_and_back(p)
    add_straps(p)
    return p


def box_uvs(bm):
    uv = bm.loops.layers.uv.verify()
    for face in bm.faces:
        n = face.normal
        ax = max(range(3), key=lambda i: abs(n[i]))
        a, b = [(1, 2), (0, 2), (0, 1)][ax]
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


def build_objects(parts: Parts, parent):
    objects = []
    for mat_name, bm in parts.meshes.items():
        if not bm.verts:
            continue
        bm.normal_update()
        if mat_name != "Face":
            box_uvs(bm)
        mesh = bpy.data.meshes.new(f"Shield:{mat_name}")
        bm.to_mesh(mesh)
        if mat_name == "Bronze":
            tint_bronze(mesh)
        if mat_name == "Joints":
            tint_mesh(mesh, (0.42, 0.34, 0.30, 1.0))
        mesh.materials.append(make_material(mat_name))
        # the face's shape is named so the DLL can find it and give it the player's arms (DHR-35)
        obj = bpy.data.objects.new(SHAPE_NAMES[mat_name], mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = parent
        obj["pynBlockName"] = "BSTriShape"
        # Match vanilla shield shapes: participate in transform/controller updates.
        obj["pynNodeFlags"] = "SELECTIVE_UPDATE | SELECTIVE_UPDATE_TRANSF | SELECTIVE_UPDATE_CONTR | NO_ANIM_SYNC_S"
        objects.append(obj)
    return objects


def new_empty(name, parent=None, **props):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    for key, value in props.items():
        obj[key] = value
    return obj


def add_collision(lo, hi):
    """A box round it, as a loose item: the game's shields lie on the weapon layer, sphere-stabilised."""
    from io_scene_nifly.nif import pyn_props
    from io_scene_nifly.pyn.nifconstants import HAVOC_SCALE_FACTOR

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
    coll.rigid_body.type = "ACTIVE"
    coll.rigid_body.collision_shape = "CONVEX_HULL"
    coll.rigid_body.mass = 8.0
    # Activate the dropped body's collision and keep the visible model synchronized, as on vanilla shields.
    pyn_props.set_group(coll, "pyn_collisionobj", flags="ACTIVE | SYNC_ON_UPDATE")
    # Havok stores the filter twice. Leaving the copy at PyNifly's STATIC default breaks loose-item filtering.
    # Its inertia tensor is a padded 3x4 matrix, not a packed 3x3 identity.
    hx, hy, hz = size / (2 * HAVOC_SCALE_FACTOR)
    mass = coll.rigid_body.mass
    ix, iy, iz = (mass / 3 * (hy * hy + hz * hz),
                  mass / 3 * (hx * hx + hz * hz),
                  mass / 3 * (hx * hx + hy * hy))
    pyn_props.set_group(coll, "pyn_rigidbody", collisionFilter_layer="WEAPON", collisionFilterCopy_layer="WEAPON",
                        motionSystem="SPHERE_STABILIZED", qualityType="MOVING", solverDeactivation="LOW",
                        processContactCallbackDelay2=65535,
                        inertiaMatrix=(ix, 0, 0, 0, 0, iy, 0, 0, 0, 0, iz, 0))
    pyn_props.set_group(coll, "pyn_collshape", bhkMaterial="MATERIAL_SHIELD_LIGHT", bhkRadius=0.015)
    return coll


def add_inventory_marker(root):
    """Turns the face to the inventory's camera, as the game's shields do (rotation 4712 about X, zoom 1). Placed as
    PyNifly's importer places a marker, so its exporter writes the same rotation back."""
    from mathutils import Euler

    from io_scene_nifly.nif import pyn_props

    cam = bpy.data.objects.new("BSInvMarker:INV", bpy.data.cameras.new("BSInvMarker"))
    bpy.context.scene.collection.objects.link(cam)
    neutral = Matrix.LocRotScale(Vector((0, 100, 0)), Euler((-math.pi / 2, math.pi, 0), "XYZ"), Vector((1, 1, 1)))
    turn = Matrix.LocRotScale(Vector((0, 0, 0)), Euler((INV_ROTATION[0] / 1000, INV_ROTATION[1] / 1000, INV_ROTATION[2] / 1000), "XYZ"), Vector((1, 1, 1)))
    cam.matrix_world = turn @ neutral
    pyn_props.set_group(cam, "pyn_invmarker", name="INV", rotation=INV_ROTATION, zoom=1.0)
    cam.parent = root
    return cam


def set_inventory_zoom(path, lens):
    """PyNifly writes the marker's zoom from the camera's lens, which Blender keeps at 1 mm or more, so zoom 1 (the
    game's shields') can't be written that way: put 1.0 in place of what it wrote."""
    import struct

    written = struct.pack("<f", ((lens - 38) / 231.79487) + 1.4)
    data = open(path, "rb").read()
    if data.count(written) != 1:
        raise RuntimeError(f"{path}: the inventory marker's zoom was not found exactly once")
    open(path, "wb").write(data.replace(written, struct.pack("<f", 1.0)))


def validate_export(path):
    """Check the saved NIF, not just Blender's properties (the exporter can ignore unset/misnamed properties)."""
    from io_scene_nifly.pyn.pynifly import NifFile
    from io_scene_nifly.pyn.nifconstants import bhkCOFlags, SkyrimCollisionLayer, NiAVFlags, hkMotionType, hkQualityType

    nif = NifFile(path)
    collision = nif.rootNode.collision_object
    if not collision or collision.properties.targetID != nif.rootNode.id:
        raise RuntimeError(f"{path}: shield collision is not attached to the root")
    required = bhkCOFlags.ACTIVE | bhkCOFlags.SYNC_ON_UPDATE
    if collision.properties.flags & required != required:
        raise RuntimeError(f"{path}: dropped shield collision is not active and synchronized")
    body = collision.body.properties
    if body.collisionFilter_layer != SkyrimCollisionLayer.WEAPON or body.collisionFilterCopy_layer != SkyrimCollisionLayer.WEAPON:
        raise RuntimeError(f"{path}: both shield collision filters must be WEAPON")
    if body.mass <= 0 or body.gravityFactor <= 0 or body.motionSystem != hkMotionType.SPHERE_STABILIZED or body.qualityType != hkQualityType.MOVING:
        raise RuntimeError(f"{path}: dropped shield has no dynamic mass/gravity")
    # A valid diagonal 3x4 tensor has its nonzero entries at 0, 5 and 10, with padding at 3, 7 and 11.
    if any(body.inertiaMatrix[i] <= 0 for i in (0, 5, 10)) or any(body.inertiaMatrix[i] != 0 for i in (1, 2, 3, 4, 6, 7, 8, 9, 11)):
        raise RuntimeError(f"{path}: dropped shield has an invalid inertia tensor")
    faces = [shape for shape in nif.shapes if shape.name == "ShieldFace"]
    if len(faces) != 1 or faces[0].textures.get("Diffuse") != FACE_TEXTURE:
        raise RuntimeError(f"{path}: the paintable ShieldFace or its fallback texture is missing")
    face = faces[0]
    if not face.normals or any(n[2] >= 0 for n in face.normals):
        raise RuntimeError(f"{path}: the painted face's normals must point out towards -Z")
    if not face.uvs or any(abs(min(uv[i] for uv in face.uvs)) > 0.001 or
                           abs(max(uv[i] for uv in face.uvs) - 1) > 0.001 for i in range(2)):
        raise RuntimeError(f"{path}: the painted face must cover the whole arms texture")
    if not all(shape.properties.flags & NiAVFlags.SELECTIVE_UPDATE_TRANSF for shape in nif.shapes):
        raise RuntimeError(f"{path}: shield shapes do not update their transforms")
    print(f"VALIDATED {os.path.basename(path)}: live weapon collision, inertia and painted face")


def export(name, parts_builder, out_dir, parent_node):
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    from io_scene_nifly.nif import pyn_props

    parts = parts_builder()
    lo, hi = parts.bounds()
    root = new_empty(name, pynRoot=True, pynBlockName="BSFadeNode", pynNodeName=name, PYN_GAME="SKYRIMSE")
    coll = add_collision(lo, hi)
    meshes = build_objects(parts, root)
    constraint = root.constraints.new("COPY_TRANSFORMS")
    constraint.target = coll
    # the node of the skeleton the game hangs the model from
    prn = new_empty("NiStringExtraData:Prn", root)
    pyn_props.set_group(prn, "pyn_nistrdata", name="Prn", value=parent_node)
    bsx = new_empty("BSXFlags", root)
    pyn_props.set_group(bsx, "pyn_bsxflags", name="BSX", value="HAVOC | DYNAMIC | ARTICULATED")
    inv = add_inventory_marker(root)

    for o in bpy.context.view_layer.objects:
        o.select_set(o in (root, coll, prn, bsx, inv, *meshes))
    bpy.context.view_layer.objects.active = root
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", f"{name}.nif")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", preserve_hierarchy=True)
    if "CANCELLED" in result or not os.path.isfile(path):
        raise RuntimeError(f"{path}: NIF export failed: {result}")
    set_inventory_zoom(path, inv.data.lens)
    validate_export(path)
    tris = sum(len(m.data.polygons) for m in meshes)
    print(f"EXPORT {name}: {result} -> {path} ({tris} faces, {len(meshes)} shapes, hung from {parent_node}, bounds "
          f"{tuple(round(v, 1) for v in lo)} {tuple(round(v, 1) for v in hi)})")
    return meshes, coll


def render(name, meshes, coll, preview_dir, face_image=None):
    """The front and the back side by side: two renders, one from in front (-Z) and one from behind."""
    coll.hide_render = True
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE" if face_image else "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_backface_culling = True
    scene.render.resolution_x, scene.render.resolution_y = 700, 800
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    if face_image:
        image = bpy.data.images.load(face_image)
        for obj in meshes:
            mat = obj.data.materials[0]
            mat.use_nodes = True
            nodes = mat.node_tree.nodes
            bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
            if obj.name == "ShieldFace":
                tex = nodes.new("ShaderNodeTexImage")
                tex.image = image
                mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
            else:
                rgb = nodes.new("ShaderNodeRGB")
                rgb.outputs[0].default_value = MATERIALS[next(k for k, v in SHAPE_NAMES.items() if v == obj.name)][2]
                mat.node_tree.links.new(rgb.outputs[0], bsdf.inputs["Base Color"])
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 72
    os.makedirs(preview_dir, exist_ok=True)
    target = Vector((0, -6, -2))
    for side, offset in (("front", Vector((40, 25, -150))), ("back", Vector((-60, 20, 150)))):
        # the shield's up is +Y, so the camera's up is too
        location = target + offset
        forward = (target - location).normalized()
        right = forward.cross(Vector((0, 1, 0))).normalized()
        up = right.cross(forward)
        cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
        scene.render.filepath = os.path.join(preview_dir, f"{name}-{side}.png")
        bpy.ops.render.render(write_still=True)
        print(f"PREVIEW {name} {side}: {scene.render.filepath}")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--previews", required=True)
    ap.add_argument("--sample", help="a face texture image for the preview only (the game shows the player's arms)")
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    sample = os.path.abspath(args.sample) if args.sample else None
    meshes, coll = export("Shield", build, args.out, "SHIELD")
    render("Shield", meshes, coll, args.previews, sample)
    export("1stPersonShield", build, args.out, "SHIELD")
    export("ShieldOnBack", build, args.out, "ShieldBack")


if __name__ == "__main__":
    main()
