# From DovahHeraldry (tools/localization), same author and licence; paths changed for Keepsakes.
"""Translation coverage for every language in the Keepsakes catalogue (the suite's rule from DMN-16 and DWL-20).

Checks, per language:
  missing     a catalogue row with no text for the language
  identical   text equal to the English key (names and terms listed in same_as_english.txt are allowed)
  english     English words left inside a translation (words listed in same_as_english.txt are allowed)

and, once for the sources:
  bypass      player-facing text in the page script, the page HTML or the plugin that is not a catalogue key, so it
              would show in English whatever the language (text the player never reads is listed in not_player_text.txt)

Exit code 1 when anything is found, so the release and the test run fail on an untranslated string.
Run from the repository root:  python tools/localization/coverage.py [--counts]
"""
from __future__ import annotations

import argparse
import re
import sys
from collections import defaultdict
from pathlib import Path

# DHUB-217: inside DovahHub: tools/keepsakes/localization, the page in web/modules/keepsakes, the code in src/features/keepsakes
ROOT = Path(__file__).resolve().parents[3]
HERE = ROOT / "tools/keepsakes/localization"
PAGE = "web/modules/keepsakes"
SRC = "src/features/keepsakes"
CODES = ["en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko"]
CJK = {"zh-CN", "ja", "ko"}
PLACEHOLDER = re.compile(r"\{\d\}")

FUNCTION_WORDS = set("""
the and or of to for from with without your you yours this that these those is are was were be been it its
not can can't cannot will would should must has have had into onto than then there here when where which who what
all every some any no none one two first next more less much many very only also again already still yet now
""".split())


