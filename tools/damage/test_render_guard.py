"""Proves check_threads.py's render-path guard fails when it should (DDA-15). Exit 1 if it doesn't.

Copies src/features/damage and the check into a scratch folder, plants one thing the overlay's render path must never do
(a game object, a lock, a log line, a post to the game thread, the game thread's half) into
OverlayRender.cpp or one of the marked regions, and expects the check to fail on that file. The real
tree must pass first.
"""

from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys
import tempfile

# tools/damage/ in DovahHub (DHUB-213): the repository is two folders up
ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
CHECK = ROOT / "tools" / "damage" / "check_threads.py"
FEATURE = pathlib.Path("src") / "features" / "damage"

# (file, the line after which the plant goes, the plant)
PLANTS = [
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "auto* player = RE::PlayerCharacter::GetSingleton();"),
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "auto actor = RE::Actor::LookupByHandle(1);"),
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "std::scoped_lock lock(g_lock);"),
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "SKSE::log::info(\"drawn\");"),
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "CombatCapture::GetSingleton().ClearQueue();"),
    ("OverlayRender.cpp", "const auto& snapshot = _snapshots.Latest();", "Prepare();"),
    ("DamageMenu.cpp", "// RENDER PATH BEGIN", "game_thread::Run(\"x\", [] {});"),
    ("DamageMenu.cpp", "// RENDER PATH BEGIN", "if (auto* ui = RE::UI::GetSingleton()) ui->GameIsPaused();"),
    ("SelfTest.cpp", "// RENDER PATH BEGIN", "static std::mutex g_planted;"),
]


def run(tree: pathlib.Path) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-I", "-X", "utf8", str(tree / "tools" / "damage" / "check_threads.py")], capture_output=True, text=True)


def main() -> int:
    failures: list[str] = []
    with tempfile.TemporaryDirectory() as scratch:
        tree = pathlib.Path(scratch) / "DovahHub"
        shutil.copytree(ROOT / FEATURE, tree / FEATURE)
        (tree / "tools" / "damage").mkdir(parents=True)
        shutil.copy2(CHECK, tree / "tools" / "damage" / "check_threads.py")
        clean = run(tree)
        if clean.returncode != 0:
            print(clean.stdout)
            print("the real tree fails the check; fix that first")
            return 1
        for name, anchor, plant in PLANTS:
            path = tree / FEATURE / name
            original = path.read_text(encoding="utf-8")
            assert anchor in original, (name, anchor)
            path.write_text(original.replace(anchor, anchor + "\n" + plant, 1), encoding="utf-8")
            result = run(tree)
            path.write_text(original, encoding="utf-8")
            if result.returncode == 0 or f"src/features/damage/{name}" not in result.stdout or "render path" not in result.stdout:
                failures.append(f"{name}: planting `{plant}` wasn't caught")
    for failure in failures:
        print(failure)
    print(f"render-path guard test: {len(PLANTS)} plants, {len(failures)} missed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
