"""DKS-32: only the mod's own files ship (the suite's team rules, 16 Nov). tools/zip-allowlist.py checks every entry of
the finished zip against tools/zip-allowlist.txt, and the release build removes a zip that fails before it is copied
out. Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "zip-allowlist.py"
BUILD = ROOT / "tools" / "build-release.ps1"
# the entries of DovahHubKeepsakes-0.1.18-beta-MO2.zip, as Compress-Archive wrote them
SHIPPED = """SKSE/Plugins/DovahHubKeepsakes.dll SKSE/Plugins/DovahHubKeepsakes.pdb
SKSE/Plugins/DovahHubKeepsakes/PosterSpots.json SKSE/Plugins/DovahHubKeepsakes/fonts/BarlowCondensed-Regular.ttf
SKSE/Plugins/DovahHubKeepsakes/fonts/NotoSansCJKjp-Regular-subset.otf SKSE/Plugins/DovahHubKeepsakes/fonts/OFL-NotoSansCJK.txt
DovahHubKeepsakes.esp PrismaUI/views/ PrismaUI/views/DovahHub/ PrismaUI/views/DovahHub/modules/
PrismaUI/views/DovahHub/modules/keepsakes/index.html PrismaUI/views/DovahHub/modules/keepsakes/keepsakes.js
PrismaUI/views/DovahHub/modules/keepsakes/keepsakes.css PrismaUI/views/DovahHub/modules/keepsakes/locales.js
PrismaUI/views/DovahHub/modules/keepsakes/theme/dovah-theme.css
PrismaUI/views/DovahHub/modules/keepsakes/theme/fonts/BarlowCondensed-Medium.ttf
PrismaUI/views/DovahHub/modules/keepsakes/theme/fonts/OFL-BarlowCondensed.txt
Scripts/DKS_GuestQuest.pex Source/Scripts/DKS_GuestQuest.psc meshes/DovahHubKeepsakes/Plaque.nif
textures/DovahHubKeepsakes/poster.dds LICENSE EXCEPTIONS.md NOTICES.md MinHook-LICENSE.txt""".split()


def run(names):
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder, "t.zip")
        with zipfile.ZipFile(path, "w") as z:
            for name in names:
                z.writestr(name, "")
        return subprocess.run([sys.executable, "-I", str(TOOL), str(path)], capture_output=True, text=True)


class Allowlist(unittest.TestCase):
    def test_the_shipped_zip_passes(self):
        result = run(SHIPPED)
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn(f"{len(SHIPPED)} of {len(SHIPPED)} entries allowed", result.stdout)

    def test_one_stray_entry_is_refused_and_named(self):
        result = run(SHIPPED + ["docs/CONCERNS.md"])
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("docs/CONCERNS.md: on no line of the allowlist", result.stdout)

    def test_every_kind_of_stray_is_refused(self):
        for stray in ("README.md", "notes.txt", "SKSE/Plugins/DovahHubKeepsakes.ini", ".git/config", "build/x.obj",
                      "tests/source/test_gold.py", "SKSE/Plugins/DovahHeraldry.dll", "SKSE/Plugins/DovahHubKeepsakes/x.md",
                      "PrismaUI/views/DovahHub/modules/keepsakes/CONCERNS.md", "docs/", "Scripts/Other.pex",
                      "meshes/DovahHubKeepsakes/../x.nif"):
            with self.subTest(stray):
                self.assertEqual(run(SHIPPED + [stray]).returncode, 1)

    def test_no_zip_is_not_a_pass(self):
        self.assertEqual(subprocess.run([sys.executable, "-I", str(TOOL)], capture_output=True).returncode, 2)


class ReleaseBuild(unittest.TestCase):
    def test_the_zip_is_checked_after_it_is_written_and_before_it_is_copied_out(self):
        build = BUILD.read_text(encoding="utf-8")
        checked = build.index("'zip-allowlist.py') $zipPath")
        self.assertTrue(build.index("Compress-Archive -Path") < checked < build.index("Copy-Item -LiteralPath $zipPath -Destination $Candidates"))
        self.assertRegex(build[checked:checked + 300], r"Remove-Item -LiteralPath \$zipPath\s+throw 'An entry in the zip is not on")


if __name__ == "__main__":
    unittest.main()
