"""DKS-36, for tests/keepsakes/source/test_wall_backs.py: builds every model as the release does, plus the plaque moved by --shift
along +Y (off the wall) or -Y (into it), so check_models.py can be seen to refuse it. Run inside Blender:

    blender --background --factory-startup --python tests/keepsakes/blender/shifted_plaque.py -- --out <folder> --shift 3

(The mailbox was the piece moved until DKS-70 took it out; the plaque is a wall piece the same check covers.)
"""
import argparse
import os
import sys

import bmesh
from mathutils import Vector

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "keepsakes", "blender"))  # DHUB-217
import keepsake_models as km  # noqa: E402

argv = sys.argv[sys.argv.index("--") + 1:]
parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True)
parser.add_argument("--shift", type=float, required=True)
args = parser.parse_args(argv)
km.addon_utils.enable("io_scene_nifly", default_set=True)
for name, builder, dynamic, *_ in km.MODELS:
    parts = builder()
    if name == "Plaque":
        for bm in parts.meshes.values():
            bmesh.ops.translate(bm, vec=Vector((0, args.shift, 0)), verts=bm.verts)
    km.export(name, parts, os.path.abspath(args.out), dynamic)
sys.stdout.flush()
os._exit(0)
