param(
    [string]$Version = "0.1.0-preview",
    [string]$Preset = "release",
    [switch]$SkipBuild,
    [switch]$SkipSmoke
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
        Write-Host "Building C++ engine ($Preset)..."
        cmake --preset $Preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        cmake --build --preset $Preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "Building UI frontend and Tauri binary..."
        npm --prefix ui run build
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        cargo build --release --locked --manifest-path ui\src-tauri\Cargo.toml
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $buildDir = Join-Path $RepoRoot "build\$Preset"
    $stagingDir = Join-Path $RepoRoot "dist-staging"
    $releaseDir = Join-Path $RepoRoot "dist-release"

    if (Test-Path $stagingDir) { Remove-Item -Recurse -Force $stagingDir }
    if (Test-Path $releaseDir) { Remove-Item -Recurse -Force $releaseDir }
    New-Item -ItemType Directory -Force -Path $stagingDir | Out-Null
    New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null

    $soxrCandidates = @(
        (Join-Path $buildDir "daemon\soxr.dll"),
        (Join-Path $buildDir "cli\soxr.dll"),
        (Join-Path $buildDir "vcpkg_installed\x64-windows\bin\soxr.dll")
    )
    $soxrPath = $soxrCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $soxrPath) {
        throw "Could not locate soxr.dll under $buildDir"
    }

    $artifacts = @(
        (Join-Path $buildDir "daemon\banixd.exe"),
        (Join-Path $buildDir "cli\banixctl.exe"),
        (Join-Path $RepoRoot "ui\src-tauri\target\release\banix-ui.exe"),
        $soxrPath,
        (Join-Path $RepoRoot "LICENSE"),
        (Join-Path $RepoRoot "THIRD_PARTY_NOTICES.md"),
        (Join-Path $RepoRoot "README.md")
    )
    foreach ($f in $artifacts) {
        if (-not (Test-Path $f)) { throw "Missing release artifact: $f" }
        Copy-Item -Path $f -Destination $stagingDir -Force
    }

    $portableZip = Join-Path $releaseDir "Banix-$Version-portable.zip"
    Write-Host "Creating portable zip: $portableZip"
    Compress-Archive -Path "$stagingDir\*" -DestinationPath $portableZip -Force

    $isccCmd = Get-Command iscc -ErrorAction SilentlyContinue
    $isccPath = if ($isccCmd) {
        $isccCmd.Source
    } else {
        @(
            "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
            "C:\Program Files\Inno Setup 6\ISCC.exe",
            (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe")
        ) | Where-Object { Test-Path $_ } | Select-Object -First 1
    }
    if (-not $isccPath) {
        throw "Inno Setup compiler ISCC.exe not found."
    }

    Write-Host "Building Inno Setup installer with $isccPath..."
    & $isccPath "/DMyAppVersion=$Version" "/DStagingDir=$stagingDir" "/DOutputDir=$releaseDir" (Join-Path $RepoRoot "installer\banix.iss")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $setupExe = Join-Path $releaseDir "Banix-Setup-$Version.exe"
    if (-not (Test-Path $setupExe)) {
        throw "Expected installer not produced: $setupExe"
    }

    $sumsFile = Join-Path $releaseDir "SHA256SUMS.txt"
    $lines = foreach ($item in @($setupExe, $portableZip)) {
        $h = (Get-FileHash -Path $item -Algorithm SHA256).Hash.ToLowerInvariant()
        "$h  $(Split-Path -Leaf $item)"
    }
    Set-Content -Path $sumsFile -Value $lines -Encoding ascii

    Write-Host "Release artifacts written to ${releaseDir}:"
    Get-ChildItem $releaseDir | Format-Table Name, Length -AutoSize
    Get-Content $sumsFile

    if (-not $SkipSmoke) {
        $smokeDir = Join-Path $env:TEMP "banix-install-smoke-$Version"
        if (Test-Path $smokeDir) { Remove-Item -Recurse -Force $smokeDir }
        Write-Host "Running silent install smoke test in $smokeDir..."
        $instProc = Start-Process -FilePath $setupExe -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", "/TASKS=", "/DIR=$smokeDir" -Wait -PassThru
        if ($instProc.ExitCode -ne 0) {
            throw "Silent installer exited with code $($instProc.ExitCode)"
        }
        foreach ($expected in @("banixd.exe", "banix-ui.exe", "banixctl.exe", "soxr.dll", "unins000.exe")) {
            $p = Join-Path $smokeDir $expected
            if (-not (Test-Path $p)) { throw "Smoke test missing installed file: $p" }
        }
        Write-Host "Silent install verified. Running silent uninstall smoke test..."
        $uninstExe = Join-Path $smokeDir "unins000.exe"
        $uninstProc = Start-Process -FilePath $uninstExe -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" -Wait -PassThru
        if ($uninstProc.ExitCode -ne 0) {
            throw "Silent uninstaller exited with code $($uninstProc.ExitCode)"
        }
        # Inno uninstaller deletes itself asynchronously via a helper in %TEMP%; wait briefly for cleanup.
        for ($i = 0; $i -lt 20; $i++) {
            if (-not (Test-Path (Join-Path $smokeDir "banixd.exe")) -and -not (Test-Path $uninstExe)) {
                break
            }
            Start-Sleep -Milliseconds 250
        }
        if (Test-Path (Join-Path $smokeDir "banixd.exe")) {
            throw "banixd.exe remained after silent uninstall!"
        }
        if (Test-Path $smokeDir) {
            Remove-Item -Recurse -Force $smokeDir -ErrorAction SilentlyContinue
        }
        Write-Host "Silent install/uninstall smoke test passed cleanly."
    }
}
finally {
    Pop-Location
}
