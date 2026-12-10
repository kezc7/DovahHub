"""DKS-29: nothing shipped names who built it (the suite's rule from 15 Nov). tools/zip-user-scan.py, the suite's copy
from DovahCamp (third_party/dovah-api/SOURCE), reads every zip entry, binaries included, for a Windows user-folder path
and for the build user's name, taken from USERNAME when it runs and never written down. The release build keeps xmake's
global folder, packages, package cache and every temporary file outside the user folder, and scans the zip before it
leaves the repository. The name here is made up, and the path is built from pieces, so this file passes the scan too.
Run from the repository root: python -m unittest discover -s tests/source"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "zip-user-scan.py"
BUILD = ROOT / "tools" / "build-release.ps1"
BS = chr(92)
NAME = "Zq" + "Tester" + "Xj"
FOLDER = BS.join(["C:", "Users", ""])
NOISE = bytes.fromhex("00ff10204d5a9000")


def scan(entries, user=NAME):
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder, "t.zip")
        with zipfile.ZipFile(path, "w") as z:
            for name, data in entries.items():
                z.writestr(name, data)
        env = {k: v for k, v in os.environ.items() if k.upper() != "USERNAME"}
        env["USERNAME"] = user
        return subprocess.run([sys.executable, "-I", str(TOOL), str(path)], env=env, capture_output=True, text=True)


class ZipUserScan(unittest.TestCase):
    def test_a_clean_zip_passes(self):
        result = scan({"SKSE/Plugins/a.dll": NOISE, "readme.txt": "K:" + BS + "xmake-global" + BS + "packages and the player"})
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("2 of 2 entries clean", result.stdout)

    def test_every_kind_of_hit_fails_and_the_name_is_never_printed(self):
        cases = {
            "a plain path in a binary": NOISE + (FOLDER + "x" + BS + "AppData" + BS + "Local" + BS + ".xmake").encode() + NOISE,
            "a path as UTF-16": NOISE + (FOLDER + "x").encode("utf-16-le"),
            "forward slashes, other case": b"c:/USERS/x/file.h",
            "another drive": ("D:" + BS + "Users" + BS + "x").encode(),
            "the name alone": NOISE + NAME.upper().encode() + NOISE,
            "the name as UTF-16": NAME.encode("utf-16-le"),
        }
        for what, data in cases.items():
            with self.subTest(what):
                result = scan({"SKSE/Plugins/a.pdb": data, "ok.txt": "fine"})
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("SKSE/Plugins/a.pdb holds", result.stdout)
                self.assertIn("1 of 2 entries clean", result.stdout)
                self.assertNotIn(NAME.lower(), (result.stdout + result.stderr).lower())

    def test_an_entrys_own_name_counts(self):
        self.assertEqual(scan({f"docs/{NAME}/notes.txt": "fine"}).returncode, 1)

    def test_no_user_name_is_not_a_pass(self):
        self.assertEqual(scan({"a.txt": "fine"}, user="").returncode, 2)
        self.assertEqual(subprocess.run([sys.executable, "-I", str(TOOL)], capture_output=True).returncode, 2)


class ReleaseBuild(unittest.TestCase):
    def setUp(self):
        self.build = BUILD.read_text(encoding="utf-8")

    def test_every_folder_xmake_and_the_compiler_write_is_outside_the_user_folder_before_xmake_runs(self):
        guarded = self.build.index("must not run from, or keep xmake's packages in, the user's own folder")
        configured = self.build.index("& xmake f ")
        self.assertLess(self.build.index("$env:XMAKE_GLOBALDIR = "), guarded)
        # one folder per mod (16 Nov), whatever XMAKE_GLOBALDIR says outside the build
        self.assertIn("$env:XMAKE_GLOBALDIR = Join-Path (Join-Path ([IO.Path]::GetPathRoot($root)) 'xmake-global') 'DovahHubKeepsakes'",
                      self.build)
        self.assertNotIn("if (-not $env:XMAKE_GLOBALDIR)", self.build)
        for variable in ("XMAKE_GLOBALDIR", "XMAKE_PKG_INSTALLDIR", "XMAKE_PKG_CACHEDIR", "XMAKE_TMPDIR", "TMP", "TEMP"):
            at = self.build.rindex("$env:" + variable + " = ")
            self.assertTrue(guarded < at < configured, variable)

    def test_the_dll_is_rebuilt_whole(self):
        """an object from an older build keeps its old command line, temp folder included, in the PDB"""
        self.assertIn("if ($buildTarget -eq $name) { $buildArgs += '-r' }", self.build)

    def test_the_zip_is_scanned_after_it_is_written_and_before_it_is_copied_out(self):
        zipped = self.build.index("Compress-Archive -Path")
        scanned = self.build.index("'zip-user-scan.py') $zipPath")
        copied = self.build.index("Copy-Item -LiteralPath $zipPath -Destination $Candidates")
        self.assertTrue(zipped < scanned < copied)
        after = self.build[scanned:scanned + 300]
        self.assertRegex(after, r"Remove-Item -LiteralPath \$zipPath\s+throw 'An entry in the zip names")

    def test_the_release_is_built_and_linked_by_visual_studio_2022(self):
        """the suite's rule from 16 Nov: MSVC 14.4x, pinned at configure and checked in the DLL before it is zipped"""
        configure = self.build.index("& xmake f ")
        line = self.build[configure:self.build.index("\n", configure)]
        # DKS-37: --vs=2022 alone; with --toolchain=msvc xmake skips its prebuilt DirectXTK and builds it from source
        self.assertIn(" --vs=2022 ", line)
        self.assertNotIn("--toolchain", line)
        checked = self.build.index("$dllLinker -notmatch '^14\\.4\\d$'")
        self.assertLess(checked, self.build.index("Compress-Archive -Path"))
        linker = self.build[self.build.index("function Get-DllLinker"):]
        self.assertIn("$opt + 2", linker[:linker.index("\n}")])
        # and every object in it: no compiler or linker build of 35700 or later in the Rich header
        rich = self.build.index("$newer = @($richBuilds | Where-Object { $_.Build -ge 35700 })")
        self.assertLess(rich, self.build.index("Compress-Archive -Path"))
        self.assertRegex(self.build[rich:rich + 1200], r"if \(\$newer\.Count\) \{ throw ")
        reader = self.build[self.build.index("function Get-DllRichBuilds"):]
        reader = reader[:reader.index("\n}")]
        for marker in ("0x68636952", "0x536E6144", "-bxor $key", "$id -band 0xFFFF"):  # "Rich", "DanS", the mask, the build
            self.assertIn(marker, reader)

    def test_configure_may_not_change_the_lock(self):
        """DKS-37: a re-pin of the package recipes is committed on purpose, never picked up by a release build"""
        configure = self.build.index("& xmake f ")
        before = self.build.rindex("$lockBefore = ", 0, configure)
        after = self.build.index("$lockAfter = ", configure)
        self.assertIn("Get-FileHash -Algorithm SHA256 -LiteralPath $lock", self.build[before:configure])
        self.assertRegex(self.build[after:after + 500], r"if \(\$lockAfter -ne \$lockBefore\) \{[^}]*throw 'Configure changed xmake-requires.lock")

    def test_a_release_is_built_from_a_committed_tree(self):
        """DKS-37: rebuildable from its tag: nothing uncommitted before the build, and nothing written into the repository
        by it"""
        guard = self.build[self.build.index("function Assert-Committed"):]
        guard = guard[:guard.index("\n}")]
        self.assertIn("status --porcelain", guard)
        self.assertIn("throw ", guard)
        self.assertLess(self.build.index("if (-not $Spike) { Assert-Committed 'before the build' }"), self.build.index("& xmake f "))
        self.assertLess(self.build.index("Assert-Committed 'after the build'"), self.build.index("Copy-Item -LiteralPath $zipPath -Destination $Candidates"))

    def test_dovahcamps_rich_header_check_gates_the_zip(self):
        """DKS-37: tools/rich-header.py (DovahCamp ebd7d9b) fails a DLL with no Rich header, where our reader passes it"""
        gate = self.build.index("& python -I (Join-Path $PSScriptRoot 'rich-header.py') $dll --below 35700")
        self.assertLess(gate, self.build.index("Compress-Archive -Path"))
        self.assertRegex(self.build[gate:gate + 300], r"if \(\$LASTEXITCODE -ne 0\) \{ throw ")
        with tempfile.TemporaryDirectory() as folder:
            bare = pathlib.Path(folder, "bare.dll")
            bare.write_bytes(b"MZ" + bytes(0x3A) + (0x80).to_bytes(4, "little") + bytes(0x100))
            result = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "rich-header.py"), str(bare), "--below", "35700"],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2, result.stdout + result.stderr)  # no header is not a pass

    def test_older_zips_in_the_candidates_folder_are_left_alone(self):
        """the PO archives superseded zips (the suite's team rules): the build only copies its own zip in, never over
        other bytes, and cuts go to Next by default"""
        # DKS-41: the folder is the caller's or the environment's, never a path written here
        self.assertIn("    [string]$Candidates,\n", self.build.replace("\r\n", "\n"))
        self.assertIn("$variable = if ($Spike) { 'DOVAH_SPIKE_CANDIDATES' } else { 'DOVAH_RELEASE_CANDIDATES' }", self.build)
        self.assertRegex(self.build, r"if \(-not \$Candidates\) \{ throw \"Set \$variable to the folder the zip is copied into")
        self.assertLess(self.build.index("throw \"Set $variable"), self.build.index("& xmake f "))
        self.assertNotIn("$Archive", self.build)
        self.assertNotIn("Move-Item", self.build)
        candidates = self.build[self.build.index("if ($Candidates) {"):]
        self.assertNotIn("Remove-Item", candidates[:candidates.index("Copy-Item -LiteralPath $zipPath")])
        self.assertIn("a zip is never overwritten", candidates)

    def test_no_script_spells_out_a_user_folder_or_reads_the_name(self):
        for path in [BUILD, TOOL, *sorted((ROOT / "tools").glob("*.ps1"))]:
            self.assertNotRegex(path.read_text(encoding="utf-8"), r"[A-Za-z]:\\Users\\[A-Za-z0-9]", path.name)
        self.assertNotIn("$env:USERNAME", self.build)
        self.assertIn("os.environ.get('USERNAME'", TOOL.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
