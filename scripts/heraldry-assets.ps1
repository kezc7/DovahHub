<#
.SYNOPSIS
    Builds the Heraldry feature's meshes and plain textures into build\heraldry (DHUB-215).

.DESCRIPTION
    DovahHeraldry's meshes and textures are not in git: its release made them fresh each time, and DovahHub's release
    now does (MERGE-DESIGN.md section 8), with the same steps as DovahHeraldry's tools\build-release.ps1 at 6066d3a:

    - the banners, the shield, the cape, the tabard and the barding, built from primitives by the Blender scripts in
      tools\heraldry\blender (Blender 5.2 with PyNifly);
    - their plain cloths, drawn by heraldry-texture.exe from tools\heraldry\texture\*.svg, and the two cloth normal maps;
    - every worn mesh checked against its skeleton and its SMP physics (smp_check.py), and every texture a mesh names
      checked against the allowed list.

    The cape and the tabard are skinned to the XPMSSE skeleton's bones, so their scripts read XPMSE.nif for its rest
    positions; the barding reads the game's horse skeleton from the game's own archive. Neither skeleton ships: only
    the bone names are in the meshes (THIRD_PARTY_NOTICES.txt credits XPMSSE).

    No folder or tool of one machine is written here (DovahHeraldry's DHR-76). Each comes from a parameter or a
    variable, and a missing one stops the build before anything is made, naming the variable to set:

    DOVAH_BLENDER           Blender 5.2's blender.exe, with PyNifly (or blender.exe on PATH)
    DOVAH_SKYRIM_DATA       the game's Data folder (the horse skeleton)
    DOVAH_XPMSSE_RESOURCE   the XPMSSE modders resource's .7z (with DOVAH_7ZIP or 7z.exe on PATH), or
    DOVAH_XPMSSE_SKELETON   XPMSE.nif already taken out of it

.EXAMPLE
    ./scripts/heraldry-assets.ps1
    Writes build\heraldry\meshes\DovahHeraldry and build\heraldry\textures\DovahHeraldry.
#>
param(
    [string] $Out = (Join-Path $PSScriptRoot '..\build\heraldry'),
    [string] $BuildRoot = (Join-Path $PSScriptRoot '..\build\windows\x64\release'),
    [string] $GameData = '',
    [string] $XpmsResource = '',
    [string] $XpmsSkeleton = ''
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$tools = Join-Path $root 'tools\heraldry'
$Out = [IO.Path]::GetFullPath($Out)
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)

function Get-Setting([string] $Value, [string] $Variable, [string] $What) {
    if ($Value) { return $Value }
    $fromEnvironment = [Environment]::GetEnvironmentVariable($Variable)
    if ($fromEnvironment) { return $fromEnvironment }
    throw "Set $Variable to $What (or pass it to the script)"
}
function Get-Tool([string] $Variable, [string] $Command, [string] $What) {
    $tool = [Environment]::GetEnvironmentVariable($Variable)
    if (-not $tool) { $tool = (Get-Command $Command -ErrorAction SilentlyContinue | Select-Object -First 1).Source }
    if (-not $tool -or -not (Test-Path -LiteralPath $tool)) { throw "Set $Variable to $What, or put $Command on PATH" }
    return $tool
}

# Everything this needs, found before anything is built.
$blender = Get-Tool 'DOVAH_BLENDER' 'blender.exe' 'Blender 5.2''s blender.exe (with PyNifly)'
$GameData = Get-Setting $GameData 'DOVAH_SKYRIM_DATA' "the game's Data folder (Skyrim Special Edition\Data)"
if (-not $XpmsSkeleton) { $XpmsSkeleton = [Environment]::GetEnvironmentVariable('DOVAH_XPMSSE_SKELETON') }
if (-not $XpmsResource) { $XpmsResource = [Environment]::GetEnvironmentVariable('DOVAH_XPMSSE_RESOURCE') }
$xpmsName = 'XPMSE Project 4.67 2019\XPMSE.nif'
if (-not $XpmsSkeleton -and -not $XpmsResource) {
    throw "Set DOVAH_XPMSSE_RESOURCE to the XPMSSE modders resource (.7z), or DOVAH_XPMSSE_SKELETON to the XPMSE.nif inside it ($xpmsName): the cape and the tabard read its skeleton"
}
$texture = Join-Path $BuildRoot 'heraldry-texture.exe'
if (-not (Test-Path -LiteralPath $texture)) { throw "heraldry-texture.exe is not built: $texture (xmake build -P . heraldry-texture)" }

. (Join-Path $PSScriptRoot 'worktree-guard.ps1')
if (Test-Path -LiteralPath $Out) {
    Assert-NoWorktree -Path $Out -Repo $root
    Remove-Item -LiteralPath $Out -Recurse -Force
}
$models = Join-Path $Out 'models'
$previews = Join-Path $Out 'previews'
$textures = Join-Path $Out 'textures\DovahHeraldry'
New-Item -ItemType Directory -Force -Path $models, $previews, $textures | Out-Null

# The XPMSSE skeleton: taken out of the resource into the build folder, or the copy already taken out.
if ($XpmsSkeleton) {
    $skeleton = $XpmsSkeleton
    if (-not (Test-Path -LiteralPath $skeleton)) { throw "DOVAH_XPMSSE_SKELETON names no file: $skeleton" }
} else {
    $sevenZip = Get-Tool 'DOVAH_7ZIP' '7z.exe' '7-Zip''s 7z.exe'
    if (-not (Test-Path -LiteralPath $XpmsResource)) { throw "DOVAH_XPMSSE_RESOURCE names no file: $XpmsResource" }
    $xpmsDir = Join-Path $Out 'xpmse'
    & $sevenZip e -y "-o$xpmsDir" $XpmsResource $xpmsName | Out-Null
    $skeleton = Join-Path $xpmsDir 'XPMSE.nif'
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $skeleton)) { throw "XPMSE.nif could not be read from $XpmsResource" }
}

