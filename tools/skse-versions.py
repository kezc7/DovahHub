"""Which game versions a built SKSE plugin tells SKSE it runs on. SKSE 2.x reads the plugin's exported
SKSEPlugin_Version block (CommonLib's SKSE::PluginVersionData, 0x350 bytes) before it loads the DLL: with no
version-independence bits it loads the plugin only on a runtime in compatibleVersions. This reads that block out
of the DLL itself, so the release checks what SKSE will see, not the source that should have made it.

    python tools/skse-versions.py <dll> --expect 1.6.1170 1.7.104

Prints the block. It fails unless compatibleVersions holds exactly the versions named, in that order and nothing
after them, versionIndependence is 0, and versionIndependenceEx claims no "uses no structs" (its only allowed bit
is CommonLib's default, the Address Library format-5 marker, which SKSE reads only for an independent plugin).
Exit codes: 0 fine, 1 the block isn't what was expected, 2 the file can't be read or has no such export (not a pass).
"""
import struct
import sys

EXPORT = b'SKSEPlugin_Version'
SIZE = 0x350
NO_STRUCT_USE = 1 << 0
ADDRESS_LIBRARY_V5 = 1 << 1


def pack(text):
    """'1.7.104' or '1.7.104.0' packed as REL::Version::pack() and SKSE's MAKE_EXE_VERSION do."""
    parts = [int(p) for p in text.split('.')]
    if not 3 <= len(parts) <= 4:
        raise ValueError(text)
    major, minor, patch = parts[:3]
    build = parts[3] if len(parts) == 4 else 0
    if major > 0xFF or minor > 0xFF or patch > 0xFFF or build > 0xF:
        raise ValueError(text)
    return (major << 24) | (minor << 16) | (patch << 4) | build


def unpack(value):
    return f'{value >> 24 & 0xFF}.{value >> 16 & 0xFF}.{value >> 4 & 0xFFF}.{value & 0xF}'


def block(data):
    """The SKSEPlugin_Version export's bytes, or None when the file is no PE32+ DLL with that export."""
    if data[:2] != b'MZ' or len(data) < 0x40:
        return None
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    if data[pe:pe + 4] != b'PE\0\0':
        return None
    sections_count = struct.unpack_from('<H', data, pe + 6)[0]
    optional_size = struct.unpack_from('<H', data, pe + 20)[0]
    optional = pe + 24
    if struct.unpack_from('<H', data, optional)[0] != 0x20B:  # PE32+
        return None
    export_rva, export_size = struct.unpack_from('<II', data, optional + 112)
    sections = []
    for i in range(sections_count):
        at = optional + optional_size + i * 40
        virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from('<IIII', data, at + 8)
        sections.append((virtual_address, max(virtual_size, raw_size), raw_offset, raw_size))

    def offset(rva, length=1):
        for va, size, raw, raw_size in sections:
            if va <= rva and rva + length <= va + size:
                if rva - va + length > raw_size:
                    return None  # uninitialised data: not in the file
                return raw + rva - va
        return None

    if not export_rva or not export_size:
        return None
    directory = offset(export_rva, 40)
    if directory is None:
        return None
    names_count, functions_rva, names_rva, ordinals_rva = struct.unpack_from('<IIII', data, directory + 24)
    names = offset(names_rva, 4 * names_count) if names_count else None
    ordinals = offset(ordinals_rva, 2 * names_count) if names_count else None
    if names is None or ordinals is None:
        return None
    for i in range(names_count):
        name_at = offset(struct.unpack_from('<I', data, names + 4 * i)[0], len(EXPORT) + 1)
        if name_at is None or data[name_at:name_at + len(EXPORT) + 1] != EXPORT + b'\0':
            continue
        ordinal = struct.unpack_from('<H', data, ordinals + 2 * i)[0]
        function = offset(functions_rva + 4 * ordinal, 4)
        if function is None:
            return None
        at = offset(struct.unpack_from('<I', data, function)[0], SIZE)
        return None if at is None else data[at:at + SIZE]
    return None


def check(raw, expected):
    """(lines to print, problems)."""
    data_version, plugin_version = struct.unpack_from('<II', raw, 0)
    name = raw[0x8:0x108].split(b'\0', 1)[0].decode('utf-8', 'replace')
    independence_ex, independence = struct.unpack_from('<II', raw, 0x304)
    versions = list(struct.unpack_from('<16I', raw, 0x30C))
    listed = versions[:versions.index(0)] if 0 in versions else versions
    lines = [
        f'plugin: {name} {unpack(plugin_version)} (data version {data_version})',
        f'versionIndependence: {independence:#x}; versionIndependenceEx: {independence_ex:#x}',
        'compatibleVersions: ' + (', '.join(unpack(v) for v in listed) or '(none)'),
    ]
    problems = []
    if data_version != 1:
        problems.append(f'data version {data_version}, not 1')
    if independence:
        problems.append(f'version-independence bits {independence:#x}: SKSE would skip the version list')
    if independence_ex & NO_STRUCT_USE:
        problems.append('claims it uses no game structures')
    if independence_ex & ~(NO_STRUCT_USE | ADDRESS_LIBRARY_V5):
        problems.append(f'unknown versionIndependenceEx bits {independence_ex:#x}')
    if versions != expected + [0] * (16 - len(expected)):
        problems.append('compatibleVersions is ' + (', '.join(unpack(v) for v in versions if v) or 'empty') +
                        ', not ' + ', '.join(unpack(v) for v in expected) + ' with nothing after')
    return lines, problems


def main(argv):
    if len(argv) < 4 or argv[2] != '--expect':
        print('usage: python tools/skse-versions.py <dll> --expect <version> [<version> ...]', file=sys.stderr)
        return 2
    try:
        expected = [pack(v) for v in argv[3:]]
    except ValueError as e:
        print(f'not a game version: {e}', file=sys.stderr)
        return 2
    if len(expected) > 15:
        print('at most 15 versions', file=sys.stderr)
        return 2
    try:
        with open(argv[1], 'rb') as f:
            data = f.read()
    except OSError as e:
        print(f'cannot read {argv[1]}: {e}', file=sys.stderr)
        return 2
    try:
        raw = block(data)
    except struct.error:
        raw = None
    if raw is None or len(raw) != SIZE:
        print(f'{argv[1]}: no readable SKSEPlugin_Version export', file=sys.stderr)
        return 2
    lines, problems = check(raw, expected)
    for line in lines:
        print(line)
    for problem in problems:
        print('FAIL ' + problem)
    if problems:
        return 1
    print('PASS SKSE is told exactly ' + ', '.join(unpack(v) for v in expected) + ', with no independence bits')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
