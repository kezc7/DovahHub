"""Source check for the game-thread rule. Exit 1 on any finding.

- No SKSE task queue for game work: AddTask and AddUITask can both run on worker threads in some
  load orders. The only one left is the shared header's fallback for when no frame hook exists.
- DHUB-213 (merge cut 1): the feature lives in DovahHub (src/features/damage) and uses DovahHub's own pump,
  src/api/DovahGameThread.h, which DovahHub installs. No copy of DovahGameThread.h under src/features.
- The game thread comes from the pump: RE::Main's threadID is read only in GameThread.cpp, for when
  there is no pump. Nothing uses std::this_thread for it.
- The overlay is split (DDA-15). The game thread prepares each frame through the pump
  (Renderer::Prepare) and publishes a snapshot; the overlay menu's AdvanceMovie, on whatever thread it
  arrives, only draws the latest snapshot (Renderer::Render in OverlayRender.cpp). The render path is
  OverlayRender.cpp and every "RENDER PATH BEGIN" to "RENDER PATH END" region: it must touch no game
  object, take no lock, wait for nothing, log nothing and post nothing. The game thread's half never
  touches the movie. Loads and menus ask for a clear.
- Each place that reaches game code on a thread it doesn't choose either goes through
  game_thread::Run or notes it with game_thread::WarnOff.
"""

from __future__ import annotations

import pathlib
import re
import sys

# tools/damage/check_threads.py in DovahHub: the repository is two folders up, the feature's sources under it
ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
FEATURES = ROOT / "src" / "features"
SRC = FEATURES / "damage"

# file: text that must appear in it
REQUIRED = {
    "DamageMenu.cpp": [
        "game_thread::OnIt()",
        "Renderer::GetSingleton().Render(uiMovie.get())",
    ],
    "Renderer.cpp": ["game_thread::Next(", "_snapshots.Publish()", "api::Tick()"],
    "OverlayRender.cpp": ["void Renderer::Render(", "_snapshots.Latest()", "core::overlay::Plan("],
    # the feature's start and its save events (DovahDamage's main.cpp until the merge)
    "Feature.cpp": [
        "Renderer::GetSingleton().Start()",
        "game_thread::Run(\"the overlay menu registration\"",
        "game_thread::Run(\"showing the overlay\"",
        "RequestClear()",
    ],
    "Hub.cpp": ["game_thread::WarnOff(\"a DovahHub request\")"],
    "CombatCapture.cpp": ["game_thread::WarnOff(\"the TESHitEvent sink\")", "game_thread::WarnOff(\"the HandleHealthDamage hook\")"],
    "ArrowImpactHook.cpp": ["game_thread::WarnOff(\"the ArrowProjectile::AddImpact hook\")"],
    "Api.cpp": ["game_thread::OnIt()"],
    "GameThread.cpp": [
        "#include \"api/DovahGameThread.h\"",
        "DovahGameThread::Post(",
        "DovahGameThread::Id()",
        "DovahGameThread::Note(",
    ],
}
# file: text that must not appear in it
FORBIDDEN = {
    "Feature.cpp": ["Renderer::GetSingleton().Clear(", "DamageMenu::GetMovie("],
    "Hub.cpp": ["DamageMenu::GetMovie(", "Renderer::GetSingleton()"],
    # the game thread's half never touches the movie
    "Renderer.cpp": ["DamageMenu::GetMovie(", "Invoke", "GetVariable", "GFxValue"],
    # the frame isn't handed over any more: AdvanceMovie only draws
    "DamageMenu.cpp": ["game_thread::Run(", "Prepare(", "g_frameGate", "api::Tick"],
    # the self-test's movie work runs in the overlay's update (OnRender)
    "SelfTest.cpp": ["DamageMenu::GetMovie("],
}

