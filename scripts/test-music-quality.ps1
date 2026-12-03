param(
    [string]$Preset = "release"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

try {
    $exe = Join-Path $RepoRoot "build\$Preset\tools\music-quality-check\music-quality-check.exe"
    if (-not (Test-Path $exe)) {
        throw "Missing $exe — run build first."
    }
    $evDir = Join-Path $RepoRoot "docs\EVIDENCE"
    New-Item -ItemType Directory -Force -Path $evDir | Out-Null
    $out = (& $exe 2>&1) -join "`n"
    $code = $LASTEXITCODE
    $out | Set-Content (Join-Path $evDir "p1-music-quality.json") -Encoding UTF8
    Write-Output $out
    if ($code -ne 0) {
        throw "Music quality verification failed (exit $code)"
    }
}
finally {
    Pop-Location
}
