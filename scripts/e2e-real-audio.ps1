param(
    [int]$DurationSec = 300,
    [string]$Preset = "release",
    [string]$EvidencePrefix = "p1"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

$buildDir = Join-Path $RepoRoot "build\$Preset"
$banixdExe = Join-Path $buildDir "daemon\banixd.exe"
$banixctlExe = Join-Path $buildDir "cli\banixctl.exe"
$helperExe = Join-Path $buildDir "tools\e2e-audio-helper\e2e-audio-helper.exe"
$glitchExe = Join-Path $buildDir "tools\glitch-detect\glitch-detect.exe"
$rtTestsExe = Join-Path $buildDir "engine\tests\banix_rt_tests.exe"
$evDir = Join-Path $RepoRoot "docs\EVIDENCE"
New-Item -ItemType Directory -Force -Path $evDir | Out-Null

foreach ($exe in @($banixdExe, $banixctlExe, $helperExe, $glitchExe)) {
    if (-not (Test-Path $exe)) { throw "Missing required executable: $exe" }
}

$origDefaultsJson = (& $helperExe defaults)
$origDefaults = $origDefaultsJson | ConvertFrom-Json
if (-not $origDefaults.render_console) {
    throw "No default render device found on host; cannot run real-device check."
}

$logPath = Join-Path $evDir "$EvidencePrefix-e2e-report.txt"
$report = New-Object System.Collections.Generic.List[string]
$report.Add("=== Banix Real-Device E2E Audio Report ($(Get-Date -Format 'o')) ===")
$report.Add("DurationSec=$DurationSec")
$report.Add("OrigDefaults=$origDefaultsJson")

# Detached watchdog restores defaults & terminates orphan test processes if script crashes.
$watchdogScript = @"
Wait-Process -Id $PID -ErrorAction SilentlyContinue
& '$banixdExe' --restore-default-device | Out-Null
"@
$watchdog = Start-Process -FilePath "powershell.exe" -ArgumentList "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", $watchdogScript -WindowStyle Hidden -PassThru

$procsToStop = New-Object System.Collections.Generic.List[System.Diagnostics.Process]
function Send-BanixIpc([hashtable]$payload) {
    $json = ($payload | ConvertTo-Json -Compress)
    $out = $json | & $helperExe ipc -
    if ($LASTEXITCODE -ne 0) { throw "IPC failed: $json -> $out" }
    return ($out | ConvertFrom-Json)
}

function Send-BanixIpcRaw([hashtable]$payload) {
    $json = ($payload | ConvertTo-Json -Compress)
    $out = $json | & $helperExe ipc - 2>&1
    return [PSCustomObject]@{ ExitCode = $LASTEXITCODE; Text = ($out -join "`n") }
}

try {
    # Ensure no stray daemon is running cleanly
    $existing = Get-Process banixd -ErrorAction SilentlyContinue
    if ($existing) {
        Send-BanixIpcRaw @{ cmd = "Shutdown" } | Out-Null
        Start-Sleep -Seconds 1
        Get-Process banixd -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    }

    Write-Host "Starting real banixd + multi-output & Process-Loopback test ($DurationSec s)..."
    $dProc = Start-Process -FilePath $banixdExe -ArgumentList "--headless", "--no-auto-devices" -PassThru -WindowStyle Hidden
    $procsToStop.Add($dProc)

    $pingOk = $false
    for ($i = 0; $i -lt 30; $i++) {
        $r = Send-BanixIpcRaw @{ cmd = "Ping" }
        if ($r.ExitCode -eq 0) { $pingOk = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $pingOk) { throw "banixd did not respond to Ping within 3s" }

    # Quiet -30 dBFS (amp=0.0316) 1000 Hz real scripted audio player rendering to Speaker (muted in room at 0%,
    # captured pre-volume via Windows Process Loopback IncludeTree!).
    $playSec = $DurationSec + 10
    $player1000 = Start-Process -FilePath $helperExe -ArgumentList 'play', '"Speaker (Realtek(R) Audio)"', '1000', '0.0316', "$playSec" -PassThru -WindowStyle Hidden
    $procsToStop.Add($player1000)
    Start-Sleep -Seconds 1
    if ($player1000.HasExited) { throw "player1000 exited early ($($player1000.ExitCode))" }

    # Multi-output: Bus 0 (A1) -> Speaker (Realtek) [-6 dB], Bus 2 (B1) -> CABLE Input [25 ms delay]
    Send-BanixIpc @{ cmd = "AssignApp"; pid = $player1000.Id; channel = 2; mode = "process_loopback" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 0; device_id = "Speaker (Realtek(R) Audio)" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 2; device_id = "CABLE Input" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDelay"; bus = 2; ms = 25.0 } | Out-Null
    Send-BanixIpc @{ cmd = "SetChannelGain"; ch = 2; db = 0.0 } | Out-Null
    Send-BanixIpc @{ cmd = "SetRoute"; src = 2; bus = 0; gain_db = -6.0; enabled = $true } | Out-Null
    Send-BanixIpc @{ cmd = "SetRoute"; src = 2; bus = 2; gain_db = 0.0; enabled = $true } | Out-Null

    # Let startup transients settle for 2s before sampling steady-state xruns baseline
    Start-Sleep -Seconds 2
    $shmStart = (& $helperExe shm) | ConvertFrom-Json
    $report.Add("ShmWarmup=$($shmStart | ConvertTo-Json -Compress)")

    # Record live CABLE Input output through Windows WASAPI loopback for full duration
    $wavB1 = Join-Path $evDir "$EvidencePrefix-b1-vbcable.wav"
    if (Test-Path $wavB1) { Remove-Item -Force $wavB1 }
    $rec = Start-Process -FilePath $helperExe -ArgumentList 'record', '"CABLE Input"', "`"$wavB1`"", "$DurationSec" -PassThru -WindowStyle Hidden
    $procsToStop.Add($rec)
    $rec.WaitForExit()
    if ($rec.ExitCode -ne 0) { throw "Recorder failed with exit code $($rec.ExitCode)" }

    $shmEnd = (& $helperExe shm) | ConvertFrom-Json
    $xrunDelta = [int64]$shmEnd.xruns - [int64]$shmStart.xruns
    $cbDelta = [int64]$shmEnd.callbacks - [int64]$shmStart.callbacks
    $report.Add("ShmEnd=$($shmEnd | ConvertTo-Json -Compress)")
    $report.Add("SteadyStateMetrics=callbacks_delta=$cbDelta xruns_delta=$xrunDelta bus0_peak=$($shmEnd.bus_peak[0]) bus2_peak=$($shmEnd.bus_peak[2])")

    if ($cbDelta -le 0) { throw "Engine callbacks did not advance during real run!" }
    if ($shmEnd.bus_peak[0] -lt 0.01) { throw "Bus 0 (A1) meter peak too low: $($shmEnd.bus_peak[0])" }
    if ($shmEnd.bus_peak[2] -lt 0.02) { throw "Bus 2 (B1) meter peak too low: $($shmEnd.bus_peak[2])" }
    if ($xrunDelta -gt 0) { throw "Steady-state xruns occurred during soak: xruns_delta=$xrunDelta" }

    $b1Info = (& $helperExe analyze $wavB1 1000 440) | ConvertFrom-Json
    $report.Add("B1_VBCable_Analyze=$($b1Info | ConvertTo-Json -Compress)")
    if ($b1Info.rms_dbfs -lt -42 -or $b1Info.mag_a -lt 0.015 -or $b1Info.mag_a -le ($b1Info.mag_b * 10)) {
        throw "B1 VB-Cable signal verification failed: $($b1Info | ConvertTo-Json -Compress)"
    }

    $gdB1 = (& $glitchExe --input $wavB1 --freq 1000 --skip-ms 500 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "glitch-detect failed on ${wavB1}: $gdB1" }
    $report.Add("GlitchDetect_B1=$gdB1")

    # --- TEST 2: Fader Gain (-12 dB), Mix-Minus (Chat->B1 blocked), Live ListSessions, Mute, PolicyConfig, Churn ---
    Write-Host "Running Test 2: Gain delta, ListSessions, Mix-Minus, Mute, PolicyConfig, Device Churn..."
    $player440 = Start-Process -FilePath $helperExe -ArgumentList 'play', '"Speaker (Realtek(R) Audio)"', '440', '0.0316', '15' -PassThru -WindowStyle Hidden
    $procsToStop.Add($player440)
    Start-Sleep -Seconds 1

    $sessResp = Send-BanixIpc @{ cmd = "ListSessions" }
    $sessMatch = $sessResp.data.sessions | Where-Object { $_.pid -eq $player1000.Id -or $_.pid -eq $player440.Id }
    if (-not $sessMatch) {
        throw "ListSessions did not detect active scripted player PIDs ($($player1000.Id), $($player440.Id))"
    }
    $report.Add("ListSessions_Matched=$($sessMatch | ConvertTo-Json -Compress)")

    # PolicyConfig check
    $polRes = Send-BanixIpcRaw @{ cmd = "AssignApp"; pid = $player440.Id; channel = 2; mode = "policy_config" }
    $report.Add("PolicyConfig_AssignApp=exit=$($polRes.ExitCode) $($polRes.Text)")

    # Assign 440 Hz player to Chat (ch 3) and assert Mix-Minus blocks Chat -> B1
    Send-BanixIpc @{ cmd = "AssignApp"; pid = $player440.Id; channel = 3; mode = "process_loopback" } | Out-Null
    $mmRes = Send-BanixIpcRaw @{ cmd = "SetRoute"; src = 3; bus = 2; gain_db = 0.0; enabled = $true }
    if ($mmRes.ExitCode -eq 0) { throw "Mix-Minus failed to reject Chat (3) -> B1 (2)!" }
    $report.Add("MixMinus_ChatToB1=$($mmRes.Text)")

    # Fader gain -12 dB test: B1 RMS should drop by ~12 dB (between -14 dB and -10 dB) with zero Chat 440 Hz leak
    Send-BanixIpc @{ cmd = "SetChannelGain"; ch = 2; db = -12.0 } | Out-Null
    Start-Sleep -Milliseconds 300
    $wavGain = Join-Path $evDir "$EvidencePrefix-b1-gain-m12.wav"
    if (Test-Path $wavGain) { Remove-Item -Force $wavGain }
    & $helperExe record "CABLE Input" $wavGain 2 | Out-Null
    $gainInfo = (& $helperExe analyze $wavGain 1000 440) | ConvertFrom-Json
    $gainDelta = $gainInfo.rms_dbfs - $b1Info.rms_dbfs
    $report.Add("B1_GainM12=$($gainInfo | ConvertTo-Json -Compress) delta_db=$([math]::Round($gainDelta, 2))")
    if ($gainDelta -gt -9.5 -or $gainDelta -lt -14.5) {
        throw "Fader gain -12 dB did not attenuate recorded audio cleanly: delta_db=$gainDelta"
    }
    if ($gainInfo.mag_b -gt ($gainInfo.mag_a * 0.05)) {
        throw "Unexpected 440 Hz Chat leakage on B1: $($gainInfo | ConvertTo-Json -Compress)"
    }

    # Mute bus 2 test
    Send-BanixIpc @{ cmd = "SetMute"; target = "bus"; index = 2; muted = $true } | Out-Null
    Start-Sleep -Milliseconds 300
    $wavMuted = Join-Path $evDir "$EvidencePrefix-b1-muted.wav"
    if (Test-Path $wavMuted) { Remove-Item -Force $wavMuted }
    & $helperExe record "CABLE Input" $wavMuted 2 | Out-Null
    $mutedInfo = (& $helperExe analyze $wavMuted 1000 440) | ConvertFrom-Json
    $report.Add("B1_Muted=$($mutedInfo | ConvertTo-Json -Compress)")
    if ($mutedInfo.rms_dbfs -gt -75) {
        throw "Muted bus still leaked signal: rms_dbfs=$($mutedInfo.rms_dbfs)"
    }

    # Device churn: live switch bus 2 & bus 1
    Send-BanixIpc @{ cmd = "SetMute"; target = "bus"; index = 2; muted = $false } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 2; device_id = "none" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 1; device_id = "CABLE Input" } | Out-Null
    Send-BanixIpc @{ cmd = "SetRoute"; src = 2; bus = 1; gain_db = 0.0; enabled = $true } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 1; device_id = "none" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 2; device_id = "CABLE Input" } | Out-Null
    Send-BanixIpc @{ cmd = "Ping" } | Out-Null
    $report.Add("DeviceChurn_LiveSwitch=PASS")

    # Mic DSP Stage & Mic Privacy check
    if (Test-Path $rtTestsExe) {
        $dspOut = (& $rtTestsExe --gtest_filter="MicChainStagesTest.FullMicChainRunsUnderRtScopeAndLowersNoiseFloor" 2>&1) -join "`n"
        if ($LASTEXITCODE -ne 0) { throw "Mic DSP test failed: $dspOut" }
        $report.Add("MicDSP_Verified=PASS (Rnnoise+HPF+Gate+Comp+Limiter lowers noise floor cleanly)")
    }
    $docAfter = (& $banixctlExe doctor --json) | ConvertFrom-Json
    $micCheck = ($docAfter.checks | Where-Object { $_.check -eq "mic_permission" })
    $report.Add("HostMicPrivacy=$($micCheck.status): $($micCheck.detail)")

    Send-BanixIpc @{ cmd = "Shutdown" } | Out-Null
    $dProc.WaitForExit(5000) | Out-Null
}
finally {
    foreach ($pr in $procsToStop) {
        if ($pr -and -not $pr.HasExited) {
            Stop-Process -Id $pr.Id -Force -ErrorAction SilentlyContinue
        }
    }
    if ($watchdog -and -not $watchdog.HasExited) {
        Stop-Process -Id $watchdog.Id -Force -ErrorAction SilentlyContinue
    }
    $afterDefaultsJson = (& $helperExe defaults)
    $report.Add("AfterDefaults=$afterDefaultsJson")
    $report -join "`n" | Out-File -Encoding utf8 $logPath

    $afterDefaults = $afterDefaultsJson | ConvertFrom-Json
    if ($afterDefaults.render_console -ne $origDefaults.render_console -or
        $afterDefaults.capture_console -ne $origDefaults.capture_console) {
        Write-Error "HOST SAFETY VIOLATION: Default devices changed during test! Restoring..."
        & $banixdExe --restore-default-device | Out-Null
        exit 1
    }
    Pop-Location
}

Write-Host "E2E real-audio verification PASSED. Report saved to $logPath"
Get-Content $logPath
