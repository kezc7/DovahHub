param(
    [string]$BuildRoot = (Join-Path $PSScriptRoot '..\build\windows\x64\release'),
    [string]$OutputRoot = (Join-Path $PSScriptRoot '..\dist\DovahHub')
)

$ErrorActionPreference = 'Stop'
$buildRoot = [IO.Path]::GetFullPath($BuildRoot)
$outputRoot = [IO.Path]::GetFullPath($OutputRoot)
$dll = Join-Path $buildRoot 'DovahHub.dll'
# DHUB-131: the DLL's debug file ships with it, so a crash can be read against the very build that crashed.
$pdb = Join-Path $buildRoot 'DovahHub.pdb'

if (!(Test-Path -LiteralPath $dll)) {
    throw "Release DLL not found: $dll"
}
if (!(Test-Path -LiteralPath $pdb)) {
    throw "Release debug file not found: $pdb"
}

New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'SKSE\Plugins') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub') | Out-Null
Copy-Item -LiteralPath $dll -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub.dll') -Force
Copy-Item -LiteralPath $pdb -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub.pdb') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\LICENSE') -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\EXCEPTIONS.md') -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub-EXCEPTIONS.md') -Force
# DHUB-126: the notices of the code DovahHub includes (MIT and the rest), in full.
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\THIRD_PARTY_NOTICES.txt') -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub-THIRD_PARTY_NOTICES.txt') -Force
# DHUB-233: the readme and the changelog, under DovahHub's own names beside its licence, so no other mod's README in
# Data is overwritten
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\README.md') -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub-README.md') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\CHANGELOG.md') -Destination (Join-Path $outputRoot 'SKSE\Plugins\DovahHub-CHANGELOG.md') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\index.html') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\index.html') -Force
# DHUB-221: the party card's page and renderer (the HUD view and DovahHub's page share them), and its settings page.
foreach ($asset in @('i18n.js', 'i18n.css', 'companion-hud.html', 'companion-hud.css', 'companion-hud.js', 'companion-hud-edit.css', 'companion-hud-edit.js')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\' + $asset)) -Destination (Join-Path $outputRoot ('PrismaUI\views\DovahHub\' + $asset)) -Force
}
# One catalogue script per language; the page loads English and the chosen one. The locales/*.json
# sources they are built from (scripts/build-translations.cjs) are not shipped.
$translations = Join-Path $outputRoot 'PrismaUI\views\DovahHub\translations'
# TEAM-RULES: never delete a git worktree; the guard refuses before anything is removed.
. (Join-Path $PSScriptRoot 'worktree-guard.ps1')
if (Test-Path -LiteralPath $translations) {
    Assert-NoWorktree -Path $translations -Repo (Join-Path $PSScriptRoot '..')
    Remove-Item -LiteralPath $translations -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $translations | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\translations\*.js') -Destination $translations -Force
$legacyCatalog = Join-Path $outputRoot 'PrismaUI\views\DovahHub\translations.js'
if (Test-Path -LiteralPath $legacyCatalog) { Remove-Item -LiteralPath $legacyCatalog -Force }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\hearth-shell.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\hearth-shell.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\nordic.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\nordic.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\themes.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\themes.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\controller.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\controller.js') -Force
# DHUB-195: sections of the page in scripts of their own.
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\journey.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\journey.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\stats.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\stats.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\skills.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\skills.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\loot.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\loot.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\bestiary.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\bestiary.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\quests.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\quests.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\library.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\library.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\museum.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\museum.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\character.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\character.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\alchemy.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\alchemy.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\crafting.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\crafting.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\mods.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\mods.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\heraldry.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\heraldry.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\family.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\family.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\player-outfits.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\player-outfits.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\family.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\family.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\story.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\story.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\story.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\story.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\wheels.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\wheels.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\wheels.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\wheels.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\together.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\together.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\together.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\together.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\talk.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\talk.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\talk.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\talk.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\web-bridge.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\web-bridge.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\card.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\card.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\card.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\card.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\homes.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\homes.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\homes.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\homes.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\milestones.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\milestones.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\milestones.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\milestones.css') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\dropdowns.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\dropdowns.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\modules.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\dropdowns.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\dropdowns.css') -Force
# 0.99.0: Loadouts, the Ledger, the Map's layers and the phone layout (DHUB-91..103).
foreach ($asset in @('loadouts.js', 'loadouts.css', 'ledger.js', 'ledger.css', 'atlas.js', 'atlas.css', 'phone.js', 'phone.css', 'now.js', 'now.css', 'remote.js', 'manifest.webmanifest',
    'people-goods.js', 'people-goods.css')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\' + $asset)) -Destination (Join-Path $outputRoot ('PrismaUI\views\DovahHub\' + $asset)) -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules') | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\modules\story.module') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules\story.module') -Force
