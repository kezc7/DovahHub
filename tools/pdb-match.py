"""A debug file is only any use with the DLL it was linked with (DHUB-131).

    python tools/pdb-match.py <dll> <pdb>

The DLL's debug directory names its PDB by a GUID and an age (the CodeView "RSDS" record); the PDB carries the same
GUID in its info stream (stream 1) and the same age in its DBI stream (stream 3). The debugger loads a PDB only when
both agree, so the release checks them the same way before anything is zipped.
Exit codes: 0 they match, 1 they don't, 2 a file couldn't be read or isn't a PE or an MSF 7.00 PDB.
"""
import struct
import sys
import uuid

MSF_MAGIC = b'Microsoft C/C++ MSF 7.00\r\n\x1aDS\x00\x00\x00'
DEBUG_DIRECTORY = 6
CODEVIEW = 2


class Unreadable(Exception):
    pass


def dll_codeview(data):
    """(guid bytes, age, pdb path) from a PE file's CodeView debug record."""
    if data[:2] != b'MZ':
        raise Unreadable('not a PE file (no MZ)')
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    if data[pe:pe + 4] != b'PE\x00\x00':
        raise Unreadable('not a PE file (no PE signature)')
    sections, optional_size = struct.unpack_from('<H12xH', data, pe + 6)
    optional = pe + 24
    magic = struct.unpack_from('<H', data, optional)[0]
    if magic == 0x20B:
        count_at, directories = optional + 108, optional + 112
    elif magic == 0x10B:
        count_at, directories = optional + 92, optional + 96
    else:
        raise Unreadable('unknown optional header')
    if struct.unpack_from('<I', data, count_at)[0] <= DEBUG_DIRECTORY:
        raise Unreadable('no debug directory')
    rva, size = struct.unpack_from('<II', data, directories + DEBUG_DIRECTORY * 8)
    if not rva or not size:
        raise Unreadable('no debug directory')
    table = optional + optional_size
    offset = None
    for index in range(sections):
        virtual_size, address, raw_size, raw = struct.unpack_from('<IIII', data, table + index * 40 + 8)
        if address <= rva < address + max(virtual_size, raw_size):
            offset = raw + rva - address
            break
    if offset is None:
        raise Unreadable('the debug directory is in no section')
    for entry in range(size // 28):
        kind, length, _, raw = struct.unpack_from('<12xIIII', data, offset + entry * 28)
        if kind == CODEVIEW and data[raw:raw + 4] == b'RSDS':
            guid = data[raw + 4:raw + 20]
            age = struct.unpack_from('<I', data, raw + 20)[0]
            path = data[raw + 24:raw + length].split(b'\x00', 1)[0].decode('utf-8', 'replace')
            return guid, age, path
    raise Unreadable('no CodeView (RSDS) record')


def pdb_streams(data):
    """The PDB's streams, by number, as bytes."""
    if data[:32] != MSF_MAGIC:
        raise Unreadable('not an MSF 7.00 PDB')
    block, _, blocks, directory_bytes, _, map_block = struct.unpack_from('<IIIIII', data, 32)
    if block not in (512, 1024, 2048, 4096) or blocks * block > len(data):
        raise Unreadable('the PDB is cut short or its header is wrong')

    def read(indices, length):
        out = b''.join(data[i * block:(i + 1) * block] for i in indices)
        return out[:length]

    count = -(-directory_bytes // block)
    directory_blocks = struct.unpack_from('<%dI' % count, data, map_block * block)
    directory = read(directory_blocks, directory_bytes)
    streams = struct.unpack_from('<I', directory, 0)[0]
    sizes = [0 if s == 0xFFFFFFFF else s for s in struct.unpack_from('<%dI' % streams, directory, 4)]
    at = 4 + 4 * streams
    out = []
    for size in sizes:
        n = -(-size // block)
        indices = struct.unpack_from('<%dI' % n, directory, at)
        at += 4 * n
        out.append(read(indices, size))
    return out


def pdb_identity(data):
    """(guid bytes, age) the PDB answers to: the info stream's GUID and the DBI stream's age."""
    streams = pdb_streams(data)
    if len(streams) < 2 or len(streams[1]) < 28:
        raise Unreadable('the PDB has no info stream')
    _, _, info_age = struct.unpack_from('<III', streams[1], 0)
    guid = streams[1][12:28]
    age = info_age
    if len(streams) > 3 and len(streams[3]) >= 12:
        age = struct.unpack_from('<I', streams[3], 8)[0]
    return guid, age


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip())
        return 2
    try:
        with open(argv[1], 'rb') as f:
            dll = f.read()
        with open(argv[2], 'rb') as f:
            pdb = f.read()
        dll_guid, dll_age, path = dll_codeview(dll)
        pdb_guid, pdb_age = pdb_identity(pdb)
    except (OSError, struct.error, Unreadable) as error:
        print(f'pdb match: {error}')
        return 2
    shown = lambda guid, age: '{%s} age %d' % (uuid.UUID(bytes_le=guid), age)
    name = path.replace('/', '\\').rsplit('\\', 1)[-1]
    if dll_guid != pdb_guid or dll_age != pdb_age:
        print(f'pdb match: the DLL wants {name} {shown(dll_guid, dll_age)}, the PDB is {shown(pdb_guid, pdb_age)}')
        return 1
    print(f'pdb match: the DLL and the PDB agree, {name} {shown(dll_guid, dll_age)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
