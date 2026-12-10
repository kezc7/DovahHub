"""Lists records of a Skyrim plugin, read-only: their form ID, editor ID, name and model. A developer aid for choosing
which vanilla or Hearthfire forms Keepsakes places or references (it never copies anything out of the plugin).

    python tools/esp/scan_plugin.py <plugin.esm> <TYPE>[,<TYPE>...] [editor-id regex]
    python tools/esp/scan_plugin.py HearthFires.esm STAT,ACTI,MSTT Trophy
"""
from __future__ import annotations

import re
import struct
import sys
import zlib


def subrecords(data: bytes):
    i = 0
    big = None
    while i + 6 <= len(data):
        sig = data[i : i + 4].decode("latin-1")
        size = struct.unpack_from("<H", data, i + 4)[0]
        i += 6
        if sig == "XXXX":
            big = struct.unpack_from("<I", data, i)[0]
            i += size
            continue
        if big is not None:
            size, big = big, None
        yield sig, data[i : i + size]
        i += size


def records(blob: bytes, start: int, end: int):
    i = start
    while i + 24 <= end:
        sig = blob[i : i + 4].decode("latin-1")
        size = struct.unpack_from("<I", blob, i + 4)[0]
        if sig == "GRUP":
            yield from records(blob, i + 24, i + size)
            i += size
            continue
        flags, form_id = struct.unpack_from("<II", blob, i + 8)
        data = blob[i + 24 : i + 24 + size]
        if flags & 0x00040000:  # compressed
            data = zlib.decompress(data[4:])
        yield sig, form_id, data
        i += 24 + size


def zstring(value: bytes) -> str:
    return value.split(b"\0", 1)[0].decode("utf-8", "replace")


def main() -> int:
    sys.stdout.reconfigure(errors="replace")
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    path, types = sys.argv[1], set(sys.argv[2].split(","))
    pattern = re.compile(sys.argv[3], re.IGNORECASE) if len(sys.argv) > 3 else None
    blob = open(path, "rb").read()
    header_size = struct.unpack_from("<I", blob, 4)[0]
    for sig, form_id, data in records(blob, 24 + header_size, len(blob)):
        if sig not in types:
            continue
        fields = {}
        for sub, value in subrecords(data):
            fields.setdefault(sub, value)
        edid = zstring(fields.get("EDID", b""))
        if pattern and not pattern.search(edid):
            continue
        name = fields.get("FULL", b"")
        name = f"lstring {struct.unpack_from('<I', name)[0]:#x}" if len(name) == 4 else zstring(name)
        print(f"{sig} {form_id:08X} {edid:48} {zstring(fields.get('MODL', b'')):60} {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
