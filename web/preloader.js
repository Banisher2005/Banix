/*!
 * Banix — Cinematic Studio Preloader Curtain
 * Zero-dependency browser script for #banix-preloader.
 * Coordinates readiness signals (WebGL shader, fonts, hero image), drives
 * equalizer bars & studio telemetry, and exposes window.BanixPreloader.replay().
 */
(function () {
  'use strict';

  var MIN_DISPLAY_MS = 850;
  var HARD_CAP_MS = 2400;
  var EXIT_TRANSITION_MS = 650;
  var LOCK_HOLD_MS = 120;
  var BG_READY_CAP_MS = 1200;
  var FONTS_READY_CAP_MS = 1200;
  var HERO_IMG_CAP_MS = 1500;

  var activeRunId = 0;
  var activeRafId = null;
  var activeTimers = [];

  function clearScheduledWork() {
    if (activeRafId !== null) {
      window.cancelAnimationFrame(activeRafId);
      activeRafId = null;
    }
    for (var i = 0; i < activeTimers.length; i++) {
      window.clearTimeout(activeTimers[i]);
    }
    activeTimers.length = 0;
  }

  function scheduleTimeout(fn, ms) {
    var id = window.setTimeout(function () {
      var idx = activeTimers.indexOf(id);
      if (idx !== -1) activeTimers.splice(idx, 1);
      fn();
    }, ms);
    activeTimers.push(id);
    return id;
  }

  function formatPct(value) {
    var clamped = Math.max(0, Math.min(100, Math.round(value)));
    if (clamped < 10) return '0' + clamped + '%';
    return clamped + '%';
  }

  function getStatusForPct(pct) {
    if (pct >= 100) return 'Signal locked';
    if (pct >= 70) return 'Syncing console preview';
    if (pct >= 35) return 'Calibrating 48 kHz routing field';
    return 'Warming acoustic shader';
  }

  function withTimeout(promise, ms) {
    return new Promise(function (resolve) {
      var settled = false;
      var timer = window.setTimeout(function () {
        if (settled) return;
        settled = true;
        resolve('timeout');
      }, ms);

      Promise.resolve(promise).then(
        function () {
          if (settled) return;
          settled = true;
          window.clearTimeout(timer);
          resolve('ok');
        },
        function () {
          if (settled) return;
          settled = true;
          window.clearTimeout(timer);
          resolve('error');
        }
      );
    });
  }

  function waitForBgShader() {
    if (window.BanixBgReady && typeof window.BanixBgReady.then === 'function') {
      return withTimeout(window.BanixBgReady, BG_READY_CAP_MS);
    }
    return Promise.resolve('skipped');
  }

  function waitForFonts() {
    if (document.fonts && document.fonts.ready && typeof document.fonts.ready.then === 'function') {
      return withTimeout(document.fonts.ready, FONTS_READY_CAP_MS);
    }
    return Promise.resolve('skipped');
  }

  function waitForHeroImage() {
    var img = document.querySelector('img[data-shot-img]');
    if (!img) return Promise.resolve('skipped');

    var imgPromise = new Promise(function (resolve) {
      function finish() {
        if (typeof img.decode === 'function') {
          img.decode().then(resolve, resolve);
        } else {
          resolve();
        }
      }

      if (img.complete) {
        if (img.naturalWidth > 0) {
          finish();
        } else {
          resolve();
        }
        return;
      }

      var done = false;
      function onDone() {
        if (done) return;
        done = true;
        img.removeEventListener('load', onDone);
        img.removeEventListener('error', onDone);
        finish();
      }

      img.addEventListener('load', onDone, { once: true });
      img.addEventListener('error', onDone, { once: true });
    });

    return withTimeout(imgPromise, HERO_IMG_CAP_MS);
  }

  function dispatchRevealed() {
    try {
      window.dispatchEvent(new CustomEvent('banix:revealed'));
    } catch (_err) {
      // Fallback for older CustomEvent implementations
      var evt = document.createEvent('Event');
      evt.initEvent('banix:revealed', false, false);
      window.dispatchEvent(evt);
    }
  }

  function getElements() {
    var root = document.getElementById('banix-preloader');
    if (!root) return null;
    var barsContainer = root.querySelector('[data-preloader-bars]');
    var bars = barsContainer ? Array.prototype.slice.call(barsContainer.querySelectorAll('.pl-bar')) : [];
    return {
      root: root,
      pctEl: root.querySelector('[data-preloader-pct]'),
      barEl: root.querySelector('[data-preloader-bar]'),
      statusEl: root.querySelector('[data-preloader-status]'),
      bars: bars
    };
  }

  function updateEqualizer(bars, elapsedSec, progressNorm, locked) {
    var count = bars.length;
    if (!count) return;

    var energy = locked ? 0.24 : 0.45 + 0.55 * Math.sin(Math.min(1, progressNorm) * Math.PI * 0.85);
    for (var i = 0; i < count; i++) {
      var bar = bars[i];
      var norm = (i + 0.5) / count;
      var centerEnv = Math.sin(norm * Math.PI);
      var envelope = 0.30 + 0.70 * Math.pow(centerEnv, 0.72);

      var wave1 = Math.sin(norm * 11.5 - elapsedSec * 6.4 + i * 0.17);
      var wave2 = Math.sin(norm * 23.0 + elapsedSec * 9.2 - i * 0.31);
      var wave3 = Math.cos(norm * 6.2 - elapsedSec * 3.8);
      var harmonic = 0.5 + 0.28 * wave1 + 0.14 * wave2 + 0.08 * wave3;

      var scaleY;
      if (locked) {
        // Settle cleanly into a calm calibrated studio silhouette
        scaleY = 0.18 + 0.22 * centerEnv;
      } else {
        scaleY = 0.14 + 0.86 * harmonic * envelope * energy;
      }
      scaleY = Math.max(0.12, Math.min(1.0, scaleY));

      var opacity = locked ? 0.55 + 0.35 * centerEnv : 0.42 + 0.58 * scaleY;
      bar.style.transform = 'scaleY(' + scaleY.toFixed(3) + ')';
      bar.style.opacity = opacity.toFixed(3);
    }
  }

  function resetEqualizer(bars) {
    for (var i = 0; i < bars.length; i++) {
      bars[i].style.transform = '';
      bars[i].style.opacity = '';
    }
  }

  function revealImmediately(els) {
    document.body.classList.add('is-loaded');
    if (els) {
      if (els.pctEl) els.pctEl.textContent = '100%';
      if (els.barEl) els.barEl.style.width = '100%';
      if (els.statusEl) els.statusEl.textContent = 'Signal locked';
      els.root.classList.remove('is-exiting');
      els.root.classList.add('is-done');
      els.root.setAttribute('aria-hidden', 'true');
      resetEqualizer(els.bars);
    }
    // Defer event slightly so sibling deferred scripts can register their listener
    scheduleTimeout(dispatchRevealed, 0);
  }

  function runPreloader(options) {
    var opts = options || {};
    var isReplay = Boolean(opts.isReplay);
    var runId = ++activeRunId;
    clearScheduledWork();

    var els = getElements();
    if (!els) {
      document.body.classList.add('is-loaded');
      scheduleTimeout(dispatchRevealed, 0);
      return;
    }

    var prefersReducedMotion =
      !isReplay &&
      window.matchMedia &&
      window.matchMedia('(prefers-reduced-motion: reduce)').matches;

    if (prefersReducedMotion) {
      revealImmediately(els);
      return;
    }

    // Prepare initial DOM state
    els.root.classList.remove('is-done', 'is-exiting');
    els.root.removeAttribute('aria-hidden');
    document.body.classList.remove('is-loaded');

    var displayedPct = 0;
    var lastRenderedInt = -1;
    var lastStatus = '';
    var startTime = window.performance ? window.performance.now() : Date.now();
    var lockTimestamp = 0;
    var exiting = false;

    // Readiness tracking
    var signals = {
      bg: false,
      fonts: false,
      hero: false
    };
    var allSignalsReady = false;
    var hardCapReached = false;

    function checkSignalsComplete() {
      if (signals.bg && signals.fonts && signals.hero) {
        allSignalsReady = true;
      }
    }

    if (isReplay) {
      // Simulated crisp telemetry cadence when replaying manually
      scheduleTimeout(function () {
        if (runId !== activeRunId) return;
        signals.bg = true;
        checkSignalsComplete();
      }, 240);
      scheduleTimeout(function () {
        if (runId !== activeRunId) return;
        signals.fonts = true;
        checkSignalsComplete();
      }, 520);
      scheduleTimeout(function () {
        if (runId !== activeRunId) return;
        signals.hero = true;
        checkSignalsComplete();
      }, 760);
    } else {
      waitForBgShader().then(function () {
        if (runId !== activeRunId) return;
        signals.bg = true;
        checkSignalsComplete();
      });
      waitForFonts().then(function () {
        if (runId !== activeRunId) return;
        signals.fonts = true;
        checkSignalsComplete();
      });
      waitForHeroImage().then(function () {
        if (runId !== activeRunId) return;
        signals.hero = true;
        checkSignalsComplete();
      });
    }

    // Hard cap guarantee: slow networks or backgrounded tabs never stall past HARD_CAP_MS
    scheduleTimeout(function () {
      if (runId !== activeRunId || exiting) return;
      hardCapReached = true;
      displayedPct = 100;
      beginExit();
    }, HARD_CAP_MS);

    function applyUI(pctVal) {
      var rounded = Math.max(0, Math.min(100, Math.round(pctVal)));
      if (rounded !== lastRenderedInt) {
        lastRenderedInt = rounded;
        if (els.pctEl) els.pctEl.textContent = formatPct(rounded);
      }
      if (els.barEl) {
        els.barEl.style.width = pctVal.toFixed(2) + '%';
      }
      var nextStatus = getStatusForPct(rounded);
      if (nextStatus !== lastStatus) {
        lastStatus = nextStatus;
        if (els.statusEl) els.statusEl.textContent = nextStatus;
      }
    }

    function beginExit() {
      if (exiting || runId !== activeRunId) return;
      exiting = true;

      // Stop equalizer animation cleanly before reveal transition
      if (activeRafId !== null) {
        window.cancelAnimationFrame(activeRafId);
        activeRafId = null;
      }

      applyUI(100);
      updateEqualizer(els.bars, 0, 1, true);

      els.root.classList.add('is-exiting');
      document.body.classList.add('is-loaded');

      scheduleTimeout(function () {
        if (runId !== activeRunId) return;
        els.root.classList.add('is-done');
        els.root.setAttribute('aria-hidden', 'true');
        resetEqualizer(els.bars);
        dispatchRevealed();
      }, EXIT_TRANSITION_MS);
    }

    applyUI(0);

    var lastTick = startTime;

    function tick(now) {
      activeRafId = null;
      if (exiting || runId !== activeRunId) return;

      var elapsed = Math.max(0, now - startTime);
      var dt = Math.min(0.05, Math.max(0.001, (now - lastTick) * 0.001));
      lastTick = now;

      // Combine real signal progress with smooth time-based pacing
      var signalScore =
        10 +
        (signals.bg ? 32 : 0) +
        (signals.fonts ? 30 : 0) +
        (signals.hero ? 28 : 0);

      var timeNorm = Math.min(1, elapsed / MIN_DISPLAY_MS);
      // Ease-out cubic curve over the minimum display window
      var easedTimePct = (1 - Math.pow(1 - timeNorm, 2.2)) * 96;

      var readyToFinish = hardCapReached || (allSignalsReady && elapsed >= MIN_DISPLAY_MS);
      var targetPct;

      if (readyToFinish) {
        targetPct = 100;
      } else {
        // Blend time pacing with real readiness signals, gently asymptotically approaching 94%
        var signalBlended = Math.min(94, signalScore * 0.62 + easedTimePct * 0.42);
        var timeFloor = Math.min(88, easedTimePct * 0.92);
        targetPct = Math.max(timeFloor, signalBlended);
      }

      if (hardCapReached && elapsed >= HARD_CAP_MS) {
        // Hard cap reached: snap promptly to 100% and exit without exceeding budget
        displayedPct = 100;
        applyUI(100);
        beginExit();
        return;
      }

      var smoothRate = readyToFinish ? 18.0 : 8.5;
      displayedPct += (targetPct - displayedPct) * (1 - Math.exp(-smoothRate * dt));

      if (readyToFinish && displayedPct >= 99.35) {
        displayedPct = 100;
      }

      applyUI(displayedPct);
      updateEqualizer(els.bars, elapsed * 0.001, displayedPct / 100, displayedPct >= 100);

      if (displayedPct >= 100) {
        if (!lockTimestamp) {
          lockTimestamp = now;
        }
        if (now - lockTimestamp >= LOCK_HOLD_MS || hardCapReached) {
          beginExit();
          return;
        }
      }

      activeRafId = window.requestAnimationFrame(tick);
    }

    activeRafId = window.requestAnimationFrame(tick);
  }

  window.BanixPreloader = {
    replay: function () {
      runPreloader({ isReplay: true });
    }
  };

  if (document.readyState === 'loading') {
    document.addEventListener(
      'DOMContentLoaded',
      function () {
        runPreloader({ isReplay: false });
      },
      { once: true }
    );
  } else {
    runPreloader({ isReplay: false });
  }
})();
