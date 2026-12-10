[CmdletBinding()]
param(
    # mtasc/swfmill aren't in this repo, default to the DovahHub-Scaleform checkout
    [string]$Toolchain = $(if ($env:DOVAH_SCALEFORM_TOOLCHAIN) { $env:DOVAH_SCALEFORM_TOOLCHAIN } else {
        Join-Path $PSScriptRoot '..\..\DovahHub-Scaleform\scaleform\toolchain' })
)

$ErrorActionPreference = 'Stop'

$movieRoot = Join-Path $PSScriptRoot 'movie'
$interfaceRoot = Join-Path $PSScriptRoot 'build\Interface'
$mtasc = Join-Path $Toolchain 'mtasc-source\ocaml\mtasc\mtasc.exe'
$swfmill = Join-Path $Toolchain 'swfmill\swfmill.exe'
$std = Join-Path $Toolchain 'mtasc-source\ocaml\mtasc\std'
$std8 = Join-Path $Toolchain 'mtasc-source\ocaml\mtasc\std8'
$source = Join-Path $movieRoot 'DovahDamage.as'
$swfml = Join-Path $movieRoot 'DovahDamage.swfml'
$baseSwf = Join-Path $interfaceRoot 'DovahDamage.base.swf'
$outputSwf = Join-Path $interfaceRoot 'DovahDamage.swf'

foreach ($required in @($mtasc, $swfmill, $std, $std8, $source, $swfml)) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Scaleform toolchain input is missing: $required" }
}

New-Item -ItemType Directory -Force -Path $interfaceRoot | Out-Null

# the swfml's font paths are relative to it
Push-Location $movieRoot
try {
    & $swfmill simple $swfml $baseSwf
    if ($LASTEXITCODE -ne 0) { throw "swfmill failed with exit code $LASTEXITCODE" }
}
finally {
    Pop-Location
}

# no -header: that makes a new movie and drops the base's label fonts; the swfml sets the size and frame rate
& $mtasc -cp $std -cp $std8 -swf $baseSwf -out $outputSwf -main -version 8 $source
if ($LASTEXITCODE -ne 0) { throw "MTASC failed with exit code $LASTEXITCODE" }

Write-Host "Built $outputSwf"
