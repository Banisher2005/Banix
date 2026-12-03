import { chromium } from '../ui/node_modules/playwright/index.mjs';
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const repoRoot = process.cwd();
const uiDir = path.join(repoRoot, 'ui');
const evidenceDir = path.join(repoRoot, 'docs', 'EVIDENCE');
const vitePort = Number(process.env.BANIX_QA_VITE_PORT || '1421');
const roundTag = process.argv[2] || 'loop1';

fs.mkdirSync(evidenceDir, { recursive: true });

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

function killPidTree(pid) {
  if (!pid) return;
  try {
    execFileSync('taskkill', ['/F', '/T', '/PID', String(pid)], { stdio: 'ignore' });
  } catch {}
}

// Pure-Node PNG RGBA decoder (supports 8-bit RGB/RGBA with filter types 0..4)
function decodePngRgba(buf) {
  const sig = [137, 80, 78, 71, 13, 10, 26, 10];
  for (let i = 0; i < 8; i++) {
    if (buf[i] !== sig[i]) throw new Error('Not a PNG');
  }
  let off = 8;
  let width = 0;
  let height = 0;
  let bitDepth = 8;
  let colorType = 6;
  const idatParts = [];
  while (off < buf.length) {
    const len = buf.readUInt32BE(off);
    const type = buf.subarray(off + 4, off + 8).toString('ascii');
    const data = buf.subarray(off + 8, off + 8 + len);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      bitDepth = data[8];
      colorType = data[9];
    } else if (type === 'IDAT') {
      idatParts.push(data);
    } else if (type === 'IEND') {
      break;
    }
    off += 12 + len;
  }
  if (bitDepth !== 8 || (colorType !== 6 && colorType !== 2)) {
    throw new Error(`Unsupported PNG format bitDepth=${bitDepth} colorType=${colorType}`);
  }
  const bpp = colorType === 6 ? 4 : 3;
  const stride = width * bpp;
  const raw = zlib.inflateSync(Buffer.concat(idatParts));
  const rgba = new Uint8Array(width * height * 4);
  const paeth = (a, b, c) => {
    const p = a + b - c;
    const pa = Math.abs(p - a);
    const pb = Math.abs(p - b);
    const pc = Math.abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
  };
  const prevRow = new Uint8Array(stride);
  const curRow = new Uint8Array(stride);
  for (let y = 0; y < height; y++) {
    const rowStart = y * (stride + 1);
    const filter = raw[rowStart];
    for (let x = 0; x < stride; x++) {
      const val = raw[rowStart + 1 + x];
      const left = x >= bpp ? curRow[x - bpp] : 0;
      const up = prevRow[x];
      const upLeft = x >= bpp ? prevRow[x - bpp] : 0;
      let recon = val;
      if (filter === 1) recon = (val + left) & 0xff;
      else if (filter === 2) recon = (val + up) & 0xff;
      else if (filter === 3) recon = (val + ((left + up) >> 1)) & 0xff;
      else if (filter === 4) recon = (val + paeth(left, up, upLeft)) & 0xff;
      curRow[x] = recon;
    }
    prevRow.set(curRow);
    for (let px = 0; px < width; px++) {
      const dst = (y * width + px) * 4;
      const src = px * bpp;
      rgba[dst] = curRow[src];
      rgba[dst + 1] = curRow[src + 1];
      rgba[dst + 2] = curRow[src + 2];
      rgba[dst + 3] = bpp === 4 ? curRow[src + 3] : 255;
    }
  }
  return { width, height, rgba };
}

