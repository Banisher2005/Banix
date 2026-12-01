import { chromium } from '../ui/node_modules/playwright/index.mjs';
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

const repoRoot = process.cwd();
const uiExe = process.env.BANIX_UI_EXE || path.join(repoRoot, 'ui', 'src-tauri', 'target', 'release', 'banix-ui.exe');
const helperExe = process.env.BANIX_HELPER_EXE || path.join(repoRoot, 'build', 'release', 'tools', 'e2e-audio-helper', 'e2e-audio-helper.exe');
const evidenceDir = path.join(repoRoot, 'docs', 'EVIDENCE');
const cdpPort = Number(process.env.BANIX_QA_CDP_PORT || '9336');
const userDataDir = path.join(process.env.TEMP || 'C:\\Windows\\Temp', `banix-wv2-qa-${process.pid}`);
const roundTag = process.argv[2] || 'final';

fs.mkdirSync(evidenceDir, { recursive: true });
fs.mkdirSync(userDataDir, { recursive: true });

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

function killPidTree(pid) {
  if (!pid) return;
  try {
    execFileSync('taskkill', ['/F', '/T', '/PID', String(pid)], { stdio: 'ignore' });
  } catch {}
}

function findQaBanixdPids() {
  try {
    const out = execFileSync(
      'powershell',
      ['-NoProfile', '-Command', `(Get-CimInstance Win32_Process -Filter "Name='banixd.exe'" | Where-Object { $_.CommandLine -like '*banix-qa-ctrl*' } | Select-Object -ExpandProperty ProcessId) -join ','`],
      { encoding: 'utf8' },
    ).trim();
    return out.split(',').map((s) => Number(s.trim())).filter((n) => Number.isFinite(n) && n > 0);
  } catch {
    return [];
  }
}

async function connectUiCdp() {
  for (let i = 0; i < 40; i++) {
    try {
      const res = await fetch(`http://127.0.0.1:${cdpPort}/json/version`);
      if (res.ok) {
        const browser = await chromium.connectOverCDP(`http://127.0.0.1:${cdpPort}`);
        for (let j = 0; j < 20; j++) {
          for (const ctx of browser.contexts()) {
            const pages = ctx.pages();
            if (pages.length > 0) return { browser, page: pages[0] };
          }
          await sleep(150);
        }
        await browser.close();
      }
    } catch {}
    await sleep(250);
  }
  throw new Error('Timed out waiting for WebView2 CDP');
}

async function checkLayout(page, label) {
  const metrics = await page.evaluate(() => {
    const doc = document.documentElement;
    const hOverflow = doc.scrollWidth - window.innerWidth;
    const strips = Array.from(document.querySelectorAll('[data-testid^="channel-strip-"]'));
    const clippedStrips = strips.filter((el) => el.getBoundingClientRect().width < 95).length;
    return {
      innerWidth: window.innerWidth,
      innerHeight: window.innerHeight,
      scrollWidth: doc.scrollWidth,
      scrollHeight: doc.scrollHeight,
      hOverflow,
      clippedStrips,
      dpr: window.devicePixelRatio,
    };
  });
  console.log(`LAYOUT [${label}]:`, JSON.stringify(metrics));
  return metrics;
}

let uiProc = null;
let playerProc = null;
let browser = null;

