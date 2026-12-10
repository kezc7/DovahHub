"""Renders the heraldic tabard (DHR-23, DHR-56, DHR-57) on the game's own bodies and outfits, for review.

    blender --background --factory-startup --python tools/blender/tabard_preview.py -- --skeleton <XPMSE.nif> \\
        --meshes build/models/meshes/DovahHeraldry --sample <tabard.png> --out <folder> \\
        --mods <MO2 mods folder> --modlist <MO2 profile's modlist.txt> --data <the game's Data folder> \\
        --wear female:steel:<cuirass.nif> --wear male:body:<malebody_1.nif> ... [--old <a tabard .nif to compare>] [--smp]

Needs PyNifly (io_scene_nifly) enabled in Blender. Each --wear is a sex, a name and an outfit's .nif as BodySlide built
it (or a body alone). Their textures are found as the game finds them: the mods in the profile's order, then the game's
own archives (read with bsa_get.py into a folder of their own beside the images). Nothing here goes in the mod: the
images are for review only.

Writes, for each outfit, Tabard-<sex>-<name>-<pose>-<view>.png: front, side and back at rest, front and side
mid-stride. With --old, the same of the older mesh as Old-<sex>-<name>-...

With --smp (DHR-57), also SMP-<sex>-<name>-stride-<view>.png: the physics mesh mid-stride, its skirt bones turned as
the physics would push them, an approximation and not HDT-SMP itself: down each chain, each bone turns from hanging
straight by the least that keeps its own part of the cloth clear of the collision body's leg tubes (as
tabard_model.py builds TabardBody) and their margins. The cloth's swing, settling and sway are only seen in game.
"""

from __future__ import annotations

import argparse
import math
import os
import subprocess
import sys

import addon_utils
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
MESHES = {"male": "Tabard.nif", "female": "TabardF.nif"}
SMP_MESHES = {"male": "TabardSMP.nif", "female": "TabardFSMP.nif"}
# the skirt chains as Blender names them, and which way each may turn about X from hanging straight (+1: its foot
# forward); the leg tubes of TabardBody (tabard_model.py's LEG_TUBES) as (top bone, top offset, foot bone, foot offset,
# radius at the top, at the foot), and the cloth's and the body's margins in Tabard.xml
CHAINS = {"front": (["SkirtFBone01", "SkirtFBone02", "SkirtFBone03"], (1,)), "back": (["SkirtBBone01", "SkirtBBone02", "SkirtBBone03"], (-1,)),
          "left": (["SkirtBone01.L", "SkirtBone02.L", "SkirtBone03.L"], (1, -1)), "right": (["SkirtBone01.R", "SkirtBone02.R", "SkirtBone03.R"], (1, -1))}
LEGS = [(f"NPC Thigh.{s}", -4.0, f"NPC Calf.{s}", 0.0, 7.0, 5.0) for s in "LR"] + [(f"NPC Calf.{s}", 0.0, f"NPC Foot.{s}", 4.0, 5.0, 3.5) for s in "LR"]
MARGINS = 1.0 + 0.8
STRIDE = {"NPC Thigh.L": ("x", -35), "NPC Calf.L": ("x", 45), "NPC Thigh.R": ("x", 30), "NPC Calf.R": ("x", 25)}
VIEWS = {"front": Vector((40, 175, 18)), "side": Vector((178, 6, 10)), "back": Vector((-40, -175, 18))}


class Textures:
    """A texture path as the game names it, to a file: the mods by the profile's order, then the game's archives."""

    def __init__(self, mods, modlist, data, cache):
        self.mods, self.data, self.cache = mods, data, cache
        self.order = []
        if modlist and os.path.exists(modlist):
            for line in open(modlist, encoding="utf-8", errors="replace"):
                line = line.strip()
                if line.startswith("+"):
                    self.order.append(line[1:])
        self.archives = sorted(f for f in os.listdir(data) if f.lower().startswith("skyrim - textures") and f.lower().endswith(".bsa")) if data else []
        self.found = {}

    def find(self, path):
        if not path:
            return None
        key = path.replace("/", "\\").lower().lstrip("\\")
        if not key.startswith("textures\\"):
            key = "textures\\" + key
        if key in self.found:
            return self.found[key]
        hit = None
        rel = key.replace("\\", os.sep)
        for mod in self.order:
            p = os.path.join(self.mods, mod, rel)
            if os.path.exists(p):
                hit = p
                break
        if not hit:
            out = os.path.join(self.cache, rel)
            if os.path.exists(out):
                hit = out
            else:
                for bsa in self.archives:
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    r = subprocess.run(["python", "-I", os.path.join(os.path.dirname(HERE), "bsa_get.py"), os.path.join(self.data, bsa), key, out],
                                       capture_output=True)
                    if r.returncode == 0:
                        hit = out
                        break
        self.found[key] = hit
        return hit


