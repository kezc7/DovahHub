#Requires -Version 7
param(
    # where meshes\DovahHubKeepsakes\*.nif and textures\DovahHubKeepsakes\*.dds are written
    [Parameter(Mandatory)] [string]$Out,
    # where a picture of each mesh and texture goes, to look at (never packed)
    [string]$Previews = (Join-Path (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))) 'build\keepsakes\previews')
)

# Keepsakes' meshes and textures, made fresh from code for every build: the textures drawn by
# tools/keepsakes/texture/make_textures.py and compressed by texconv, the meshes built from primitives by keepsake_models.py in
# Blender (with PyNifly), then every NIF read back and checked to name only allowed textures. Nothing is read from a
# game file. DHUB-217: inside DovahHub (tools/keepsakes/blender); scripts/keepsakes-assets.ps1 runs it for the release.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
# DKS-41: the tools come from DOVAH_BLENDER and DOVAH_TEXCONV (the full path to each program), else from PATH
function Find-Tool([string]$Variable, [string]$Name, [string]$What) {
    $set = [Environment]::GetEnvironmentVariable($Variable)
    if ($set) {
        if (-not (Test-Path -LiteralPath $set -PathType Leaf)) { throw "$Variable is '$set', which is not a file; set it to $What" }
        return $set
    }
    $found = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { return $found.Source }
    throw "Needed to build the meshes and textures: set $Variable to $What, or put $Name on PATH"
}
$blender = Find-Tool 'DOVAH_BLENDER' 'blender.exe' "Blender 5.2's blender.exe (with PyNifly installed)"
$texconv = Find-Tool 'DOVAH_TEXCONV' 'texconv.exe' 'DirectXTex''s texconv.exe'
$Out = [IO.Path]::GetFullPath($Out)
$Previews = [IO.Path]::GetFullPath($Previews)
# no git worktree is ever deleted with them (DovahHub's scripts\worktree-guard.ps1)
. (Join-Path $root 'scripts\worktree-guard.ps1')
foreach ($dir in @((Join-Path $Out 'meshes\DovahHubKeepsakes'), (Join-Path $Out 'textures\DovahHubKeepsakes'))) {
    Assert-NoWorktree -Path $dir -Repo $root
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}

# the textures: drawn uncompressed, then compressed with mips (texconv also proves the file is a DDS it can read): BC1
# for colour, BC3 for the normal maps (DKS-45), whose alpha is the specular mask and must keep its value
$raw = Join-Path $root 'build\keepsakes\textures-raw'
& python (Join-Path $root 'tools\keepsakes\texture\make_textures.py') --out $raw --previews $Previews
if ($LASTEXITCODE -ne 0) { throw "the textures could not be drawn" }
$textureDir = Join-Path $Out 'textures\DovahHubKeepsakes'
New-Item -ItemType Directory -Force -Path $textureDir | Out-Null
foreach ($dds in Get-ChildItem -LiteralPath (Join-Path $raw 'textures\DovahHubKeepsakes') -Filter '*.dds') {
    $format = if ($dds.BaseName.EndsWith('_n')) { 'BC3_UNORM' } else { 'BC1_UNORM' }
    & $texconv -nologo -y -f $format -m 0 -o $textureDir $dds.FullName | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "texconv could not compress $($dds.Name)" }
    Write-Host "TEXTURE $($dds.Name): $((Get-Item -LiteralPath (Join-Path $textureDir $dds.Name)).Length) bytes, $($format.Split('_')[0]) with mips"
}

$build = & $blender --background --factory-startup --python (Join-Path $PSScriptRoot 'keepsake_models.py') -- --out $Out --previews $Previews --textures $Previews 2>&1
$code = $LASTEXITCODE
$build | Select-String '^EXPORT|^PREVIEW|Error|Traceback' | ForEach-Object { Write-Host $_.Line }
if ($code -ne 0 -or @($build | Select-String '^EXPORT').Count -ne 9) { throw "the mesh build failed (exit code $code); see above" }

$check = & $blender --background --factory-startup --python (Join-Path $PSScriptRoot 'check_models.py') -- --models $Out 2>&1
$code = $LASTEXITCODE
$check | Select-String '^MESH|^BACK|^PROBLEM|^MODELS|Error|Traceback' | ForEach-Object { Write-Host $_.Line }
if ($code -ne 0 -or -not ($check | Select-String '^MODELS OK')) { throw "the mesh check failed: see PROBLEM lines above" }
# DKS-36: each of the seven wall pieces has its back face on the wall (check_models.py, WALL; the two frames since DKS-62, DKS-63;
# the mailbox gone since DKS-70)
if (@($check | Select-String '^BACK ').Count -ne 7) { throw "the mesh check didn't confirm the back face of all seven wall pieces" }
