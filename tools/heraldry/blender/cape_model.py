"""Builds DovahHeraldry's heraldic cape (DHR-36) from scratch and exports it as Skyrim SE NIFs and its HDT-SMP physics.

    blender --background --factory-startup --python tools/blender/cape_model.py -- \\
        --skeleton <XPMSE.nif> --out build/models --previews build/previews [--sample cape.png]

Needs PyNifly (io_scene_nifly) enabled in Blender, as banner_model.py does, and XPMSE.nif from the XP32 Maximum
Skeleton Special Extended modders resource (Team XPMSE: Groovtama, Bakafactory, Blabba, xp32), read for its bones' rest
positions only; nothing of it is written out but the bone names the cape is skinned to.

A cape of our own: a cloth from the shoulders to mid-calf, wrapping a little round the shoulders and widening to the
hem, with soft folds and bronze shoulder clasps, its reverse side in the same main cloth colour. It is skinned to the
skeleton's own cape bones, XPMSSE's two chains "NPC L Cloak01-12" and "NPC R Cloak01-12" that hang from NPC Spine2 down
the back, and over the shoulders to Spine2 and the clavicles. The cloth stands a few units behind those bones, clear of
the game's bodies and armour at rest (measured from the game's male and female bodies and armour, nothing of them kept).

Physics: with HDT-SMP, Cape.xml makes the cape bones below the shoulders swing (each tied to the one above and to its
partner across), and the cloth collides with CapeBody, a plain capsule body of our own skinned to the spine, pelvis,
thighs and calves. CapeBody is marked hidden in the NIF and remains available to SMP. Without SMP the cape bones
follow the spine and the cape hangs stiff.

Its cloth is one shape, CapeCloth, mapped so a tall texture (200 x 480 in the renderer) fills it, top at the
shoulders: the DLL gives it the player's cape texture (their field's colour with their arms on the upper back). It
ships with a plain dyed cloth.

Writes <out>/meshes/DovahHeraldry/Cape.nif (worn), Cape.xml (its SMP physics), CapeFolded.nif (the cape lying folded,
the item in the world) and previews in <previews>.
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
from mesh_detail import BRONZE, append_detail, disc, tint_bronze

CAPE_TEXTURE = r"textures\DovahHeraldry\cape.dds"
# DHR-81: the cloth's own normal map (tools/texture/linen_normal.py), a linen weave with soft creases, so it shades as
# woven fabric and not as flat paper
LINEN_NORMAL = r"textures\DovahHeraldry\linen_n.dds"
MATERIALS = {
    "Cloth": (CAPE_TEXTURE, LINEN_NORMAL, (0.42, 0.14, 0.12, 1.0)),
    "Bronze": BRONZE,
}
# Extra clearance for armour grows below the shoulders. The lining closes the edges of the cloth.
ARMOUR = 2.0
ARMOUR_FROM = 10.0  # the step grows from nothing at the top edge to all of it this far down
THICKNESS = 0.6
XML_PATH = r"Data\Meshes\DovahHeraldry\Cape.xml"  # as the nif names it for HDT-SMP
PARTITION = "SBP_46_DRAGON_BLOODWINGR_OR_MOD_CHEST_PRIMARY"  # slot 46, the cloak slot

# the skeleton's cape chains: heads 9.9 apart from z 105.2 (NPC L/R Cloak01) down
CHAIN_TOP, CHAIN_STEP, CHAIN_USED = 105.2, 9.9, 10
COLS, ROWS = 32, 52
TOP_Z, HEM_Z = 112.0, 20.0
UPDATE_FLAGS = "SELECTIVE_UPDATE | SELECTIVE_UPDATE_TRANSF | SELECTIVE_UPDATE_CONTR | NO_ANIM_SYNC_S"


def lerp_table(table, z):
    """Linear in a table of (z, value) from the top down."""
    if z >= table[0][0]:
        return table[0][1]
    for (z0, v0), (z1, v1) in zip(table, table[1:]):
        if z0 >= z >= z1:
            t = (z0 - z) / (z0 - z1)
            return v0 + (v1 - v0) * t
    return table[-1][1]


# Measured at rest against the bodies and armour the cape will meet: the game's own (their backs reach y -14.7 at z 100
# and -11.9 at the buttocks), BodySlide-built CBBE 3BA and HIMBO bodies, and heavy pauldrons (-16.5 at z 100..106 across
# the shoulder blades). The cloth rests behind the upper back and shoulders at the top, clears the rear pauldron plates
# over the shoulder blades, and hangs in folds to mid-calf.
HALF_WIDTH = [(112, 13.6), (105, 16.2), (95, 18.2), (80, 20.2), (60, 22.8), (40, 25.0), (20, 27.4)]
# DHR-106: below the shoulders about two units nearer the back than 0.4.58's, which hung clear of a steel cuirass's back
# by seven or eight (measured on the game's male steel cuirass and body: back at -11.5 by the shoulder blades, -10.6
# at the waist, -12.2 over the hips)
CENTRE_Y = [(112, -13.6), (108, -14.8), (104, -15.4), (98, -15.3), (90, -15.2), (75, -15.8), (60, -16.8), (40, -19.0), (20, -21.0)]
WRAP = [(112, 3.6), (105, 4.0), (95, 4.2), (80, 4.4), (60, 3.8), (20, 2.8)]  # how far the outer edges curve forward onto the shoulders
SHOULDER_DROP = 2.8  # the top edge slopes down at the outer corners onto the shoulders

# Female fits sit ~3.5 units further forward across the upper back and ~2 units narrower across the shoulders and waist.
FEMALE_HALF_WIDTH = [(112, 11.4), (105, 13.6), (95, 15.2), (80, 17.2), (60, 20.8), (40, 24.0), (20, 26.8)]
FEMALE_CENTRE_Y = [(112, -10.3), (108, -12.3), (104, -13.5), (98, -14.0), (90, -14.3), (75, -15.2), (60, -17.2), (40, -19.2), (20, -21.2)]
FEMALE_WRAP = [(112, 3.2), (105, 3.6), (95, 4.0), (80, 4.2), (60, 3.6), (20, 2.8)]
FEMALE_SHOULDER_DROP = 2.6


def smoothstep(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def pleat_wave(side, v, x, z):
    """The pleat ripple (-1 in an outer valley, +1 on an outer crest) and lower flute wave."""
    ripple = 0.64 * math.cos(side * math.pi * 3.5 + 0.45 * v) + 0.36 * math.sin(side * math.pi * 5.5 - 0.75 * v)
    lower = max(0.0, (96.0 - z) / 76.0)
    flute = math.sin(x * 0.28 + 0.6)
    return ripple, lower, flute


def surface(c, r, female=False):
    """The cloth's outer point for column c and row r, and its (u, v): u across from the left as seen from behind (-X),
    v down from the shoulders."""
    u, v = c / COLS, r / ROWS
    side = 2 * u - 1
    z_row = TOP_Z - (TOP_Z - HEM_Z) * (v ** 1.15)
    hw_table = FEMALE_HALF_WIDTH if female else HALF_WIDTH
    cy_table = FEMALE_CENTRE_Y if female else CENTRE_Y
    wrap_table = FEMALE_WRAP if female else WRAP
    drop = FEMALE_SHOULDER_DROP if female else SHOULDER_DROP
    x = side * lerp_table(hw_table, z_row)
    z = z_row - drop * side * side * (1.0 - smoothstep(v / 0.18))
    # Broad across the shoulder blades to clear rear pauldron plates, with the outer edges curving forward onto the shoulders.
    blade = 4.0 * (side ** 2) * ((1.0 - side ** 2) ** 2)
    shoulder_flat = 1.0 - smoothstep(v / 0.28)
    wrap_profile = (side ** 4) * shoulder_flat + (side ** 2) * (1.0 - shoulder_flat)
    y = lerp_table(cy_table, z) - (1.20 if female else 1.2) * blade + lerp_table(wrap_table, z) * wrap_profile
    # Soft vertical folds, deeper towards the hem; none at the top shoulder edge.
    ripple, lower, flute = pleat_wave(side, v, x, z)
    depth = (0.30 + 2.35 * v) * smoothstep(v / 0.16)
    y -= depth * (0.5 + 0.5 * ripple)
    y -= lower * (0.95 + 0.85 * flute)
    z += (lower ** 3.6) * (3.2 * (abs(side) ** 1.35) + 0.85 * ripple)
    return Vector((x, y, z)), (u, v)


def fold_shade(u, v, p: Vector, outward: bool) -> float:
    """Per-vertex ambient occlusion in the pleat valleys so the folds hold their depth in flat lighting."""
    side = 2 * u - 1
    ripple, lower, flute = pleat_wave(side, v, p.x, p.z)
    wave = 0.68 * ripple + 0.32 * flute * lower
    strength = smoothstep(v / 0.16) * (0.55 + 0.45 * v)
    if outward:
        # Keep the coat-of-arms region on the upper back bright and crisp.
        arms_mask = (1.0 - smoothstep((abs(side) - 0.52) / 0.20)) * smoothstep((v - 0.05) / 0.06) * (1.0 - smoothstep((v - 0.38) / 0.10))
        ao = 0.90 + 0.10 * wave * strength
        ao = ao * (1.0 - 0.65 * arms_mask) + 0.98 * (0.65 * arms_mask)
        return min(1.0, max(0.78, ao))
    # On the reverse face (seen from the front), an outer valley (-wave) is an inner ridge catching more light.
    center_shadow = 0.08 * (1.0 - side * side)
    ao = 0.87 - center_shadow - 0.10 * wave * strength
    return min(0.96, max(0.74, ao))


def weights(p: Vector):
    """The bones and weights for a point on the cape: over the shoulders Spine2 and the clavicles, below the cape chains,
    each blended down the chain and across between left and right."""
    x, z = p.x, p.z
    lateral = min(1.0, max(0.0, (x + 10.0) / 20.0))  # 0: the left chain (at x -10), 1: the right
    out = {}

    def chain(k, w):
        if w <= 0:
            return
        for side, share in (("L", 1 - lateral), ("R", lateral)):
            if share > 0:
                name = f"NPC {side} Cloak{k:02d}"
                out[name] = out.get(name, 0) + w * share

    if z >= CHAIN_TOP:
        top = min(1.0, (z - CHAIN_TOP) / (TOP_Z - CHAIN_TOP))
        clav = min(1.0, abs(x) / 16.0) * 0.6
        out["NPC Spine2"] = top * (1 - clav)
        if clav > 0:
            out["NPC Clavicle.L" if x < 0 else "NPC Clavicle.R"] = top * clav
        chain(1, 1 - top)
    else:
        f = (CHAIN_TOP - z) / CHAIN_STEP
        k = min(int(f) + 1, CHAIN_USED - 1)
        t = min(1.0, f - (k - 1))
        chain(k, 1 - t)
        chain(k + 1, t)
    strongest = sorted(((name, w) for name, w in out.items() if w > 1e-4), key=lambda pair: -pair[1])[:4]
    total = sum(w for _, w in strongest)
    return {name: w / total for name, w in strongest}


class Shape:
    """One skinned shape as plain lists, made into a Blender mesh at the end."""

    def __init__(self, name, material):
        self.name, self.material = name, material
        self.verts, self.faces, self.uvs, self.groups, self.shades = [], [], {}, [], []

    def vert(self, co, groups, shade=1.0):
        self.verts.append(tuple(co))
        self.groups.append(groups)
        self.shades.append(shade)
        return len(self.verts) - 1


def inner_uv(u, v):
    """Map the reverse face to the lower plain field of the cape texture (below the coat of arms), so both sides of
    CapeCloth share the bearer's main field colour and stitched edge trim."""
    return u, 0.45 + 0.55 * v


