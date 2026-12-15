(() => {
  'use strict';

  const canvas = document.getElementById('bg-shader-canvas');
  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  // Shared lightweight signal bus read by background canvas and written by app.js simulator
  window.BanixAudioBus = window.BanixAudioBus || {
    energy: 0.18,
    talking: 0,
    phaseOffsetNorm: 0.32,
    demoPlaying: false,
    scenario: 'outputs',
  };

  let resolveReady;
  window.BanixBgReady = new Promise((resolve) => {
    resolveReady = resolve;
  });

  if (!canvas || !canvas.getContext) {
    resolveReady();
    return;
  }

  const ctx = canvas.getContext('2d', { alpha: false });
  if (!ctx) {
    resolveReady();
    return;
  }

  let width = 0;
  let height = 0;
  let dpr = 1;
  let rafId = 0;
  let startTime = performance.now();
  let paused = false;
  let readyResolved = false;

  // Smooth followers so background reacts gently without jitter
  let smoothEnergy = 0.18;
  let smoothTalk = 0;
  let smoothPhase = 0.32;

  const GROUND = '#0e0f12';

  function resize() {
    dpr = Math.min(window.devicePixelRatio || 1, 2);
    width = window.innerWidth;
    height = window.innerHeight;
    canvas.width = Math.max(1, Math.floor(width * dpr));
    canvas.height = Math.max(1, Math.floor(height * dpr));
    canvas.style.width = `${width}px`;
    canvas.style.height = `${height}px`;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  function drawCalibrationReticle() {
    // Subtle instrument tick lines anchored near top & horizontal center — never a busy grid
    const centerY = Math.round(height * 0.44) + 0.5;
    ctx.strokeStyle = 'rgba(241, 239, 233, 0.032)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(0, centerY);
    ctx.lineTo(width, centerY);
    ctx.stroke();

    // Fine vertical calibration ticks along the axis
    const step = width < 768 ? 64 : 96;
    ctx.strokeStyle = 'rgba(241, 239, 233, 0.045)';
    ctx.beginPath();
    for (let x = step; x < width; x += step) {
      const major = (x / step) % 4 === 0;
      const tickH = major ? 7 : 3;
      ctx.moveTo(x + 0.5, centerY - tickH);
      ctx.lineTo(x + 0.5, centerY + tickH);
    }
    ctx.stroke();
  }

  function drawPhaseTrace(t, baseY, amp, freq, speed, phaseShift, color, lineWidth) {
    const samples = Math.min(220, Math.max(90, Math.floor(width / 8)));
    ctx.strokeStyle = color;
    ctx.lineWidth = lineWidth;
    ctx.beginPath();

    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * width;
      // Gentle Hanning-like envelope so traces taper quietly toward viewport edges
      const edgeFade = Math.sin(u * Math.PI);
      const env = 0.25 + 0.75 * edgeFade * edgeFade;

      const wave =
        Math.sin(u * Math.PI * freq + t * speed + phaseShift) * 0.62 +
        Math.sin(u * Math.PI * (freq * 2.03) - t * (speed * 0.65) + phaseShift * 1.4) * 0.26 +
        Math.cos(u * Math.PI * (freq * 0.5) + t * (speed * 0.35)) * 0.12;

      const y = baseY + wave * amp * env;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();
  }

  function renderFrame(now) {
    const t = REDUCED_MOTION ? 0 : (now - startTime) * 0.001;
    const bus = window.BanixAudioBus;

    const targetEnergy = bus && typeof bus.energy === 'number' ? bus.energy : 0.18;
    const targetTalk = bus && typeof bus.talking === 'number' ? bus.talking : 0;
    const targetPhase = bus && typeof bus.phaseOffsetNorm === 'number' ? bus.phaseOffsetNorm : 0.32;

    smoothEnergy += (targetEnergy - smoothEnergy) * 0.08;
    smoothTalk += (targetTalk - smoothTalk) * 0.12;
    smoothPhase += (targetPhase - smoothPhase) * 0.08;

    // Matte studio carbon fill
    ctx.fillStyle = GROUND;
    ctx.fillRect(0, 0, width, height);

    drawCalibrationReticle();

    const baseY = height * 0.44;
    const ampScale = (height < 700 ? 18 : 26) * (0.65 + smoothEnergy * 0.95 + smoothTalk * 0.45);
    const phaseLag = smoothPhase * 1.35;

    // Reference graphite channel trace
    drawPhaseTrace(
      t,
      baseY,
      ampScale * 0.9,
      3.0,
      0.55,
      0,
      'rgba(152, 157, 168, 0.09)',
      1.1,
    );

    // Secondary delayed channel trace (visibly shifts with sync offset)
    drawPhaseTrace(
      t,
      baseY + 2,
      ampScale * 0.72,
      3.0,
      0.55,
      phaseLag,
      'rgba(152, 157, 168, 0.055)',
      1.0,
    );

    // Subtle vermilion accent harmonic when audio demo or voice activity is present
    const accentAlpha = 0.045 + smoothEnergy * 0.07 + smoothTalk * 0.11;
    drawPhaseTrace(
      t,
      baseY,
      ampScale * (0.45 + smoothTalk * 0.5),
      4.5,
      0.8,
      phaseLag * 0.5,
      `rgba(232, 93, 42, ${Math.min(0.24, accentAlpha).toFixed(3)})`,
      1.15,
    );

    // Lower quiet sub-harmonic trace near bottom
    drawPhaseTrace(
      t,
      height * 0.82,
      ampScale * 0.45,
      2.2,
      0.35,
      1.2,
      'rgba(152, 157, 168, 0.045)',
      1.0,
    );

    if (!readyResolved) {
      readyResolved = true;
      resolveReady();
    }

    if (!REDUCED_MOTION && !paused) {
      rafId = requestAnimationFrame(renderFrame);
    }
  }

  resize();
  renderFrame(performance.now());

  let resizeTimer = null;
  window.addEventListener('resize', () => {
    if (resizeTimer) clearTimeout(resizeTimer);
    resizeTimer = setTimeout(() => {
      resize();
      if (REDUCED_MOTION) renderFrame(performance.now());
    }, 100);
  });

  document.addEventListener('visibilitychange', () => {
    paused = document.hidden;
    if (!paused && !REDUCED_MOTION) {
      cancelAnimationFrame(rafId);
      rafId = requestAnimationFrame(renderFrame);
    } else if (paused) {
      cancelAnimationFrame(rafId);
    }
  });
})();
