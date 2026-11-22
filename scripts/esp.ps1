<#
.SYNOPSIS
    Builds DovahHub.esp from its Spriggit text source, and back.

.DESCRIPTION
    The ESP lives in git as YAML under esp/DovahHub. Edit it there, or
    edit the built .esp in xEdit / the Creation Kit and run 'serialize' to write
    the changes back into the YAML before committing.

    It needs pinned copies of Spriggit and a private .NET SDK (Spriggit installs
    its YAML serializer as a dotnet tool). A copy already on this machine is used;
    otherwise the first run fetches them into tools/.spriggit and tools/.dotnet.
    Nothing is installed system-wide.

.EXAMPLE
    ./scripts/esp.ps1 build
    Writes build/esp/DovahHub.esp.

.EXAMPLE
    ./scripts/esp.ps1 serialize -Plugin "<the game's Data folder>\DovahHub.esp"
    Writes an edited plugin back into esp/DovahHub.

.EXAMPLE
    ./scripts/esp.ps1 check
    Builds the ESP, serializes it again and fails if the YAML would change.
#>
param(
    [Parameter(Mandatory, Position = 0)]
    [ValidateSet('build', 'serialize', 'check', 'setup')]
    [string] $Command,

    [string] $Plugin
)

$ErrorActionPreference = 'Stop'

$Root          = Split-Path -Parent $PSScriptRoot
$Source        = Join-Path $Root 'esp/DovahHub'
$OutDir        = Join-Path $Root 'build/esp'
$PluginName    = 'DovahHub.esp'

$SpriggitVersion = '0.41.0'
$SpriggitSha256  = '9B1088EED09F3B6B9D30A40B3B0545CEA4C84C3F821B512590A60819F6916529'
$SpriggitUrl     = "https://github.com/Mutagen-Modding/Spriggit/releases/download/$SpriggitVersion/SpriggitCLI.zip"
$DotnetVersion = '10.0.403'

# The pinned tools are large, so a copy that is already on this machine is used as it is: the folder named by
# DOVAH_ESP_TOOLS (holding .spriggit and .dotnet), else this repository's tools folder, else a sibling
# repository's. Only when none has them are they fetched into this repository's tools folder.
$ToolHomes = @($env:DOVAH_ESP_TOOLS, (Join-Path $Root 'tools')) + @(Get-ChildItem -LiteralPath (Split-Path -Parent $Root) -Directory -ErrorAction SilentlyContinue |
    ForEach-Object { Join-Path $_.FullName 'tools' }) | Where-Object { $_ }
$ToolHome = $ToolHomes | Where-Object {
    (Test-Path (Join-Path $_ ".spriggit/$SpriggitVersion/Spriggit.CLI.exe")) -and (Test-Path (Join-Path $_ ".dotnet/sdk/$DotnetVersion")) } | Select-Object -First 1
if (-not $ToolHome) { $ToolHome = Join-Path $Root 'tools' }
$SpriggitDir     = Join-Path $ToolHome ".spriggit/$SpriggitVersion"
$SpriggitExe     = Join-Path $SpriggitDir 'Spriggit.CLI.exe'
$DotnetDir       = Join-Path $ToolHome '.dotnet'

function Install-Spriggit {
    if (Test-Path $SpriggitExe) { return }
    $zip = Join-Path $ToolHome ".spriggit/SpriggitCLI-$SpriggitVersion.zip"
    New-Item -ItemType Directory -Force (Split-Path $zip) | Out-Null
    if (-not (Test-Path $zip)) {
        Write-Host "Downloading Spriggit $SpriggitVersion..."
        Invoke-WebRequest $SpriggitUrl -OutFile $zip
    }
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash
    if ($hash -ne $SpriggitSha256) {
        Remove-Item $zip
        throw "Spriggit download has SHA256 $hash, expected $SpriggitSha256. Deleted it; try again."
    }
    Expand-Archive $zip -DestinationPath $SpriggitDir -Force
}