# DHUB-213 (merge cut 1): the Damage feature's page (Journey > Damage; DovahDamage's own page, pages only: the suite's
# theme it carried is DovahHub's own here), with its Noto Sans CJK subsets, and the overlay the numbers are drawn with,
# at the path and menu name DovahDamage used (MERGE-DESIGN.md section 3).
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules\damage\fonts'), (Join-Path $outputRoot 'Interface') | Out-Null
foreach ($asset in @('index.html', 'damage.css', 'damage.js')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\modules\damage\' + $asset)) -Destination (Join-Path $outputRoot ('PrismaUI\views\DovahHub\modules\damage\' + $asset)) -Force
}
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\modules\damage\fonts\*') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules\damage\fonts') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\src\features\damage\scaleform\build\Interface\DovahDamage.swf') -Destination (Join-Path $outputRoot 'Interface\DovahDamage.swf') -Force
# DHUB-214 (merge cut 2): the list of mod menus (DovahMenu's page, pages only: DovahHub's theme kit serves it), with its
# ten languages and its Noto Sans CJK subsets. DovahMenu's own routes folder (Data\SKSE\Plugins\DovahMenu\routes) is
# other mods' to ship, so nothing goes there.
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\menu\locales'), (Join-Path $outputRoot 'PrismaUI\views\DovahHub\menu\fonts') | Out-Null
foreach ($asset in @('index.html', 'hub.css', 'hub.js')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\menu\' + $asset)) -Destination (Join-Path $outputRoot ('PrismaUI\views\DovahHub\menu\' + $asset)) -Force
}
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\menu\locales\*.json'), (Join-Path $PSScriptRoot '..\web\menu\locales\catalogs.js') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\menu\locales') -Force
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\menu\fonts\*') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\menu\fonts') -Force
# DHUB-215 (merge cut 3): Heraldry (DovahHeraldry, built in): the Herald page (pages only: DovahHub's theme kit serves it),
# the charge packs' folder with its guide and the Samples pack, at DovahHeraldry's own path (Heraldry reads packs there),
# and the meshes and plain textures scripts\heraldry-assets.ps1 made (release.ps1 runs it first). DovahHeraldry.esp is
# with DovahHub.esp below.
$heraldryPage = Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules\heraldry'
$heraldryCharges = Join-Path $outputRoot 'SKSE\Plugins\DovahHeraldry\Charges'
New-Item -ItemType Directory -Force -Path $heraldryPage, (Join-Path $heraldryCharges 'Samples') | Out-Null
foreach ($asset in @('index.html', 'herald.css', 'herald.js', 'banner.js', 'family.js', 'locales.js')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\modules\heraldry\' + $asset)) -Destination (Join-Path $heraldryPage $asset) -Force
}
# DovahHub's limits on a module page (ModuleHost.cpp, OnModuleFiles): it leaves out a file over 1 MiB and stops reading
# at 4 MiB in all, then sends index.html, the css and the js to the page as ONE script, held to 1 MiB (the largest
# measured to arrive). As DovahHeraldry's release checked it: the files' UTF-8 bytes plus their JSON escapes and wrapper.
$pageScript = 200
$pageTotal = 0
$pageFiles = @(Get-ChildItem -LiteralPath $heraldryPage -File)
foreach ($f in $pageFiles) {
    if ($f.Length -gt 1MB) { throw "Herald page file $($f.Name) is $([Math]::Round($f.Length / 1KB)) KB; DovahHub leaves out any file over 1 MiB" }
    $pageTotal += $f.Length
    $text = [IO.File]::ReadAllText($f.FullName)
    $pageScript += [Text.Encoding]::UTF8.GetByteCount($text) + ([regex]::Matches($text, '["\\\r\n\t]')).Count + $f.Name.Length + 24
}
if ($pageTotal -gt 4MB) { throw "The Herald page is $([Math]::Round($pageTotal / 1KB)) KB; DovahHub stops reading a module page at 4 MiB" }
if ($pageScript -gt 1MB) { throw "The Herald page would reach the game as a $([Math]::Round($pageScript / 1KB)) KB script; nothing over 1 MiB has been shown to arrive" }
Write-Output "Herald page: $($pageFiles.Count) files, $([Math]::Round($pageTotal / 1KB, 1)) KB, about $([Math]::Round($pageScript / 1KB, 1)) KB as one page script"
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\src\features\heraldry\Charges\Making a charge pack.txt') -Destination $heraldryCharges -Force
Copy-Item -Path (Join-Path $PSScriptRoot '..\src\features\heraldry\Charges\Samples\*') -Destination (Join-Path $heraldryCharges 'Samples') -Force
$heraldryAssets = Join-Path $PSScriptRoot '..\build\heraldry'
# Only the kinds that ship: the texture renderer leaves its .svg and .bmp beside each .dds it draws.
foreach ($part in @(@('meshes\DovahHeraldry', '*.nif', '*.xml'), @('textures\DovahHeraldry', '*.dds'))) {
    $from = Join-Path $heraldryAssets $part[0]
    if (!(Test-Path -LiteralPath $from)) {
        throw "Heraldry's $($part[0]) not built: run scripts/heraldry-assets.ps1 first ($from)"
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot $part[0]) | Out-Null
    foreach ($kind in ($part | Select-Object -Skip 1)) {
        Copy-Item -Path (Join-Path $from $kind) -Destination (Join-Path $outputRoot $part[0]) -Force
    }
}
# DHUB-217 (merge cut 4): Keepsakes (DovahHub Keepsakes, built in, off unless DovahHub.ini turns it on): its page (pages
# only: DovahHub's theme kit serves it), its data folder at DovahHub Keepsakes' own path (the poster spots and the
# posters' fonts with their licences), the Papyrus script and its source, and the meshes and textures
# scripts\keepsakes-assets.ps1 made (release.ps1 runs it first). DovahHubKeepsakes.esp is with DovahHub.esp below.
$keepsakesPage = Join-Path $outputRoot 'PrismaUI\views\DovahHub\modules\keepsakes'
$keepsakesData = Join-Path $outputRoot 'SKSE\Plugins\DovahHubKeepsakes'
New-Item -ItemType Directory -Force -Path $keepsakesPage, (Join-Path $keepsakesData 'fonts'), (Join-Path $outputRoot 'Scripts'), (Join-Path $outputRoot 'Source\Scripts') | Out-Null
foreach ($asset in @('index.html', 'keepsakes.css', 'keepsakes.js', 'locales.js')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\web\modules\keepsakes\' + $asset)) -Destination (Join-Path $keepsakesPage $asset) -Force
}
# the same limits on a module page as the Herald page's, above
$pageScript = 200
$pageTotal = 0
$pageFiles = @(Get-ChildItem -LiteralPath $keepsakesPage -File)
foreach ($f in $pageFiles) {
    if ($f.Length -gt 1MB) { throw "Keepsakes page file $($f.Name) is $([Math]::Round($f.Length / 1KB)) KB; DovahHub leaves out any file over 1 MiB" }
    $pageTotal += $f.Length
    $text = [IO.File]::ReadAllText($f.FullName)
    $pageScript += [Text.Encoding]::UTF8.GetByteCount($text) + ([regex]::Matches($text, '["\\\r\n\t]')).Count + $f.Name.Length + 24
}
if ($pageTotal -gt 4MB) { throw "The Keepsakes page is $([Math]::Round($pageTotal / 1KB)) KB; DovahHub stops reading a module page at 4 MiB" }
if ($pageScript -gt 1MB) { throw "The Keepsakes page would reach the game as a $([Math]::Round($pageScript / 1KB)) KB script; nothing over 1 MiB has been shown to arrive" }
Write-Output "Keepsakes page: $($pageFiles.Count) files, $([Math]::Round($pageTotal / 1KB, 1)) KB, about $([Math]::Round($pageScript / 1KB, 1)) KB as one page script"
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\src\features\keepsakes\data\PosterSpots.json') -Destination $keepsakesData -Force
Copy-Item -Path (Join-Path $PSScriptRoot '..\src\features\keepsakes\data\fonts\*') -Destination (Join-Path $keepsakesData 'fonts') -Force
Copy-Item -Path (Join-Path $PSScriptRoot '..\papyrus\*.psc') -Destination (Join-Path $outputRoot 'Source\Scripts') -Force
$keepsakesAssets = Join-Path $PSScriptRoot '..\build\keepsakes'
foreach ($part in @(@('meshes\DovahHubKeepsakes', '*.nif'), @('textures\DovahHubKeepsakes', '*.dds'), @('scripts', '*.pex'))) {
    $from = Join-Path $keepsakesAssets $part[0]
    if (!(Test-Path -LiteralPath $from)) {
        throw "Keepsakes' $($part[0]) not built: run scripts/keepsakes-assets.ps1 first ($from)"
    }
    $to = if ($part[0] -eq 'scripts') { Join-Path $outputRoot 'Scripts' } else { Join-Path $outputRoot $part[0] }
    New-Item -ItemType Directory -Force -Path $to | Out-Null
    Copy-Item -Path (Join-Path $from $part[1]) -Destination $to -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\fonts') | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\fonts\*') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\fonts') -Force
