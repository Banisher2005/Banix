<script lang="ts">
  import { createEventDispatcher, onDestroy } from 'svelte';
  import type {
    AppToMicEntry,
    AudioDevice,
    CableCheckStatus,
    EngineState,
    LiveSession,
    MetersSnapshot,
  } from '../lib/ipc';
  import { Icon } from '../lib/icons';
  import { LevelMeter, Slider, SpotlightCard, Switch, VoiceMeterBar } from './ui';

  export let state: EngineState;
  export let devices: AudioDevice[] = [];
  export let sessions: LiveSession[] = [];
  export let meters: MetersSnapshot;
  export let cableStatus: CableCheckStatus | null = null;
  export let micAccessDenied = false;
  export let busy = false;

  const DUCK_PRESETS = [-8, -10, -14] as const;

  const dispatch = createEventDispatcher<{
    micDevice: { deviceId: string };
    micMute: { muted: boolean };
    voiceClarity: { enabled: boolean };
    hearMyself: { enabled: boolean };
    sendAppToMic: {
      pid: number;
      enabled: boolean;
      exe?: string;
      displayName?: string;
      gainDb?: number;
    };
    stopAllAppToMic: void;
    appMicGain: { slot: number; db: number };
    ducking: { enabled: boolean; depthDb: number };
    musicBalance: { balance: number };
    copyCable: { name: string };
    openMicPrivacy: void;
    openSetup: void;
    refreshSessions: void;
  }>();

  let copiedCable = false;
  let copyTimer: ReturnType<typeof setTimeout> | null = null;
  let manualPidOpen = false;
  let manualPidInput = '';
  let manualNameInput = '';
  let creamyGuideOpen = false;

  onDestroy(() => {
    if (copyTimer) clearTimeout(copyTimer);
  });

  function isVirtualCableCapture(name: string): boolean {
    const lower = name.toLowerCase();
    return (
      lower.includes('cable output') ||
      lower.includes('cable out') ||
      lower.includes('vb-audio') ||
      lower.includes('banix mic')
    );
  }

  function isBluetoothDevice(dev: AudioDevice): boolean {
    if (dev.is_bluetooth) return true;
    return /nord|buds|airpods|\bbt\b|bluetooth|sony\s*(wh|wf)|galaxy\s*buds|bose\s*qc|beats/i.test(
      dev.name,
    );
  }

  function isChatApp(displayName: string, exe: string): boolean {
    const combined = `${displayName} ${exe}`.toLowerCase();
    return /discord|teams|zoom|skype|slack|telegram|mumble|teamspeak|guilded/.test(combined);
  }

  function formatDb(db: number): string {
    if (db <= -59.5) return '-∞ dB';
    const rounded = Math.round(db * 10) / 10;
    const sign = rounded > 0 ? '+' : '';
    return `${sign}${rounded.toFixed(1)} dB`;
  }

  function appMonogram(name: string): string {
    const clean = name.trim().replace(/\.exe$/i, '');
    if (!clean) return 'AP';
    const parts = clean.split(/[\s\-—_]+/).filter(Boolean);
    if (parts.length >= 2) {
      return `${parts[0][0]}${parts[1][0]}`.toUpperCase();
    }
    return clean.slice(0, 2).toUpperCase();
  }

  interface AppDeckItem {
    pid: number;
    exe: string;
    displayName: string;
    active: boolean;
    isLiveOnMic: boolean;
    slot: number;
    gainDb: number;
    isChat: boolean;
  }

  $: captureDevices = devices.filter(
    (d) => d.flow === 'capture' && !isVirtualCableCapture(d.name),
  );

  $: selectedMicId =
    state?.source_bindings?.find((b) => b.index === 0)?.device_id ??
    state?.source_devices?.[0] ??
    '';

  $: selectedMicDevice =
    captureDevices.find((d) => d.id === selectedMicId || d.name === selectedMicId) ??
    captureDevices.find((d) => d.default_console) ??
    captureDevices[0] ??
    null;

  $: isBtHfpMic = (() => {
    if (!selectedMicDevice) return false;
    const rate = selectedMicDevice.device_sample_rate || selectedMicDevice.sample_rate || 0;
    const bt = isBluetoothDevice(selectedMicDevice);
    const hfpName = /headset|hands-free|hfp|ag audio/i.test(selectedMicDevice.name);
    if (rate > 0 && rate <= 24000) return true;
    if (bt && hfpName) return true;
    return false;
  })();

  $: selectedMicRateKhz = (() => {
    const rate =
      selectedMicDevice?.device_sample_rate || selectedMicDevice?.sample_rate || 16000;
    return Math.round((rate / 1000) * 10) / 10;
  })();

  $: cableRateKhz = (() => {
    const rate = cableStatus?.device_rate || 48000;
    return Math.round((rate / 1000) * 10) / 10;
  })();

  $: cableChannelLabel = (cableStatus?.device_channels ?? 2) === 1 ? 'Mono' : 'Stereo';

  $: signalQualityMode = (() => {
    if (isBtHfpMic) return 'hfp-warn' as const;
    if (cableMissing) return 'cable-missing' as const;
    if (cableStatus && cableStatus.format_ok === false) return 'format-warn' as const;
    return 'hifi' as const;
  })();

  $: micSource = (state?.sources ?? []).find((s) => s.index === 0);
  $: micMuted = Boolean(micSource?.muted);
  $: voiceClarity = Boolean(state?.mic_chain?.rnnoise_enabled);
  $: hearMyself = Boolean((state?.routes ?? []).some((r) => r.src === 0 && r.bus === 0 && r.enabled));

  $: hasBluetoothOutputActive = (state?.buses ?? []).some((b) => {
    if (b.index === 2 || b.index === 3 || !b.active || !b.device_id) return false;
    const dev = devices.find((d) => d.id === b.device_id || d.name === b.device_id);
    return dev ? isBluetoothDevice(dev) : false;
  });

  $: vadProb = meters?.vad_prob ?? 0;
  $: micRawLevel = meters?.mic_raw_level ?? meters?.source_peak?.[0] ?? 0;
  $: micBands = meters?.mic_bands ?? [];
  $: micHasError =
    micAccessDenied || (Boolean(state?.mic_status) && state.mic_status !== 'ok');
  $: isSpeaking = !micMuted && !micHasError && vadProb > 0.45;

  $: speechPillMode = micHasError
    ? 'error'
    : micMuted
      ? 'muted'
      : isSpeaking
        ? 'speaking'
        : 'ready';

  $: speechPillText =
    speechPillMode === 'error'
      ? 'Mic Blocked'
      : speechPillMode === 'muted'
        ? 'Muted'
        : speechPillMode === 'speaking'
          ? 'Speaking'
          : 'Ready';

  $: cableName =
    cableStatus?.cable_output_name || 'CABLE Output (VB-Audio Virtual Cable)';
  $: cableMissing =
    cableStatus !== null && (!cableStatus.has_cable_input || !cableStatus.has_cable_output);

  $: autoDuckEnabled = Boolean(state?.auto_duck_enabled ?? true);
  $: autoDuckDb = Math.round(state?.auto_duck_db ?? -10);
  $: duckingNow = autoDuckEnabled && (meters?.auto_duck_gain ?? 1) < 0.9;

  $: musicBalancePct = (() => {
    const raw = state?.music_balance ?? 0.5;
    const norm = raw > 1 ? raw / 100 : raw;
    return Math.round(Math.max(0, Math.min(1, norm)) * 100);
  })();

  $: balanceLabel =
    musicBalancePct < 42
      ? 'More voice'
      : musicBalancePct > 58
        ? 'More apps'
        : 'Balanced';

  $: b1Clipping = Boolean((meters?.bus_clip_mask ?? 0) & (1 << 2));

  $: appToMicList = (state?.app_to_mic ?? []) as AppToMicEntry[];

  $: appItems = (() => {
    const byPid = new Map<number, AppDeckItem>();
    const entryByPid = new Map<number, AppToMicEntry>();
    for (const entry of appToMicList) {
      if (entry.pid > 0) entryByPid.set(entry.pid, entry);
    }

    for (const s of sessions) {
      if (s.pid <= 0) continue;
      const entry = entryByPid.get(s.pid);
      const slot = entry?.slot ?? (s.channel >= 4 ? s.channel : -1);
      const routedToMic =
        entry !== undefined
          ? Boolean(entry.to_mic)
          : slot >= 4 &&
            (state?.routes ?? []).some((r) => r.src === slot && r.bus === 2 && r.enabled);
      const srcState = slot >= 4 ? (state?.sources ?? []).find((src) => src.index === slot) : undefined;
      const gainDb = entry?.gain_db ?? srcState?.gain_db ?? 0;
      const displayName = s.display_name || entry?.display_name || s.name || `App ${s.pid}`;
      const exe = s.name || entry?.exe || '';

      byPid.set(s.pid, {
        pid: s.pid,
        exe,
        displayName,
        active: Boolean(s.active),
        isLiveOnMic: routedToMic,
        slot,
        gainDb,
        isChat: isChatApp(displayName, exe),
      });
    }

    for (const entry of appToMicList) {
      if (entry.pid <= 0 || byPid.has(entry.pid)) continue;
      const displayName = entry.display_name || entry.exe || `App ${entry.pid}`;
      byPid.set(entry.pid, {
        pid: entry.pid,
        exe: entry.exe || '',
        displayName,
        active: false,
        isLiveOnMic: Boolean(entry.to_mic),
        slot: entry.slot,
        gainDb: entry.gain_db ?? 0,
        isChat: isChatApp(displayName, entry.exe || ''),
      });
    }

    return Array.from(byPid.values());
  })();

  $: liveAppsCount = appItems.filter((item) => item.isLiveOnMic).length;

  function handleCopyCable() {
    dispatch('copyCable', { name: cableName });
    copiedCable = true;
    if (copyTimer) clearTimeout(copyTimer);
    copyTimer = setTimeout(() => {
      copiedCable = false;
    }, 1800);
  }

  function handleToggleAppToMic(item: AppDeckItem) {
    dispatch('sendAppToMic', {
      pid: item.pid,
      enabled: !item.isLiveOnMic,
      exe: item.exe || undefined,
      displayName: item.displayName,
      gainDb: item.isLiveOnMic ? undefined : item.gainDb,
    });
  }

  function handleManualAddPid() {
    const pid = Number.parseInt(manualPidInput.trim(), 10);
    if (!Number.isFinite(pid) || pid <= 0) return;
    const cleanName = manualNameInput.trim() || `App ${pid}`;
    dispatch('sendAppToMic', {
      pid,
      enabled: true,
      displayName: cleanName,
      gainDb: -4,
    });
    manualPidInput = '';
    manualNameInput = '';
    manualPidOpen = false;
  }
