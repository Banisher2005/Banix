<script lang="ts">
  import { createEventDispatcher, onDestroy } from 'svelte';
  import type { AudioDevice, LiveSession, MicStatusKind } from '../lib/ipc';
  import { Icon } from '../lib/icons';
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
        // Ignore clipboard errors in restricted contexts
      }
    }
  }
</script>

<div class="simple-root" data-testid="simple-mode">
  <div class="simple-grid">
    <section class="console-panel hero-voice" aria-label="Your voice">
      <div class="card-header">
        <div class="heading-wrap">
          <span class="heading-ico" aria-hidden="true">
            <Icon name="mic" size={18} />
          </span>
          <div>
            <h2>Your voice</h2>
            <p class="subtitle">Clean microphone signal routed to your virtual mic</p>
          </div>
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
          class="status-badge-ico"
          class:good={micStatus === 'ok' && heardRecently}
          class:bad={micStatus !== 'ok'}
          class:idle={micStatus === 'ok' && !heardRecently}
          aria-hidden="true"
        >
          <Icon
            name={micStatus !== 'ok' ? 'warning' : heardRecently ? 'check' : 'mic'}
            size={14}
          />
        </span>
        <span class="status-text">{micStatusMessage}</span>
        {#if micStatus === 'access_denied'}
          <button
            type="button"
            class="ctrl-btn accent"
            data-testid="mic-fix-btn"
            on:click={() => dispatch('openMicSettings')}
          >
            <Icon name="settings" size={14} />
            <span>Open Windows mic settings</span>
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
            <span class="toggle-title">Voice clarity</span>
            <span class="state-chip" class:active={voiceClarity}>
              {#if voiceClarity}
                <Icon name="check" size={11} />
              {/if}
              <span>{voiceClarity ? 'On' : 'Off'}</span>
            </span>
          </div>
          <span class="toggle-desc">Removes keyboard taps, fan hum, and harsh peaks</span>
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
          <Icon name={micMuted ? 'mute' : 'speaker'} size={15} />
          <span>{micMuted ? 'Voice muted' : 'Mute my voice'}</span>
        </button>
      </div>
    </section>

    <div class="right-stack">
      <section class="console-card music-card" aria-label="Play music in my mic">
        <div class="card-header">
          <div class="heading-wrap">
            <span class="heading-ico" aria-hidden="true">
              <Icon name="speaker" size={16} />
            </span>
            <div>
              <h2>Play music in my mic</h2>
              <p class="subtitle">Mix music or soundboard audio with your voice</p>
            </div>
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
            <Icon name={sendMusicToMic ? 'check' : 'plug'} size={13} />
            <span>{sendMusicToMic ? 'Send to my mic: On' : 'Send to my mic: Off'}</span>
          </button>
        </div>

        {#if cleanSessions.length === 0}
          <div class="empty-box" data-testid="simple-music-empty">
            <Icon name="app" size={15} />
            <span>Start music in any app, then pick it here.</span>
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
                  {s.active ? 'Playing: ' : ''}{s.display_name || s.name}
                </option>
              {/each}
            </select>
          </label>
        {/if}

        <div class="slider-row">
          <div class="slider-labels">
            <label for="simple-music-vol">Music loudness in mic</label>
            <span class="num">{musicVolumePct}%</span>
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
            <span class="num">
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
          <span class="state-chip" class:active={autoDuckEnabled}>
            {#if autoDuckEnabled}
              <Icon name="check" size={11} />
            {/if}
            <span>{autoDuckEnabled ? 'On (-10 dB)' : 'Off'}</span>
          </span>
        </button>

        {#if b1Clipping}
          <p class="clip-warning" data-testid="simple-clip-warning">
            <Icon name="warning" size={14} />
            <span>Sound peaked high — safety limiter protected your mic. Lower music loudness slightly.</span>
          </p>
        {/if}
      </section>

      <section class="console-card hear-card" aria-label="Hear myself">
        <div class="card-header">
          <div class="heading-wrap">
            <span class="heading-ico" aria-hidden="true">
              <Icon name="headphones" size={16} />
            </span>
            <div>
              <h2>Hear myself</h2>
              <p class="subtitle">Monitor your cleaned voice in headphones</p>
            </div>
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
            {#if hearMyself}
              <Icon name="check" size={13} />
            {/if}
            <span>{hearMyself ? 'On' : 'Off'}</span>
          </button>
        </div>

        {#if isBluetoothHeadphones}
          <p class="bt-warning" data-testid="simple-bt-warning">
            <Icon name="warning" size={14} />
            <span>Bluetooth adds about 0.2 s of delay, so you'd hear an echo. Best with wired headphones.</span>
          </p>
        {:else}
          <p class="fine-note">
            Off by default. Turn on briefly to check how Voice clarity sounds.
          </p>
        {/if}
      </section>
    </div>
  </div>

  <footer class="console-panel last-step" data-testid="simple-last-step">
    {#if virtualCableDetected}
      <div class="last-step-row">
        <p class="last-copy">
          <Icon name="plug" size={15} class="foot-ico" />
          <span>In Discord or OBS, choose this as your microphone:</span>
          <code>{CABLE_MIC_NAME}</code>
        </p>
        <button
          type="button"
          class="ctrl-btn accent"
          class:is-pressed={pressedKey === 'copy-cable'}
          data-testid="copy-cable-btn"
          on:click={onCopyCableName}
        >
          {#if copiedName}
            <Icon name="check" size={14} />
          {/if}
          <span>{copiedName ? 'Copied' : 'Copy name'}</span>
        </button>
      </div>
    {:else}
      <div class="last-step-row">
        <p class="last-copy">
          <Icon name="warning" size={15} class="foot-ico warn" />
          <span>Install free VB-Cable so Discord and OBS can use Banix as a microphone, then click Re-check.</span>
        </p>
        <div class="last-btns">
          <button type="button" class="ctrl-btn accent" on:click={() => dispatch('getVbCable')}>
            <Icon name="plug" size={14} />
            <span>Download VB-Cable</span>
          </button>
          <button type="button" class="ctrl-btn" on:click={() => dispatch('recheckVbCable')}>
            <span>Re-check</span>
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
    gap: 12px;
    flex: 1;
  }
  .simple-grid {
    display: grid;
    grid-template-columns: 1.3fr 1fr;
    gap: 12px;
    flex: 1;
  }
  .right-stack {
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  .console-panel {
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    padding: 16px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  .console-card {
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-card);
    padding: 14px 16px;
    display: flex;
    flex-direction: column;
    gap: 11px;
  }
  .music-card {
    flex: 1 1 auto;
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
  .heading-wrap {
    display: flex;
    align-items: flex-start;
    gap: 9px;
  }
  .heading-ico {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    width: 28px;
    height: 28px;
    border-radius: var(--radius-control);
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    color: var(--accent-primary);
    flex-shrink: 0;
  }
  h2 {
    margin: 0;
    font-size: 15.5px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .subtitle {
    margin: 2px 0 0;
    font-size: 12px;
    color: var(--text-secondary);
  }
  .ctrl-select {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 6px 10px;
    font-size: 12.5px;
    max-width: 100%;
  }
  .mic-status-row {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    min-height: 28px;
    padding: 6px 10px;
    border-radius: var(--radius-control);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
  }
  .status-badge-ico {
    display: inline-flex;
    color: var(--text-muted);
  }
  .status-badge-ico.good {
    color: var(--ok);
  }
  .status-badge-ico.bad {
    color: var(--danger);
  }
  .status-text {
    font-size: 12.5px;
    font-weight: 500;
    color: var(--text-primary);
    flex: 1;
  }
  .voice-controls {
    display: grid;
    grid-template-columns: 1.45fr 1fr;
    gap: 10px;
  }
  .ctrl-btn {
    border-radius: var(--radius-control);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    padding: 8px 12px;
    font-size: 12.5px;
    font-weight: 500;
    cursor: pointer;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    transition: transform 90ms ease, background-color 120ms ease, border-color 120ms ease;
  }
  .ctrl-btn:hover {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }
  .ctrl-btn.is-pressed {
    transform: scale(0.98);
  }
  .ctrl-btn.is-pending {
    opacity: 0.72;
  }
  .ctrl-btn.is-error {
    border-color: var(--danger);
  }
  .ctrl-btn.is-on {
    background: var(--accent-soft);
    border-color: var(--accent-border);
    color: var(--accent-text);
  }
  .ctrl-btn.is-danger {
    background: var(--danger-soft);
    border-color: var(--danger-border);
    color: var(--danger-text);
  }
  .ctrl-btn.accent {
    background: var(--accent-primary);
    border-color: var(--accent-primary);
    color: var(--accent-ink);
    font-weight: 600;
  }
  .ctrl-btn.accent:hover {
    background: var(--accent-primary-hover);
  }
  .toggle-card {
    text-align: left;
    display: flex;
    flex-direction: column;
    align-items: stretch;
    justify-content: center;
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
    font-size: 13px;
  }
  .state-chip {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 11px;
    font-weight: 600;
    padding: 2px 7px;
    border-radius: var(--radius-control);
    background: var(--bg-input);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }
  .state-chip.active {
    background: var(--ok-soft);
    border-color: var(--ok-border);
    color: var(--ok-text);
  }
  .toggle-desc {
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .hero-mute {
    font-size: 13px;
    font-weight: 600;
  }
  .field {
    display: flex;
    flex-direction: column;
    gap: 5px;
    font-size: 12px;
    color: var(--text-secondary);
  }
  .empty-box {
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 10px 12px;
    border-radius: var(--radius-control);
    background: var(--bg-input);
    border: 1px dashed var(--border-strong);
    font-size: 12px;
    color: var(--text-secondary);
  }
  .slider-row {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }
  .slider-labels {
    display: flex;
    justify-content: space-between;
    font-size: 12.5px;
    color: var(--text-primary);
  }
  .slider-labels .num {
    font-variant-numeric: tabular-nums;
    color: var(--text-secondary);
  }
  .bt-warning {
    margin: 0;
    display: flex;
    align-items: flex-start;
    gap: 8px;
    padding: 8px 10px;
    border-radius: var(--radius-control);
    background: var(--warn-soft);
    border: 1px solid var(--warn-border);
    color: var(--warn-text);
    font-size: 12px;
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
    display: flex;
    align-items: flex-start;
    gap: 8px;
    padding: 8px 10px;
    border-radius: var(--radius-control);
    background: var(--danger-soft);
    border: 1px solid var(--danger-border);
    color: var(--danger-text);
    font-size: 12px;
  }
  .fine-note {
    margin: 0;
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .last-step {
    padding: 11px 16px;
  }
  .last-step-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
  }
  .last-copy {
    margin: 0;
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    font-size: 12.5px;
    color: var(--text-primary);
  }
  .last-copy :global(.foot-ico) {
    color: var(--accent-primary);
  }
  .last-copy :global(.foot-ico.warn) {
    color: var(--warn);
  }
  .last-step-row code {
    padding: 3px 8px;
    border-radius: var(--radius-control);
    background: var(--bg-input);
    border: 1px solid var(--border-subtle);
    color: var(--accent-text);
    font-size: 12px;
  }
  .last-btns {
    display: flex;
    gap: 8px;
  }
  @media (max-height: 690px) {
    .simple-root,
    .simple-grid,
    .right-stack {
      gap: 8px;
    }
    .console-panel,
    .console-card {
      padding: 10px 12px;
      gap: 7px;
    }
    .subtitle,
    .fine-note {
      display: none;
    }
    .ctrl-btn {
      padding: 6px 10px;
      font-size: 12px;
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
