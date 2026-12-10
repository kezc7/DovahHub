"""Checks the worn meshes against their skeletons, and the exported cloth and fittings, for the release build.

    blender --background --factory-startup --python-exit-code 1 --python tools/blender/smp_check.py -- \\
        --meshes build/models/meshes/DovahHeraldry --skeleton <XPMSE.nif> --horse <horse skeleton.nif>

Needs PyNifly (io_scene_nifly) enabled in Blender. Fails (exit code 1) when:

- a node a mesh carries is named for a skeleton bone but doesn't sit where that bone sits at rest (its position, turn
  and scale, from the mesh's root, against the skeleton's), so nothing a mesh carries can move a bone of the actor's;
- a mesh carries a node that is neither a skeleton bone, one of its own shapes, nor one of our own cloth bones
  (DovahBarding...);
- a shape an SMP physics file names (a per-vertex or per-triangle shape) is skinned to a bone the file doesn't declare.
  HDT-SMP gives an undeclared bone the bone defaults in force where the shape is read, and a body bone left swinging
  stretched an actor's neck (DHR-60);
- a physics file names a shape or a bone the mesh doesn't have.
- the cape or tabard lacks SSE skin updates or a hidden collision body, or the cape lacks its shoulder attachment.
- a replaceable cloth or a decorative shape is missing or doesn't have its expected texture, tint or skin.
- the packed banner's exported collision is missing or cannot act as dynamic clutter.
"""

from __future__ import annotations

import argparse
import os
import sys
import xml.etree.ElementTree as ET

import addon_utils
from mathutils import Matrix, Vector

# the worn meshes: (mesh, its physics file or None, which skeleton)
WORN = [("Cape.nif", "Cape.xml", "human"), ("CapeF.nif", "Cape.xml", "human"),
        ("Tabard.nif", None, "human"), ("TabardF.nif", None, "human"),
        ("TabardSMP.nif", "Tabard.xml", "human"), ("TabardFSMP.nif", "Tabard.xml", "human"),
        ("Shield.nif", None, "human"), ("1stPersonShield.nif", None, "human"), ("ShieldOnBack.nif", None, "human"),
        ("Barding.nif", None, "horse"), ("BardingSMP.nif", "BardingSMP.xml", "horse")]
SHIELDS = {"Shield", "1stPersonShield", "ShieldOnBack"}
BANNERS = {"Banner", "StandingBanner", "BannerPacked"}
OWN_BONES = ("DovahBarding",)
TOLERANCE = 0.05  # units, and the same in each matrix element of the turn


def local(node):
    t = node.transform
    rot = Matrix([[t.rotation[i][j] for j in range(3)] for i in range(3)])
    return Matrix.Translation(Vector(t.translation)) @ rot.to_4x4() @ Matrix.Diagonal((t.scale,) * 3 + (1,))


def globals_of(nif):
    """Each node's transform from the file's root, by name."""
    out = {}

    def walk(node):
        if node.name in out:
            return out[node.name]
        m = local(node)
        if node.parent is not None and node.parent.name != node.name:
            m = walk(node.parent) @ m
        out[node.name] = m
        return m

    for node in nif.nodes.values():
        walk(node)
    return out


def check_mesh(path, skeleton, xml_path):
    from io_scene_nifly.pyn.pynifly import NifFile

    problems = []
    nif = NifFile(path)
    root = nif.rootNode.name if getattr(nif, "rootNode", None) else None
    mine, theirs = globals_of(nif), skeleton
    shapes = {s.name for s in nif.shapes}
    for name, m in mine.items():
        if name == root or name in shapes:
            continue
        if name in theirs:
            diff = max(abs(m[i][j] - theirs[name][i][j]) for i in range(3) for j in range(4))
            if diff > TOLERANCE:
                problems.append(f"{name}: not where the skeleton's bone sits at rest (off by {diff:.3f})")
        elif not name.startswith(OWN_BONES):
            problems.append(f"{name}: neither a skeleton bone, a shape of its own nor one of our cloth bones")
    if xml_path:
        tree = ET.parse(xml_path).getroot()
        declared = {b.get("name") for b in tree.iter("bone")}
        named = [s.get("name") for tag in ("per-vertex-shape", "per-triangle-shape") for s in tree.iter(tag)]
        by_name = {s.name: s for s in nif.shapes}
        bones = {b for s in nif.shapes for b in s.bone_names} | set(mine)
        for shape in named:
            if shape not in by_name:
                problems.append(f"{os.path.basename(xml_path)} names the shape {shape}, which the mesh doesn't have")
                continue
            missing = sorted(set(by_name[shape].bone_names) - declared)
            if missing:
                problems.append(f"{shape} is skinned to bones {os.path.basename(xml_path)} doesn't declare: {', '.join(missing)}")
        for bone in sorted(declared - bones - set(theirs)):
            problems.append(f"{os.path.basename(xml_path)} declares the bone {bone}, which neither the mesh nor the skeleton has")
        if os.path.basename(path) in ("Cape.nif", "CapeF.nif"):
            problems += check_cape_physics(tree)
    return problems + check_finish(nif, os.path.basename(path)[:-4])


