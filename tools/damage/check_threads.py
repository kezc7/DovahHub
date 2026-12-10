"""Source check for the game-thread rule. Exit 1 on any finding.

- No SKSE task queue for game work: AddTask and AddUITask can both run on worker threads in some
  load orders. The only one left is the shared header's fallback for when no frame hook exists.
- src/third_party/DovahGameThread.h is DovahHub's, unchanged: the copy from the DovahHub commit pinned
  below. A newer DovahHub doesn't fail this; taking it is a decision, made by updating the pin.
- The pump is installed at kPostLoad, and the game thread comes from it: RE::Main's threadID is
  read only in GameThread.cpp, for when there is no pump. Nothing uses std::this_thread for it.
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

import hashlib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
SHARED = SRC / "third_party" / "DovahGameThread.h"
# DovahHub 025314d (DHUB-123: the fallback never runs game work off the game thread), src/api/DovahGameThread.h,
# LF line endings
SHARED_COMMIT = "025314d"
SHARED_SHA256 = "46f138d65685ca4a6ea261d4d7317c0b1418a2a89a16b6259f300b48be6c342d"

# file: text that must appear in it
REQUIRED = {
    "DamageMenu.cpp": [
        "game_thread::OnIt()",
        "Renderer::GetSingleton().Render(uiMovie.get())",
    ],
    "Renderer.cpp": ["game_thread::Next(", "_snapshots.Publish()", "api::Tick()"],
    "OverlayRender.cpp": ["void Renderer::Render(", "_snapshots.Latest()", "core::overlay::Plan("],
    "main.cpp": [
        "Renderer::GetSingleton().Start()",
        "case SKSE::MessagingInterface::kPostLoad:",
        "game_thread::Install()",
        "game_thread::Run(\"the overlay menu registration\"",
        "game_thread::Run(\"showing the overlay\"",
        "RequestClear()",
    ],
    "Hub.cpp": ["game_thread::WarnOff(\"a DovahHub request\")"],
    "CombatCapture.cpp": ["game_thread::WarnOff(\"the TESHitEvent sink\")", "game_thread::WarnOff(\"the HandleHealthDamage hook\")"],
    "ArrowImpactHook.cpp": ["game_thread::WarnOff(\"the ArrowProjectile::AddImpact hook\")"],
    "Api.cpp": ["game_thread::OnIt()"],
    "GameThread.cpp": [
        "#include \"third_party/DovahGameThread.h\"",
        "DovahGameThread::Install(\"DovahDamage\")",
        "DovahGameThread::Post(",
        "DovahGameThread::Id()",
        "DovahGameThread::Note(",
    ],
}
# file: text that must not appear in it
FORBIDDEN = {
    "main.cpp": ["Renderer::GetSingleton().Clear(", "DamageMenu::GetMovie("],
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
        if path != SHARED:
            for match in re.finditer(r"\b(AddTask|AddUITask)\s*\(", code):
                findings.append(f"{name}:{line_of(code, match.start())}: {match.group(1)} can run on a worker thread; use game_thread::Run")
            for match in re.finditer(r"std::this_thread::get_id", code):
                findings.append(f"{name}:{line_of(code, match.start())}: the game thread comes from the pump; use game_thread::OnIt")
        if path.name != "GameThread.cpp" and "third_party" not in path.parts:
            for match in re.finditer(r"\bthreadID\b", code):
                findings.append(f"{name}:{line_of(code, match.start())}: the game thread comes from the pump, not RE::Main's threadID")

    if not SHARED.exists():
        findings.append("src/third_party/DovahGameThread.h: missing")
    else:
        text = SHARED.read_bytes().replace(b"\r\n", b"\n")
        if hashlib.sha256(text).hexdigest() != SHARED_SHA256:
            findings.append(f"src/third_party/DovahGameThread.h: not DovahHub {SHARED_COMMIT}'s copy; take it with "
                            f"git -C ../DovahHub show {SHARED_COMMIT}:src/api/DovahGameThread.h, don't edit it here")

    by_name = {path.name: strip_comments(path.read_text(encoding="utf-8")) for path in sources if "third_party" not in path.parts}
    for file, needles in REQUIRED.items():
        code = by_name.get(file)
        if code is None:
            findings.append(f"src/{file}: missing")
            continue
        for needle in needles:
            if needle not in code:
                findings.append(f"src/{file}: no {needle}")
    for file, needles in FORBIDDEN.items():
        code = by_name.get(file, "")
        for needle in needles:
            if needle in code:
                findings.append(f"src/{file}: {needle} touches the overlay movie outside its own frame update")

    # the render path
    for name in RENDER_FILES:
        path = SRC / name
        if not path.exists():
            findings.append(f"src/{name}: missing (the overlay's render path)")
            continue
        check_render(f"src/{name}", path.read_text(encoding="utf-8"), 1, findings)
    for name in RENDER_REGIONS:
        path = SRC / name
        raw = path.read_text(encoding="utf-8") if path.exists() else ""
        regions = list(re.finditer(r"//\s*RENDER PATH BEGIN[^\n]*\n(.*?)//\s*RENDER PATH END", raw, flags=re.S))
        if not regions:
            findings.append(f"src/{name}: no RENDER PATH BEGIN/END region")
        for region in regions:
            check_render(f"src/{name}", region.group(1), line_of(raw, region.start(1)), findings)

    for finding in findings:
        print(finding)
    print(f"game-thread check: {len(sources)} files, {len(findings)} findings")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
