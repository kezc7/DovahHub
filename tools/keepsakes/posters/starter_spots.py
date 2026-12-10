"""Writes the starter set of poster spots (DKS-8) from the game's own data, read-only:

    python tools/posters/starter_spots.py "<Skyrim Data folder>"

For each hold, the outside of its town inn's door and, in the five walled cities, the inside of each city gate: a
place where people pass and a wall to nail a poster to. Each spot is the door's position and heading. The DLL settles
the poster on the wall beside the door with a raycast when the cell first loads, left of the door, else right ("approx":
true), so nothing here needs to know where the wall is. A tester's own marked spots (/keepsakes.poster.mark) are exact.

Writes Data/SKSE/Plugins/DovahHubKeepsakes/PosterSpots.json. Nothing from the game is copied: only form IDs, positions
and headings, which identify places in the player's own game.
"""
from __future__ import annotations

import json
import math
import os
import struct
import sys
import zlib

# DHUB-217: inside DovahHub: src/features/keepsakes/data (shipped as SKSE/Plugins/DovahHubKeepsakes)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
OUT = os.path.join(ROOT, "src", "features", "keepsakes", "data", "PosterSpots.json")

# hold: (the town's inn cell, the city's own worldspace or None)
HOLDS = {
    "Whiterun": ("WhiterunBanneredMare", "WhiterunWorld"),
    "Rift": ("RiftenBeeandBarb", "RiftenWorld"),
    "Haafingar": ("SolitudeWinkingSkeever", "SolitudeWorld"),
    "Eastmarch": ("WindhelmCandlehearthHall", "WindhelmWorld"),
    "Reach": ("MarkarthSilverBloodInn", "MarkarthWorld"),
    "Falkreath": ("FalkreathDeadMansDrink", None),
    "Hjaalmarch": ("MorthalMoorsideInn", None),
    "Pale": ("DawnstarWindpeakInn", None),
    "Winterhold": ("WinterholdTheFrozenHearth", None),
}
MAX_GATES = 2


def subrecords(data):
    i, big = 0, None
    while i + 6 <= len(data):
        sig = data[i:i + 4].decode("latin-1")
        size = struct.unpack_from("<H", data, i + 4)[0]
        i += 6
        if sig == "XXXX":
            big = struct.unpack_from("<I", data, i)[0]
            i += size
            continue
        if big is not None:
            size, big = big, None
        yield sig, data[i:i + size]
        i += size


def walk(blob, start, end, world, cell, out):
    """every record with the worldspace and cell it sits in"""
    i = start
    while i + 24 <= end:
        sig = blob[i:i + 4].decode("latin-1")
        size = struct.unpack_from("<I", blob, i + 4)[0]
        if sig == "GRUP":
            label, kind = struct.unpack_from("<Ii", blob, i + 8)
            w, c = world, cell
            if kind == 1:          # a worldspace's children
                w, c = label, None
            elif kind in (6, 8, 9, 10):  # a cell's children (persistent, temporary, visible distant)
                c = label
            walk(blob, i + 24, i + size, w, c, out)
            i += size
            continue
        flags, form = struct.unpack_from("<II", blob, i + 8)
        data = blob[i + 24:i + 24 + size]
        if flags & 0x00040000:
            data = zlib.decompress(data[4:])
        out.append((sig, form, world, cell, data))
        i += 24 + size


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    blob = open(os.path.join(sys.argv[1], "Skyrim.esm"), "rb").read()
    header = struct.unpack_from("<I", blob, 4)[0]
    records = []
    walk(blob, 24 + header, len(blob), None, None, records)
    edid, refs = {}, {}
    for sig, form, world, cell, data in records:
        fields = {}
        for sub, value in subrecords(data):
            fields.setdefault(sub, value)
        if "EDID" in fields:
            edid[form] = fields["EDID"].split(b"\0")[0].decode("latin-1")
        if sig == "REFR" and "DATA" in fields and len(fields["DATA"]) >= 24:
            x, y, z, rx, ry, rz = struct.unpack_from("<6f", fields["DATA"])
            teleport = struct.unpack_from("<I", fields["XTEL"])[0] if "XTEL" in fields else None
            refs[form] = {"world": world, "cell": cell, "pos": (x, y, z), "heading": rz, "to": teleport}
    by_name = {name: form for form, name in edid.items()}
    tamriel = by_name["Tamriel"]

    def key(form):
        return f"Skyrim.esm|0x{form:X}"

    def spot(hold, kind, ref_form):
        ref = refs[ref_form]
        x, y, z = ref["pos"]
        # no cell: a door like this is persistent and sits in its worldspace's persistent cell, so the DLL matches a
        # spot by its worldspace and its distance from the player
        return {"hold": hold, "kind": kind, "world": key(ref["world"]) if ref["world"] else "",
                "door": key(ref_form), "x": round(x, 1), "y": round(y, 1), "z": round(z, 1),
                "heading": round(math.degrees(ref["heading"]) % 360, 1), "approx": True}

    spots, problems = [], []
    for hold, (inn, city) in HOLDS.items():
        inn_cell = by_name.get(inn)
        outside = [r["to"] for r in refs.values() if r["cell"] == inn_cell and r["to"] and r["to"] in refs and refs[r["to"]]["world"]]
        if outside:
            spots.append(spot(hold, "inn", outside[0]))
        else:
            problems.append(f"{hold}: no outside door for {inn}")
        if city:
            world = by_name[city]
            gates = [form for form, r in sorted(refs.items()) if r["world"] == world and r["to"] in refs and refs[r["to"]]["world"] == tamriel]
            for form in gates[:MAX_GATES]:
                spots.append(spot(hold, "gate", form))
            if not gates:
                problems.append(f"{hold}: no gate found in {city}")
    for p in problems:
        print("PROBLEM", p)
    data = {"version": 1, "note": "Poster spots. Written by tools/posters/starter_spots.py from the game's data; "
                                 "/keepsakes.poster.mark adds exact ones to PosterSpots-marked.json.", "spots": spots}
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    for s in spots:
        print(f"SPOT {s['hold']:11} {s['kind']:5} {s['world']:22} ({s['x']}, {s['y']}, {s['z']}) {s['heading']}")
    print(f"wrote {len(spots)} spots to {OUT}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
