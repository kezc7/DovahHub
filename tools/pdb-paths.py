"""No folder on the build machine may be named in a released DLL or PDB (DHUB-142).

    python tools/pdb-paths.py <zip>...

The compiler records the source files it read (the log macros' file names are in the DLL itself) and the linker records
every object, library and its own folder in the PDB. release.ps1 builds through a drive made for the build, in the
suite's layout: <drive>:\\src\\DovahHub is the repository and <drive>:\\pkgs is xmake's folder, and the compiler's path
map writes the sources as \\src\\DovahHub\\... and the packages as \\pkgs\\packages\\..., so nothing names a real folder.
This reads every DLL and PDB in each zip, as plain text and as UTF-16, and lists the root of every drive-letter path it
finds (the drive and two folders). It fails on any root that is not one of these:
  - Visual Studio's and the Windows SDK's install folders (the toolchain's own libraries and headers),
  - Microsoft's build folders inside its prebuilt libraries (D:\\a\\_work, d:\\os\\obj),
  - the build drive's layout, on whichever letter the build had: <drive>:\\src\\DovahHub and <drive>:\\pkgs.
A drive letter followed by a single path character is binary data, not a path, and isn't counted.
Exit codes: 0 no other path, 1 another path, 2 a zip couldn't be read or no zip was given.
"""
import collections
import re
import sys
import zipfile

ALLOWED = [
    r'c:\program files (x86)\microsoft visual studio',
    r'c:\program files (x86)\windows kits',
    r'c:\program files\microsoft visual studio',
    r'd:\a\_work',
    r'd:\os\obj',
]
# The build drive's layout, after its letter.
LAYOUT = [r'\src\dovahhub', r'\pkgs']
# A path: a drive letter not inside a word, a slash, then at least two path characters.
PATH = re.compile(rb'(?<![A-Za-z0-9])[A-Za-z]:[\\/][\x20-\x7e]{2,160}')
PATH16 = re.compile(rb'(?<![A-Za-z0-9]\x00)[A-Za-z]\x00:\x00[\\/]\x00(?:[\x20-\x7e]\x00){2,160}')
FIRST = re.compile(r'^[A-Za-z0-9_.$() -][A-Za-z0-9_.$() \\/-]')


def roots(data):
    found = collections.Counter()
    for pattern, encoding in ((PATH, 'ascii'), (PATH16, 'utf-16-le')):
        for match in pattern.finditer(data):
            text = match.group().decode(encoding, 'replace')
            if not FIRST.match(text[3:]):
                continue
            # DHUB-214: two or three printable bytes after "X:/", cut off by a byte that isn't ASCII, sit inside binary
            # data (0.99.37's PDB has "g:/3P" in a type record's hash, followed by 0xA1): no string ends that way.
            end = match.end()
            if encoding == 'ascii' and len(text) <= 6 and end < len(data) and data[end] >= 0x80:
                continue
            # On a command line a path ends at a quote, or at the '=' of an option like /PATHMAP:<from>=<to>.
            text = re.split(r'["=;]', text, maxsplit=1)[0]
            parts = [part for part in re.split(r'[\\/]+', text) if part]
            found['\\'.join(parts[:3])] += 1
    return found


def allowed(root):
    """A root is the drive and the first two folders, so the allowed ones match it exactly. The PDB keeps a long command
    line in pieces, so a piece can end inside an allowed root ("C:\\Program Files"): that is the start of the same one."""
    lower = root.lower()
    rest = lower[2:]
    if lower in ALLOWED or any(rest == layout or rest.startswith(layout + '\\') for layout in LAYOUT):
        return True
    if len(lower.split('\\')) < 3:
        return any(a.startswith(lower) for a in ALLOWED) or any(layout.startswith(rest) for layout in LAYOUT)
    return False


def main(zips):
    if not zips:
        print(__doc__)
        return 2
    bad = 0
    for path in zips:
        print('==', path)
        try:
            with zipfile.ZipFile(path) as archive:
                for name in archive.namelist():
                    if not name.lower().endswith(('.dll', '.pdb')):
                        continue
                    found = roots(archive.read(name))
                    print('  ', name, sum(found.values()), 'path strings')
                    for root, count in sorted(found.items(), key=lambda kv: -kv[1]):
                        ok = allowed(root)
                        print('     ', count, root, '' if ok else '<- not allowed')
                        if not ok:
                            bad += count
        except (OSError, zipfile.BadZipFile) as error:
            print('could not read', path, error)
            return 2
    print('paths outside the allowed roots:', bad, '(PASS)' if bad == 0 else '(FAIL)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
