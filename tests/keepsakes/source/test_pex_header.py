"""A compiled .pex must not name the PC that built it (suite rule, 12 Nov): tools/papyrus.ps1 blanks the user and
machine names with tools/pex-header.py (the suite's one copy, from DovahFollowerControl: third_party/dovah-api/SOURCE),
and tools/build-release.ps1 checks every .pex in the zip before it ships."""
from __future__ import annotations

import contextlib
import importlib.util
import io
import struct
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("pex_header", ROOT / "tools/pex-header.py")
pex_header = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(pex_header)

BODY = b"\x00\x01rest of the script\xff"


def pex(source: bytes, user: bytes, machine: bytes) -> bytes:
    head = struct.pack(">IBBHQ", 0xFA57C0DE, 3, 2, 1, 0x1234)
    strings = b"".join(struct.pack(">H", len(s)) + s for s in (source, user, machine))
    return head + strings + BODY


def zipped(entries: dict[str, bytes]) -> str:
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as archive:
        for name, data in entries.items():
            archive.writestr(name, data)
    path = Path(tempfile.mkdtemp()) / "test.zip"
    path.write_bytes(buffer.getvalue())
    return str(path)


def scrubbed(data: bytes) -> bytes:
    """the tool's scrub, which works on a file, run on these bytes"""
    path = Path(tempfile.mkdtemp()) / "test.pex"
    path.write_bytes(data)
    pex_header.scrub(str(path))
    return path.read_bytes()


class PexHeader(unittest.TestCase):
    def test_scrub_blanks_user_and_machine_and_keeps_the_rest(self):
        clean = scrubbed(pex(b"DKS_GuestQuest.psc", b"someone", b"SOME-PC"))
        self.assertEqual(clean, pex(b"DKS_GuestQuest.psc", b"", b""))
        self.assertTrue(clean.endswith(BODY))
        self.assertEqual(pex_header.problems(clean, "x"), [])

    def test_scrub_makes_the_source_name_bare(self):
        for source in (rb"C:\Mods\papyrus\DKS_GuestQuest.psc", b"papyrus/DKS_GuestQuest.psc"):
            source_name, _, _, _ = pex_header.parse(scrubbed(pex(source, b"", b"")), "x")
            self.assertEqual(source_name, b"DKS_GuestQuest.psc", source)

    def test_a_drive_relative_source_name_scrubs_clean(self):
        # "C:name.psc" has a drive but no slash; the scrub makes it bare, so the check passes it
        clean = scrubbed(pex(b"C:DKS_GuestQuest.psc", b"", b""))
        self.assertEqual(pex_header.parse(clean, "x")[0], b"DKS_GuestQuest.psc")
        self.assertEqual(pex_header.problems(clean, "x"), [])

    def test_a_zip_with_no_scripts_fails_unless_allowed(self):
        empty = zipped({"x.txt": b"x"})
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(pex_header.main(["pex-header.py", "check", empty]), 1)
            self.assertEqual(pex_header.main(["pex-header.py", "check", "--allow-none", empty]), 0)

    def test_scrub_of_a_clean_file_changes_nothing(self):
        clean = pex(b"DKS_GuestQuest.psc", b"", b"")
        self.assertEqual(scrubbed(clean), clean)
        path = Path(tempfile.mkdtemp()) / "clean.pex"
        path.write_bytes(clean)
        self.assertFalse(pex_header.scrub(str(path)))

    def test_each_problem_is_named(self):
        found = pex_header.problems(pex(rb"C:\x\a.psc", b"u", b"m"), "x")
        self.assertEqual(found, ["the user name is set", "the machine name is set", "the source file name has a path"])

    def test_not_a_pex_is_refused(self):
        with self.assertRaises(ValueError):
            pex_header.parse(b"\x00" * 40, "x")
        with self.assertRaises(ValueError):
            pex_header.parse(pex(b"a.psc", b"", b"")[:20], "x")

    def test_the_zip_check_looks_at_every_pex(self):
        good = zipped({"Scripts/a.pex": pex(b"a.psc", b"", b""), "Scripts/b.pex": pex(b"b.psc", b"", b""), "x.txt": b"x"})
        self.assertEqual(pex_header.check(good), ([], 2))
        bad = zipped({"Scripts/a.pex": pex(b"a.psc", b"", b""), "Scripts/B.PEX": pex(b"b.psc", b"u", b"")})
        self.assertEqual(pex_header.check(bad), ([("Scripts/B.PEX", ["the user name is set"])], 2))
        with contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertEqual(pex_header.main(["pex-header.py", "check", bad]), 1)
            self.assertEqual(pex_header.main(["pex-header.py", "check", good]), 0)
        self.assertIn("1 of 2 .pex files clean", said.getvalue())  # the line build-release.ps1 reads the count from
        self.assertIn("2 of 2 .pex files clean", said.getvalue())

    def test_the_build_uses_it(self):
        papyrus = (ROOT / "tools/papyrus.ps1").read_text(encoding="utf-8")
        self.assertIn("pex-header.py') scrub", papyrus)
        release = (ROOT / "tools/build-release.ps1").read_text(encoding="utf-8")
        self.assertIn("pex-header.py') @pexArgs", release)
        # the check runs on the finished zip, before it can be copied to Release Candidates
        self.assertLess(release.index("Compress-Archive"), release.index("pex-header.py') @pexArgs"))
        self.assertLess(release.index("pex-header.py') @pexArgs"), release.index("Copy-Item -LiteralPath $zipPath"))


if __name__ == "__main__":
    unittest.main()
