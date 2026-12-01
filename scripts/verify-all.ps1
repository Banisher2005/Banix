param(
    [string]$Preset = "release",
    [switch]$SkipBuild,
    [switch]$SkipRealAudio
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

try {
    & (Join-Path $PSScriptRoot "verify-m3.ps1") -Preset $Preset -SkipBuild:$SkipBuild
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Running UI Vitest suite..."
    npm --prefix ui test
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Running UI Tauri Rust tests..."
    cargo test --locked --manifest-path ui\src-tauri\Cargo.toml
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $banixctl = Join-Path $RepoRoot "build\$Preset\cli\banixctl.exe"
    if (Test-Path $banixctl) {
        Write-Host "Running banixctl doctor..."
        & $banixctl doctor
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $e2eScript = Join-Path $PSScriptRoot "e2e-real-audio.ps1"
    if (-not $SkipRealAudio -and (Test-Path $e2eScript)) {
        Write-Host "Running host-safe real-device E2E audio check..."
        & $e2eScript -DurationSec 15 -EvidencePrefix "verify-smoke"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "verify-all.ps1 passed cleanly."
}
finally {
    Pop-Location
}