def check_finish(nif, stem):
    if stem in SHIELDS:
        canvas, diffuse = "ShieldFace", "shield.dds"
        details = {"ShieldRivets": (True, None), "ShieldPlankJoints": (True, None), "ShieldStraps": (False, None)}
    elif stem in BANNERS:
        canvas, diffuse = "BannerRoll" if stem == "BannerPacked" else "BannerCloth", "banner.dds"
        # DHR-82: a hanging banner's binding sways with its cloth; the packed roll's straps stay put
        details = {"BannerBronze": (True, None), "BannerLeather": (False, None if stem == "BannerPacked" else "BannerCloth")}
    elif stem.startswith("Cape"):
        canvas, diffuse = "CapeCloth", "cape.dds"
        details = {"CapeClasps": (True, "CapeCloth")}
    elif stem.startswith("Tabard"):
        canvas, diffuse = "TabardCloth", "tabard.dds"
        details = {"TabardKeepers": (True, "TabardBelt")}
    else:
        canvas, diffuse = "BardingCloth", "barding.dds"
        details = {"BardingSaddleBinding": (False, "BardingCloth")}

    problems = []
    shapes = {s.name: s for s in nif.shapes}
    if sum(s.name == canvas for s in nif.shapes) != 1 or shapes[canvas].textures.get("Diffuse") != f"textures\\DovahHeraldry\\{diffuse}":
        problems.append(f"{canvas}: missing or does not use the expected base texture")
    if stem == "BannerPacked":
        if "BannerCloth" in shapes:
            problems.append("the packed roll must not be a replaceable banner face")
        problems += check_packed_collision(nif)
    if stem.startswith("Cape"):
        problems += check_cape(nif, shapes)
    if stem.startswith("Tabard"):
        problems += check_tabard(nif, stem, shapes)
    for name, (tinted, anchor) in details.items():
        shape = shapes.get(name)
        if not shape or not shape.tris:
            problems.append(f"{name}: missing detail geometry")
            continue
        if tinted and (not shape.colors or not all(r > g > b and a == 1 for r, g, b, a in shape.colors)):
            problems.append(f"{name}: missing vertex tint")
        if anchor:
            bones = set(shape.bone_names)
            if not bones or anchor not in shapes or not bones <= set(shapes[anchor].bone_names):
                problems.append(f"{name}: does not use the bones of {anchor}")
        elif shape.bone_names:
            problems.append(f"{name}: static fitting unexpectedly skinned")
    if stem in SWAYING:
        problems += check_sway(nif, shapes)
    return problems


CAPE_ANCHORS = {"NPC Spine2 [Spn2]", "NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]"}


def check_cape(nif, shapes):
    from io_scene_nifly.pyn.nifconstants import NiAVFlags

    problems = []
    if nif.game != "SKYRIMSE":
        problems.append("the cape must use Skyrim SE NIF format for HDT-SMP")
    if not any(ed.blockname == "NiStringExtraData" and ed.name == "HDT Skinned Mesh Physics Object"
               and ed.string_data.lower() == r"data\meshes\dovahheraldry\cape.xml" for ed in nif.rootNode.extra_data()):
        problems.append("the cape root must name Cape.xml")
    if "CapeCollar" in shapes:
        problems.append("CapeCollar: the cape hangs from the shoulders without a collar ring round the neck")
    for name in ("CapeCloth", "CapeClasps", "CapeBody"):
        shape = shapes.get(name)
        if not shape or not shape.tris or not shape.bone_names or shape.blockname != "BSTriShape":
            problems.append(f"{name}: missing skinned SSE triangle geometry")
        elif not shape.flags & NiAVFlags.SELECTIVE_UPDATE_TRANSF:
            problems.append(f"{name}: transform updates are disabled")
    body = shapes.get("CapeBody")
    if body and not body.flags & NiAVFlags.HIDDEN:
        problems.append("CapeBody: collision geometry must be hidden")

    cloth = shapes.get("CapeCloth")
    if cloth and (not cloth.shader or not 0 <= cloth.shader.properties.Spec_Str <= 0.15):
        problems.append("CapeCloth: the woven cloth needs a matte specular finish")
    if cloth and not CAPE_ANCHORS <= set(cloth.bone_names):
        problems.append("CapeCloth: the shoulders need the upper-back and clavicle bones")
    if cloth and (not cloth.verts or max(v[1] for v in cloth.verts) >= 0.0 or max(v[2] for v in cloth.verts) > 113.5):
        problems.append("CapeCloth: the cape must hang behind the shoulders and stay below the neck and face")
    # DHR-106: at rest the cloth stands clear of the torso and hips' collision by more than the two margins (the body's
    # 1.5 and the cloth's 1), down the middle of the back; nearer, SMP pushes the swinging chains off the body
    if cloth and body and cloth.verts and body.verts:
        for z in range(72, 113, 8):
            front = [v[1] for v in cloth.verts if abs(v[0]) < 6 and z - 4 <= v[2] < z + 4]
            tubes = [v[1] for v in body.verts if abs(v[0]) < 6 and z - 4 <= v[2] < z + 4]
            if front and tubes and min(tubes) - max(front) < 2.5:
                problems.append(f"CapeBody: at z {z} the collision is {min(tubes) - max(front):.1f} from the cloth at rest, inside the 2.5 of margins")
    return problems