# The barding is skinned to the game's horse skeleton: its rest positions are read from the game's own archive into the
# build folder, never packed.
$horseSkeleton = Join-Path $Out 'horse\skeleton.nif'
New-Item -ItemType Directory -Force -Path (Split-Path $horseSkeleton) | Out-Null
$found = $false
foreach ($bsa in @('Skyrim - Meshes0.bsa', 'Skyrim - Meshes1.bsa')) {
    $meshArchive = Join-Path $GameData $bsa
    if (-not (Test-Path -LiteralPath $meshArchive)) { continue }
    & python -I (Join-Path $tools 'bsa_get.py') $meshArchive 'meshes\actors\horse\character assets\skeleton.nif' $horseSkeleton | Out-Null
    if ($LASTEXITCODE -eq 0) { $found = $true; break }
}
if (-not $found) { throw "The game's horse skeleton could not be read from $GameData (set DOVAH_SKYRIM_DATA or pass -GameData)" }

# The meshes, as DovahHeraldry's release made them (DHR-30, 34, 35, 36, 23, 42; DHR-57 and DHR-58: the SMP versions and
# their physics, worn only when HDT-SMP is loaded).
$blenderDir = Join-Path $tools 'blender'
& $blender --background --factory-startup --python (Join-Path $blenderDir 'banner_model.py') -- --out $models --previews $previews | Select-String '^EXPORT|^PREVIEW|Error'
if ($LASTEXITCODE -ne 0) { throw "banner mesh build failed with exit code $LASTEXITCODE" }
& $blender --background --factory-startup --python-exit-code 1 --python (Join-Path $blenderDir 'shield_model.py') -- --out $models --previews $previews | Select-String '^EXPORT|^PREVIEW|^VALIDATED|Error'
if ($LASTEXITCODE -ne 0) { throw "shield mesh build failed with exit code $LASTEXITCODE" }
& $blender --background --factory-startup --python (Join-Path $blenderDir 'cape_model.py') -- --skeleton $skeleton --out $models --previews $previews | Select-String '^EXPORT|^PREVIEW|Error'
if ($LASTEXITCODE -ne 0) { throw "cape mesh build failed with exit code $LASTEXITCODE" }
& $blender --background --factory-startup --python-exit-code 1 --python (Join-Path $blenderDir 'tabard_model.py') -- --skeleton $skeleton --out $models | Select-String '^EXPORT|Error'
if ($LASTEXITCODE -ne 0) { throw "tabard mesh build failed with exit code $LASTEXITCODE" }
& $blender --background --factory-startup --python-exit-code 1 --python (Join-Path $blenderDir 'barding_model.py') -- --skeleton $horseSkeleton --out $models --previews $previews | Select-String '^EXPORT|^PREVIEW|Error'
if ($LASTEXITCODE -ne 0) { throw "barding mesh build failed with exit code $LASTEXITCODE" }
# DHR-60: every worn mesh against its skeleton, and its SMP physics. Clothes ship with HDT-SMP, so this blocks a release.
$meshDir = Join-Path $models 'meshes\DovahHeraldry'
$check = @(& $blender --background --factory-startup --python-exit-code 1 --python (Join-Path $blenderDir 'smp_check.py') -- --meshes $meshDir --skeleton $skeleton --horse $horseSkeleton | Select-String '^SMPCHECK|Error')
$checkExit = $LASTEXITCODE
$check | ForEach-Object { "$_" }
if ($checkExit -ne 0) { throw "the worn meshes' skeleton and SMP check failed (SMPCHECK FAIL lines above)" }