# The suite's theme kit (web/theme): DovahHub's own pages load it first.
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\theme\fonts') | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\web\theme\dovah-theme.css') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\theme\dovah-theme.css') -Force
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\theme\fonts\*') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\theme\fonts') -Force
# Keep the previous font paths available to pages and custom themes that still use them.
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\theme\fonts\*') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\fonts') -Force
New-Item -ItemType Directory -Force -Path (Join-Path $outputRoot 'PrismaUI\views\DovahHub\art') | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\art\*.svg') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\art') -Force
# DHUB-99: the home-screen icons, DovahHub's own emblem.
Copy-Item -Path (Join-Path $PSScriptRoot '..\web\art\app-icon-*.png') -Destination (Join-Path $outputRoot 'PrismaUI\views\DovahHub\art') -Force

# DHUB-125: DovahHub's one plugin (ESL-flagged), the quest marker for Track on map. Built from esp/DovahHub by
# scripts/esp.ps1, which release.ps1 runs (and round-trip checks) first.
$esp = Join-Path $PSScriptRoot '..\build\esp\DovahHub.esp'
if (!(Test-Path -LiteralPath $esp)) {
    throw "DovahHub.esp not built: run scripts/esp.ps1 check first ($esp)"
}
Copy-Item -LiteralPath $esp -Destination (Join-Path $outputRoot 'DovahHub.esp') -Force
# DHUB-215: DovahHeraldry.esp, under its own name and form IDs (saves hold its items), built the same way.
$heraldryEsp = Join-Path $PSScriptRoot '..\build\esp\DovahHeraldry.esp'
if (!(Test-Path -LiteralPath $heraldryEsp)) {
    throw "DovahHeraldry.esp not built: run scripts/esp.ps1 check first ($heraldryEsp)"
}
Copy-Item -LiteralPath $heraldryEsp -Destination (Join-Path $outputRoot 'DovahHeraldry.esp') -Force
# DHUB-217: DovahHubKeepsakes.esp, under its own name and form IDs (saves hold its forms), built the same way.
$keepsakesEsp = Join-Path $PSScriptRoot '..\build\esp\DovahHubKeepsakes.esp'
if (!(Test-Path -LiteralPath $keepsakesEsp)) {
    throw "DovahHubKeepsakes.esp not built: run scripts/esp.ps1 check first ($keepsakesEsp)"
}
Copy-Item -LiteralPath $keepsakesEsp -Destination (Join-Path $outputRoot 'DovahHubKeepsakes.esp') -Force

