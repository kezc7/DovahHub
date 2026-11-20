"""A crash log names functions only if the debug file loads with the DLL (DHUB-142).

    python tools/pdb-symbols.py <dll> [<function>...]

Loads the DLL's symbols with Windows' own dbghelp, the way a crash logger does: the DLL names its PDB by file name only
(/PDBALTPATH:%_PDB%), so the PDB is looked for beside it, and only an exact match (GUID and age) is accepted. Then
checks that it loaded as a full PDB, that it holds function names, that each named function (SKSEPlugin_Load by
default) resolves by name and back from its address, and that its line information names the source by its neutral
path (\\src\\DovahHub\\...). Prints what it found.
Exit codes: 0 all of that holds, 1 something doesn't, 2 dbghelp or the DLL couldn't be loaded.
"""
import ctypes
import os
import sys
from ctypes import wintypes

SYMOPT_UNDNAME = 0x2
SYMOPT_LOAD_LINES = 0x10
SYMOPT_FAIL_CRITICAL_ERRORS = 0x200
SYMOPT_EXACT_SYMBOLS = 0x400
SYM_PDB = 3
MAX_NAME = 2000
BASE = 0x180000000


class ModuleInfo(ctypes.Structure):  # IMAGEHLP_MODULEW64
    _fields_ = [('SizeOfStruct', wintypes.DWORD), ('BaseOfImage', ctypes.c_uint64), ('ImageSize', wintypes.DWORD),
                ('TimeDateStamp', wintypes.DWORD), ('CheckSum', wintypes.DWORD), ('NumSyms', wintypes.DWORD),
                ('SymType', ctypes.c_int), ('ModuleName', wintypes.WCHAR * 32), ('ImageName', wintypes.WCHAR * 256),
                ('LoadedImageName', wintypes.WCHAR * 256), ('LoadedPdbName', wintypes.WCHAR * 256),
                ('CVSig', wintypes.DWORD), ('CVData', wintypes.WCHAR * 780), ('PdbSig', wintypes.DWORD),
                ('PdbSig70', ctypes.c_byte * 16), ('PdbAge', wintypes.DWORD), ('PdbUnmatched', wintypes.BOOL),
                ('DbgUnmatched', wintypes.BOOL), ('LineNumbers', wintypes.BOOL), ('GlobalSymbols', wintypes.BOOL),
                ('TypeInfo', wintypes.BOOL), ('SourceIndexed', wintypes.BOOL), ('Publics', wintypes.BOOL),
                ('MachineType', wintypes.DWORD), ('Reserved', wintypes.DWORD)]


class SymbolInfo(ctypes.Structure):  # SYMBOL_INFOW, with room for the name
    _fields_ = [('SizeOfStruct', wintypes.ULONG), ('TypeIndex', wintypes.ULONG), ('Reserved', ctypes.c_uint64 * 2),
                ('Index', wintypes.ULONG), ('Size', wintypes.ULONG), ('ModBase', ctypes.c_uint64),
                ('Flags', wintypes.ULONG), ('Value', ctypes.c_uint64), ('Address', ctypes.c_uint64),
                ('Register', wintypes.ULONG), ('Scope', wintypes.ULONG), ('Tag', wintypes.ULONG),
                ('NameLen', wintypes.ULONG), ('MaxNameLen', wintypes.ULONG), ('Name', wintypes.WCHAR * MAX_NAME)]


class Line(ctypes.Structure):  # IMAGEHLP_LINEW64
    _fields_ = [('SizeOfStruct', wintypes.DWORD), ('Key', ctypes.c_void_p), ('LineNumber', wintypes.DWORD),
                ('FileName', wintypes.LPWSTR), ('Address', ctypes.c_uint64)]


