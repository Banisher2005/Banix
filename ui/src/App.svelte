<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import AppRouting from './components/AppRouting.svelte';
  import ChannelStrip from './components/ChannelStrip.svelte';
  import HotkeysPanel from './components/HotkeysPanel.svelte';
  import Matrix from './components/Matrix.svelte';
  import MicChain from './components/MicChain.svelte';
  import OutputBuses from './components/OutputBuses.svelte';
  import PresetsBar from './components/PresetsBar.svelte';
  import SetupWizard from './components/SetupWizard.svelte';
  import SimpleHome from './components/SimpleHome.svelte';
  import { Icon } from './lib/icons';
  import { createMockDaemonTransport } from './lib/mockDaemon';
  import {
    BUS_NAMES,
    SOURCE_NAMES,
    createDefaultMeters,
    tauriTransport,
    type AppAssignment,
    type AudioDevice,
    type BanixIpcTransport,
    type BusState,
    type CableCheckStatus,
    type HotkeyBinding,
    type LiveSession,
    type MetersSnapshot,
    type MicChainState,
    type MicStatusKind,
    type RouteEntry,
    type SourceBindingTelemetry,
    type SourceState,
  } from './lib/ipc';

  export let transport: BanixIpcTransport = tauriTransport;
  export let skipWizardOnMount = false;
  export let initialMode: 'simple' | 'nerds' | undefined = undefined;

  let connected = false;
  let engineState: 'connecting' | 'online' | 'offline' = 'connecting';
  let startingEngine = false;
  let standby = false;
  let viewMode: 'simple' | 'nerds' = initialMode ?? 'simple';
  let keepRunning = false;
  let micAccessDenied = false;
  let micStatus: MicStatusKind = 'ok';
  let micStatusDetail = '';
  let virtualCableDetected = false;
  let autoDuckEnabled = true;
  let musicBalance = 0.5;
  let cableCheck: CableCheckStatus = {
    has_cable_input: false,
    has_cable_output: false,
    has_16ch_cable: false,
    using_16ch_cable: false,
    device_rate: 48000,
    device_channels: 2,
    device_bits: 24,
    enhancements_enabled: false,
    format_ok: false,
  };
  let errorBanner = '';
  let toastMessage = '';
  let toastTimer: ReturnType<typeof setTimeout> | null = null;
  let pendingKeys: Record<string, boolean> = {};
  let errorKeys: Record<string, boolean> = {};
  let lastStateGen = 0;
  let micRecheckTimer: ReturnType<typeof setInterval> | null = null;
  let mockPollTimer: ReturnType<typeof setInterval> | null = null;
  let theme: 'dark' | 'light' = 'dark';
  let wizardOpen = false;
  let wizardStep = 1;
  let diagOpen = false;
  let diagText = '';
  let diagCopied = false;
  let reportStatus = '';
  let updateStatus = '';

  let presets: string[] = [];
  let activePreset = '';
  let devices: AudioDevice[] = [];
  let sessions: LiveSession[] = [];
  let apps: AppAssignment[] = [];
  let sourceTelemetry: SourceBindingTelemetry[] = [];
  let selectedMicDeviceId = '';
  let soloedIndex: number | null = null;
  let preSoloMutes: Record<number, boolean> = {};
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

  $: renderDevices = devices.filter((d) => d.flow === 'render');
  $: captureDevices = devices.filter((d) => d.flow === 'capture');
  $: lostSourceDevices = sourceTelemetry.filter((s) => s.device_lost);
  $: lostBusDevices = buses.filter(
    (b) =>
      b.device_id &&
      b.device_id !== 'none' &&
      renderDevices.length > 0 &&
      !renderDevices.some((d) => d.id === b.device_id || d.name === b.device_id),
  );
  $: hasUnplugged = lostSourceDevices.length > 0 || lostBusDevices.length > 0;

  function showToast(msg: string) {
    toastMessage = msg;
    if (toastTimer) clearTimeout(toastTimer);
    toastTimer = setTimeout(() => {
      toastMessage = '';
    }, 3500);
  }

  function markPending(key: string, val: boolean) {
    pendingKeys = { ...pendingKeys, [key]: val };
  }

  function flashErrorKey(key: string) {
    errorKeys = { ...errorKeys, [key]: true };
    setTimeout(() => {
      errorKeys = { ...errorKeys, [key]: false };
    }, 650);
  }

  function humanErrorReason(raw: unknown): string {
    const code = String(raw ?? 'unknown');
    if (code === 'loop_detected') return 'That would create an audio feedback loop into your virtual mic.';
    if (code === 'mix_minus_violation') return 'Chat cannot be sent to B1 Virtual Mic (prevents echo).';
    if (code === 'cycle_detected') return 'That route creates a routing cycle.';
    return `Action rejected (${code}).`;
  }

  function toggleViewMode() {
    viewMode = viewMode === 'simple' ? 'nerds' : 'simple';
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.viewMode', viewMode);
      } catch {
        // Ignore
      }
    }
  }

  async function onToggleKeepRunning(next: boolean) {
    keepRunning = next;
    if (transport.setKeepRunning) {
      await transport.setKeepRunning(next);
    }
  }

  async function onBackToNormal() {
    markPending('back-to-normal', true);
    const resp = await transport.sendCommand('BackToNormal');
    markPending('back-to-normal', false);
    if (resp.ok === false) {
      flashErrorKey('back-to-normal');
      showToast(humanErrorReason(resp.error));
      return;
    }
    standby = true;
    await refreshState();
  }

  async function onTurnBanixOn() {
    markPending('turn-banix-on', true);
    const resp = await transport.sendCommand('TurnBanixOn');
    markPending('turn-banix-on', false);
    if (resp.ok === false) {
      flashErrorKey('turn-banix-on');
      showToast(humanErrorReason(resp.error));
      return;
    }
    standby = false;
    await refreshState();
  }

  async function onQuitBanix() {
    if (transport.setKeepRunning) {
      await transport.setKeepRunning(false);
    }
    await transport.sendCommand('BackToNormal');
    await transport.sendCommand('Shutdown');
    if (transport.quitApp) {
      await transport.quitApp();
    }
  }

  function applyTheme(next: 'dark' | 'light') {
    theme = next;
    if (typeof document !== 'undefined') {
      document.documentElement.setAttribute('data-theme', next);
    }
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.theme', next);
      } catch {
        // Ignore restricted storage
      }
    }
  }

  function toggleTheme() {
    applyTheme(theme === 'dark' ? 'light' : 'dark');
  }

  function closeWizard(e: CustomEvent<{ completed: boolean }>) {
    wizardOpen = false;
    if (e.detail.completed) wizardStep = 1;
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.wizardDone', '1');
        if (e.detail.completed) localStorage.removeItem('banix.wizardStep');
      } catch {
        // Ignore
      }
    }
  }

  function onWizardStepChange(e: CustomEvent<{ step: number }>) {
    wizardStep = e.detail.step;
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.wizardStep', String(wizardStep));
      } catch {
        // Ignore
      }
    }
  }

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
      if (typeof d.state_gen === 'number') lastStateGen = d.state_gen;
      if (typeof d.standby === 'boolean') standby = d.standby;
      if (typeof d.active_preset === 'string') activePreset = d.active_preset;
      if (typeof d.mic_privacy_denied === 'boolean') micAccessDenied = d.mic_privacy_denied;
      if (typeof d.mic_status === 'string') {
        micStatus = d.mic_status as MicStatusKind;
      } else {
        micStatus = micAccessDenied ? 'access_denied' : 'ok';
      }
      if (typeof d.mic_status_detail === 'string') micStatusDetail = d.mic_status_detail;
      if (typeof d.auto_duck_enabled === 'boolean') autoDuckEnabled = d.auto_duck_enabled;
      if (typeof d.music_balance === 'number') musicBalance = d.music_balance;
      if (d.cable_check && typeof d.cable_check === 'object') {
        cableCheck = { ...cableCheck, ...(d.cable_check as Partial<CableCheckStatus>) };
      }
      if (typeof d.driver_mode === 'string') {
        virtualCableDetected =
          d.driver_mode === 'banix_driver' || d.driver_mode === 'compatible_cable';
      }
      if (Array.isArray(d.source_bindings)) {
        sourceTelemetry = d.source_bindings as SourceBindingTelemetry[];
        const micBinding = sourceTelemetry.find((b) => b.index === 0);
        if (micBinding && typeof micBinding.device_id === 'string') {
          selectedMicDeviceId = micBinding.device_id;
        }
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

  async function openDiagnostics() {
    diagOpen = true;
    diagCopied = false;
    diagText = 'Gathering audio endpoints, engine state, and health checks...';
    if (transport.getDiagnostics) {
      diagText = await transport.getDiagnostics();
    } else {
      diagText = JSON.stringify(
        {
          connected,
          engineState,
          micAccessDenied,
          virtualCableDetected,
          xruns: meters.xruns,
          devicesCount: devices.length,
          sources,
          buses,
        },
        null,
        2,
      );
    }
  }

  async function copyDiagnostics() {
    const text =
      diagText ||
      JSON.stringify({ connected, engineState, errorBanner, xruns: meters.xruns }, null, 2);
    if (!diagText && transport.getDiagnostics) {
      diagText = await transport.getDiagnostics();
    }
    const payload = diagText || text;
    if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
      await navigator.clipboard.writeText(payload);
    }
    diagCopied = true;
    setTimeout(() => {
      diagCopied = false;
    }, 2500);
  }

  async function onExportProblemReport() {
    reportStatus = 'Creating problem report zip...';
    try {
      if (transport.exportProblemReport) {
        const zipPath = await transport.exportProblemReport();
        reportStatus = `Saved problem report: ${zipPath}`;
      } else {
        reportStatus = 'Problem report export requires desktop Tauri runtime.';
      }
    } catch (e) {
      reportStatus = `Export failed: ${String(e)}`;
    }
  }

  async function onCheckUpdates() {
    updateStatus = 'Checking GitHub Releases...';
    try {
      const resp = await fetch('https://api.github.com/repos/Banisher2005/Banix/releases/latest', {
        headers: { Accept: 'application/vnd.github+json' },
      });
      if (!resp.ok) {
        updateStatus = `Release check unavailable (HTTP ${resp.status}).`;
        return;
      }
      const data = (await resp.json()) as { tag_name?: string; html_url?: string };
      updateStatus = data.tag_name
        ? `Latest published release: ${data.tag_name}`
        : 'You are on the latest release.';
    } catch {
      updateStatus = 'Could not reach GitHub Releases (offline or firewall).';
    }
  }

  onMount(async () => {
    if (import.meta.env.DEV && typeof window !== 'undefined') {
      const sp = new URLSearchParams(window.location.search);
      if (sp.get('mock') === '1') {
        const mock = createMockDaemonTransport();
        transport = mock.transport;
        meters = mock.getMeters();
        mockPollTimer = setInterval(() => {
          meters = mock.getMeters();
        }, 33);
      }
      const modeParam = sp.get('mode');
      if (modeParam === 'simple' || modeParam === 'nerds') {
        viewMode = modeParam;
      }
    }
    if (!initialMode && typeof localStorage !== 'undefined') {
      try {
        const sp = typeof window !== 'undefined' ? new URLSearchParams(window.location.search) : null;
        if (!sp?.get('mode')) {
          const savedMode = localStorage.getItem('banix.viewMode');
          if (savedMode === 'simple' || savedMode === 'nerds') viewMode = savedMode;
        }
      } catch {
        // Ignore
      }
    }
    if (transport.getKeepRunning) {
      keepRunning = await transport.getKeepRunning();
    }
    if (typeof localStorage !== 'undefined') {
      try {
        const savedTheme = localStorage.getItem('banix.theme');
        if (savedTheme === 'light' || savedTheme === 'dark') applyTheme(savedTheme);
        else applyTheme('dark');
      } catch {
        applyTheme('dark');
      }
    }

    const ok = await refreshState();
    if (!ok) {
      for (let i = 0; i < 8; i++) {
        await new Promise((r) => setTimeout(r, 250));
        if (await refreshState()) break;
      }
    }

    if (connected && !skipWizardOnMount && typeof localStorage !== 'undefined') {
      try {
        const sp =
          import.meta.env.DEV && typeof window !== 'undefined'
            ? new URLSearchParams(window.location.search)
            : null;
        const savedStep = Number(localStorage.getItem('banix.wizardStep') ?? '1');
        if (savedStep >= 1 && savedStep <= 7) wizardStep = savedStep;
        if (sp?.get('wizard') === '1') {
          wizardOpen = true;
        } else if (localStorage.getItem('banix.wizardDone') !== '1' && sp?.get('skipWizard') !== '1') {
          wizardOpen = true;
        }
      } catch {
        // Ignore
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
        } else if (!wasConnected || (ev.payload.state_gen && ev.payload.state_gen !== lastStateGen)) {
          void refreshState();
        }
      });
      unlistenReady = await listen<Record<string, unknown>>('banix://engine-ready', () => {
        void refreshState();
      });
    }
    const onFocus = () => {
      if (connected && micStatus !== 'ok') {
        void transport.sendCommand('RecheckMic').then(() => refreshState());
      }
    };
    if (typeof window !== 'undefined') {
      window.addEventListener('focus', onFocus);
    }
    micRecheckTimer = setInterval(() => {
      if (connected && micStatus !== 'ok') {
        void transport.sendCommand('RecheckMic').then(() => refreshState());
      }
    }, 2000);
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
    if (micRecheckTimer) clearInterval(micRecheckTimer);
    if (mockPollTimer) clearInterval(mockPollTimer);
    if (toastTimer) clearTimeout(toastTimer);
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
    const key = `mute-${index}`;
    const prev = sources.find((s) => s.index === index)?.muted ?? !muted;
    sources = sources.map((s) => (s.index === index ? { ...s, muted } : s));
    markPending(key, true);
    const resp = await transport.sendCommand('SetMute', { target: 'source', index, muted });
    markPending(key, false);
    if (resp.ok === false) {
      sources = sources.map((s) => (s.index === index ? { ...s, muted: prev } : s));
      flashErrorKey(key);
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason);
      return;
    }
  }

  async function onSoloToggle(e: CustomEvent<{ index: number }>) {
    const idx = e.detail.index;
    if (soloedIndex === idx) {
      soloedIndex = null;
      await Promise.all(
        sources.map(async (s) => {
          const restore = preSoloMutes[s.index] ?? false;
          await transport.sendCommand('SetMute', { target: 'source', index: s.index, muted: restore });
        }),
      );
      sources = sources.map((s) => ({ ...s, muted: preSoloMutes[s.index] ?? false }));
      return;
    }

    if (soloedIndex === null) {
      preSoloMutes = Object.fromEntries(sources.map((s) => [s.index, s.muted]));
    }
    soloedIndex = idx;
    await Promise.all(
      sources.map(async (s) => {
        const shouldMute = s.index !== idx;
        await transport.sendCommand('SetMute', { target: 'source', index: s.index, muted: shouldMute });
      }),
    );
    sources = sources.map((s) => ({ ...s, muted: s.index !== idx }));
  }

  async function onRouteToggle(
    e: CustomEvent<{ src: number; bus: number; enabled: boolean; gainDb: number }>,
  ) {
    const { src, bus, enabled, gainDb } = e.detail;
    const key = `route-${src}-${bus}`;
    const prevEnabled = routes.find((r) => r.src === src && r.bus === bus)?.enabled ?? false;
    const applyLocal = (en: boolean) => {
      const existing = routes.find((r) => r.src === src && r.bus === bus);
      if (existing) {
        routes = routes.map((r) => (r.src === src && r.bus === bus ? { ...r, enabled: en } : r));
      } else {
        routes = [...routes, { src, bus, gain_db: gainDb, enabled: en }];
      }
    };
    applyLocal(enabled);
    markPending(key, true);
    const resp = await transport.sendCommand('SetRoute', { src, bus, gain_db: gainDb, enabled });
    markPending(key, false);
    if (resp.ok === false) {
      applyLocal(prevEnabled);
      flashErrorKey(key);
      const reason = humanErrorReason(resp.error);
      errorBanner = `Route rejected: ${String(resp.error ?? 'unknown')}`;
      showToast(reason);
      return;
    }
    errorBanner = '';
  }

  async function onMicChainUpdate(e: CustomEvent<MicChainState>) {
    const prev = micChain;
    micChain = e.detail;
    markPending('clarity', true);
    const resp = await transport.sendCommand('SetMicChain', { ...micChain });
    markPending('clarity', false);
    if (resp.ok === false) {
      micChain = prev;
      flashErrorKey('clarity');
      const reason = humanErrorReason(resp.error);
      errorBanner = `Mic DSP update failed: ${String(resp.error ?? 'unknown')}`;
      showToast(reason);
    }
  }

  async function onMicDeviceChange(e: CustomEvent<{ deviceId: string }>) {
    selectedMicDeviceId = e.detail.deviceId;
    const resp = await transport.sendCommand('SetSourceDevice', {
      ch: 0,
      kind: 'capture',
      device_id: e.detail.deviceId,
    });
    if (resp.ok === false) {
      errorBanner = `Could not switch microphone: ${String(resp.error ?? 'unknown')}`;
      return;
    }
    errorBanner = '';
    await refreshState();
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

  function appsForChannel(chIdx: number, list: AppAssignment[]): string[] {
    return list.filter((a) => a.channel === chIdx).map((a) => a.exe);
  }

  $: mediaSource = sources.find((s) => s.index === 4);
  $: musicVolumePct = mediaSource
    ? Math.max(0, Math.min(100, Math.round(mediaSource.gain_db <= -59 ? 0 : Math.pow(10, mediaSource.gain_db / 20) * 100)))
    : 100;
  $: sendMusicToMic = routes.some((r) => r.src === 4 && r.bus === 2 && r.enabled);
  $: hearMyself = routes.some((r) => r.src === 0 && r.bus === 0 && r.enabled);
  $: musicAssignedSession = sessions.find((s) => s.channel === 4);
  $: activeSimpleMusicPid = musicAssignedSession?.pid ?? (apps.find((a) => a.channel === 4)?.pid ?? 0);
  $: musicBalancePct = Math.round(Math.max(0, Math.min(1, musicBalance)) * 100);
  $: b1Clipping = ((meters.bus_clip_mask ?? 0) & 4) !== 0;

  async function onToggleDucking(e: CustomEvent<{ enabled: boolean }>) {
    const prev = autoDuckEnabled;
    autoDuckEnabled = e.detail.enabled;
    markPending('ducking', true);
    const resp = await transport.sendCommand('SetDucking', { enabled: e.detail.enabled, depth_db: -10 });
    markPending('ducking', false);
    if (resp.ok === false) {
      autoDuckEnabled = prev;
      flashErrorKey('ducking');
      showToast(humanErrorReason(resp.error));
    }
  }

  async function onMusicBalanceChange(e: CustomEvent<{ pct: number }>) {
    const nextBal = Math.max(0, Math.min(1, e.detail.pct / 100));
    musicBalance = nextBal;
    await transport.sendCommand('SetMusicBalance', { balance: nextBal });
  }

  async function playSetupTone(): Promise<boolean> {
    const resp = await transport.sendCommand('PlayTestTone');
    return resp.ok !== false;
  }

  async function runSetupMusicCheck(): Promise<Record<string, unknown>> {
    const resp = await transport.sendCommand('RunSetupMusicTest');
    const data = (resp.data && typeof resp.data === 'object' ? resp.data : {}) as Record<string, unknown>;
    return {
      ...data,
      passed: resp.ok !== false && data.passed !== false,
      error: data.error ?? resp.error,
    };
  }

  async function recheckSetupAll(): Promise<void> {
    await transport.sendCommand('RecheckMic');
    const cResp = await transport.sendCommand('CheckCableStatus');
    if (cResp.ok && cResp.data && typeof cResp.data === 'object') {
      cableCheck = { ...cableCheck, ...(cResp.data as Partial<CableCheckStatus>) };
    }
    await refreshState();
  }

  function pctToDb(pct: number): number {
    if (pct <= 0) return -60;
    return Math.max(-60, Math.min(0, 20 * Math.log10(pct / 100)));
  }
</script>

<main class="console">
  <header class="topbar">
    <div class="brand-group">
      <div class="logo-mark" aria-hidden="true">
        <Icon name="speaker" size={15} />
      </div>
      <h1>Banix</h1>

      <span class="pill" class:online={connected && !standby} data-testid="engine-status">
        <span class="dot"></span>
        {#if viewMode === 'simple'}
          {standby ? 'Audio back to normal' : connected ? 'Ready' : engineState === 'connecting' ? 'Starting...' : 'Off'}
        {:else}
          {standby ? 'banixd standby' : connected ? 'banixd online' : engineState === 'connecting' ? 'starting engine...' : 'banixd offline'}
        {/if}
      </span>

      {#if connected && !standby}
        <span
          class="pill"
          class:online={virtualCableDetected}
          class:warn={!virtualCableDetected}
        >
          {#if viewMode === 'simple'}
            {virtualCableDetected ? 'Virtual mic ready' : 'Virtual mic needed'}
          {:else}
            {virtualCableDetected ? 'Virtual mic ready' : 'Virtual cable needed'}
          {/if}
        </span>
        {#if viewMode === 'nerds'}
          <span class="metric-pill">xruns: {meters.xruns}</span>
        {/if}
      {/if}
    </div>

    <div class="top-actions">
      {#if viewMode === 'nerds' && connected && !standby}
        <PresetsBar {presets} {activePreset} on:load={onLoadPreset} on:save={onSavePreset} />
        <label class="keep-running-chk" title="Keep Banix audio routing running in the tray when you close this window">
          <input
            type="checkbox"
            checked={keepRunning}
            on:change={(e) => onToggleKeepRunning(e.currentTarget.checked)}
          />
          <Icon name="tray" size={13} />
          <span>Keep Banix running</span>
        </label>
        <button type="button" class="tool-btn" on:click={toggleTheme}>
          {theme === 'dark' ? 'Light theme' : 'Dark theme'}
        </button>
        <button type="button" class="tool-btn" on:click={openDiagnostics}>
          <Icon name="settings" size={13} />
          <span>Diagnostics</span>
        </button>
      {/if}

      {#if connected && !standby}
        <button
          type="button"
          class="tool-btn back-normal-btn"
          class:is-pending={Boolean(pendingKeys['back-to-normal'])}
          data-testid="back-to-normal-btn"
          on:click={onBackToNormal}
        >
          Back to normal
        </button>
        <button type="button" class="tool-btn" on:click={() => (wizardOpen = true)}>
          Setup guide
        </button>
      {/if}

      <button
        type="button"
        class="tool-btn mode-btn"
        data-testid="mode-toggle-btn"
        on:click={toggleViewMode}
      >
        {viewMode === 'simple' ? 'For nerds' : 'Simple'}
      </button>
    </div>
  </header>

  {#if !connected}
    <section class="offline-card" data-testid="offline-panel">
      <div class="state-head">
        <Icon name="warning" size={18} class="state-ico" />
        <h2>
          {engineState === 'connecting'
            ? 'Connecting to Banix audio engine...'
            : 'Banix audio engine is not running'}
        </h2>
      </div>
      <p>
        {engineState === 'connecting'
          ? 'Starting audio engine and opening your audio endpoints.'
          : 'Start the audio engine to inspect your microphone, apps, and routing.'}
      </p>
      <div class="offline-actions">
        <button type="button" class="primary" disabled={startingEngine} on:click={startEngineAndRefresh}>
          {startingEngine ? 'Starting audio engine...' : 'Start audio engine'}
        </button>
        <button type="button" on:click={() => refreshState()}>Retry</button>
        <button type="button" on:click={copyDiagnostics}>
          {diagCopied ? 'Copied diagnostics' : 'Copy diagnostics'}
        </button>
      </div>
    </section>
  {:else if standby}
    <section class="offline-card standby-card" data-testid="standby-card">
      <div class="state-head">
        <Icon name="check" size={18} class="state-ico ok" />
        <h2>Banix is off. Windows audio is back to normal.</h2>
      </div>
      <p>All Banix capture and virtual mic streams are stopped and your Windows default playback and recording devices are restored.</p>
      <div class="offline-actions">
        <button
          type="button"
          class="primary"
          disabled={Boolean(pendingKeys['turn-banix-on'])}
          data-testid="turn-banix-on-btn"
          on:click={onTurnBanixOn}
        >
          Turn Banix on
        </button>
        <button type="button" data-testid="quit-banix-btn" on:click={onQuitBanix}>
          <Icon name="close" size={13} />
          <span>Quit Banix</span>
        </button>
      </div>
    </section>
  {:else if wizardOpen}
    <SetupWizard
      open={wizardOpen}
      step={wizardStep}
      {captureDevices}
      {renderDevices}
      selectedMicId={selectedMicDeviceId}
      selectedHeadphoneId={buses[0]?.device_id ?? ''}
      selectedVbcableId={buses[2]?.device_id ?? ''}
      {micStatus}
      {micAccessDenied}
      {virtualCableDetected}
      {cableCheck}
      micPeak={meters.mic_raw_level ?? (meters.source_peak[0] ?? 0)}
      micBands={meters.mic_bands ?? []}
      onPlayTestTone={playSetupTone}
      onRunMusicTest={runSetupMusicCheck}
      onRecheckAll={recheckSetupAll}
      on:close={closeWizard}
      on:stepChange={onWizardStepChange}
      on:selectMic={onMicDeviceChange}
      on:selectHeadphones={(e) =>
        onBusDeviceChange(new CustomEvent('deviceChange', { detail: { bus: 0, deviceId: e.detail.deviceId } }))}
      on:selectVirtualMic={(e) =>
        onBusDeviceChange(new CustomEvent('deviceChange', { detail: { bus: 2, deviceId: e.detail.deviceId } }))}
      on:openPrivacy={() => transport.openMicPrivacySettings()}
      on:openSoundSettings={() => transport.openSoundSettings?.()}
      on:openVbCableUrl={() => transport.openExternalUrl?.('https://vb-audio.com/Cable/')}
      on:fixHearMyselfOff={() =>
        onRouteToggle(new CustomEvent('routeToggle', { detail: { src: 0, bus: 0, enabled: false, gainDb: 0 } }))}
      on:fixUnmuteMic={() =>
        onMuteToggle(new CustomEvent('muteToggle', { detail: { index: 0, muted: false } }))}
      on:fixMusicBalanced={() => {
        void onGainChange(new CustomEvent('gainChange', { detail: { index: 4, db: pctToDb(75) } }));
        void onMusicBalanceChange(new CustomEvent('bal', { detail: { pct: 50 } }));
      }}
      on:backToNormal={() => {
        wizardOpen = false;
        void onBackToNormal();
      }}
    />
  {:else if viewMode === 'simple'}
    <SimpleHome
      micLevel={meters.mic_raw_level ?? (meters.source_peak[0] ?? 0)}
      micBands={meters.mic_bands ?? []}
      micMuted={Boolean(sources[0]?.muted)}
      voiceClarity={micChain.rnnoise_enabled}
      {micStatus}
      {captureDevices}
      {selectedMicDeviceId}
      {sessions}
      musicPid={activeSimpleMusicPid}
      {musicVolumePct}
      {musicBalancePct}
      {autoDuckEnabled}
      {sendMusicToMic}
      {b1Clipping}
      {hearMyself}
      {renderDevices}
      selectedHeadphoneId={buses[0]?.device_id ?? ''}
      {virtualCableDetected}
      {pendingKeys}
      {errorKeys}
      on:selectMic={onMicDeviceChange}
      on:toggleClarity={(e) =>
        onMicChainUpdate(new CustomEvent('update', { detail: { ...micChain, rnnoise_enabled: e.detail.enabled } }))}
      on:toggleMicMute={(e) =>
        onMuteToggle(new CustomEvent('muteToggle', { detail: { index: 0, muted: e.detail.muted } }))}
      on:openMicSettings={() => transport.openMicPrivacySettings()}
      on:pickMusicApp={(e) =>
        onAssignApp(new CustomEvent('assign', { detail: { pid: e.detail.pid, exe: e.detail.exe, channel: 4 } }))}
      on:musicVolumeChange={(e) =>
        onGainChange(new CustomEvent('gainChange', { detail: { index: 4, db: pctToDb(e.detail.pct) } }))}
      on:musicBalanceChange={onMusicBalanceChange}
      on:toggleDucking={onToggleDucking}
      on:toggleMusicToMic={(e) =>
        onRouteToggle(new CustomEvent('routeToggle', { detail: { src: 4, bus: 2, enabled: e.detail.enabled, gainDb: 0 } }))}
      on:toggleHearMyself={(e) =>
        onRouteToggle(new CustomEvent('routeToggle', { detail: { src: 0, bus: 0, enabled: e.detail.enabled, gainDb: 0 } }))}
      on:getVbCable={() => transport.openExternalUrl?.('https://vb-audio.com/Cable/')}
      on:recheckVbCable={() => refreshState()}
    />
  {:else}
    {#if micAccessDenied || !virtualCableDetected || hasUnplugged || errorBanner}
      <section class="alerts-stack" aria-label="Status alerts">
        {#if micAccessDenied}
          <div class="banner warn" role="alert">
            <span class="banner-msg">
              <Icon name="warning" size={14} />
              <span>Microphone access is blocked in Windows Privacy settings. Enable desktop app access to clean and route your mic.</span>
            </span>
            <button type="button" on:click={() => transport.openMicPrivacySettings()}>
              Open microphone privacy
            </button>
          </div>
        {/if}

        {#if hasUnplugged}
          <div class="banner warn" role="alert" data-testid="unplugged-banner">
            <span class="banner-msg">
              <Icon name="plug" size={14} />
              <span>An assigned audio device was disconnected. Pick a replacement in Outputs or Mic clarity.</span>
            </span>
            <button type="button" on:click={() => refreshState()}>Refresh devices</button>
          </div>
        {/if}

        {#if !virtualCableDetected}
          <div class="banner info" data-testid="vbcable-guidance">
            <span class="banner-msg">
              <Icon name="plug" size={14} />
              <span>
                No Banix or VB-Cable virtual endpoint detected (no-driver edition). Install VB-Cable to
                send B1 virtual mic into Discord or OBS.
              </span>
            </span>
            <button
              type="button"
              on:click={() => transport.openExternalUrl?.('https://vb-audio.com/Cable/')}
            >
              Get VB-Cable
            </button>
          </div>
        {/if}

        {#if errorBanner}
          <div class="banner error" role="alert">
            <span class="banner-msg">
              <Icon name="warning" size={14} />
              <span>{errorBanner}</span>
            </span>
            <div class="banner-btns">
              <button type="button" on:click={copyDiagnostics}>
                {diagCopied ? 'Copied' : 'Copy diagnostics'}
              </button>
              <button type="button" on:click={() => (errorBanner = '')} aria-label="Dismiss alert">
                <Icon name="close" size={12} />
                <span>Dismiss</span>
              </button>
            </div>
          </div>
        {/if}
      </section>
    {/if}

    <div class="workspace-grid">
      <div class="left-pane">
        <section class="strips-row" aria-label="Channel strips">
          {#each sources as src}
            <ChannelStrip
              index={src.index}
              name={src.name}
              gainDb={src.gain_db}
              muted={src.muted}
              soloed={soloedIndex === src.index}
              peak={meters.source_peak[src.index] ?? 0}
              rms={meters.source_rms[src.index] ?? 0}
              {routes}
              {pendingKeys}
              {errorKeys}
              assignedApps={appsForChannel(src.index, apps)}
              on:gainChange={onGainChange}
              on:muteToggle={onMuteToggle}
              on:soloToggle={onSoloToggle}
              on:routeToggle={onRouteToggle}
              on:dropApp={onAssignApp}
            />
          {/each}
        </section>

        <MicChain
          {micChain}
          vadProb={meters.vad_prob}
          micPeak={meters.mic_raw_level || (meters.source_peak[0] ?? 0)}
          micRms={meters.source_rms[0] ?? 0}
          {captureDevices}
          {selectedMicDeviceId}
          on:update={onMicChainUpdate}
          on:micDeviceChange={onMicDeviceChange}
        />

        <Matrix {routes} sourceCount={sources.length} on:routeToggle={onRouteToggle} />
      </div>

      <aside class="right-pane">
        <OutputBuses
          {buses}
          {renderDevices}
          busPeaks={meters.bus_peak}
          busRms={meters.bus_rms}
          on:delayChange={onDelayChange}
          on:deviceChange={onBusDeviceChange}
          on:busMuteToggle={onBusMuteToggle}
        />

        <AppRouting {apps} {sessions} on:assign={onAssignApp} />

        <HotkeysPanel on:register={onRegisterHotkey} />
      </aside>
    </div>
  {/if}

  {#if diagOpen}
    <div class="diag-backdrop" role="dialog" aria-modal="true" aria-label="Banix Diagnostics">
      <div class="diag-modal">
        <header class="diag-head">
          <h2>Diagnostics &amp; engine health</h2>
          <button type="button" on:click={() => (diagOpen = false)} aria-label="Close diagnostics">
            <Icon name="close" size={13} />
            <span>Close</span>
          </button>
        </header>
        <pre class="diag-pre">{diagText}</pre>
        {#if reportStatus || updateStatus}
          <p class="diag-note" data-testid="diag-status-note">{reportStatus || updateStatus}</p>
        {/if}
        <footer class="diag-foot">
          <button type="button" on:click={onCheckUpdates}>Check for updates</button>
          <button type="button" on:click={() => transport.openLogsFolder?.()}>
            Open logs folder
          </button>
          <button type="button" on:click={onExportProblemReport}>Report a problem (.zip)</button>
          <button type="button" class="primary" on:click={copyDiagnostics}>
            {diagCopied ? 'Copied to clipboard' : 'Copy diagnostics'}
          </button>
        </footer>
      </div>
    </div>
  {/if}
  {#if toastMessage}
    <div class="feedback-toast" role="status" aria-live="polite" data-testid="feedback-toast">
      {toastMessage}
    </div>
  {/if}
</main>

<style>
  .console {
    position: relative;
    z-index: 1;
    max-width: 1480px;
    margin: 0 auto;
    padding: 12px 16px 18px;
    display: flex;
    flex-direction: column;
    gap: 12px;
    min-height: 100vh;
  }
  @media (max-height: 690px) {
    .console {
      padding: 8px 12px 10px;
      gap: 8px;
    }
    .topbar {
      padding: 6px 10px;
    }
  }
  .topbar {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
    padding: 8px 12px;
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
  }
  .brand-group {
    display: flex;
    align-items: center;
    gap: 10px;
    flex-wrap: wrap;
  }
  .logo-mark {
    width: 28px;
    height: 28px;
    border-radius: var(--radius-control);
    background: var(--accent-soft);
    border: 1px solid var(--accent-border);
    color: var(--accent-primary);
    display: grid;
    place-items: center;
  }
  h1 {
    margin: 0;
    font-size: 16px;
    font-weight: 700;
    color: var(--text-primary);
  }
  .pill {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 11px;
    font-weight: 600;
    padding: 3px 9px;
    border-radius: var(--radius-control);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }
  .pill .dot {
    width: 7px;
    height: 7px;
    border-radius: var(--radius-pill);
    background: var(--text-muted);
  }
  .pill.online {
    background: var(--ok-soft);
    border-color: var(--ok-border);
    color: var(--ok-text);
  }
  .pill.online .dot {
    background: var(--ok);
  }
  .pill.warn {
    background: var(--warn-soft);
    border-color: var(--warn-border);
    color: var(--warn-text);
  }
  .metric-pill {
    font-size: 11px;
    font-variant-numeric: tabular-nums;
    color: var(--text-muted);
  }
  .top-actions {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-wrap: wrap;
  }
  .tool-btn {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    background: var(--bg-elevated);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 5px 10px;
    font-size: 11.5px;
    cursor: pointer;
  }
  .tool-btn:hover {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }
  .alerts-stack {
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .banner {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    padding: 8px 12px;
    border-radius: var(--radius-card);
    font-size: 12px;
    border: 1px solid var(--border-subtle);
  }
  .banner-msg {
    display: inline-flex;
    align-items: center;
    gap: 8px;
  }
  .banner button {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    background: var(--bg-panel);
    color: var(--text-primary);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-control);
    padding: 4px 10px;
    font-size: 11.5px;
    font-weight: 600;
    cursor: pointer;
    flex-shrink: 0;
  }
  .banner-btns {
    display: flex;
    gap: 6px;
  }
  .banner.info {
    background: var(--accent-soft);
    border-color: var(--accent-border);
    color: var(--accent-text);
  }
  .banner.warn {
    background: var(--warn-soft);
    border-color: var(--warn-border);
    color: var(--warn-text);
  }
  .banner.error {
    background: var(--danger-soft);
    border-color: var(--danger-border);
    color: var(--danger-text);
  }
  .workspace-grid {
    display: grid;
    grid-template-columns: minmax(0, 1.9fr) minmax(300px, 1fr);
    gap: 12px;
    align-items: start;
  }
  .left-pane,
  .right-pane {
    display: flex;
    flex-direction: column;
    gap: 12px;
    min-width: 0;
  }
  .strips-row {
    display: flex;
    gap: 6px;
    overflow-x: auto;
    padding: 8px;
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
  }
  @media (max-width: 1140px) {
    .workspace-grid {
      grid-template-columns: minmax(0, 1fr) minmax(268px, 310px);
    }
  }
  @media (max-width: 920px) {
    .workspace-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .offline-card {
    background: var(--bg-panel);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-panel);
    padding: 24px;
    display: flex;
    flex-direction: column;
    gap: 10px;
    max-width: 540px;
    margin: 48px auto;
  }
  .state-head {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .state-head :global(.state-ico) {
    color: var(--accent-primary);
  }
  .state-head :global(.state-ico.ok) {
    color: var(--ok);
  }
  .offline-card h2 {
    margin: 0;
    font-size: 17px;
  }
  .offline-card p {
    margin: 0;
    font-size: 13px;
    color: var(--text-secondary);
  }
  .offline-actions {
    display: flex;
    gap: 8px;
    flex-wrap: wrap;
    margin-top: 6px;
  }
  .offline-actions button,
  .diag-foot button,
  .diag-head button {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    color: var(--text-primary);
    border-radius: var(--radius-control);
    padding: 7px 12px;
    font-size: 12px;
    cursor: pointer;
  }
  button.primary {
    background: var(--accent-primary);
    border-color: var(--accent-primary);
    color: var(--accent-ink);
    font-weight: 600;
  }
  button.primary:hover {
    background: var(--accent-primary-hover);
  }
  .diag-backdrop {
    position: fixed;
    inset: 0;
    background: var(--bg-backdrop);
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 16px;
    z-index: 50;
  }
  .diag-modal {
    width: 100%;
    max-width: 680px;
    background: var(--bg-panel);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-panel);
    box-shadow: var(--shadow-modal);
    padding: 16px;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .diag-head {
    display: flex;
    justify-content: space-between;
    align-items: center;
  }
  .diag-head h2 {
    margin: 0;
    font-size: 15px;
  }
  .diag-pre {
    margin: 0;
    min-height: 220px;
    max-height: 360px;
    overflow: auto;
    padding: 12px;
    border-radius: var(--radius-card);
    background: var(--bg-input);
    border: 1px solid var(--border-subtle);
    font-size: 11px;
    line-height: 1.45;
    color: var(--text-primary);
  }
  .diag-foot {
    display: flex;
    justify-content: flex-end;
    gap: 8px;
    flex-wrap: wrap;
  }
  .diag-note {
    margin: 0;
    font-size: 11.5px;
    color: var(--ok-text);
    word-break: break-all;
  }
  .feedback-toast {
    position: fixed;
    bottom: 18px;
    right: 18px;
    z-index: 90;
    padding: 10px 14px;
    border-radius: var(--radius-card);
    background: var(--bg-panel);
    border: 1px solid var(--danger-border);
    color: var(--danger-text);
    font-size: 12.5px;
    box-shadow: var(--shadow-modal);
  }
  .back-normal-btn {
    border-color: var(--border-subtle);
    color: var(--danger-text);
    background: var(--bg-elevated);
  }
  .back-normal-btn:hover {
    background: var(--danger-soft);
    border-color: var(--danger-border);
  }
  .keep-running-chk {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 12px;
    color: var(--text-secondary);
    cursor: pointer;
    padding: 0 4px;
  }
  .keep-running-chk input {
    accent-color: var(--accent-primary);
  }
</style>