def build_cape(female=False):
    cloth = Shape("CapeCloth", "Cloth")
    grid, uvgrid = [], []
    for r in range(ROWS + 1):
        row, uvrow = [], []
        for c in range(COLS + 1):
            p, uv = surface(c, r, female=female)
            row.append(p)
            uvrow.append(uv)
        grid.append(row)
        uvgrid.append(uvrow)
    # The reverse face is the same cloth THICKNESS nearer the body (+Y), facing it, in CapeCloth so the DLL and the 3D
    # preview dress both sides with the bearer's cape texture.
    for offset, outward, uv_map in ((0.0, True, lambda u, v: (u, v)), (THICKNESS, False, inner_uv)):
        ids = [[cloth.vert(p + Vector((0, offset, 0)), weights(p), fold_shade(uv[0], uv[1], p, outward))
                for p, uv in zip(row, uvrow)] for row, uvrow in zip(grid, uvgrid)]
        for r in range(ROWS):
            for c in range(COLS):
                quad = [ids[r][c], ids[r][c + 1], ids[r + 1][c + 1], ids[r + 1][c]]
                uvq = [uv_map(*uvgrid[r][c]), uv_map(*uvgrid[r][c + 1]), uv_map(*uvgrid[r + 1][c + 1]), uv_map(*uvgrid[r + 1][c])]
                if outward:  # rows run down and columns across +X, so this order faces +Y: turn the outer face round
                    quad.reverse()
                    uvq.reverse()
                cloth.faces.append((quad, [(u, 1 - v) for u, v in uvq]))
    # DHR-81: the edges closed between outer and inner cloth, all round: seen edge on, the cape has a body instead of
    # vanishing to a line.
    border = [(0, c) for c in range(COLS + 1)] + [(r, COLS) for r in range(1, ROWS + 1)] + \
             [(ROWS, c) for c in range(COLS - 1, -1, -1)] + [(r, 0) for r in range(ROWS - 1, 0, -1)]
    for (ra, ca), (rb, cb) in zip(border, border[1:] + border[:1]):
        a, b = grid[ra][ca], grid[rb][cb]
        ua, ub = uvgrid[ra][ca], uvgrid[rb][cb]
        wa, wb = weights(a), weights(b)
        sa, sb = fold_shade(ua[0], ua[1], a, True) * 0.92, fold_shade(ub[0], ub[1], b, True) * 0.92
        ids = [cloth.vert(a, wa, sa), cloth.vert(b, wb, sb), cloth.vert(b + Vector((0, THICKNESS, 0)), wb, sb),
               cloth.vert(a + Vector((0, THICKNESS, 0)), wa, sa)]
        uvs = [(ua[0], 1 - ua[1]), (ub[0], 1 - ub[1]), (ub[0], 1 - ub[1]), (ua[0], 1 - ua[1])]
        cloth.faces.append((ids, uvs))
    # A folded-over mantle turnover along the top shoulder edge between the clasps, giving the top of the cape the body
    # of folded wool without rising above the shoulders.
    turn_cols = range(2, COLS - 1)
    turn_profiles = (
        (0.0, 0.15, 0.96, 0.0),
        (0.35, -0.42, 1.0, 0.008),
        (1.4, -0.52, 0.94, 0.022),
        (2.6, -0.18, 0.80, 0.036),
        (2.7, 0.0, 0.76, 0.038),
    )
    turn_rows = []
    for r_prof, dy, shade, v_uv in turn_profiles:
        r_idx = min(ROWS, int(r_prof))
        frac = r_prof - r_idx
        row_ids = []
        for c in turn_cols:
            p0, uv0 = surface(c, r_idx, female=female)
            p1, _ = surface(c, min(ROWS, r_idx + 1), female=female)
            p = p0.lerp(p1, frac) + Vector((0.0, dy, 0.0))
            u_c = uv0[0]
            # Keep the turnover UVs in the plain field colour (with the stitched edge along its lower lip)
            v_mapped = 0.012 if v_uv >= 0.035 else 0.52 + v_uv
            row_ids.append((cloth.vert(p, weights(p), shade), (u_c, 1.0 - v_mapped)))
        turn_rows.append(row_ids)
    for r_i in range(len(turn_rows) - 1):
        for c_i in range(len(turn_cols) - 1):
            a0, uv_a0 = turn_rows[r_i][c_i]
            b0, uv_b0 = turn_rows[r_i][c_i + 1]
            b1, uv_b1 = turn_rows[r_i + 1][c_i + 1]
            a1, uv_a1 = turn_rows[r_i + 1][c_i]
            cloth.faces.append(([a1, b1, b0, a0], [uv_a1, uv_b1, uv_b0, uv_a0]))
    return cloth


