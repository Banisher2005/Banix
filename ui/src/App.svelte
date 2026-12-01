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
    type MetersSnapshot,
    type MicChainState,
    type RouteEntry,
    type SourceState,
  } from './lib/ipc';

  export let transport: BanixIpcTransport = tauriTransport;

  let connected = false;
  let micAccessDenied = false;
  let virtualCableDetected = false;
  let errorBanner = '';
  let presets: string[] = ['default'];
  let activePreset = 'default';
  let devices: AudioDevice[] = [];
  let apps: AppAssignment[] = [];
  let meters: MetersSnapshot = createDefaultMeters();

  let sources: SourceState[] = SOURCE_NAMES.slice(0, 6).map((name, i) => ({
    index: i,
    name,
    role: i,
    gain_db: 0,
    muted: false,
    active: true,
  }));

  let buses: BusState[] = BUS_NAMES.map((name, i) => ({
    index: i,
    name,
    gain_db: 0,
    muted: false,
    active: i === 0 || i === 2,
    delay_ms: 0,
    device_id: '',
  }));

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

  async function refreshState() {
    const stateResp = await transport.sendCommand('GetState');
    if (stateResp.ok && stateResp.data && typeof stateResp.data === 'object') {
      connected = true;
      const d = stateResp.data as Record<string, unknown>;
      if (typeof d.active_preset === 'string') activePreset = d.active_preset;
      if (typeof d.mic_privacy_denied === 'boolean') micAccessDenied = d.mic_privacy_denied;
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
    }

    const devResp = await transport.sendCommand('ListDevices');
    if (devResp.ok && devResp.data && typeof devResp.data === 'object') {
      const list = (devResp.data as { devices?: AudioDevice[] }).devices ?? [];
      devices = list;
      virtualCableDetected = list.some((dev) => {
        const lower = dev.name.toLowerCase();
        return lower.includes('banix') || lower.includes('vb-audio') || lower.includes('cable');
      });
    }

    const presetResp = await transport.sendCommand('ListPresets');
    if (presetResp.ok && presetResp.data && typeof presetResp.data === 'object') {
      const list = (presetResp.data as { presets?: string[] }).presets ?? [];
      presets = list.length > 0 ? list : ['default'];
    }
  }

  onMount(async () => {
    await refreshState();
    if (typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window) {
      const { listen } = await import('@tauri-apps/api/event');
      unlistenMeters = await listen<MetersSnapshot>('banix://meters', (ev) => {
        meters = ev.payload;
        connected = ev.payload.connected;
      });
    }
  });

  onDestroy(() => {
    if (unlistenMeters) unlistenMeters();
  });

  async function onGainChange(e: CustomEvent<{ index: number; db: number }>) {
    const { index, db } = e.detail;
    sources = sources.map((s) => (s.index === index ? { ...s, gain_db: db } : s));
    await transport.sendCommand('SetChannelGain', { ch: index, db });
  }

  async function onMuteToggle(e: CustomEvent<{ index: number; muted: boolean }>) {
    const { index, muted } = e.detail;
    sources = sources.map((s) => (s.index === index ? { ...s, muted } : s));
    await transport.sendCommand('SetMute', { target: 'source', index, muted });
  }

  async function onRouteToggle(
    e: CustomEvent<{ src: number; bus: number; enabled: boolean; gainDb: number }>,
  ) {
    const { src, bus, enabled, gainDb } = e.detail;
    const resp = await transport.sendCommand('SetRoute', { src, bus, gain_db: gainDb, enabled });
    if (resp.ok === false && resp.error && resp.error !== 'offline_preview') {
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
    await transport.sendCommand('SetMicChain', { ...micChain });
  }

  async function onDelayChange(e: CustomEvent<{ bus: number; ms: number }>) {
    const { bus, ms } = e.detail;
    buses = buses.map((b) => (b.index === bus ? { ...b, delay_ms: ms } : b));
    await transport.sendCommand('SetBusDelay', { bus, ms });
  }

  async function onBusDeviceChange(e: CustomEvent<{ bus: number; deviceId: string }>) {
    const { bus, deviceId } = e.detail;
    buses = buses.map((b) => (b.index === bus ? { ...b, device_id: deviceId } : b));
    await transport.sendCommand('SetBusDevice', { bus, device_id: deviceId });
  }

  async function onBusMuteToggle(e: CustomEvent<{ bus: number; muted: boolean }>) {
    const { bus, muted } = e.detail;
    buses = buses.map((b) => (b.index === bus ? { ...b, muted } : b));
    await transport.sendCommand('SetMute', { target: 'bus', index: bus, muted });
  }

  async function onLoadPreset(e: CustomEvent<{ name: string }>) {
    await transport.sendCommand('LoadPreset', { name: e.detail.name });
    await refreshState();
  }

  async function onSavePreset(e: CustomEvent<{ name: string }>) {
    await transport.sendCommand('SavePreset', { name: e.detail.name });
    await refreshState();
  }

  async function onAssignApp(e: CustomEvent<{ pid: number; exe: string; channel: number }>) {
    const resp = await transport.sendCommand('AssignApp', {
      pid: e.detail.pid,
      channel: e.detail.channel,
    });
    if (resp.ok || resp.error === 'offline_preview') {
      apps = [...apps.filter((a) => a.pid !== e.detail.pid), e.detail];
    } else if (resp.error) {
      errorBanner = `App assignment failed: ${String(resp.error)}`;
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
      <span class="status" class:online={connected}>
        {connected ? 'banixd online' : 'offline preview'}
      </span>
      <span class="xruns">xruns: {meters.xruns}</span>
    </div>

    <PresetsBar {presets} {activePreset} on:load={onLoadPreset} on:save={onSavePreset} />
  </header>

  {#if micAccessDenied}
    <div class="banner warn" role="alert">
      <span>Microphone access was denied by Windows Privacy settings.</span>
      <button type="button" on:click={() => transport.openMicPrivacySettings()}>
        Open Microphone Privacy
      </button>
    </div>
  {/if}

  {#if connected && !virtualCableDetected}
    <div class="banner info" data-testid="vbcable-guidance">
      <span>
        No Banix or VB-Cable virtual endpoint detected (v0.1.0-preview no-driver edition). Install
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
    <AppRouting {apps} on:assign={onAssignApp} />
    <HotkeysPanel on:register={onRegisterHotkey} />
  </div>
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
</style>