$meshNames = @('Banner', 'StandingBanner', 'BannerPacked', 'Shield', '1stPersonShield', 'ShieldOnBack', 'Cape', 'CapeF', 'CapeFolded', 'Barding',
    'BardingSMP', 'Tabard', 'TabardF', 'TabardSMP', 'TabardFSMP', 'TabardFolded')
$nifs = @($meshNames | ForEach-Object { Join-Path $meshDir "$_.nif" })
$physics = @('Cape.xml', 'Tabard.xml', 'BardingSMP.xml' | ForEach-Object { Join-Path $meshDir $_ })

# The plain cloths, drawn by our own renderer, and the two cloth normal maps (DHR-81, DHR-82), made from numbers.
foreach ($cloth in @(@('linen', 'banner'), @('shield', 'shield'), @('cape', 'cape'), @('barding', 'barding'), @('tabard', 'tabard'))) {
    & $texture (Join-Path $tools "texture\$($cloth[0]).svg") (Join-Path $textures $cloth[1]) 256
    if ($LASTEXITCODE -ne 0) { throw "the $($cloth[1]) texture could not be drawn" }
}
& python -I (Join-Path $tools 'texture\linen_normal.py') (Join-Path $textures 'linen_n.dds') 1024
if ($LASTEXITCODE -ne 0) { throw "the cloth's normal map could not be made" }
& python -I (Join-Path $tools 'texture\linen_normal.py') (Join-Path $textures 'canvas_n.dds') 1024 canvas
if ($LASTEXITCODE -ne 0) { throw "the banners' normal map could not be made" }
$ourTextures = @('banner', 'shield', 'cape', 'barding', 'tabard', 'linen_n', 'canvas_n' | ForEach-Object { Join-Path $textures "$_.dds" })
foreach ($f in $nifs + $physics + $ourTextures) { if (-not (Test-Path -LiteralPath $f)) { throw "Build output was not found: $f" } }

# The meshes may name only our cloth and these vanilla textures, by path (the game supplies them).
$allowedTextures = @('textures\DovahHeraldry\banner.dds', 'textures\DovahHeraldry\shield.dds', 'textures\DovahHeraldry\cape.dds', 'textures\DovahHeraldry\barding.dds',
    'textures\DovahHeraldry\tabard.dds', 'textures\DovahHeraldry\linen_n.dds', 'textures\DovahHeraldry\canvas_n.dds', 'textures\default_n.dds',
    'textures\clutter\common\iron01.dds', 'textures\clutter\common\iron01_n.dds', 'textures\clutter\furniturewood01.dds',
    'textures\clutter\furniturewood01_n.dds', 'textures\clutter\common\leather01.dds', 'textures\clutter\common\leather01_n.dds')
foreach ($nif in $nifs) {
    $named = @([regex]::Matches([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($nif)), '(?i)textures\\[ -~]+?\.dds') | ForEach-Object Value | Sort-Object -Unique)
    $unknown = @($named | Where-Object { $allowedTextures -notcontains $_ })
    if ($unknown.Count) { throw "$(Split-Path -Leaf $nif) names textures outside the allowed list: $($unknown -join ', ')" }
}

# Blender compiles the scripts' shared module (mesh_detail.py) beside them; the tree is left as it was.
$pycache = Join-Path $blenderDir '__pycache__'
if (Test-Path -LiteralPath $pycache) { Remove-Item -LiteralPath $pycache -Recurse -Force }

# What package.ps1 copies: build\heraldry\meshes and build\heraldry\textures, nothing else.
$shipMeshes = Join-Path $Out 'meshes\DovahHeraldry'
New-Item -ItemType Directory -Force -Path $shipMeshes | Out-Null
Copy-Item -LiteralPath ($nifs + $physics) -Destination $shipMeshes
"Heraldry meshes: $($nifs.Count) meshes and $($physics.Count) SMP physics files; textures: $($ourTextures.Count); the SMP check: $(@($check | Where-Object { "$_" -match '^SMPCHECK' }) | Select-Object -Last 1)"