def build_clasps(female=False):
    clasps = Shape("CapeClasps", "Bronze")
    for c in (2.2, COLS - 2.2):
        p, _ = surface(c, 1.7, female=female)
        px, _ = surface(c + (0.5 if c < COLS / 2 else -0.5), 1.7, female=female)
        pr, _ = surface(c, 2.3, female=female)
        tangent_x = (px - p) if c < COLS / 2 else (p - px)
        tangent_down = pr - p
        normal = tangent_down.cross(tangent_x).normalized()
        if normal.y > 0:
            normal = -normal
        bm = bmesh.new()
        # Layered cloak brooch: wide outer medallion + raised central boss + inner fastening stud
        base = p + Vector((0.0, -0.42, 0.0)) + normal * 0.06
        disc(bm, base, normal, 1.82, 0.42, segments=18)
        disc(bm, base + normal * 0.34, normal, 1.08, 0.46, segments=16)
        anchor = weights(p)
        append_detail(clasps, bm, lambda _: anchor, (0, 2))
        # Accompanying inner clasp stud along the folded mantle edge
        c_in = c + (2.0 if c < COLS / 2 else -2.0)
        p_in, _ = surface(c_in, 1.4, female=female)
        bm_in = bmesh.new()
        disc(bm_in, p_in + Vector((0.0, -0.45, 0.0)) + normal * 0.05, normal, 0.72, 0.36, segments=12)
        anchor_in = weights(p_in)
        append_detail(clasps, bm_in, lambda _: anchor_in, (0, 2))
    return clasps


