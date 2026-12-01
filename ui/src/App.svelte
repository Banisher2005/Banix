<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import AppRouting from './components/AppRouting.svelte';
  import ChannelStrip from './components/ChannelStrip.svelte';
  import HotkeysPanel from './components/HotkeysPanel.svelte';
  import Matrix from './components/Matrix.svelte';
  import MicChain from './components/MicChain.svelte';
  import OutputBuses from './components/OutputBuses.svelte';
  import PresetsBar from './components/PresetsBar.svelte';
  import {
    BUS_NAMES,
    SOURCE_NAMES,
    createDefaultMeters,
    tauriTransport,
    type AppAssignment,
    type AudioDevice,
    type BanixIpcTransport,
    type BusState,
    type HotkeyBinding,
    type LiveSession,
    type MetersSnapshot,
    type MicChainState,
    type RouteEntry,
    type SourceState,
  } from './lib/ipc';

  export let transport: BanixIpcTransport = tauriTransport;

  let connected = false;
  let engineState: 'connecting' | 'online' | 'offline' = 'connecting';
  let startingEngine = false;
  let micAccessDenied = false;
  let virtualCableDetected = false;
  let errorBanner = '';
  let presets: string[] = [];
  let activePreset = '';
  let devices: AudioDevice[] = [];
  let sessions: LiveSession[] = [];
  let apps: AppAssignment[] = [];
  let meters: MetersSnapshot = createDefaultMeters();

  let sources: SourceState[] = [];
  let buses: BusState[] = [];
  let routes: RouteEntry[] = [];
  let micChain: MicChainState = {
    hpf_enabled: true,
    hpf_hz: 80,
    rnnoise_enabled: true,
    gate_enabled: true,
    gate_open_db: -45,
    gate_close_db: -50,
    comp_enabled: true,
    comp_threshold_db: -18,
    comp_ratio: 3,
    comp_makeup_db: 0,
    limiter_enabled: true,
    limiter_ceiling_db: -1,
  };

  let unlistenMeters: (() => void) | null = null;
  let unlistenReady: (() => void) | null = null;
  let refreshTimer: ReturnType<typeof setInterval> | null = null;
  let refreshing = false;

  async function refreshDevicesAndSessions() {
    if (!connected) return;
    const [devResp, sessResp] = await Promise.all([
      transport.sendCommand('ListDevices'),
      transport.sendCommand('ListSessions'),
    ]);
    if (devResp.ok && devResp.data && typeof devResp.data === 'object') {
      const list = (devResp.data as { devices?: AudioDevice[] }).devices ?? [];
      devices = list;
      if (
        list.some((dev) => {
          const lower = dev.name.toLowerCase();
          return lower.includes('banix') || lower.includes('vb-audio') || lower.includes('cable');
        })
      ) {
        virtualCableDetected = true;
      }
    }
    if (sessResp.ok && sessResp.data && typeof sessResp.data === 'object') {
      const sList = (sessResp.data as { sessions?: LiveSession[] }).sessions ?? [];
      sessions = sList;
      apps = sList
        .filter((s) => s.channel >= 1)
        .map((s) => ({
          pid: s.pid,
          exe: s.display_name || s.name || `PID ${s.pid}`,
          channel: s.channel,
        }));
    }
  }

  async function refreshState(): Promise<boolean> {
    if (refreshing) return connected;
    refreshing = true;
    try {
      const stateResp = await transport.sendCommand('GetState');
      if (!stateResp.ok || !stateResp.data || typeof stateResp.data !== 'object') {
        connected = false;
        if (!startingEngine) {
          engineState = 'offline';
        }
        return false;
      }

      connected = true;
      engineState = 'online';
      const d = stateResp.data as Record<string, unknown>;
      if (typeof d.active_preset === 'string') activePreset = d.active_preset;
      if (typeof d.mic_privacy_denied === 'boolean') micAccessDenied = d.mic_privacy_denied;
      if (typeof d.driver_mode === 'string') {
        virtualCableDetected =
          d.driver_mode === 'banix_driver' || d.driver_mode === 'compatible_cable';
      }
      if (Array.isArray(d.sources)) {
        sources = (d.sources as SourceState[]).slice(0, 6).map((s, i) => ({
          ...s,
          name: SOURCE_NAMES[i] ?? `Ch ${i}`,
        }));
      }
      if (Array.isArray(d.buses)) {
        buses = (d.buses as BusState[]).map((b, i) => ({
          ...b,
          name: BUS_NAMES[i] ?? `Bus ${i}`,
        }));
      }
      if (Array.isArray(d.routes)) {
        routes = d.routes as RouteEntry[];
      }
      if (d.mic_chain && typeof d.mic_chain === 'object') {
        micChain = { ...micChain, ...(d.mic_chain as Partial<MicChainState>) };
      }

      const [presetResp] = await Promise.all([
        transport.sendCommand('ListPresets'),
        refreshDevicesAndSessions(),
      ]);
      if (presetResp.ok && presetResp.data && typeof presetResp.data === 'object') {
        presets = (presetResp.data as { presets?: string[] }).presets ?? [];
      }
      return true;
    } finally {
      refreshing = false;
    }
  }

  async function startEngineAndRefresh() {
    startingEngine = true;
    engineState = 'connecting';
    errorBanner = '';
    try {
      if (transport.startEngine) {
        const res = await transport.startEngine();
        if (res && res.ok === false && res.error) {
          errorBanner = `Could not start banixd: ${String(res.error)}`;
        }
      }
      await refreshState();
    } finally {
      startingEngine = false;
      if (!connected) {
        engineState = 'offline';
      }
    }
  }

  onMount(async () => {
    const ok = await refreshState();
    if (!ok) {
      // Wait briefly if banix-ui backend is auto-launching banixd.exe on startup
      for (let i = 0; i < 8; i++) {
        await new Promise((r) => setTimeout(r, 250));
        if (await refreshState()) break;
      }
    }
    if (typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window) {
      const { listen } = await import('@tauri-apps/api/event');
      unlistenMeters = await listen<MetersSnapshot>('banix://meters', (ev) => {
        const wasConnected = connected;
        meters = ev.payload;
        if (!ev.payload.connected) {
          connected = false;
          if (!startingEngine) engineState = 'offline';
        } else if (!wasConnected) {
          void refreshState();
        }
      });
      unlistenReady = await listen<Record<string, unknown>>('banix://engine-ready', () => {
        void refreshState();
      });
    }
    refreshTimer = setInterval(() => {
      if (connected) {
        void refreshDevicesAndSessions();
      }
    }, 3000);
  });

  onDestroy(() => {
    if (unlistenMeters) unlistenMeters();
    if (unlistenReady) unlistenReady();
    if (refreshTimer) clearInterval(refreshTimer);
  });

  async function onGainChange(e: CustomEvent<{ index: number; db: number }>) {
    const { index, db } = e.detail;
    sources = sources.map((s) => (s.index === index ? { ...s, gain_db: db } : s));
    const resp = await transport.sendCommand('SetChannelGain', { ch: index, db });
    if (resp.ok === false) {
      errorBanner = `Gain update failed: ${String(resp.error ?? 'unknown')}`;
      void refreshState();
    }
  }

  async function onMuteToggle(e: CustomEvent<{ index: number; muted: boolean }>) {
    const { index, muted } = e.detail;
    const resp = await transport.sendCommand('SetMute', { target: 'source', index, muted });
    if (resp.ok === false) {
      errorBanner = `Mute failed: ${String(resp.error ?? 'unknown')}`;
      return;
    }
    sources = sources.map((s) => (s.index === index ? { ...s, muted } : s));
  }

  async function onRouteToggle(
    e: CustomEvent<{ src: number; bus: number; enabled: boolean; gainDb: number }>,
  ) {
    const { src, bus, enabled, gainDb } = e.detail;
    const resp = await transport.sendCommand('SetRoute', { src, bus, gain_db: gainDb, enabled });
    if (resp.ok === false && resp.error) {
      errorBanner = `Route rejected: ${String(resp.error)}`;
      return;
    }
    errorBanner = '';
    const existing = routes.find((r) => r.src === src && r.bus === bus);
    if (existing) {
      routes = routes.map((r) => (r.src === src && r.bus === bus ? { ...r, enabled } : r));
    } else {
      routes = [...routes, { src, bus, gain_db: gainDb, enabled }];
    }
  }

  async function onMicChainUpdate(e: CustomEvent<MicChainState>) {
    micChain = e.detail;
    const resp = await transport.sendCommand('SetMicChain', { ...micChain });
    if (resp.ok === false) {
      errorBanner = `Mic DSP update failed: ${String(resp.error ?? 'unknown')}`;
    }
  }

  async function onDelayChange(e: CustomEvent<{ bus: number; ms: number }>) {
    const { bus, ms } = e.detail;
    buses = buses.map((b) => (b.index === bus ? { ...b, delay_ms: ms } : b));
    const resp = await transport.sendCommand('SetBusDelay', { bus, ms });
    if (resp.ok === false) {
      errorBanner = `Delay update failed: ${String(resp.error ?? 'unknown')}`;
    }
  }

  async function onBusDeviceChange(e: CustomEvent<{ bus: number; deviceId: string }>) {
    const { bus, deviceId } = e.detail;
    const resp = await transport.sendCommand('SetBusDevice', { bus, device_id: deviceId });
    if (resp.ok === false) {
      errorBanner = `Output device switch failed: ${String(resp.error ?? 'unknown')}`;
      void refreshState();
      return;
    }
    buses = buses.map((b) => (b.index === bus ? { ...b, device_id: deviceId } : b));
    errorBanner = '';
  }

  async function onBusMuteToggle(e: CustomEvent<{ bus: number; muted: boolean }>) {
    const { bus, muted } = e.detail;
    const resp = await transport.sendCommand('SetMute', { target: 'bus', index: bus, muted });
    if (resp.ok === false) {
      errorBanner = `Output mute failed: ${String(resp.error ?? 'unknown')}`;
      return;
    }
    buses = buses.map((b) => (b.index === bus ? { ...b, muted } : b));
  }

  async function onLoadPreset(e: CustomEvent<{ name: string }>) {
    const resp = await transport.sendCommand('LoadPreset', { name: e.detail.name });
    if (resp.ok === false) {
      errorBanner = `Load preset failed: ${String(resp.error ?? 'unknown')}`;
      return;
    }
    await refreshState();
  }

  async function onSavePreset(e: CustomEvent<{ name: string }>) {
    const resp = await transport.sendCommand('SavePreset', { name: e.detail.name });
    if (resp.ok === false) {
      errorBanner = `Save preset failed: ${String(resp.error ?? 'unknown')}`;
      return;
    }
    await refreshState();
  }

  async function onAssignApp(e: CustomEvent<{ pid: number; exe: string; channel: number }>) {
    const resp = await transport.sendCommand('AssignApp', {
      pid: e.detail.pid,
      channel: e.detail.channel,
      mode: 'process_loopback',
    });
    if (resp.ok) {
      errorBanner = '';
      apps = [...apps.filter((a) => a.pid !== e.detail.pid), e.detail];
      sessions = sessions.map((s) =>
        s.pid === e.detail.pid ? { ...s, channel: e.detail.channel } : s,
      );
    } else {
      errorBanner = `App assignment failed: ${String(resp.error ?? 'unknown')}`;
    }
  }

  async function onRegisterHotkey(e: CustomEvent<HotkeyBinding>) {
    if (typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window) {
      const { invoke } = await import('@tauri-apps/api/core');
      await invoke('register_hotkey', { binding: e.detail });
    }
  }
