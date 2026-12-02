param(
    [int]$DurationSec = 1800,
    [int]$SampleIntervalSec = 15,
    [string]$Preset = "release"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

$buildDir = Join-Path $RepoRoot "build\$Preset"
$banixdExe = Join-Path $buildDir "daemon\banixd.exe"
$banixctlExe = Join-Path $buildDir "cli\banixctl.exe"
$helperExe = Join-Path $buildDir "tools\e2e-audio-helper\e2e-audio-helper.exe"
$glitchExe = Join-Path $buildDir "tools\glitch-detect\glitch-detect.exe"
$skewExe = Join-Path $buildDir "tools\clock-skew-sim\clock-skew-sim.exe"
$uiExe = Join-Path $RepoRoot "ui\src-tauri\target\release\banix-ui.exe"
$evDir = Join-Path $RepoRoot "docs\EVIDENCE"
New-Item -ItemType Directory -Force -Path $evDir | Out-Null

foreach ($exe in @($banixdExe, $banixctlExe, $helperExe, $glitchExe, $skewExe, $uiExe)) {
    if (-not (Test-Path $exe)) { throw "Missing required executable: $exe" }
}

$origDefaultsJson = (& $helperExe defaults)
$origDefaults = $origDefaultsJson | ConvertFrom-Json
if (-not $origDefaults.render_console) {
    throw "No default render device found on host; cannot run P5 soak."
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class P5SessionCheck {
    [DllImport("kernel32.dll")] public static extern uint WTSGetActiveConsoleSessionId();
    [DllImport("kernel32.dll")] public static extern bool ProcessIdToSessionId(uint pid, out uint sid);
}
"@
$curSid = 0
[P5SessionCheck]::ProcessIdToSessionId($PID, [ref]$curSid) | Out-Null
$activeSid = [P5SessionCheck]::WTSGetActiveConsoleSessionId()
$isActiveConsole = ($curSid -eq $activeSid)

$reportPath = Join-Path $evDir "p5-soak-report.txt"
$csvPath = Join-Path $evDir "p5-telemetry.csv"
$report = New-Object System.Collections.Generic.List[string]
$csvRows = New-Object System.Collections.Generic.List[string]
$csvRows.Add("elapsed_s,working_set_mb,private_mb,handles,cpu_total_pct,cpu_1core_pct,callbacks,total_frames,xruns")

$report.Add("=== Banix P5 Performance & ${DurationSec}s Soak Report ($(Get-Date -Format 'o')) ===")
$report.Add("DurationSec=$DurationSec SampleIntervalSec=$SampleIntervalSec")
$report.Add("CurrentSessionId=$curSid ActiveConsoleSessionId=$activeSid IsActiveConsole=$isActiveConsole")
$report.Add("OrigDefaults=$origDefaultsJson")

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
    $existing = Get-Process banixd, banix-ui -ErrorAction SilentlyContinue
    if ($existing) {
        Send-BanixIpcRaw @{ cmd = "Shutdown" } | Out-Null
        Start-Sleep -Seconds 1
        Get-Process banixd, banix-ui -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    }

    Write-Host "1/4 Starting banixd and sampling idle memory..."
    $dProc = Start-Process -FilePath $banixdExe -ArgumentList "--headless", "--no-auto-devices" -PassThru -WindowStyle Hidden
    $procsToStop.Add($dProc)

    $pingOk = $false
    for ($i = 0; $i -lt 30; $i++) {
        $r = Send-BanixIpcRaw @{ cmd = "Ping" }
        if ($r.ExitCode -eq 0) { $pingOk = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $pingOk) { throw "banixd did not respond to Ping within 3s" }

    Start-Sleep -Seconds 1
    $pIdle = Get-Process -Id $dProc.Id
    $idleWsMb = [math]::Round($pIdle.WorkingSet64 / 1MB, 2)
    $idlePrivMb = [math]::Round($pIdle.PrivateMemorySize64 / 1MB, 2)
    $report.Add("IdleMemory=ws_mb=$idleWsMb priv_mb=$idlePrivMb handles=$($pIdle.HandleCount)")
    if ($idleWsMb -ge 25.0) { throw "banixd idle WorkingSet64 too high: $idleWsMb MB (budget < 25 MB)" }

    Write-Host "2/4 Testing UI open/close cleanup (3 cycles)..."
    $env:BANIX_DAEMON_EXE = $banixdExe
    $cycleHandles = New-Object System.Collections.Generic.List[int]
    $cycleWs = New-Object System.Collections.Generic.List[double]
    for ($c = 1; $c -le 3; $c++) {
        $uProc = Start-Process -FilePath $uiExe -PassThru
        Start-Sleep -Seconds 4
        if (-not $uProc.HasExited) {
            if ($uProc.CloseMainWindow()) { $uProc.WaitForExit(5000) | Out-Null }
            if (-not $uProc.HasExited) {
                Stop-Process -Id $uProc.Id -Force -ErrorAction SilentlyContinue
                $uProc.WaitForExit(3000) | Out-Null
            }
        }
        Start-Sleep -Milliseconds 700
        $leftUi = @(Get-Process banix-ui -ErrorAction SilentlyContinue).Count
        if ($leftUi -gt 0 -or -not $uProc.HasExited) {
            throw "banix-ui did not exit cleanly on cycle $c (leftover=$leftUi)"
        }
        $pd = Get-Process -Id $dProc.Id
        $wsC = [math]::Round($pd.WorkingSet64 / 1MB, 2)
        $cycleHandles.Add($pd.HandleCount)
        $cycleWs.Add($wsC)
        $report.Add("UiCloseCycle_$c=ui_exited=true leftover=0 daemon_ws_mb=$wsC daemon_handles=$($pd.HandleCount)")
    }

    Write-Host "3/4 Starting $DurationSec s real-WASAPI multi-stream soak (Speaker 512f + CABLE Input 480f + ProcessLoopback)..."
    $playSec = $DurationSec + 20
    $player1000 = Start-Process -FilePath $helperExe -ArgumentList 'play', '"CABLE Input"', '1000', '0.0316', "$playSec" -PassThru -WindowStyle Hidden
    $procsToStop.Add($player1000)
    Start-Sleep -Seconds 1
    if ($player1000.HasExited) { throw "player1000 exited early ($($player1000.ExitCode))" }

    Send-BanixIpc @{ cmd = "AssignApp"; pid = $player1000.Id; channel = 2; mode = "process_loopback" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 0; device_id = "Speaker (Realtek(R) Audio)" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDevice"; bus = 2; device_id = "CABLE Input" } | Out-Null
    Send-BanixIpc @{ cmd = "SetBusDelay"; bus = 2; ms = 25.0 } | Out-Null
    Send-BanixIpc @{ cmd = "SetChannelGain"; ch = 2; db = 0.0 } | Out-Null
    # Keep Speaker bus A1 at -30 dB extra attenuation (-60 dBFS) for silent room safety while still running full RT DSP/matrix mix.
    Send-BanixIpc @{ cmd = "SetRoute"; src = 2; bus = 0; gain_db = -30.0; enabled = $true } | Out-Null
    Send-BanixIpc @{ cmd = "SetRoute"; src = 2; bus = 2; gain_db = 0.0; enabled = $true } | Out-Null

    Start-Sleep -Seconds 2
    $shmStart = (& $helperExe shm) | ConvertFrom-Json
    $report.Add("ShmStart=$($shmStart | ConvertTo-Json -Compress)")

    $wavB1 = Join-Path $evDir "p5-soak-b1-vbcable.wav"
    $recProc = $null
    if ($isActiveConsole) {
        if (Test-Path $wavB1) { Remove-Item -Force $wavB1 }
        $recProc = Start-Process -FilePath $helperExe -ArgumentList 'record', '"CABLE Input"', "`"$wavB1`"", "$DurationSec" -PassThru -WindowStyle Hidden
        $procsToStop.Add($recProc)
    } else {
        $report.Add("ActiveConsoleAudioCapture=SKIPPED_WTSDisconnected (Session $curSid disconnected while Session $activeSid is Console; audiodg zeroes disconnected mixing; see P1 300s & P2 reports and offline 1800s skew WAV below)")
    }

    $cores = [Environment]::ProcessorCount
    $prevProc = Get-Process -Id $dProc.Id
    $prevCpu = $prevProc.TotalProcessorTime
    $prevTime = Get-Date
    $startTime = $prevTime

    $cpuSamples = New-Object System.Collections.Generic.List[double]
    $wsSamples = New-Object System.Collections.Generic.List[double]

    while (((Get-Date) - $startTime).TotalSeconds -lt $DurationSec) {
        $rem = $DurationSec - ((Get-Date) - $startTime).TotalSeconds
        $sleepSec = [math]::Min($SampleIntervalSec, [math]::Max(1, [int][math]::Ceiling($rem)))
        Start-Sleep -Seconds $sleepSec

        if ($dProc.HasExited) { throw "banixd exited unexpectedly during soak ($($dProc.ExitCode))" }
        $nowProc = Get-Process -Id $dProc.Id
        $nowTime = Get-Date
        $nowCpu = $nowProc.TotalProcessorTime
        $wallDelta = [math]::Max(0.1, ($nowTime - $prevTime).TotalSeconds)
        $cpuDelta = ($nowCpu - $prevCpu).TotalSeconds
        $cpuTotalPct = ($cpuDelta / ($wallDelta * $cores)) * 100.0
        $cpu1CorePct = ($cpuDelta / $wallDelta) * 100.0

        $shmNow = (& $helperExe shm) | ConvertFrom-Json
        $wsMb = [math]::Round($nowProc.WorkingSet64 / 1MB, 2)
        $privMb = [math]::Round($nowProc.PrivateMemorySize64 / 1MB, 2)
        $elapsed = [int][math]::Round(($nowTime - $startTime).TotalSeconds)

        $cpuSamples.Add($cpuTotalPct)
        $wsSamples.Add($wsMb)
        $csvRows.Add("$elapsed,$wsMb,$privMb,$($nowProc.HandleCount),$([math]::Round($cpuTotalPct,3)),$([math]::Round($cpu1CorePct,3)),$($shmNow.callbacks),$($shmNow.total_frames),$($shmNow.xruns)")

        $prevCpu = $nowCpu
        $prevTime = $nowTime
    }

    if ($recProc) {
        $recProc.WaitForExit()
        if ($recProc.ExitCode -ne 0) { throw "Loopback recorder failed ($($recProc.ExitCode))" }
        $gdB1 = (& $glitchExe --input $wavB1 --freq 1000 --skip-ms 500 2>&1) -join "`n"
        if ($LASTEXITCODE -ne 0) { throw "glitch-detect failed on ${wavB1}: $gdB1" }
        $report.Add("GlitchDetect_LiveB1=$gdB1")
    }

    $shmEnd = (& $helperExe shm) | ConvertFrom-Json
    $xrunDelta = [int64]$shmEnd.xruns - [int64]$shmStart.xruns
    $cbDelta = [int64]$shmEnd.callbacks - [int64]$shmStart.callbacks
    $framesDelta = [int64]$shmEnd.total_frames - [int64]$shmStart.total_frames

    $avgCpu = ($cpuSamples | Measure-Object -Average).Average
    $maxCpu = ($cpuSamples | Measure-Object -Maximum).Maximum
    $maxWs = ($wsSamples | Measure-Object -Maximum).Maximum
    $minCbExpected = [int]($DurationSec * 80)

    $report.Add("ShmEnd=$($shmEnd | ConvertTo-Json -Compress)")
    $report.Add("SoakSummary=callbacks_delta=$cbDelta frames_delta=$framesDelta xruns_delta=$xrunDelta avg_cpu_total_pct=$([math]::Round($avgCpu,3)) max_cpu_total_pct=$([math]::Round($maxCpu,3)) max_ws_mb=$maxWs cores=$cores")

    if ($cbDelta -lt $minCbExpected) { throw "Too few hardware callbacks during soak: $cbDelta < $minCbExpected" }
    if ($xrunDelta -gt 0) { throw "Steady-state xruns occurred during ${DurationSec}s soak: xruns_delta=$xrunDelta" }
    if ($avgCpu -ge 2.0) { throw "banixd average CPU too high: $([math]::Round($avgCpu,2))% (budget < 2%)" }
    if ($maxWs -ge 30.0) { throw "banixd active WorkingSet64 exceeded ceiling: $maxWs MB" }

    Write-Host "4/4 Running ${DurationSec}s 44.1kHz->48kHz clock-skew resampling signal integrity check + glitch-detect..."
    $skewWav = Join-Path $evDir "p5-clock-skew-${DurationSec}s.wav"
    if (Test-Path $skewWav) { Remove-Item -Force $skewWav }
    & $skewExe --rate-a 44100 --rate-b 48000 --freq-a 1000 --amp-a 0.0316 --freq-b 0 --amp-b 0 --out-rate 48000 --duration-sec $DurationSec --out $skewWav
    if ($LASTEXITCODE -ne 0) { throw "clock-skew-sim failed" }
    $gdSkew = (& $glitchExe --input $skewWav --freq 1000 --skip-ms 500 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "glitch-detect failed on ${skewWav}: $gdSkew" }
    $report.Add("GlitchDetect_ClockSkew_${DurationSec}s=$gdSkew")
    Remove-Item -Force $skewWav -ErrorAction SilentlyContinue

    $docJson = (& $banixctlExe doctor --json)
    $report.Add("DoctorEndpointsSnapshot=$docJson")
}
finally {
    Send-BanixIpcRaw @{ cmd = "Shutdown" } | Out-Null
    Start-Sleep -Milliseconds 500
    foreach ($p in $procsToStop) {
        if ($p -and -not $p.HasExited) {
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
        }
    }
    Get-Process banixd -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    & $banixdExe --restore-default-device | Out-Null
    if ($watchdog -and -not $watchdog.HasExited) {
        Stop-Process -Id $watchdog.Id -Force -ErrorAction SilentlyContinue
    }

    $afterDefaultsJson = (& $helperExe defaults)
    $report.Add("AfterDefaults=$afterDefaultsJson")
    $report | Set-Content -Path $reportPath -Encoding UTF8
    $csvRows | Set-Content -Path $csvPath -Encoding UTF8

    if ($afterDefaultsJson -ne $origDefaultsJson) {
        Pop-Location
        throw "SAFETY FAILURE: Default audio devices changed! Orig=$origDefaultsJson After=$afterDefaultsJson"
    }
}

Pop-Location
Write-Host "P5 soak PASSED cleanly! Report: $reportPath"