try {
  // Confirm Speaker is silent in room before spawning test player
  const volInfo = JSON.parse(execFileSync(helperExe, ['vol', 'Speaker (Realtek(R) Audio)'], { encoding: 'utf8' }).trim());
  if (Number(volInfo.scalar) > 0.01 && !volInfo.muted) {
    throw new Error(`Unsafe speaker volume: ${JSON.stringify(volInfo)}`);
  }

  playerProc = spawn(helperExe, ['play', 'Speaker (Realtek(R) Audio)', '1000', '0.0316', '60'], { stdio: 'ignore' });
  await sleep(500);

  uiProc = spawn(uiExe, [], {
    stdio: 'ignore',
    env: {
      ...process.env,
      WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${cdpPort}`,
      WEBVIEW2_USER_DATA_FOLDER: userDataDir,
    },
  });

  const conn = await connectUiCdp();
  browser = conn.browser;
  const page = conn.page;

  await page.waitForFunction(
    () => document.querySelector('[data-testid="engine-status"]')?.textContent?.includes('banixd online'),
    null,
    { timeout: 15000 },
  );

  // 1. Capture First-Run Wizard (1280x800)
  await page.setViewportSize({ width: 1280, height: 800 });
  const wizLoc = page.locator('[data-testid="setup-wizard"]');
  if (await wizLoc.isVisible().catch(() => false)) {
    await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-wizard.png`) });
    await page.getByRole('button', { name: 'Skip setup' }).click();
    await sleep(200);
  } else {
    await page.getByRole('button', { name: 'Setup Guide' }).click();
    await wizLoc.waitFor({ state: 'visible', timeout: 5000 });
    await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-wizard.png`) });
    await page.getByRole('button', { name: 'Skip setup' }).click();
    await sleep(200);
  }

  // Assign live audio player to Game so meters glow realistically in screenshots
  const sessSelect = page.locator(`select[aria-label*="(${playerProc.pid})"]`);
  await sessSelect.waitFor({ state: 'visible', timeout: 10000 });
  await sessSelect.selectOption('2');
  const b1Select = page.locator('select[aria-label="B1 Virtual Mic device"]');
  const opts = await b1Select.locator('option').allTextContents();
  const cableOpt = opts.find((t) => t.includes('CABLE Input'));
  if (cableOpt) await b1Select.selectOption({ label: cableOpt });
  await sleep(600);

  // 2. Main Dark Studio Console at 1280x800
  await page.setViewportSize({ width: 1280, height: 800 });
  await sleep(250);
  await checkLayout(page, `${roundTag}-1280x800`);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-1280x800.png`) });

  // 3. Compact 1024x680 layout
  await page.setViewportSize({ width: 1024, height: 680 });
  await sleep(250);
  await checkLayout(page, `${roundTag}-1024x680`);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-1024x680.png`) });

  // 4. 150% DPI check via CDP Emulation (logical 960x640 at 1.5x pixel ratio)
  await page.setViewportSize({ width: 960, height: 640 });
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Emulation.setDeviceMetricsOverride', {
    width: 960,
    height: 640,
    deviceScaleFactor: 1.5,
    mobile: false,
  });
  await sleep(250);
  await checkLayout(page, `${roundTag}-150dpi-960x640`);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-150dpi.png`) });
  await cdp.send('Emulation.clearDeviceMetricsOverride');

  // 5. Light theme + Mic Advanced Drawer open (1280x800)
  await page.setViewportSize({ width: 1280, height: 800 });
  await page.getByRole('button', { name: 'Light' }).click();
  await page.getByRole('button', { name: 'Advanced' }).click();
  await sleep(250);
  await checkLayout(page, `${roundTag}-light-advanced`);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-light-advanced.png`) });

  // Switch back to Dark & capture Diagnostics modal + Honest Offline state
  await page.getByRole('button', { name: 'Dark' }).click();
  await page.getByRole('button', { name: 'Diagnostics' }).click();
  await page.waitForFunction(
    () => {
      const txt = document.querySelector('.diag-pre')?.textContent || '';
      return txt.includes('{') && !txt.includes('Gathering');
    },
    null,
    { timeout: 8000 },
  );
  await sleep(150);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-diagnostics.png`) });
  await page.getByRole('button', { name: 'Close' }).click();
  await sleep(150);
  for (const dPid of findQaBanixdPids()) {
    killPidTree(dPid);
  }
  await page.locator('[data-testid="offline-panel"]').waitFor({ state: 'visible', timeout: 8000 });
  await sleep(150);
  await page.screenshot({ path: path.join(evidenceDir, `ui-${roundTag}-offline.png`) });

  console.log(`Visual QA screenshots saved under docs/EVIDENCE/ui-${roundTag}-*.png`);
} finally {
  try {
    if (browser) await browser.close();
  } catch {}
  if (uiProc) killPidTree(uiProc.pid);
  if (playerProc) killPidTree(playerProc.pid);
  for (const dPid of findQaBanixdPids()) {
    killPidTree(dPid);
  }
  try {
    fs.rmSync(userDataDir, { recursive: true, force: true });
  } catch {}
}
