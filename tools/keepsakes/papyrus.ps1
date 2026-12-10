#Requires -Version 7
<#
.SYNOPSIS
    Compiles DovahHub Keepsakes' Papyrus scripts (papyrus/*.psc) into build/keepsakes/scripts/*.pex (DKS-25: the guests' quest).
    DHUB-217: inside DovahHub (tools/keepsakes); scripts/keepsakes-assets.ps1 runs it for the release.

.DESCRIPTION
    Uses the Papyrus compiler and vanilla script sources that the Creation Kit installs. The game folder comes from
    -GamePath, XSE_TES5_GAME_PATH, or the registry. The same steps as DovahFollowerControl's tools/papyrus.ps1.
#>
param(
    [string]$GamePath,
    [string]$Out
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Source = Join-Path $Root 'papyrus'
if (-not $Out) { $Out = Join-Path $Root 'build/keepsakes/scripts' }
$Out = [IO.Path]::GetFullPath($Out)

if (-not $GamePath) { $GamePath = $env:XSE_TES5_GAME_PATH }
if (-not $GamePath) {
    $key = 'HKLM:\SOFTWARE\WOW6432Node\Bethesda Softworks\Skyrim Special Edition'
    if (Test-Path $key) { $GamePath = (Get-ItemProperty $key).'installed path' }
}
if (-not $GamePath -or -not (Test-Path $GamePath)) {
    throw 'Skyrim Special Edition was not found. Pass -GamePath or set XSE_TES5_GAME_PATH.'
}

$compiler = Join-Path $GamePath 'Papyrus Compiler/PapyrusCompiler.exe'
if (-not (Test-Path $compiler)) {
    throw "No Papyrus compiler at $compiler. Install the Creation Kit for Skyrim Special Edition."
}

# The Creation Kit unpacks vanilla sources to Data/Source/Scripts (newer) or Data/Scripts/Source (older).
$vanilla = @('Data/Source/Scripts', 'Data/Scripts/Source') |
    ForEach-Object { Join-Path $GamePath $_ } |
    Where-Object { Test-Path (Join-Path $_ 'TESV_Papyrus_Flags.flg') } |
    Select-Object -First 1
if (-not $vanilla) {
    throw "Vanilla script sources are missing under $GamePath\Data. Run the Creation Kit once to unpack Scripts.zip."
}

. (Join-Path $Root 'scripts/worktree-guard.ps1')  # no git worktree is ever deleted with the scripts' folder
Assert-NoWorktree -Path $Out -Repo $Root
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
$output = & $compiler $Source -all -optimize -f="TESV_Papyrus_Flags.flg" -i="$Source;$vanilla" -o="$Out" 2>&1
$summary = $output | Select-String 'Batch compile of \d+ files finished\. (\d+) succeeded, (\d+) failed' | Select-Object -Last 1
$failed = $LASTEXITCODE -ne 0 -or -not $summary -or $summary.Matches[0].Groups[2].Value -ne '0'
$output | Where-Object { $_ -match '\(\d+,\d+\)|^Batch compile' } | Out-Host
if ($failed) { throw 'Papyrus compilation failed.' }
# The compiler writes this PC's user and machine names into each .pex header; no build keeps them (suite rule, 12 Nov).
$pex = @(Get-ChildItem $Out -Filter *.pex)
python -I -X utf8 (Join-Path $Root 'tools/pex-header.py') scrub @($pex.FullName) | Out-Host
if ($LASTEXITCODE -ne 0) { throw 'Could not clean the .pex headers (tools/pex-header.py scrub).' }
$pex | ForEach-Object { Write-Host "SCRIPT $($_.Name)" }
