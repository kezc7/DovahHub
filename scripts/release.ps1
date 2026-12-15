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
# line and every object and library by full path. MSVC's linker has no option that rewrites those (its /PATHMAP renames
# its working folder and nothing else), so the release builds through a drive made for it, in the suite's layout
# (DovahHeraldry's DHR-77, DovahHub Keepsakes' DKS-42): the first free letter is mapped to
# "xmake-global\neutral-roots\DovahHub" beside the package folder, which holds two junctions, src\DovahHub (this
# repository) and pkgs (xmake's global folder). The linker's paths then read <drive>:\src\DovahHub\build\... and
# <drive>:\pkgs\packages\..., whatever the letter. The compiler's path map (/experimental:deterministic /pathmap) writes
# the sources as \src\DovahHub\... and the packages' headers as \pkgs\packages\...; only the source folders are mapped,
# because cl opens its /Fd and /Fp files under the mapped name and the build folder's would not exist.
# /PDBALTPATH:%_PDB% has the DLL name its debug file without a folder. The junctions are made for each run and removed
# after it, the drive too; the targets are never touched.
$neutralHolder = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetPathRoot($root)) 'xmake-global\neutral-roots\DovahHub'))
$buildDrive = $null
$junctions = @()
function Get-FreeDriveLetter {
    $used = @([IO.DriveInfo]::GetDrives() | ForEach-Object { $_.Name.Substring(0, 1).ToUpperInvariant() })
    foreach ($letter in 'W', 'V', 'U', 'T', 'S', 'R', 'O', 'N', 'M', 'I') {
        if ($used -notcontains $letter) { return $letter }
    }
    throw 'No free drive letter for the build (W to I are all in use)'
}
# Another mod's release can take the same letter at the same moment, so a refused letter is tried again with the next.
function New-BuildDrive([string]$Folder) {
    foreach ($attempt in 1..5) {
        $letter = Get-FreeDriveLetter
        subst "${letter}:" $Folder | Out-Host
        if ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath "${letter}:\src\DovahHub\xmake.lua")) { return "${letter}:" }
    }
    throw "Could not make a drive for $Folder"
}
function New-BuildJunction([string]$Link, [string]$Target) {
    $item = Get-Item -LiteralPath $Link -Force -ErrorAction SilentlyContinue
    if ($item) {
        if ($item.LinkType -ne 'Junction' -or "$($item.Target)".TrimEnd('\') -ne $Target.TrimEnd('\')) {
            throw "$Link is in the way of the build drive's link to $Target"
        }
        Remove-BuildJunction $Link
    }
    New-Item -ItemType Junction -Path $Link -Target $Target | Out-Null
}
# Only the link itself goes: a junction is deleted as a link, never followed.
function Remove-BuildJunction([string]$Link) {
    $item = Get-Item -LiteralPath $Link -Force -ErrorAction SilentlyContinue
    if ($item -and $item.LinkType -eq 'Junction') {
        [IO.Directory]::Delete($Link, $false)
    }
}

# TEAM-RULES: with NoDefaultCurrentDirectoryInExePath set, DirectXTK's package build can't find its own
# CompileShaders.cmd, and installing the packages fails (directxtk, and spdlog with it) with an empty log.
Remove-Item Env:NoDefaultCurrentDirectoryInExePath -ErrorAction SilentlyContinue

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
    New-Item -ItemType Directory -Force -Path (Join-Path $neutralHolder 'src') | Out-Null
    foreach ($link in @(@((Join-Path $neutralHolder 'src\DovahHub'), $root), @((Join-Path $neutralHolder 'pkgs'), $globalDir))) {
        New-BuildJunction $link[0] $link[1]
        $junctions += $link[0]
    }
    $buildDrive = New-BuildDrive $neutralHolder
    $buildRoot = "$buildDrive\src\DovahHub"
    # xmake keeps installed packages and their cache apart from its global folder (under the user's local app data by
    # default), and the compiler and linker write temporary files whose paths are recorded too. All of them go to its
    # folder, by way of the drive.
    $env:XMAKE_GLOBALDIR = $globalDir
    $env:XMAKE_PKG_INSTALLDIR = "$buildDrive\pkgs\packages"
    $env:XMAKE_PKG_CACHEDIR = "$buildDrive\pkgs\cache"
    $buildTemp = "$buildDrive\pkgs\tmp"
    $env:XMAKE_TMPDIR = $buildTemp
    $env:TMP = $buildTemp
    $env:TEMP = $buildTemp
    $neutralFlags = @{
        cx = "/experimental:deterministic /pathmap:$buildRoot\src=\src\DovahHub\src /pathmap:$buildRoot\lib=\src\DovahHub\lib /pathmap:$buildRoot\build\.gens=\src\DovahHub\build\.gens /pathmap:$buildDrive\pkgs\packages=\pkgs\packages"
        sh = "/PDBALTPATH:%_PDB% /EXPERIMENTAL:DETERMINISTIC /PATHMAP:$buildRoot=\src\DovahHub"
    }
    "Build drive: $buildDrive = $neutralHolder (src\DovahHub = the repository, pkgs = $globalDir)"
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
        # DHUB-142: xmake runs from the build drive, so the compiler and the linker work there.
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
        # DHUB-213 (merge cut 1): the Damage feature's own source gates, as DovahDamage's release ran them: the game-thread
        # rule and its overlay render path (and the proof the guard catches a planted breach), its ten languages and the
        # fonts that draw them, and the suite theme on its tab.
        foreach ($gate in @('check_threads.py', 'test_render_guard.py', 'check_translations.py', 'check_theme.py')) {
            $output = & python -I -X utf8 (Join-Path $root "tools\damage\$gate") 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | ForEach-Object { "$_" }
                throw "the Damage feature's $gate failed ($LASTEXITCODE)"
            }
            $output | Select-Object -Last 1 | ForEach-Object { "Damage $($gate): $_" }
        }
        # DHUB-214 (merge cut 2): the list of mod menus' own gates, as DovahMenu's release ran them: its ten languages
        # (rebuilt and validated; the bundle and the native fallback must come out unchanged) and the fonts that draw them,
        # its translation coverage, the game-thread rule, DovahHub's theme kit on its page and the AE-only layouts; then
        # its page test in a small DOM (node --test).
        foreach ($gate in @('build-locales.py', 'font_coverage.py', 'locale_coverage.py', 'thread_source.py', 'theme_kit.py', 'layout_source.py')) {
            $output = & python -I -X utf8 (Join-Path $root "tools\menu\$gate") 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | ForEach-Object { "$_" }
                throw "the list of mod menus' $gate failed ($LASTEXITCODE)"
            }
            $output | Select-Object -Last 1 | ForEach-Object { "Mod menus $($gate): $_" }
        }
        git -C $root diff --quiet -- web/menu/locales/catalogs.js src/features/menu/English.h
        if ($LASTEXITCODE -ne 0) {
            throw "web/menu/locales/catalogs.js or src/features/menu/English.h is not what tools\menu\build-locales.py writes: commit the rebuilt files"
        }
        $output = & node --test (Join-Path $root 'tests\menu\page-reload.test.cjs') 2>&1
        if ($LASTEXITCODE -ne 0) {
            $output | ForEach-Object { "$_" }
            throw "the list of mod menus' page test (tests\menu\page-reload.test.cjs) failed ($LASTEXITCODE)"
        }
        $output | Where-Object { "$_" -match '^# (pass|fail) ' } | ForEach-Object { "Mod menus page test: $_" }
        # DHUB-215 (merge cut 3): Heraldry's own gates, as DovahHeraldry's release ran them: its catalogue up to date and
        # every player-facing string in it (and the check's own tests), the charge table up to date with its drawings,
        # then its page tests (node --test). The relay tests skip without heraldry-relay.exe, so a skip fails too. Its
        # core tests (dhub-heraldry-tests) ran with the build.
        foreach ($gate in @(@('build_catalog.py', '--check'), @('coverage.py'))) {
            $output = & python -I -X utf8 (Join-Path $root "tools\heraldry\localization\$($gate[0])") @($gate | Select-Object -Skip 1) 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | ForEach-Object { "$_" }
                throw "Heraldry's $($gate[0]) failed ($LASTEXITCODE)"
            }
            $output | Select-Object -Last 1 | ForEach-Object { "Heraldry $($gate[0]): $_" }
        }
        $output = & python -X utf8 -m unittest discover -s (Join-Path $root 'tests\heraldry\localization') 2>&1
        if ($LASTEXITCODE -ne 0) {
            $output | ForEach-Object { "$_" }
            throw "Heraldry's localisation tests (tests\heraldry\localization) failed ($LASTEXITCODE)"
        }
        $output = & node (Join-Path $root 'tools\heraldry\charges\gen-charges.cjs') --check 2>&1
        if ($LASTEXITCODE -ne 0) {
            $output | ForEach-Object { "$_" }
            throw "Heraldry's charge table is not what tools\heraldry\charges\gen-charges.cjs writes ($LASTEXITCODE)"
        }
        $heraldryPageTests = @(Get-ChildItem -LiteralPath (Join-Path $root 'tests\heraldry\page') -Filter '*.test.cjs' -File | Sort-Object Name | ForEach-Object FullName)
        $output = & node --test @heraldryPageTests 2>&1
        $exit = $LASTEXITCODE
        $skipped = @($output | Where-Object { "$_" -match '^# skipped (\d+)' } | ForEach-Object { [int]$Matches[1] } | Measure-Object -Sum).Sum
        if ($exit -ne 0 -or $skipped -ne 0) {
            $output | Where-Object { "$_" -notmatch '^ok ' } | ForEach-Object { "$_" }
            throw "Heraldry's page tests (tests\heraldry\page) failed ($exit) or skipped $skipped (is heraldry-relay.exe built?)"
        }
        $output | Where-Object { "$_" -match '^# (tests|pass|fail|skipped) ' } | ForEach-Object { "Heraldry page tests: $_" }
        # DHUB-217 (merge cut 4): Keepsakes' own gates, as DovahHub Keepsakes' release ran them: its catalogue up to date
        # and every player-facing string in it (and the check's own tests), the posters' CJK fonts holding every character
        # its catalogue needs (fontTools, so not -I), its plugin's form IDs, its source checks (the Blender ones run: a
        # skip fails), then its page test (node --test). Its core tests (dhub-keepsakes-tests) ran with the build.
        foreach ($gate in @(@('localization\build_catalog.py', '--check'), @('localization\coverage.py'))) {
            $output = & python -I -X utf8 (Join-Path $root "tools\keepsakes\$($gate[0])") @($gate | Select-Object -Skip 1) 2>&1
            if ($LASTEXITCODE -ne 0) {
                $output | ForEach-Object { "$_" }
                throw "Keepsakes' $($gate[0]) failed ($LASTEXITCODE)"
            }
            $output | Select-Object -Last 1 | ForEach-Object { "Keepsakes $($gate[0]): $_" }
        }
        $output = & python -X utf8 (Join-Path $root 'tools\keepsakes\fonts\subset_cjk.py') --check 2>&1
        if ($LASTEXITCODE -ne 0) {
            $output | ForEach-Object { "$_" }
            throw "a Keepsakes CJK font misses catalogue characters: run tools\keepsakes\fonts\subset_cjk.py --source <Noto Sans CJK folder> ($LASTEXITCODE)"
        }
        foreach ($suite in @('localization', 'esp', 'source')) {
            $output = & python -X utf8 -m unittest discover -s (Join-Path $root "tests\keepsakes\$suite") 2>&1
            $exit = $LASTEXITCODE
            $summary = @($output | Where-Object { "$_" -match '^(OK|FAILED)' }) | Select-Object -Last 1
            if ($exit -ne 0 -or "$summary" -match 'skipped') {
                $output | Where-Object { "$_" -notmatch '\.\.\. ok$' } | ForEach-Object { "$_" }
                throw "Keepsakes' $suite tests (tests\keepsakes\$suite) failed ($exit) or skipped some (is DOVAH_BLENDER set?)"
            }
            $output | Where-Object { "$_" -match '^Ran ' } | ForEach-Object { "Keepsakes $suite tests: $_" }
        }
        $output = & node --test (Join-Path $root 'tests\keepsakes\page\keepsakes.test.cjs') 2>&1
        if ($LASTEXITCODE -ne 0) {
            $output | Where-Object { "$_" -notmatch '^ok ' } | ForEach-Object { "$_" }
            throw "Keepsakes' page test (tests\keepsakes\page\keepsakes.test.cjs) failed ($LASTEXITCODE)"
        }
        $output | Where-Object { "$_" -match '^# (tests|pass|fail) ' } | ForEach-Object { "Keepsakes page test: $_" }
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

        # DHUB-125: DovahHub.esp from its YAML, checked to round-trip, ESL-flagged and with a 1.70 header; and (DHUB-215)
        # DovahHeraldry.esp and (DHUB-217) DovahHubKeepsakes.esp the same way.
        & (Join-Path $PSScriptRoot 'esp.ps1') check
        # DHUB-215: Heraldry's meshes and plain textures, made fresh and checked (the SMP check of every worn mesh, the
        # textures each mesh names). It needs Blender 5.2 with PyNifly, the game's Data folder and the XPMSSE skeleton:
        # scripts\heraldry-assets.ps1 names the variables.
        & (Join-Path $PSScriptRoot 'heraldry-assets.ps1')
        # DHUB-217: Keepsakes' meshes, textures and Papyrus script, made fresh and checked. It needs Blender 5.2 with
        # PyNifly, texconv and the Creation Kit's compiler: scripts\keepsakes-assets.ps1 names the variables.
        & (Join-Path $PSScriptRoot 'keepsakes-assets.ps1')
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
    # DHUB-283: the game versions SKSE is told, read out of the DLL itself (its SKSEPlugin_Version export): exactly
    # 1.6.1170 and 1.7.104, in that order, with no version-independence bits and no "uses no structs" claim.
    python -I tools/skse-versions.py (Join-Path $stage 'SKSE\Plugins\DovahHub.dll') --expect 1.6.1170 1.7.104
    if ($LASTEXITCODE -ne 0) {
        throw "DovahHub.dll doesn't tell SKSE exactly 1.6.1170 and 1.7.104 with no version-independence bits, or its SKSEPlugin_Version couldn't be read ($LASTEXITCODE)"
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
    # DHUB-217: Keepsakes ships one, Scripts/DKS_GuestQuest.pex, so the zip must hold it, clean (no --allow-none).
    # DHUB-189: -I like the other checks, and a failed check deletes the zip so no unchecked one is left behind.
    python -I tools/test-pex-header.py
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "the .pex header tool's own tests failed ($LASTEXITCODE); the zip was deleted"
    }
    $pexOutput = & python -I tools/pex-header.py check $zip 2>&1
    $pexOutput | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0 -or -not ($pexOutput -match '^pex headers: 1 of 1 \.pex files clean')) {
        Remove-Item -LiteralPath $zip -Force
        throw "the .pex header check failed on $zip ($LASTEXITCODE); the zip was deleted"
    }
    # TEAM-RULES: no entry, binaries included, may hold a user-folder path or the name of whoever ran this build.
    # The tool (DovahCamp's, tools/SOURCE) reads the name from the environment and never writes it down.
    python -I tools/zip-user-scan.py $zip
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "an entry in $zip names the build's user or a user folder, or the scan couldn't run ($LASTEXITCODE); the zip was deleted"
    }
    # DHUB-142 (TEAM-RULES): no folder on this machine in the DLL or the PDB: every drive-letter path in them is the
    # toolchain's, Microsoft's own build folders in its libraries, or the build drive's src\DovahHub and pkgs.
    python -I tools/pdb-paths.py $zip
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $zip -Force
        throw "DovahHub.dll or DovahHub.pdb in $zip names a folder on this machine, or the scan couldn't run ($LASTEXITCODE); the zip was deleted"
    }

    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $stage 'SKSE\Plugins\DovahHub.dll'))
    $file = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    $product = '{0}.{1}.{2}.{3}' -f $info.ProductMajorPart, $info.ProductMinorPart, $info.ProductBuildPart, $info.ProductPrivatePart
    "DovahHub.dll FileVersion $file ('$($info.FileVersion)'), ProductVersion $product ('$($info.ProductVersion)')"
    if ($file -ne $expected -or $product -ne $expected) {
        Remove-Item -LiteralPath $zip -Force
        throw "DovahHub.dll version is not $expected; the zip was deleted"
    }
    # DHUB-132: the FileVersion text too, numbers only.
    if ($info.FileVersion -ne $expected) {
        Remove-Item -LiteralPath $zip -Force
        throw "DovahHub.dll's FileVersion text is '$($info.FileVersion)', not $expected; the zip was deleted"
    }
    "Release: $zip"
}
finally {
    Pop-Location
    # The drive and the links this run made; never what they point to.
    if ($buildDrive) {
        subst $buildDrive /d
    }
    foreach ($link in $junctions) {
        Remove-BuildJunction $link
    }
}
