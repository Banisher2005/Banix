import { chromium } from '../ui/node_modules/playwright/index.mjs';
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

const repoRoot = process.cwd();
const uiExe = process.env.BANIX_UI_EXE || path.join(repoRoot, 'ui', 'src-tauri', 'target', 'release', 'banix-ui.exe');
const helperExe = process.env.BANIX_HELPER_EXE || path.join(repoRoot, 'build', 'release', 'tools', 'e2e-audio-helper', 'e2e-audio-helper.exe');
const glitchExe = process.env.BANIX_GLITCH_EXE || path.join(repoRoot, 'build', 'release', 'tools', 'glitch-detect', 'glitch-detect.exe');
const evidenceDir = path.join(repoRoot, 'docs', 'EVIDENCE');
const cdpPort = Number(process.env.BANIX_CDP_PORT || '9334');
const userDataDir = process.env.WEBVIEW2_USER_DATA_FOLDER || path.join(process.env.TEMP || 'C:\\Windows\\Temp', `banix-wv2-p2-${process.pid}`);

fs.mkdirSync(evidenceDir, { recursive: true });
fs.mkdirSync(userDataDir, { recursive: true });

const report = [];
const spawnedPids = new Set();

function log(line) {
  console.log(line);
  report.push(line);
}

function assert(cond, msg) {
  if (!cond) {
    throw new Error(`ASSERTION FAILED: ${msg}`);
  }
}

function runHelper(args) {
  const out = execFileSync(helperExe, args, { encoding: 'utf8' });
  return out.trim();
}

function recordB1(wavName, seconds = 2) {
  const wavPath = path.join(evidenceDir, wavName);
  runHelper(['record', 'CABLE Input (VB-Audio Virtual Cable)', wavPath, String(seconds)]);
  const info = JSON.parse(runHelper(['analyze', wavPath, '1000', '440']));
  return { wavPath, info };
}

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

async function connectUiCdp(timeoutMs = 15000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const res = await fetch(`http://127.0.0.1:${cdpPort}/json/version`);
      if (res.ok) {
        const browser = await chromium.connectOverCDP(`http://127.0.0.1:${cdpPort}`);
        for (let i = 0; i < 30; i++) {
          for (const ctx of browser.contexts()) {
            const pages = ctx.pages();
            if (pages.length > 0) {
              return { browser, page: pages[0] };
            }
          }
          await sleep(200);
        }
        await browser.close();
      }
    } catch {
      // Wait for WebView2 CDP readiness
    }
    await sleep(250);
  }
  throw new Error(`Timed out waiting for WebView2 CDP on port ${cdpPort}`);
}