function relLuminance(r, g, b) {
  const lin = (c) => {
    const v = c / 255;
    return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
}

function contrastRatio(rgb1, rgb2) {
  const l1 = relLuminance(rgb1[0], rgb1[1], rgb1[2]);
  const l2 = relLuminance(rgb2[0], rgb2[1], rgb2[2]);
  const hi = Math.max(l1, l2);
  const lo = Math.min(l1, l2);
  return (hi + 0.05) / (lo + 0.05);
}

function parseRgb(str) {
  const m = str.match(/rgba?\((\d+),\s*(\d+),\s*(\d+)/);
  if (!m) return null;
  return [Number(m[1]), Number(m[2]), Number(m[3])];
}

async function waitForVite() {
  for (let i = 0; i < 60; i++) {
    try {
      const r = await fetch(`http://127.0.0.1:${vitePort}/`);
      if (r.ok) return;
    } catch {}
    await sleep(250);
  }
  throw new Error('Vite dev server did not start in time: ' + viteLog);
}

async function inspectView(page, label, viewport, shotName) {
  await page.setViewportSize(viewport);
  await sleep(300);

  const metrics = await page.evaluate(() => {
    const doc = document.documentElement;
    const hOverflow = doc.scrollWidth - window.innerWidth;

    const interactive = Array.from(
      document.querySelectorAll('button, select, input[type="range"], a[href]'),
    ).filter((el) => {
      const r = el.getBoundingClientRect();
      const s = getComputedStyle(el);
      return r.width > 0 && r.height > 0 && s.visibility !== 'hidden' && s.display !== 'none';
    });

    const overlaps = [];
    for (let i = 0; i < interactive.length; i++) {
      const a = interactive[i].getBoundingClientRect();
      for (let j = i + 1; j < interactive.length; j++) {
        const b = interactive[j].getBoundingClientRect();
        const xOverlap = Math.min(a.right, b.right) - Math.max(a.left, b.left);
        const yOverlap = Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top);
        if (xOverlap > 2 && yOverlap > 2) {
          overlaps.push({
            a: interactive[i].textContent?.trim().slice(0, 30) || interactive[i].tagName,
            b: interactive[j].textContent?.trim().slice(0, 30) || interactive[j].tagName,
          });
        }
      }
    }

    const clipped = [];
    for (const el of document.querySelectorAll('h1, h2, h3, button, .pill, .status-line, .subtitle')) {
      const r = el.getBoundingClientRect();
      if (r.width === 0 || r.height === 0) continue;
      if (el.scrollWidth > el.clientWidth + 3) {
        clipped.push({
          text: el.textContent?.trim().slice(0, 35),
          scrollW: el.scrollWidth,
          clientW: el.clientWidth,
        });
      }
    }

    const allEls = Array.from(document.querySelectorAll('*'));
    const blurredEls = allEls.filter((el) => {
      const s = getComputedStyle(el);
      const r = el.getBoundingClientRect();
      return r.width > 0 && r.height > 0 && s.backdropFilter && s.backdropFilter !== 'none';
    });

    const textSamples = [];
    const seen = new Set();
    for (const el of document.querySelectorAll('h1, h2, p, button, .status-line, .pill, .slider-label, label, .subtitle')) {
      const r = el.getBoundingClientRect();
      const s = getComputedStyle(el);
      if (r.width < 12 || r.height < 10 || s.visibility === 'hidden' || s.display === 'none') continue;
      if (r.bottom < 0 || r.top > window.innerHeight || r.right < 0 || r.left > window.innerWidth) continue;
      const text = el.textContent?.trim() ?? '';
      if (!text || seen.has(text)) continue;
      seen.add(text);
      textSamples.push({
        text: text.slice(0, 32),
        color: s.color,
        fontSize: parseFloat(s.fontSize),
        rect: {
          x: Math.round(r.left),
          y: Math.round(r.top),
          w: Math.round(r.width),
          h: Math.round(r.height),
        },
      });
    }

    return {
      innerWidth: window.innerWidth,
      innerHeight: window.innerHeight,
      scrollWidth: doc.scrollWidth,
      scrollHeight: doc.scrollHeight,
      hOverflow,
      overlaps,
      clipped,
      blurredCount: blurredEls.length,
      textSamples,
    };
  });

  const shotPath = path.join(evidenceDir, shotName);
  const pngBuf = await page.screenshot({ path: shotPath });
  const img = decodePngRgba(pngBuf);

  // Measure rendered pixel contrast: sample median/darkest pixels around each text element's border
  // (actual composited glass background pixel!) vs text CSS color.
  const contrastFailures = [];
  let minContrast = 99;
  for (const t of metrics.textSamples) {
    const fg = parseRgb(t.color);
    if (!fg) continue;
    // Sample edge/corner pixels inside box padded by 2px near top-left/bottom-right where glass bg dominates
    const xs = [
      Math.max(0, t.rect.x + 1),
      Math.min(img.width - 1, t.rect.x + t.rect.w - 2),
      Math.max(0, t.rect.x - 3),
    ];
    const ys = [
      Math.max(0, t.rect.y + 1),
      Math.min(img.height - 1, t.rect.y + t.rect.h - 2),
      Math.max(0, t.rect.y - 3),
    ];
    let worst = 99;
    for (const sx of xs) {
      for (const sy of ys) {
        const idx = (sy * img.width + sx) * 4;
        const bg = [img.rgba[idx], img.rgba[idx + 1], img.rgba[idx + 2]];
        // Only treat sample as background if it is meaningfully darker than text fg (not hitting a glyph stroke)
        if (relLuminance(...bg) < relLuminance(...fg) * 0.5) {
          const ratio = contrastRatio(fg, bg);
          if (ratio < worst) worst = ratio;
        }
      }
    }
    if (worst < 99) {
      if (worst < minContrast) minContrast = worst;
      const req = t.fontSize >= 18 ? 3.0 : 4.5;
      if (worst < req) {
        contrastFailures.push({ text: t.text, ratio: Number(worst.toFixed(2)), required: req });
      }
    }
  }

  const out = {
    label,
    viewport,
    hOverflow: metrics.hOverflow,
    overlaps: metrics.overlaps,
    clipped: metrics.clipped,
    blurredCount: metrics.blurredCount,
    minContrast: Number(minContrast.toFixed(2)),
    contrastFailures,
  };
  console.log(`VIEW [${label}]:`, JSON.stringify(out));
  return out;
}

const viteProc = spawn(
  process.execPath,
  [path.join(uiDir, 'node_modules', 'vite', 'bin', 'vite.js'), '--host', '127.0.0.1', '--port', String(vitePort), '--strictPort'],
  { cwd: uiDir, stdio: ['ignore', 'pipe', 'pipe'] },
);
let viteLog = '';
viteProc.stdout?.on('data', (d) => (viteLog += d.toString()));
viteProc.stderr?.on('data', (d) => (viteLog += d.toString()));

let browser = null;
const consoleErrors = [];
const pageErrors = [];

try {
  await waitForVite();
  browser = await chromium.launch({
    headless: true,
    channel: 'msedge',
    args: ['--enable-webgl', '--ignore-gpu-blocklist'],
  });

  const ctx = await browser.newContext({ viewport: { width: 1100, height: 720 }, deviceScaleFactor: 1 });
  const page = await ctx.newPage();
  page.on('console', (msg) => {
    if (msg.type() === 'error') consoleErrors.push(msg.text());
  });
  page.on('pageerror', (err) => pageErrors.push(String(err)));

  // 0. First-launch auto-open 7-step Setup Guide & G8 tests
  const wizStart = Date.now();
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="setup-wizard"]');
  await sleep(300);

  const views = [];
  views.push(await inspectView(page, `wizard-step1-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-1100x720.png`));
  views.push(await inspectView(page, `wizard-step1-900`, { width: 900, height: 600 }, `ui-v2-${roundTag}-wizard-900x600.png`));

  // Walk steps 1 -> 7 and inspect Step 2, Step 3, Step 5, Step 6 (Chat apps) + Troubleshooting + Step 7 (Done)
  for (let s = 1; s < 7; s++) {
    if (s === 2) {
      await page.waitForSelector('[data-testid="wizard-step-2"]');
      views.push(await inspectView(page, `wizard-step2-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-step2-1100x720.png`));
    } else if (s === 3) {
      await page.waitForSelector('[data-testid="wizard-step-3"]');
      views.push(await inspectView(page, `wizard-step3-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-step3-1100x720.png`));
    } else if (s === 4) {
      await page.getByTestId('wizard-tone-btn').click();
      await sleep(100);
    } else if (s === 5) {
      await page.getByTestId('wizard-music-test-btn').click();
      await page.waitForSelector('[data-testid="wizard-music-pass"]');
      views.push(await inspectView(page, `wizard-step5-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-step5-1100x720.png`));
    }
    await page.getByTestId('wizard-next-btn').click();
    if (s === 5) {
      await page.waitForSelector('[data-testid="wizard-step-6"]');
      views.push(await inspectView(page, `wizard-step6-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-step6-1100x720.png`));
      await page.getByTestId('wizard-troubleshooting-toggle').click();
      await page.waitForSelector('[data-testid="wizard-troubleshooting-panel"]');
      views.push(await inspectView(page, `wizard-trouble-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-wizard-trouble-1100x720.png`));
      await page.getByTestId('wizard-troubleshooting-toggle').click();
    }
  }
  await page.waitForSelector('[data-testid="wizard-step-7"]');
  await page.getByTestId('wizard-test-setup-btn').click();
  await page.waitForSelector('[data-testid="wizard-overall-pass"]');
  const wizElapsedMs = Date.now() - wizStart;
  await page.getByTestId('wizard-finish-btn').click();
  await page.waitForSelector('[data-testid="simple-mode"]');

  // G8 broken setup check (?mockCableFormat=bad, ?mockCable=0, ?mockMic=access_denied)
  const checkBrokenWizard = async (querySuffix) => {
    await page.evaluate(() => localStorage.removeItem('banix.wizardStep'));
    await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&wizard=1&${querySuffix}`, { waitUntil: 'networkidle' });
    await page.waitForSelector('[data-testid="setup-wizard"]');
    for (let s = 1; s < 7; s++) await page.getByTestId('wizard-next-btn').click();
    await page.getByTestId('wizard-test-setup-btn').click();
    await page.waitForSelector('[data-testid="wizard-overall-fail"]');
    const visible = await page.getByTestId('wizard-overall-fail').isVisible();
    await page.getByTestId('wizard-skip-btn').click();
    return visible;
  };
  const badFormatCaught = await checkBrokenWizard('mockCableFormat=bad');
  const missingCableCaught = await checkBrokenWizard('mockCable=0');
  const deniedMicCaught = await checkBrokenWizard('mockMic=access_denied');
  console.log('G8_WIZARD:', JSON.stringify({ wizElapsedMs, badFormatCaught, missingCableCaught, deniedMicCaught }));

  // 1. Simple mode across 3 viewports
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="simple-mode"]');
  await sleep(500);

  const webglCheck = await page.evaluate(() => {
    const topoCanvas = document.querySelector('.topo-canvas');
    const orbCanvas = document.querySelector('[data-testid="voice-visualizer"] canvas');
    return {
      hasTopoCanvas: Boolean(topoCanvas),
      hasOrbCanvas: Boolean(orbCanvas),
      topoSize: topoCanvas ? [topoCanvas.width, topoCanvas.height] : null,
      mode: document.querySelector('[data-testid="mode-toggle-btn"]')?.textContent?.trim(),
    };
  });
  console.log('WEBGL_CHECK:', JSON.stringify(webglCheck));

  views.push(await inspectView(page, `simple-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-simple-1100x720.png`));
  views.push(await inspectView(page, `simple-900`, { width: 900, height: 600 }, `ui-v2-${roundTag}-simple-900x600.png`));
  views.push(await inspectView(page, `simple-1440`, { width: 1440, height: 900 }, `ui-v2-${roundTag}-simple-1440x900.png`));

  // 2. Keyboard Tab navigation & :focus-visible check in Simple mode
  await page.setViewportSize({ width: 1100, height: 720 });
  const tabTargets = [];
  for (let i = 0; i < 12; i++) {
    await page.keyboard.press('Tab');
    const active = await page.evaluate(() => {
      const el = document.activeElement;
      if (!el) return null;
      const s = getComputedStyle(el);
      return {
        tag: el.tagName,
        testId: el.getAttribute('data-testid') || '',
        outlineStyle: s.outlineStyle,
        outlineWidth: s.outlineWidth,
      };
    });
    if (active) tabTargets.push(active);
  }
  console.log('KEYBOARD_TAB_COUNT:', tabTargets.length, 'SAMPLE:', JSON.stringify(tabTargets.slice(0, 6)));

  // 3. G3 Interactive timing & Back to normal
  const clarityBtn = page.getByTestId('simple-voice-clarity');
  const beforeClarity = await clarityBtn.getAttribute('aria-pressed');
  const t0 = Date.now();
  await clarityBtn.click();
  const hasFeedbackQuick = await page.evaluate(() => {
    const el = document.querySelector('[data-testid="simple-voice-clarity"]');
    return el?.classList.contains('is-pressed') || el?.getAttribute('aria-pressed') !== null;
  });
  const feedbackMs = Date.now() - t0;
  await page.waitForFunction(
    (prev) => document.querySelector('[data-testid="simple-voice-clarity"]')?.getAttribute('aria-pressed') !== prev,
    beforeClarity,
  );
  const confirmMs = Date.now() - t0;

  await page.getByTestId('copy-cable-btn').click();
  const copiedText = (await page.getByTestId('copy-cable-btn').textContent())?.trim();

  await page.getByTestId('back-to-normal-btn').click();
  await page.waitForSelector('[data-testid="standby-card"]');
  await page.getByTestId('turn-banix-on-btn').click();
  await page.waitForSelector('[data-testid="simple-mode"]');
  console.log('G3_SIMPLE:', JSON.stringify({ hasFeedbackQuick, feedbackMs, confirmMs, copiedText }));

  // 4. For Nerds mode across 3 viewports + drag-and-drop test
  await page.getByTestId('mode-toggle-btn').click();
  await page.waitForSelector('[data-testid="channel-strip-0"]');
  await sleep(300);

  views.push(await inspectView(page, `nerds-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-nerds-1100x720.png`));
  views.push(await inspectView(page, `nerds-900`, { width: 900, height: 600 }, `ui-v2-${roundTag}-nerds-900x600.png`));
  views.push(await inspectView(page, `nerds-1440`, { width: 1440, height: 900 }, `ui-v2-${roundTag}-nerds-1440x900.png`));

  // Drag-and-drop test in For Nerds at 1440x900 (drag from session label/grip onto Game channel strip header)
  await page.locator('.session-row:nth-child(2) .session-info').dragTo(page.getByTestId('channel-strip-2'), {
    sourcePosition: { x: 20, y: 10 },
    targetPosition: { x: 40, y: 18 },
  });
  await sleep(300);
  const stripApps = await page.locator('[data-testid="channel-strip-2"]').textContent();
  const assignedBrave = Boolean(stripApps?.includes('Brave Browser'));
  console.log('DND_TEST:', JSON.stringify({ assignedBrave }));

  // Switch back to Simple for clean state, then test ?mockMic=access_denied
  await page.getByTestId('mode-toggle-btn').click();
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mockMic=access_denied`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="mic-fix-btn"]');
  await sleep(300);
  views.push(await inspectView(page, `mic-error-1100`, { width: 1100, height: 720 }, `ui-v2-${roundTag}-mic-error-1100x720.png`));

  // 5. Reject error recovery (?mock=1&skipWizard=1&mockReject=1)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mockReject=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="simple-mode"]');
  const initialSend = await page.getByTestId('simple-music-toggle').getAttribute('aria-pressed');
  await page.getByTestId('simple-music-toggle').click();
  await page.waitForSelector('[data-testid="feedback-toast"]');
  const toastText = (await page.getByTestId('feedback-toast').textContent())?.trim();
  const revertedSend = await page.getByTestId('simple-music-toggle').getAttribute('aria-pressed');
  const rejectReverted = initialSend === revertedSend;
  console.log('G3_REJECT:', JSON.stringify({ toastText, initialSend, revertedSend, reverted: rejectReverted }));

  // 6. Reduced-motion check
  const rmCtx = await browser.newContext({
    viewport: { width: 1100, height: 720 },
    reducedMotion: 'reduce',
  });
  const rmPage = await rmCtx.newPage();
  await rmPage.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1`, { waitUntil: 'networkidle' });
  await rmPage.waitForSelector('[data-testid="simple-mode"]');
  await sleep(250);
  const rmRafCount = await rmPage.evaluate(async () => {
    let ticks = 0;
    const orig = window.requestAnimationFrame;
    // Measure how many app RAFs fire by checking canvas/shader uniform isn't continuously spinning
    // Instead wrap RAF before monitoring 600ms: Note TopographicBg stops scheduling after 1st frame!
    return await new Promise((resolve) => {
      const start = performance.now();
      let c = 0;
      const hook = orig.bind(window);
      window.requestAnimationFrame = (cb) => {
        c++;
        return hook(cb);
      };
      setTimeout(() => {
        window.requestAnimationFrame = orig;
        resolve(c);
      }, 600);
    });
  });
  console.log('REDUCED_MOTION_NEW_RAFS_600MS:', rmRafCount);
  await rmCtx.close();

  // 7. G6 Idle CPU via CDP Performance Metrics over 5 seconds (Simple mode, active TopographicBg + Orb)
  const perfCtx = await browser.newContext({ viewport: { width: 1100, height: 720 }, deviceScaleFactor: 1 });
  const perfPage = await perfCtx.newPage();
  const cdp = await perfCtx.newCDPSession(perfPage);
  await cdp.send('Performance.enable');
  await perfPage.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1`, { waitUntil: 'networkidle' });
  await perfPage.waitForSelector('[data-testid="simple-mode"]');
  await sleep(1000);
  const m1 = Object.fromEntries((await cdp.send('Performance.getMetrics')).metrics.map((m) => [m.name, m.value]));
  await sleep(5000);
  const m2 = Object.fromEntries((await cdp.send('Performance.getMetrics')).metrics.map((m) => [m.name, m.value]));
  const dTask = (m2.TaskDuration || 0) - (m1.TaskDuration || 0);
  const dScript = (m2.ScriptDuration || 0) - (m1.ScriptDuration || 0);
  const mainThreadCpuPct = Number(((dTask / 5.0) * 100).toFixed(2));
  console.log('G6_IDLE_5S:', JSON.stringify({
    taskDurationSec: Number(dTask.toFixed(4)),
    scriptDurationSec: Number(dScript.toFixed(4)),
    mainThreadCpuPct,
    scriptCpuPct: Number(((dScript / 5.0) * 100).toFixed(2)),
  }));
  await perfCtx.close();

  console.log('CONSOLE_ERRORS:', consoleErrors.length, consoleErrors);
  console.log('PAGE_ERRORS:', pageErrors.length, pageErrors);

  const failedView = views.find(
    (v) => v.hOverflow > 0 || v.overlaps.length > 0 || v.blurredCount > 6 || v.contrastFailures.length > 0,
  );
  if (
    consoleErrors.length > 0 ||
    pageErrors.length > 0 ||
    failedView ||
    copiedText !== '✓ Copied' ||
    !assignedBrave ||
    !rejectReverted ||
    !badFormatCaught ||
    !missingCableCaught ||
    !deniedMicCaught ||
    wizElapsedMs > 120000 ||
    rmRafCount > 0 ||
    mainThreadCpuPct > 3.0
  ) {
    process.exitCode = 1;
  }
} finally {
  if (browser) await browser.close().catch(() => {});
  if (viteProc?.pid) killPidTree(viteProc.pid);
}