</script>

<main class="console">
  <header class="topbar">
    <div class="brand">
      <h1>Banix</h1>
      <span class="status" class:online={connected} data-testid="engine-status">
        {connected ? 'banixd online' : engineState === 'connecting' ? 'starting engine...' : 'banixd offline'}
      </span>
      {#if connected}
        <span class="xruns">xruns: {meters.xruns}</span>
      {/if}
    </div>

    {#if connected}
      <PresetsBar {presets} {activePreset} on:load={onLoadPreset} on:save={onSavePreset} />
    {/if}
  </header>

  {#if !connected}
    <section class="offline-card" data-testid="offline-panel">
      <h2>
        {engineState === 'connecting'
          ? 'Connecting to Banix Audio Engine...'
          : 'Banix Audio Engine is not running'}
      </h2>
      <p>
        {engineState === 'connecting'
          ? 'Starting banixd.exe and opening your audio streams.'
          : 'Start the background audio daemon to inspect live devices, meters, and routing.'}
      </p>
      <div class="offline-actions">
        <button type="button" disabled={startingEngine} on:click={startEngineAndRefresh}>
          {startingEngine ? 'Starting Audio Engine...' : 'Start Audio Engine'}
        </button>
        <button type="button" class="secondary" on:click={() => refreshState()}>Retry</button>
      </div>
    </section>
  {:else}
    {#if micAccessDenied}
      <div class="banner warn" role="alert">
        <span>Microphone access was denied by Windows Privacy settings.</span>
        <button type="button" on:click={() => transport.openMicPrivacySettings()}>
          Open Microphone Privacy
        </button>
      </div>
    {/if}

    {#if !virtualCableDetected}
      <div class="banner info" data-testid="vbcable-guidance">
        <span>
          No Banix or VB-Cable virtual endpoint detected (no-driver edition). Install
          VB-Cable to route B1 Virtual Mic into Discord or OBS.
        </span>
      </div>
    {/if}

    {#if errorBanner}
      <div class="banner error" role="alert">{errorBanner}</div>
    {/if}

    <section class="strips-row" aria-label="Channel strips">
      {#each sources as src}
        <ChannelStrip
          index={src.index}
          name={src.name}
          gainDb={src.gain_db}
          muted={src.muted}
          peak={meters.source_peak[src.index] ?? 0}
          rms={meters.source_rms[src.index] ?? 0}
          on:gainChange={onGainChange}
          on:muteToggle={onMuteToggle}
        />
      {/each}
    </section>

    <div class="mid-grid">
      <Matrix {routes} sourceCount={sources.length} on:routeToggle={onRouteToggle} />
      <OutputBuses
        {buses}
        renderDevices={devices.filter((d) => d.flow === 'render')}
        busPeaks={meters.bus_peak}
        busRms={meters.bus_rms}
        on:delayChange={onDelayChange}
        on:deviceChange={onBusDeviceChange}
        on:busMuteToggle={onBusMuteToggle}
      />
    </div>

    <MicChain {micChain} vadProb={meters.vad_prob} on:update={onMicChainUpdate} />

    <div class="bottom-grid">
      <AppRouting {apps} {sessions} on:assign={onAssignApp} />
      <HotkeysPanel on:register={onRegisterHotkey} />
    </div>
  {/if}
</main>

<style>
  :global(body) {
    margin: 0;
    background: #101216;
    color: #e6e9ef;
    font-family: 'Segoe UI Variable', 'Segoe UI', system-ui, sans-serif;
  }
  .console {
    max-width: 1120px;
    margin: 0 auto;
    padding: 14px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  .topbar {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
    padding-bottom: 8px;
    border-bottom: 1px solid #232832;
  }
  .brand {
    display: flex;
    align-items: baseline;
    gap: 10px;
  }
  h1 {
    margin: 0;
    font-size: 18px;
    font-weight: 700;
  }
  .status {
    font-size: 12px;
    color: #9ca3af;
  }
  .status.online {
    color: #4ade80;
  }
  .xruns {
    font-size: 11px;
    color: #8b93a6;
    font-variant-numeric: tabular-nums;
  }
  .banner {
    display: flex;
    justify-content: space-between;
    align-items: center;
    padding: 8px 12px;
    border-radius: 5px;
    font-size: 12px;
    border: 1px solid #2c3340;
  }
  .banner.info {
    background: #151e2e;
    border-color: #2563eb;
    color: #bfdbfe;
  }
  .banner.warn {
    background: #2b2112;
    border-color: #d97706;
    color: #fde68a;
  }
  .banner.error {
    background: #2b141a;
    border-color: #f43f5e;
    color: #fecdd3;
  }
  .strips-row {
    display: flex;
    gap: 10px;
    overflow-x: auto;
  }
  .mid-grid,
  .bottom-grid {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(360px, 1fr));
    gap: 12px;
  }
  .offline-card {
    background: #171a20;
    border: 1px solid #2c3340;
    border-radius: 8px;
    padding: 24px;
    display: flex;
    flex-direction: column;
    gap: 10px;
    max-width: 520px;
    margin: 40px auto;
  }
  .offline-card h2 {
    margin: 0;
    font-size: 17px;
  }
  .offline-card p {
    margin: 0;
    font-size: 13px;
    color: #9ca3af;
  }
  .offline-actions {
    display: flex;
    gap: 8px;
    margin-top: 6px;
  }
  .offline-actions button {
    background: #2563eb;
    color: #fff;
    border: 1px solid #3b82f6;
    border-radius: 5px;
    padding: 8px 14px;
    font-size: 13px;
    cursor: pointer;
  }
  .offline-actions button.secondary {
    background: #1f242d;
    border-color: #2c3340;
    color: #e6e9ef;
  }
</style>
