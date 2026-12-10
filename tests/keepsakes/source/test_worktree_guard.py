"""A clean build never deletes a git worktree (the suite's team rules, 16 Nov). tools/worktree-guard.ps1 reads
`git worktree list --porcelain` and stops before a folder holding a worktree is deleted. Each script that deletes a folder
with -Recurse calls it first, and the release build's -Clean empties build/ and .xmake/ only through it.
The behaviour tests make a throwaway repository with a worktree in its build folder and run the guard in pwsh.
Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GUARD = ROOT / "tools" / "worktree-guard.ps1"
BUILD = ROOT / "tools" / "build-release.ps1"
PWSH = shutil.which("pwsh")


def git(repo, *args):
    subprocess.run(["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args],
                   check=True, capture_output=True)


def guard(repo, *paths):
    quoted = ", ".join("'" + str(p).replace("'", "''") + "'" for p in paths)
    # the message itself, not pwsh's error view (which wraps it to the console width)
    command = (f"try {{ . '{GUARD}'; Assert-NoWorktreeInside '{repo}' @({quoted}) }} "
               "catch { [Console]::Out.WriteLine($_.Exception.Message); exit 1 }")
    return subprocess.run([PWSH, "-NoProfile", "-NonInteractive", "-Command", command], capture_output=True, text=True)


@unittest.skipUnless(PWSH, "needs pwsh")
class Guard(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.repo = pathlib.Path(self._dir.name, "repo")
        self.repo.mkdir()
        git(self.repo, "init", "-q", "-b", "main")
        (self.repo / "a.txt").write_text("a")
        git(self.repo, "add", "a.txt")
        git(self.repo, "commit", "-q", "-m", "a")
        git(self.repo, "worktree", "add", "-q", "-b", "stale/old-fix", str(self.repo / "build" / "worktrees" / "old-fix"))

    def tearDown(self):
        self._dir.cleanup()

    def test_a_folder_holding_a_worktree_is_refused_and_the_worktree_named(self):
        for folder in ("build", "build/worktrees", "build/worktrees/old-fix"):
            with self.subTest(folder):
                result = guard(self.repo, self.repo / ".xmake", self.repo / folder)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn("old-fix (stale/old-fix) is inside it", result.stdout + result.stderr)
        self.assertTrue((self.repo / "build" / "worktrees" / "old-fix" / "a.txt").exists())

    def test_other_folders_pass(self):
        (self.repo / "build" / "release-package").mkdir()
        for folder in (".xmake", "build/release-package", "build/worktrees-old", "out"):
            with self.subTest(folder):
                self.assertEqual(guard(self.repo, self.repo / folder).returncode, 0)

    def test_a_listed_worktree_whose_folder_is_gone_passes_and_its_entry_stays(self):
        shutil.rmtree(self.repo / "build", ignore_errors=True)
        result = guard(self.repo, self.repo / "build")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("its folder is gone; its entry is left for the PO", result.stdout)
        listed = subprocess.run(["git", "-C", str(self.repo), "worktree", "list", "--porcelain"], capture_output=True, text=True)
        self.assertIn("old-fix", listed.stdout)

    def test_no_git_is_no_delete(self):
        result = guard(pathlib.Path(self._dir.name, "not-a-repo"), self.repo / "build")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("nothing is deleted without it", result.stdout + result.stderr)


class Scripts(unittest.TestCase):
    def test_every_recursive_delete_in_the_scripts_is_guarded(self):
        """each Remove-Item -Recurse in tools/ has the guard on the same folder in the lines before it"""
        for path in sorted((ROOT / "tools").rglob("*.ps1")):
            lines = path.read_text(encoding="utf-8").splitlines()
            for i, line in enumerate(lines):
                if not re.search(r"Remove-Item\b.*-Recurse", line):
                    continue
                if "GetTempPath()" in "\n".join(lines[max(0, i - 40):i]) and "$temp" in line:
                    continue  # esp.ps1's own folder in the system temp, never in the repository
                before = "\n".join(lines[max(0, i - 8):i + 1])
                self.assertIn("Assert-NoWorktreeInside $", before, f"{path.name}:{i + 1}")
                self.assertIn("worktree-guard.ps1", path.read_text(encoding="utf-8"), path.name)

    def test_clean_empties_build_and_xmake_only_after_the_guard(self):
        build = BUILD.read_text(encoding="utf-8")
        clean = build[build.index("if ($Clean) {"):]
        clean = clean[:clean.index("\n}")]
        self.assertIn("@('build', '.xmake')", clean)
        self.assertLess(clean.index("Assert-NoWorktreeInside $root $cleaned"), clean.index("Remove-Item"))
        self.assertLess(build.index("if ($Clean) {"), build.index("& xmake f "))

    def test_nothing_prunes_worktrees(self):
        for path in sorted((ROOT / "tools").rglob("*.ps1")):
            self.assertNotIn("worktree prune", path.read_text(encoding="utf-8"), path.name)


if __name__ == "__main__":
    unittest.main()