def ring(shape, a, b, rx, ry, bone, segments=12, centre_offset=(0.0, 0.0)):
    """A closed capsule-ish tube from a to b, elliptical (rx across, ry front to back), wholly on one bone."""
    a, b = Vector(a), Vector(b)
    axis = (b - a).normalized()
    side = Vector((1, 0, 0)) if abs(axis.x) < 0.9 else Vector((0, 1, 0))
    u = (side - axis * side.dot(axis)).normalized()
    w = axis.cross(u)
    off = Vector((centre_offset[0], centre_offset[1], 0))
    rings = []
    for end in (a, b):
        rings.append([shape.vert(end + off + u * (rx * math.cos(2 * math.pi * i / segments)) + w * (ry * math.sin(2 * math.pi * i / segments)), {bone: 1.0})
                      for i in range(segments)])
    for i in range(segments):
        j = (i + 1) % segments
        shape.faces.append(([rings[0][i], rings[0][j], rings[1][j], rings[1][i]], None))
    for k, end in enumerate((a, b)):
        centre = shape.vert(end + off, {bone: 1.0})
        for i in range(segments):
            j = (i + 1) % segments
            tri = [centre, rings[k][i], rings[k][j]] if k else [centre, rings[k][j], rings[k][i]]
            shape.faces.append((tri, None))


