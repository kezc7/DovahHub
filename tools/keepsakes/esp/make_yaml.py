"""Writes esp/DovahHubKeepsakes (Spriggit YAML) from the record list below. After DovahStable's tools/esp/make_yaml.py.

The YAML is the source tools/esp.ps1 builds into DovahHubKeepsakes.esp (ESL-flagged). Many records repeat one pattern
(64 sealed letters, 32 poster keepsakes), so they are written here; run it after changing the list, then let Spriggit
rewrite the YAML in its canonical form and review the diff:

    python tools/esp/make_yaml.py
    ./tools/esp.ps1 build
    ./tools/esp.ps1 serialize -Plugin build/esp/DovahHubKeepsakes.esp
    ./tools/esp.ps1 check

Form IDs are fixed here and mirrored in src/core/Forms.h (tests/esp checks they agree).

Nothing vanilla is copied. The letters name the game's own note mesh by path (Clutter\\Books\\Note01.nif, the one the
courier's letters use) and the trophy pedestals name Hearthfire's own pedestal meshes by path (DKS-44); everything
else names our own script-made meshes. The trophies themselves are HearthFires.esm's
own trophy statics and the game's own mammoth skull, giant's club and dragon priest masks, which the DLL places as
their own objects: none of them is in this plugin. The names here are the English fallbacks and catalogue keys; the
DLL renames the forms in the player's language (src/plugin/Records.cpp). No activate text is set, so the game shows its
own word for "Activate" in its own language.
"""

from __future__ import annotations

import os
import shutil

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "esp", "DovahHubKeepsakes")  # DHUB-217: tools/keepsakes/esp
PLUGIN = "DovahHubKeepsakes.esp"
ESP_VERSION = 6  # 2: the mailbox and the sealed letters (DKS-24); 3: the guests' quest (DKS-25); 4: the pedestals (DKS-44);
#                 5: the picture frame, the charter frame and the writing box (DKS-62 to DKS-64);
#                 6: the mailbox without its model (DKS-70)

# ---- form ids (keep in sync with src/core/Forms.h) ---------------------------------------------------------------
GLOB_VERSION = 0x800
ACTI_PLAQUE = 0x801
ACTI_POSTER = 0x802
ACTI_POSTER_TORN = 0x803
STAT_MASK_MOUNT = 0x804
STAT_CLUB_MOUNT = 0x805
ACTI_MAILBOX = 0x806
QUST_GUESTS, GUEST_SLOTS = 0x807, 4
STAT_PEDESTAL_SMALL = 0x808
STAT_PEDESTAL_LARGE = 0x809
ACTI_PICTURE_FRAME = 0x80A
ACTI_CHARTER_FRAME = 0x80B
ACTI_WRITING_BOX = 0x80C
SANDBOX_PACKAGE = "0BFB6B:Skyrim.esm"  # DefaultSandboxCurrentLocation1024
BOOK_LETTER_FIRST, LETTER_COUNT = 0x810, 64
BOOK_POSTER_FIRST, POSTER_COUNT = 0x860, 32
BOOK_SEALED_FIRST, SEALED_COUNT = 0x880, 16

MODELS = "DovahHubKeepsakes"


def fk(local: int) -> str:
    return f"{local:06X}:{PLUGIN}"


def name(value: str) -> str:
    return f"Name:\n  TargetLanguage: English\n  Value: {value}\n"


def bounds(lo, hi) -> str:
    return f"ObjectBounds:\n  First: {lo[0]}, {lo[1]}, {lo[2]}\n  Second: {hi[0]}, {hi[1]}, {hi[2]}\n"


def model(path: str) -> str:
    return f"Model:\n  File: {path}\n"


RECORDS = []  # (folder, editor id, local id, body)


def add(folder, editor_id, local, body, object_type=None):
    head = f"MutagenObjectType: {object_type}\n" if object_type else ""  # Spriggit reads it first
    RECORDS.append((folder, editor_id, local, head + f"FormKey: {fk(local)}\nEditorID: {editor_id}\n" + body))


add("Globals", "DKS_EspVersion", GLOB_VERSION, f"Data: {ESP_VERSION}\n", object_type="GlobalShort")

