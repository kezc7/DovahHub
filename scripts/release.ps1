# Builds the release DLL, packages it and zips it as dist\DovahHub-v<version>.zip, then checks that the
# packaged DLL's FileVersion and ProductVersion are the version in xmake.lua.
# -RepackOnly zips the existing dist\DovahHub-v<version> folder again without building, so the DLL stays the same.
param([switch]$RepackOnly)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))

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
        # xmake writes the version resource only when the generated .rc is missing, so an old one keeps an
        # old FileVersion through rebuilds.
        Get-ChildItem -Path 'build\.gens' -Recurse -Filter 'commonlib-plugin.rc' -ErrorAction SilentlyContinue | Remove-Item -Force
        xmake build -P $root -y -j 6
        if ($LASTEXITCODE -ne 0) {
            throw "xmake build failed ($LASTEXITCODE)"
        }
        git checkout -- xmake-requires.lock 2>$null

        # The build runs it too; run it again here so a release never ships past a failed pump check.
        xmake run -P $root dhub-pump-tests
        if ($LASTEXITCODE -ne 0) {
            throw "the game-thread pump's queue test failed ($LASTEXITCODE)"
        }

        if (Test-Path -LiteralPath $stage) {
            Remove-Item -LiteralPath $stage -Recurse -Force
        }
        & (Join-Path $PSScriptRoot 'package.ps1') -OutputRoot $stage
    }
    $zip = "$stage.zip"
    Write-ReleaseZip $stage $zip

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

    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $stage 'SKSE\Plugins\DovahHub.dll'))
    $file = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    $product = '{0}.{1}.{2}.{3}' -f $info.ProductMajorPart, $info.ProductMinorPart, $info.ProductBuildPart, $info.ProductPrivatePart
    "DovahHub.dll FileVersion $file ('$($info.FileVersion)'), ProductVersion $product ('$($info.ProductVersion)')"
    if ($file -ne $expected -or $product -ne $expected) {
        throw "DovahHub.dll version is not $expected"
    }
    "Release: $zip"
}
finally {
    Pop-Location
}
