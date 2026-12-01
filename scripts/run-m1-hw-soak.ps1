param(
    [string]$Mic = "",
    [string]$AppEndpoint = "",
    [string]$Out = "CABLE Input",
    [int]$DurationSec = 1800,
    [double]$ToneFreqHz = 1000.0,
    [string]$DumpWav = "m1_hw_soak.wav"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RepoRoot "build\release"
$Banixctl = Join-Path $BuildDir "cli\banixctl.exe"
$GlitchDetect = Join-Path $BuildDir "tools\glitch-detect\glitch-detect.exe"

if (-not (Test-Path $Banixctl)) {
    throw "banixctl.exe not found at $Banixctl. Run scripts\verify-m1.ps1 first."
}

if (-not $Mic -or -not $AppEndpoint) {
    Write-Host "Available WASAPI endpoints:"
    & $Banixctl list-devices
    Write-Host ""
    Write-Host "Re-run with: .\scripts\run-m1-hw-soak.ps1 -Mic '<mic>' -AppEndpoint '<render>' [-Out 'CABLE Input'] [-DurationSec 1800]"
    exit 2
}

& $Banixctl run --mic $Mic --app-endpoint $AppEndpoint --out $Out --duration-sec $DurationSec --dump-wav $DumpWav
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (Test-Path $GlitchDetect) {
    & $GlitchDetect --input $DumpWav --freq $ToneFreqHz
    exit $LASTEXITCODE
}
