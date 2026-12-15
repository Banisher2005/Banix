(() => {
  'use strict';

  const REPO_SLUG = 'Banisher2005/Banix';
  const FALLBACK_VERSION = 'v0.5.0';
  const BT_LATENCY_MS = 160;
  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  const COARSE_POINTER =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(pointer: coarse)').matches;

  function pulseShader(amount = 0.55) {
    if (window.BanixAudioBus) {
      window.BanixAudioBus.boost = Math.min(1.2, Math.max(window.BanixAudioBus.boost || 0, amount));
    }
  }

  function syncRangeFill(input) {
    if (!input) return;
    const min = Number(input.min || 0);
    const max = Number(input.max || 100);
    const val = Number(input.value || 0);
    const pct = max > min ? ((val - min) / (max - min)) * 100 : 0;
    input.style.setProperty('--range-pct', `${Math.max(0, Math.min(100, pct)).toFixed(2)}%`);
  }

  // =========================================================================
  // SIMULATOR STATE
  // =========================================================================
  const state = {
    scenario: 'outputs',
    demoPlaying: false,

    // Scenario 1: Multi-Output (Movie Night)
    masterVol: 82,
    masterMuted: false,
    syncDelayMs: 40,
    devices: {
      'nord-buds': { on: true, vol: 85, muted: false, isBluetooth: true, winLow: false },
      'desk-speakers': { on: true, vol: 80, muted: false, isBluetooth: false, winLow: true },
      'hyperx-cloud': { on: false, vol: 75, muted: false, isBluetooth: false, winLow: false },
      'lg-hdmi': { on: false, vol: 65, muted: false, isBluetooth: false, winLow: false },
    },

    // Scenario 2: Valorant Lobby (App -> Mic)
    rnnoise: true,
    micMuted: false,
    talking: false,
    autoDuckOn: true,
    duckDb: -10,
    apps: {
      spotify: { live: true, vol: 72, isVoiceApp: false },
      youtube: { live: false, vol: 65, isVoiceApp: false },
      soundpad: { live: false, vol: 85, isVoiceApp: false },
      discord: { live: false, vol: 50, isVoiceApp: true },
    },

    // Scenario 3: For Nerds (Mix-Minus Studio)
    channels: {
      mic: { db: 0.0, solo: false, mute: false, buses: { A1: false, A2: false, A3: false, B1: true }, b1Locked: false },
      system: { db: -2.0, solo: false, mute: false, buses: { A1: true, A2: true, A3: false, B1: false }, b1Locked: false },
      game: { db: 0.0, solo: false, mute: false, buses: { A1: true, A2: true, A3: true, B1: false }, b1Locked: false },
      chat: { db: -1.5, solo: false, mute: false, buses: { A1: true, A2: false, A3: true, B1: false }, b1Locked: true },
      media: { db: -4.5, solo: false, mute: false, buses: { A1: true, A2: true, A3: false, B1: true }, b1Locked: false },
    },
  };

  // =========================================================================
  // REAL WEB AUDIO API DEMO SYNTHESIZER (Muted until user clicks "Listen to demo")
  // =========================================================================
  class BanixDemoAudio {
    constructor() {
      this.ctx = null;
      this.isRunning = false;
      this.stepTimer = null;
      this.stepIndex = 0;

      this.musicBus = null;
      this.btDelay = null;
      this.btGain = null;
      this.wiredDelay = null;
      this.wiredGain = null;
      this.duckGain = null;
      this.voiceGain = null;
      this.masterGain = null;
    }

    initGraph() {
      if (this.ctx) return;
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return;

      this.ctx = new AudioCtx();

      this.musicBus = this.ctx.createGain();
      this.musicBus.gain.value = 0.62;

      this.duckGain = this.ctx.createGain();
      this.duckGain.gain.value = 1.0;

      // Dual-tap delay demo: Bluetooth fixed 160 ms vs Wired variable 0-500 ms
      this.btDelay = this.ctx.createDelay(0.6);
      this.btDelay.delayTime.value = BT_LATENCY_MS / 1000;
      this.btGain = this.ctx.createGain();
      this.btGain.gain.value = 0.52;

      this.wiredDelay = this.ctx.createDelay(0.6);
      this.wiredDelay.delayTime.value = state.syncDelayMs / 1000;
      this.wiredGain = this.ctx.createGain();
      this.wiredGain.gain.value = 0.08;

      this.voiceGain = this.ctx.createGain();
      this.voiceGain.gain.value = 0.0;

      this.masterGain = this.ctx.createGain();
      this.masterGain.gain.value = 0.28;

      // Warm studio low-pass filter for pleasant Rhodes-like timbre
      const filter = this.ctx.createBiquadFilter();
      filter.type = 'lowpass';
      filter.frequency.value = 1750;
      filter.Q.value = 0.7;

      this.musicBus.connect(filter);
      filter.connect(this.duckGain);

      this.duckGain.connect(this.btDelay);
      this.btDelay.connect(this.btGain);
      this.btGain.connect(this.masterGain);

      this.duckGain.connect(this.wiredDelay);
      this.wiredDelay.connect(this.wiredGain);
      this.wiredGain.connect(this.masterGain);

      this.voiceGain.connect(this.masterGain);
      this.masterGain.connect(this.ctx.destination);
    }

    async start() {
      this.initGraph();
      if (!this.ctx) return false;

      if (this.ctx.state === 'suspended') {
        try {
          await this.ctx.resume();
        } catch {
          return false;
        }
      }

      if (this.stepTimer) {
        clearInterval(this.stepTimer);
        this.stepTimer = null;
      }

      this.isRunning = true;
      this.stepIndex = 0;
      this.syncParameters();
      this.triggerBeat();
      this.stepTimer = window.setInterval(() => this.triggerBeat(), 680);
      return true;
    }

    stop() {
      this.isRunning = false;
      if (this.stepTimer) {
        clearInterval(this.stepTimer);
        this.stepTimer = null;
      }
      if (this.ctx && this.masterGain) {
        const now = this.ctx.currentTime;
        this.masterGain.gain.setTargetAtTime(0.0001, now, 0.04);
      }
    }

    triggerBeat() {
      if (!this.isRunning || !this.ctx) return;
      const now = this.ctx.currentTime;

      // Warm lo-fi 4-chord progression: Fmaj7 -> Em7 -> Dm7 -> Cmaj7
      const chords = [
        [174.61, 220.0, 261.63, 329.63],
        [164.81, 196.0, 246.94, 293.66],
        [146.83, 174.61, 220.0, 261.63],
        [130.81, 164.81, 196.0, 246.94],
      ];

      const beat = this.stepIndex % 8;
      const chord = chords[Math.floor(beat / 2) % chords.length];

      if (beat % 2 === 0) {
        pulseShader(0.45);
        chord.forEach((freq, i) => {
          const osc = this.ctx.createOscillator();
          const g = this.ctx.createGain();
          osc.type = i === 0 ? 'triangle' : 'sine';
          osc.frequency.setValueAtTime(freq, now);

          g.gain.setValueAtTime(0.0001, now);
          g.gain.linearRampToValueAtTime(0.085, now + 0.025);
          g.gain.exponentialRampToValueAtTime(0.001, now + 1.25);

          osc.connect(g);
          g.connect(this.musicBus);
          osc.start(now);
          osc.stop(now + 1.3);
        });
      }

      // Crisp kick/percussion pulse so Bluetooth vs Wired sync delay alignment is immediately audible
      const percOsc = this.ctx.createOscillator();
      const percGain = this.ctx.createGain();
      percOsc.type = 'sine';
      const isDownbeat = beat % 2 === 0;
      percOsc.frequency.setValueAtTime(isDownbeat ? 155 : 220, now);
      percOsc.frequency.exponentialRampToValueAtTime(isDownbeat ? 52 : 120, now + 0.09);

      percGain.gain.setValueAtTime(0.0001, now);
      percGain.gain.linearRampToValueAtTime(isDownbeat ? 0.24 : 0.1, now + 0.006);
      percGain.gain.exponentialRampToValueAtTime(0.0008, now + 0.14);

      percOsc.connect(percGain);
      percGain.connect(this.musicBus);
      percOsc.start(now);
      percOsc.stop(now + 0.16);

      // Simulated voice cadence pulse when talking in Scenario 2
      if (state.scenario === 'mic-apps' && state.talking && !state.micMuted) {
        const vOsc = this.ctx.createOscillator();
        const vFilter = this.ctx.createBiquadFilter();
        const vEnv = this.ctx.createGain();

        vOsc.type = 'sawtooth';
        const pitch = 135 + ((this.stepIndex * 19) % 35);
        vOsc.frequency.setValueAtTime(pitch, now);
        vOsc.frequency.linearRampToValueAtTime(pitch * 0.92, now + 0.28);

        vFilter.type = 'bandpass';
        vFilter.frequency.setValueAtTime(620 + ((this.stepIndex * 90) % 260), now);
        vFilter.Q.value = 3.2;

        vEnv.gain.setValueAtTime(0.0001, now);
        vEnv.gain.linearRampToValueAtTime(0.14, now + 0.03);
        vEnv.gain.exponentialRampToValueAtTime(0.001, now + 0.34);

        vOsc.connect(vFilter);
        vFilter.connect(vEnv);
        vEnv.connect(this.voiceGain);
        vOsc.start(now);
        vOsc.stop(now + 0.36);
      }

      this.stepIndex += 1;
    }

    syncParameters() {
      if (!this.isRunning || !this.ctx) return;
      const now = this.ctx.currentTime;

      if (state.scenario === 'outputs') {
        const masterScale = state.masterMuted ? 0 : state.masterVol / 100;
        const btDev = state.devices['nord-buds'];
        const btLevel = btDev.on && !btDev.muted ? (btDev.vol / 100) * 0.65 : 0;

        let wiredSum = 0;
        ['desk-speakers', 'hyperx-cloud', 'lg-hdmi'].forEach((id) => {
          const d = state.devices[id];
          if (d.on && !d.muted) {
            const winFactor = d.winLow ? 0.04 : 1.0;
            wiredSum += (d.vol / 100) * winFactor;
          }
        });
        const wiredLevel = Math.min(0.85, wiredSum * 0.55);

        this.btDelay.delayTime.setTargetAtTime(BT_LATENCY_MS / 1000, now, 0.03);
        this.wiredDelay.delayTime.setTargetAtTime(state.syncDelayMs / 1000, now, 0.025);
        this.btGain.gain.setTargetAtTime(btLevel, now, 0.04);
        this.wiredGain.gain.setTargetAtTime(wiredLevel, now, 0.04);
        this.duckGain.gain.setTargetAtTime(1.0, now, 0.05);
        this.voiceGain.gain.setTargetAtTime(0.0, now, 0.04);
        this.masterGain.gain.setTargetAtTime(masterScale * 0.36, now, 0.04);
      } else if (state.scenario === 'mic-apps') {
        let appLevel = 0;
        Object.values(state.apps).forEach((app) => {
          if (app.live) appLevel += (app.vol / 100) * 0.55;
        });
        appLevel = Math.min(0.9, appLevel);

        let duckScale = 1.0;
        if (state.talking && !state.micMuted && state.autoDuckOn) {
          duckScale = Math.pow(10, state.duckDb / 20);
        }

        this.btDelay.delayTime.setTargetAtTime(0.005, now, 0.03);
        this.wiredDelay.delayTime.setTargetAtTime(0.005, now, 0.03);
        this.btGain.gain.setTargetAtTime(appLevel, now, 0.04);
        this.wiredGain.gain.setTargetAtTime(0, now, 0.04);
        this.duckGain.gain.setTargetAtTime(duckScale, now, state.talking ? 0.05 : 0.18);
        this.voiceGain.gain.setTargetAtTime(state.talking && !state.micMuted ? 0.55 : 0.0, now, 0.04);
        this.masterGain.gain.setTargetAtTime(0.32, now, 0.04);
      } else {
        const anySolo = Object.values(state.channels).some((c) => c.solo);
        let mixSum = 0;
        ['system', 'game', 'media', 'chat'].forEach((k) => {
          const ch = state.channels[k];
          const audible = !ch.mute && (!anySolo || ch.solo);
          if (audible && ch.db > -59.5) {
            mixSum += Math.pow(10, ch.db / 20) * 0.3;
          }
        });
        this.btDelay.delayTime.setTargetAtTime(0.005, now, 0.03);
        this.btGain.gain.setTargetAtTime(Math.min(1.0, mixSum), now, 0.04);
        this.wiredGain.gain.setTargetAtTime(0, now, 0.04);
        this.duckGain.gain.setTargetAtTime(1.0, now, 0.05);
        this.voiceGain.gain.setTargetAtTime(0.0, now, 0.04);
        this.masterGain.gain.setTargetAtTime(0.32, now, 0.04);
      }
    }
  }

  const demoAudio = new BanixDemoAudio();

  // =========================================================================
  // LED METER BUILDER & BALLISTIC UPDATER
  // =========================================================================
  const meters = new Map();

  function initMeters() {
    document.querySelectorAll('[data-meter]').forEach((el) => {
      const key = el.getAttribute('data-meter');
      let count = 14;
      if (el.classList.contains('led-meter-horizontal') || el.classList.contains('led-meter-24')) {
        count = 24;
      } else if (el.classList.contains('led-meter-vertical')) {
        count = 20;
      }

      const frag = document.createDocumentFragment();
      const segs = [];
      for (let i = 0; i < count; i++) {
        const s = document.createElement('span');
        s.className = 'led-seg';
        frag.appendChild(s);
        segs.push(s);
      }
      el.innerHTML = '';
      el.appendChild(frag);
      meters.set(key, { segs, count, current: 0 });
    });
  }

  function setMeterValue(key, targetLevel) {
    const m = meters.get(key);
    if (!m) return;

    const clamped = Math.max(0, Math.min(1, targetLevel));
    const rate = clamped > m.current ? 0.44 : 0.16;
    m.current += (clamped - m.current) * rate;
    if (m.current < 0.005) m.current = 0;

    const litCount = Math.round(m.current * m.count);
    for (let i = 0; i < m.count; i++) {
      const seg = m.segs[i];
      if (i < litCount) {
        const ratio = (i + 1) / m.count;
        if (ratio > 0.9) {
          seg.className = 'led-seg is-lit-red';
        } else if (ratio > 0.74) {
          seg.className = 'led-seg is-lit-amber';
        } else {
          seg.className = 'led-seg is-lit-green';
        }
      } else {
        seg.className = 'led-seg';
      }
    }
  }

  // =========================================================================
  // LIVE STEREO PHASE-ALIGNMENT SCOPE (Scenario 1)
  // =========================================================================
  let phaseScopeCtx = null;
  let scopeW = 420;
  let scopeH = 78;

  function initPhaseScope() {
    const canvas = document.getElementById('phase-scope-canvas');
    if (!canvas || !canvas.getContext) return;
    phaseScopeCtx = canvas.getContext('2d');

    const resizeScope = () => {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      scopeW = canvas.clientWidth || 420;
      scopeH = canvas.clientHeight || 78;
      canvas.width = Math.max(1, Math.round(scopeW * dpr));
      canvas.height = Math.max(1, Math.round(scopeH * dpr));
      phaseScopeCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    };

    resizeScope();
    window.addEventListener('resize', resizeScope);
  }

  function drawPhaseScope(tSec, signalAmp) {
    if (!phaseScopeCtx) return;
    const ctx = phaseScopeCtx;

    // Deep obsidian scope backing
    ctx.fillStyle = '#04060c';
    ctx.fillRect(0, 0, scopeW, scopeH);

    const midY = scopeH / 2;

    // Subtle calibration reticle
    ctx.strokeStyle = 'rgba(148, 163, 184, 0.1)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(0, Math.round(midY) + 0.5);
    ctx.lineTo(scopeW, Math.round(midY) + 0.5);
    for (let i = 1; i < 8; i++) {
      const x = Math.round((scopeW / 8) * i) + 0.5;
      ctx.moveTo(x, 6);
      ctx.lineTo(x, scopeH - 6);
    }
    ctx.stroke();

    const offsetMs = state.syncDelayMs - BT_LATENCY_MS;
    const absOffset = Math.abs(offsetMs);
    const isAligned = absOffset <= 3;

    const phaseShiftRad = (offsetMs / 160) * 2.25;
    const amp = scopeH * 0.34 * (0.38 + signalAmp * 0.62);
    const samples = 140;

    // Subtle emerald glow wash when phase-locked at 160 ms
    if (isAligned) {
      const lockGrad = ctx.createRadialGradient(scopeW * 0.5, midY, 4, scopeW * 0.5, midY, scopeW * 0.45);
      lockGrad.addColorStop(0, 'rgba(16, 185, 129, 0.16)');
      lockGrad.addColorStop(1, 'rgba(16, 185, 129, 0)');
      ctx.fillStyle = lockGrad;
      ctx.fillRect(0, 0, scopeW, scopeH);
    }

    // Trace 1: Bluetooth Earbuds reference (~160 ms) in Electric Indigo
    ctx.save();
    ctx.strokeStyle = isAligned ? 'rgba(99, 102, 241, 0.45)' : 'rgba(99, 102, 241, 0.85)';
    ctx.shadowColor = 'rgba(99, 102, 241, 0.5)';
    ctx.shadowBlur = 6;
    ctx.lineWidth = 1.65;
    ctx.beginPath();
    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * scopeW;
      const env = Math.sin(u * Math.PI);
      const y =
        midY +
        (Math.sin(u * Math.PI * 5 - tSec * 4.6) * 0.72 + Math.sin(u * Math.PI * 10 - tSec * 4.6) * 0.28) *
          amp *
          env;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();
    ctx.restore();

    // Trace 2: Wired Speakers (Cyan when offsetting -> luminous Emerald when locked at 160 ms)
    ctx.save();
    ctx.strokeStyle = isAligned ? '#10b981' : '#38bdf8';
    ctx.shadowColor = isAligned ? 'rgba(16, 185, 129, 0.8)' : 'rgba(56, 189, 248, 0.65)';
    ctx.shadowBlur = isAligned ? 10 : 6;
    ctx.lineWidth = isAligned ? 2.1 : 1.7;
    ctx.beginPath();
    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * scopeW;
      const env = Math.sin(u * Math.PI);
      const y =
        midY +
        (Math.sin(u * Math.PI * 5 - tSec * 4.6 + phaseShiftRad) * 0.72 +
          Math.sin(u * Math.PI * 10 - tSec * 4.6 + phaseShiftRad * 2) * 0.28) *
          amp *
          env;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();
    ctx.restore();
  }

  // =========================================================================
  // 21ST.DEV MICRO-INTERACTIONS: SLIDING PILL, GLOWING CARDS, MAGNETIC BUTTONS
  // =========================================================================
  let refreshSlidingPill = () => {};

  function initSlidingPillTabs(tabBar, tabs) {
    const indicator = tabBar ? tabBar.querySelector('[data-pill-indicator]') : null;
    if (!tabBar || !indicator || !tabs.length) return;

    const positionIndicator = () => {
      const active = tabs.find((t) => t.classList.contains('is-active')) || tabs[0];
      if (!active) return;
      const x = active.offsetLeft;
      const y = active.offsetTop;
      const w = active.offsetWidth;
      const h = active.offsetHeight;
      indicator.style.width = `${w}px`;
      indicator.style.height = `${h}px`;
      indicator.style.transform = `translate3d(${x}px, ${y}px, 0)`;
    };

    refreshSlidingPill = positionIndicator;
    positionIndicator();

    window.addEventListener('resize', positionIndicator);
    if (document.fonts && document.fonts.ready) {
      document.fonts.ready.then(positionIndicator);
    }
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(positionIndicator);
      ro.observe(tabBar);
    }
  }

  function initGlowCards() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    const cards = Array.from(document.querySelectorAll('[data-glow-card]'));
    if (!cards.length) return;

    const PROXIMITY_PX = 150;
    let rafPending = false;
    let pointerX = -9999;
    let pointerY = -9999;
    let pointerInsideWindow = false;

    const clearAll = () => {
      cards.forEach((card) => {
        card.style.setProperty('--glow-opacity', '0');
      });
    };

    const updateCards = () => {
      rafPending = false;
      if (!pointerInsideWindow) {
        clearAll();
        return;
      }

      const vh = window.innerHeight || 900;
      cards.forEach((card) => {
        const rect = card.getBoundingClientRect();
        if (rect.width === 0 || rect.height === 0 || rect.bottom < -PROXIMITY_PX || rect.top > vh + PROXIMITY_PX) {
          card.style.setProperty('--glow-opacity', '0');
          return;
        }

        const dx = Math.max(rect.left - pointerX, 0, pointerX - rect.right);
        const dy = Math.max(rect.top - pointerY, 0, pointerY - rect.bottom);
        const dist = Math.hypot(dx, dy);

        if (dist <= PROXIMITY_PX) {
          const localX = pointerX - rect.left;
          const localY = pointerY - rect.top;
          const intensity = dist === 0 ? 1 : Math.max(0, (1 - dist / PROXIMITY_PX) * 0.85);
          card.style.setProperty('--glow-x', `${localX.toFixed(1)}px`);
          card.style.setProperty('--glow-y', `${localY.toFixed(1)}px`);
          card.style.setProperty('--glow-opacity', intensity.toFixed(3));
        } else {
          card.style.setProperty('--glow-opacity', '0');
        }
      });
    };

    window.addEventListener(
      'pointermove',
      (ev) => {
        if (ev.pointerType === 'touch') return;
        pointerX = ev.clientX;
        pointerY = ev.clientY;
        pointerInsideWindow = true;
        if (!rafPending) {
          rafPending = true;
          requestAnimationFrame(updateCards);
        }
      },
      { passive: true },
    );

    document.documentElement.addEventListener('pointerleave', () => {
      pointerInsideWindow = false;
      clearAll();
    });

    window.addEventListener('blur', () => {
      pointerInsideWindow = false;
      clearAll();
    });
  }

  function initMagneticButtons() {
    if (COARSE_POINTER || REDUCED_MOTION) return;
    document.querySelectorAll('[data-magnetic]').forEach((btn) => {
      btn.addEventListener('pointermove', (ev) => {
        const rect = btn.getBoundingClientRect();
        const relX = (ev.clientX - rect.left) / Math.max(1, rect.width) - 0.5;
        const relY = (ev.clientY - rect.top) / Math.max(1, rect.height) - 0.5;
        const tx = (relX * 8).toFixed(2);
        const ty = (relY * 6).toFixed(2);
        btn.style.transform = `translate3d(${tx}px, ${ty}px, 0)`;
      });

      btn.addEventListener('pointerleave', () => {
        btn.style.transform = '';
      });
    });
  }

  function initScrollReveals() {
    const items = Array.from(document.querySelectorAll('.reveal-item'));
    if (!items.length) return;

    if (REDUCED_MOTION || typeof IntersectionObserver === 'undefined') {
      items.forEach((el) => el.classList.add('is-visible'));
      return;
    }

    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add('is-visible');
            observer.unobserve(entry.target);
          }
        });
      },
      { threshold: 0.12, rootMargin: '0px 0px -40px 0px' },
    );

    items.forEach((el) => observer.observe(el));
  }

  // =========================================================================
  // LIVE CONSOLE TACTILE FEEDBACK TOAST & METER PULSE
  // =========================================================================
  let feedbackTimer = null;
  let meterPulseTimer = null;

  function showConsoleFeedback(message, tone = 'cyan') {
    const pill = document.querySelector('[data-console-feedback]');
    const textEl = document.querySelector('[data-console-feedback-text]');
    if (pill && textEl) {
      textEl.textContent = message;
      pill.classList.remove('tone-emerald', 'tone-cyan', 'tone-amber', 'tone-rose', 'is-flashing');
      if (tone === 'emerald' || tone === 'amber' || tone === 'rose') {
        pill.classList.add(`tone-${tone}`);
      }
      // Force reflow so rapid clicks re-trigger subtle flash
      void pill.offsetWidth;
      pill.classList.add('is-flashing');

      if (feedbackTimer) clearTimeout(feedbackTimer);
      feedbackTimer = setTimeout(() => {
        pill.classList.remove('is-flashing');
      }, 2400);
    }

    const activeMeters = document.querySelectorAll('.console-panel.is-active [data-meter]');
    activeMeters.forEach((el) => el.classList.add('is-meter-pulse'));
    if (meterPulseTimer) clearTimeout(meterPulseTimer);
    meterPulseTimer = setTimeout(() => {
      document.querySelectorAll('[data-meter].is-meter-pulse').forEach((el) => {
        el.classList.remove('is-meter-pulse');
      });
    }, 260);
  }

  // =========================================================================
  // CONSOLE UI SYNC & INTERACTIONS
  // =========================================================================
  function updateOutputsUI() {
    const activeCount = Object.values(state.devices).filter((d) => d.on).length;
    const countEl = document.querySelector('[data-active-outputs-count]');
    if (countEl) {
      countEl.textContent = `${activeCount} of 4 outputs active`;
    }

    const masterLabel = document.querySelector('[data-master-vol-label]');
    if (masterLabel) {
      masterLabel.textContent = state.masterMuted ? 'Muted' : `${state.masterVol}%`;
    }

    const masterMuteBtn = document.querySelector('[data-master-mute]');
    if (masterMuteBtn) {
      masterMuteBtn.classList.toggle('is-muted', state.masterMuted);
      masterMuteBtn.setAttribute('aria-pressed', String(state.masterMuted));
      masterMuteBtn.textContent = state.masterMuted ? 'Muted' : 'Mute';
    }

    const delayLabel = document.querySelector('[data-sync-delay-label]');
    if (delayLabel) delayLabel.textContent = `${state.syncDelayMs} ms`;

    const phaseEl = document.querySelector('[data-phase-readout]');
    const absOffset = Math.abs(state.syncDelayMs - BT_LATENCY_MS);
    if (phaseEl) {
      if (absOffset <= 3) {
        phaseEl.textContent = 'Aligned (0 ms offset)';
        phaseEl.classList.add('is-aligned');
      } else {
        phaseEl.textContent = `${absOffset} ms phase offset`;
        phaseEl.classList.remove('is-aligned');
      }
    }

    document.querySelectorAll('.preset-btn[data-sync-preset]').forEach((btn) => {
      const val = Number(btn.getAttribute('data-sync-preset'));
      btn.classList.toggle('is-selected', val === state.syncDelayMs);
    });

    demoAudio.syncParameters();
  }

  function updateMicAppsUI() {
    const talkBtn = document.querySelector('[data-simulate-talk]');
    const talkLabel = document.querySelector('[data-talk-label]');
    const micLed = document.querySelector('[data-mic-led]');
    const micStatus = document.querySelector('[data-mic-status]');
    const micMuteBtn = document.querySelector('[data-mic-mute]');
    const rnBtn = document.querySelector('[data-rnnoise-toggle]');
    const duckStatus = document.querySelector('[data-duck-status]');

    if (talkBtn) {
      talkBtn.classList.toggle('is-talking', state.talking && !state.micMuted);
      talkBtn.setAttribute('aria-pressed', String(state.talking));
    }
    if (talkLabel) {
      talkLabel.textContent = state.talking ? 'Talking (click to stop)' : 'Simulate Talking';
    }
    if (micMuteBtn) {
      micMuteBtn.classList.toggle('is-muted', state.micMuted);
      micMuteBtn.setAttribute('aria-pressed', String(state.micMuted));
      micMuteBtn.textContent = state.micMuted ? 'Mic Muted' : 'Mute Mic';
    }
    if (rnBtn) {
      rnBtn.classList.toggle('is-engaged', state.rnnoise);
      rnBtn.setAttribute('aria-pressed', String(state.rnnoise));
    }
    if (micLed && micStatus) {
      if (state.micMuted) {
        micLed.className = 'led-dot is-red';
        micStatus.className = 'mono mic-state-label is-muted';
        micStatus.textContent = 'Muted';
      } else if (state.talking) {
        micLed.className = 'led-dot is-active';
        micStatus.className = 'mono mic-state-label is-live';
        micStatus.textContent = state.rnnoise ? 'Voice active (RNNoise)' : 'Voice active (Raw)';
      } else {
        micLed.className = 'led-dot';
        micStatus.className = 'mono mic-state-label';
        micStatus.textContent = 'Standby';
      }
    }

    if (duckStatus) {
      const anyLive = Object.values(state.apps).some((a) => a.live);
      if (!state.autoDuckOn) {
        duckStatus.textContent = 'Off';
        duckStatus.classList.remove('is-ducking');
      } else if (state.talking && !state.micMuted && anyLive) {
        duckStatus.textContent = `Ducking ${state.duckDb} dB`;
        duckStatus.classList.add('is-ducking');
      } else {
        duckStatus.textContent = `Ready (${state.duckDb} dB)`;
        duckStatus.classList.remove('is-ducking');
      }
    }

    document.querySelectorAll('[data-duck-preset]').forEach((btn) => {
      const val = Number(btn.getAttribute('data-duck-preset'));
      btn.classList.toggle('is-selected', val === state.duckDb);
    });

    document.querySelectorAll('[data-app-id]').forEach((row) => {
      const id = row.getAttribute('data-app-id');
      const app = state.apps[id];
      if (!app) return;

      row.classList.toggle('is-live', app.live);
      const sendBtn = row.querySelector('[data-app-send]');
      const led = row.querySelector('[data-app-led]');
      if (sendBtn) {
        sendBtn.classList.toggle('is-live', app.live);
        sendBtn.setAttribute('aria-pressed', String(app.live));
        sendBtn.textContent = app.live ? 'Live on Mic' : 'Send to Mic';
      }
      if (led) {
        led.className = app.live ? (app.isVoiceApp ? 'led-dot is-amber' : 'led-dot is-active') : 'led-dot';
      }
    });

    demoAudio.syncParameters();
  }

  function formatDb(val) {
    if (val <= -59.5) return '-∞ dB';
    const prefix = val >= 0 ? '+' : '';
    return `${prefix}${val.toFixed(1)} dB`;
  }

  function updateStudioUI() {
    const anySolo = Object.values(state.channels).some((c) => c.solo);
    document.querySelectorAll('[data-channel]').forEach((strip) => {
      const key = strip.getAttribute('data-channel');
      const ch = state.channels[key];
      if (!ch) return;

      const effectiveMuted = ch.mute || (anySolo && !ch.solo);
      strip.classList.toggle('is-muted-strip', effectiveMuted);

      const dbEl = strip.querySelector('[data-strip-db]');
      if (dbEl) dbEl.textContent = formatDb(ch.db);

      const soloBtn = strip.querySelector('[data-strip-solo]');
      if (soloBtn) {
        soloBtn.classList.toggle('is-solo', ch.solo);
        soloBtn.setAttribute('aria-pressed', String(ch.solo));
      }

      const muteBtn = strip.querySelector('[data-strip-mute]');
      if (muteBtn) {
        muteBtn.classList.toggle('is-muted', ch.mute);
        muteBtn.setAttribute('aria-pressed', String(ch.mute));
      }

      strip.querySelectorAll('[data-bus]').forEach((pill) => {
        const bus = pill.getAttribute('data-bus');
        if (ch.b1Locked && bus === 'B1') return;
        const active = Boolean(ch.buses[bus]);
        pill.setAttribute('aria-pressed', String(active));
        if (bus === 'B1') {
          pill.classList.toggle('is-routed-b1', active);
        } else {
          pill.classList.toggle('is-routed', active);
        }
      });
    });

    demoAudio.syncParameters();
  }

  function initConsoleInteractions() {
    // Initialize range fill tracks for every slider
    document.querySelectorAll('input[type="range"]').forEach((input) => {
      syncRangeFill(input);
      input.addEventListener('input', () => syncRangeFill(input));
    });

    // 1. Animated Sliding Pill Scenario Tabs
    const tabBar = document.querySelector('[data-scenario-tabs]');
    if (tabBar) {
      const tabs = Array.from(tabBar.querySelectorAll('[data-scenario]'));
      const panels = Array.from(document.querySelectorAll('[data-panel]'));

      initSlidingPillTabs(tabBar, tabs);

      const scenarioNames = {
        outputs: 'Movie Night: Multi-Output sync console',
        'mic-apps': 'Valorant Lobby: App-to-Mic & Auto-Duck',
        studio: 'Mix-Minus Studio: 5-channel dB mixer',
      };

      const selectScenario = (targetKey) => {
        state.scenario = targetKey;
        tabs.forEach((tab) => {
          const active = tab.getAttribute('data-scenario') === targetKey;
          tab.classList.toggle('is-active', active);
          tab.setAttribute('aria-selected', String(active));
        });
        panels.forEach((panel) => {
          const active = panel.getAttribute('data-panel') === targetKey;
          panel.hidden = !active;
          panel.classList.toggle('is-active', active);
        });
        refreshSlidingPill();
        pulseShader(0.45);
        showConsoleFeedback(scenarioNames[targetKey] || 'Console view updated', 'cyan');
        if (window.BanixAudioBus) {
          window.BanixAudioBus.scenario = targetKey;
        }
        demoAudio.syncParameters();
      };

      tabs.forEach((tab, idx) => {
        tab.addEventListener('click', () => selectScenario(tab.getAttribute('data-scenario')));
        tab.addEventListener('keydown', (ev) => {
          let next = -1;
          if (ev.key === 'ArrowRight') next = (idx + 1) % tabs.length;
          else if (ev.key === 'ArrowLeft') next = (idx - 1 + tabs.length) % tabs.length;
          if (next >= 0) {
            ev.preventDefault();
            tabs[next].focus();
            selectScenario(tabs[next].getAttribute('data-scenario'));
          }
        });
      });
    }

    // 2. Demo Web Audio Toggle (synchronized across Console Bezel + Corner Audio Dock)
    const audioButtons = Array.from(document.querySelectorAll('[data-audio-toggle]'));
    const audioLabels = Array.from(document.querySelectorAll('[data-audio-label]'));
    const cornerAudioLabels = Array.from(document.querySelectorAll('[data-corner-audio-label]'));
    const cornerAudioDock = document.getElementById('corner-audio-dock');

    const syncAudioButtonsUI = () => {
      audioButtons.forEach((btn) => {
        btn.classList.toggle('is-playing', state.demoPlaying);
        btn.setAttribute('aria-pressed', String(state.demoPlaying));
      });
      audioLabels.forEach((el) => {
        el.textContent = state.demoPlaying ? 'Stop demo audio' : 'Listen to demo';
      });
      cornerAudioLabels.forEach((el) => {
        el.textContent = state.demoPlaying ? 'Stop Sound' : 'Demo Sound';
      });
      if (cornerAudioDock) {
        cornerAudioDock.classList.toggle('is-playing', state.demoPlaying);
      }
      if (window.BanixAudioBus) {
        window.BanixAudioBus.demoPlaying = state.demoPlaying;
      }
    };

    const toggleDemoAudio = async () => {
      if (!state.demoPlaying) {
        const started = await demoAudio.start();
        state.demoPlaying = Boolean(started);
        if (state.demoPlaying) {
          pulseShader(0.85);
          showConsoleFeedback('Demo audio playing', 'emerald');
        } else {
          showConsoleFeedback('Browser audio blocked · click again to unmute', 'amber');
        }
      } else {
        demoAudio.stop();
        state.demoPlaying = false;
        showConsoleFeedback('Demo audio stopped', 'cyan');
      }
      syncAudioButtonsUI();
    };

    audioButtons.forEach((btn) => {
      btn.addEventListener('click', () => {
        void toggleDemoAudio();
      });
    });

    // 3. Scenario 1 Controls (Master, Sync Delay, Devices, 2% Win Warning)
    const masterVolSlider = document.querySelector('[data-master-vol]');
    if (masterVolSlider) {
      masterVolSlider.addEventListener('input', () => {
        state.masterVol = Number(masterVolSlider.value);
        if (state.masterMuted && state.masterVol > 0) state.masterMuted = false;
        pulseShader(0.35);
        updateOutputsUI();
        showConsoleFeedback(`Master volume set to ${state.masterVol}%`, 'cyan');
      });
    }

    const masterMuteBtn = document.querySelector('[data-master-mute]');
    if (masterMuteBtn) {
      masterMuteBtn.addEventListener('click', () => {
        state.masterMuted = !state.masterMuted;
        pulseShader(0.3);
        updateOutputsUI();
        showConsoleFeedback(state.masterMuted ? 'Master output muted' : `Master output unmuted (${state.masterVol}%)`, state.masterMuted ? 'rose' : 'emerald');
      });
    }

    const syncSlider = document.querySelector('[data-sync-delay]');
    if (syncSlider) {
      syncSlider.addEventListener('input', () => {
        let val = Number(syncSlider.value);
        const locked = Math.abs(val - BT_LATENCY_MS) <= 3;
        if (locked) {
          val = BT_LATENCY_MS;
          syncSlider.value = String(val);
          syncRangeFill(syncSlider);
          pulseShader(0.7);
        } else {
          pulseShader(0.28);
        }
        state.syncDelayMs = val;
        updateOutputsUI();
        if (locked) {
          showConsoleFeedback('Bluetooth & speakers phase-locked at 160 ms', 'emerald');
        } else {
          showConsoleFeedback(`Wired sync delay set to ${val} ms`, 'cyan');
        }
      });
    }

    document.querySelectorAll('[data-sync-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.syncDelayMs = Number(btn.getAttribute('data-sync-preset'));
        if (syncSlider) {
          syncSlider.value = String(state.syncDelayMs);
          syncRangeFill(syncSlider);
        }
        const locked = Math.abs(state.syncDelayMs - BT_LATENCY_MS) <= 3;
        pulseShader(locked ? 0.78 : 0.42);
        updateOutputsUI();
        if (locked) {
          showConsoleFeedback('Bluetooth & speakers phase-locked at 160 ms', 'emerald');
        } else {
          showConsoleFeedback(`Wired sync delay preset: ${state.syncDelayMs} ms`, 'cyan');
        }
      });
    });

    document.querySelectorAll('[data-device-id]').forEach((row) => {
      const id = row.getAttribute('data-device-id');
      const dev = state.devices[id];
      if (!dev) return;

      const deviceNameEl = row.querySelector('.device-name');
      const deviceName = deviceNameEl ? deviceNameEl.textContent.trim() : id;
      const toggleBtn = row.querySelector('[data-device-toggle]');
      const volSlider = row.querySelector('[data-device-vol]');
      const volLabel = row.querySelector('[data-device-vol-label]');
      const muteBtn = row.querySelector('[data-device-mute]');
      const fixBtn = row.querySelector('[data-fix-win-vol]');
      const warnBox = row.querySelector('[data-win-warning]');
      const subText = row.querySelector('[data-device-sub]');

      if (toggleBtn) {
        toggleBtn.addEventListener('click', () => {
          dev.on = !dev.on;
          toggleBtn.setAttribute('aria-checked', String(dev.on));
          row.classList.toggle('is-on', dev.on);
          pulseShader(0.42);
          updateOutputsUI();
          showConsoleFeedback(`${deviceName} ${dev.on ? 'enabled' : 'disabled'}`, dev.on ? 'emerald' : 'cyan');
        });
      }

      if (volSlider) {
        volSlider.addEventListener('input', () => {
          dev.vol = Number(volSlider.value);
          if (volLabel) volLabel.textContent = `${dev.vol}%`;
          if (dev.muted && dev.vol > 0) {
            dev.muted = false;
            if (muteBtn) {
              muteBtn.classList.remove('is-muted');
              muteBtn.setAttribute('aria-pressed', 'false');
              muteBtn.textContent = 'Mute';
            }
          }
          pulseShader(0.25);
          demoAudio.syncParameters();
          showConsoleFeedback(`${deviceName} level ${dev.vol}%`, 'cyan');
        });
      }

      if (muteBtn) {
        muteBtn.addEventListener('click', () => {
          dev.muted = !dev.muted;
          muteBtn.classList.toggle('is-muted', dev.muted);
          muteBtn.setAttribute('aria-pressed', String(dev.muted));
          muteBtn.textContent = dev.muted ? 'Muted' : 'Mute';
          pulseShader(0.28);
          demoAudio.syncParameters();
          showConsoleFeedback(`${deviceName} ${dev.muted ? 'muted' : 'unmuted'}`, dev.muted ? 'rose' : 'emerald');
        });
      }

      if (fixBtn && warnBox) {
        fixBtn.addEventListener('click', () => {
          dev.winLow = false;
          dev.vol = 80;
          if (volSlider) {
            volSlider.value = '80';
            syncRangeFill(volSlider);
          }
          if (volLabel) volLabel.textContent = '80%';
          warnBox.hidden = true;
          row.classList.remove('has-warning');
          if (subText) subText.textContent = 'Windows volume restored to 80%, full output active';
          pulseShader(0.72);
          demoAudio.syncParameters();
          showConsoleFeedback('Speaker volume restored to 80%', 'emerald');
        });
      }
    });

    // 4. Scenario 2 Controls (Voice Clarity, Mute Mic, Simulate Talking, Auto-Duck, Apps, Kill All)
    const rnBtn = document.querySelector('[data-rnnoise-toggle]');
    if (rnBtn) {
      rnBtn.addEventListener('click', () => {
        state.rnnoise = !state.rnnoise;
        pulseShader(0.32);
        updateMicAppsUI();
        showConsoleFeedback(state.rnnoise ? 'RNNoise voice clarity enabled' : 'RNNoise bypassed (raw mic)', state.rnnoise ? 'emerald' : 'amber');
      });
    }

    const micMuteBtn = document.querySelector('[data-mic-mute]');
    if (micMuteBtn) {
      micMuteBtn.addEventListener('click', () => {
        state.micMuted = !state.micMuted;
        pulseShader(0.32);
        updateMicAppsUI();
        showConsoleFeedback(state.micMuted ? 'Microphone muted' : 'Microphone live', state.micMuted ? 'rose' : 'emerald');
      });
    }

    const talkBtn = document.querySelector('[data-simulate-talk]');
    if (talkBtn) {
      talkBtn.addEventListener('click', () => {
        if (state.micMuted) state.micMuted = false;
        state.talking = !state.talking;
        pulseShader(state.talking ? 0.9 : 0.3);
        updateMicAppsUI();
        const anyLive = Object.values(state.apps).some((a) => a.live);
        if (state.talking && state.autoDuckOn && anyLive) {
          showConsoleFeedback(`Auto-Duck active (${state.duckDb} dB)`, 'emerald');
        } else if (state.talking) {
          showConsoleFeedback(state.rnnoise ? 'Voice active (RNNoise)' : 'Voice active (Raw)', 'emerald');
        } else {
          showConsoleFeedback('Voice standby · app gain restored', 'cyan');
        }
      });
    }

    const autoDuckSwitch = document.querySelector('[data-autoduck-toggle]');
    if (autoDuckSwitch) {
      autoDuckSwitch.addEventListener('click', () => {
        state.autoDuckOn = !state.autoDuckOn;
        autoDuckSwitch.setAttribute('aria-checked', String(state.autoDuckOn));
        pulseShader(0.32);
        updateMicAppsUI();
        showConsoleFeedback(state.autoDuckOn ? `Auto-Duck enabled (${state.duckDb} dB)` : 'Auto-Duck turned off', state.autoDuckOn ? 'emerald' : 'amber');
      });
    }

    document.querySelectorAll('[data-duck-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.duckDb = Number(btn.getAttribute('data-duck-preset'));
        pulseShader(0.36);
        updateMicAppsUI();
        showConsoleFeedback(`Auto-Duck reduction set to ${state.duckDb} dB`, 'cyan');
      });
    });

    const killAllBtn = document.querySelector('[data-kill-all-mic]');
    if (killAllBtn) {
      killAllBtn.addEventListener('click', () => {
        Object.values(state.apps).forEach((app) => {
          app.live = false;
        });
        pulseShader(0.65);
        updateMicAppsUI();
        showConsoleFeedback('All app sends cut from Virtual Mic', 'rose');
      });
    }

    document.querySelectorAll('[data-app-id]').forEach((row) => {
      const id = row.getAttribute('data-app-id');
      const app = state.apps[id];
      if (!app) return;

      const appTitleEl = row.querySelector('.app-title');
      const appName = appTitleEl ? appTitleEl.textContent.trim() : id;
      const sendBtn = row.querySelector('[data-app-send]');
      const volSlider = row.querySelector('[data-app-vol]');
      const volLabel = row.querySelector('[data-app-vol-label]');

      if (sendBtn) {
        sendBtn.addEventListener('click', () => {
          app.live = !app.live;
          pulseShader(0.5);
          updateMicAppsUI();
          if (app.live && app.isVoiceApp) {
            showConsoleFeedback(`${appName} routed to Mic (watch for echo)`, 'amber');
          } else {
            showConsoleFeedback(app.live ? `${appName} live on Virtual Mic` : `${appName} removed from Mic`, app.live ? 'emerald' : 'cyan');
          }
        });
      }

      if (volSlider) {
        volSlider.addEventListener('input', () => {
          app.vol = Number(volSlider.value);
          if (volLabel) volLabel.textContent = `${app.vol}%`;
          pulseShader(0.24);
          demoAudio.syncParameters();
          showConsoleFeedback(`${appName} send gain ${app.vol}%`, 'cyan');
        });
      }
    });

    // 5. Scenario 3 Controls (Calibrated Studio Faders, Solo/Mute, Bus Matrix, P1 Mix-Minus Lock)
    const mixMinusBanner = document.querySelector('[data-mix-minus-banner]');
    let lockFlashTimer = null;

    document.querySelectorAll('[data-channel]').forEach((strip) => {
      const key = strip.getAttribute('data-channel');
      const ch = state.channels[key];
      if (!ch) return;

      const stripNameEl = strip.querySelector('.strip-name');
      const chName = stripNameEl ? stripNameEl.textContent.trim() : key;
      const fader = strip.querySelector('[data-strip-fader]');
      const soloBtn = strip.querySelector('[data-strip-solo]');
      const muteBtn = strip.querySelector('[data-strip-mute]');

      if (fader) {
        fader.addEventListener('input', () => {
          ch.db = Number(fader.value);
          pulseShader(0.32);
          updateStudioUI();
          showConsoleFeedback(`${chName} fader ${formatDb(ch.db)}`, 'cyan');
        });
      }

      if (soloBtn) {
        soloBtn.addEventListener('click', () => {
          ch.solo = !ch.solo;
          pulseShader(0.35);
          updateStudioUI();
          showConsoleFeedback(`${chName} solo ${ch.solo ? 'engaged' : 'released'}`, ch.solo ? 'amber' : 'cyan');
        });
      }

      if (muteBtn) {
        muteBtn.addEventListener('click', () => {
          ch.mute = !ch.mute;
          pulseShader(0.35);
          updateStudioUI();
          showConsoleFeedback(`${chName} ${ch.mute ? 'muted' : 'unmuted'}`, ch.mute ? 'rose' : 'emerald');
        });
      }

      strip.querySelectorAll('[data-bus]').forEach((pill) => {
        const bus = pill.getAttribute('data-bus');
        pill.addEventListener('click', () => {
          if (ch.b1Locked && bus === 'B1') {
            if (mixMinusBanner) mixMinusBanner.hidden = false;
            pill.classList.add('is-locked-flash');
            pulseShader(0.75);
            showConsoleFeedback('Chat → B1 blocked by Mix-Minus', 'rose');
            if (lockFlashTimer) clearTimeout(lockFlashTimer);
            lockFlashTimer = setTimeout(() => {
              pill.classList.remove('is-locked-flash');
            }, 900);
            return;
          }
          ch.buses[bus] = !ch.buses[bus];
          pulseShader(0.36);
          updateStudioUI();
          showConsoleFeedback(
            `${chName} ${ch.buses[bus] ? 'routed to' : 'unrouted from'} ${bus}`,
            bus === 'B1' && ch.buses[bus] ? 'emerald' : 'cyan',
          );
        });
      });
    });

    updateOutputsUI();
    updateMicAppsUI();
    updateStudioUI();
  }

  // =========================================================================
  // 30 FPS LIVE METERING & SIGNAL ANIMATION LOOP
  // =========================================================================
  function startMeterLoop() {
    const masterDbEl = document.querySelector('[data-master-db]');
    const micDbEl = document.querySelector('[data-mic-db]');
    const cpuEl = document.querySelector('[data-cpu-readout]');
    const cornerBars = Array.from(document.querySelectorAll('[data-corner-bar]'));

    let lastFrame = 0;
    const FRAME_INTERVAL = 1000 / 30;

    function tick(now) {
      requestAnimationFrame(tick);
      if (document.hidden) return;
      if (now - lastFrame < FRAME_INTERVAL) return;
      lastFrame = now;

      const t = now * 0.001;

      const beatPulse = Math.pow(Math.max(0, Math.sin(t * Math.PI * 1.47)), 3);
      const chordSwell = 0.5 + 0.5 * Math.sin(t * 2.1 + 0.4);
      const musicEnv = Math.min(0.92, 0.34 + beatPulse * 0.44 + chordSwell * 0.14);

      const voiceSyllable = 0.5 + 0.3 * Math.sin(t * 14.5) + 0.2 * Math.sin(t * 23.0 + 1.1);
      const voiceEnv =
        state.talking && !state.micMuted ? Math.max(0.28, Math.min(0.94, 0.48 + voiceSyllable * 0.44)) : 0;

      // Scenario 1 meters & phase scope
      const masterScale = state.masterMuted ? 0 : state.masterVol / 100;
      let maxOut = 0;
      Object.entries(state.devices).forEach(([id, dev]) => {
        let lvl = 0;
        if (dev.on && !dev.muted && masterScale > 0) {
          const winFactor = dev.winLow ? 0.06 : 1.0;
          const jitter = 0.94 + 0.06 * Math.sin(t * 7.3 + id.length);
          lvl = musicEnv * masterScale * (dev.vol / 100) * winFactor * jitter;
        }
        if (lvl > maxOut) maxOut = lvl;
        setMeterValue(`dev-${id}`, lvl);
      });
      setMeterValue('master', maxOut);
      if (state.scenario === 'outputs') {
        drawPhaseScope(REDUCED_MOTION ? 0 : t, maxOut);
      }

      // Scenario 2 meters
      const noiseFloor = state.micMuted ? 0 : state.rnnoise ? 0.025 : 0.14 + 0.04 * Math.sin(t * 19);
      const micLvl = Math.max(noiseFloor, voiceEnv);
      setMeterValue('mic-voice', micLvl);
      if (micDbEl) {
        const micDb = micLvl <= 0.005 ? -60 : -56 + micLvl * 52;
        micDbEl.textContent = `${micDb.toFixed(1)} dB`;
      }

      const duckLinear =
        state.talking && !state.micMuted && state.autoDuckOn ? Math.pow(10, state.duckDb / 20) : 1.0;

      let maxApp = 0;
      Object.entries(state.apps).forEach(([id, app]) => {
        let lvl = 0;
        if (app.live) {
          const appPattern =
            id === 'soundpad'
              ? Math.pow(Math.max(0, Math.sin(t * 3.8)), 4) * 0.85
              : musicEnv * (0.88 + 0.12 * Math.sin(t * 4.2 + id.length));
          lvl = appPattern * (app.vol / 100) * duckLinear;
        }
        if (lvl > maxApp) maxApp = lvl;
        setMeterValue(`app-${id}`, lvl);
      });

      // Scenario 3 studio strip meters
      const anySolo = Object.values(state.channels).some((c) => c.solo);
      let maxStrip = 0;
      Object.entries(state.channels).forEach(([key, ch]) => {
        const audible = !ch.mute && (!anySolo || ch.solo);
        let lvl = 0;
        if (audible && ch.db > -59.5) {
          const faderLinear = Math.min(1.35, Math.pow(10, ch.db / 20));
          let baseSrc = musicEnv * 0.72;
          if (key === 'mic') baseSrc = 0.24 + 0.22 * Math.abs(Math.sin(t * 3.1));
          else if (key === 'chat') baseSrc = 0.2 + 0.35 * Math.pow(Math.max(0, Math.sin(t * 2.4 + 1.5)), 2);
          else if (key === 'game') baseSrc = 0.42 + 0.34 * Math.abs(Math.sin(t * 5.1));
          lvl = Math.min(1, baseSrc * faderLinear);
        }
        if (lvl > maxStrip) maxStrip = lvl;
        setMeterValue(`strip-${key}`, lvl);
      });

      const activePeak =
        state.scenario === 'outputs' ? maxOut : state.scenario === 'mic-apps' ? Math.max(micLvl, maxApp) : maxStrip;

      if (masterDbEl) {
        if (activePeak <= 0.01) {
          masterDbEl.textContent = '-∞ dB';
        } else {
          const db = -48 + activePeak * 44;
          masterDbEl.textContent = `${db.toFixed(1)} dB`;
        }
      }

      if (cpuEl && Math.floor(t * 2) % 3 === 0) {
        const activeStreams = Object.values(state.devices).filter((d) => d.on).length;
        const cpuVal = 0.38 + activeStreams * 0.025 + (state.demoPlaying ? 0.04 : 0);
        cpuEl.textContent = `${cpuVal.toFixed(2)}% CPU`;
      }

      // Animate bottom-left Corner Audio Dock 5-bar mini spectrum
      if (cornerBars.length && !REDUCED_MOTION) {
        cornerBars.forEach((bar, i) => {
          const wave = 0.5 + 0.5 * Math.sin(t * (state.demoPlaying ? 7.8 : 2.2) + i * 1.15);
          const scale = state.demoPlaying
            ? Math.max(0.22, Math.min(1, 0.25 + activePeak * 0.65 * (0.45 + wave * 0.75)))
            : 0.22 + wave * 0.24;
          bar.style.transform = `scaleY(${scale.toFixed(3)})`;
        });
      }

      // Feed live acoustic energy into the WebGL background shader
      if (window.BanixAudioBus) {
        window.BanixAudioBus.energy = state.demoPlaying ? activePeak * 1.15 : activePeak * 0.48;
        window.BanixAudioBus.talking = state.scenario === 'mic-apps' ? voiceEnv : 0;
        window.BanixAudioBus.phaseOffsetNorm = Math.min(1, Math.abs(state.syncDelayMs - BT_LATENCY_MS) / 220);
      }
    }

    requestAnimationFrame(tick);
  }

  // =========================================================================
  // NAVBAR, CORNER BOOKMARKS HUD, SHARE COPY & GITHUB RELEASES HYDRATION
  // =========================================================================
  function initNavbar() {
    const topbar = document.querySelector('[data-topbar]');
    if (topbar) {
      const syncScroll = () => topbar.classList.toggle('is-scrolled', window.scrollY > 14);
      syncScroll();
      window.addEventListener('scroll', syncScroll, { passive: true });
    }

    const toggleBtn = document.querySelector('[data-mobile-toggle]');
    const drawer = document.getElementById('mobile-nav-drawer');
    if (toggleBtn && drawer) {
      const setOpen = (open) => {
        toggleBtn.setAttribute('aria-expanded', String(open));
        drawer.hidden = !open;
      };
      toggleBtn.addEventListener('click', (ev) => {
        ev.stopPropagation();
        setOpen(drawer.hidden);
      });
      drawer.querySelectorAll('[data-mobile-link]').forEach((link) => {
        link.addEventListener('click', () => setOpen(false));
      });
      document.addEventListener('click', (ev) => {
        if (!drawer.hidden && !drawer.contains(ev.target) && !toggleBtn.contains(ev.target)) {
          setOpen(false);
        }
      });
      document.addEventListener('keydown', (ev) => {
        if (ev.key === 'Escape' && !drawer.hidden) setOpen(false);
      });
      window.addEventListener('resize', () => {
        if (!drawer.hidden && window.innerWidth >= 900) {
          setOpen(false);
        }
      });
    }
  }

  function initCornerBookmarks() {
    const bookmarkLinks = Array.from(document.querySelectorAll('[data-bookmark-target]'));
    const topBtn = document.querySelector('[data-scroll-top]');

    if (topBtn) {
      topBtn.addEventListener('click', () => {
        window.scrollTo({ top: 0, behavior: REDUCED_MOTION ? 'auto' : 'smooth' });
      });
    }

    if (!bookmarkLinks.length) return;

    const sectionIds = bookmarkLinks.map((link) => link.getAttribute('data-bookmark-target')).filter(Boolean);
    const sections = sectionIds.map((id) => document.getElementById(id)).filter(Boolean);
    if (!sections.length) return;

    const setActiveBookmark = (activeId) => {
      bookmarkLinks.forEach((link) => {
        const isCurrent = link.getAttribute('data-bookmark-target') === activeId;
        link.classList.toggle('is-active', isCurrent);
        if (isCurrent) {
          link.setAttribute('aria-current', 'location');
        } else {
          link.removeAttribute('aria-current');
        }
      });
    };

    if (typeof IntersectionObserver !== 'undefined') {
      const visibleRatios = new Map();
      const observer = new IntersectionObserver(
        (entries) => {
          entries.forEach((entry) => {
            visibleRatios.set(entry.target.id, entry.isIntersecting ? entry.intersectionRatio : 0);
          });

          let bestId = '';
          let bestRatio = 0;
          sections.forEach((sec) => {
            const ratio = visibleRatios.get(sec.id) || 0;
            if (ratio > bestRatio) {
              bestRatio = ratio;
              bestId = sec.id;
            }
          });
          if (bestId) setActiveBookmark(bestId);
        },
        { rootMargin: '-18% 0px -42% 0px', threshold: [0, 0.15, 0.35, 0.6, 0.9] },
      );

      sections.forEach((sec) => observer.observe(sec));
    }

    // Ensure "Get" highlights reliably when scrolled to the very bottom
    window.addEventListener(
      'scroll',
      () => {
        if (window.innerHeight + window.scrollY >= document.documentElement.scrollHeight - 40) {
          setActiveBookmark('download');
        }
      },
      { passive: true },
    );
  }

  function initShareCopy() {
    const buttons = Array.from(document.querySelectorAll('[data-copy-share]'));
    if (!buttons.length) return;

    buttons.forEach((btn) => {
      const label = btn.querySelector('[data-copy-share-label]');
      const defaultText = label ? label.textContent || 'Copy link for friends' : '';
      const isCompact = btn.hasAttribute('data-copy-share-compact');
      let timer = null;

      btn.addEventListener('click', async () => {
        const shareUrl = window.location.origin + window.location.pathname;
        try {
          await navigator.clipboard.writeText(shareUrl);
        } catch {
          const tmp = document.createElement('input');
          tmp.value = shareUrl;
          document.body.appendChild(tmp);
          tmp.select();
          document.execCommand('copy');
          tmp.remove();
        }
        btn.classList.add('is-copied');
        if (label) label.textContent = isCompact ? 'Copied' : 'Link copied!';
        pulseShader(0.55);
        if (timer) clearTimeout(timer);
        timer = setTimeout(() => {
          btn.classList.remove('is-copied');
          if (label) label.textContent = defaultText;
        }, 2200);
      });
    });
  }

  function formatBytes(bytes) {
    if (!bytes || typeof bytes !== 'number') return '';
    return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
  }

  function isAllowedReleaseUrl(rawUrl) {
    if (typeof rawUrl !== 'string' || !rawUrl) return false;
    try {
      const u = new URL(rawUrl);
      if (u.protocol !== 'https:') return false;
      if (u.hostname === 'github.com') {
        return u.pathname.startsWith('/Banisher2005/Banix/');
      }
      return (
        u.hostname === 'objects.githubusercontent.com' ||
        u.hostname === 'release-assets.githubusercontent.com'
      );
    } catch {
      return false;
    }
  }

  async function hydrateLatestRelease() {
    try {
      const res = await fetch(`https://api.github.com/repos/${REPO_SLUG}/releases/latest`, {
        headers: { Accept: 'application/vnd.github+json' },
      });
      if (!res.ok) return;
      const release = await res.json();
      const tag = typeof release.tag_name === 'string' && release.tag_name ? release.tag_name : FALLBACK_VERSION;
      const assets = Array.isArray(release.assets) ? release.assets : [];

      const portable =
        assets.find((a) => /portable.*\.zip$/i.test(a.name || '')) ||
        assets.find((a) => /\.zip$/i.test(a.name || ''));
      const sums = assets.find((a) => /sha256sums/i.test(a.name || ''));

      document.querySelectorAll('[data-release-tag]').forEach((el) => {
        el.textContent = tag;
      });

      const ctaLabel = document.querySelector('[data-portable-cta-label]');
      if (ctaLabel) ctaLabel.textContent = `Download Banix ${tag}`;

      if (portable && isAllowedReleaseUrl(portable.browser_download_url)) {
        document.querySelectorAll('[data-portable-link]').forEach((el) => {
          el.setAttribute('href', portable.browser_download_url);
        });
        const pLabel = document.querySelector('[data-portable-label]');
        if (pLabel) pLabel.textContent = `Download Portable ZIP (${tag})`;
        const sz = formatBytes(portable.size);
        const pMeta = document.querySelector('[data-portable-meta]');
        if (pMeta) {
          pMeta.textContent = `${portable.name}${sz ? ` · ${sz}` : ''} · Windows 10/11 64-bit · portable build`;
        }
        const heroMeta = document.querySelector('[data-hero-build-meta]');
        if (heroMeta) {
          heroMeta.textContent = `${tag} Portable${sz ? ` · ${sz}` : ''} · ${portable.name}`;
        }
      }

      if (sums && isAllowedReleaseUrl(sums.browser_download_url)) {
        document.querySelectorAll('[data-sums-link]').forEach((el) => {
          el.setAttribute('href', sums.browser_download_url);
        });
      }

      if (isAllowedReleaseUrl(release.html_url)) {
        document.querySelectorAll('[data-release-notes-link]').forEach((el) => {
          el.setAttribute('href', release.html_url);
        });
      }
    } catch {
      // Keep static fallback links pointing to GitHub Releases /latest
    }
  }

  document.addEventListener('DOMContentLoaded', () => {
    initNavbar();
    initCornerBookmarks();
    initMeters();
    initPhaseScope();
    initConsoleInteractions();
    initGlowCards();
    initMagneticButtons();
    initScrollReveals();
    startMeterLoop();
    initShareCopy();
    void hydrateLatestRelease();
  });

  window.addEventListener('banix:revealed', () => {
    refreshSlidingPill();
  });
})();
