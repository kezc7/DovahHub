# Builds the release DLL, packages it and zips it as dist\DovahHub-v<version>.zip, then checks that the
# packaged DLL's FileVersion and ProductVersion are the version in xmake.lua.
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
Push-Location $root
try {
    $version = [regex]::Match((Get-Content -Raw 'xmake.lua'), "set_version\('([^']+)'\)").Groups[1].Value
    if (!$version) {
        throw 'No set_version in xmake.lua'
    }
    $numbers = [regex]::Match($version, '^(\d+)\.(\d+)\.(\d+)').Groups
    $expected = '{0}.{1}.{2}.0' -f $numbers[1].Value, $numbers[2].Value, $numbers[3].Value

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

    $stage = Join-Path $root "dist\DovahHub-v$version"
    if (Test-Path -LiteralPath $stage) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
    & (Join-Path $PSScriptRoot 'package.ps1') -OutputRoot $stage
    $zip = "$stage.zip"
    Compress-Archive -Path (Get-ChildItem -LiteralPath $stage).FullName -DestinationPath $zip -Force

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