def textured(obj, image_path, tint=(0.6, 0.6, 0.6, 1.0)):
    mat = bpy.data.materials.new(obj.name + ".preview")
    mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = tint
    if image_path:
        tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(image_path, check_existing=True)
        mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
        mat.node_tree.nodes.active = tex  # the image the workbench shows
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    obj.display_type = "TEXTURED"  # PyNifly shows a shape whose material it couldn't read as a wireframe


def import_on(path, arma):
    """Import a skinned .nif and put its shapes on our skeleton's armature (the same bones, at the same rest)."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.pynifly(filepath=path)
    new = [o for o in bpy.data.objects if o not in before]
    meshes = []
    for o in new:
        if o.type == "MESH":
            mw = o.matrix_world.copy()
            o.parent = arma
            o.matrix_world = mw
            for m in o.modifiers:
                if m.type == "ARMATURE":
                    m.object = arma
            meshes.append(o)
    for o in new:
        if o.type != "MESH":
            bpy.data.objects.remove(o)
    return meshes


def pose(arma, bones):
    bpy.context.view_layer.objects.active = arma
    bpy.ops.object.mode_set(mode="POSE")
    for pb in arma.pose.bones:
        pb.rotation_mode = "XYZ"
        pb.rotation_euler = (0, 0, 0)
    for name, (axis, degrees) in bones.items():
        if name in arma.pose.bones:
            setattr(arma.pose.bones[name].rotation_euler, axis, math.radians(degrees))
    bpy.ops.object.mode_set(mode="OBJECT")


def settle(arma, cloth):
    """Turn the skirt chains, top bone first, each by the least that clears its part of the cloth of the leg tubes."""
    import numpy as np

    bpy.context.view_layer.update()
    heads = {}
    for top, top_dz, foot, foot_dz, ra, rb in LEGS:
        pa, pb = arma.pose.bones[top], arma.pose.bones[foot]
        heads[(top, foot)] = (arma.matrix_world @ (pa.head + Vector((0, 0, top_dz))), arma.matrix_world @ (pb.head + Vector((0, 0, foot_dz))), ra, rb)
    group_of = {g.name: g.index for g in cloth.vertex_groups}
    n = len(cloth.data.vertices)
    turned = {}

    def coords():
        bpy.context.view_layer.update()
        mesh = cloth.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
        out = np.empty(n * 3)
        mesh.vertices.foreach_get("co", out)
        cloth.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh_clear()
        return out.reshape(n, 3) @ np.array(cloth.matrix_world.to_3x3()).T + np.array(cloth.matrix_world.translation)

    def clear(points):
        worst = 1e9
        for a, b, ra, rb in heads.values():
            a, b = np.array(a), np.array(b)
            ab = b - a
            t = np.clip((points - a) @ ab / (ab @ ab), 0, 1)
            d = np.linalg.norm(points - (a + np.outer(t, ab)), axis=1) - (ra + (rb - ra) * t) - MARGINS
            worst = min(worst, float(d.min()) if len(d) else 1e9)
        return worst

    for chain, (names, ways) in CHAINS.items():
        for k, name in enumerate(names):
            idx = group_of.get(name)
            if idx is None:
                continue
            own = [v.index for v in cloth.data.vertices if any(g.group == idx and g.weight >= 0.25 for g in v.groups)]
            pb = arma.pose.bones[name]
            bpy.context.view_layer.update()
            base = pb.matrix.copy()
            pivot = pb.head.copy()
            limit = 0.9 if k == 0 else 0.8  # Tabard.xml's limits
            best = 0.0
            if clear(coords()[own]) < 0:
                options = sorted({round(w * s * 0.04, 2) for s in range(1, int(limit / 0.04) + 1) for w in ways}, key=abs)
                for angle in options:
                    pb.matrix = Matrix.Translation(pivot) @ Matrix.Rotation(angle, 4, "X") @ Matrix.Translation(-pivot) @ base
                    if clear(coords()[own]) >= 0:
                        best = angle
                        break
                else:
                    best = options[-1] if options else 0.0
                pb.matrix = Matrix.Translation(pivot) @ Matrix.Rotation(best, 4, "X") @ Matrix.Translation(-pivot) @ base
            turned[name] = round(math.degrees(best))
    bpy.context.view_layer.update()
    return turned


COLLAR_VIEWS = {"front": Vector((0, 175, 6)), "front-left": Vector((-125, 125, 10)), "side": Vector((178, 0, 4)), "back": Vector((0, -175, 8))}


def render_collar(scene, cam, out_dir, stem, arma):
    """Close-ups of the collar, the caps and the neck at rest (DHR-60), from the front, the front left, the side and
    behind."""
    pose(arma, {})
    cam.data.ortho_scale = 46
    target = Vector((0, -2, 104))
    written = []
    for view, offset in COLLAR_VIEWS.items():
        location = target + offset
        forward = (target - location).normalized()
        right = forward.cross(Vector((0, 0, 1))).normalized()
        up = right.cross(forward)
        cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
        name = f"{stem}-{view}.png"
        scene.render.filepath = os.path.join(out_dir, name)
        bpy.ops.render.render(write_still=True)
        written.append(name)
    return written


def setup_scene():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_specular_highlight = False
    scene.display.shading.show_backface_culling = False
    scene.render.resolution_x, scene.render.resolution_y = 600, 900
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 100
    return scene, cam


def render(scene, cam, out_dir, stem, arma, cloth=None):
    """Each pose and view; with cloth (the physics mesh's), only mid-stride, its skirt chains settled first."""
    target = Vector((0, -2, 80))
    written = []
    for pose_name, bones in (("rest", {}), ("stride", STRIDE)):
        if cloth is not None and pose_name == "rest":
            continue
        pose(arma, bones)
        if cloth is not None:
            print(f"SETTLE {stem}: {settle(arma, cloth)}")
        for view, offset in VIEWS.items():
            if pose_name == "stride" and view == "back":
                continue
            location = target + offset
            forward = (target - location).normalized()
            right = forward.cross(Vector((0, 0, 1))).normalized()
            up = right.cross(forward)
            cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
            name = f"{stem}-{pose_name}-{view}.png"
            scene.render.filepath = os.path.join(out_dir, name)
            bpy.ops.render.render(write_still=True)
            written.append(name)
    return written


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--skeleton", required=True)
    ap.add_argument("--meshes", required=True, help="the folder holding Tabard.nif and TabardF.nif")
    ap.add_argument("--sample", required=True, help="a tabard texture (the texture tool's \"tabard\" kind, as PNG)")
    ap.add_argument("--out", required=True)
    ap.add_argument("--mods")
    ap.add_argument("--modlist")
    ap.add_argument("--data")
    ap.add_argument("--wear", action="append", default=[], help="sex:name:outfit.nif")
    ap.add_argument("--old", help="an older tabard .nif to render the same way, for comparison")
    ap.add_argument("--smp", action="store_true", help="also the physics mesh mid-stride, its skirt chains settled (DHR-57)")
    ap.add_argument("--collar", action="store_true", help="only close-ups of the collar and neck at rest, of each mesh (DHR-60)")
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    os.makedirs(args.out, exist_ok=True)
    textures = Textures(args.mods, args.modlist, args.data, os.path.join(args.out, "_game-textures"))
    count = 0
    for wear in args.wear:
        sex, name, outfit = wear.split(":", 2)
        tabards = [("Tabard", os.path.join(args.meshes, MESHES[sex]))] + ([("Old", args.old)] if args.old else [])
        tabards += [("SMP", os.path.join(args.meshes, SMP_MESHES[sex]))] if args.smp else []
        for label, tabard in tabards:
            for o in list(bpy.data.objects):
                bpy.data.objects.remove(o)
            for m in list(bpy.data.materials):
                bpy.data.materials.remove(m)
            bpy.ops.import_scene.pynifly(filepath=args.skeleton, create_bones=False)  # XPMSE's own bones, as the meshes are bound
            arma = next(o for o in bpy.data.objects if o.type == "ARMATURE")
            for o in list(bpy.data.objects):
                if o is not arma:
                    bpy.data.objects.remove(o)
            for o in import_on(outfit, arma):
                mat = o.data.materials[0] if o.data.materials else None
                diffuse = mat.get("BSShaderTextureSet_Diffuse") if mat else None
                textured(o, textures.find(diffuse))
            cloth = None
            for o in import_on(tabard, arma):
                mat = o.data.materials[0] if o.data.materials else None
                if o.name.startswith("TabardBody"):
                    o.hide_render = True  # the collision body is never drawn in game
                    continue
                if o.name.startswith("TabardCloth"):
                    cloth = o
                    textured(o, os.path.abspath(args.sample))
                else:
                    textured(o, textures.find(mat.get("BSShaderTextureSet_Diffuse") if mat else None))
            scene, cam = setup_scene()
            if args.collar:
                count += len(render_collar(scene, cam, args.out, f"Collar-{label}-{sex}-{name}", arma))
                print(f"PREVIEW collar {label} on {sex} {name}")
                continue
            count += len(render(scene, cam, args.out, f"{label}-{sex}-{name}", arma, cloth if label == "SMP" else None))
            print(f"PREVIEW {label} on {sex} {name}")
    print(f"PREVIEW {count} images in {args.out}")


if __name__ == "__main__":
    main()
