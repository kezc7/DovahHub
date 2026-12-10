"""DKS-32: the notices name the CommonLibSSE-NG licence of the commit the build uses (the suite's team rules, 16 Nov).
The suite's copy matches upstream b93280e, which is before the GPL relicence (12f8518), so it is MIT: the MIT text ships
exactly as upstream has it, NOTICES names the commit, and EXCEPTIONS.md doesn't claim CommonLibSSE-NG grants anything.
Run from the repository root: python -m unittest discover -s tests/source"""
import hashlib
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
LICENCE = ROOT / "third_party" / "commonlibsse-ng" / "LICENSE"
COMMIT = "b93280e832f263dbef44e44cbe2936622a02f91a"
# git's blob id of LICENSE at that commit (git -C <CommonLibSSE-NG> rev-parse b93280e:LICENSE)
UPSTREAM_SHA1 = "f75d794a3d2375a011193dd6b70e0139eec3a43e"


class CommonLibNotice(unittest.TestCase):
    def test_the_licence_is_upstreams_mit_text_byte_for_byte(self):
        data = LICENCE.read_bytes()
        self.assertTrue(data.startswith(b"MIT License\n\nCopyright (c) 2018 Ryan-rsm-McKenzie\n"))
        self.assertEqual(hashlib.sha1(data).hexdigest(), UPSTREAM_SHA1)
        self.assertIn("third_party/commonlibsse-ng/LICENSE -text", (ROOT / ".gitattributes").read_text(encoding="utf-8"))

    def test_notices_name_the_commit_and_the_licence(self):
        notices = (ROOT / "NOTICES.md").read_text(encoding="utf-8")
        entry = notices[notices.index("- CommonLibSSE-NG, MIT"):]
        entry = entry[:entry.index("\n- ")]
        for words in (COMMIT, "Ryan-rsm-McKenzie", "`12f8518`", "`third_party/commonlibsse-ng/LICENSE`",
                      "`CommonLibSSE-NG-LICENSE.txt`", "CommonLibSSE-NG doesn't grant them"):
            self.assertIn(words, entry)
        self.assertNotRegex(notices, r"CommonLibSSE-NG[^\n]*GPL-3\.0-or-later WITH")

    def test_the_licence_ships(self):
        build = (ROOT / "tools" / "build-release.ps1").read_text(encoding="utf-8")
        self.assertIn("Copy-Item -LiteralPath (Join-Path $root 'third_party/commonlibsse-ng/LICENSE') -Destination "
                      "(Join-Path $packageRoot 'CommonLibSSE-NG-LICENSE.txt')", build)
        self.assertLess(build.index("'CommonLibSSE-NG-LICENSE.txt')"), build.index("Compress-Archive -Path"))
        allowlist = (ROOT / "tools" / "zip-allowlist.txt").read_text(encoding="utf-8").splitlines()
        self.assertIn("CommonLibSSE-NG-LICENSE.txt", allowlist)

    def test_our_exceptions_are_our_own(self):
        exceptions = (ROOT / "EXCEPTIONS.md").read_text(encoding="utf-8")
        self.assertNotIn("CommonLib", exceptions)


# DKS-40: spdlog 1.16.0 is linked into the DLL through CommonLibSSE-NG; MIT, so its notice ships with it. These are the
# bytes of spdlog-1.16.0/LICENSE in its release archive.
SPDLOG = ROOT / "third_party" / "spdlog" / "LICENSE"
SPDLOG_SHA256 = "4ccecab18d1ff0b61174fe3d6c430541625d3ddb865b0d5887db296f883c76e7"


class SpdlogNotice(unittest.TestCase):
    def test_the_licence_is_spdlogs_byte_for_byte(self):
        data = SPDLOG.read_bytes()
        self.assertTrue(data.startswith(b"The MIT License (MIT)\r\n\r\nCopyright (c) 2016 Gabi Melman."))
        self.assertEqual(hashlib.sha256(data).hexdigest(), SPDLOG_SHA256)
        self.assertIn("third_party/spdlog/LICENSE -text", (ROOT / ".gitattributes").read_text(encoding="utf-8"))

    def test_notices_name_the_version_and_the_licence(self):
        notices = (ROOT / "NOTICES.md").read_text(encoding="utf-8")
        entry = notices[notices.index("- spdlog 1.16.0, MIT"):]
        entry = entry[:entry.index("\n- ")]
        for words in ("Gabi Melman", "`third_party/spdlog/LICENSE`", "`spdlog-LICENSE.txt`", "`std::format`"):
            self.assertIn(words, entry)

    def test_the_licence_ships(self):
        build = (ROOT / "tools" / "build-release.ps1").read_text(encoding="utf-8")
        self.assertIn("Copy-Item -LiteralPath (Join-Path $root 'third_party/spdlog/LICENSE') -Destination "
                      "(Join-Path $packageRoot 'spdlog-LICENSE.txt')", build)
        self.assertLess(build.index("'spdlog-LICENSE.txt')"), build.index("Compress-Archive -Path"))
        allowlist = (ROOT / "tools" / "zip-allowlist.txt").read_text(encoding="utf-8").splitlines()
        self.assertIn("spdlog-LICENSE.txt", allowlist)


if __name__ == "__main__":
    unittest.main()