def symbol():
    info = SymbolInfo()
    # dbghelp wants the size of SYMBOL_INFOW itself (one name character, padded to 8 bytes: 88), not of this buffer.
    info.SizeOfStruct = (SymbolInfo.Name.offset + ctypes.sizeof(wintypes.WCHAR) + 7) // 8 * 8
    info.MaxNameLen = MAX_NAME
    return info


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    dll = os.path.abspath(argv[0])
    functions = argv[1:] or ['SKSEPlugin_Load']
    try:
        help = ctypes.WinDLL(os.path.join(os.environ['SystemRoot'], 'System32', 'dbghelp.dll'))
    except OSError as error:
        print('dbghelp could not be loaded:', error)
        return 2
    help.SymLoadModuleExW.restype = ctypes.c_uint64
    help.SymLoadModuleExW.argtypes = [wintypes.HANDLE, wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPCWSTR,
                                      ctypes.c_uint64, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]
    help.SymFromAddrW.argtypes = [wintypes.HANDLE, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64), ctypes.c_void_p]
    help.SymGetLineFromAddrW64.argtypes = [wintypes.HANDLE, ctypes.c_uint64, ctypes.POINTER(wintypes.DWORD),
                                           ctypes.c_void_p]
    help.SymGetModuleInfoW64.argtypes = [wintypes.HANDLE, ctypes.c_uint64, ctypes.c_void_p]
    process = wintypes.HANDLE(0x5DC7)  # any value: no process is read
    help.SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_EXACT_SYMBOLS)
    if not help.SymInitializeW(process, os.path.dirname(dll), False):
        print('SymInitialize failed:', ctypes.GetLastError())
        return 2
    failures = []
    try:
        base = help.SymLoadModuleExW(process, None, dll, None, BASE, 0, None, 0)
        if not base:
            print('the DLL could not be loaded:', ctypes.GetLastError())
            return 2
        module = ModuleInfo()
        module.SizeOfStruct = ctypes.sizeof(ModuleInfo)
        if not help.SymGetModuleInfoW64(process, base, ctypes.byref(module)):
            print('no module information:', ctypes.GetLastError())
            return 2
        print('debug file named by the DLL:', module.CVData)
        print('loaded:', module.LoadedPdbName or '(none)', '| full PDB' if module.SymType == SYM_PDB else
              '| symbol type %d, not a PDB' % module.SymType, '| matched' if not module.PdbUnmatched else '| UNMATCHED')
        if module.SymType != SYM_PDB or module.PdbUnmatched:
            failures.append('the PDB beside the DLL did not load as its exact match')
        if os.path.basename(module.CVData).lower() != module.CVData.lower():
            failures.append('the DLL names its PDB with a folder: ' + module.CVData)
        if not (module.GlobalSymbols and module.LineNumbers):
            failures.append('the PDB has no function names or no line numbers')
        for name in functions:
            info = symbol()
            if not help.SymFromNameW(process, name, ctypes.byref(info)):
                failures.append(name + ' does not resolve by name')
                continue
            address = info.Address
            back, offset = symbol(), ctypes.c_uint64()
            # A crash log has an address inside a function, not its start.
            inside = address + 1
            if not help.SymFromAddrW(process, inside, ctypes.byref(offset), ctypes.byref(back)):
                failures.append(name + ' does not resolve from its address')
                continue
            line, column = Line(), wintypes.DWORD()
            line.SizeOfStruct = ctypes.sizeof(Line)
            where = '(no line)'
            if help.SymGetLineFromAddrW64(process, inside, ctypes.byref(column), ctypes.byref(line)):
                where = '%s:%d' % (line.FileName, line.LineNumber)
                if not line.FileName.lower().startswith('\\src\\dovahhub\\'):
                    failures.append(name + "'s source is not named by its neutral path: " + line.FileName)
            else:
                failures.append(name + ' has no line information')
            print('  %s: RVA 0x%x -> %s+0x%x, %s' % (name, address - base, back.Name, offset.value, where))
    finally:
        help.SymCleanup(process)
    for failure in failures:
        print('FAIL:', failure)
    print('symbols:', 'PASS' if not failures else 'FAIL')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
