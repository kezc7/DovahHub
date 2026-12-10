"""Reads one file out of a Skyrim SE archive (BSA version 105), for the release build to measure from.

    python tools/bsa_get.py "<Data>/Skyrim - Meshes0.bsa" "meshes\\actors\\horse\\character assets\\skeleton.nif" <out file>

Prints "extracted <bytes>" or "not found" (exit code 1). The barding (DHR-42) reads the game's horse skeleton this way
for its bones' rest positions; the file is written to the build folder only and never goes in the zip.
"""

import struct
import sys

import lz4.frame


def main():
    archive, want, out = sys.argv[1], sys.argv[2].lower(), sys.argv[3]
    with open(archive, "rb") as f:
        _, _, offset, flags, folders, files, _, names_length, _ = struct.unpack("<4sIIIIIIII", f.read(36))
        f.seek(offset)
        records = [struct.unpack("<QIIQ", f.read(24)) for _ in range(folders)]
        entries = []
        for _, count, _, _ in records:
            length = f.read(1)[0]
            folder = f.read(length)[:-1].decode("cp1252")
            for _ in range(count):
                _, size, at = struct.unpack("<QII", f.read(16))
                entries.append((folder, size, at))
        names = f.read(names_length).split(b"\0")
        for (folder, size, at), name in zip(entries, names):
            if (folder + "\\" + name.decode("cp1252")).lower() != want:
                continue
            compressed = bool(flags & 4) != bool(size & 0x40000000)
            size &= 0x3FFFFFFF
            f.seek(at)
            data = f.read(size)
            if flags & 0x100:  # the file's own name comes first
                data = data[1 + data[0]:]
            if compressed:
                data = lz4.frame.decompress(data[4:])
            with open(out, "wb") as o:
                o.write(data)
            print("extracted", len(data))
            return 0
    print("not found")
    return 1


if __name__ == "__main__":
    sys.exit(main())
