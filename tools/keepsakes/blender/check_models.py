"""Reads every NIF Keepsakes built and fails unless each shape names only allowed textures: Keepsakes' own (made by
tools/texture/make_textures.py) or the game's, by path. Run inside Blender, where PyNifly reads the files:

    blender --background --factory-startup --python tools/blender/check_models.py -- --models build/models

Prints one MESH line per shape (name, textures), for the release log and the done report.
"""
import argparse
import glob
import os
import sys

import addon_utils
from mathutils.bvhtree import BVHTree

OURS = ("poster", "plaque", "oak", "forged_iron", "leather")
ALLOWED = {
    *(rf"textures\DovahHubKeepsakes\{name}.dds" for name in OURS),
    *(rf"textures\DovahHubKeepsakes\{name}_n.dds" for name in OURS),
    r"textures\clutter\common\iron01.dds",
    r"textures\clutter\common\iron01_n.dds",
}
# DKS-45: the game's flat default_n.dds has a full specular mask in its alpha, so every piece on it read as glossy:
# each of our textures comes with its own normal map (its matte mask), and a shape must use the pair
EXPECTED = {"Plaque", "Poster", "PosterTorn", "PosterSheet", "MaskMount", "ClubMount", "PictureFrame", "CharterFrame", "WritingBox"}
# DKS-36: the pieces that hang on a wall. The DLL puts their origin where the crosshair met the wall, facing out
# along +Y, so their back face must lie on the plane y = 0: nothing behind it (sunk into the wall) and something on it
# (or the piece stands off the wall). Every shape is read with its own and its parents' offsets.
WALL = {"Plaque", "Poster", "PosterTorn", "MaskMount", "ClubMount", "PictureFrame", "CharterFrame"}
ON_PLANE = 0.01  # game units


def back_face(nif):
    """the smallest y of any vertex, with each shape's translation added (the export writes none; this checks it)"""
    lowest = None
    for shape in nif.shapes:
        dy = shape.transform.translation[1]
        if shape.transform.scale != 1.0 or any(abs(v) > 1e-6 for v in shape.transform.translation):
            return None, f"{shape.name} has an offset of its own"
        for v in shape.verts:
            lowest = v[1] + dy if lowest is None else min(lowest, v[1] + dy)
    for name, node in nif.nodes.items():
        t = node.transform
        if t.scale != 1.0 or any(abs(v) > 1e-6 for v in t.translation):
            return None, f"node {name} has an offset"
    return lowest, None


# the shapes the DLL looks for by name to give a placed object its own texture
FACES = {"Plaque": "PlaqueFace", "Poster": "PosterFace", "PosterTorn": "PosterFace", "PosterSheet": "PosterFace",
         "PictureFrame": "PortraitFace", "CharterFrame": "CharterFace"}

# The ESP's existing object bounds, in mount coordinates. All four props can replace their meshes in place.
PROP_BOUNDS = {
    "Plaque": ((-17, 0, -21), (17, 3, 21)),
    "MaskMount": ((-11, 0, -14), (11, 16, 14)),
    "ClubMount": ((-40, 0, -8), (40, 9, 8)),
}


def check_prop(name, shapes, problems):
    if name not in PROP_BOUNDS:
        return
    low, high = PROP_BOUNDS[name]
    for shape in shapes.values():
        if any(not low[i] - ON_PLANE <= v[i] <= high[i] + ON_PLANE for v in shape.verts for i in range(3)):
            problems.append(f"{name}.nif {shape.name} exceeds its ESP bounds")
    if name == "Plaque" and (face := shapes.get("PlaqueFace")):
        # In a NIF, V runs downwards. The viewer's left is +X when looking toward the wall.
        top = max(v[2] for v in face.verts)
        corners = {(uv, v[0] > 0) for v, uv in zip(face.verts, face.uvs) if abs(v[2] - top) < ON_PLANE}
        tip = min(zip(face.verts, face.uvs), key=lambda pair: pair[0][2])
        if ((0.0, 0.0), True) not in corners or ((1.0, 0.0), False) not in corners or tip[1] != (0.5, 1.0):
            problems.append("Plaque.nif: the inset no longer maps the full heater, upright and unmirrored")
        else:
            print("DETAIL Plaque.nif: inset maps the full heater")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--models", required=True)
    args = parser.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    from io_scene_nifly.pyn.pynifly import NifFile

    folder = os.path.join(os.path.abspath(args.models), "meshes", "DovahHubKeepsakes")
    found, problems = set(), []
    for path in sorted(glob.glob(os.path.join(folder, "*.nif"))):
        name = os.path.splitext(os.path.basename(path))[0]
        found.add(name)
        nif = NifFile(path)
        shapes = {s.name: s for s in nif.shapes}
        if name in WALL:
            lowest, offset = back_face(nif)
            if offset:
                problems.append(f"{name}.nif: {offset}; its back face can't be checked against the wall")
            elif lowest is None or abs(lowest) > ON_PLANE:
                problems.append(f"{name}.nif: its back face is at y = {lowest}, not on the wall (y = 0)")
            else:
                print(f"BACK {name}.nif: back face on the wall (y = {lowest:.3f})")
                check_prop(name, shapes, problems)
        if name in FACES and FACES[name] not in shapes:
            problems.append(f"{name}.nif has no {FACES[name]} shape")
        for shape in nif.shapes:
            textures = {slot: t for slot, t in dict(shape.textures).items() if t}
            for slot, texture in textures.items():
                if texture not in ALLOWED:
                    problems.append(f"{name}.nif {shape.name} {slot}: {texture} is not an allowed texture")
            diffuse = textures.get("Diffuse", "")
            if not diffuse:
                problems.append(f"{name}.nif {shape.name} has no diffuse texture")
            elif textures.get("Normal") != diffuse[:-4] + "_n.dds":
                problems.append(f"{name}.nif {shape.name}: its normal map is {textures.get('Normal')}, not {diffuse[:-4]}_n.dds")
            props = shape.shader.properties
            if props.Emissive_Mult > 0 and any(props.Emissive_Color[:3]):
                problems.append(f"{name}.nif {shape.name} glows (emissive {props.Emissive_Mult})")
            print(f"MESH {name}.nif {shape.name} {len(shape.verts)} verts: {', '.join(textures.values())}")
    for missing in sorted(EXPECTED - found):
        problems.append(f"{missing}.nif was not built")
    for extra in sorted(found - EXPECTED):
        problems.append(f"{extra}.nif is not one of ours")
    for problem in problems:
        print(f"PROBLEM {problem}")
    print("MODELS OK" if not problems else f"MODELS FAILED ({len(problems)})")
    sys.stdout.flush()
    os._exit(0 if not problems else 1)  # Blender's own exit code would hide ours


if __name__ == "__main__":
    main()