function launchUiProcess() {
  const child = spawn(uiExe, [], {
    detached: false,
    stdio: 'ignore',
    env: {
      ...process.env,
      WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${cdpPort}`,
      WEBVIEW2_USER_DATA_FOLDER: userDataDir,
    },
  });
  spawnedPids.add(child.pid);
  return child;
}

function killPidOnly(pid) {
  if (!pid) return;
  try {
    execFileSync('taskkill', ['/F', '/PID', String(pid)], { stdio: 'ignore' });
  } catch {
    // Already exited
  }
}

function killPidTree(pid) {
  if (!pid) return;
  try {
    execFileSync('taskkill', ['/F', '/T', '/PID', String(pid)], { stdio: 'ignore' });
  } catch {
    // Already exited
  }
}

function findBanixdPids() {
  try {
    const out = execFileSync(
      'powershell',
      ['-NoProfile', '-Command', `(Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" | Where-Object { $_.CommandLine -like '*banix-p2-ctrl*' } | Select-Object -ExpandProperty ProcessId) -join ','`],
      { encoding: 'utf8' },
    ).trim();
    return out
      .split(',')
      .map((s) => Number(s.trim()))
      .filter((n) => Number.isFinite(n) && n > 0);
  } catch {
    return [];
  }
}

async function setRangeValue(page, selector, value) {
  const loc = page.locator(selector);
  await loc.waitFor({ state: 'visible', timeout: 10000 });
  await loc.evaluate((el, v) => {
    const input = /** @type {HTMLInputElement} */ (el);
    input.value = String(v);
    input.dispatchEvent(new Event('input', { bubbles: true }));
    input.dispatchEvent(new Event('change', { bubbles: true }));
  }, value);
}

let uiProc = null;
let playerProc = null;
let browser = null;
let page = null;

try {
  log(`=== Banix P2 Real UI <-> Daemon E2E Report (${new Date().toISOString()}) ===`);

  // Ensure speaker output is confirmed silent in room before playing reference tone
  const volInfo = JSON.parse(runHelper(['vol', 'Speaker (Realtek(R) Audio)']));
  const spkVol = Number(volInfo.scalar);
  log(`SpeakerHostVolume=${spkVol.toFixed(4)} Muted=${volInfo.muted}`);
  assert(spkVol <= 0.01 || volInfo.muted === true, `Host speaker must be silent (<= 0.01 or muted), got ${JSON.stringify(volInfo)}`);

  // Start real player on Speaker (pre-volume Process Loopback captures full -33 dBFS reference signal)
  playerProc = spawn(
    helperExe,
    ['play', 'Speaker (Realtek(R) Audio)', '1000', '0.0316', '120'],
    { stdio: 'ignore' },
  );
  const playerPid = playerProc.pid;
  log(`StartedPlayerPid=${playerPid}`);
  await sleep(600);

  // 1. Launch real banix-ui.exe WITHOUT banixd running -> prove automatic sibling banixd launch
  assert(findBanixdPids().length === 0, 'Expected no banix-p2 banixd running before UI launch');
  uiProc = launchUiProcess();
  ({ browser, page } = await connectUiCdp());

  await page.locator('[data-testid="engine-status"]').waitFor({ state: 'visible', timeout: 15000 });
  await page.waitForFunction(
    () => document.querySelector('[data-testid="engine-status"]')?.textContent?.includes('banixd online'),
    null,
    { timeout: 15000 },
  );
  const daemonPidsAfterAuto = findBanixdPids();
  assert(daemonPidsAfterAuto.length >= 1, 'banix-ui.exe did not auto-launch banixd.exe');
  log(`AutoLaunchedBanixdPids=${daemonPidsAfterAuto.join(',')}`);

  // Skip first-run wizard if visible on fresh WebView2 profile
  const skipBtn = page.getByRole('button', { name: 'Skip setup' });
  if (await skipBtn.isVisible().catch(() => false)) {
    await skipBtn.click();
    await sleep(150);
  }

  // 2. Verify live device list populated from real WASAPI endpoints
  const b1Select = page.locator('select[aria-label="B1 Virtual Mic device"]');
  await b1Select.waitFor({ state: 'visible', timeout: 10000 });
  const a1Select = page.locator('select[aria-label="A1 Headphones device"]');
  const optionTexts = await b1Select.locator('option').allTextContents();
  log(`OutputDeviceOptions=${JSON.stringify(optionTexts)}`);
  assert(optionTexts.some((t) => t.includes('CABLE Input')), 'B1 options missing VB-Cable Input');
  assert(optionTexts.some((t) => t.includes('Realtek')), 'B1 options missing Realtek Speaker');

  // Unassign A1 (so A1 & B1 do not double-sum into CABLE Input) and bind B1 -> CABLE Input via UI
  await a1Select.selectOption('');
  await sleep(150);
  const cableOpt = optionTexts.find((t) => t.includes('CABLE Input'));
  await b1Select.selectOption({ label: cableOpt });
  await sleep(300);

  // 3. Verify ListSessions shows our live e2e-audio-helper.exe player and assign it to Game (ch 2) via UI dropdown
  const sessSelect = page.locator(`select[aria-label*="(${playerPid})"]`);
  await sessSelect.waitFor({ state: 'visible', timeout: 12000 });
  await sessSelect.selectOption('2');
  await sleep(400);
  log('AssignedLiveSessionViaUiDropdown=PASS');

  // Enable Game -> B1 route via UI Matrix if off
  const gameToB1 = page.locator('[data-testid="route-2-2"]');
  const pressed = await gameToB1.getAttribute('aria-pressed');
  if (pressed !== 'true') {
    await gameToB1.click();
    await sleep(250);
  }
  assert((await gameToB1.getAttribute('aria-pressed')) === 'true', 'Game->B1 route toggle failed');

  // 4. Verify live UI VU meter on Game strip responds to live audio signal
  await page.waitForFunction(() => {
    const el = document.querySelector('[data-testid="channel-strip-2"] .vu-meter');
    if (!el) return false;
    const db = Number(el.getAttribute('data-peak-db') || '-100');
    return Number.isFinite(db) && db > -50;
  }, null, { timeout: 10000 });
  const livePeakDb = await page.locator('[data-testid="channel-strip-2"] .vu-meter').getAttribute('data-peak-db');
  log(`LiveUiMeterGamePeakDb=${livePeakDb}`);

  // Record real B1 baseline WAV & verify 0 glitches
  const baseRec = recordB1('p2-b1-baseline.wav', 2);
  log(`B1_Baseline=${JSON.stringify(baseRec.info)}`);
  assert(baseRec.info.rms_dbfs > -40 && baseRec.info.rms_dbfs < -25, `Unexpected baseline RMS ${baseRec.info.rms_dbfs}`);
  const gdOut = execFileSync(glitchExe, ['--input', baseRec.wavPath, '--freq', '1000', '--skip-ms', '200'], { encoding: 'utf8' }).trim();
  log(`GlitchDetect_Baseline=${gdOut}`);
  assert(gdOut.includes('glitches=0 dropouts=0'), `Glitches found in baseline: ${gdOut}`);

  // 5. Move UI fader to -12 dB -> prove real WAV output drops by -12 dB
  await setRangeValue(page, 'input[aria-label="Game gain"]', -12);
  await sleep(300);
  const stripDbText = await page.locator('[data-testid="channel-strip-2"] .db').textContent();
  assert(stripDbText?.includes('-12.0'), `Expected -12.0 dB on UI strip, got ${stripDbText}`);
  const m12Rec = recordB1('p2-b1-gain-m12.wav', 2);
  const deltaDb = m12Rec.info.rms_dbfs - baseRec.info.rms_dbfs;
  log(`B1_UiFaderM12=${JSON.stringify(m12Rec.info)} delta_db=${deltaDb.toFixed(2)}`);
  assert(deltaDb <= -9.5 && deltaDb >= -14.5, `Expected UI fader delta ~ -12 dB, got ${deltaDb.toFixed(2)}`);

  // 6. Mute Game via UI button -> prove real WAV drops to silence
  await page.locator('[data-testid="channel-strip-2"] .mute-btn').click();
  await sleep(250);
  assert((await page.locator('[data-testid="channel-strip-2"] .mute-btn').textContent())?.trim() === 'Muted', 'Mute button did not toggle to Muted');
  const mutedRec = recordB1('p2-b1-muted.wav', 2);
  log(`B1_UiMuted=${JSON.stringify(mutedRec.info)}`);
  assert(mutedRec.info.rms_dbfs < -75, `Expected silence when muted, got ${mutedRec.info.rms_dbfs}`);
  await page.locator('[data-testid="channel-strip-2"] .mute-btn').click(); // Unmute
  await sleep(250);

  // 7. Routing toggle & Mix-Minus verification via UI Matrix
  const chatToB1 = page.locator('[data-testid="route-3-2"]');
  assert(await chatToB1.isDisabled(), 'Chat->B1 must remain disabled (Mix-Minus)');
  await gameToB1.click(); // Off
  await sleep(250);
  const routeOffRec = recordB1('p2-b1-route-off.wav', 2);
  log(`B1_RouteOff=${JSON.stringify(routeOffRec.info)}`);
  assert(routeOffRec.info.rms_dbfs < -75, `Expected silence when Game->B1 toggled Off, got ${routeOffRec.info.rms_dbfs}`);
  await gameToB1.click(); // Back On
  await sleep(250);

  // 8. Preset Save + Load round-trip via UI
  await page.locator('input[aria-label="New preset name"]').fill('p2roundtrip');
  await page.getByRole('button', { name: 'Save Preset' }).click();
  await sleep(300);
  await setRangeValue(page, 'input[aria-label="Game gain"]', -24);
  await sleep(200);
  await page.locator('input[aria-label="New preset name"]').fill('p2alt');
  await page.getByRole('button', { name: 'Save Preset' }).click();
  await sleep(300);
  await page.locator('select[aria-label="Select preset"]').selectOption('p2roundtrip');
  await sleep(300);
  const restoredGain = await page.locator('input[aria-label="Game gain"]').inputValue();
  log(`PresetRoundTripRestoredGameGain=${restoredGain}`);
  assert(Number(restoredGain) === -12, `Expected restored preset gain -12, got ${restoredGain}`);

  await setRangeValue(page, 'input[aria-label="Game gain"]', 0);
  await sleep(300);
  await page.screenshot({ path: path.join(evidenceDir, 'p2-ui-live.png') });

  // 9. UI Crash Survival: kill -9 / taskkill /F banix-ui.exe, prove banixd + real WAV survive
  await browser.close();
  browser = null;
  killPidOnly(uiProc.pid);
  uiProc = null;
  await sleep(500);
  const daemonStillUp = findBanixdPids();
  assert(daemonStillUp.length >= 1, 'banixd exited unexpectedly when banix-ui crashed');
  const crashSurviveRec = recordB1('p2-b1-ui-crash-survive.wav', 2);
  const gdCrash = execFileSync(glitchExe, ['--input', crashSurviveRec.wavPath, '--freq', '1000', '--skip-ms', '200'], { encoding: 'utf8' }).trim();
  log(`UiCrashSurvival_BanixdPids=${daemonStillUp.join(',')} GlitchDetect=${gdCrash}`);
  assert(crashSurviveRec.info.rms_dbfs > -40 && crashSurviveRec.info.rms_dbfs < -25, `Unexpected post-crash B1 RMS ${crashSurviveRec.info.rms_dbfs}`);
  assert(gdCrash.includes('glitches=0 dropouts=0'), `Glitches during UI crash survival: ${gdCrash}`);

  // 10. Relaunch UI -> auto-reconnects, then kill banixd -> UI shows honest offline state (no fake strips), then Start Audio Engine -> reconnects cleanly!
  uiProc = launchUiProcess();
  ({ browser, page } = await connectUiCdp());
  await page.waitForFunction(
    () => document.querySelector('[data-testid="engine-status"]')?.textContent?.includes('banixd online'),
    null,
    { timeout: 15000 },
  );
  log('UiRelaunchReconnect=PASS');

  for (const dPid of findBanixdPids()) {
    killPidTree(dPid);
  }
  await page.locator('[data-testid="offline-panel"]').waitFor({ state: 'visible', timeout: 8000 });
  const fakeStripCount = await page.locator('[data-testid="channel-strip-0"]').count();
  assert(fakeStripCount === 0, `Expected zero fake channel strips when offline, found ${fakeStripCount}`);
  log('OfflineHonestZeroFakeUiState=PASS');

  await page.getByRole('button', { name: 'Start Audio Engine' }).click();
  await page.waitForFunction(
    () => document.querySelector('[data-testid="engine-status"]')?.textContent?.includes('banixd online'),
    null,
    { timeout: 15000 },
  );
  await page.locator('[data-testid="channel-strip-2"]').waitFor({ state: 'visible', timeout: 10000 });
  log('UiRestartBanixdAndReconnect=PASS');

  fs.writeFileSync(path.join(evidenceDir, 'p2-e2e-report.txt'), report.join('\n') + '\n', 'utf8');
  console.log('P2 E2E UI <-> Daemon verification PASSED.');
} finally {
  try {
    if (browser) await browser.close();
  } catch {}
  if (uiProc) killPidTree(uiProc.pid);
  if (playerProc) killPidTree(playerProc.pid);
  for (const dPid of findBanixdPids()) {
    killPidTree(dPid);
  }
  for (const pid of spawnedPids) {
    killPidTree(pid);
  }
  try {
    fs.rmSync(userDataDir, { recursive: true, force: true });
  } catch {}
}
