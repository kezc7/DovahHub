<#
.SYNOPSIS
    Builds the Keepsakes feature's meshes, textures and Papyrus script into build\keepsakes (DHUB-217).

.DESCRIPTION
    DovahHub Keepsakes' meshes, textures and compiled script are not in git: its release made them fresh each time, and
    DovahHub's release now does (MERGE-DESIGN.md), with the same steps as DovahHub Keepsakes' tools\build-release.ps1 at
    35d1ccb:

    - the textures drawn by tools\keepsakes\texture\make_textures.py and compressed by texconv, the meshes built from
      primitives by tools\keepsakes\blender\keepsake_models.py (Blender 5.2 with PyNifly), then every mesh read back and
      checked: nine exported, the seven wall pieces' backs on the wall, only allowed textures named
      (tools\keepsakes\blender\build_models.ps1);
    - papyrus\DKS_GuestQuest.psc compiled with the Creation Kit's compiler and its .pex header cleaned of the PC's user
      and machine names (tools\keepsakes\papyrus.ps1, with tools\pex-header.py).

    Each tool comes from a variable, and a missing one stops the build before anything is made, naming it:

    DOVAH_BLENDER           Blender 5.2's blender.exe, with PyNifly (or blender.exe on PATH)
    DOVAH_TEXCONV           DirectXTex's texconv.exe (or texconv.exe on PATH)
    XSE_TES5_GAME_PATH      the game's folder, with the Creation Kit's Papyrus compiler and script sources (or the
                            game's registry entry)

.EXAMPLE
    ./scripts/keepsakes-assets.ps1
    Writes build\keepsakes\meshes\DovahHubKeepsakes, build\keepsakes\textures\DovahHubKeepsakes and
    build\keepsakes\scripts\DKS_GuestQuest.pex.
#>
param(
    [string] $Out = (Join-Path $PSScriptRoot '..\build\keepsakes')
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force -Path $Out | Out-Null

& (Join-Path $root 'tools\keepsakes\blender\build_models.ps1') -Out $Out -Previews (Join-Path $Out 'previews')
& (Join-Path $root 'tools\keepsakes\papyrus.ps1') -Out (Join-Path $Out 'scripts')

$sources = @(Get-ChildItem -LiteralPath (Join-Path $root 'papyrus') -Filter '*.psc' -File)
$pex = @(Get-ChildItem -LiteralPath (Join-Path $Out 'scripts') -Filter '*.pex' -File)
if ($pex.Count -ne $sources.Count) { throw "Keepsakes' Papyrus: $($sources.Count) sources but $($pex.Count) compiled scripts" }
"Keepsakes assets: $(@(Get-ChildItem -LiteralPath (Join-Path $Out 'meshes\DovahHubKeepsakes') -Filter '*.nif').Count) meshes, $(@(Get-ChildItem -LiteralPath (Join-Path $Out 'textures\DovahHubKeepsakes') -Filter '*.dds').Count) textures, $($pex.Count) script(s)"