def build_body(bones, female=False):
    """CapeBody: what the cape collides with under SMP. Plain tubes on the spine, pelvis, thighs and calves, their backs
    where the BodySlide bodies' backs are (11.5 to 13.4 behind the spine), so at rest the cloth is clear of them and
    their margin, and the physics only pushes when a leg or the hips move into it."""
    body = Shape("CapeBody", None)
    head = lambda name: bones[name]  # noqa: E731
    # DHR-81: armour's bulk: each torso tube's back stands ARMOUR further back (half on its depth, half moved back) and a
    # little wider; the legs' tubes a little fatter, for greaves and tassets. The cloth moved back as much, so at rest
    # it is as clear of them as it was of the bare body.
    a = 0.0 if female else ARMOUR
    half = a / 2
    wx = -1.2 if female else 1.5
    ring(body, head("NPC Spine2"), head("NPC Neck") + Vector((0, 0, -3)), 15.0 + wx, 9.0 + half, "NPC Spine2", centre_offset=(0, 1.5 - half))
    ring(body, head("NPC Spine1"), head("NPC Spine2"), 14.0 + wx, 8.5 + half, "NPC Spine1", centre_offset=(0, 1.5 - half))
    ring(body, head("NPC Spine"), head("NPC Spine1"), 13.5 + wx, 8.0 + half, "NPC Spine", centre_offset=(0, 1.5 - half))
    ring(body, head("NPC Pelvis") + Vector((0, 0, -8)), head("NPC Spine"), 14.0 + wx, 10.5 + half, "NPC Pelvis", centre_offset=(0, -1.0 - half))
    for s in ("L", "R"):
        ring(body, head(f"NPC Thigh.{s}"), head(f"NPC Calf.{s}"), 7.0 + a / 3, 7.5 + a / 3, f"NPC Thigh.{s}")
        ring(body, head(f"NPC Calf.{s}"), head(f"NPC Foot.{s}") + Vector((0, 0, 3)), 5.0 + a / 3, 5.5 + a / 3, f"NPC Calf.{s}")
    return body


# DHR-106: how far the collision tubes' backs stay in front of the cloth at rest: more than the two margins Cape.xml
# gives (the body's 1.5 and the cloth's 1), so at rest the physics pushes nothing. In 0.4.58 the cloth stood 0.2 from
# the male hips' tube and 0.7 to 2.3 from the spine's, inside the margins, and SMP pushed the swinging chains back off
# the body: the cape hung away from the back, held only at the shoulders.
CLEAR = 3.6  # 3 measured at each point; 3.6 keeps every band of height over 2.5 as well


def clear_of(body, cloth, clear=CLEAR):
    """Flatten the back of the torso and hips' tubes where they come nearer the cloth than clear, at rest. Only the
    tubes on the spine and pelvis: the legs' tubes are meant to push the cloth when a leg swings into it."""
    near = {}
    for x, y, z in cloth.verts:
        key = (round(x / 2), round(z / 2))
        near[key] = max(near.get(key, -1e9), y)  # the cloth's front (nearest the body) in each 2 x 2 cell
    moved = 0
    for i, (x, y, z) in enumerate(body.verts):
        if not any(name.startswith("NPC Spine") or name == "NPC Pelvis" for name in body.groups[i]):
            continue
        cx, cz = round(x / 2), round(z / 2)
        fronts = [near[k] for k in ((cx + dx, cz + dz) for dx in (-1, 0, 1) for dz in (-2, -1, 0, 1, 2)) if k in near]
        if fronts and y < max(fronts) + clear:
            body.verts[i] = (x, max(fronts) + clear, z)
            moved += 1
    return moved


