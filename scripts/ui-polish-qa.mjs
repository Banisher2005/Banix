import { chromium } from '../ui/node_modules/playwright/index.mjs';
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const repoRoot = process.cwd();
const uiDir = path.join(repoRoot, 'ui');
const evidenceDir = path.join(repoRoot, 'docs', 'EVIDENCE');
const vitePort = Number(process.env.BANIX_QA_VITE_PORT || '1422');
const roundTag = process.argv[2] || 'r1';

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
  return (Math.max(l1, l2) + 0.05) / (Math.min(l1, l2) + 0.05);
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

async function inspectView(page, label, viewport, shotName, scaleFactor = 1) {
  await page.setViewportSize(viewport);
  await sleep(280);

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
    for (const el of document.querySelectorAll('h1, h2, h3, button, .pill, .subtitle')) {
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
    let blurredCount = 0;
    let uppercaseCount = 0;
    let gradientCount = 0;
    for (const el of allEls) {
      const r = el.getBoundingClientRect();
      if (r.width === 0 || r.height === 0) continue;
      const s = getComputedStyle(el);
      if (s.backdropFilter && s.backdropFilter !== 'none') blurredCount++;
      if (s.textTransform === 'uppercase') uppercaseCount++;
      if (s.backgroundImage && (s.backgroundImage.includes('gradient') || s.backgroundImage.includes('url('))) {
        gradientCount++;
      }
    }

    let buttonArrowCount = 0;
    for (const btn of document.querySelectorAll('button, a')) {
      if ((btn.textContent || '').includes('→')) buttonArrowCount++;
    }

    const svgs = Array.from(document.querySelectorAll('svg.banix-icon'));
    const nonStdSvgCount = svgs.filter((svg) => {
      return (
        svg.getAttribute('viewBox') !== '0 0 24 24' ||
        svg.getAttribute('stroke-width') !== '1.6' ||
        svg.getAttribute('fill') !== 'none'
      );
    }).length;

    const bgChain = (startEl) => {
      const chain = [];
      let cur = startEl;
      while (cur && cur.nodeType === 1) {
        const bg = getComputedStyle(cur).backgroundColor;
        if (bg && bg !== 'transparent' && bg !== 'rgba(0, 0, 0, 0)') {
          chain.unshift(bg);
        }
        cur = cur.parentElement;
      }
      return chain;
    };

    const textSamples = [];
    const seen = new Set();
    for (const el of document.querySelectorAll('h1, h2, p, button, .pill, label, .subtitle')) {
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
        bgChain: bgChain(el),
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
      hOverflow,
      overlaps,
      clipped,
      blurredCount,
      uppercaseCount,
      gradientCount,
      buttonArrowCount,
      iconCount: svgs.length,
      nonStdSvgCount,
      textSamples,
    };
  });

  const shotPath = path.join(evidenceDir, shotName);
  await page.screenshot({ path: shotPath });

  const parseRgba = (str) => {
    const m = str.match(/rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)/);
    if (!m) return null;
    return [Number(m[1]), Number(m[2]), Number(m[3]), m[4] === undefined ? 1 : Number(m[4])];
  };

  const contrastFailures = [];
  let minContrast = 99;
  for (const t of metrics.textSamples) {
    const fg = parseRgb(t.color);
    if (!fg) continue;
    let bg = [14, 16, 20];
    for (const layer of t.bgChain || []) {
      const rgba = parseRgba(layer);
      if (!rgba) continue;
      const a = rgba[3];
      bg = [
        rgba[0] * a + bg[0] * (1 - a),
        rgba[1] * a + bg[1] * (1 - a),
        rgba[2] * a + bg[2] * (1 - a),
      ];
    }
    const effective = contrastRatio(fg, bg);
    if (effective > 0 && effective < 99) {
      if (effective < minContrast) minContrast = effective;
      const req = t.fontSize >= 18 ? 3.0 : 4.5;
      if (effective < req) {
        contrastFailures.push({ text: t.text, ratio: Number(effective.toFixed(2)), required: req });
      }
    }
  }

  const out = {
    label,
    viewport,
    scaleFactor,
    hOverflow: metrics.hOverflow,
    overlaps: metrics.overlaps,
    clipped: metrics.clipped,
    blurredCount: metrics.blurredCount,
    uppercaseCount: metrics.uppercaseCount,
    gradientCount: metrics.gradientCount,
    buttonArrowCount: metrics.buttonArrowCount,
    iconCount: metrics.iconCount,
    nonStdSvgCount: metrics.nonStdSvgCount,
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
  browser = await chromium.launch({ headless: true, channel: 'msedge' });

  const ctx = await browser.newContext({ viewport: { width: 1280, height: 800 }, deviceScaleFactor: 1 });
  const page = await ctx.newPage();
  page.on('console', (msg) => {
    if (msg.type() === 'error') consoleErrors.push(msg.text());
  });
  page.on('pageerror', (err) => pageErrors.push(String(err)));

  const prefix = roundTag === 'final' ? 'ui-final' : `ui-${roundTag}`;
  const views = [];

  // 1. Wizard state (1280x800 + 1024x680)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="setup-wizard"]');
  views.push(await inspectView(page, 'wizard-1280x800', { width: 1280, height: 800 }, `${prefix}-wizard.png`));
  views.push(await inspectView(page, 'wizard-1024x680', { width: 1024, height: 680 }, `${prefix}-wizard-1024x680.png`));

  // 2. Normal state: Simple default (1280x800 & 1024x680)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="simple-mode"]');
  await sleep(300);
  views.push(await inspectView(page, 'simple-1280x800', { width: 1280, height: 800 }, `${prefix}-simple-1280x800.png`));
  views.push(await inspectView(page, 'simple-1024x680', { width: 1024, height: 680 }, `${prefix}-simple-1024x680.png`));

  // 3. Normal state: For nerds (1280x800 & 1024x680) + verify meter segments & fader ticks
  await page.getByTestId('mode-toggle-btn').click();
  await page.waitForSelector('[data-testid="channel-strip-0"]');
  await page.getByRole('button', { name: 'Advanced' }).click();
  await sleep(300);
  views.push(await inspectView(page, 'nerds-1280x800', { width: 1280, height: 800 }, `${prefix}-1280x800.png`));
  views.push(await inspectView(page, 'nerds-1024x680', { width: 1024, height: 680 }, `${prefix}-1024x680.png`));

  // Check meters + calibrated ticks + keyboard fader response
  const hwCheck = await page.evaluate(() => {
    const segs = document.querySelectorAll('[data-testid="channel-strip-0"] .vu-meter .seg').length;
    const ticks = document.querySelectorAll('[data-testid="channel-strip-0"] .scale-col .tick-lbl').length;
    return { segs, ticks };
  });
  await page.locator('[data-testid="channel-strip-0"] input.studio-fader-v').focus();
  await page.keyboard.press('PageUp');
  const gainAfterPageUp = await page.locator('[data-testid="channel-strip-0"] .db').textContent();
  await page.keyboard.press('0');
  const gainAfterZero = await page.locator('[data-testid="channel-strip-0"] .db').textContent();
  console.log('HW_CONTROLS:', JSON.stringify({ hwCheck, gainAfterPageUp, gainAfterZero }));

  // Light theme capture (For nerds with Advanced Mic drawer)
  await page.getByRole('button', { name: 'Light theme' }).click();
  await sleep(200);
  views.push(await inspectView(page, 'light-1280x800', { width: 1280, height: 800 }, `${prefix}-light-advanced.png`));
  await page.getByRole('button', { name: 'Dark theme' }).click();
  await page.getByTestId('mode-toggle-btn').click();

  // 4. Empty state (no running apps / no sessions in both modes)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mockEmptyApps=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="simple-music-empty"]');
  views.push(await inspectView(page, 'empty-simple-1280x800', { width: 1280, height: 800 }, `${prefix}-empty-simple.png`));
  await page.getByTestId('mode-toggle-btn').click();
  await page.waitForSelector('[data-testid="empty-sessions-state"]');
  views.push(await inspectView(page, 'empty-nerds-1280x800', { width: 1280, height: 800 }, `${prefix}-empty-nerds.png`));

  // 5. Device unplugged state (For nerds unplugged banner + Outputs tag)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mode=nerds&mockUnplugged=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="unplugged-banner"]');
  views.push(await inspectView(page, 'unplugged-1280x800', { width: 1280, height: 800 }, `${prefix}-unplugged.png`));

  // 6. Engine off state
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mockOffline=1`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="offline-panel"]');
  views.push(await inspectView(page, 'engine-off-1280x800', { width: 1280, height: 800 }, `${prefix}-engine-off.png`));

  // 7. Error state (mic access_denied in Simple mode + For nerds)
  await page.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mode=simple&mockMic=access_denied`, { waitUntil: 'networkidle' });
  await page.waitForSelector('[data-testid="mic-fix-btn"]');
  views.push(await inspectView(page, 'error-simple-1280x800', { width: 1280, height: 800 }, `${prefix}-error.png`));

  // 8. 150% DPI scaling check (deviceScaleFactor: 1.5 across 1280x800 & 1024x680 physical / CSS viewports)
  const dpiCtx = await browser.newContext({ viewport: { width: 1024, height: 680 }, deviceScaleFactor: 1.5 });
  const dpiPage = await dpiCtx.newPage();
  await dpiPage.goto(`http://127.0.0.1:${vitePort}/?mock=1&skipWizard=1&mode=simple`, { waitUntil: 'networkidle' });
  await dpiPage.waitForSelector('[data-testid="simple-mode"]');
  views.push(await inspectView(dpiPage, 'dpi150-simple-1024x680', { width: 1024, height: 680 }, `${prefix}-dpi150-simple.png`, 1.5));
  await dpiPage.getByTestId('mode-toggle-btn').click();
  await dpiPage.waitForSelector('[data-testid="channel-strip-0"]');
  views.push(await inspectView(dpiPage, 'dpi150-nerds-1024x680', { width: 1024, height: 680 }, `${prefix}-dpi150-nerds.png`, 1.5));
  await dpiCtx.close();

  console.log('CONSOLE_ERRORS:', consoleErrors.length, consoleErrors);
  console.log('PAGE_ERRORS:', pageErrors.length, pageErrors);

  const failedView = views.find(
    (v) =>
      v.hOverflow > 0 ||
      v.overlaps.length > 0 ||
      v.clipped.length > 0 ||
      v.blurredCount > 0 ||
      v.uppercaseCount > 0 ||
      v.gradientCount > 0 ||
      v.buttonArrowCount > 0 ||
      v.nonStdSvgCount > 0 ||
      v.contrastFailures.length > 0,
  );
  if (
    consoleErrors.length > 0 ||
    pageErrors.length > 0 ||
    failedView ||
    hwCheck.segs !== 20 ||
    hwCheck.ticks !== 8 ||
    !gainAfterPageUp?.includes('+6.0') ||
    !gainAfterZero?.includes('0.0')
  ) {
    console.error('POLISH QA FAILED:', JSON.stringify({ failedView, hwCheck, gainAfterPageUp, gainAfterZero }));
    process.exitCode = 1;
  }
} finally {
  if (browser) await browser.close().catch(() => {});
  if (viteProc?.pid) killPidTree(viteProc.pid);
}
