# Builds the release DLL from clean, packages it and zips it as dist\DovahHub-v<version>.zip, then checks that the
# packaged DLL's FileVersion and ProductVersion are the version in xmake.lua, that no zip entry names a user
# folder or the user who built it, and that the DLL and its PDB name no folder on the machine that built them.
# -RepackOnly zips the existing dist\DovahHub-v<version> folder again without building, so the DLL stays the same.
param([switch]$RepackOnly)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
# TEAM-RULES: nothing here deletes a git worktree (output\ holds live ones); every recursive delete asks first.
. (Join-Path $PSScriptRoot 'worktree-guard.ps1')

# TEAM-RULES (from DovahCamp's tools\build-release.ps1, DCAMP-12): the DLL records the paths the compiler read, and
# xmake keeps its packages (spdlog and the rest) in its global folder, which is under the user's own folder unless it
# is told otherwise. So the build uses a global folder outside it, DovahHub's own: "xmake-global\DovahHub" at the top
# of this drive, whatever XMAKE_GLOBALDIR says. A folder shared between the suite's mods deadlocked configures when
# several built at once, and held packages another Visual Studio had built (TEAM-RULES, 16 Nov). The first build
# with a new folder fetches the packages again, at the versions xmake-requires.lock pins, and builds them with
# Visual Studio 2022.
$globalDir = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetPathRoot($root)) 'xmake-global\DovahHub'))
$userHome = [IO.Path]::GetFullPath($env:USERPROFILE).TrimEnd('\') + '\'
if (($globalDir.TrimEnd('\') + '\').StartsWith($userHome, [StringComparison]::OrdinalIgnoreCase) -or $root.StartsWith($userHome, [StringComparison]::OrdinalIgnoreCase)) {
    throw "The build must not run from, or keep xmake's packages in, the user's own folder: its path would end up in the DLL"
}
New-Item -ItemType Directory -Force -Path $globalDir, (Join-Path $globalDir 'packages'), (Join-Path $globalDir 'cache'), (Join-Path $globalDir 'tmp') | Out-Null

# DHUB-142 (TEAM-RULES): the DLL and its PDB name no folder on this machine. The compiler records every source and
# header it read (the log macros' file names are in the DLL itself), and the linker records its own folder, its command
# line and every object and library by full path, so the release builds through two drives made for it: $repoDrive is
# the repository and $pkgDrive is xmake's global folder. MSVC's linker has no option that rewrites the paths it records
# (its /PATHMAP renames its working folder and nothing else), so they read $repoDrive\build\... and
# $pkgDrive\packages\..., the repository's and the package folder's own layout. The compiler's path map
# (/experimental:deterministic /pathmap) then writes the sources as \src\DovahHub\... and the packages' headers as
# \pkgs\...; only the source folders are mapped, because cl opens its /Fd and /Fp files under the mapped name, and the
# build folder's would not exist. /PDBALTPATH:%_PDB% has the DLL name its debug file without a folder. The letters
# are fixed, so the paths are the same in every release: a letter already in use for anything else stops the release.
$repoDrive = 'W:'
$pkgDrive = 'V:'
$mounted = @()
function Get-SubstTarget([string]$Drive) {
    foreach ($line in @(subst)) {
        if ($line -match '^([A-Z]):\\: => (.+)$' -and "$($Matches[1]):" -eq $Drive.ToUpperInvariant()) {
            return $Matches[2]
        }
    }
    return $null
}
function Mount-BuildDrive([string]$Drive, [string]$Target) {
    $current = Get-SubstTarget $Drive
    if ($current) {
        if ($current.TrimEnd('\') -ne $Target.TrimEnd('\')) {
            throw "$Drive is already a drive for $current; the release needs it for $Target (subst $Drive /d frees it)"
        }
        return $false
    }
    if (Test-Path -LiteralPath "$Drive\") {
        throw "$Drive is in use; the release builds through it (DHUB-142)"
    }
    subst $Drive $Target
    if ($LASTEXITCODE -ne 0) {
        throw "subst $Drive $Target failed ($LASTEXITCODE)"
    }
    return $true
}
$buildRoot = "$repoDrive\"
$neutralFlags = @{
    cx = "/experimental:deterministic /pathmap:$repoDrive\src=\src\DovahHub\src /pathmap:$repoDrive\lib=\src\DovahHub\lib /pathmap:$repoDrive\build\.gens=\src\DovahHub\build\.gens /pathmap:$pkgDrive\packages=\pkgs"
    sh = "/PDBALTPATH:%_PDB% /EXPERIMENTAL:DETERMINISTIC /PATHMAP:$repoDrive\=\src\DovahHub\"
}

# xmake keeps installed packages and their cache apart from its global folder (under the user's local app data by
# default), and the compiler and linker write temporary files whose paths are recorded too. All of them go there, by
# way of $pkgDrive.
$env:XMAKE_GLOBALDIR = $globalDir
$env:XMAKE_PKG_INSTALLDIR = "$pkgDrive\packages"
$env:XMAKE_PKG_CACHEDIR = "$pkgDrive\cache"
$buildTemp = "$pkgDrive\tmp"
$env:XMAKE_TMPDIR = $buildTemp
$env:TMP = $buildTemp
$env:TEMP = $buildTemp
# TEAM-RULES: with NoDefaultCurrentDirectoryInExePath set, DirectXTK's package build can't find its own
# CompileShaders.cmd, and installing the packages fails (directxtk, and spdlog with it) with an empty log.
Remove-Item Env:NoDefaultCurrentDirectoryInExePath -ErrorAction SilentlyContinue
"xmake global, package and temporary folders: $globalDir"

# Every entry named with '/', as the zip format requires, whichever PowerShell runs this: Windows PowerShell 5.1's
# Compress-Archive writes '\', and some installers then extract flat files with backslashes in their names.
function Write-ReleaseZip([string]$Folder, [string]$Zip) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path -LiteralPath $Zip) {
        Remove-Item -LiteralPath $Zip -Force
    }
    $base = [IO.Path]::GetFullPath($Folder).TrimEnd('\') + '\'
    $files = @(Get-ChildItem -LiteralPath $Folder -Recurse -File | Sort-Object FullName)
    $archive = [IO.Compression.ZipFile]::Open($Zip, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($file in $files) {
            $name = $file.FullName.Substring($base.Length).Replace('\', '/')
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $name, [IO.Compression.CompressionLevel]::Optimal)
        }
    }
    finally {
        $archive.Dispose()
    }
    # Read the names back as stored.
    $read = [IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        $bad = @($read.Entries | Where-Object { $_.FullName.Contains('\') })
        if ($bad.Count -gt 0) {
            throw "zip entry names with a backslash: $(($bad | Select-Object -First 3 | ForEach-Object FullName) -join ', ')"
        }
        if ($read.Entries.Count -ne $files.Count) {
            throw "the zip has $($read.Entries.Count) entries for $($files.Count) files"
        }
        "Zip: $($read.Entries.Count) entries, every name with '/'"
    }
    finally {
        $read.Dispose()
    }
}

Push-Location $root
try {
    if (Mount-BuildDrive $repoDrive $root) { $mounted += $repoDrive }
    if (Mount-BuildDrive $pkgDrive $globalDir) { $mounted += $pkgDrive }
    "Build drives: $repoDrive = the repository, $pkgDrive = $globalDir"
    $version = [regex]::Match((Get-Content -Raw 'xmake.lua'), "set_version\('([^']+)'\)").Groups[1].Value
    if (!$version) {
        throw 'No set_version in xmake.lua'
    }
    $numbers = [regex]::Match($version, '^(\d+)\.(\d+)\.(\d+)').Groups
    $expected = '{0}.{1}.{2}.0' -f $numbers[1].Value, $numbers[2].Value, $numbers[3].Value

    $stage = Join-Path $root "dist\DovahHub-v$version"
    if ($RepackOnly) {
        if (!(Test-Path -LiteralPath (Join-Path $stage 'SKSE\Plugins\DovahHub.dll'))) {
            throw "-RepackOnly: $stage has no packaged DovahHub.dll"
        }
    }
    else {
        # AE only. Configured here, so the packages come from the folders above, then built from clean: nothing
        # compiled before with another environment is linked in. TEAM-RULES: Visual Studio 2022 (MSVC 14.4x), never
        # whatever is newest: VS 2026 sits beside it, and its 14.5x DLLs need a newer Visual C++ runtime than many
        # players have. (--vs alone, as DovahStable: adding --toolchain=msvc changes every package's build hash, and
        # directxtk's rebuild then fails in its shader step on this PC. The linker check below holds the line.)
        # TEAM-RULES: the release builds against the package recipes xmake-requires.lock pins. It must be committed
        # as it is before the configure, and the configure (which installs packages) must not rewrite it: a recipe
        # re-pin is committed on purpose with its reason, never taken silently.
        git -C $root diff --quiet -- xmake-requires.lock
        if ($LASTEXITCODE -ne 0) {
            throw "xmake-requires.lock has uncommitted changes: review them (git diff xmake-requires.lock) and commit or restore them before releasing"
        }
        # DHUB-142: xmake runs from $repoDrive, so the compiler and the linker work there.
        Push-Location $buildRoot
        xmake f -P $buildRoot -y -p windows -a x64 -m release --vs=2022 --skyrim_ae=y --skyrim_se=n --skyrim_vr=n "--cxflags=$($neutralFlags.cx)" "--shflags=$($neutralFlags.sh)"
        $configured = $LASTEXITCODE
        Pop-Location
        if ($configured -ne 0) {
            throw "xmake configuration failed ($configured)"
        }
        git -C $root diff --quiet -- xmake-requires.lock
        if ($LASTEXITCODE -ne 0) {
            throw "xmake-requires.lock changed during the configure: review the change (git diff xmake-requires.lock) and commit or restore it before releasing"
        }
        Assert-NoWorktree -Path (Join-Path $root 'build') -Repo $root
        Push-Location $buildRoot
        xmake clean -P $buildRoot
        $cleaned = $LASTEXITCODE
        Pop-Location
        if ($cleaned -ne 0) {
            throw "xmake clean failed ($cleaned)"
        }
        # xmake writes the version resource only when the generated .rc is missing, so an old one keeps an
        # old FileVersion through rebuilds.
        Get-ChildItem -Path 'build\.gens' -Recurse -Filter 'commonlib-plugin.rc' -ErrorAction SilentlyContinue | Remove-Item -Force
        Push-Location $buildRoot
        xmake build -P $buildRoot -y -j 6
        $built = $LASTEXITCODE
        Pop-Location
        if ($built -ne 0) {
            throw "xmake build failed ($built)"
        }
        git -C $root diff --quiet -- xmake-requires.lock
        if ($LASTEXITCODE -ne 0) {
            throw "xmake-requires.lock changed during the build: review the change (git diff xmake-requires.lock) and commit or restore it before releasing"
        }

        # The build runs it too; run it again here so a release never ships past a failed pump check.
        Push-Location $buildRoot
        xmake run -P $buildRoot dhub-pump-tests
        $pumped = $LASTEXITCODE
        Pop-Location
        if ($pumped -ne 0) {
            throw "the game-thread pump's queue test failed ($pumped)"
        }

        # DHUB-136 (TEAM-RULES): the release runs every test file in the repository. The native tests (tests\*.cpp) ran
        # with the build above; here every source test (tests\*.cjs) and every browser check (tests\*-browser-check.js, in
        # headless Edge through module-host-browser-check.js, which is a check itself), one at a time. The first failure
        # stops the release, named.
        $nativeTests = @(Get-ChildItem -LiteralPath (Join-Path $root 'tests') -Filter '*.cpp' -File)
        $sourceTests = @(Get-ChildItem -LiteralPath (Join-Path $root 'tests') -Filter '*.cjs' -File | Sort-Object Name)
        foreach ($test in $sourceTests) {
            $output = & node $test.FullName 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | ForEach-Object { "$_" }
                throw "source test $($test.Name) failed ($LASTEXITCODE)"
            }
        }
        "Source tests: $($sourceTests.Count) of $($sourceTests.Count) passed"
        $browserChecks = @(Get-ChildItem -LiteralPath (Join-Path $root 'tests') -Filter '*-browser-check.js' -File | Sort-Object Name)
        foreach ($check in $browserChecks) {
            # Built up, never returned from an if: PowerShell unrolls a one-item array to a string, and splatting a string
            # passes its characters one by one.
            $arguments = @('tests/module-host-browser-check.js')
            if ($check.Name -ne 'module-host-browser-check.js') { $arguments += @('--check', ('tests/' + $check.Name)) }
            $output = & node @arguments 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | Where-Object { "$_" -notmatch '^ok ' } | ForEach-Object { "$_" }
                throw "browser check $($check.Name) failed ($LASTEXITCODE)"
            }
            $output | Where-Object { "$_" -match '^PASS ' } | ForEach-Object { "$_" }
        }
        "Browser checks: $($browserChecks.Count) of $($browserChecks.Count) passed"
        "Tests: $($nativeTests.Count + $sourceTests.Count + $browserChecks.Count) test files, all run (native $($nativeTests.Count), source $($sourceTests.Count), browser $($browserChecks.Count))"

        # DHUB-125: DovahHub.esp from its YAML, checked to round-trip, ESL-flagged and with a 1.70 header.
        & (Join-Path $PSScriptRoot 'esp.ps1') check
        if (Test-Path -LiteralPath $stage) {
            Assert-NoWorktree -Path $stage -Repo $root
            Remove-Item -LiteralPath $stage -Recurse -Force
        }
        & (Join-Path $PSScriptRoot 'package.ps1') -OutputRoot $stage
    }
    # TEAM-RULES: linked by Visual Studio 2022's toolset (MSVC 14.40 to 14.49): the DLL's own header says which linker
    # made it (the optional header's MajorLinkerVersion and MinorLinkerVersion).
    $dllBytes = [IO.File]::ReadAllBytes((Join-Path $stage 'SKSE\Plugins\DovahHub.dll'))
    $peHeader = [BitConverter]::ToInt32($dllBytes, 0x3C)
    $linkerMajor = $dllBytes[$peHeader + 26]
    $linkerMinor = $dllBytes[$peHeader + 27]
    if ($linkerMajor -ne 14 -or $linkerMinor -lt 40 -or $linkerMinor -gt 49) {
        throw "DovahHub.dll was linked by MSVC $linkerMajor.$linkerMinor, not Visual Studio 2022's 14.4x"
    }
    "DovahHub.dll linker version: $linkerMajor.$linkerMinor"
    # TEAM-RULES: every object in it too. A package built by a newer Visual Studio leaves its objects in a DLL that
    # Visual Studio 2022 links; the Rich header lists each tool's build number (VS 2026 is 357xx and up). The tool is
    # DovahCamp's (tools/SOURCE); a missing header fails as well.
    python -I tools/rich-header.py (Join-Path $stage 'SKSE\Plugins\DovahHub.dll') --below 35700
    if ($LASTEXITCODE -ne 0) {
        throw "DovahHub.dll holds an object from a compiler newer than Visual Studio 2022's, or its Rich header couldn't be read ($LASTEXITCODE)"
    }
    # DHUB-131: the debug file ships, and it must be this DLL's: the GUID and age the DLL names are the PDB's own.
    # (The user scan below reads it like every other entry.)
    python -I tools/pdb-match.py (Join-Path $stage 'SKSE\Plugins\DovahHub.dll') (Join-Path $stage 'SKSE\Plugins\DovahHub.pdb')
    if ($LASTEXITCODE -ne 0) {
        throw "DovahHub.pdb is missing, unreadable, or not the debug file of the DovahHub.dll being released ($LASTEXITCODE)"
    }
    # DHUB-142: and it still works as one: Windows' own symbol engine finds it beside the DLL by file name, takes it as
    # an exact match, and turns an address inside SKSEPlugin_Load back into its name and its \src\DovahHub\ source line.
    python -I tools/pdb-symbols.py (Join-Path $stage 'SKSE\Plugins\DovahHub.dll')
    if ($LASTEXITCODE -ne 0) {
        throw "DovahHub.pdb doesn't load beside DovahHub.dll as its debug file, or names no function or neutral source ($LASTEXITCODE)"
    }

    $zip = "$stage.zip"
    Write-ReleaseZip $stage $zip
    # DHUB-126 (TEAM-RULES): only the mod's own files ship. Every entry of the finished zip is checked against the
    # committed allowlist; any other entry stops the release, named, and the zip is deleted.
    python -I tools/zip-allowlist-check.py tools/zip-allowlist.txt $zip
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "$zip holds an entry outside tools/zip-allowlist.txt, or the check couldn't run ($LASTEXITCODE); the zip was deleted"
    }

    # TEAM-RULES: no .pex may carry the compiling PC's user or machine name (DovahFollowerControl's tools, tools/SOURCE).
    # DovahHub ships no Papyrus scripts, so its zip must hold none.
    python tools/test-pex-header.py
    if ($LASTEXITCODE -ne 0) {
        throw "the .pex header tool's own tests failed ($LASTEXITCODE)"
    }
    python tools/pex-header.py check --allow-none $zip
    if ($LASTEXITCODE -ne 0) {
        throw "the .pex header check failed on $zip ($LASTEXITCODE)"
    }
    # TEAM-RULES: no entry, binaries included, may hold a user-folder path or the name of whoever ran this build.
    # The tool (DovahCamp's, tools/SOURCE) reads the name from the environment and never writes it down.
    python -I tools/zip-user-scan.py $zip
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "an entry in $zip names the build's user or a user folder, or the scan couldn't run ($LASTEXITCODE); the zip was deleted"
    }
    # DHUB-142 (TEAM-RULES): no folder on this machine in the DLL or the PDB: every drive-letter path in them is the
    # toolchain's, Microsoft's own build folders in its libraries, or on the two build drives.
    python -I tools/pdb-paths.py --neutral $repoDrive --neutral $pkgDrive $zip
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "DovahHub.dll or DovahHub.pdb in $zip names a folder on this machine, or the scan couldn't run ($LASTEXITCODE); the zip was deleted"
    }

    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $stage 'SKSE\Plugins\DovahHub.dll'))
    $file = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    $product = '{0}.{1}.{2}.{3}' -f $info.ProductMajorPart, $info.ProductMinorPart, $info.ProductBuildPart, $info.ProductPrivatePart
    "DovahHub.dll FileVersion $file ('$($info.FileVersion)'), ProductVersion $product ('$($info.ProductVersion)')"
    if ($file -ne $expected -or $product -ne $expected) {
        throw "DovahHub.dll version is not $expected"
    }
    # DHUB-132: the FileVersion text too, numbers only.
    if ($info.FileVersion -ne $expected) {
        throw "DovahHub.dll's FileVersion text is '$($info.FileVersion)', not $expected"
    }
    "Release: $zip"
}
finally {
    Pop-Location
    # Only the drives this run made.
    foreach ($drive in $mounted) {
        subst $drive /d
    }
}
