(() => {
  'use strict';

  const overlay = document.getElementById('banix-preloader');
  const eqContainer = document.getElementById('preloader-eq');
  const pctEl = document.getElementById('preloader-pct');
  const statusEl = document.getElementById('preloader-status');
  const progressFill = document.getElementById('preloader-progress-fill');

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

  // Build 24 luminous equalizer bars transitioning Indigo (#6366f1) -> Cyan (#38bdf8) -> Emerald (#10b981)
  const BAR_COUNT = 24;
  const bars = [];
  if (eqContainer) {
    const frag = document.createDocumentFragment();
    for (let i = 0; i < BAR_COUNT; i++) {
      const t = i / (BAR_COUNT - 1);
      // Smooth piecewise RGB interpolation matching Banix squircle icon
      let r;
      let g;
      let b;
      if (t < 0.5) {
        const k = t * 2;
        r = Math.round(99 + (56 - 99) * k);
        g = Math.round(102 + (189 - 102) * k);
        b = Math.round(241 + (248 - 241) * k);
      } else {
        const k = (t - 0.5) * 2;
        r = Math.round(56 + (16 - 56) * k);
        g = Math.round(189 + (185 - 189) * k);
        b = Math.round(248 + (129 - 248) * k);
      }

      const bar = document.createElement('span');
      bar.className = 'preloader-eq-bar';
      bar.style.setProperty('--bar-color', `rgb(${r}, ${g}, ${b})`);
      bar.style.setProperty('--bar-glow', `rgba(${r}, ${g}, ${b}, 0.55)`);
      frag.appendChild(bar);
      bars.push(bar);
    }
    eqContainer.innerHTML = '';
    eqContainer.appendChild(frag);
  }

  const MIN_MS = 820;
  const MAX_MS = 2200;
  const startTime = performance.now();

  let bgDone = false;
  let fontsDone = false;
  let finishing = false;
  let rafId = 0;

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

  function updateEqualizer(progress, elapsedSec, locked) {
    if (!bars.length) return;
    for (let i = 0; i < BAR_COUNT; i++) {
      const u = i / (BAR_COUNT - 1);
      // Bell-shaped harmonic envelope so center bars feel energetic and edges taper gracefully
      const arch = Math.sin(u * Math.PI);
      const env = 0.28 + 0.72 * Math.pow(arch, 0.75);

      let h;
      if (locked) {
        // Balanced studio lock-in chord shape
        h = 0.34 + 0.58 * env * (0.78 + 0.22 * Math.cos((u - 0.5) * Math.PI * 3));
      } else {
        const wave1 = Math.sin(u * Math.PI * 3.4 - elapsedSec * 6.8);
        const wave2 = Math.sin(u * Math.PI * 6.2 + elapsedSec * 4.4);
        const wave3 = Math.cos(u * Math.PI * 1.8 - elapsedSec * 2.9);
        const combined = 0.52 + 0.28 * wave1 + 0.14 * wave2 + 0.06 * wave3;
        const energyRamp = 0.4 + 0.6 * Math.min(1, progress * 1.15);
        h = Math.max(0.14, Math.min(1, combined * env * energyRamp + 0.1));
      }

      const bar = bars[i];
      bar.style.transform = `scaleY(${h.toFixed(3)})`;
      bar.style.opacity = (0.45 + h * 0.55).toFixed(3);
    }
  }

  function finishPreloader() {
    if (finishing) return;
    finishing = true;
    cancelAnimationFrame(rafId);

    if (pctEl) pctEl.textContent = '100%';
    if (statusEl) statusEl.textContent = 'Console ready';
    if (progressFill) progressFill.style.transform = 'scaleX(1)';
    overlay.classList.add('is-locked');
    updateEqualizer(1, (performance.now() - startTime) * 0.001, true);

    setTimeout(() => {
      document.documentElement.classList.remove('is-preloading');
      document.body.classList.add('is-revealed');
      overlay.classList.add('is-lifting');
      overlay.setAttribute('aria-hidden', 'true');
      window.dispatchEvent(new CustomEvent('banix:revealed'));

      setTimeout(() => {
        if (overlay.parentNode) overlay.remove();
      }, 620);
    }, 150);
  }

  function tick(now) {
    if (finishing) return;
    const elapsed = now - startTime;
    const elapsedSec = elapsed * 0.001;
    const ready = bgDone && fontsDone;

    let progress;
    if (ready) {
      const linear = Math.min(1, elapsed / MIN_MS);
      // Smooth ease-out cubic progression
      progress = 1 - Math.pow(1 - linear, 2.2);
    } else {
      const raw = Math.min(1, elapsed / MAX_MS);
      progress = Math.min(0.88, 1 - Math.pow(1 - raw, 2.1));
    }

    const pct = Math.min(99, Math.floor(progress * 100));
    if (pctEl) pctEl.textContent = `${String(pct).padStart(2, '0')}%`;
    if (progressFill) progressFill.style.transform = `scaleX(${Math.max(0.04, progress).toFixed(3)})`;

    if (statusEl) {
      if (progress < 0.4) {
        statusEl.textContent = 'Warming WebGL shader';
      } else if (progress < 0.86) {
        statusEl.textContent = 'Locking 48.0 kHz clock';
      } else {
        statusEl.textContent = 'Console ready';
      }
    }

    updateEqualizer(progress, elapsedSec, false);

    if ((ready && elapsed >= MIN_MS) || elapsed >= MAX_MS) {
      finishPreloader();
      return;
    }

    rafId = requestAnimationFrame(tick);
  }

  rafId = requestAnimationFrame(tick);
})();