# the plaque under each trophy: our board, its face the player's arms (DovahHeraldry) or plain carved wood
add("Activators", "DKS_TrophyPlaque", ACTI_PLAQUE,
    bounds((-17, 0, -21), (17, 3, 21)) + name("Trophy") + model(rf"{MODELS}\Plaque.nif"))
# the poster on a wall, and its torn remains when the bounty is paid
add("Activators", "DKS_Poster", ACTI_POSTER,
    bounds((-17, 0, -23), (17, 2, 23)) + name("Wanted poster") + model(rf"{MODELS}\Poster.nif"))
add("Activators", "DKS_PosterTorn", ACTI_POSTER_TORN,
    bounds((-17, 0, -2), (17, 2, 23)) + name("Torn poster") + model(rf"{MODELS}\PosterTorn.nif"))
STATIC_TAIL = "Unused: 0x000000\n"  # as Spriggit writes every static
# mounts for the two trophies Hearthfire has no mesh for: a dragon priest mask and a giant's club, each the game's own
# item placed on our wooden mount
add("Statics", "DKS_MaskMount", STAT_MASK_MOUNT, bounds((-11, 0, -14), (11, 16, 14)) + model(rf"{MODELS}\MaskMount.nif") + STATIC_TAIL)
add("Statics", "DKS_ClubMount", STAT_CLUB_MOUNT, bounds((-40, 0, -8), (40, 9, 8)) + model(rf"{MODELS}\ClubMount.nif") + STATIC_TAIL)
# DKS-44: the pedestal a Hearthfire trophy figure stands on at the foot of the wall: Hearthfire's own pedestal meshes,
# by path (HearthFires.esm's trophy bases are furniture that open its trophy menu; these are plain statics), the small
# one 82 x 89 and the large 161 x 99, each with its top at its origin; the bounds are Hearthfire's own
add("Statics", "DKS_TrophyPedestalSmall", STAT_PEDESTAL_SMALL, bounds((-40, -44, -51), (40, 44, 0))
    + model(r"_BYOH\Architecture\BYOHHouse\BYOHBYOHTrophyPedistal01.nif") + STATIC_TAIL)
add("Statics", "DKS_TrophyPedestalLarge", STAT_PEDESTAL_LARGE, bounds((-80, -48, -46), (80, 48, 0))
    + model(r"_BYOH\Architecture\BYOHHouse\BYOHBYOHTrophyPedistal02.nif") + STATIC_TAIL)
# DKS-24: a mailbox on a wall beside each hold's inn, where the player posts the letters they've written
# DKS-36: its bounds are the letterbox's (keepsake_models.py build_mailbox)
# DKS-70: mailboxes are gone (every letter comes by courier). The form stays, without a model, only so the mailboxes an
# older save placed can be found and taken down after it loads (LettersMailboxes.cpp)
add("Activators", "DKS_Mailbox", ACTI_MAILBOX, "")  # no bounds or name either: nothing shows it (Spriggit writes none for it)
# DKS-62 to DKS-64: a portrait and a charter in their frames, hung like the plaques (the DLL dresses their faces), and a
# writing box for a table, which counts as a desk and opens the letter form; bounds from keepsake_models.py
add("Activators", "DKS_PictureFrame", ACTI_PICTURE_FRAME,
    bounds((-15, 0, -19), (15, 3, 28)) + name("Portrait") + model(rf"{MODELS}\PictureFrame.nif"))
add("Activators", "DKS_CharterFrame", ACTI_CHARTER_FRAME,
    bounds((-22, 0, -43), (22, 2, 28)) + name("Charter") + model(rf"{MODELS}\CharterFrame.nif"))
add("Activators", "DKS_WritingBox", ACTI_WRITING_BOX,
    bounds((-18, -12, 0), (18, 12, 31)) + name("Writing box") + model(rf"{MODELS}\WritingBox.nif"))

# a note that teaches nothing, worth nothing and weighs nothing (Spriggit's canonical form leaves out zero value and
# weight, so they aren't written)
# INAM is separate from the world model: the inventory preview and BookMenu use Skyrim's animated HighPolyNote
# [STAT:00097788], as WERoad08CourierLetter does. Without it, BookMenu crashes before our reading sink can run.
NOTE = ("Type: NoteOrScroll\nTeaches:\n  MutagenObjectType: BookTeachesNothing\n  RawContent: 0\n"
        "InventoryArt: 097788:Skyrim.esm\n")
