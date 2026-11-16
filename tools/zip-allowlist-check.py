"""Only the mod's own files ship (TEAM-RULES). Reads every entry name in a finished zip and fails, naming each
one, if any matches no line of the allowlist.

    python tools/zip-allowlist-check.py <allowlist> <zip>

The allowlist has one pattern a line ('#' starts a comment): '/' between folders, '*' for any characters within one
name, nothing else special. A folder entry passes when some allowed file could sit in it.
Exit codes: 0 every entry allowed, 1 an entry isn't, 2 the allowlist or zip can't be read, or the allowlist is empty.
"""
import re
import sys
import zipfile


def patterns(path):
    out = []
    with open(path, encoding='utf-8') as file:
        for line in file:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            out.append((line, re.compile('^' + '[^/]*'.join(re.escape(part) for part in line.split('*')) + '$')))
    return out


def allowed(name, rules):
    if name.endswith('/'):
        # A folder entry: allowed when an allowed pattern starts with it.
        return any(pattern.startswith(name) for pattern, _ in rules)
    return any(regex.match(name) for _, regex in rules)


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip())
        return 2
    try:
        rules = patterns(argv[1])
        if not rules:
            print(f'allowlist: {argv[1]} has no patterns')
            return 2
        names = [info.orig_filename for info in zipfile.ZipFile(argv[2]).infolist()]
    except (OSError, zipfile.BadZipFile) as error:
        print(f'allowlist: {error}')
        return 2
    stray = [name for name in names if '\\' in name or not allowed(name, rules)]
    for name in stray:
        print(f'allowlist: {name} is not one of the mod\'s own files')
    print(f'allowlist: {len(names) - len(stray)} of {len(names)} entries allowed in {argv[2]}')
    return 1 if stray else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
