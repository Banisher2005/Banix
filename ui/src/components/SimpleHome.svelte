<script lang="ts">
  import { createEventDispatcher, onDestroy } from 'svelte';
  import type { AudioDevice, LiveSession, MicStatusKind } from '../lib/ipc';
  import VoiceVisualizer from './VoiceVisualizer.svelte';

  export let micLevel = 0;
  export let micBands: number[] = [];
  export let micMuted = false;
  export let voiceClarity = true;
  export let micStatus: MicStatusKind = 'ok';
  export let captureDevices: AudioDevice[] = [];
  export let selectedMicDeviceId = '';
  export let sessions: LiveSession[] = [];
  export let musicPid = 0;
  export let musicVolumePct = 100;
  export let musicBalancePct = 50;
  export let autoDuckEnabled = true;
  export let sendMusicToMic = false;
  export let b1Clipping = false;
  export let hearMyself = false;
  export let renderDevices: AudioDevice[] = [];
  export let selectedHeadphoneId = '';
  export let virtualCableDetected = false;
  export let pendingKeys: Record<string, boolean> = {};
  export let errorKeys: Record<string, boolean> = {};

  const CABLE_MIC_NAME = 'CABLE Output (VB-Audio Virtual Cable)';
  const SILENCE_LIN_70DB = 0.0003162;

  let lastHeardAt = 0;
  let silentSince = Date.now();
  let nowTs = Date.now();
  let copiedName = false;
  let copyTimer: ReturnType<typeof setTimeout> | null = null;
  let pressedKey = '';

  const tickTimer = setInterval(() => {
    nowTs = Date.now();
  }, 250);

  onDestroy(() => {
    clearInterval(tickTimer);
    if (copyTimer) clearTimeout(copyTimer);
  });

  const dispatch = createEventDispatcher<{
    selectMic: { deviceId: string };
    toggleClarity: { enabled: boolean };
    toggleMicMute: { muted: boolean };
    openMicSettings: void;
    pickMusicApp: { pid: number; exe: string };
    musicVolumeChange: { pct: number };
    musicBalanceChange: { pct: number };
    toggleDucking: { enabled: boolean };
    toggleMusicToMic: { enabled: boolean };
    toggleHearMyself: { enabled: boolean };
    getVbCable: void;
    recheckVbCable: void;
  }>();

  function press(key: string) {
    pressedKey = key;
    setTimeout(() => {
      if (pressedKey === key) pressedKey = '';
    }, 180);
  }

  $: {
    if (micStatus !== 'ok') {
      lastHeardAt = 0;
    } else if (micLevel >= SILENCE_LIN_70DB) {
      lastHeardAt = Date.now();
      silentSince = lastHeardAt;
    }
  }

  $: silentOver3s = micStatus === 'ok' && nowTs - silentSince >= 3000;
  $: heardRecently = micStatus === 'ok' && lastHeardAt > 0 && nowTs - lastHeardAt < 1500;
  $: micStatusMessage =
    micStatus === 'access_denied'
      ? 'Windows is blocking your microphone'
      : micStatus === 'in_use'
        ? 'Another app is using your microphone'
        : micStatus === 'no_device'
          ? 'No microphone detected'
          : micStatus === 'muted'
            ? 'Your microphone is muted in Windows'
            : micStatus === 'wrong_default'
              ? 'Your microphone is pointed at the virtual cable'
              : heardRecently
                ? 'Hearing you well'
                : silentOver3s
                  ? 'No sound heard. Try speaking.'
                  : 'Listening — speak to check your mic';

  $: activeHeadphone =
    renderDevices.find((d) => d.id === selectedHeadphoneId || d.name === selectedHeadphoneId) ??
    renderDevices.find((d) => d.default_console);
  $: isBluetoothHeadphones = Boolean(activeHeadphone?.is_bluetooth);

  $: cleanSessions = sessions.filter((s) => s.pid > 0);

  async function onCopyCableName() {
    press('copy-cable');
    copiedName = true;
    if (copyTimer) clearTimeout(copyTimer);
    copyTimer = setTimeout(() => {
      copiedName = false;
    }, 1500);
    if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
      try {
        await navigator.clipboard.writeText(CABLE_MIC_NAME);
      } catch {
        // Ignore clipboard errors in non-HTTPS contexts
      }
    }
  }