# The page under the DLL's own reading view: a mark, no words, so nothing on it is left untranslated (DKS-14 decides how
# letters and posters are read)
BLANK_PAGE = "<p align=\"center\">~</p>"

LETTER_TEXT = BLANK_PAGE
for i in range(LETTER_COUNT):
    add("Books", f"DKS_Letter{i:02d}", BOOK_LETTER_FIRST + i,
        bounds((-6, -8, 0), (6, 8, 1)) + name("Sealed letter") + model(r"Clutter\Books\Note01.nif")
        + f"BookText:\n  TargetLanguage: English\n  Value: {LETTER_TEXT}\n" + NOTE)

# DKS-25: an invited guest wanders the player's home: a quest of four aliases on the game's own sandbox package (no
# package of ours), filled and cleared by papyrus/DKS_GuestQuest.psc as DovahFollowerControl fills its residences
GUEST_ALIASES = ""
for i in range(GUEST_SLOTS):
    GUEST_ALIASES += (f"- ID: {i}\n" if i else "- ") + ("" if i else "") + \
        (f"  Name: Guest{i:02d}\n" if i else f"Name: Guest{i:02d}\n") + \
        "  Flags:\n  - Optional\n  - AllowReserved\n  PackageData:\n" + f"  - {SANDBOX_PACKAGE}\n"
add("Quests", "DKS_GuestQuest", QUST_GUESTS,
    "VirtualMachineAdapter:\n  Scripts:\n  - Name: DKS_GuestQuest\n  FileName: ''\n"
    "Flags:\n- StartGameEnabled\n- ExcludeFromDialogExport\nPriority: 60\nType: Misc\n"
    f"NextAliasID: {GUEST_SLOTS}\nAliases:\n" + GUEST_ALIASES)

# DKS-24: the player's own letters, sealed and carried until they're posted
for i in range(SEALED_COUNT):
    add("Books", f"DKS_Sealed{i:02d}", BOOK_SEALED_FIRST + i,
        bounds((-6, -8, 0), (6, 8, 1)) + name("Your letter") + model(r"Clutter\Books\Note01.nif")
        + f"BookText:\n  TargetLanguage: English\n  Value: {LETTER_TEXT}\n" + NOTE)

POSTER_TEXT = BLANK_PAGE
for i in range(POSTER_COUNT):
    add("Books", f"DKS_PosterKeepsake{i:02d}", BOOK_POSTER_FIRST + i,
        bounds((-17, -23, 0), (17, 23, 2)) + name("Wanted poster") + model(rf"{MODELS}\PosterSheet.nif")
        + f"BookText:\n  TargetLanguage: English\n  Value: {POSTER_TEXT}\n" + NOTE)

RECORD_DATA = """SpriggitSource:
  PackageName: Spriggit.Yaml.Skyrim
  Version: 0.41
ModKey: DovahHubKeepsakes.esp
GameRelease: SkyrimSE
ModHeader:
  Flags:
  - Small
  Stats:
    Version: 1.7
  Author: KezC7
  Description: DovahHub Keepsakes - wanted posters, trophies and letters
  MasterReferences:
  - Master: Skyrim.esm
    FileSize: 0
"""

META = """{
  "PackageName": "Spriggit.Yaml.Skyrim",
  "Version": "0.41.0",
  "Release": "SkyrimSE",
  "ModKey": "DovahHubKeepsakes.esp"
}"""


def main():
    root = os.path.abspath(ROOT)
    if os.path.isdir(root):
        shutil.rmtree(root)
    os.makedirs(root)
    with open(os.path.join(root, "RecordData.yaml"), "w", encoding="utf-8", newline="\n") as f:
        f.write(RECORD_DATA)
    with open(os.path.join(root, "spriggit-meta.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(META)
    for folder, editor_id, local, body in RECORDS:
        path = os.path.join(root, folder, f"{editor_id} - {local:06X}_{PLUGIN}.yaml")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(body)
    print(f"wrote {len(RECORDS)} records to {root}")


if __name__ == "__main__":
    main()
