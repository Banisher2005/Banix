param(
    [string]$Preset = "release",
    [switch]$SkipBuild,
    [int]$SimDurationSec = 0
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

    if (-not $env:VCPKG_ROOT) {
        $userVcpkg = Join-Path $env:USERPROFILE "vcpkg"
        if (Test-Path (Join-Path $userVcpkg "vcpkg.exe")) {
            $env:VCPKG_ROOT = $userVcpkg
        }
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

    if ($SimDurationSec -le 0) {
        $SimDurationSec = if ($Preset -eq "release") { 1800 } else { 60 }
    }

    if ((Test-Path $skewSim) -and (Test-Path $glitchDetect)) {
        $tmpDir = Join-Path $buildDir "m1-verify"
        New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

        $cases = @(
            @{ Name = "44k_plus200";  RateA = 44100; SkewA = 200;  AmpA = 0.5; FreqA = 1000; RateB = 48000; SkewB = -200; AmpB = 0.0; FreqB = 0 },
            @{ Name = "44k_minus200"; RateA = 44100; SkewA = -200; AmpA = 0.5; FreqA = 1000; RateB = 48000; SkewB = 200;  AmpB = 0.0; FreqB = 0 },
            @{ Name = "48k_minus200"; RateA = 44100; SkewA = 200;  AmpA = 0.0; FreqA = 0;    RateB = 48000; SkewB = -200; AmpB = 0.5; FreqB = 1000 }
        )

        foreach ($c in $cases) {
            $wav = Join-Path $tmpDir "$($c.Name).wav"
            Write-Host "Running clock-skew-sim ($($c.Name), ${SimDurationSec}s)..."
            & $skewSim --rate-a $c.RateA --skew-a-ppm $c.SkewA --amp-a $c.AmpA --freq-a $c.FreqA `
                       --rate-b $c.RateB --skew-b-ppm $c.SkewB --amp-b $c.AmpB --freq-b $c.FreqB `
                       --duration-sec $SimDurationSec --out $wav
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

            Write-Host "Running glitch-detect on $wav..."
            & $glitchDetect --input $wav --freq 1000
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

            if ($c.Name -eq "44k_plus200") {
                # Negative check: inject a 1-sample glitch and prove glitch-detect catches it
                $fs = [System.IO.File]::Open($wav, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite)
                try {
                    $fs.Seek(44 + (48000 * 8), [System.IO.SeekOrigin]::Begin) | Out-Null
                    $glitched = [BitConverter]::GetBytes([single]0.95)
                    $fs.Write($glitched, 0, 4)
                } finally {
                    $fs.Close()
                }
                Write-Host "Verifying glitch-detect catches injected glitch..."
                & $glitchDetect --input $wav --freq 1000 | Out-Null
                if ($LASTEXITCODE -eq 0) {
                    Write-Error "glitch-detect failed to detect injected glitch!"
                    exit 1
                }
            }

            Remove-Item -Force $wav -ErrorAction SilentlyContinue
        }
    }

    Write-Host "Milestone 1 verification passed."
}
finally {
    Pop-Location
}