def catalogue():
    rows = []
    for number, line in enumerate((HERE / "catalog.txt").read_text(encoding="utf-8").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        cells = line.split("|")
        cells += [""] * (len(CODES) - len(cells))
        rows.append((number, cells[: len(CODES)]))
    return rows


def allowlist(name):
    """lines 'code|text': code is a language, '*' for every language, or 'file' for a whole source file; ' #' starts
    a comment"""
    allowed = defaultdict(set)
    path = HERE / name
    if not path.exists():
        return allowed
    for line in path.read_text(encoding="utf-8").splitlines():
        line = "" if line.startswith("#") else line.split(" #", 1)[0].rstrip()
        if not line:
            continue
        code, _, text = line.partition("|")
        allowed[code].add(text)
    return allowed


def strip_phrases(value, phrases):
    for phrase in sorted(phrases, key=len, reverse=True):
        value = re.sub(r"(?<![A-Za-z])" + re.escape(phrase) + r"(?![A-Za-z])", " ", value, flags=re.IGNORECASE)
    return value


def words(text):
    text = re.sub(r"[⺀-鿿가-힯豈-﫿＀-￯]", " ", PLACEHOLDER.sub(" ", text))
    tokens = re.findall(r"[^\W\d_]+(?:['’-][^\W\d_]+)*", text)
    return [t for t in tokens if t.isascii()]


def looks_like_text(literal):
    """prose rather than an identifier, key, path, format spec or markup: two words, or one capitalised word"""
    s = literal.strip()
    if not re.search(r"[A-Za-z]{2,}", s) or s.startswith("<"):
        return False
    if re.search(r"[A-Za-z]{2,}[ ’'][A-Za-z]", s):
        return True
    return bool(re.fullmatch(r"[A-Z][a-z]+[.!?…]?", s))


# ---- sources -------------------------------------------------------------------------------------------------------
CPP_LITERAL = re.compile(r'(?<![A-Za-z0-9_])(?:u8)?"((?:[^"\\\n]|\\.)*)"')
# DHUB-217: and DovahHub's Timer::LogName, which marks a timer call's name for the log only (src/Timer.h)
LOG_CALL = re.compile(r"\b(?:logger::\w+|SKSE::log::\w+|spdlog::\w+|static_assert|throw\s+std::\w+|assert|Timer::LogName)\s*\(|\.log\s*\(")


def statement(text, index):
    start = max(text.rfind(";", 0, index), text.rfind("{\n", 0, index), text.rfind("}\n", 0, index)) + 1
    end = text.find(";", index)
    return text[start : end if end >= 0 else len(text)]


def cpp_sources(skip):
    found = []
    for path in sorted((ROOT / SRC).rglob("*")):
        rel = path.relative_to(ROOT).as_posix()
        if path.suffix not in {".cpp", ".h"} or rel in skip:
            continue
        text = path.read_text(encoding="utf-8")
        text_nc = re.sub(r"//[^\n]*", lambda m: " " * len(m.group(0)), text)
        for match in CPP_LITERAL.finditer(text_nc):
            literal = match.group(1).replace('\\"', '"')  # a quote inside a C++ string is part of the key
            source = text_nc[text_nc.rfind("\n", 0, match.start()) + 1 : text_nc.find("\n", match.start())]
            if source.lstrip().startswith("#") or LOG_CALL.search(statement(text_nc, match.start())):
                continue
            if looks_like_text(literal):
                found.append((rel, text_nc.count("\n", 0, match.start()) + 1, literal))
    return found


JS_LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"|\'((?:[^\'\\\n]|\\.)*)\'')
JS_TRANSLATED = re.compile(r"\bt\(\s*$")


def page_sources(page=None):
    """the page's scripts (not locales.js) and its index.html"""
    page = page or (ROOT / PAGE)
    found = []
    for path in sorted(page.glob("*.js")):
        if path.name == "locales.js":
            continue
        rel = path.relative_to(ROOT).as_posix()
        script = path.read_text(encoding="utf-8")
        script = re.sub(r"(?m)^\s*//[^\n]*|(?<=[;{}),])\s*//[^\n]*", lambda m: " " * len(m.group(0)), script)
        for match in JS_LITERAL.finditer(script):
            literal = match.group(1) if match.group(1) is not None else match.group(2)
            line = script.count("\n", 0, match.start()) + 1
            if looks_like_text(literal):
                found.append((rel, line, literal))
        # text written straight into markup in template strings
        for match in re.finditer(r"`(?:[^`\\]|\\.)*`", script):
            template = re.sub(r"\$\{(?:[^{}]|\{[^{}]*\})*\}", "\u0000", match.group(0))
            for text in re.finditer(r">([^<>\u0000`]*[A-Za-z]{2,}[^<>\u0000`]*)<", template):
                found.append((rel, script.count("\n", 0, match.start()) + 1, text.group(1).strip()))
    html_path = page / "index.html"
    if html_path.exists():
        html = html_path.read_text(encoding="utf-8")
        rel = html_path.relative_to(ROOT).as_posix()
        for match in re.finditer(r'data-i18n="([^"]*)"', html):
            found.append((rel, html.count("\n", 0, match.start()) + 1, match.group(1)))
        for match in re.finditer(r'\b(?:title|aria-label|placeholder|alt)="([^"]*[A-Za-z]{2,}[^"]*)"', html):
            tag = html[html.rfind("<", 0, match.start()) : html.find(">", match.end()) + 1]
            if "data-i18n" not in tag:
                found.append((rel, html.count("\n", 0, match.start()) + 1, "attribute without data-i18n: " + match.group(1)))
        stripped = re.sub(r"<(script|style)[\s\S]*?</\1>", "", html)
        for match in re.finditer(r"<([a-z0-9]+)([^>]*)>([^<]*[A-Za-z]{2,}[^<]*)<", stripped):
            if "data-i18n" not in match.group(2):
                found.append((rel, 0, "markup without data-i18n: " + match.group(3).strip()))
    return found


# ---- report --------------------------------------------------------------------------------------------------------
def run():
    rows = catalogue()
    keys = {cells[0] for _, cells in rows}
    same = allowlist("same_as_english.txt")
    not_listed = allowlist("not_player_text.txt")
    not_text = {t.strip() for t in not_listed["*"]}
    skip = {t.strip() for t in not_listed["file"]}
    vocabulary = {w.lower() for _, cells in rows for w in words(cells[0].split("#")[0]) if len(w) >= 3} | FUNCTION_WORDS
    counts = {code: {"missing": [], "identical": [], "english": []} for code in CODES[1:]}
    for number, cells in rows:
        english = cells[0].split("#")[0]  # a key's context after '#' isn't English the player reads
        english_words = {w.lower() for w in words(english)}
        for index, code in enumerate(CODES[1:], 1):
            value = cells[index].strip()
            allowed = same["*"] | same[code]
            if not value:
                counts[code]["missing"].append((number, english, ""))
                continue
            if value == english and english not in allowed:
                counts[code]["identical"].append((number, english, value))
                continue
            left = []
            for word in words(strip_phrases(value, allowed)):
                low = word.lower()
                if code in CJK and len(word) >= 2:
                    left.append(word)
                elif low in vocabulary and (low in english_words or low in FUNCTION_WORDS or len(low) >= 4):
                    left.append(word)
            if left and value != english:
                counts[code]["english"].append((number, english, ", ".join(dict.fromkeys(left))))
    bypass, seen = [], set()
    for file, line, text in cpp_sources(skip) + page_sources():
        key = text.strip()
        if key in keys or key in not_text or file in skip or (file, key) in seen:
            continue
        seen.add((file, key))
        bypass.append((file, line, key))
    return rows, counts, bypass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--counts", action="store_true", help="only the table of counts")
    args = parser.parse_args()
    rows, counts, bypass = run()
    print(f"Catalogue: {len(rows)} keys, {len(CODES) - 1} translations each")
    print(f"{'language':10}{'missing':>9}{'identical':>11}{'english':>9}{'total':>7}")
    total = 0
    for code, found in counts.items():
        n = sum(len(v) for v in found.values())
        total += n
        print(f"{code:10}{len(found['missing']):>9}{len(found['identical']):>11}{len(found['english']):>9}{n:>7}")
    print(f"Player text outside the catalogue (every language): {len(bypass)}")
    if not args.counts:
        for code, found in counts.items():
            for kind, items in found.items():
                for number, english, detail in items:
                    print(f"  {code} {kind} catalog.txt:{number}: {english!r} -> {detail}")
        for file, line, key in bypass:
            print(f"  bypass {file}:{line}: {key}")
    failed = total + len(bypass)
    print("OK: every player-facing string is translated." if not failed else f"FAILED: {failed} findings.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
