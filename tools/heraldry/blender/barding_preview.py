"""Renders the barding (DHR-42, DHR-58) on the game's own horse, for review.

    blender --background --factory-startup --python tools/blender/barding_preview.py -- --skeleton <horse skeleton.nif> \\
        --meshes build/models/meshes/DovahHeraldry --body <horse.nif> --sample <barding.png> --out <folder> \\
        --mods <MO2 mods folder> --modlist <MO2 profile's modlist.txt> --data <the game's Data folder>

Needs PyNifly (io_scene_nifly) enabled in Blender. The horse's body is the game's own (or a mod's, as the profile's
order finds it), with its own texture; nothing here goes in the mod: the images are for review only.

Writes Barding-<pose>-<view>.png (the plain mesh) and SMP-<pose>-<view>.png (the physics mesh): standing, and with the
legs in mid-stride, from the left, the right and the front left. For the physics mesh mid-stride, its chains are turned
as the physics would push them, an approximation and not HDT-SMP itself: down each chain, each bone turns out from
hanging straight by the least that keeps its own part of the cloth clear of the collision body (BardingBody, posed with
the legs) and the margins in BardingSMP.xml. The cloth's swing and settling are only seen in game.
"""

from __future__ import annotations

import argparse
import math
import os
import sys

import addon_utils
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import barding_model as bm  # noqa: E402
from tabard_preview import Textures, import_on, textured  # noqa: E402

MARGINS = 1.0 + 0.8  # the body's and the cloth's margins in BardingSMP.xml
# mid-stride: each leg turned about X at its top (+: its foot forward)
STRIDE = {"HorseLHumerus": 28, "HorseFrontRLegHumerus": -18, "HorseLFemur": -22, "HorseRFemur": 18,
          "HorseLRadius": 25, "HorseRTibia": -15}
VIEWS = {"left": Vector((-260, 30, 30)), "right": Vector((260, -30, 30)), "front-left": Vector((-190, 190, 50))}


def turn(arma, name, degrees, axis="X"):
    """Turn a pose bone about a world axis through its head."""
    pb = arma.pose.bones[name]
    bpy.context.view_layer.update()
    pivot = (arma.matrix_world @ pb.head).copy()
    m = Matrix.Translation(pivot) @ Matrix.Rotation(math.radians(degrees), 4, axis) @ Matrix.Translation(-pivot)
    pb.matrix = arma.matrix_world.inverted() @ m @ arma.matrix_world @ pb.matrix
    bpy.context.view_layer.update()


def rest(arma):
    for pb in arma.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()


def world_points(obj):
    deps = bpy.context.evaluated_depsgraph_get()
    ev = obj.evaluated_get(deps)
    mesh = ev.to_mesh()
    pts = [obj.matrix_world @ v.co for v in mesh.vertices]
    polys = [tuple(p.vertices) for p in mesh.polygons]
    ev.to_mesh_clear()
    return pts, polys


def settle(arma, cloth, body):
    """Turn each chain bone out from the body, top first, by the least that clears its part of the cloth."""
    pts, polys = world_points(body)
    tree = BVHTree.FromPolygons(pts, polys)
    groups = {g.name: g.index for g in cloth.vertex_groups}
    turned = {}

    def clear(own):
        cpts, _ = world_points(cloth)
        worst = 1e9
        for i in own:
            loc, normal, _, dist = tree.find_nearest(cpts[i])
            if loc is None:
                continue
            signed = dist if (cpts[i] - loc).dot(normal) >= 0 else -dist
            worst = min(worst, signed - MARGINS)
        return worst

    for side, sign in (("L", 1), ("R", -1)):
        for i in range(len(bm.CHAIN_Y)):
            for k in range(len(bm.CHAIN_Z)):
                name = bm.chain_bone(side, i, k)
                idx = groups.get(name)
                if idx is None:
                    continue
                own = [v.index for v in cloth.data.vertices if any(g.group == idx and g.weight >= 0.25 for g in v.groups)]
                best = 0.0
                if own and clear(own) < 0:
                    limit = 0.7 if k == 0 else 0.6  # BardingSMP.xml's limits
                    for step in range(1, int(limit / 0.03) + 1):
                        best = sign * step * 0.03  # +Y turns a left chain's foot out (-x)
                        turn(arma, name, math.degrees(sign * 0.03))
                        if clear(own) >= 0:
                            break
                turned[name] = round(math.degrees(best))
    return {n: d for n, d in turned.items() if d}


def setup(out_dir):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_cavity = True
    scene.display.shading.show_backface_culling = False
    scene.render.resolution_x, scene.render.resolution_y = 900, 600
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.color = (0.16, 0.17, 0.19)
    cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 250
    return scene, cam


def shoot(scene, cam, out_dir, stem):
    target = Vector((0, -5, 85))
    for view, offset in VIEWS.items():
        location = target + offset
        forward = (target - location).normalized()
        right = forward.cross(Vector((0, 0, 1))).normalized()
        up = right.cross(forward)
        cam.matrix_world = Matrix.Translation(location) @ Matrix((right, up, -forward)).transposed().to_4x4()
        scene.render.filepath = os.path.join(out_dir, f"{stem}-{view}.png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--skeleton", required=True)
    ap.add_argument("--meshes", required=True, help="the folder holding Barding.nif and BardingSMP.nif")
    ap.add_argument("--body", required=True, help="the game's horse.nif")
    ap.add_argument("--sample", required=True, help="a barding texture (the texture tool's \"barding\" kind, as PNG)")
    ap.add_argument("--out", required=True)
    ap.add_argument("--mods")
    ap.add_argument("--modlist")
    ap.add_argument("--data")
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    os.makedirs(args.out, exist_ok=True)
    textures = Textures(args.mods, args.modlist, args.data, os.path.join(args.out, "_game-textures"))
    for label, mesh in (("Barding", "Barding.nif"), ("SMP", "BardingSMP.nif")):
        for m in list(bpy.data.materials):
            bpy.data.materials.remove(m)
        _, arma = bm.import_skeleton(args.skeleton)
        if label == "SMP":
            bm.add_chains(arma)
        for o in import_on(args.body, arma):
            mat = o.data.materials[0] if o.data.materials else None
            textured(o, textures.find(mat.get("BSShaderTextureSet_Diffuse") if mat else None))
        cloth = body = None
        for o in import_on(os.path.join(args.meshes, mesh), arma):
            mat = o.data.materials[0] if o.data.materials else None
            if o.name.startswith("BardingBody"):
                o.hide_render = True  # the collision body is never drawn in game
                body = o
                continue
            if o.name.startswith("BardingCloth"):
                cloth = o
                textured(o, os.path.abspath(args.sample))
            else:
                textured(o, textures.find(mat.get("BSShaderTextureSet_Diffuse") if mat else None))
        scene, cam = setup(args.out)
        rest(arma)
        shoot(scene, cam, args.out, f"{label}-rest")
        for name, degrees in STRIDE.items():
            turn(arma, name, degrees)
        if label == "SMP" and body is not None:
            print(f"SETTLE {label}: {settle(arma, cloth, body)}")
        shoot(scene, cam, args.out, f"{label}-stride")
        print(f"PREVIEW {label}")
    print(f"PREVIEW done in {args.out}")


if __name__ == "__main__":
    main()
