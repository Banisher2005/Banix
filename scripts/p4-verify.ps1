param(
    [string]$Preset = "release",
    [string]$Version = "0.4.0-preview"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

$evDir = Join-Path $RepoRoot "docs\EVIDENCE"
New-Item -ItemType Directory -Force -Path $evDir | Out-Null
$reportPath = Join-Path $evDir "p4-report.txt"
$report = New-Object System.Collections.Generic.List[string]

$banixd = Join-Path $RepoRoot "build\$Preset\daemon\banixd.exe"
$helper = Join-Path $RepoRoot "build\$Preset\tools\e2e-audio-helper\e2e-audio-helper.exe"
$installDir = Join-Path $env:TEMP "banix-p4-installed-$PID"
$wv2Dir = Join-Path $env:TEMP "banix-p4-wv2-$PID"
$tempPresetDir = Join-Path $env:TEMP "banix-p4-presets-$PID"
New-Item -ItemType Directory -Force -Path $tempPresetDir | Out-Null

function Get-DefaultsJson {
    return (& $helper defaults).Trim()
}

$origDefaultsJson = $null
$watchdogProc = $null
$installedUiProc = $null

try {
    $report.Add("=== Banix P4 Installer, Watchdog & Problem Report Verification ($(Get-Date -Format 'o')) ===")
    $origDefaultsJson = Get-DefaultsJson
    $report.Add("OrigDefaults=$origDefaultsJson")

    # 1. Build real installer & portable zip via release-dry-run.ps1
    Write-Host "Running release-dry-run packaging ($Version)..."
    & (Join-Path $PSScriptRoot "release-dry-run.ps1") -Version $Version -Preset $Preset -SkipBuild
    if ($LASTEXITCODE -ne 0) { throw "release-dry-run.ps1 failed with exit $LASTEXITCODE" }

    $setupExe = Join-Path $RepoRoot "dist-release\Banix-Setup-$Version.exe"
    $portableZip = Join-Path $RepoRoot "dist-release\Banix-$Version-portable.zip"
    $sums = Get-Content (Join-Path $RepoRoot "dist-release\SHA256SUMS.txt")
    $report.Add("SetupExeSize=$((Get-Item $setupExe).Length)")
    $report.Add("PortableZipSize=$((Get-Item $portableZip).Length)")
    $report.Add("SHA256SUMS=$($sums -join ' | ')")

    # 2. Test --watchdog crash recovery + kill -9 default-device backup restore
    Write-Host "Testing banixd --watchdog crash auto-restart & crash-backup recovery..."
    $backupDir = Join-Path $env:APPDATA "Banix"
    New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
    $backupFile = Join-Path $backupDir "default_device_backup.json"
    $origObj = $origDefaultsJson | ConvertFrom-Json
    @{
        active = $true
        render_console = $origObj.render_console
        render_comm = $origObj.render_comm
        capture_console = $origObj.capture_console
        capture_comm = $origObj.capture_comm
    } | ConvertTo-Json | Set-Content -Path $backupFile -Encoding utf8

    $watchdogProc = Start-Process -FilePath $banixd `
        -ArgumentList "--watchdog", "--headless", "--synthetic", "--pipe", "\\.\pipe\banix-p4-wd", "--shm", "Local\banix-p4-wd", "--preset-dir", "`"$tempPresetDir`"" `
        -WindowStyle Hidden -PassThru

    $child1 = $null
    for ($i = 0; $i -lt 30; $i++) {
        $child1 = Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" |
            Where-Object { $_.CommandLine -like "*banix-p4-wd*" -and $_.CommandLine -notlike "*--watchdog*" } |
            Select-Object -First 1
        if ($child1) {
            $ping = ('{"v":1,"id":"p4","cmd":"Ping"}' | & $helper ipc - --pipe "\\.\pipe\banix-p4-wd" 2>$null)
            if ($LASTEXITCODE -eq 0) { break }
        }
        Start-Sleep -Milliseconds 150
    }
    if (-not $child1) { throw "Watchdog child banixd.exe did not start!" }
    if (Test-Path $backupFile) { throw "Crash backup file was not recovered & cleared on startup!" }

    # Re-create crash backup & kill -9 child banixd.exe
    @{
        active = $true
        render_console = $origObj.render_console
        render_comm = $origObj.render_comm
        capture_console = $origObj.capture_console
        capture_comm = $origObj.capture_comm
    } | ConvertTo-Json | Set-Content -Path $backupFile -Encoding utf8

    Stop-Process -Id $child1.ProcessId -Force
    $child2 = $null
    for ($i = 0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 150
        $child2 = Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" |
            Where-Object { $_.CommandLine -like "*banix-p4-wd*" -and $_.CommandLine -notlike "*--watchdog*" -and $_.ProcessId -ne $child1.ProcessId } |
            Select-Object -First 1
        if ($child2) {
            $ping2 = ('{"v":1,"id":"p4b","cmd":"Ping"}' | & $helper ipc - --pipe "\\.\pipe\banix-p4-wd" 2>$null)
            if ($LASTEXITCODE -eq 0) { break }
        }
    }
    if (-not $child2) { throw "Watchdog did not respawn child banixd after kill -9!" }
    if (Test-Path $backupFile) { throw "Watchdog did not clear crash backup after kill -9!" }

    $btNorm = ('{"v":1,"id":"p4norm","cmd":"BackToNormal"}' | & $helper ipc - --pipe "\\.\pipe\banix-p4-wd")
    if ($LASTEXITCODE -ne 0) { throw "BackToNormal IPC command failed: $btNorm" }
    $afterNormJson = Get-DefaultsJson
    if ($afterNormJson -ne $origDefaultsJson) { throw "BackToNormal changed default devices unexpectedly: $afterNormJson" }
    $turnOn = ('{"v":1,"id":"p4on","cmd":"TurnBanixOn"}' | & $helper ipc - --pipe "\\.\pipe\banix-p4-wd")
    if ($LASTEXITCODE -ne 0) { throw "TurnBanixOn IPC command failed: $turnOn" }
    $report.Add("WatchdogCrashRecoveryAndBackToNormal=PASS child1=$($child1.ProcessId) child2=$($child2.ProcessId)")

    '{"v":1,"id":"p4quit","cmd":"Shutdown"}' | & $helper ipc - --pipe "\\.\pipe\banix-p4-wd" | Out-Null
    $watchdogProc.WaitForExit(5000) | Out-Null
    if (-not $watchdogProc.HasExited) { Stop-Process -Id $watchdogProc.Id -Force }
    $watchdogProc = $null

    # 3. Install built installer, run INSTALLED banix-ui.exe -> verify custom-protocol UI loads, auto-launches INSTALLED banixd.exe, exports Problem Report zip, then uninstall cleanly
    Write-Host "Installing Banix-Setup-$Version.exe into $installDir..."
    if (Test-Path $installDir) { Remove-Item -Recurse -Force $installDir }
    $inst = Start-Process -FilePath $setupExe -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", "/TASKS=", "/DIR=$installDir" -Wait -PassThru
    if ($inst.ExitCode -ne 0) { throw "Installer failed exit=$($inst.ExitCode)" }

    $installedUi = Join-Path $installDir "banix-ui.exe"
    $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "--remote-debugging-port=9338"
    $env:WEBVIEW2_USER_DATA_FOLDER = $wv2Dir
    $env:BANIX_PIPE = "\\.\pipe\banix-p4-inst"
    $env:BANIX_SHM = "Local\banix-p4-inst"
    $env:BANIX_PRESET_DIR = $tempPresetDir
    $env:BANIX_DAEMON_HEADLESS = "1"
    $env:BANIX_DAEMON_NO_AUTO_DEVICES = "1"
    $env:BANIX_NO_EXPLORER = "1"

    $installedUiProc = Start-Process -FilePath $installedUi -PassThru

    $playwrightMjs = (Join-Path $RepoRoot "ui\node_modules\playwright\index.mjs").Replace('\', '/')
    $probeJs = @"
import { chromium } from 'file:///$playwrightMjs';
import fs from 'node:fs';
let b;
for (let i = 0; i < 40; i++) {
  try {
    const r = await fetch('http://127.0.0.1:9338/json/version');
    if (r.ok) { b = await chromium.connectOverCDP('http://127.0.0.1:9338'); break; }
  } catch {}
  await new Promise(r => setTimeout(r, 200));
}
if (!b) throw new Error('Installed UI CDP did not start');
try {
  const page = b.contexts()[0].pages()[0];
  page.on('console', (m) => console.log('UI_CONSOLE:', m.text()));
  await page.waitForFunction(() => {
    const txt = document.querySelector('[data-testid="engine-status"]')?.textContent || '';
    return txt.includes('Ready') || txt.includes('banixd online');
  }, null, { timeout: 15000 });
  const skip = page.getByRole('button', { name: 'Skip setup' });
  await skip.waitFor({ state: 'visible', timeout: 3000 }).catch(() => {});
  if (await skip.isVisible().catch(() => false)) {
    await skip.click();
    await page.locator('[data-testid="setup-wizard"]').waitFor({ state: 'detached', timeout: 3000 }).catch(() => {});
  }
  const modeBtn = page.locator('[data-testid="mode-toggle-btn"]');
  if ((await modeBtn.textContent().catch(() => ''))?.toLowerCase().includes('for nerds')) {
    await modeBtn.click();
    await page.getByRole('button', { name: 'Diagnostics' }).waitFor({ state: 'visible', timeout: 3000 });
  }
  await page.getByRole('button', { name: 'Diagnostics' }).click();
  await page.locator('.diag-modal').waitFor({ state: 'visible', timeout: 5000 });
  await page.getByRole('button', { name: 'Report a problem (.zip)' }).click();
  try {
    await page.waitForFunction(() => document.querySelector('[data-testid="diag-status-note"]')?.textContent?.includes('Saved problem report:'), null, { timeout: 12000 });
  } catch (e) {
    const curNote = await page.locator('[data-testid="diag-status-note"]').textContent().catch(() => '<missing>');
    console.log('DIAG_NOTE_AT_TIMEOUT=' + curNote);
    throw e;
  }
  const note = await page.locator('[data-testid="diag-status-note"]').textContent();
  const zipPath = note.replace('Saved problem report:', '').trim();
  if (!fs.existsSync(zipPath) || fs.statSync(zipPath).size < 100) {
    throw new Error('Problem report zip invalid: ' + zipPath);
  }
  const hdr = fs.readFileSync(zipPath).subarray(0, 4).toString('hex');
  if (hdr !== '504b0304') throw new Error('Invalid zip signature: ' + hdr);
  console.log('ProblemReportZip=' + zipPath + ' bytes=' + fs.statSync(zipPath).size + ' sig=' + hdr);
} finally {
  await b.close();
}
"@
    $probePath = Join-Path $env:TEMP "banix-p4-probe-$PID.mjs"
    Set-Content -Path $probePath -Value $probeJs -Encoding utf8
    try {
        $p4NodeOut = New-Object System.Collections.Generic.List[string]
        & node $probePath | ForEach-Object { Write-Host $_; $p4NodeOut.Add($_) }
        if ($LASTEXITCODE -ne 0) { throw "Installed UI + Problem Report verification failed" }
        $report.Add(($p4NodeOut -join " | "))
    }
    finally {
        Remove-Item $probePath -Force -ErrorAction SilentlyContinue
    }

    if ($installedUiProc -and -not $installedUiProc.HasExited) {
        Stop-Process -Id $installedUiProc.Id -Force -ErrorAction SilentlyContinue
    }
    Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" |
        Where-Object { $_.CommandLine -like "*banix-p4-inst*" } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }

    $uninstExe = Join-Path $installDir "unins000.exe"
    $uninst = Start-Process -FilePath $uninstExe -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" -Wait -PassThru
    if ($uninst.ExitCode -ne 0) { throw "Uninstaller failed exit=$($uninst.ExitCode)" }
    for ($i = 0; $i -lt 20; $i++) {
        if (-not (Test-Path (Join-Path $installDir "banixd.exe"))) { break }
        Start-Sleep -Milliseconds 250
    }
    if (Test-Path (Join-Path $installDir "banixd.exe")) { throw "Installed files left behind after uninstall" }
    $report.Add("InstalledUiBundleAndCleanUninstall=PASS")
}
finally {
    foreach ($v in @("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS","WEBVIEW2_USER_DATA_FOLDER","BANIX_PIPE","BANIX_SHM","BANIX_PRESET_DIR","BANIX_DAEMON_HEADLESS","BANIX_DAEMON_NO_AUTO_DEVICES","BANIX_NO_EXPLORER")) {
        Remove-Item "Env:$v" -ErrorAction SilentlyContinue
    }
    if ($installedUiProc -and -not $installedUiProc.HasExited) { Stop-Process -Id $installedUiProc.Id -Force -ErrorAction SilentlyContinue }
    if ($watchdogProc -and -not $watchdogProc.HasExited) { Stop-Process -Id $watchdogProc.Id -Force -ErrorAction SilentlyContinue }
    Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -like "*banix-p4-*" } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Remove-Item $installDir, $wv2Dir, $tempPresetDir -Recurse -Force -ErrorAction SilentlyContinue
    if ($origDefaultsJson) {
        $afterJson = Get-DefaultsJson
        $report.Add("AfterDefaults=$afterJson")
        if ($afterJson -ne $origDefaultsJson) {
            throw "HOST SAFETY FAILURE: Default devices changed during P4 test!"
        }
    }
    $report | Set-Content -Path $reportPath -Encoding utf8
    Get-Content $reportPath
    Pop-Location
}