</script>

<div class="simple-root" data-testid="simple-mode">
  <div class="simple-grid">
    <section class="glass-card hero-voice" aria-label="Your voice">
      <div class="card-header">
        <div>
          <h2>Your voice</h2>
          <p class="subtitle">Clean microphone level going into your virtual mic</p>
        </div>
        <select
          class="ctrl-select"
          aria-label="Choose your microphone"
          value={selectedMicDeviceId}
          on:change={(e) => dispatch('selectMic', { deviceId: e.currentTarget.value })}
        >
          <option value="">Default Windows microphone</option>
          {#each captureDevices as dev}
            <option value={dev.id}>{dev.name}</option>
          {/each}
        </select>
      </div>

      <VoiceVisualizer
        level={micLevel}
        bands={micBands}
        micError={micStatus !== 'ok'}
        muted={micMuted}
      />

      <div class="mic-status-row" data-testid="simple-mic-status">
        <span
          class="status-dot"
          class:good={micStatus === 'ok' && heardRecently}
          class:bad={micStatus !== 'ok'}
          class:idle={micStatus === 'ok' && !heardRecently}
        ></span>
        <span class="status-text">{micStatusMessage}</span>
        {#if micStatus === 'access_denied'}
          <button
            type="button"
            class="ctrl-btn accent"
            data-testid="mic-fix-btn"
            on:click={() => dispatch('openMicSettings')}
          >
            Open Windows mic settings
          </button>
        {/if}
      </div>

      <div class="voice-controls">
        <button
          type="button"
          class="ctrl-btn toggle-card"
          class:is-on={voiceClarity}
          class:is-pressed={pressedKey === 'clarity'}
          class:is-pending={Boolean(pendingKeys['clarity'])}
          class:is-error={Boolean(errorKeys['clarity'])}
          aria-pressed={voiceClarity}
          data-testid="simple-voice-clarity"
          on:pointerdown={() => press('clarity')}
          on:click={() => {
            press('clarity');
            dispatch('toggleClarity', { enabled: !voiceClarity });
          }}
        >
          <div class="toggle-top">
            <span class="toggle-title">Voice Clarity</span>
            <span class="state-chip">{voiceClarity ? '✓ On' : 'Off'}</span>
          </div>
          <span class="toggle-desc">Removes keyboard taps, fan hum and harsh peaks</span>
        </button>

        <button
          type="button"
          class="ctrl-btn hero-mute"
          class:is-danger={micMuted}
          class:is-pressed={pressedKey === 'mute-0'}
          class:is-pending={Boolean(pendingKeys['mute-0'])}
          class:is-error={Boolean(errorKeys['mute-0'])}
          aria-pressed={micMuted}
          data-testid="simple-mute-voice"
          on:pointerdown={() => press('mute-0')}
          on:click={() => {
            press('mute-0');
            dispatch('toggleMicMute', { muted: !micMuted });
          }}
        >
          {micMuted ? '✓ Voice muted' : 'Mute my voice'}
        </button>
      </div>
    </section>

    <div class="right-stack">
      <section class="glass-card" aria-label="Play music in my mic">
        <div class="card-header">
          <div>
            <h2>Play music in my mic</h2>
            <p class="subtitle">Mix music or soundboard audio with your voice</p>
          </div>
          <button
            type="button"
            class="ctrl-btn pill-toggle"
            class:is-on={sendMusicToMic}
            class:is-pressed={pressedKey === 'route-4-2'}
            class:is-pending={Boolean(pendingKeys['route-4-2'])}
            class:is-error={Boolean(errorKeys['route-4-2'])}
            aria-pressed={sendMusicToMic}
            data-testid="simple-music-toggle"
            on:pointerdown={() => press('route-4-2')}
            on:click={() => {
              press('route-4-2');
              dispatch('toggleMusicToMic', { enabled: !sendMusicToMic });
            }}
          >
            {sendMusicToMic ? '✓ Send to my mic: On' : 'Send to my mic: Off'}
          </button>
        </div>

        {#if cleanSessions.length === 0}
          <div class="empty-box" data-testid="simple-music-empty">
            Start music in any app, then pick it here.
          </div>
        {:else}
          <label class="field">
            <span>Choose app playing audio</span>
            <select
              class="ctrl-select"
              aria-label="App for Play music in my mic"
              value={musicPid || ''}
              on:change={(e) => {
                const pid = Number(e.currentTarget.value);
                const found = cleanSessions.find((s) => s.pid === pid);
                if (pid > 0 && found) {
                  dispatch('pickMusicApp', {
                    pid,
                    exe: found.display_name || found.name || `App ${pid}`,
                  });
                }
              }}
            >
              <option value="">Pick an app...</option>
              {#each cleanSessions as s}
                <option value={s.pid}>
                  {s.active ? '● playing now — ' : ''}{s.display_name || s.name}
                </option>
              {/each}
            </select>
          </label>
        {/if}

        <div class="slider-row">
          <div class="slider-labels">
            <label for="simple-music-vol">Music loudness in mic</label>
            <span>{musicVolumePct}%</span>
          </div>
          <input
            id="simple-music-vol"
            class="studio-slider-h"
            type="range"
            min="0"
            max="100"
            step="1"
            value={musicVolumePct}
            aria-label="Music loudness in mic"
            on:input={(e) =>
              dispatch('musicVolumeChange', { pct: Number(e.currentTarget.value) })}
          />
          <span class="fine-note">Adjusts what listeners hear in your mic; your own headphone volume stays in Windows.</span>
        </div>

        <div class="slider-row">
          <div class="slider-labels">
            <label for="simple-music-balance">Music vs my voice</label>
            <span>
              {musicBalancePct < 45
                ? 'More voice'
                : musicBalancePct > 55
                  ? 'More music'
                  : 'Balanced'}
            </span>
          </div>
          <input
            id="simple-music-balance"
            class="studio-slider-h"
            type="range"
            min="0"
            max="100"
            step="1"
            value={musicBalancePct}
            aria-label="Music vs my voice"
            on:input={(e) =>
              dispatch('musicBalanceChange', { pct: Number(e.currentTarget.value) })}
          />
        </div>

        <button
          type="button"
          class="ctrl-btn duck-toggle"
          class:is-on={autoDuckEnabled}
          class:is-pressed={pressedKey === 'ducking'}
          class:is-pending={Boolean(pendingKeys['ducking'])}
          class:is-error={Boolean(errorKeys['ducking'])}
          aria-pressed={autoDuckEnabled}
          data-testid="simple-duck-toggle"
          on:pointerdown={() => press('ducking')}
          on:click={() => {
            press('ducking');
            dispatch('toggleDucking', { enabled: !autoDuckEnabled });
          }}
        >
          <span>Lower music when I talk</span>
          <span class="state-chip">{autoDuckEnabled ? '✓ On (-10 dB)' : 'Off'}</span>
        </button>

        {#if b1Clipping}
          <p class="clip-warning" data-testid="simple-clip-warning">
            Sound peaked high — safety limiter protected your mic. Lower Music loudness slightly.
          </p>
        {/if}
      </section>

      <section class="glass-card" aria-label="Hear myself">
        <div class="card-header">
          <div>
            <h2>Hear myself</h2>
            <p class="subtitle">Play your cleaned voice back into your headphones</p>
          </div>
          <button
            type="button"
            class="ctrl-btn pill-toggle"
            class:is-on={hearMyself}
            class:is-pressed={pressedKey === 'route-0-0'}
            class:is-pending={Boolean(pendingKeys['route-0-0'])}
            class:is-error={Boolean(errorKeys['route-0-0'])}
            aria-pressed={hearMyself}
            data-testid="simple-hear-myself"
            on:pointerdown={() => press('route-0-0')}
            on:click={() => {
              press('route-0-0');
              dispatch('toggleHearMyself', { enabled: !hearMyself });
            }}
          >
            {hearMyself ? '✓ On' : 'Off'}
          </button>
        </div>

        {#if isBluetoothHeadphones}
          <p class="bt-warning" data-testid="simple-bt-warning">
            Bluetooth adds about 0.2 s of delay, so you'd hear an echo. Best with wired headphones.
          </p>
        {:else}
          <p class="fine-note">
            Off by default. Turn on briefly to hear how Voice Clarity sounds.
          </p>
        {/if}
      </section>
    </div>
  </div>

  <footer class="glass-card last-step" data-testid="simple-last-step">
    {#if virtualCableDetected}
      <div class="last-step-row">
        <p>
          In Discord or OBS, choose this as your microphone:
          <code>{CABLE_MIC_NAME}</code>
        </p>
        <button
          type="button"
          class="ctrl-btn accent"
          class:is-pressed={pressedKey === 'copy-cable'}
          data-testid="copy-cable-btn"
          on:click={onCopyCableName}
        >
          {copiedName ? '✓ Copied' : 'Copy name'}
        </button>
      </div>
    {:else}
      <div class="last-step-row">
        <p>
          Install free VB-Cable so Discord and OBS can use Banix as a microphone, then click Re-check.
        </p>
        <div class="last-btns">
          <button type="button" class="ctrl-btn accent" on:click={() => dispatch('getVbCable')}>
            Download VB-Cable
          </button>
          <button type="button" class="ctrl-btn" on:click={() => dispatch('recheckVbCable')}>
            Re-check
          </button>
        </div>
      </div>
    {/if}
  </footer>
</div>

<style>
  .simple-root {
    display: flex;
    flex-direction: column;
    gap: 14px;
    flex: 1;
  }
  .simple-grid {
    display: grid;
    grid-template-columns: 1.25fr 1fr;
    gap: 14px;
    flex: 1;
  }
  .right-stack {
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
  .glass-card {
    background: var(--glass-bg, rgba(16, 18, 22, 0.56));
    backdrop-filter: blur(20px) saturate(140%);
    -webkit-backdrop-filter: blur(20px) saturate(140%);
    border: 1px solid rgba(255, 255, 255, 0.1);
    box-shadow: 0 10px 40px rgba(0, 0, 0, 0.45), inset 0 1px 0 rgba(255, 255, 255, 0.06);
    border-radius: 16px;
    padding: 16px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  @supports not (backdrop-filter: blur(1px)) {
    .glass-card {
      background: rgba(20, 22, 26, 0.94);
    }
  }
  .hero-voice {
    justify-content: space-between;
  }
  .card-header {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 10px;
    flex-wrap: wrap;
  }
  h2 {
    margin: 0;
    font-size: 16px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .subtitle {
    margin: 2px 0 0;
    font-size: 12.5px;
    color: var(--text-secondary);
  }
  .ctrl-select {
    background: rgba(10, 12, 16, 0.72);
    color: var(--text-primary);
    border: 1px solid rgba(255, 255, 255, 0.14);
    border-radius: 10px;
    padding: 7px 10px;
    font-size: 12.5px;
    max-width: 100%;
  }
  .mic-status-row {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    min-height: 28px;
  }
  .status-dot {
    width: 9px;
    height: 9px;
    border-radius: 999px;
    flex-shrink: 0;
  }
  .status-dot.good {
    background: #4ade80;
    box-shadow: 0 0 8px rgba(74, 222, 128, 0.65);
  }
  .status-dot.bad {
    background: #ef5b6b;
  }
  .status-dot.idle {
    background: #94a3b8;
  }
  .status-text {
    font-size: 13px;
    font-weight: 500;
    color: var(--text-primary);
    flex: 1;
  }
  .voice-controls {
    display: grid;
    grid-template-columns: 1.3fr 1fr;
    gap: 10px;
  }
  .ctrl-btn {
    border-radius: 10px;
    border: 1px solid rgba(255, 255, 255, 0.14);
    background: rgba(255, 255, 255, 0.06);
    color: var(--text-primary);
    padding: 9px 12px;
    font-size: 13px;
    font-weight: 500;
    cursor: pointer;
    transition: transform 90ms ease, background-color 120ms ease, border-color 120ms ease;
  }
  .ctrl-btn:hover {
    background: rgba(255, 255, 255, 0.12);
    border-color: rgba(255, 255, 255, 0.24);
  }
  .ctrl-btn.is-pressed {
    transform: scale(0.97);
    filter: brightness(1.15);
  }
  .ctrl-btn.is-pending {
    opacity: 0.72;
  }
  .ctrl-btn.is-error {
    border-color: #ef5b6b;
    animation: shakeBtn 300ms ease;
  }
  @keyframes shakeBtn {
    0%, 100% { transform: translateX(0); }
    25% { transform: translateX(-3px); }
    75% { transform: translateX(3px); }
  }
  .ctrl-btn.is-on {
    background: rgba(14, 42, 60, 0.84);
    border-color: rgba(56, 189, 248, 0.72);
    color: #eef9ff;
  }
  .ctrl-btn.is-danger {
    background: rgba(74, 22, 30, 0.86);
    border-color: #ef5b6b;
    color: #ffe2e6;
  }
  .ctrl-btn.accent {
    background: rgba(12, 46, 68, 0.88);
    border-color: #38bdf8;
    color: #f0f9ff;
    font-weight: 600;
  }
  .toggle-card {
    text-align: left;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  .toggle-top {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
  }
  .toggle-title {
    font-weight: 600;
    font-size: 13.5px;
  }
  .state-chip {
    font-size: 11.5px;
    font-weight: 600;
    padding: 2px 7px;
    border-radius: 999px;
    background: rgba(255, 255, 255, 0.1);
  }
  .toggle-desc {
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .hero-mute {
    font-size: 14px;
    font-weight: 600;
  }
  .field {
    display: flex;
    flex-direction: column;
    gap: 6px;
    font-size: 12.5px;
    color: var(--text-secondary);
  }
  .empty-box {
    padding: 11px 12px;
    border-radius: 10px;
    background: rgba(255, 255, 255, 0.04);
    border: 1px dashed rgba(255, 255, 255, 0.16);
    font-size: 12.5px;
    color: var(--text-secondary);
  }
  .slider-row {
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .slider-labels {
    display: flex;
    justify-content: space-between;
    font-size: 12.5px;
    color: var(--text-primary);
  }
  .bt-warning {
    margin: 0;
    padding: 9px 11px;
    border-radius: 10px;
    background: rgba(245, 184, 74, 0.14);
    border: 1px solid rgba(245, 184, 74, 0.45);
    color: #fde6b4;
    font-size: 12.5px;
  }
  .duck-toggle {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
    width: 100%;
  }
  .clip-warning {
    margin: 0;
    padding: 8px 10px;
    border-radius: 10px;
    background: rgba(239, 91, 107, 0.16);
    border: 1px solid rgba(239, 91, 107, 0.55);
    color: #ffd7dc;
    font-size: 12px;
  }
  .fine-note {
    margin: 0;
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .last-step {
    padding: 12px 16px;
  }
  .last-step-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
  }
  .last-step-row p {
    margin: 0;
    font-size: 13px;
    color: var(--text-primary);
  }
  .last-step-row code {
    padding: 3px 8px;
    border-radius: 8px;
    background: rgba(56, 189, 248, 0.12);
    border: 1px solid rgba(56, 189, 248, 0.35);
    color: #bae6fd;
    font-size: 12.5px;
  }
  .last-btns {
    display: flex;
    gap: 8px;
  }
  @media (max-height: 660px) {
    .simple-root {
      gap: 8px;
    }
    .simple-grid {
      gap: 8px;
    }
    .right-stack {
      gap: 8px;
    }
    .glass-card {
      padding: 9px 12px;
      gap: 6px;
    }
    .subtitle,
    .fine-note {
      display: none;
    }
    .ctrl-btn {
      padding: 6px 10px;
      font-size: 12.5px;
    }
    .slider-row {
      gap: 3px;
    }
    .last-step {
      padding: 8px 12px;
    }
  }
  @media (max-width: 880px) {
    .simple-grid,
    .voice-controls {
      grid-template-columns: 1fr;
    }
  }
</style>
