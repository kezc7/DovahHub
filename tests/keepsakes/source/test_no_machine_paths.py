"""DKS-41: the repository is public, so no tracked file names a folder on the build PC (the player's decision, 20 Nov).
Every tracked text file is read for a drive path (a letter, a colon and a slash) and for a Users folder. The build finds
its tools through environment variables (README, "Building"). What may stay is listed below with the reason: test data
made up for the checks that strip or refuse such paths, the user scan's own description of what it looks for, and an
upstream library's example code. This file names no drive path itself: each allowed match is given by what follows it.
Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BS = chr(92)
DRIVE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:[\\/]+")
USERS = re.compile(r"[\\/]+Users[\\/]+")

# (file, what follows the drive or the Users folder in the match): why it may stay
ALLOWED = {
    ("tests/source/test_pex_header.py", "Mods" + BS + "papyrus"): "a made-up source path the .pex header check must strip",
    ("tests/source/test_pex_header.py", "x" + BS + "a.psc"): "a made-up source path the .pex header check must refuse",
    ("tests/source/test_user_scan.py", "USERS/x/file.h"): "a made-up user-folder path the user scan must catch",
    ("tests/source/test_user_scan.py", "[A-Za-z0-9]"): "the pattern the scripts are checked against (a regex, no folder)",
    ("tools/test-pex-header.py", "build" + BS + BS + "DFC.psc"): "a made-up source path (DovahFollowerControl's copied tool)",
    ("tools/test-pex-header.py", "src/scripts/DFC.psc"): "a made-up source path (DovahFollowerControl's copied tool)",
    ("tools/zip-user-scan.py", "Users" + BS + BS + " (either"): "the scan's description of what it looks for (DovahCamp's copied tool)",
    ("tools/zip-user-scan.py", " (either"): "the scan's description of what it looks for (DovahCamp's copied tool)",
    ("third_party/stb/stb_truetype.h", "windows/fonts/"): "stb_truetype's own example code, unchanged from upstream",
}


def tracked():
    names = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z"], capture_output=True, check=True).stdout
    for name in filter(None, names.decode("utf-8").split("\0")):
        path = ROOT / name
        if not path.is_file():
            continue
        data = path.read_bytes()
        if b"\0" in data[:8000]:
            continue  # fonts, textures, meshes
        yield name, data.decode("utf-8", "replace")


def follows(text, match):
    return text[match.end():match.end() + 40]


class NoMachinePaths(unittest.TestCase):
    def test_no_tracked_file_names_a_folder_on_the_build_pc(self):
        found = []
        for name, text in tracked():
            for pattern in (DRIVE, USERS):
                for match in pattern.finditer(text):
                    after = follows(text, match)
                    if not any(name == path and after.startswith(tail) for path, tail in ALLOWED):
                        line = text.count("\n", 0, match.start()) + 1
                        found.append(f"{name}:{line}: {text[match.start():match.end() + 40].splitlines()[0]}")
        self.assertEqual(found, [], "a machine path in a tracked file; describe the folder or use an environment variable")

    def test_every_allowance_is_still_needed(self):
        used = set()
        for name, text in tracked():
            for pattern in (DRIVE, USERS):
                for match in pattern.finditer(text):
                    after = follows(text, match)
                    used.update((path, tail) for path, tail in ALLOWED if name == path and after.startswith(tail))
        self.assertEqual(sorted(set(ALLOWED) - used), [])

    def test_the_build_names_its_tools_through_the_environment(self):
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        for variable in ("DOVAH_KEEPSAKES_COMMONLIB_PATH", "DOVAH_BLENDER", "DOVAH_TEXCONV", "DOVAH_RELEASE_CANDIDATES",
                         "DOVAH_SPIKE_CANDIDATES"):
            self.assertIn(f"`{variable}`", readme)
        models = (ROOT / "tools" / "blender" / "build_models.ps1").read_text(encoding="utf-8")
        self.assertIn("$blender = Find-Tool 'DOVAH_BLENDER' 'blender.exe'", models)
        self.assertIn("$texconv = Find-Tool 'DOVAH_TEXCONV' 'texconv.exe'", models)
        self.assertIn('throw "Needed to build the meshes and textures: set $Variable to $What, or put $Name on PATH"', models)
        xmake = (ROOT / "xmake.lua").read_text(encoding="utf-8")
        self.assertIn("if have_commonlib then includes(commonlib) end", xmake)
        self.assertIn("raise('DovahHubKeepsakes: CommonLibSSE-NG not found; set DOVAH_KEEPSAKES_COMMONLIB_PATH", xmake)


if __name__ == "__main__":
    unittest.main()
