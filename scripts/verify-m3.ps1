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

    if (-not $env:VCPKG_ROOT) {
        $userVcpkg = Join-Path $env:USERPROFILE "vcpkg"
        if (Test-Path (Join-Path $userVcpkg "vcpkg.exe")) {
            $env:VCPKG_ROOT = $userVcpkg
        }
    }

    # Rule 7: re-run verify-m1 before every milestone gate to prevent regressions
    & (Join-Path $PSScriptRoot "verify-m1.ps1") -Preset $Preset -SkipBuild:$SkipBuild -SimDurationSec 60
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $buildDir = Join-Path $RepoRoot "build\$Preset"
    $rtTests = Join-Path $buildDir "engine\tests\banix_rt_tests.exe"
    $rtAllocTest = Join-Path $buildDir "engine\tests\banix_rt_alloc_test.exe"
    $wasapiTests = Join-Path $buildDir "engine\tests\banix_wasapi_tests.exe"

    if (Test-Path $rtAllocTest) {
        Write-Host "Running RT zero-allocation guard test..."
        & $rtAllocTest
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "Running M3 DSP, Matrix Mixer, Mix-Minus, Delay, IPC Protocol, and Pitfalls verification..."
    & $rtTests --gtest_filter="MicChainStagesTest.*:DelayLineTest.*:RoutingPolicyTest.*:MatrixMixerTest.*:IpcProtocolTest.*:PitfallsAuditTest.*"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if (Test-Path $wasapiTests) {
        Write-Host "Running M3 Platform, Process Loopback, PolicyConfig, Supervisor, DriverEndpoints, and IPC Integration verification..."
        & $wasapiTests --gtest_filter="ProcessLoopbackTest.*:PolicyConfigTest.*:DefaultDeviceGuardTest.*:SupervisorTest.*:DriverEndpointsTest.*:IpcIntegrationTest.*"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "Milestone 3 (Phase A) verification passed."
}
finally {
    Pop-Location
}