def check_cape_physics(tree):
    masses = {}
    default_mass = 0.0
    for element in tree:
        if element.tag == "bone-default":
            default_mass = float(element.findtext("mass", "0"))
        elif element.tag == "bone":
            masses[element.get("name")] = float(element.findtext("mass", str(default_mass)))
    problems = []
    if any(masses.get(name) != 0.0 for name in CAPE_ANCHORS):
        problems.append("Cape.xml: the animated shoulder bones must have zero mass")
    links = {(element.get("bodyA"), element.get("bodyB")) for element in tree.iter("generic-constraint")}
    for side in ("L", "R"):
        anchor = f"NPC {side} Cloak01"
        if masses.get(anchor) != 0.0:
            problems.append(f"Cape.xml: {anchor} must follow the upper body")
        for index in range(2, 11):
            bone = f"NPC {side} Cloak{index:02d}"
            parent = f"NPC {side} Cloak{index - 1:02d}"
            if masses.get(bone, 0.0) <= 0.0 or (bone, parent) not in links:
                problems.append(f"Cape.xml: {bone} must be able to swing from {parent}")
    return problems


def check_tabard(nif, stem, shapes):
    from io_scene_nifly.pyn.nifconstants import NiAVFlags

    problems = []
    if nif.game != "SKYRIMSE":
        problems.append("the tabard must use Skyrim SE NIF format for HDT-SMP and the actor preview")
    for name, shape in shapes.items():
        if shape.blockname != "BSTriShape" or not shape.tris or not shape.bone_names:
            problems.append(f"{name}: missing skinned SSE triangle geometry")
        elif not shape.flags & NiAVFlags.SELECTIVE_UPDATE_TRANSF:
            problems.append(f"{name}: transform updates are disabled")
    cloth = shapes.get("TabardCloth")
    if cloth and (not cloth.shader or not 0 <= cloth.shader.properties.Spec_Str <= 0.15):
        problems.append("TabardCloth: the woven cloth needs a matte specular finish")
    body = shapes.get("TabardBody")
    if stem.endswith("SMP"):
        if not body or not body.flags & NiAVFlags.HIDDEN:
            problems.append("TabardBody: the collision mesh must be hidden, including in the Character preview")
        if not any(ed.blockname == "NiStringExtraData" and ed.name == "HDT Skinned Mesh Physics Object"
                   and ed.string_data.lower() == r"data\meshes\dovahheraldry\tabard.xml" for ed in nif.rootNode.extra_data()):
            problems.append("the tabard root must name Tabard.xml")
    elif body:
        problems.append("TabardBody: collision geometry is only used by the SMP mesh")
    return problems


