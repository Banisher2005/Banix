(() => {
  'use strict';

  const overlay = document.getElementById('banix-preloader');
  const scopeCanvas = document.getElementById('preloader-scope');
  const pctEl = document.getElementById('preloader-pct');
  const statusEl = document.getElementById('preloader-status');

  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  function revealImmediately() {
    if (overlay) {
      overlay.classList.add('is-hidden');
      overlay.setAttribute('aria-hidden', 'true');
      overlay.remove();
    }
    document.documentElement.classList.remove('is-preloading');
    document.body.classList.add('is-revealed');
    window.dispatchEvent(new CustomEvent('banix:revealed'));
  }

  if (!overlay || REDUCED_MOTION) {
    revealImmediately();
    return;
  }

  document.documentElement.classList.add('is-preloading');

  const MIN_MS = 760;
  const MAX_MS = 2000;
  const startTime = performance.now();

  let bgDone = false;
  let fontsDone = false;
  let finishing = false;
  let rafId = 0;

  // Wait on background canvas readiness and webfont readiness
  const bgPromise = window.BanixBgReady instanceof Promise ? window.BanixBgReady : Promise.resolve();
  bgPromise.then(() => {
    bgDone = true;
  });

  if (document.fonts && document.fonts.ready) {
    document.fonts.ready.then(() => {
      fontsDone = true;
    });
  } else {
    fontsDone = true;
  }

  // Setup crisp HiDPI oscilloscope calibration canvas
  const ctx = scopeCanvas && scopeCanvas.getContext ? scopeCanvas.getContext('2d') : null;
  let sw = 240;
  let sh = 56;
  if (ctx && scopeCanvas) {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    sw = scopeCanvas.clientWidth || 240;
    sh = scopeCanvas.clientHeight || 56;
    scopeCanvas.width = Math.round(sw * dpr);
    scopeCanvas.height = Math.round(sh * dpr);
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  function drawCalibrationScope(progress, elapsedSec) {
    if (!ctx) return;

    ctx.fillStyle = '#090a0d';
    ctx.fillRect(0, 0, sw, sh);

    const midY = sh / 2;

    // Fine zero-axis reticle & quarter ticks
    ctx.strokeStyle = '#262932';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(0, Math.round(midY) + 0.5);
    ctx.lineTo(sw, Math.round(midY) + 0.5);
    for (let i = 1; i < 4; i++) {
      const tx = Math.round((sw / 4) * i) + 0.5;
      ctx.moveTo(tx, midY - 4);
      ctx.lineTo(tx, midY + 4);
    }
    ctx.stroke();

    // As progress goes 0 -> 1, two out-of-phase traces converge into clean phase lock
    const phaseGap = (1 - progress) * 2.15;
    const amp = 15 * (0.45 + 0.55 * Math.sin(Math.min(1, progress) * Math.PI * 0.5));
    const samples = 120;

    // Secondary trace (converging)
    ctx.strokeStyle = 'rgba(152, 157, 168, 0.55)';
    ctx.lineWidth = 1.25;
    ctx.beginPath();
    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * sw;
      const windowEnv = Math.sin(u * Math.PI);
      const y = midY + Math.sin(u * Math.PI * 4 - elapsedSec * 7.5 + phaseGap) * amp * windowEnv;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();

    // Primary trace (signal vermilion locking to warm green/white at 100%)
    ctx.strokeStyle = progress >= 0.99 ? '#22c57e' : '#e85d2a';
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * sw;
      const windowEnv = Math.sin(u * Math.PI);
      const y = midY + Math.sin(u * Math.PI * 4 - elapsedSec * 7.5) * amp * windowEnv;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();
  }

  function finishPreloader() {
    if (finishing) return;
    finishing = true;
    cancelAnimationFrame(rafId);

    if (pctEl) pctEl.textContent = '100%';
    if (statusEl) statusEl.textContent = '48.0 kHz clock locked';
    drawCalibrationScope(1, (performance.now() - startTime) * 0.001);

    setTimeout(() => {
      document.documentElement.classList.remove('is-preloading');
      document.body.classList.add('is-revealed');
      overlay.classList.add('is-lifting');
      overlay.setAttribute('aria-hidden', 'true');
      window.dispatchEvent(new CustomEvent('banix:revealed'));

      setTimeout(() => {
        if (overlay.parentNode) overlay.remove();
      }, 480);
    }, 110);
  }

  function tick(now) {
    if (finishing) return;
    const elapsed = now - startTime;
    const elapsedSec = elapsed * 0.001;

    const ready = bgDone && fontsDone;
    let progress;
    if (ready) {
      progress = Math.min(1, elapsed / MIN_MS);
    } else {
      // Smoothly approach 88% while waiting on assets/fonts
      const raw = elapsed / MAX_MS;
      progress = Math.min(0.88, 1 - Math.pow(1 - Math.min(1, raw), 2.2));
    }

    const pct = Math.min(99, Math.floor(progress * 100));
    if (pctEl) pctEl.textContent = `${String(pct).padStart(2, '0')}%`;
    if (statusEl) {
      statusEl.textContent = progress > 0.65 ? 'Syncing audio canvas' : 'Calibrating 48.0 kHz deck';
    }

    drawCalibrationScope(progress, elapsedSec);

    if ((ready && elapsed >= MIN_MS) || elapsed >= MAX_MS) {
      finishPreloader();
      return;
    }

    rafId = requestAnimationFrame(tick);
  }

  rafId = requestAnimationFrame(tick);
})();
