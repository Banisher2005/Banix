(() => {
  'use strict';

  const REPO_SLUG = 'Banisher2005/Banix';
  const FALLBACK_VERSION = 'v0.5.0';
  const BT_LATENCY_MS = 160;
  const REDUCED_MOTION =
    typeof window !== 'undefined' &&
    window.matchMedia &&
    window.matchMedia('(prefers-reduced-motion: reduce)').matches;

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
  // REAL WEB AUDIO API DEMO SYNTHESIZER (Muted until user clicks "Listen")
  // =========================================================================
  class BanixDemoAudio {
    constructor() {
      this.ctx = null;
      this.isRunning = false;
      this.stepTimer = null;
      this.stepIndex = 0;

      // Audio graph nodes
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
      this.musicBus.gain.value = 0.6;

      this.duckGain = this.ctx.createGain();
      this.duckGain.gain.value = 1.0;

      // Dual-path output delay demo (Bluetooth fixed 160 ms vs Wired variable 0-500 ms)
      this.btDelay = this.ctx.createDelay(0.6);
      this.btDelay.delayTime.value = BT_LATENCY_MS / 1000;
      this.btGain = this.ctx.createGain();
      this.btGain.gain.value = 0.5;

      this.wiredDelay = this.ctx.createDelay(0.6);
      this.wiredDelay.delayTime.value = state.syncDelayMs / 1000;
      this.wiredGain = this.ctx.createGain();
      this.wiredGain.gain.value = 0.08;

      this.voiceGain = this.ctx.createGain();
      this.voiceGain.gain.value = 0.0;

      this.masterGain = this.ctx.createGain();
      this.masterGain.gain.value = 0.28;

      // Warm studio low-pass filter for pleasant lo-fi Rhodes timbre
      const filter = this.ctx.createBiquadFilter();
      filter.type = 'lowpass';
      filter.frequency.value = 1650;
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

    start() {
      this.initGraph();
      if (!this.ctx) return false;

      if (this.ctx.state === 'suspended') {
        void this.ctx.resume();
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

      // Warm lo-fi 4-chord loop: Fmaj7 -> Em7 -> Dm7 -> Cmaj7
      const chords = [
        [174.61, 220.0, 261.63, 329.63],
        [164.81, 196.0, 246.94, 293.66],
        [146.83, 174.61, 220.0, 261.63],
        [130.81, 164.81, 196.0, 246.94],
      ];

      const beat = this.stepIndex % 8;
      const chord = chords[Math.floor(beat / 2) % chords.length];

      // Soft chord stab on even beats
      if (beat % 2 === 0) {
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

      // Soft muted woodblock / kick pulse so Bluetooth vs Wired sync delay is super clear to hear!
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

      // Gentle simulated voice cadence pulse when talking in Scenario 2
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

        // Combine wired devices for the delayed branch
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
        // Compute live app send level
        let appLevel = 0;
        Object.values(state.apps).forEach((app) => {
          if (app.live) appLevel += (app.vol / 100) * 0.55;
        });
        appLevel = Math.min(0.9, appLevel);

        // Apply real Auto-Duck reduction in dB when user simulates talking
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
        // Scenario 3: For Nerds studio mix level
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
    // Fast attack, smooth studio release
    const rate = clamped > m.current ? 0.42 : 0.16;
    m.current += (clamped - m.current) * rate;
    if (m.current < 0.005) m.current = 0;

    const litCount = Math.round(m.current * m.count);
    for (let i = 0; i < m.count; i++) {
      const seg = m.segs[i];
      if (i < litCount) {
        const ratio = (i + 1) / m.count;
        if (ratio > 0.9) {
          seg.className = 'led-seg is-lit-red';
        } else if (ratio > 0.72) {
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
  let scopeH = 76;

  function initPhaseScope() {
    const canvas = document.getElementById('phase-scope-canvas');
    if (!canvas || !canvas.getContext) return;
    phaseScopeCtx = canvas.getContext('2d');

    const resizeScope = () => {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      scopeW = canvas.clientWidth || 420;
      scopeH = canvas.clientHeight || 76;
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

    ctx.fillStyle = '#060709';
    ctx.fillRect(0, 0, scopeW, scopeH);

    const midY = scopeH / 2;

    // Fine reticle
    ctx.strokeStyle = '#1a1d26';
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

    // Convert ms offset into visible radians shift across the window
    const phaseShiftRad = (offsetMs / 160) * 2.25;
    const amp = (scopeH * 0.34) * (0.35 + signalAmp * 0.65);
    const samples = 140;

    // Trace 1: Bluetooth Earbuds reference (~160 ms)
    ctx.strokeStyle = 'rgba(152, 157, 168, 0.72)';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    for (let i = 0; i <= samples; i++) {
      const u = i / samples;
      const x = u * scopeW;
      const env = Math.sin(u * Math.PI);
      const y =
        midY +
        (Math.sin(u * Math.PI * 5 - tSec * 4.6) * 0.72 +
          Math.sin(u * Math.PI * 10 - tSec * 4.6) * 0.28) *
          amp *
          env;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.stroke();

    // Trace 2: Wired Speakers (shifted by user's Sync Delay slider; locks to LED Green when aligned)
    ctx.strokeStyle = isAligned ? '#22c57e' : '#e85d2a';
    ctx.lineWidth = isAligned ? 2.0 : 1.6;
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
  }

  // =========================================================================
  // UI BINDINGS & INTERACTIVITY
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

    // Sync delay & phase readout
    const delayLabel = document.querySelector('[data-sync-delay-label]');
    if (delayLabel) delayLabel.textContent = `${state.syncDelayMs} ms`;

    const phaseEl = document.querySelector('[data-phase-readout]');
    const absOffset = Math.abs(state.syncDelayMs - BT_LATENCY_MS);
    if (phaseEl) {
      if (absOffset <= 3) {
        phaseEl.textContent = 'Aligned — 0 ms phase offset';
        phaseEl.classList.add('is-aligned');
      } else {
        phaseEl.textContent = `${absOffset} ms phase offset`;
        phaseEl.classList.remove('is-aligned');
      }
    }

    document.querySelectorAll('[data-sync-preset]').forEach((btn) => {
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
    // 1. Scenario Tabs
    const tabBar = document.querySelector('[data-scenario-tabs]');
    if (tabBar) {
      const tabs = Array.from(tabBar.querySelectorAll('[data-scenario]'));
      const panels = Array.from(document.querySelectorAll('[data-panel]'));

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

    // 2. Demo Web Audio Toggle
    const audioBtn = document.querySelector('[data-audio-toggle]');
    const audioLabel = document.querySelector('[data-audio-label]');
    if (audioBtn) {
      audioBtn.addEventListener('click', () => {
        if (!state.demoPlaying) {
          const started = demoAudio.start();
          state.demoPlaying = Boolean(started);
        } else {
          demoAudio.stop();
          state.demoPlaying = false;
        }
        audioBtn.classList.toggle('is-playing', state.demoPlaying);
        audioBtn.setAttribute('aria-pressed', String(state.demoPlaying));
        if (audioLabel) {
          audioLabel.textContent = state.demoPlaying ? 'Stop demo audio' : 'Listen to demo';
        }
        if (window.BanixAudioBus) {
          window.BanixAudioBus.demoPlaying = state.demoPlaying;
        }
      });
    }

    // 3. Scenario 1 Controls (Master, Sync Delay, Devices, 2% Win Warning)
    const masterVolSlider = document.querySelector('[data-master-vol]');
    if (masterVolSlider) {
      masterVolSlider.addEventListener('input', () => {
        state.masterVol = Number(masterVolSlider.value);
        if (state.masterMuted && state.masterVol > 0) state.masterMuted = false;
        updateOutputsUI();
      });
    }

    const masterMuteBtn = document.querySelector('[data-master-mute]');
    if (masterMuteBtn) {
      masterMuteBtn.addEventListener('click', () => {
        state.masterMuted = !state.masterMuted;
        updateOutputsUI();
      });
    }

    const syncSlider = document.querySelector('[data-sync-delay]');
    if (syncSlider) {
      syncSlider.addEventListener('input', () => {
        let val = Number(syncSlider.value);
        // Gentle tactile detent right at 160 ms so visitors feel the lock
        if (Math.abs(val - BT_LATENCY_MS) <= 2) {
          val = BT_LATENCY_MS;
          syncSlider.value = String(val);
        }
        state.syncDelayMs = val;
        updateOutputsUI();
      });
    }

    document.querySelectorAll('[data-sync-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.syncDelayMs = Number(btn.getAttribute('data-sync-preset'));
        if (syncSlider) syncSlider.value = String(state.syncDelayMs);
        updateOutputsUI();
      });
    });

    document.querySelectorAll('[data-device-id]').forEach((row) => {
      const id = row.getAttribute('data-device-id');
      const dev = state.devices[id];
      if (!dev) return;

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
          updateOutputsUI();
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
          demoAudio.syncParameters();
        });
      }

      if (muteBtn) {
        muteBtn.addEventListener('click', () => {
          dev.muted = !dev.muted;
          muteBtn.classList.toggle('is-muted', dev.muted);
          muteBtn.setAttribute('aria-pressed', String(dev.muted));
          muteBtn.textContent = dev.muted ? 'Muted' : 'Mute';
          demoAudio.syncParameters();
        });
      }

      if (fixBtn && warnBox) {
        fixBtn.addEventListener('click', () => {
          dev.winLow = false;
          dev.vol = 80;
          if (volSlider) volSlider.value = '80';
          if (volLabel) volLabel.textContent = '80%';
          warnBox.hidden = true;
          row.classList.remove('has-warning');
          if (subText) subText.textContent = 'Windows volume restored to 80% — full output active';
          demoAudio.syncParameters();
        });
      }
    });

    // 4. Scenario 2 Controls (Voice Clarity, Mute Mic, Simulate Talking, Auto-Duck, Apps, Kill All)
    const rnBtn = document.querySelector('[data-rnnoise-toggle]');
    if (rnBtn) {
      rnBtn.addEventListener('click', () => {
        state.rnnoise = !state.rnnoise;
        updateMicAppsUI();
      });
    }

    const micMuteBtn = document.querySelector('[data-mic-mute]');
    if (micMuteBtn) {
      micMuteBtn.addEventListener('click', () => {
        state.micMuted = !state.micMuted;
        updateMicAppsUI();
      });
    }

    const talkBtn = document.querySelector('[data-simulate-talk]');
    if (talkBtn) {
      talkBtn.addEventListener('click', () => {
        if (state.micMuted) state.micMuted = false;
        state.talking = !state.talking;
        updateMicAppsUI();
      });
    }

    const autoDuckSwitch = document.querySelector('[data-autoduck-toggle]');
    if (autoDuckSwitch) {
      autoDuckSwitch.addEventListener('click', () => {
        state.autoDuckOn = !state.autoDuckOn;
        autoDuckSwitch.setAttribute('aria-checked', String(state.autoDuckOn));
        updateMicAppsUI();
      });
    }

    document.querySelectorAll('[data-duck-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.duckDb = Number(btn.getAttribute('data-duck-preset'));
        updateMicAppsUI();
      });
    });

    const killAllBtn = document.querySelector('[data-kill-all-mic]');
    if (killAllBtn) {
      killAllBtn.addEventListener('click', () => {
        Object.values(state.apps).forEach((app) => {
          app.live = false;
        });
        updateMicAppsUI();
      });
    }

    document.querySelectorAll('[data-app-id]').forEach((row) => {
      const id = row.getAttribute('data-app-id');
      const app = state.apps[id];
      if (!app) return;

      const sendBtn = row.querySelector('[data-app-send]');
      const volSlider = row.querySelector('[data-app-vol]');
      const volLabel = row.querySelector('[data-app-vol-label]');

      if (sendBtn) {
        sendBtn.addEventListener('click', () => {
          app.live = !app.live;
          updateMicAppsUI();
        });
      }

      if (volSlider) {
        volSlider.addEventListener('input', () => {
          app.vol = Number(volSlider.value);
          if (volLabel) volLabel.textContent = `${app.vol}%`;
          demoAudio.syncParameters();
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

      const fader = strip.querySelector('[data-strip-fader]');
      const soloBtn = strip.querySelector('[data-strip-solo]');
      const muteBtn = strip.querySelector('[data-strip-mute]');

      if (fader) {
        fader.addEventListener('input', () => {
          ch.db = Number(fader.value);
          updateStudioUI();
        });
      }

      if (soloBtn) {
        soloBtn.addEventListener('click', () => {
          ch.solo = !ch.solo;
          updateStudioUI();
        });
      }

      if (muteBtn) {
        muteBtn.addEventListener('click', () => {
          ch.mute = !ch.mute;
          updateStudioUI();
        });
      }

      strip.querySelectorAll('[data-bus]').forEach((pill) => {
        const bus = pill.getAttribute('data-bus');
        pill.addEventListener('click', () => {
          if (ch.b1Locked && bus === 'B1') {
            if (mixMinusBanner) mixMinusBanner.hidden = false;
            pill.classList.add('is-locked-flash');
            if (lockFlashTimer) clearTimeout(lockFlashTimer);
            lockFlashTimer = setTimeout(() => {
              pill.classList.remove('is-locked-flash');
            }, 900);
            return;
          }
          ch.buses[bus] = !ch.buses[bus];
          updateStudioUI();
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

    let lastFrame = 0;
    const FRAME_INTERVAL = 1000 / 30;

    function tick(now) {
      requestAnimationFrame(tick);
      if (document.hidden) return;
      if (now - lastFrame < FRAME_INTERVAL) return;
      lastFrame = now;

      const t = now * 0.001;

      // Realistic musical envelope (mimics rhythmic playback even when muted)
      const beatPulse = Math.pow(Math.max(0, Math.sin(t * Math.PI * 1.47)), 3);
      const chordSwell = 0.5 + 0.5 * Math.sin(t * 2.1 + 0.4);
      const musicEnv = Math.min(0.92, 0.34 + beatPulse * 0.44 + chordSwell * 0.14);

      // Realistic voice cadence when Simulate Talking is active
      const voiceSyllable =
        0.5 +
        0.3 * Math.sin(t * 14.5) +
        0.2 * Math.sin(t * 23.0 + 1.1);
      const voiceEnv = state.talking && !state.micMuted ? Math.max(0.28, Math.min(0.94, 0.48 + voiceSyllable * 0.44)) : 0;

      // Update Scenario 1 meters & phase scope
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

      // Update Scenario 2 meters
      const noiseFloor = state.micMuted ? 0 : state.rnnoise ? 0.025 : 0.14 + 0.04 * Math.sin(t * 19);
      const micLvl = Math.max(noiseFloor, voiceEnv);
      setMeterValue('mic-voice', micLvl);
      if (micDbEl) {
        const micDb = micLvl <= 0.005 ? -60 : -56 + micLvl * 52;
        micDbEl.textContent = `${micDb.toFixed(1)} dB`;
      }

      const duckLinear =
        state.talking && !state.micMuted && state.autoDuckOn
          ? Math.pow(10, state.duckDb / 20)
          : 1.0;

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

      // Update Scenario 3 studio strip meters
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

      // Active headline master dB readout & gentle CPU telemetry jitter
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
        const cpuVal = 0.38 + activeStreams * 0.03 + (state.demoPlaying ? 0.04 : 0);
        cpuEl.textContent = `${cpuVal.toFixed(2)}% CPU`;
      }

      // Feed subtle live energy into the full-viewport acoustic phase background
      if (window.BanixAudioBus) {
        window.BanixAudioBus.energy = activePeak;
        window.BanixAudioBus.talking = state.scenario === 'mic-apps' ? voiceEnv : 0;
        window.BanixAudioBus.phaseOffsetNorm = Math.min(1, Math.abs(state.syncDelayMs - BT_LATENCY_MS) / 220);
      }
    }

    requestAnimationFrame(tick);
  }

  // =========================================================================
  // NAVBAR, SHARE COPY & GITHUB RELEASES HYDRATION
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
      toggleBtn.addEventListener('click', () => setOpen(drawer.hidden));
      drawer.querySelectorAll('[data-mobile-link]').forEach((link) => {
        link.addEventListener('click', () => setOpen(false));
      });
      document.addEventListener('keydown', (ev) => {
        if (ev.key === 'Escape' && !drawer.hidden) setOpen(false);
      });
    }
  }

  function initShareCopy() {
    const btn = document.querySelector('[data-copy-share]');
    const label = document.querySelector('[data-copy-share-label]');
    if (!btn || !label) return;

    const defaultText = label.textContent || 'Copy link for friends';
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
      label.textContent = 'Copied to clipboard';
      if (timer) clearTimeout(timer);
      timer = setTimeout(() => {
        btn.classList.remove('is-copied');
        label.textContent = defaultText;
      }, 2200);
    });
  }

  function formatBytes(bytes) {
    if (!bytes || typeof bytes !== 'number') return '';
    return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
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

      if (portable && portable.browser_download_url) {
        document.querySelectorAll('[data-portable-link]').forEach((el) => {
          el.setAttribute('href', portable.browser_download_url);
        });
        const pLabel = document.querySelector('[data-portable-label]');
        if (pLabel) pLabel.textContent = `Download Portable ZIP (${tag})`;
        const pMeta = document.querySelector('[data-portable-meta]');
        if (pMeta) {
          const sz = formatBytes(portable.size);
          pMeta.textContent = `${portable.name}${sz ? `, ${sz}` : ''}, Windows 10/11 64-bit, recommended portable build`;
        }
      }

      if (sums && sums.browser_download_url) {
        document.querySelectorAll('[data-sums-link]').forEach((el) => {
          el.setAttribute('href', sums.browser_download_url);
        });
      }

      if (release.html_url) {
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
    initMeters();
    initPhaseScope();
    initConsoleInteractions();
    startMeterLoop();
    initShareCopy();
    void hydrateLatestRelease();
  });
})();