def check_packed_collision(nif):
    from io_scene_nifly.pyn.nifconstants import BSXFlagsValues, SkyrimCollisionLayer, bhkCOFlags, hkMotionType, hkQualityType

    root = nif.rootNode
    collision = root.collision_object
    if not collision or collision.properties.targetID != root.id or not collision.body:
        return ["the packed banner needs a rigid body attached to its root"]

    problems = []
    bsx = next((ed.flags for ed in root.extra_data() if ed.blockname == "BSXFlags"), 0)
    required = BSXFlagsValues.HAVOC | BSXFlagsValues.DYNAMIC
    if bsx & required != required:
        problems.append("the packed banner is missing dynamic Havok flags")
    required = bhkCOFlags.ACTIVE | bhkCOFlags.SYNC_ON_UPDATE
    if collision.flags & required != required:
        problems.append("the packed banner collision must be active and synchronized")
    body = collision.body.properties
    if body.collisionFilter_layer != SkyrimCollisionLayer.CLUTTER or body.collisionFilterCopy_layer != SkyrimCollisionLayer.CLUTTER:
        problems.append("both packed banner collision filters must be CLUTTER")
    if body.mass <= 0 or body.gravityFactor <= 0 or body.motionSystem != hkMotionType.SPHERE_STABILIZED or body.qualityType != hkQualityType.MOVING:
        problems.append("the packed banner needs a moving body with mass and gravity")
    if any(body.inertiaMatrix[i] <= 0 for i in (0, 5, 10)) or any(body.inertiaMatrix[i] != 0 for i in (1, 2, 3, 4, 6, 7, 8, 9, 11)):
        problems.append("the packed banner has an invalid inertia tensor")
    return problems


# DHR-82: the hanging banners sway as the game's moving flags do: the cloth on bones of the mesh's own, moved by looping
# sequences on the root's controller manager, which the DLL plays
SWAYING = {"Banner", "StandingBanner"}
SWAY_SEQUENCES = ("SpecialIdle", "IndoorIdle")


def check_sway(nif, shapes):
    problems = []
    cloth = shapes.get("BannerCloth")
    bones = set(cloth.bone_names) if cloth else set()
    if len(bones) < 2:
        problems.append("BannerCloth: not skinned to sway bones")
    # DHR-82: woven cloth: its own canvas weave, matte, never the game's flat full-shine default_n.dds
    if cloth and cloth.textures.get("Normal") != "textures\\DovahHeraldry\\canvas_n.dds":
        problems.append(f"BannerCloth: normal map {cloth.textures.get('Normal')!r}, not the canvas weave")
    manager = nif.rootNode.controller
    if manager is None or type(manager).__name__ != "NiControllerManager":
        return problems + ["no controller manager on the root, so nothing can play its sway"]
    sequences = dict(manager.sequences.items())
    for name in SWAY_SEQUENCES:
        seq = sequences.get(name)
        if seq is None:
            problems.append(f"no {name} sequence")
            continue
        if seq.properties.cycleType != 0:
            problems.append(f"{name} doesn't loop")
        targets = {cb.node_name for cb in seq.controlled_blocks}
        if not targets or not targets <= bones:
            problems.append(f"{name} moves {sorted(targets - bones)}, which the cloth isn't skinned to")
        for cb in seq.controlled_blocks:
            keys = [tuple(getattr(k, "value", k)) for k in (cb.interpolator.data.translations if cb.interpolator and cb.interpolator.data else [])]
            if keys and max(abs(a - b) for a, b in zip(keys[0], keys[-1])) > 0.01:
                problems.append(f"{name}: {cb.node_name} ends somewhere other than it starts, so the loop jumps")
    extra = sorted(set(sequences) - set(SWAY_SEQUENCES))
    if extra:
        problems.append(f"sequences no one plays: {extra}")
    return problems


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--meshes", required=True)
    ap.add_argument("--skeleton", required=True, help="XPMSE.nif")
    ap.add_argument("--horse", required=True, help="the game's horse skeleton.nif")
    args = ap.parse_args(argv)
    addon_utils.enable("io_scene_nifly", default_set=True)
    from io_scene_nifly.pyn.pynifly import NifFile

    skeletons = {"human": globals_of(NifFile(args.skeleton)), "horse": globals_of(NifFile(args.horse))}
    failed = False
    for stem in sorted(BANNERS):
        path = os.path.join(args.meshes, f"{stem}.nif")
        problems = check_finish(NifFile(path), stem) if os.path.isfile(path) else ["not built"]
        for p in problems:
            print(f"SMPCHECK FAIL {stem}.nif: {p}")
        if not problems:
            print(f"SMPCHECK ok {stem}.nif")
        failed = failed or bool(problems)
    for mesh, xml, kind in WORN:
        path = os.path.join(args.meshes, mesh)
        if not os.path.exists(path):
            print(f"SMPCHECK FAIL {mesh}: not built")
            failed = True
            continue
        problems = check_mesh(path, skeletons[kind], os.path.join(args.meshes, xml) if xml else None)
        for p in problems:
            print(f"SMPCHECK FAIL {mesh}: {p}")
        if not problems:
            print(f"SMPCHECK ok {mesh}" + (f" with {xml}" if xml else ""))
        failed = failed or bool(problems)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