def build_folded():
    """The cape lying folded, for the world: a soft rectangular bundle in the cape's own plain cloth."""
    shape = Shape("CapeFolded", "Cloth")
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector((30, 22, 5)), verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector((0, 0, 2.5)), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=1.6, segments=3, affect="EDGES")
    bm.normal_update()
    vid = {}
    for v in bm.verts:
        vid[v.index] = shape.vert(v.co, {})
    for f in bm.faces:
        n = f.normal
        ax = max(range(3), key=lambda i: abs(n[i]))
        a, b = [(1, 2), (0, 2), (0, 1)][ax]
        shape.faces.append(([vid[v.index] for v in f.verts], [(v.co[a] / 40 + 0.5, v.co[b] / 40 + 0.5) for v in f.verts]))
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


def to_object(shape: Shape, arma=None):
    mesh = bpy.data.meshes.new(shape.name)
    mesh.from_pydata(shape.verts, [], [f for f, _ in shape.faces])
    mesh.update()
    # every shape has UVs (the exporter needs them); the plain body's are all zero
    layer = mesh.uv_layers.new(name="UVMap")
    for poly, (_, uvs) in zip(mesh.polygons, shape.faces):
        for k in range(poly.loop_total):
            layer.data[poly.loop_start + k].uv = uvs[k] if uvs else (0.0, 0.0)
    if shape.material:
        mesh.materials.append(make_material(shape.material))
    if shape.material == "Bronze":
        tint_bronze(mesh)
    elif shape.name == "CapeCloth" and shape.shades:
        colors = mesh.color_attributes.new(name="VERTEX_COLOR", type="FLOAT_COLOR", domain="POINT")
        for item, s in zip(colors.data, shape.shades):
            item.color = (s, s, s, 1.0)
    if shape.name == "CapeCloth":
        for poly in mesh.polygons:
            poly.use_smooth = True
    obj = bpy.data.objects.new(shape.name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["pynBlockName"] = "BSTriShape"
    if arma is not None:
        obj["pynNodeFlags"] = UPDATE_FLAGS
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
    bones = {b.name: (arma.matrix_world @ b.matrix_local).translation.copy() for b in arma.data.bones}
    return root, arma, bones


def export_worn(skeleton, out_dir, female=False):
    from io_scene_nifly.nif import pyn_props

    root, arma, bones = import_skeleton(skeleton)
    # PyNifly takes the export game from the selected armature. The rest skeleton is a legacy Skyrim NIF.
    # Use SSE BSTriShapes so HDT-SMP can read the skinned collision.
    root["PYN_GAME"] = arma["PYN_GAME"] = "SKYRIMSE"
    root["pynNodeFlags"] = UPDATE_FLAGS
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    cloth = build_cape(female=female)
    objs = [to_object(s, arma) for s in (cloth, build_clasps(female=female))]
    tubes = build_body(bones, female=female)
    moved = clear_of(tubes, cloth)  # DHR-106
    print(f"CAPEBODY {'female' if female else 'male'}: {moved} points of the tubes brought {CLEAR} clear of the cloth")
    body = to_object(tubes, arma)
    # Keep the skinned triangles available to SMP without letting the renderer draw them over the armour.
    body["pynNodeFlags"] = f"{UPDATE_FLAGS} | HIDDEN"
    objs.append(body)
    # the physics, named on the root as HDT-SMP looks for it
    root_props = new_empty("NiStringExtraData:HDT Skinned Mesh Physics Object", root)
    pyn_props.set_group(root_props, "pyn_nistrdata", name="HDT Skinned Mesh Physics Object", value=XML_PATH)
    for o in bpy.context.scene.objects:
        o.select_set(o in (root, arma, *objs, root_props))
    bpy.context.view_layer.objects.active = objs[0]
    stem = "CapeF" if female else "Cape"
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", f"{stem}.nif")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE")
    used = sorted({n for g in cloth.groups for n in g})
    print(f"EXPORT {stem}: {result} -> {path} ({sum(len(o.data.polygons) for o in objs)} faces; cloth on {len(used)} bones: {', '.join(used)})")
    return objs, arma, bones


