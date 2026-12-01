param(
    [string]$Preset = "release"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

$watchdog = $null
$tempPresetDir = Join-Path $env:TEMP ("banix-p2-presets-" + $PID)
New-Item -ItemType Directory -Force -Path $tempPresetDir | Out-Null

function Get-DefaultsJson {
    $helper = Join-Path $RepoRoot "build\$Preset\tools\e2e-audio-helper\e2e-audio-helper.exe"
    return (& $helper defaults).Trim()
}

$origDefaultsJson = $null

try {
    $helper = Join-Path $RepoRoot "build\$Preset\tools\e2e-audio-helper\e2e-audio-helper.exe"
    $glitch = Join-Path $RepoRoot "build\$Preset\tools\glitch-detect\glitch-detect.exe"
    $banixd = Join-Path $RepoRoot "build\$Preset\daemon\banixd.exe"
    $banixUi = Join-Path $RepoRoot "ui\src-tauri\target\release\banix-ui.exe"

    foreach ($req in @($helper, $glitch, $banixd, $banixUi)) {
        if (-not (Test-Path $req)) {
            throw "Required binary missing: $req"
        }
    }

    $origDefaultsJson = Get-DefaultsJson
    $origObj = $origDefaultsJson | ConvertFrom-Json

    # Detached watchdog restores defaults via crash-backup if script is killed unexpectedly
    $watchScript = @"
Wait-Process -Id $PID -ErrorAction SilentlyContinue
& '$banixd' --restore-default-device | Out-Null
"@
    $watchdog = Start-Process -FilePath "powershell.exe" -ArgumentList "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", $watchScript -WindowStyle Hidden -PassThru

    $env:BANIX_PIPE = "\\.\pipe\banix-p2-ctrl"
    $env:BANIX_SHM = "Local\banix-p2-meters"
    $env:BANIX_PRESET_DIR = $tempPresetDir
    $env:BANIX_DAEMON_HEADLESS = "1"
    $env:BANIXD_PATH = $banixd
    $env:BANIX_UI_EXE = $banixUi
    $env:BANIX_HELPER_EXE = $helper
    $env:BANIX_GLITCH_EXE = $glitch

    Write-Host "Running P2 real banixd + real banix-ui E2E integration test..."
    node (Join-Path $PSScriptRoot "e2e-ui-driver.mjs")
    if ($LASTEXITCODE -ne 0) {
        throw "e2e-ui-driver.mjs failed with exit $LASTEXITCODE"
    }
}
finally {
    foreach ($envVar in @("BANIX_PIPE", "BANIX_SHM", "BANIX_PRESET_DIR", "BANIX_DAEMON_HEADLESS", "BANIXD_PATH", "BANIX_UI_EXE", "BANIX_HELPER_EXE", "BANIX_GLITCH_EXE")) {
        Remove-Item "Env:$envVar" -ErrorAction SilentlyContinue
    }
    if (Test-Path $tempPresetDir) {
        Remove-Item $tempPresetDir -Recurse -Force -ErrorAction SilentlyContinue
    }
    if ($watchdog -and -not $watchdog.HasExited) {
        Stop-Process -Id $watchdog.Id -Force -ErrorAction SilentlyContinue
    }
    if ($origDefaultsJson) {
        $afterJson = Get-DefaultsJson
        if ($afterJson -ne $origDefaultsJson) {
            throw "HOST SAFETY FAILURE: Default devices changed! Before=$origDefaultsJson After=$afterJson"
        }
    }
    Pop-Location
}
