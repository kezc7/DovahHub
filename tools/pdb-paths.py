"""No folder on the build machine may be named in a released DLL or PDB (DHUB-142).

    python tools/pdb-paths.py [--neutral <drive>]... <zip>...

The compiler records the source files it read (the log macros' file names are in the DLL itself) and the linker records
every object, library and its own folder in the PDB. release.ps1 builds through two virtual drives made for the build
(one for the repository, one for xmake's package folder), and the compiler's path map writes the sources as
\\src\\DovahHub\\... and the packages as \\pkgs\\..., so neither names a real folder. This reads every DLL and PDB in each
zip, as plain text and as UTF-16, and lists the root of every drive-letter path it finds. It fails on any root that is
not one of these:
  - Visual Studio's and the Windows SDK's install folders (the toolchain's own libraries and headers),
  - Microsoft's build folders inside its prebuilt libraries (D:\\a\\_work, d:\\os\\obj),
  - a drive named with --neutral: the release's virtual drives, which hold only the repository's and the package
    folder's own layout.
A drive letter followed by a single path character is binary data, not a path, and isn't counted.
Exit codes: 0 no other path, 1 another path, 2 a zip couldn't be read or the arguments are wrong.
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
            parts = re.split(r'[\\/]+', text)
            found['\\'.join(parts[:3])] += 1
    return found


def allowed(root, neutral):
    """A root is the drive and the first two folders, so the allowed ones match it exactly. The PDB keeps a long command
    line in pieces, so a piece can end inside an allowed root ("C:\\Program Files"): that is the start of the same one."""
    lower = root.lower()
    if lower[:1] in neutral or lower in ALLOWED:
        return True
    return len(lower.split('\\')) < 3 and any(a.startswith(lower) for a in ALLOWED)


def main(argv):
    neutral, zips = set(), []
    args = iter(argv)
    for arg in args:
        if arg == '--neutral':
            drive = next(args, '').rstrip(':\\').lower()
            if len(drive) != 1 or not drive.isalpha():
                print('--neutral takes a drive letter')
                return 2
            neutral.add(drive)
        else:
            zips.append(arg)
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
                        ok = allowed(root, neutral)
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
