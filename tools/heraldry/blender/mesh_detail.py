"""Small solid fittings and bindings shared by the heraldry mesh builders."""

from math import cos, pi, sin

import bmesh
from mathutils import Vector

LEATHER = (r"textures\clutter\common\leather01.dds", r"textures\clutter\common\leather01_n.dds", (0.30, 0.19, 0.12, 1.0))
IRON = (r"textures\clutter\common\iron01.dds", r"textures\clutter\common\iron01_n.dds", (0.22, 0.22, 0.23, 1.0))
BRONZE = (*IRON[:2], (0.56, 0.40, 0.20, 1.0))


def strip_faces(count, sides, closed=False):
    """Join successive cross-sections of a strip and cap its ends when open."""
    for i in range(count if closed else count - 1):
        a, b = i * sides, ((i + 1) % count) * sides
        for j in range(sides):
            k = (j + 1) % sides
            yield (a + j, a + k, b + k, b + j)
    if not closed:
        yield tuple(reversed(range(sides)))
        yield tuple(range((count - 1) * sides, count * sides))


def solid_strip(bm, sections, closed=False):
    verts = [bm.verts.new(p) for section in sections for p in section]
    faces = [bm.faces.new([verts[i] for i in face]) for face in strip_faces(len(sections), len(sections[0]), closed)]
    bmesh.ops.recalc_face_normals(bm, faces=faces)


def disc(bm, centre, axis, radius, height, segments=12):
    """A rivet or stud with a sloping shoulder. The given axis points out from the surface."""
    centre, axis = Vector(centre), Vector(axis).normalized()
    u = axis.cross(Vector((1, 0, 0))).normalized()
    v = axis.cross(u)
    circles = [(0, radius), (height * 0.48, radius * 0.96), (height, radius * 0.58)]
    sections = [[centre + axis * z + r * (u * cos(2 * pi * i / segments) + v * sin(2 * pi * i / segments))
                 for i in range(segments)] for z, r in circles]
    solid_strip(bm, sections)


def tint_bronze(mesh):
    """Warm the existing iron texture on the small hardware shapes."""
    tint_mesh(mesh, (1.0, 0.71, 0.36, 1.0))


def tint_mesh(mesh, color):
    layer = mesh.color_attributes.new(name="VERTEX_COLOR", type="FLOAT_COLOR", domain="POINT")
    for item in layer.data:
        item.color = color


def append_detail(shape, bm, weights, uv_axes):
    """Append a solid detail to a skinned shape, with the same bone weights as its attachment."""
    indices = {v: shape.vert(v.co, weights(v.co)) for v in bm.verts}
    a, b = uv_axes
    for face in bm.faces:
        shape.faces.append(([indices[v] for v in face.verts], [(v.co[a] / 12, v.co[b] / 12) for v in face.verts]))
    bm.free()