def write_xml(out_dir):
    """Cape.xml for HDT-SMP: the body's bones and Cloak01 hold still (mass 0, they follow the animation); Cloak02 down
    swing, each tied to the one above it with a little give, and to its partner across so the cloth keeps its width."""
    kinematic = ["NPC Spine [Spn0]", "NPC Spine1 [Spn1]", "NPC Spine2 [Spn2]", "NPC Pelvis [Pelv]", "NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]",
                 "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC L Cloak01", "NPC R Cloak01"]
    swinging = [f"NPC {s} Cloak{k:02d}" for s in ("L", "R") for k in range(2, CHAIN_USED + 1)]
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           "<!-- DovahHeraldry's cape (DHR-36): written by tools/blender/cape_model.py -->",
           '<system xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="description.xsd">',
           "\t<!-- what holds still: the body, and the cape's top bones at the shoulders -->",
           "\t<bone-default>", "\t\t<mass>0</mass>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in kinematic]
    out += ["\t<!-- the cape's bones below the shoulders: light, well damped, so it sways and settles rather than flaps -->",
            "\t<bone-default>", "\t\t<mass>0.1</mass>", '\t\t<inertia x="9" y="9" z="9"/>', "\t\t<linearDamping>0.76</linearDamping>",
            "\t\t<angularDamping>0.84</angularDamping>", "\t\t<friction>0.2</friction>", "\t\t<rollingFriction>0.1</rollingFriction>",
            "\t\t<restitution>0</restitution>", "\t\t<margin-multiplier>1</margin-multiplier>", "\t</bone-default>"]
    out += [f'\t<bone name="{b}"/>' for b in swinging]
    # Moderate joint limits allow a small idle shift without letting the cloth wrap around a leg.
    out += ["\t<!-- down each chain: each bone hangs from the one above, bending a little, never stretching -->",
            "\t<generic-constraint-default>",
            '\t\t<frameInB><basis x="0" y="0" z="0" w="1"/><origin x="0" y="0" z="0"/></frameInB>',
            "\t\t<useLinearReferenceFrameA>false</useLinearReferenceFrameA>",
            '\t\t<linearLowerLimit x="0" y="0" z="0"/>', '\t\t<linearUpperLimit x="0" y="0" z="0"/>',
            '\t\t<angularLowerLimit x="-0.23" y="-0.18" z="-0.23"/>', '\t\t<angularUpperLimit x="0.23" y="0.18" z="0.23"/>',
            '\t\t<linearStiffness x="0" y="0" z="0"/>', '\t\t<angularStiffness x="0" y="0" z="0"/>',
            '\t\t<linearDamping x="0" y="0" z="0"/>', '\t\t<angularDamping x="0" y="0" z="0"/>',
            '\t\t<linearEquilibrium x="0" y="0" z="0"/>', '\t\t<angularEquilibrium x="0" y="0" z="0"/>',
            "\t</generic-constraint-default>"]
    for s in ("L", "R"):
        for k in range(2, CHAIN_USED + 1):
            out.append(f'\t<generic-constraint bodyA="NPC {s} Cloak{k:02d}" bodyB="NPC {s} Cloak{k - 1:02d}"/>')
    out += ["\t<!-- across: left and right keep about their width, with some give -->",
            "\t<generic-constraint-default>",
            '\t\t<frameInLerp><translationLerp>0.5</translationLerp><rotationLerp>0.5</rotationLerp></frameInLerp>',
            # DHR-106: as in 0.4.55, a spring keeps the two chains their width apart; 0.4.58 let them drift 4 apart freely
            '\t\t<linearLowerLimit x="-2" y="-2" z="-2"/>', '\t\t<linearUpperLimit x="2" y="2" z="2"/>',
            '\t\t<angularLowerLimit x="-0.5" y="-0.5" z="-0.5"/>', '\t\t<angularUpperLimit x="0.5" y="0.5" z="0.5"/>',
            '\t\t<linearStiffness x="20" y="20" z="20"/>', '\t\t<angularStiffness x="0" y="0" z="0"/>',
            '\t\t<linearDamping x="0.5" y="0.5" z="0.5"/>', '\t\t<angularDamping x="0" y="0" z="0"/>',
            "\t</generic-constraint-default>"]
    for k in range(2, CHAIN_USED + 1):
        out.append(f'\t<generic-constraint bodyA="NPC L Cloak{k:02d}" bodyB="NPC R Cloak{k:02d}"/>')
    out += ["\t<!-- collisions: the cloth against the plain body, never against itself -->",
            '\t<per-triangle-shape name="CapeBody">', "\t\t<margin>1.5</margin>", "\t\t<penetration>1.5</penetration>",
            "\t\t<tag>DovahHeraldryCapeBody</tag>", "\t\t<no-collide-with-tag>DovahHeraldryCapeBody</no-collide-with-tag>", "\t</per-triangle-shape>",
            '\t<per-vertex-shape name="CapeCloth">', "\t\t<margin>1</margin>", "\t\t<tag>DovahHeraldryCape</tag>",
            "\t\t<no-collide-with-tag>DovahHeraldryCape</no-collide-with-tag>", "\t</per-vertex-shape>",
            "</system>", ""]
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", "Cape.xml")
    with open(path, "w", encoding="utf-8", newline="\r\n") as f:
        f.write("\n".join(out))
    print(f"EXPORT Cape.xml -> {path} ({len(kinematic)} still bones, {len(swinging)} swinging)")


