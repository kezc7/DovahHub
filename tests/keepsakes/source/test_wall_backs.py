"""DKS-36: every piece that hangs on a wall has its back face on the plane y = 0, where the DLL puts the wall, so a
flush placement (DKS-34) leaves no gap. tools/keepsakes/blender/check_models.py reads each built NIF's vertices and refuses a
wall piece whose back face is off that plane; the release build runs it on the meshes it ships. This test builds the
models with the plaque moved off the wall, and into it, and checks both are refused (and the real one passes).
Needs Blender 5.2 with PyNifly, found as tools/keepsakes/blender/build_models.ps1 finds it (DKS-41): DOVAH_BLENDER, else
blender.exe on PATH; skipped without it, saying so. Run from the repository root:
python -m unittest discover -s tests/source"""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
BLENDER = pathlib.Path(os.environ.get("DOVAH_BLENDER") or shutil.which("blender.exe") or shutil.which("blender") or "blender-not-found")
CHECK = ROOT / "tools" / "keepsakes" / "blender" / "check_models.py"
SHIFTED = ROOT / "tests" / "keepsakes" / "blender" / "shifted_plaque.py"


def blender(script, *args):
    return subprocess.run([str(BLENDER), "--background", "--factory-startup", "--python", str(script), "--", *args],
                          capture_output=True, text=True, timeout=600)


@unittest.skipUnless(BLENDER.exists(), "needs Blender 5.2 with PyNifly: set DOVAH_BLENDER to its blender.exe")
class WallBacks(unittest.TestCase):
    def check(self, shift):
        with tempfile.TemporaryDirectory() as folder:
            built = blender(SHIFTED, "--out", folder, "--shift", str(shift))
            self.assertEqual(built.returncode, 0, built.stdout[-2000:] + built.stderr[-2000:])
            return blender(CHECK, "--models", folder)

    def test_every_wall_piece_sits_on_the_wall(self):
        result = self.check(0)
        self.assertEqual(result.returncode, 0, result.stdout[-2000:])
        for piece in ("Plaque", "Poster", "PosterTorn", "MaskMount", "ClubMount", "PictureFrame", "CharterFrame"):
            self.assertIn(f"BACK {piece}.nif: back face on the wall", result.stdout)
        self.assertIn("DETAIL Plaque.nif: inset maps the full heater", result.stdout)
        self.assertNotIn("Mailbox.nif", result.stdout)  # DKS-70: no mailbox is built

    def test_a_plaque_off_the_wall_or_in_it_is_refused(self):
        for shift, at in ((3, "y = 3.0,"), (-2, "y = -2.0,")):
            with self.subTest(shift=shift):
                result = self.check(shift)
                self.assertEqual(result.returncode, 1, result.stdout[-2000:])
                self.assertIn(f"PROBLEM Plaque.nif: its back face is at {at} not on the wall (y = 0)", result.stdout)


if __name__ == "__main__":
    unittest.main()


class AimRay(unittest.TestCase):
    def test_the_aim_passes_through_our_own_objects(self):
        """DKS-36: the preview that follows the aim has a collision box; the ray must go on past it (and past the
        mailbox being moved) to the wall, or each tick stands the object out from the wall by its depth"""
        source = (ROOT / "src" / "features" / "keepsakes" / "Placement.cpp").read_text(encoding="utf-8")
        ray = source[source.index("std::optional<wall::Hit> Ray("):]
        ray = ray[:ray.index("\n    }\n")]
        self.assertIn("if (OurOwn(RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable))) {", ray)
        self.assertIn("continue;", ray)
        own = source[source.index("bool OurOwn("):]
        self.assertIn("file->GetFilename() == forms::kPlugin", own[:own.index("\n        }\n")])