function Install-Dotnet {
    $sdk = Join-Path $DotnetDir "sdk/$DotnetVersion"
    if (Test-Path $sdk) { return }
    Write-Host "Installing a private .NET SDK $DotnetVersion into tools/.dotnet..."
    $installer = Join-Path $ToolHome '.spriggit/dotnet-install.ps1'
    if (-not (Test-Path $installer)) {
        Invoke-WebRequest 'https://dot.net/v1/dotnet-install.ps1' -OutFile $installer
    }
    # DHUB-189: Microsoft changes this script often, so a fixed hash would break every few weeks; it is signed instead.
    # It runs only with a valid Microsoft signature, checked each time (the kept copy too); otherwise it is deleted.
    $signature = Get-AuthenticodeSignature -LiteralPath $installer
    if ($signature.Status -ne 'Valid' -or -not $signature.SignerCertificate -or
        $signature.SignerCertificate.Subject -notmatch '(^|, )O=Microsoft Corporation(,|$)') {
        Remove-Item -LiteralPath $installer -Force
        throw "dotnet-install.ps1 is not signed by Microsoft ($($signature.Status)). Deleted it; try again."
    }
    & $installer -Version $DotnetVersion -InstallDir $DotnetDir -NoPath | Out-Null
}

function Invoke-Spriggit {
    param([string[]] $Arguments)
    Install-Spriggit
    Install-Dotnet
    $env:DOTNET_ROOT = $DotnetDir
    $env:DOTNET_MULTILEVEL_LOOKUP = '0'
    $env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
    $env:DOTNET_NOLOGO = '1'
    $env:PATH = "$DotnetDir;$env:PATH"
    # Spriggit logs every step; show it only when something goes wrong.
    $log = & $SpriggitExe @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        $log | Out-Host
        throw "Spriggit failed (exit $LASTEXITCODE)"
    }
}

function Build-Esp {
    New-Item -ItemType Directory -Force $OutDir | Out-Null
    $out = Join-Path $OutDir $PluginName
    Invoke-Spriggit @('deserialize', '-i', $Source, '-o', $out)
    Write-Host "Built $out"
    return $out
}

function Serialize-Esp {
    param([string] $From, [string] $To)
    Invoke-Spriggit @('serialize', '-i', $From, '-o', $To, '-g', 'SkyrimSE',
        '-p', 'Spriggit.Yaml.Skyrim', '-v', $SpriggitVersion, '-m', $PluginName)
}

switch ($Command) {
    'setup' {
        Install-Spriggit
        Install-Dotnet
        Write-Host "Spriggit $SpriggitVersion and .NET SDK $DotnetVersion are ready."
    }
    'build' {
        Build-Esp | Out-Null
    }
    'serialize' {
        if (-not $Plugin) { throw "Pass the edited plugin with -Plugin <path>." }
        Serialize-Esp -From (Resolve-Path $Plugin) -To $Source
        Write-Host "Updated $Source. Review the diff with: git diff -- esp"
    }
    'check' {
        $built = Build-Esp
        $temp = Join-Path ([IO.Path]::GetTempPath()) "dhub-esp-check-$PID"
        try {
            Serialize-Esp -From $built -To $temp
            # Compare content, not bytes: a hand edit may change line endings, which doesn't matter.
            function Get-Content-Hash([string] $File) {
                $text = [IO.File]::ReadAllText($File) -replace "`r`n", "`n"
                $bytes = [Text.Encoding]::UTF8.GetBytes($text)
                [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
            }
            $expected = Get-ChildItem $Source -Recurse -File | ForEach-Object {
                [pscustomobject]@{ Path = $_.FullName.Substring($Source.Length); Hash = Get-Content-Hash $_.FullName } }
            $actual = Get-ChildItem $temp -Recurse -File | ForEach-Object {
                [pscustomobject]@{ Path = $_.FullName.Substring($temp.Length); Hash = Get-Content-Hash $_.FullName } }
            $diff = Compare-Object $expected $actual -Property Path, Hash
            if ($diff) {
                $diff | Format-Table | Out-String | Write-Host
                throw "The ESP does not round-trip: the YAML above would change. Run 'serialize' on the built ESP and review the diff."
            }
            Write-Host "ESP round-trips cleanly."

            # Skyrim SE before 1.6.1130 skips plugins with a 1.71 header; keep 1.70.
            $bytes = [IO.File]::ReadAllBytes($built)
            $headerVersion = [BitConverter]::ToSingle($bytes, 30)  # TES4 HEDR version
            if ([Math]::Abs($headerVersion - 1.70) -gt 0.001) {
                throw "The ESP header version is $headerVersion. Use 1.70 (ModHeader > Stats > Version in RecordData.yaml)."
            }
            if (($bytes[9] -band 0x02) -eq 0) {  # TES4 record flags at offset 8: 0x200 = ESL

                throw "The ESP is not ESL-flagged (ModHeader > Flags: Small)."
            }
            Write-Host "ESP header is valid (version 1.70, ESL-flagged)."
        } finally {
            Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}
