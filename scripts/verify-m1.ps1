param(
    [string]$Preset = "release",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

try {
    $vsBase = @(
        "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools",
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1

    if (-not (Get-Command cl -ErrorAction SilentlyContinue) -and $vsBase) {
        $vsDevShell = Join-Path $vsBase "Common7\Tools\Launch-VsDevShell.ps1"
        if (Test-Path $vsDevShell) {
            & $vsDevShell -Arch amd64 -SkipAutomaticLocation | Out-Null
        }
    }

    if ($vsBase) {
        $cmakeBin = Join-Path $vsBase "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
        $ninjaBin = Join-Path $vsBase "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
        foreach ($dir in @($cmakeBin, $ninjaBin)) {
            if ((Test-Path $dir) -and ($env:PATH -notlike "*$dir*")) {
                $env:PATH = "$dir;$env:PATH"
            }
        }
    }

    if (Test-Path "C:\Users\tanu\vcpkg\vcpkg.exe") {
        $env:VCPKG_ROOT = "C:\Users\tanu\vcpkg"
    }

    if (-not $SkipBuild) {
        cmake --preset $Preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        cmake --build --preset $Preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    ctest --preset $Preset --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $buildDir = Join-Path $RepoRoot "build\$Preset"
    $skewSim = Join-Path $buildDir "tools\clock-skew-sim\clock-skew-sim.exe"
    $glitchDetect = Join-Path $buildDir "tools\glitch-detect\glitch-detect.exe"

    if ((Test-Path $skewSim) -and (Test-Path $glitchDetect)) {
        $tmpDir = Join-Path $buildDir "m1-verify"
        New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

        foreach ($skew in @(200, -200)) {
            $wav = Join-Path $tmpDir "skew_${skew}ppm.wav"
            Write-Host "Running clock-skew-sim at ${skew} ppm..."
            & $skewSim --rate-a 44100 --skew-a-ppm $skew --rate-b 48000 --skew-b-ppm (-$skew) --duration-sec 60 --out $wav
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

            Write-Host "Running glitch-detect on $wav..."
            & $glitchDetect --input $wav --freq 1000
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    } else {
        Write-Host "Note: clock-skew-sim / glitch-detect not built yet; skipping synthetic soak."
    }

    Write-Host "Milestone 1 verification passed."
}
finally {
    Pop-Location
}