# TEAM-RULES: nothing staged may hold a user-folder path or the build user's name (the DLL records the paths the
# compiler read). The same scan release.ps1 makes of the zip, on a scratch zip of what was staged here.
$scanZip = Join-Path ([IO.Path]::GetDirectoryName($outputRoot)) ([IO.Path]::GetFileName($outputRoot) + '.user-scan.zip')
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if (Test-Path -LiteralPath $scanZip) { Remove-Item -LiteralPath $scanZip -Force }
$base = $outputRoot.TrimEnd('\') + '\'
$archive = [IO.Compression.ZipFile]::Open($scanZip, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in (Get-ChildItem -LiteralPath $outputRoot -Recurse -File | Sort-Object FullName)) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $file.FullName.Substring($base.Length).Replace('\', '/'), [IO.Compression.CompressionLevel]::Fastest)
    }
}
finally {
    $archive.Dispose()
}
try {
    python -I (Join-Path $PSScriptRoot '..\tools\zip-user-scan.py') $scanZip
    if ($LASTEXITCODE -ne 0) {
        throw "something staged in $outputRoot names the build's user or a user folder, or the scan couldn't run ($LASTEXITCODE)"
    }
}
finally {
    Remove-Item -LiteralPath $scanZip -Force -ErrorAction SilentlyContinue
}

Write-Output "Packaged: $outputRoot"