# Files and regions that run in the overlay's update, on whatever thread the game runs it.
RENDER_FILES = ["OverlayRender.cpp"]
RENDER_REGIONS = ["DamageMenu.cpp", "SelfTest.cpp"]
# what the render path must not do, with why
RENDER_FORBIDDEN = [
    (r"\bRE::(?:Actor|Character|PlayerCharacter|PlayerCamera|TESForm|TESObjectREFR|TESNPC|SpellItem|UI|Main|NiCamera|"
     r"ScriptEventSourceHolder|BSScaleformManager|UIMessageQueue|MagicCaster)\b", "a game object"),
    (r"\b(?:LookupByHandle|LookupByID|GetMagicCaster|GetPosition|AsActorValueOwner|IsMenuOpen|GameIsPaused)\b", "a game object"),
    (r"(?<!Renderer::)\bGetSingleton\s*\(", "a game or plugin singleton"),
    (r"\b(?:CombatCapture|api::|fights::|hub::)", "a part that locks or reads game state"),
    (r"\b(?:std::mutex|std::shared_mutex|scoped_lock|lock_guard|unique_lock|condition_variable)\b|\.lock\s*\(", "a lock"),
    (r"\b(?:sleep_for|sleep_until|Sleep)\s*\(|\.wait\s*\(", "a wait"),
    (r"\b(?:SKSE::log|spdlog)\b", "logging, which locks"),
    (r"\b(?:game_thread::Run|game_thread::Next|game_thread::WarnOff|DovahGameThread::|AddTask|AddUITask)\b", "posting work, which locks"),
    (r"\.Prepare\s*\(|\bPrepare\s*\(\s*\)", "the game thread's half"),
]



def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def line_of(code: str, index: int) -> int:
    return code.count("\n", 0, index) + 1


def check_render(name: str, text: str, first_line: int, findings: list[str]) -> None:
    code = strip_comments(text)
    for pattern, why in RENDER_FORBIDDEN:
        for match in re.finditer(pattern, code):
            line = first_line + code.count("\n", 0, match.start())
            findings.append(f"{name}:{line}: the render path touches {why} ({match.group(0).strip()}); "
                            "it may only read the latest snapshot and call the movie")


def main() -> int:
    findings: list[str] = []
    sources = [path for path in sorted(SRC.rglob("*")) if path.suffix in {".cpp", ".h"}]
    for path in sources:
        code = strip_comments(path.read_text(encoding="utf-8"))
        name = path.relative_to(ROOT).as_posix()
        for match in re.finditer(r"\b(AddTask|AddUITask)\s*\(", code):
            findings.append(f"{name}:{line_of(code, match.start())}: {match.group(1)} can run on a worker thread; use game_thread::Run")
        for match in re.finditer(r"std::this_thread::get_id", code):
            findings.append(f"{name}:{line_of(code, match.start())}: the game thread comes from the pump; use game_thread::OnIt")
        if path.name != "GameThread.cpp":
            for match in re.finditer(r"\bthreadID\b", code):
                findings.append(f"{name}:{line_of(code, match.start())}: the game thread comes from the pump, not RE::Main's threadID")

    # one pump, DovahHub's: a feature never brings its own copy of the header
    for copy in sorted(FEATURES.rglob("DovahGameThread.h")):
        findings.append(f"{copy.relative_to(ROOT).as_posix()}: a copy of DovahGameThread.h; features use DovahHub's src/api/DovahGameThread.h")

    by_name = {path.name: strip_comments(path.read_text(encoding="utf-8")) for path in sources}
    for file, needles in REQUIRED.items():
        code = by_name.get(file)
        if code is None:
            findings.append(f"src/features/damage/{file}: missing")
            continue
        for needle in needles:
            if needle not in code:
                findings.append(f"src/features/damage/{file}: no {needle}")
    for file, needles in FORBIDDEN.items():
        code = by_name.get(file, "")
        for needle in needles:
            if needle in code:
                findings.append(f"src/features/damage/{file}: {needle} touches the overlay movie outside its own frame update")

    # the render path
    for name in RENDER_FILES:
        path = SRC / name
        if not path.exists():
            findings.append(f"src/features/damage/{name}: missing (the overlay's render path)")
            continue
        check_render(f"src/features/damage/{name}", path.read_text(encoding="utf-8"), 1, findings)
    for name in RENDER_REGIONS:
        path = SRC / name
        raw = path.read_text(encoding="utf-8") if path.exists() else ""
        regions = list(re.finditer(r"//\s*RENDER PATH BEGIN[^\n]*\n(.*?)//\s*RENDER PATH END", raw, flags=re.S))
        if not regions:
            findings.append(f"src/features/damage/{name}: no RENDER PATH BEGIN/END region")
        for region in regions:
            check_render(f"src/features/damage/{name}", region.group(1), line_of(raw, region.start(1)), findings)

    for finding in findings:
        print(finding)
    print(f"game-thread check: {len(sources)} files, {len(findings)} findings")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