</script>

<div class="mic-apps-hub" data-testid="mic-apps-hub">
  <!-- Top Compact Voice Clarity Strip -->
  <SpotlightCard
    active={isSpeaking}
    accent={micHasError || micMuted ? 'rose' : 'emerald'}
    padding="md"
    testId="voice-strip-card"
  >
    <div class="voice-strip">
      <!-- Row 1: Mic title, selector, live speech pill, copy mic name -->
      <div class="voice-header">
        <div class="voice-title-group">
          <div
            class="mic-icon-well"
            class:speaking={isSpeaking}
            class:danger={micHasError || micMuted}
          >
            <Icon name={micMuted ? 'mute' : 'mic'} size={17} />
          </div>
          <div class="voice-title-text">
            <div class="voice-title-line">
              <h1>Your Microphone</h1>
              <span
                class="speech-pill mode-{speechPillMode}"
                data-testid="mic-speech-status"
              >
                <span class="pill-dot" aria-hidden="true"></span>
                <span>{speechPillText}</span>
              </span>
            </div>
            <p class="voice-sub">Cleaned voice &amp; app mix sent to your virtual mic</p>
          </div>
        </div>

        <div class="voice-header-actions">
          <select
            class="studio-select"
            aria-label="Choose your microphone"
            disabled={busy}
            value={selectedMicId}
            on:change={(e) => dispatch('micDevice', { deviceId: e.currentTarget.value })}
          >
            <option value="">Default Windows microphone</option>
            {#each captureDevices as dev (dev.id)}
              <option value={dev.id}>{dev.name}</option>
            {/each}
          </select>

          <button
            type="button"
            class="tactile-btn"
            class:is-success={copiedCable}
            title={`Copy "${cableName}" for Valorant, Discord, or OBS`}
            data-testid="copy-cable-btn"
            on:click={handleCopyCable}
          >
            <Icon name={copiedCable ? 'check' : 'copy'} size={13} />
            <span>{copiedCable ? 'Copied!' : 'Copy mic name'}</span>
          </button>
        </div>
      </div>

      <!-- Optional Microphone Access Denied Banner -->
      {#if micAccessDenied}
        <div class="alert-banner rose" role="alert">
          <div class="alert-copy">
            <Icon name="alert-triangle" size={15} />
            <span>
              <strong>Microphone access blocked by Windows.</strong> Allow desktop apps to access your mic.
            </span>
          </div>
          <button
            type="button"
            class="tactile-btn rose-solid"
            data-testid="mic-fix-btn"
            on:click={() => dispatch('openMicPrivacy')}
          >
            <Icon name="shield" size={13} />
            <span>Open Microphone Privacy</span>
          </button>
        </div>
      {/if}

      {#if cableMissing}
        <div class="alert-banner amber" role="status">
          <div class="alert-copy">
            <Icon name="plug" size={15} />
            <span>
              <strong>Virtual mic cable not detected.</strong> Install VB-Cable so Valorant, Discord, and OBS can hear Banix.
            </span>
          </div>
          <button
            type="button"
            class="tactile-btn amber-solid"
            on:click={() => dispatch('openSetup')}
          >
            <Icon name="settings" size={13} />
            <span>Open Setup</span>
          </button>
        </div>
      {/if}

      <!-- Row 2: Compact VoiceMeterBar + Inline Tactile Controls -->
      <div class="voice-meter-row">
        <div class="meter-stage">
          <VoiceMeterBar
            bands={micBands}
            rawLevel={micRawLevel}
            {vadProb}
            muted={micMuted}
            active={!micHasError}
          />
        </div>

        <div class="voice-inline-controls">
          <div class="control-tile" title="RNNoise + Gate + Limiter">
            <div class="control-copy">
              <span class="control-name">Voice Clarity</span>
              <span class="control-sub">RNNoise + Gate + Limiter</span>
            </div>
            <Switch
              checked={voiceClarity}
              disabled={busy}
              accent="emerald"
              ariaLabel="Voice Clarity (RNNoise, Gate, and Limiter)"
              testId="simple-voice-clarity"
              on:change={(e) => dispatch('voiceClarity', { enabled: e.detail.checked })}
            />
          </div>

          <div class="control-tile">
            <div class="control-copy">
              <span class="control-name">Hear Myself</span>
              {#if hasBluetoothOutputActive}
                <span class="control-sub warn-sub">BT ~0.2s echo delay</span>
              {:else}
                <span class="control-sub">Monitor in headphones</span>
              {/if}
            </div>
            <Switch
              checked={hearMyself}
              disabled={busy}
              accent="indigo"
              ariaLabel="Hear Myself monitoring"
              testId="hear-myself-toggle"
              on:change={(e) => dispatch('hearMyself', { enabled: e.detail.checked })}
            />
          </div>

          <button
            type="button"
            class="mute-mic-btn"
            class:is-muted={micMuted}
            aria-pressed={micMuted}
            disabled={busy}
            data-testid="mic-mute-btn"
            on:click={() => dispatch('micMute', { muted: !micMuted })}
          >
            <Icon name={micMuted ? 'volume-x' : 'mic'} size={15} />
            <span>{micMuted ? 'Mic Muted' : 'Mute Mic'}</span>
          </button>
        </div>
      </div>

      <!-- Row 3: Live Signal Quality Status + Collapsible Creamy Audio Guide -->
      <div
        class="signal-quality-rail"
        class:is-warn={signalQualityMode !== 'hifi'}
        data-testid="signal-quality-bar"
      >
        <div class="quality-bar-row">
          <div class="quality-status">
            <span
              class="quality-led"
              class:ok={signalQualityMode === 'hifi'}
              class:warn={signalQualityMode !== 'hifi'}
              aria-hidden="true"
            ></span>
            {#if signalQualityMode === 'hfp-warn'}
              <span class="quality-pill warn mono">{selectedMicRateKhz} kHz BT Hands-Free</span>
              <span class="quality-note warn-copy">
                Bluetooth headset mics force telephone quality. Switch to a USB or built-in mic to keep stereo audio crisp.
              </span>
            {:else if signalQualityMode === 'format-warn'}
              <span class="quality-pill warn mono">{cableRateKhz} kHz {cableChannelLabel}</span>
              <span class="quality-note warn-copy">
                Set VB-Cable to 48 kHz Stereo in Windows Sound settings for full-bandwidth mic audio.
              </span>
            {:else if signalQualityMode === 'cable-missing'}
              <span class="quality-pill warn">Virtual Mic Offline</span>
              <span class="quality-note">Install VB-Cable to unlock 48 kHz stereo virtual mic routing.</span>
            {:else}
              <span class="quality-pill ok mono">
                {cableRateKhz} kHz {cableChannelLabel} • Crystal Clock
              </span>
              <span class="quality-note">Full-bandwidth stereo feed ready for Discord, Valorant &amp; OBS</span>
            {/if}
          </div>

          <button
            type="button"
            class="guide-toggle-btn"
            aria-expanded={creamyGuideOpen}
            data-testid="creamy-audio-guide-toggle"
            on:click={() => (creamyGuideOpen = !creamyGuideOpen)}
          >
            <span>Get creamy music in Discord / Valorant</span>
            <span class="guide-chevron" class:open={creamyGuideOpen}>
              <Icon name="chevron-down" size={13} />
            </span>
          </button>
        </div>

        {#if creamyGuideOpen}
          <div class="creamy-guide-drawer" data-testid="creamy-audio-guide">
            <div class="guide-grid">
              <div class="guide-item">
                <div class="guide-item-title">
                  <Icon name="sliders" size={13} />
                  <strong>Discord Voice &amp; Video</strong>
                </div>
                <p>
                  Select <code class="inline-code">{cableName}</code> as your Input Device, then turn
                  <strong>OFF</strong> <strong>Noise Suppression (Krisp)</strong>,
                  <strong>Echo Cancellation</strong>, and <strong>Automatic Gain Control</strong>.
                  Banix's RNNoise already cleans your voice while keeping shared music full-bitrate
                  48 kHz stereo.
                </p>
              </div>
              <div class="guide-item">
                <div class="guide-item-title">
                  <Icon name="headphones" size={13} />
                  <strong>Valorant &amp; Bluetooth Headsets</strong>
                </div>
                <p>
                  Set Valorant's Voice Input to <code class="inline-code">CABLE Output</code> and disable
                  extra noise filtering. If you wear Bluetooth earbuds, avoid their Hands-Free
                  (<code class="inline-code">16 kHz</code>) mic. Pick a USB or laptop mic above so
                  Bluetooth stays in stereo A2DP.
                </p>
              </div>
            </div>
          </div>
        {/if}
      </div>
    </div>
  </SpotlightCard>

  <!-- Flat Machined App-to-Mic Workspace Section (Zero Nested Cards) -->
  <section
    class="deck-section"
    class:has-live={liveAppsCount > 0}
    data-testid="app-to-mic-deck"
  >
    <div class="deck-shell">
      <div class="deck-header">
        <div class="deck-title-group">
          <div class="deck-title-line">
            <h2>Stream Apps to Your Mic</h2>
            {#if liveAppsCount > 0}
              <span class="live-apps-badge" data-testid="live-apps-count-badge">
                <span class="pulse-dot" aria-hidden="true"></span>
                <span>
                  {liveAppsCount} {liveAppsCount === 1 ? 'app' : 'apps'} live on mic
                </span>
              </span>
            {/if}
            {#if b1Clipping}
              <span class="clip-pill" data-testid="simple-clip-warning">
                <Icon name="alert-triangle" size={12} />
                <span>Limiter active: lower app volume</span>
              </span>
            {/if}
          </div>
          <p class="deck-sub">
            Click once to play music or soundboard audio through your mic in Valorant, Discord, or OBS.
          </p>
        </div>

        <div class="deck-actions">
          <button
            type="button"
            class="tactile-btn icon-only"
            title="Refresh running audio apps"
            aria-label="Refresh running audio apps"
            disabled={busy}
            data-testid="refresh-sessions-btn"
            on:click={() => dispatch('refreshSessions')}
          >
            <Icon name="refresh" size={14} />
          </button>

          <button
            type="button"
            class="kill-all-btn"
            class:armed={liveAppsCount > 0}
            disabled={busy || liveAppsCount === 0}
            data-testid="kill-all-mic-btn"
            on:click={() => dispatch('stopAllAppToMic')}
          >
            <Icon name="power" size={14} />
            <span>Kill All to Mic</span>
          </button>
        </div>
      </div>

      <!-- Frosted Glass Quick Mix Controls Strip -->
      <SpotlightCard active={duckingNow || liveAppsCount > 0} accent="emerald" padding="sm">
        <div class="mix-strip">
          <div class="mix-duck">
            <div class="duck-top">
              <Switch
                checked={autoDuckEnabled}
                disabled={busy}
                accent="amber"
                size="sm"
                label="Auto-Duck when I talk"
                ariaLabel="Auto-Duck apps when I talk"
                testId="simple-duck-toggle"
                on:change={(e) =>
                  dispatch('ducking', { enabled: e.detail.checked, depthDb: autoDuckDb })}
              />
              {#if duckingNow}
                <span class="ducking-live-pill" data-testid="ducking-active-pill">
                  <Icon name="activity" size={11} />
                  <span>Ducking active</span>
                </span>
              {/if}
            </div>

            <div class="duck-chips" role="group" aria-label="Auto-duck depth">
              {#each DUCK_PRESETS as depth}
                <button
                  type="button"
                  class="depth-chip mono"
                  class:selected={autoDuckEnabled && autoDuckDb === depth}
                  disabled={busy}
                  on:click={() => dispatch('ducking', { enabled: true, depthDb: depth })}
                >
                  {depth} dB
                </button>
              {/each}
            </div>
          </div>

          <div class="mix-divider" aria-hidden="true"></div>

          <div class="mix-balance">
            <Slider
              value={musicBalancePct}
              min={0}
              max={100}
              step={1}
              zeroValue={50}
              accent="emerald"
              label="Voice vs Apps Balance"
              valueText={balanceLabel}
              ariaLabel="Voice vs apps balance"
              disabled={busy}
              on:input={(e) =>
                dispatch('musicBalance', {
                  balance: Math.max(0, Math.min(1, e.detail.value / 100)),
                })}
            />
            <div class="balance-scale" aria-hidden="true">
              <span>More voice</span>
              <span>Balanced</span>
              <span>More apps</span>
            </div>
          </div>
        </div>
      </SpotlightCard>

      <!-- Running Apps Grid or Empty State -->
      {#if appItems.length === 0}
        <div class="empty-apps" data-testid="simple-music-empty">
          <div class="empty-apps-body">
            <span class="empty-apps-icon">
              <Icon name="radio" size={20} />
            </span>
            <div>
              <h3>No audio apps playing right now</h3>
              <p>
                Start Spotify, YouTube, or a soundboard and click Refresh. It will appear here for one-click mic routing.
              </p>
            </div>
          </div>

          <div class="empty-apps-actions">
            <button
              type="button"
              class="tactile-btn"
              disabled={busy}
              on:click={() => dispatch('refreshSessions')}
            >
              <Icon name="refresh" size={13} />
              <span>Refresh apps</span>
            </button>

            <button
              type="button"
              class="ghost-link"
              on:click={() => (manualPidOpen = !manualPidOpen)}
            >
              <Icon name="plus" size={12} />
              <span>{manualPidOpen ? 'Hide manual PID' : 'Add app by PID'}</span>
            </button>
          </div>
        </div>
      {:else}
        <div class="apps-grid" data-testid="app-mic-grid">
          {#each appItems as item (item.pid)}
            {@const slotPeak = item.slot >= 0 ? (meters?.source_peak?.[item.slot] ?? 0) : 0}
            {@const slotRms = item.slot >= 0 ? (meters?.source_rms?.[item.slot] ?? slotPeak) : 0}

            <SpotlightCard
              active={item.isLiveOnMic}
              accent="emerald"
              padding="sm"
              testId={`app-mic-card-${item.pid}`}
            >
              <div class="app-card">
                <div class="app-card-top">
                  <div class="app-identity">
                    <div class="app-avatar mono" class:live={item.isLiveOnMic}>
                      {appMonogram(item.displayName)}
                    </div>
                    <div class="app-meta">
                      <h3 class="app-name" title={item.displayName}>{item.displayName}</h3>
                      <div class="app-tags">
                        <span class="pid-tag mono">PID {item.pid}</span>
                        {#if item.active}
                          <span class="playing-tag">
                            <span class="playing-dot" aria-hidden="true"></span>
                            <span>Playing</span>
                          </span>
                        {/if}
                        {#if item.isChat}
                          <span
                            class="chat-warn-pill"
                            title="Sending a chat app back into your mic can cause echo for teammates"
                          >
                            Chat app (avoid echo)
                          </span>
                        {/if}
                      </div>
                    </div>
                  </div>

                  <button
                    type="button"
                    class="send-mic-btn"
                    class:live={item.isLiveOnMic}
                    aria-pressed={item.isLiveOnMic}
                    disabled={busy}
                    data-testid={`send-mic-btn-${item.pid}`}
                    on:click={() => handleToggleAppToMic(item)}
                  >
                    {#if item.isLiveOnMic}
                      <span class="btn-pulse-dot" aria-hidden="true"></span>
                      <span>Live on Mic</span>
                    {:else}
                      <Icon name="radio" size={14} />
                      <span>Send to Mic</span>
                    {/if}
                  </button>
                </div>

                {#if item.isLiveOnMic}
                  <div class="app-live-controls">
                    <LevelMeter
                      level={slotRms}
                      peak={slotPeak}
                      segments={20}
                      compact={true}
                    />
                    <Slider
                      value={item.gainDb}
                      min={-30}
                      max={12}
                      step={0.5}
                      zeroValue={0}
                      accent="emerald"
                      label="Mic Send Volume"
                      valueText={formatDb(item.gainDb)}
                      ariaLabel={`${item.displayName} mic volume`}
                      disabled={busy || item.slot < 0}
                      on:input={(e) => {
                        if (item.slot >= 0) {
                          dispatch('appMicGain', { slot: item.slot, db: e.detail.value });
                        }
                      }}
                    />
                  </div>
                {/if}
              </div>
            </SpotlightCard>
          {/each}
        </div>

        <div class="deck-footer-row">
          <button
            type="button"
            class="ghost-link"
            on:click={() => (manualPidOpen = !manualPidOpen)}
          >
            <Icon name="plus" size={12} />
            <span>{manualPidOpen ? 'Hide manual PID' : 'Add app by PID'}</span>
          </button>
        </div>
      {/if}

      {#if manualPidOpen}
        <form
          class="manual-pid-bar"
          on:submit|preventDefault={handleManualAddPid}
        >
          <input
            type="number"
            min="1"
            step="1"
            class="studio-input mono"
            placeholder="PID (e.g. 4242)"
            aria-label="Application process ID"
            bind:value={manualPidInput}
          />
          <input
            type="text"
            class="studio-input"
            placeholder="Label (optional)"
            aria-label="Application label"
            bind:value={manualNameInput}
          />
          <button
            type="submit"
            class="tactile-btn emerald-solid"
            disabled={busy || !manualPidInput.trim()}
          >
            <Icon name="radio" size={13} />
            <span>Send to Mic</span>
          </button>
        </form>
      {/if}
    </div>
  </section>
</div>

<style>
  .mic-apps-hub {
    display: flex;
    flex-direction: column;
    gap: 20px;
    width: 100%;
    min-width: 0;
  }

  /* Top Voice Clarity Strip */
  .voice-strip {
    display: flex;
    flex-direction: column;
    gap: 12px;
  }

  .voice-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
  }

  .voice-title-group {
    display: flex;
    align-items: center;
    gap: 11px;
    min-width: 0;
  }

  .mic-icon-well {
    width: 36px;
    height: 36px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .mic-icon-well.speaking {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow:
      inset 0 1px 0 rgba(52, 211, 153, 0.2),
      0 4px 14px -5px rgba(16, 185, 129, 0.45);
  }

  .mic-icon-well.danger {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow: 0 4px 14px -5px rgba(244, 63, 94, 0.4);
  }

  .voice-title-text {
    min-width: 0;
  }

  .voice-title-line {
    display: flex;
    align-items: center;
    gap: 9px;
    flex-wrap: wrap;
  }

  h1 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 17px;
    font-weight: 700;
    letter-spacing: -0.02em;
    color: var(--text-primary);
  }

  h2 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 17px;
    font-weight: 700;
    letter-spacing: -0.02em;
    color: var(--text-primary);
  }

  .voice-sub,
  .deck-sub {
    margin: 2px 0 0;
    font-size: 12px;
    color: var(--text-secondary);
  }

  .speech-pill {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    padding: 2px 9px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
  }

  .pill-dot {
    width: 6px;
    height: 6px;
    border-radius: 50%;
    background: var(--text-muted);
  }

  .speech-pill.mode-speaking {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .speech-pill.mode-speaking .pill-dot {
    background: var(--accent-emerald);
  }

  .speech-pill.mode-muted,
  .speech-pill.mode-error {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .speech-pill.mode-muted .pill-dot,
  .speech-pill.mode-error .pill-dot {
    background: var(--accent-rose);
  }

  .voice-header-actions {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    flex: 1 1 280px;
    justify-content: flex-end;
  }

  .studio-select {
    flex: 1 1 180px;
    max-width: 280px;
    min-width: 150px;
    padding: 6px 10px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-input);
    color: var(--text-primary);
    font-size: 12.5px;
    cursor: pointer;
    transition: border-color var(--dur-fast) var(--ease-out);
  }

  .studio-select:hover:not(:disabled) {
    border-color: var(--border-strong);
  }

  /* Alert Banners */
  .alert-banner {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
    padding: 9px 12px;
    border-radius: var(--radius-md);
    font-size: 12px;
  }

  .alert-banner.rose {
    background: var(--accent-rose-soft);
    border: 1px solid var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .alert-banner.amber {
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .alert-copy {
    display: flex;
    align-items: center;
    gap: 8px;
    flex: 1 1 240px;
  }

  /* Voice Meter & Inline Controls Row */
  .voice-meter-row {
    display: flex;
    align-items: stretch;
    gap: 12px;
    flex-wrap: wrap;
  }

  .meter-stage {
    flex: 1 1 260px;
    min-width: 210px;
    display: flex;
    align-items: center;
  }

  .voice-inline-controls {
    display: flex;
    align-items: stretch;
    gap: 8px;
    flex-wrap: wrap;
    flex: 1 1 360px;
    justify-content: flex-end;
  }

  .control-tile {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    padding: 8px 12px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    flex: 1 1 155px;
  }

  .control-copy {
    display: flex;
    flex-direction: column;
    gap: 1px;
    min-width: 0;
  }

  .control-name {
    font-size: 12.5px;
    font-weight: 600;
    color: var(--text-primary);
    white-space: nowrap;
  }

  .control-sub {
    font-size: 11px;
    font-weight: 500;
    color: var(--text-muted);
    white-space: nowrap;
  }

  .control-sub.warn-sub {
    color: var(--accent-amber-ink);
  }

  .mute-mic-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 7px;
    padding: 8px 14px;
    border-radius: var(--radius-md);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 12.5px;
    font-weight: 600;
    cursor: pointer;
    white-space: nowrap;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .mute-mic-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }

  .mute-mic-btn.is-muted {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow:
      inset 0 1px 0 rgba(253, 164, 175, 0.16),
      0 4px 14px -4px rgba(244, 63, 94, 0.38);
  }

  .mute-mic-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  /* Signal Quality Rail & Creamy Audio Guide */
  .signal-quality-rail {
    display: flex;
    flex-direction: column;
    gap: 10px;
    padding-top: 11px;
    border-top: 1px solid var(--border-subtle);
  }

  .quality-bar-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
  }

  .quality-status {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    min-width: 0;
    flex: 1 1 320px;
  }

  .quality-led {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    flex-shrink: 0;
  }

  .quality-led.ok {
    background: var(--accent-emerald);
  }

  .quality-led.warn {
    background: var(--accent-amber);
  }

  .quality-pill {
    display: inline-flex;
    align-items: center;
    padding: 2px 8px;
    border-radius: var(--radius-sm);
    font-size: 11px;
    font-weight: 600;
    border: 1px solid var(--border-subtle);
    white-space: nowrap;
  }

  .quality-pill.ok {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .quality-pill.warn {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .quality-note {
    font-size: 11.5px;
    color: var(--text-secondary);
  }

  .quality-note.warn-copy {
    color: var(--accent-amber-ink);
  }

  .guide-toggle-btn {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 4px 10px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    font-size: 11.5px;
    font-weight: 500;
    cursor: pointer;
    white-space: nowrap;
    transition:
      color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .guide-toggle-btn:hover {
    color: var(--text-primary);
    border-color: var(--border-strong);
    background: var(--bg-elevated);
  }

  .guide-chevron {
    display: inline-flex;
    transition: transform var(--dur-fast) var(--ease-out);
  }

  .guide-chevron.open {
    transform: rotate(180deg);
  }

  .creamy-guide-drawer {
    padding: 12px 14px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
  }

  .guide-grid {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(280px, 1fr));
    gap: 14px;
  }

  .guide-item {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }

  .guide-item-title {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: 12px;
    color: var(--text-primary);
  }

  .guide-item p {
    margin: 0;
    font-size: 12px;
    line-height: 1.5;
    color: var(--text-secondary);
  }

  .guide-item strong {
    color: var(--text-primary);
    font-weight: 600;
  }

  .inline-code {
    padding: 1px 6px;
    border-radius: var(--radius-xs);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-bottom: 2px solid var(--border-strong);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      0 1px 2px hsla(232, 48%, 2%, 0.32);
    color: var(--accent-emerald-ink);
    font-size: 11px;
    font-weight: 500;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  /* Flat Machined App-to-Mic Workspace Section */
  .deck-section {
    display: flex;
    flex-direction: column;
    padding-top: 4px;
  }

  .deck-shell {
    display: flex;
    flex-direction: column;
    gap: 14px;
  }

  .deck-header {
    display: flex;
    align-items: flex-start;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
    padding-bottom: 12px;
    border-bottom: 1px solid var(--border-subtle);
  }

  .deck-title-group {
    flex: 1 1 300px;
    min-width: 0;
  }

  .deck-title-line {
    display: flex;
    align-items: center;
    gap: 9px;
    flex-wrap: wrap;
  }

  .live-apps-badge {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 2px 9px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
    background: var(--accent-emerald-soft);
    border: 1px solid var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: 0 2px 10px -4px rgba(16, 185, 129, 0.34);
  }

  .clip-pill {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    padding: 2px 8px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .pulse-dot,
  .btn-pulse-dot {
    width: 6px;
    height: 6px;
    border-radius: 50%;
    background: var(--accent-emerald);
    animation: banix-pulse 1.8s ease-in-out infinite;
  }

  .btn-pulse-dot {
    background: var(--accent-emerald-contrast);
  }

  @keyframes banix-pulse {
    0%,
    100% {
      opacity: 1;
      transform: scale(1);
    }
    50% {
      opacity: 0.45;
      transform: scale(0.85);
    }
  }

  .deck-actions {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  .kill-all-btn {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 7px 13px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--accent-rose-border);
    background: var(--accent-rose-soft);
    color: var(--accent-rose-ink);
    font-size: 12.5px;
    font-weight: 600;
    white-space: nowrap;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out),
      transform var(--dur-fast) var(--ease-out);
  }

  .kill-all-btn.armed {
    background: var(--accent-rose);
    border-color: var(--accent-rose);
    color: var(--accent-rose-contrast);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.24),
      0 4px 14px -3px rgba(244, 63, 94, 0.50),
      0 1px 4px -1px rgba(244, 63, 94, 0.28);
  }

  .kill-all-btn.armed:hover:not(:disabled) {
    background: var(--accent-rose-hover);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.30),
      0 6px 18px -3px rgba(244, 63, 94, 0.58),
      0 2px 6px -1px rgba(244, 63, 94, 0.34);
  }

  .kill-all-btn:disabled {
    opacity: 0.36;
    cursor: not-allowed;
    box-shadow: none;
  }

  /* Quick Mix Controls Strip */
  .mix-strip {
    display: flex;
    align-items: center;
    gap: 16px;
    flex-wrap: wrap;
    padding: 2px 4px;
  }

  .mix-duck {
    display: flex;
    flex-direction: column;
    gap: 8px;
    flex: 1 1 250px;
  }

  .duck-top {
    display: flex;
    align-items: center;
    gap: 10px;
    flex-wrap: wrap;
  }

  .ducking-live-pill {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    padding: 2px 8px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
    box-shadow: 0 2px 10px -4px rgba(245, 158, 11, 0.36);
  }

  .duck-chips {
    display: flex;
    align-items: center;
    gap: 5px;
  }

  .depth-chip {
    padding: 3px 9px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-card);
    color: var(--text-secondary);
    font-size: 11px;
    font-weight: 500;
    white-space: nowrap;
    cursor: pointer;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .depth-chip:hover:not(:disabled) {
    border-color: var(--border-strong);
    color: var(--text-primary);
  }

  .depth-chip.selected {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(251, 191, 36, 0.24),
      0 3px 12px -4px rgba(245, 158, 11, 0.42);
  }

  .mix-divider {
    width: 1px;
    align-self: stretch;
    background: var(--border-subtle);
  }

  .mix-balance {
    flex: 1.2 1 250px;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }

  .balance-scale {
    display: flex;
    justify-content: space-between;
    font-size: 11px;
    font-weight: 500;
    color: var(--text-muted);
    padding: 0 2px;
  }

  /* Running Apps Fluid Grid */
  .apps-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(340px, 1fr));
    gap: 14px;
  }

  .app-card {
    position: relative;
    isolation: isolate;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }

  .app-card-top {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
  }

  .app-identity {
    display: flex;
    align-items: center;
    gap: 10px;
    min-width: 0;
    flex: 1;
  }

  .app-avatar {
    width: 34px;
    height: 34px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
    font-size: 11.5px;
    font-weight: 700;
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    letter-spacing: 0.03em;
  }

  .app-avatar.live {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow:
      inset 0 1px 0 rgba(52, 211, 153, 0.2),
      0 4px 12px -5px rgba(16, 185, 129, 0.42);
  }

  .app-meta {
    min-width: 0;
    flex: 1;
    display: flex;
    flex-direction: column;
    gap: 3px;
  }

  .app-name {
    margin: 0;
    font-size: 13px;
    font-weight: 600;
    color: var(--text-primary);
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .app-tags {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-wrap: wrap;
  }

  .pid-tag {
    font-size: 11px;
    font-weight: 500;
    color: var(--text-muted);
    white-space: nowrap;
  }

  .playing-tag {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    color: var(--accent-emerald-ink);
  }

  .playing-dot {
    width: 5px;
    height: 5px;
    border-radius: 50%;
    background: var(--accent-emerald);
  }

  .chat-warn-pill {
    display: inline-flex;
    align-items: center;
    padding: 1px 7px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .send-mic-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    padding: 7px 11px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-strong);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 12px;
    font-weight: 600;
    cursor: pointer;
    white-space: nowrap;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .send-mic-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--accent-emerald-border);
  }

  .send-mic-btn.live {
    background: var(--accent-emerald);
    border-color: var(--accent-emerald);
    color: var(--accent-emerald-contrast);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.26),
      0 4px 14px -3px rgba(16, 185, 129, 0.50),
      0 1px 4px -1px rgba(16, 185, 129, 0.28);
  }

  .send-mic-btn.live:hover:not(:disabled) {
    background: var(--accent-emerald-hover);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.32),
      0 6px 18px -3px rgba(16, 185, 129, 0.58),
      0 2px 6px -1px rgba(16, 185, 129, 0.34);
  }

  .send-mic-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .app-live-controls {
    display: flex;
    flex-direction: column;
    gap: 8px;
    padding-top: 8px;
    border-top: 1px solid var(--border-subtle);
  }

  /* Empty Apps State */
  .empty-apps {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 14px;
    flex-wrap: wrap;
    padding: 18px 16px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    backdrop-filter: blur(20px) saturate(145%);
    -webkit-backdrop-filter: blur(20px) saturate(145%);
    border: 1px dashed var(--border-strong);
  }

  .empty-apps-body {
    display: flex;
    align-items: center;
    gap: 12px;
    flex: 1 1 280px;
  }

  .empty-apps-icon {
    width: 40px;
    height: 40px;
    border-radius: var(--radius-md);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    color: var(--text-muted);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }

  .empty-apps h3 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    color: var(--text-primary);
  }

  .empty-apps p {
    margin: 3px 0 0;
    font-size: 12px;
    color: var(--text-secondary);
  }

  .empty-apps-actions {
    display: flex;
    align-items: center;
    gap: 10px;
    flex-wrap: wrap;
  }

  .deck-footer-row {
    display: flex;
    justify-content: flex-end;
  }

  .ghost-link {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    padding: 4px 8px;
    border-radius: var(--radius-sm);
    border: 1px solid transparent;
    background: transparent;
    color: var(--text-muted);
    font-size: 11.5px;
    font-weight: 500;
    white-space: nowrap;
    cursor: pointer;
    transition:
      color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .ghost-link:hover {
    color: var(--text-primary);
    background: var(--bg-well);
  }

  .manual-pid-bar {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    padding: 10px 12px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
  }

  .studio-input {
    flex: 1 1 140px;
    padding: 6px 10px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-card);
    color: var(--text-primary);
    font-size: 12px;
  }

  .studio-input:focus {
    border-color: var(--accent-emerald-border);
  }

  /* Shared Tactile Buttons */
  .tactile-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    padding: 7px 11px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 12px;
    font-weight: 500;
    cursor: pointer;
    white-space: nowrap;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .tactile-btn.icon-only {
    padding: 7px 8px;
  }

  .tactile-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }

  .tactile-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .tactile-btn.is-success {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: 0 3px 12px -4px rgba(16, 185, 129, 0.36);
  }

  .tactile-btn.emerald-solid {
    background: var(--accent-emerald);
    border-color: var(--accent-emerald);
    color: var(--accent-emerald-contrast);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.24),
      0 4px 14px -3px rgba(16, 185, 129, 0.46);
  }

  .tactile-btn.amber-solid {
    background: var(--accent-amber);
    border-color: var(--accent-amber);
    color: var(--accent-amber-contrast);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.24),
      0 4px 14px -3px rgba(245, 158, 11, 0.44);
  }

  .tactile-btn.rose-solid {
    background: var(--accent-rose);
    border-color: var(--accent-rose);
    color: var(--accent-rose-contrast);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.22),
      0 4px 14px -3px rgba(244, 63, 94, 0.46);
  }

  @media (max-width: 720px) {
    .mix-divider {
      display: none;
    }

    .apps-grid {
      grid-template-columns: 1fr;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .pulse-dot,
    .btn-pulse-dot {
      animation: none;
    }
  }
</style>