def export_folded(out_dir):
    from io_scene_nifly.nif import pyn_props

    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)
    root = new_empty("CapeFolded", pynRoot=True, pynBlockName="BSFadeNode", pynNodeName="CapeFolded", PYN_GAME="SKYRIMSE")
    shape = build_folded()
    obj = to_object(shape)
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
    path = os.path.join(out_dir, "meshes", "DovahHeraldry", "CapeFolded.nif")
    result = bpy.ops.export_scene.pynifly(filepath=path, target_game="SKYRIMSE", preserve_hierarchy=True)
    print(f"EXPORT CapeFolded: {result} -> {path}")


def render(objs, arma, bones, preview_dir, cape_image=None, pose=None, tag="rest"):
    """The cape with its plain body (the collision tubes), from behind and from the side. A pose bends the thighs and
    calves as in a stride, to see where the legs meet the cape without physics."""
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE" if cape_image else "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_backface_culling = True
    scene.render.resolution_x, scene.render.resolution_y = 600, 900
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    body = next(o for o in objs if o.name == "CapeBody")
    shown = bpy.data.materials.new("BodyPreview")
    shown.diffuse_color = (0.55, 0.55, 0.58, 1.0)
    body.data.materials.append(shown)
    if cape_image:
        image = bpy.data.images.load(cape_image)
        cloth = next(o for o in objs if o.name == "CapeCloth")
        mat = cloth.data.materials[0]
        mat.use_nodes = True
        nodes = mat.node_tree.nodes
        bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
        tex = nodes.new("ShaderNodeTexImage")
        tex.image = image
        mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if pose:
        bpy.context.view_layer.objects.active = arma
        bpy.ops.object.mode_set(mode="POSE")
        for name, (axis, degrees) in pose.items():
            pb = arma.pose.bones[name]
            pb.rotation_mode = "XYZ"
            setattr(pb.rotation_euler, axis, math.radians(degrees))
        bpy.ops.object.mode_set(mode="OBJECT")
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 140
    os.makedirs(preview_dir, exist_ok=True)
    target = Vector((0, -8, 65))
    for side, offset in (("back", Vector((-60, -160, 25))), ("side", Vector((170, 0, 10)))):
        location = target + offset
        forward = (target - location).normalized()
        right = forward.cross(Vector((0, 0, 1))).normalized()
        up = right.cross(forward)
        cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
        scene.render.filepath = os.path.join(preview_dir, f"Cape-{tag}-{side}.png")
        bpy.ops.render.render(write_still=True)
        print(f"PREVIEW Cape {tag} {side}: {scene.render.filepath}")
    bpy.data.objects.remove(cam)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--skeleton", required=True, help="XPMSE.nif from the XPMSSE modders resource")
    ap.add_argument("--out", required=True)
    ap.add_argument("--previews", required=True)
    ap.add_argument("--sample", help="a cape texture image for the preview only (the game shows the player's)")
    args = ap.parse_args(argv)
    args.out, args.previews = os.path.abspath(args.out), os.path.abspath(args.previews)
    addon_utils.enable("io_scene_nifly", default_set=True)
    export_worn(args.skeleton, args.out, female=True)
    objs, arma, bones = export_worn(args.skeleton, args.out, female=False)
    write_xml(args.out)
    sample = os.path.abspath(args.sample) if args.sample else None
    render(objs, arma, bones, args.previews, sample)
    stride = {"NPC Thigh.L": ("x", -35), "NPC Calf.L": ("x", 45), "NPC Thigh.R": ("x", 30), "NPC Calf.R": ("x", 25)}
    render(objs, arma, bones, args.previews, sample, pose=stride, tag="stride")
    export_folded(args.out)


if __name__ == "__main__":
    main()
