<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import AppRouting from './components/AppRouting.svelte';
  import ChannelStrip from './components/ChannelStrip.svelte';
  import HotkeysPanel from './components/HotkeysPanel.svelte';
  import Matrix from './components/Matrix.svelte';
  import MicAppsHub from './components/MicAppsHub.svelte';
  import MicChain from './components/MicChain.svelte';
  import OutputBuses from './components/OutputBuses.svelte';
  import OutputsHub from './components/OutputsHub.svelte';
  import PresetsBar from './components/PresetsBar.svelte';
  import SetupWizard from './components/SetupWizard.svelte';
  import {
    InteractiveBg,
    SegmentedTabs,
    SplashLoader,
    Switch,
    type SegmentedTabItem,
  } from './components/ui';
  import { Icon } from './lib/icons';
  import { createMockDaemonTransport } from './lib/mockDaemon';
  import {
    BUS_NAMES,
    SOURCE_NAMES,
    createDefaultMeters,
    tauriTransport,
    type AppAssignment,
    type AppToMicEntry,
    type AudioDevice,
    type BanixIpcTransport,
    type BusState,
    type CableCheckStatus,
    type EngineState,
    type HotkeyBinding,
    type HotkeyTriggeredEvent,
    type LiveSession,
    type MetersSnapshot,
    type MicChainState,
    type MicStatusKind,
    type RouteEntry,
    type SourceBindingTelemetry,
    type SourceState,
  } from './lib/ipc';

  type ActiveTab = 'outputs' | 'mic' | 'nerds';
  type ToastTone = 'info' | 'success' | 'error';

  export let transport: BanixIpcTransport = tauriTransport;
  export let skipWizardOnMount = false;
  export let initialTab: ActiveTab | undefined = undefined;
  export let initialMode: 'simple' | 'nerds' | undefined = undefined;

  let activeTab: ActiveTab =
    initialTab ?? (initialMode === 'nerds' ? 'nerds' : 'outputs');

  let connected = false;
  let engineState: 'connecting' | 'online' | 'offline' = 'connecting';
  let initialBootSettled = false;
  let startingEngine = false;
  let standby = false;
  let keepRunning = false;
  let micAccessDenied = false;
  let micStatus: MicStatusKind = 'ok';
  let micStatusDetail = '';
  let virtualCableDetected = false;
  let autoDuckEnabled = true;
  let autoDuckDb = -10;
  let musicBalance = 0.5;
  let physicalMaster = { gain_db: 0, muted: false };
  let sourceDevices: string[] = [];
  let appToMic: AppToMicEntry[] = [];
  let hotkeys: HotkeyBinding[] = [];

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
  let toastTone: ToastTone = 'info';
  let toastTimer: ReturnType<typeof setTimeout> | null = null;
  let pendingKeys: Record<string, boolean> = {};
  let errorKeys: Record<string, boolean> = {};
  let lastStateGen = 0;
  let micRecheckTimer: ReturnType<typeof setInterval> | null = null;
  let mockPollTimer: ReturnType<typeof setInterval> | null = null;
  let theme: 'dark' | 'light' = 'dark';
  let isFullscreen = false;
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
  let unlistenHotkey: (() => void) | null = null;
  let focusHandler: (() => void) | null = null;
  let keydownHandler: ((e: KeyboardEvent) => void) | null = null;
  let refreshTimer: ReturnType<typeof setInterval> | null = null;
  let refreshing = false;

  function isValidTab(value: string | null): value is ActiveTab {
    return value === 'outputs' || value === 'mic' || value === 'nerds';
  }

  function defaultBusName(index: number): string {
    if (index === 0) return 'A1 Headphones';
    if (index === 1) return 'A2 Speakers';
    if (index === 2) return 'B1 Virtual Mic';
    if (index === 3) return 'B2 Stream';
    return BUS_NAMES[index] ?? `A${index - 1} Output`;
  }

  function defaultSourceName(index: number): string {
    if (index < SOURCE_NAMES.length) return SOURCE_NAMES[index];
    if (index >= 8) return `App ${index - 3}`;
    return `Ch ${index}`;
  }

  function deviceLabelById(deviceId: string): string {
    const dev = devices.find((d) => d.id === deviceId || d.name === deviceId);
    return dev?.name || deviceId || 'Output device';
  }

  $: if (engineState !== 'connecting' && !initialBootSettled) {
    initialBootSettled = true;
  }

  $: showBootSplash = !skipWizardOnMount && !initialBootSettled && engineState === 'connecting';

  $: liveAudioEnergy = (() => {
    if (!connected || standby) return 0;
    let peak = meters.mic_raw_level ?? meters.source_peak[0] ?? 0;
    for (let i = 0; i < meters.bus_peak.length; i++) {
      if (meters.bus_peak[i] > peak) peak = meters.bus_peak[i];
    }
    for (let i = 0; i < meters.source_peak.length; i++) {
      if (meters.source_peak[i] > peak) peak = meters.source_peak[i];
    }
    return Math.min(1, Math.max(0, peak));
  })();

  $: renderDevices = devices.filter((d) => d.flow === 'render');
  $: captureDevices = devices.filter((d) => d.flow === 'capture');
  $: lostSourceDevices = sourceTelemetry.filter((s) => s.device_lost);
  $: lostBusDevices = buses.filter(
    (b) =>
      b.active &&
      b.device_id &&
      b.device_id !== 'none' &&
      renderDevices.length > 0 &&
      !renderDevices.some((d) => d.id === b.device_id || d.name === b.device_id),
  );
  $: hasUnplugged = lostSourceDevices.length > 0 || lostBusDevices.length > 0;

  $: activePhysicalCount = buses.filter(
    (b) =>
      b.index !== 2 &&
      b.index !== 3 &&
      b.is_physical !== false &&
      b.active &&
      Boolean(b.device_id) &&
      b.device_id !== 'none',
  ).length;

  $: liveAppToMicCount = (() => {
    const livePids = new Set<number>();
    for (const entry of appToMic) {
      if (entry.pid > 0 && entry.to_mic) livePids.add(entry.pid);
    }
    if (livePids.size > 0) return livePids.size;
    for (const s of sessions) {
      if (
        s.pid > 0 &&
        s.channel >= 4 &&
        routes.some((r) => r.src === s.channel && r.bus === 2 && r.enabled)
      ) {
        livePids.add(s.pid);
      }
    }
    return livePids.size;
  })();

  $: effectiveCableCheck = {
    ...cableCheck,
    has_cable_input: cableCheck.has_cable_input || virtualCableDetected,
    has_cable_output: cableCheck.has_cable_output || virtualCableDetected,
  };

  $: cableOutputName =
    effectiveCableCheck.cable_output_name || 'CABLE Output (VB-Audio Virtual Cable)';

  $: engineStateObj = {
    active_preset: activePreset,
    standby,
    state_gen: lastStateGen,
    auto_duck_enabled: autoDuckEnabled,
    auto_duck_db: autoDuckDb,
    music_balance: musicBalance,
    physical_master: physicalMaster,
    source_devices: sourceDevices,
    app_to_mic: appToMic,
    sources,
    buses,
    routes,
    mic_chain: micChain,
    mic_privacy_denied: micAccessDenied,
    mic_status: micStatus,
    mic_status_detail: micStatusDetail,
    cable_check: effectiveCableCheck,
    source_bindings: sourceTelemetry,
  } as EngineState;

  // Core strips 0..5 + any dynamic strip 6..11 that has an assigned app or active route
  $: visibleSources = sources.filter((s) => {
    if (s.index <= 5) return true;
    const hasApp =
      apps.some((a) => a.channel === s.index) ||
      appToMic.some((a) => a.slot === s.index && a.pid > 0);
    const hasRoute = routes.some((r) => r.src === s.index && r.enabled);
    return hasApp || hasRoute;
  });

  $: navTabs = [
    {
      id: 'outputs',
      label: 'Outputs',
      icon: 'speaker',
      badge: activePhysicalCount > 0 ? activePhysicalCount : null,
      badgeTone: 'indigo',
      testId: 'tab-outputs',
    },
    {
      id: 'mic',
      label: 'Mic & Apps',
      icon: 'mic',
      badge: liveAppToMicCount > 0 ? `${liveAppToMicCount} live` : null,
      badgeTone: 'emerald',
      testId: 'tab-mic',
    },
    {
      id: 'nerds',
      label: 'For Nerds',
      icon: 'sliders',
      testId: 'tab-nerds',
    },
  ] as SegmentedTabItem[];

  function showToast(msg: string, tone: ToastTone = 'info') {
    toastMessage = msg;
    toastTone = tone;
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
    if (code === 'no_free_output_slot' || code === 'no_free_physical_bus') {
      return 'All 14 physical output slots are in use.';
    }
    if (code === 'all app-to-mic slots in use') {
      return 'All app-to-mic slots are in use. Stop an app first.';
    }
    return `Action rejected (${code}).`;
  }

  function setActiveTab(next: ActiveTab) {
    activeTab = next;
    if (wizardOpen) wizardOpen = false;
    if (typeof localStorage !== 'undefined') {
      try {
        localStorage.setItem('banix.activeTab', next);
      } catch {
        // Ignore restricted storage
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
      showToast(humanErrorReason(resp.error), 'error');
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
      showToast(humanErrorReason(resp.error), 'error');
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

  async function toggleFullscreen() {
    if (!transport.toggleFullscreen) return;
    try {
      const next = await transport.toggleFullscreen();
      isFullscreen = Boolean(next);
    } catch {
      // Ignore fullscreen toggle errors in non-desktop environments
    }
  }

  async function copyCableName(name = cableOutputName) {
    try {
      if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(name);
      }
    } catch {
      // Clipboard may be unavailable in headless environments
    }
    showToast(`Copied "${name}" to clipboard`, 'success');
  }

  function onTopbarVirtualMicClick() {
    if (virtualCableDetected) {
      void copyCableName();
    } else {
      wizardOpen = true;
    }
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

  async function refreshDevicesAndSessions(force = false) {
    if (!connected && !force) return;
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

  async function refreshHotkeys() {
    if (!transport.listHotkeys) return;
    try {
      const list = await transport.listHotkeys();
      if (Array.isArray(list)) {
        hotkeys = list;
      }
    } catch {
      // Ignore if backend hotkey list unavailable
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
      if (typeof d.auto_duck_db === 'number') autoDuckDb = d.auto_duck_db;
      if (typeof d.music_balance === 'number') musicBalance = d.music_balance;
      if (d.physical_master && typeof d.physical_master === 'object') {
        const pm = d.physical_master as { gain_db?: number; muted?: boolean };
        physicalMaster = {
          gain_db: typeof pm.gain_db === 'number' ? pm.gain_db : physicalMaster.gain_db,
          muted: typeof pm.muted === 'boolean' ? pm.muted : physicalMaster.muted,
        };
      }
      if (Array.isArray(d.source_devices)) {
        sourceDevices = d.source_devices as string[];
      }
      if (Array.isArray(d.app_to_mic)) {
        appToMic = d.app_to_mic as AppToMicEntry[];
      } else {
        appToMic = [];
      }
      if (d.cable_check && typeof d.cable_check === 'object') {
        cableCheck = { ...cableCheck, ...(d.cable_check as Partial<CableCheckStatus>) };
      }
      if (typeof d.driver_mode === 'string') {
        virtualCableDetected =
          d.driver_mode === 'banix_driver' || d.driver_mode === 'compatible_cable';
      } else if (cableCheck.has_cable_input && cableCheck.has_cable_output) {
        virtualCableDetected = true;
      }
      if (Array.isArray(d.source_bindings)) {
        sourceTelemetry = d.source_bindings as SourceBindingTelemetry[];
        const micBinding = sourceTelemetry.find((b) => b.index === 0);
        if (micBinding && typeof micBinding.device_id === 'string') {
          selectedMicDeviceId = micBinding.device_id;
        }
      }
      if (Array.isArray(d.sources)) {
        const assignedBySlot = new Map<number, AppToMicEntry>();
        for (const a of appToMic) assignedBySlot.set(a.slot, a);
        sources = (d.sources as SourceState[]).map((s) => {
          const idx = s.index;
          const assigned = idx >= 6 ? assignedBySlot.get(idx) : undefined;
          return {
            ...s,
            name:
              (assigned?.display_name || assigned?.exe) ||
              (s.name && s.name.trim()) ||
              defaultSourceName(idx),
          };
        });
      }
      if (Array.isArray(d.buses)) {
        buses = (d.buses as BusState[]).map((b) => {
          const idx = b.index;
          const isPhysical = b.is_physical !== undefined ? b.is_physical : idx !== 2 && idx !== 3;
          return {
            ...b,
            name: (b.name && b.name.trim()) || defaultBusName(idx),
            is_physical: isPhysical,
            linked_to_master: b.linked_to_master !== undefined ? b.linked_to_master : isPhysical,
          };
        });
      }
      if (Array.isArray(d.routes)) {
        routes = d.routes as RouteEntry[];
      }
      if (d.mic_chain && typeof d.mic_chain === 'object') {
        micChain = { ...micChain, ...(d.mic_chain as Partial<MicChainState>) };
      }

      const [presetResp] = await Promise.all([
        transport.sendCommand('ListPresets'),
        refreshDevicesAndSessions(true),
      ]);
      if (presetResp.ok && presetResp.data && typeof presetResp.data === 'object') {
        presets = (presetResp.data as { presets?: string[] }).presets ?? [];
      }
      connected = true;
      engineState = 'online';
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
    try {
      if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(payload);
      }
    } catch {
      // Ignore clipboard failure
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
      const tabParam = sp.get('tab');
      const modeParam = sp.get('mode');
      if (!initialTab && !initialMode) {
        if (isValidTab(tabParam)) {
          activeTab = tabParam;
        } else if (modeParam === 'nerds') {
          activeTab = 'nerds';
        } else if (modeParam === 'simple') {
          activeTab = 'outputs';
        }
      }
    }

    if (!initialTab && !initialMode && typeof localStorage !== 'undefined') {
      try {
        const sp =
          typeof window !== 'undefined' ? new URLSearchParams(window.location.search) : null;
        if (!sp?.get('tab') && !sp?.get('mode')) {
          const savedTab = localStorage.getItem('banix.activeTab');
          if (isValidTab(savedTab)) activeTab = savedTab;
        }
      } catch {
        // Ignore
      }
    }

    if (transport.getKeepRunning) {
      keepRunning = await transport.getKeepRunning();
    }

    if (transport.isFullscreen) {
      try {
        isFullscreen = Boolean(await transport.isFullscreen());
      } catch {
        isFullscreen = false;
      }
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

    await refreshHotkeys();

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
        } else if (
          localStorage.getItem('banix.wizardDone') !== '1' &&
          sp?.get('skipWizard') !== '1'
        ) {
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
        } else if (
          !wasConnected ||
          (ev.payload.state_gen && ev.payload.state_gen !== lastStateGen)
        ) {
          void refreshState();
        }
      });
      unlistenReady = await listen<Record<string, unknown>>('banix://engine-ready', () => {
        void refreshState();
      });
      unlistenHotkey = await listen<HotkeyTriggeredEvent>('banix://hotkey-triggered', (ev) => {
        void refreshState();
        const actionText = (ev.payload?.action || 'action').replace(/_/g, ' ');
        const comboText = ev.payload?.combo ? ` (${ev.payload.combo})` : '';
        showToast(`Hotkey: ${actionText}${comboText}`, 'info');
      });
    }

    focusHandler = () => {
      if (connected && micStatus !== 'ok') {
        void transport.sendCommand('RecheckMic').then(() => refreshState());
      }
    };
    keydownHandler = (e: KeyboardEvent) => {
      if (e.key === 'F11') {
        e.preventDefault();
        void toggleFullscreen();
      }
    };
    if (typeof window !== 'undefined') {
      window.addEventListener('focus', focusHandler);
      window.addEventListener('keydown', keydownHandler);
    }

    micRecheckTimer = setInterval(() => {
      if (wizardOpen && connected && micStatus !== 'ok') {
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
    if (unlistenHotkey) unlistenHotkey();
    if (focusHandler && typeof window !== 'undefined') {
      window.removeEventListener('focus', focusHandler);
    }
    if (keydownHandler && typeof window !== 'undefined') {
      window.removeEventListener('keydown', keydownHandler);
    }
    if (refreshTimer) clearInterval(refreshTimer);
    if (micRecheckTimer) clearInterval(micRecheckTimer);
    if (mockPollTimer) clearInterval(mockPollTimer);
    if (toastTimer) clearTimeout(toastTimer);
  });

  // =========================================================================
  // Tab 1: OutputsHub & Multi-Device Simultaneous Audio Handlers
  // =========================================================================

  async function onAddPhysicalOutput(device_id: string, isDefault = false) {
    const resp = await transport.sendCommand('AddPhysicalOutput', {
      device_id,
      mirror_system: !isDefault,
      linked_to_master: true,
    });
    if (resp.ok === false) {
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
      await refreshState();
      return;
    }
    errorBanner = '';
    await refreshState();
    showToast(`Enabled ${deviceLabelById(device_id)}`, 'success');
  }

  async function onRemovePhysicalOutput(bus: number, device_id?: string) {
    const label = device_id ? deviceLabelById(device_id) : defaultBusName(bus);
    const payload: Record<string, unknown> = { bus };
    if (device_id) payload.device_id = device_id;
    const resp = await transport.sendCommand('RemovePhysicalOutput', payload);
    if (resp.ok === false) {
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
      await refreshState();
      return;
    }
    errorBanner = '';
    await refreshState();
    showToast(`Disabled ${label}`, 'info');
  }

  async function onBusGain(e: CustomEvent<{ bus: number; db: number }>) {
    const { bus, db } = e.detail;
    buses = buses.map((b) => (b.index === bus ? { ...b, gain_db: db } : b));
    const resp = await transport.sendCommand('SetBusGain', { bus, db });
    if (resp.ok === false) {
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
      void refreshState();
    }
  }

  async function onBusMuteToggle(e: CustomEvent<{ bus: number; muted: boolean }>) {
    const { bus, muted } = e.detail;
    const prev = buses.find((b) => b.index === bus)?.muted ?? !muted;
    buses = buses.map((b) => (b.index === bus ? { ...b, muted } : b));
    const resp = await transport.sendCommand('SetMute', { target: 'bus', index: bus, muted });
    if (resp.ok === false) {
      buses = buses.map((b) => (b.index === bus ? { ...b, muted: prev } : b));
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
    }
  }

  async function onBusDelayMs(bus: number, ms: number) {
    buses = buses.map((b) => (b.index === bus ? { ...b, delay_ms: ms } : b));
    const resp = await transport.sendCommand('SetBusDelay', { bus, ms });
    if (resp.ok === false) {
      errorBanner = `Delay update failed: ${String(resp.error ?? 'unknown')}`;
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  async function onBusLinkMaster(e: CustomEvent<{ bus: number; linked: boolean }>) {
    const { bus, linked } = e.detail;
    const prev = buses.find((b) => b.index === bus)?.linked_to_master ?? true;
    buses = buses.map((b) => (b.index === bus ? { ...b, linked_to_master: linked } : b));
    const resp = await transport.sendCommand('SetBusConfig', {
      bus,
      linked_to_master: linked,
    });
    if (resp.ok === false) {
      buses = buses.map((b) => (b.index === bus ? { ...b, linked_to_master: prev } : b));
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  async function onPhysicalMaster(e: CustomEvent<{ db?: number; muted?: boolean }>) {
    const prev = { ...physicalMaster };
    const payload: Record<string, unknown> = {};
    if (typeof e.detail.db === 'number') {
      payload.db = e.detail.db;
      physicalMaster = { ...physicalMaster, gain_db: e.detail.db };
    }
    if (typeof e.detail.muted === 'boolean') {
      payload.muted = e.detail.muted;
      physicalMaster = { ...physicalMaster, muted: e.detail.muted };
    }
    if (Object.keys(payload).length === 0) return;
    const resp = await transport.sendCommand('SetPhysicalMaster', payload);
    if (resp.ok === false) {
      physicalMaster = prev;
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  let osVolSeq = 0;

  async function onDeviceOsVolume(
    e: CustomEvent<{ device_id: string; volume?: number; muted?: boolean }>,
  ) {
    const seq = ++osVolSeq;
    const { device_id, volume, muted } = e.detail;
    const prevDevices = devices;
    devices = devices.map((d) => {
      if (d.id !== device_id) return d;
      const nextVol = typeof volume === 'number' ? Math.max(0, Math.min(1, volume)) : d.os_volume;
      const nextMuted = typeof muted === 'boolean' ? muted : d.os_muted;
      return {
        ...d,
        ...(typeof nextVol === 'number' ? { os_volume: nextVol } : {}),
        ...(typeof nextMuted === 'boolean' ? { os_muted: nextMuted } : {}),
      };
    });
    const payload: Record<string, unknown> = { device_id };
    if (typeof volume === 'number') payload.volume = Math.max(0, Math.min(1, volume));
    if (typeof muted === 'boolean') payload.muted = muted;
    const resp = await transport.sendCommand('SetDeviceOsVolume', payload);
    if (resp.ok === false) {
      if (seq === osVolSeq) devices = prevDevices;
      showToast(humanErrorReason(resp.error), 'error');
      return;
    }
    if (seq === osVolSeq) {
      await refreshDevicesAndSessions();
    }
  }

  // =========================================================================
  // Tab 2: MicAppsHub & One-Click App-to-Mic Handlers
  // =========================================================================

  async function onVoiceClarityToggle(e: CustomEvent<{ enabled: boolean }>) {
    const enabled = e.detail.enabled;
    const nextChain: MicChainState = {
      ...micChain,
      rnnoise_enabled: enabled,
      hpf_enabled: enabled,
      gate_enabled: enabled,
      comp_enabled: enabled,
      limiter_enabled: enabled,
    };
    await onMicChainUpdate(new CustomEvent('update', { detail: nextChain }));
  }

  async function onSendAppToMic(detail: {
    pid: number;
    enabled: boolean;
    exe?: string;
    displayName?: string;
    gainDb?: number;
  }) {
    const payload: Record<string, unknown> = {
      pid: detail.pid,
      enabled: detail.enabled,
    };
    if (detail.exe) payload.exe = detail.exe;
    if (detail.displayName) payload.display_name = detail.displayName;
    if (typeof detail.gainDb === 'number') payload.gain_db = detail.gainDb;

    const resp = await transport.sendCommand('SendAppToMic', payload);
    if (resp.ok === false) {
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
      return;
    }
    errorBanner = '';
    await refreshState();
    const label = detail.displayName || detail.exe || `PID ${detail.pid}`;
    showToast(
      detail.enabled
        ? `${label} is now live on your mic`
        : `Stopped streaming ${label} to mic`,
      detail.enabled ? 'success' : 'info',
    );
  }

  async function onStopAllAppToMic() {
    const resp = await transport.sendCommand('StopAllAppToMic');
    if (resp.ok === false) {
      const reason = humanErrorReason(resp.error);
      errorBanner = reason;
      showToast(reason, 'error');
      return;
    }
    errorBanner = '';
    await refreshState();
    showToast('Stopped all apps streaming to mic', 'info');
  }

  async function onAppMicGain(e: CustomEvent<{ slot: number; db: number }>) {
    const { slot, db } = e.detail;
    sources = sources.map((s) => (s.index === slot ? { ...s, gain_db: db } : s));
    appToMic = appToMic.map((a) => (a.slot === slot ? { ...a, gain_db: db } : a));
    const resp = await transport.sendCommand('SetChannelGain', { ch: slot, db });
    if (resp.ok === false) {
      showToast(humanErrorReason(resp.error), 'error');
      void refreshState();
    }
  }

  async function onDuckingChange(e: CustomEvent<{ enabled: boolean; depthDb: number }>) {
    const prevEnabled = autoDuckEnabled;
    const prevDb = autoDuckDb;
    autoDuckEnabled = e.detail.enabled;
    autoDuckDb = e.detail.depthDb;
    markPending('ducking', true);
    const resp = await transport.sendCommand('SetDucking', {
      enabled: e.detail.enabled,
      depth_db: e.detail.depthDb,
    });
    markPending('ducking', false);
    if (resp.ok === false) {
      autoDuckEnabled = prevEnabled;
      autoDuckDb = prevDb;
      flashErrorKey('ducking');
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  async function onMusicBalanceChange(balance: number) {
    const nextBal = Math.max(0, Math.min(1, balance));
    musicBalance = nextBal;
    const resp = await transport.sendCommand('SetMusicBalance', { balance: nextBal });
    if (resp.ok === false) {
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  // =========================================================================
  // Tab 3: For Nerds Pro Studio Console Handlers
  // =========================================================================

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
      showToast(reason, 'error');
    }
  }

  async function onSoloToggle(e: CustomEvent<{ index: number }>) {
    const idx = e.detail.index;
    if (soloedIndex === idx) {
      soloedIndex = null;
      await Promise.all(
        sources.map(async (s) => {
          const restore = preSoloMutes[s.index] ?? false;
          await transport.sendCommand('SetMute', {
            target: 'source',
            index: s.index,
            muted: restore,
          });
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
        await transport.sendCommand('SetMute', {
          target: 'source',
          index: s.index,
          muted: shouldMute,
        });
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
      showToast(reason, 'error');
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
      showToast(reason, 'error');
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
      const reason = humanErrorReason(resp.error);
      errorBanner = `Could not switch microphone: ${String(resp.error ?? 'unknown')}`;
      showToast(reason, 'error');
      return;
    }
    errorBanner = '';
    await refreshState();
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

  async function onLoadPreset(e: CustomEvent<{ name: string }>) {
    const resp = await transport.sendCommand('LoadPreset', { name: e.detail.name });
    if (resp.ok === false) {
      errorBanner = `Load preset failed: ${String(resp.error ?? 'unknown')}`;
      showToast(humanErrorReason(resp.error), 'error');
      return;
    }
    await refreshState();
    showToast(`Loaded preset "${e.detail.name}"`, 'success');
  }

  async function onSavePreset(e: CustomEvent<{ name: string }>) {
    const resp = await transport.sendCommand('SavePreset', { name: e.detail.name });
    if (resp.ok === false) {
      errorBanner = `Save preset failed: ${String(resp.error ?? 'unknown')}`;
      showToast(humanErrorReason(resp.error), 'error');
      return;
    }
    await refreshState();
    showToast(`Saved preset "${e.detail.name}"`, 'success');
  }

  async function onAssignApp(e: CustomEvent<{ pid: number; exe: string; channel: number }>) {
    const resp = await transport.sendCommand('AssignApp', {
      pid: e.detail.pid,
      channel: e.detail.channel,
      mode: 'process_loopback',
      exe: e.detail.exe,
      display_name: e.detail.exe,
    });
    if (resp.ok) {
      errorBanner = '';
      apps = [...apps.filter((a) => a.pid !== e.detail.pid), e.detail];
      sessions = sessions.map((s) =>
        s.pid === e.detail.pid ? { ...s, channel: e.detail.channel } : s,
      );
    } else {
      errorBanner = `App assignment failed: ${String(resp.error ?? 'unknown')}`;
      showToast(humanErrorReason(resp.error), 'error');
    }
  }

  async function onUnassignApp(e: CustomEvent<{ pid: number; channel: number }>) {
    const payload: Record<string, unknown> =
      e.detail.pid > 0 ? { pid: e.detail.pid } : { channel: e.detail.channel };
    const resp = await transport.sendCommand('UnassignApp', payload);
    if (resp.ok === false) {
      errorBanner = `Unassign failed: ${String(resp.error ?? 'unknown')}`;
      showToast(humanErrorReason(resp.error), 'error');
      return;
    }
    errorBanner = '';
    apps = apps.filter((a) => a.pid !== e.detail.pid);
    sessions = sessions.map((s) => (s.pid === e.detail.pid ? { ...s, channel: -1 } : s));
    await refreshState();
  }

  async function onRegisterHotkey(e: CustomEvent<HotkeyBinding>) {
    const binding = e.detail;
    try {
      if (transport.registerHotkey) {
        await transport.registerHotkey(binding);
      } else if (typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window) {
        const { invoke } = await import('@tauri-apps/api/core');
        await invoke('register_hotkey', { binding });
      }
      hotkeys = [...hotkeys.filter((h) => String(h.id) !== String(binding.id)), binding];
      await refreshHotkeys();
      showToast(`Hotkey bound: ${binding.combo}`, 'success');
    } catch (err) {
      showToast(`Could not register hotkey: ${String(err)}`, 'error');
    }
  }

  async function onUnregisterHotkey(e: CustomEvent<{ id: string }>) {
    const id = e.detail.id;
    try {
      if (transport.unregisterHotkey) {
        await transport.unregisterHotkey(id);
      } else if (typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window) {
        const { invoke } = await import('@tauri-apps/api/core');
        await invoke('unregister_hotkey', { id });
      }
      hotkeys = hotkeys.filter((h) => String(h.id) !== id);
      await refreshHotkeys();
      showToast('Hotkey removed', 'info');
    } catch (err) {
      showToast(`Could not remove hotkey: ${String(err)}`, 'error');
    }
  }

  function appsForChannel(chIdx: number, list: AppAssignment[]): string[] {
    return list.filter((a) => a.channel === chIdx).map((a) => a.exe);
  }

  async function playSetupTone(): Promise<boolean> {
    const resp = await transport.sendCommand('PlayTestTone');
    return resp.ok !== false;
  }

  async function runSetupMusicCheck(): Promise<Record<string, unknown>> {
    const resp = await transport.sendCommand('RunSetupMusicTest');
    const data = (
      resp.data && typeof resp.data === 'object' ? resp.data : {}
    ) as Record<string, unknown>;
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

<InteractiveBg {theme} audioEnergy={liveAudioEnergy} />
<SplashLoader visible={showBootSplash} statusText="Connecting to audio engine..." />

<main class="console">
  <header class="topbar">
    <div class="brand-group">
      <div class="logo-mark" aria-hidden="true">
        <img src="/banix-icon.png" alt="" class="logo-img" />
      </div>
      <h1>Banix</h1>

      <span
        class="status-pill"
        class:online={connected && !standby}
        class:standby={connected && standby}
        data-testid="engine-status"
      >
        <span class="status-dot" aria-hidden="true"></span>
        <span>
          {standby
            ? 'Standby'
            : connected
              ? 'banixd online'
              : engineState === 'connecting'
                ? 'Starting...'
                : 'Offline'}
        </span>
      </span>

      {#if connected && !standby}
        <button
          type="button"
          class="cable-pill"
          class:ready={virtualCableDetected}
          class:missing={!virtualCableDetected}
          data-testid="topbar-virtual-mic-badge"
          title={virtualCableDetected
            ? `Click to copy "${cableOutputName}"`
            : 'Click to open Setup Guide and configure VB-Cable'}
          on:click={onTopbarVirtualMicClick}
        >
          <Icon name={virtualCableDetected ? 'mic' : 'plug'} size={11} />
          <span>{virtualCableDetected ? 'Virtual mic ready' : 'Virtual mic missing'}</span>
        </button>
      {/if}
    </div>

    {#if connected && !standby}
      <nav class="nav-center" aria-label="Workspace sections">
        <SegmentedTabs
          tabs={navTabs}
          activeId={activeTab}
          on:select={(e) => {
            if (isValidTab(e.detail.id)) setActiveTab(e.detail.id);
          }}
        />
      </nav>
    {/if}

    <div class="top-actions">
      {#if connected && !standby}
        <button
          type="button"
          class="top-btn"
          data-testid="setup-guide-btn"
          on:click={() => (wizardOpen = true)}
        >
          <Icon name="plug" size={13} />
          <span>Setup</span>
        </button>

        <button
          type="button"
          class="top-btn back-normal-btn"
          class:is-pending={Boolean(pendingKeys['back-to-normal'])}
          data-testid="back-to-normal-btn"
          on:click={onBackToNormal}
        >
          <span>Back to normal</span>
        </button>
      {/if}

      <button
        type="button"
        class="top-btn icon-only"
        aria-label="Toggle theme"
        data-testid="theme-toggle-btn"
        title={theme === 'dark' ? 'Switch to light theme' : 'Switch to dark theme'}
        on:click={toggleTheme}
      >
        <Icon name={theme === 'dark' ? 'sun' : 'moon'} size={14} />
      </button>

      <button
        type="button"
        class="top-btn icon-only"
        aria-label={isFullscreen ? 'Exit fullscreen' : 'Enter fullscreen'}
        aria-pressed={isFullscreen}
        data-testid="fullscreen-toggle-btn"
        title={isFullscreen ? 'Exit fullscreen (F11)' : 'Fullscreen (F11)'}
        on:click={toggleFullscreen}
      >
        <Icon name={isFullscreen ? 'minimize' : 'maximize'} size={14} />
      </button>

      <button
        type="button"
        class="top-btn icon-only"
        aria-label="Diagnostics"
        data-testid="diagnostics-btn"
        title="Diagnostics & engine health"
        on:click={openDiagnostics}
      >
        <Icon name="activity" size={14} />
      </button>
    </div>
  </header>

  <div class="console-body">
  {#if !connected}
    <section class="state-card" data-testid="offline-panel">
      <div class="state-head">
        <span class="state-icon-well warn">
          <Icon name="alert-triangle" size={18} />
        </span>
        <div>
          <h2>
            {engineState === 'connecting'
              ? 'Connecting to Banix audio engine...'
              : 'Banix audio engine is not running'}
          </h2>
          <p>
            {engineState === 'connecting'
              ? 'Starting audio engine and opening your audio endpoints.'
              : 'Start the audio engine to route speakers, headphones, microphone, and apps.'}
          </p>
        </div>
      </div>
      {#if errorBanner}
        <p class="state-err">{errorBanner}</p>
      {/if}
      <div class="state-actions">
        <button
          type="button"
          class="action-btn primary"
          disabled={startingEngine}
          on:click={startEngineAndRefresh}
        >
          <Icon name="power" size={14} />
          <span>{startingEngine ? 'Starting audio engine...' : 'Start audio engine'}</span>
        </button>
        <button type="button" class="action-btn" on:click={() => refreshState()}>
          <Icon name="refresh" size={13} />
          <span>Retry</span>
        </button>
        <button type="button" class="action-btn" on:click={copyDiagnostics}>
          <Icon name={diagCopied ? 'check' : 'copy'} size={13} />
          <span>{diagCopied ? 'Copied diagnostics' : 'Copy diagnostics'}</span>
        </button>
      </div>
    </section>
  {:else if standby}
    <section class="state-card standby-card" data-testid="standby-card">
      <div class="state-head">
        <span class="state-icon-well ok">
          <Icon name="check-circle" size={18} />
        </span>
        <div>
          <h2>Banix is off. Windows audio is back to normal.</h2>
          <p>
            All Banix capture and virtual mic streams are stopped and your Windows default playback
            and recording devices are restored.
          </p>
        </div>
      </div>
      <div class="state-actions">
        <button
          type="button"
          class="action-btn primary"
          disabled={Boolean(pendingKeys['turn-banix-on'])}
          data-testid="turn-banix-on-btn"
          on:click={onTurnBanixOn}
        >
          <Icon name="power" size={14} />
          <span>Turn Banix on</span>
        </button>
        <button
          type="button"
          class="action-btn danger-ghost"
          data-testid="quit-banix-btn"
          on:click={onQuitBanix}
        >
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
      cableCheck={effectiveCableCheck}
      micPeak={meters.mic_raw_level ?? (meters.source_peak[0] ?? 0)}
      micBands={meters.mic_bands ?? []}
      onPlayTestTone={playSetupTone}
      onRunMusicTest={runSetupMusicCheck}
      onRecheckAll={recheckSetupAll}
      on:close={closeWizard}
      on:stepChange={onWizardStepChange}
      on:selectMic={onMicDeviceChange}
      on:selectHeadphones={(e) =>
        onBusDeviceChange(
          new CustomEvent('deviceChange', { detail: { bus: 0, deviceId: e.detail.deviceId } }),
        )}
      on:selectVirtualMic={(e) =>
        onBusDeviceChange(
          new CustomEvent('deviceChange', { detail: { bus: 2, deviceId: e.detail.deviceId } }),
        )}
      on:openPrivacy={() => transport.openMicPrivacySettings()}
      on:openSoundSettings={() => transport.openSoundSettings?.()}
      on:openVbCableUrl={() => transport.openExternalUrl?.('https://vb-audio.com/Cable/')}
      on:fixHearMyselfOff={() =>
        onRouteToggle(
          new CustomEvent('routeToggle', {
            detail: { src: 0, bus: 0, enabled: false, gainDb: 0 },
          }),
        )}
      on:fixUnmuteMic={() =>
        onMuteToggle(new CustomEvent('muteToggle', { detail: { index: 0, muted: false } }))}
      on:fixMusicBalanced={() => {
        void onGainChange(
          new CustomEvent('gainChange', { detail: { index: 4, db: pctToDb(75) } }),
        );
        void onMusicBalanceChange(0.5);
      }}
      on:backToNormal={() => {
        wizardOpen = false;
        void onBackToNormal();
      }}
    />
  {:else}
    {#if activeTab !== 'nerds' && (hasUnplugged || errorBanner)}
      <section class="alerts-stack" aria-label="Status alerts">
        {#if hasUnplugged}
          <div class="banner warn" role="alert" data-testid="unplugged-banner">
            <span class="banner-msg">
              <Icon name="plug" size={14} />
              <span>An assigned audio device was disconnected. Reconnect it or choose another output.</span>
            </span>
            <button type="button" on:click={() => refreshState()}>Refresh devices</button>
          </div>
        {/if}

        {#if errorBanner}
          <div class="banner error" role="alert">
            <span class="banner-msg">
              <Icon name="alert-triangle" size={14} />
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

    {#if activeTab === 'outputs'}
      <OutputsHub
        state={engineStateObj}
        {devices}
        {meters}
        cableStatus={effectiveCableCheck}
        on:addOutput={(e) => onAddPhysicalOutput(e.detail.device_id, e.detail.isDefault)}
        on:removeOutput={(e) => onRemovePhysicalOutput(e.detail.bus, e.detail.device_id)}
        on:busGain={onBusGain}
        on:busMute={onBusMuteToggle}
        on:busDelay={(e) => onBusDelayMs(e.detail.bus, e.detail.delayMs)}
        on:busLinkMaster={onBusLinkMaster}
        on:physicalMaster={onPhysicalMaster}
        on:deviceOsVolume={onDeviceOsVolume}
        on:copyCable={(e) => copyCableName(e.detail.name)}
        on:openSetup={() => (wizardOpen = true)}
      />
    {:else if activeTab === 'mic'}
      <MicAppsHub
        state={engineStateObj}
        {devices}
        {sessions}
        {meters}
        cableStatus={effectiveCableCheck}
        {micAccessDenied}
        on:micDevice={onMicDeviceChange}
        on:micMute={(e) =>
          onMuteToggle(
            new CustomEvent('muteToggle', { detail: { index: 0, muted: e.detail.muted } }),
          )}
        on:voiceClarity={onVoiceClarityToggle}
        on:hearMyself={(e) =>
          onRouteToggle(
            new CustomEvent('routeToggle', {
              detail: { src: 0, bus: 0, enabled: e.detail.enabled, gainDb: 0 },
            }),
          )}
        on:sendAppToMic={(e) => onSendAppToMic(e.detail)}
        on:stopAllAppToMic={onStopAllAppToMic}
        on:appMicGain={onAppMicGain}
        on:ducking={onDuckingChange}
        on:musicBalance={(e) => onMusicBalanceChange(e.detail.balance)}
        on:refreshSessions={() => refreshDevicesAndSessions()}
        on:openMicPrivacy={() => transport.openMicPrivacySettings()}
        on:copyCable={(e) => copyCableName(e.detail.name)}
        on:openSetup={() => (wizardOpen = true)}
      />
    {:else}
      <!-- Tab 3: For Nerds Pro Studio Console -->
      <section class="nerds-console" data-testid="nerds-console">
        <div class="studio-toolbar">
          <PresetsBar {presets} {activePreset} on:load={onLoadPreset} on:save={onSavePreset} />

          <div class="toolbar-right">
            <div
              class="tray-switch"
              title="Keep Banix audio routing running in the tray when you close this window"
            >
              <Icon name="tray" size={13} class="tray-ico" />
              <Switch
                checked={keepRunning}
                size="sm"
                accent="indigo"
                label="Keep Banix running in tray"
                ariaLabel="Keep Banix running in tray"
                on:change={(e) => onToggleKeepRunning(e.detail.checked)}
              />
            </div>

            <span class="xrun-pill mono" data-testid="xruns-pill">
              <span class="xrun-dot" class:warn={meters.xruns > 0} aria-hidden="true"></span>
              <span>xruns: {meters.xruns}</span>
            </span>
          </div>
        </div>

        {#if micAccessDenied || !virtualCableDetected || hasUnplugged || errorBanner}
          <section class="alerts-stack" aria-label="Status alerts">
            {#if micAccessDenied}
              <div class="banner warn" role="alert">
                <span class="banner-msg">
                  <Icon name="alert-triangle" size={14} />
                  <span>
                    Microphone access is blocked in Windows Privacy settings. Enable desktop app
                    access to clean and route your mic.
                  </span>
                </span>
                <button
                  type="button"
                  data-testid="mic-fix-btn"
                  on:click={() => transport.openMicPrivacySettings()}
                >
                  Open microphone privacy
                </button>
              </div>
            {/if}

            {#if hasUnplugged}
              <div class="banner warn" role="alert" data-testid="unplugged-banner">
                <span class="banner-msg">
                  <Icon name="plug" size={14} />
                  <span>
                    An assigned audio device was disconnected. Pick a replacement in Outputs or Mic
                    clarity.
                  </span>
                </span>
                <button type="button" on:click={() => refreshState()}>Refresh devices</button>
              </div>
            {/if}

            {#if !virtualCableDetected}
              <div class="banner info" data-testid="vbcable-guidance">
                <span class="banner-msg">
                  <Icon name="plug" size={14} />
                  <span>
                    No Banix or VB-Cable virtual endpoint detected (no-driver edition). Install
                    VB-Cable to send B1 virtual mic into Discord or OBS.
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
                  <Icon name="alert-triangle" size={14} />
                  <span>{errorBanner}</span>
                </span>
                <div class="banner-btns">
                  <button type="button" on:click={copyDiagnostics}>
                    {diagCopied ? 'Copied' : 'Copy diagnostics'}
                  </button>
                  <button
                    type="button"
                    on:click={() => (errorBanner = '')}
                    aria-label="Dismiss alert"
                  >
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
              {#each visibleSources as src (src.index)}
                <ChannelStrip
                  index={src.index}
                  name={src.name}
                  gainDb={src.gain_db}
                  muted={src.muted}
                  soloed={soloedIndex === src.index}
                  peak={meters.source_peak[src.index] ?? 0}
                  rms={meters.source_rms[src.index] ?? 0}
                  {routes}
                  activeBuses={buses}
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
              gateGain={meters.mic_gate_gain ?? 1}
              grDb={meters.mic_gr_db ?? 0}
              {captureDevices}
              {selectedMicDeviceId}
              on:update={onMicChainUpdate}
              on:micDeviceChange={onMicDeviceChange}
            />

            <Matrix
              {routes}
              sources={visibleSources}
              sourceCount={visibleSources.length}
              activeBuses={buses}
              on:routeToggle={onRouteToggle}
            />
          </div>

          <aside class="right-pane">
            <OutputBuses
              {buses}
              {renderDevices}
              busPeaks={meters.bus_peak}
              busRms={meters.bus_rms}
              busClipMask={meters.bus_clip_mask ?? 0}
              on:addOutput={(e) => onAddPhysicalOutput(e.detail.device_id, false)}
              on:removeOutput={(e) => onRemovePhysicalOutput(e.detail.bus)}
              on:busGain={onBusGain}
              on:delayChange={(e) => onBusDelayMs(e.detail.bus, e.detail.ms)}
              on:busLinkMaster={onBusLinkMaster}
              on:deviceChange={onBusDeviceChange}
              on:busMuteToggle={onBusMuteToggle}
            />

            <AppRouting
              {apps}
              {sessions}
              {sources}
              {appToMic}
              {routes}
              on:assign={onAssignApp}
              on:unassign={onUnassignApp}
              on:sendToMic={(e) => onSendAppToMic(e.detail)}
            />

            <HotkeysPanel
              {hotkeys}
              on:register={onRegisterHotkey}
              on:unregister={onUnregisterHotkey}
            />
          </aside>
        </div>
      </section>
    {/if}
  {/if}
  </div>

  {#if diagOpen}
    <div class="diag-backdrop" role="dialog" aria-modal="true" aria-label="Banix Diagnostics">
      <div class="diag-modal">
        <header class="diag-head">
          <div class="diag-title">
            <Icon name="activity" size={16} class="diag-ico" />
            <h2>Diagnostics &amp; engine health</h2>
          </div>
          <button
            type="button"
            class="action-btn"
            on:click={() => (diagOpen = false)}
            aria-label="Close diagnostics"
          >
            <Icon name="close" size={13} />
            <span>Close</span>
          </button>
        </header>
        <pre class="diag-pre mono">{diagText}</pre>
        {#if reportStatus || updateStatus}
          <p class="diag-note" data-testid="diag-status-note">{reportStatus || updateStatus}</p>
        {/if}
        <footer class="diag-foot">
          <button type="button" class="action-btn" on:click={onCheckUpdates}>
            Check for updates
          </button>
          <button
            type="button"
            class="action-btn"
            on:click={() => transport.openLogsFolder?.()}
          >
            Open logs folder
          </button>
          <button type="button" class="action-btn" on:click={onExportProblemReport}>
            Report a problem (.zip)
          </button>
          <button type="button" class="action-btn primary" on:click={copyDiagnostics}>
            <Icon name={diagCopied ? 'check' : 'copy'} size={13} />
            <span>{diagCopied ? 'Copied to clipboard' : 'Copy diagnostics'}</span>
          </button>
        </footer>
      </div>
    </div>
  {/if}

  {#if toastMessage}
    <div
      class={`feedback-toast tone-${toastTone}`}
      role="status"
      aria-live="polite"
      data-testid="feedback-toast"
    >
      <Icon
        name={toastTone === 'error' ? 'alert-triangle' : toastTone === 'success' ? 'check-circle' : 'activity'}
        size={14}
      />
      <span>{toastMessage}</span>
    </div>
  {/if}
</main>

<style>
  .console {
    position: relative;
    z-index: 1;
    width: 100%;
    height: 100vh;
    height: 100svh;
    display: flex;
    flex-direction: column;
    overflow-x: clip;
    overflow-y: hidden;
    background: transparent;
    min-width: 0;
  }

  .console-body {
    flex: 1 1 0%;
    min-height: 0;
    overflow-y: auto;
    overflow-x: clip;
    padding: 20px 24px 32px;
    display: flex;
    flex-direction: column;
    gap: 16px;
    width: 100%;
    min-width: 0;
  }

  /* =========================================================================
   * Topbar — Pinned Frosted Glass Studio Transport Bar (Hue-Locked 232deg)
   * ========================================================================= */
  .topbar {
    position: relative;
    isolation: isolate;
    flex-shrink: 0;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    padding: 9px 24px;
    background: hsla(232, 32%, 6%, 0.66);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border-bottom: 1px solid var(--border-subtle);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      inset 0 -1px 0 hsla(232, 50%, 96%, 0.04),
      0 10px 28px -14px hsla(232, 48%, 2%, 0.78);
    min-width: 0;
    width: 100%;
  }

  /* Eased multi-stop frosted glass hairline specular shimmer along topbar edge */
  .topbar::after {
    content: '';
    position: absolute;
    left: 4%;
    right: 4%;
    bottom: -1px;
    height: 1px;
    pointer-events: none;
    background: linear-gradient(
      90deg,
      transparent 0%,
      rgba(99, 102, 241, 0.14) 16%,
      rgba(99, 102, 241, 0.42) 36%,
      rgba(56, 189, 248, 0.46) 52%,
      rgba(16, 185, 129, 0.34) 70%,
      rgba(16, 185, 129, 0.10) 86%,
      transparent 100%
    );
    opacity: 0.72;
  }

  :global(:root[data-theme='light']) .topbar {
    background: hsla(232, 42%, 99%, 0.80);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      inset 0 -1px 0 hsla(232, 28%, 12%, 0.05),
      0 8px 24px -14px hsla(232, 42%, 14%, 0.14);
  }

  :global(:root[data-theme='light']) .topbar::after {
    opacity: 0.48;
  }

  .brand-group {
    display: flex;
    align-items: center;
    gap: 9px;
    min-width: 0;
    flex-shrink: 1;
  }

  .logo-mark {
    width: 30px;
    height: 30px;
    border-radius: 8px;
    display: grid;
    place-items: center;
    flex-shrink: 0;
    overflow: hidden;
    border: 1px solid rgba(147, 160, 255, 0.24);
    background: var(--bg-well);
    box-shadow:
      0 4px 14px -4px rgba(99, 102, 241, 0.45),
      inset 0 1px 0 rgba(255, 255, 255, 0.14);
  }

  .logo-img {
    width: 28px;
    height: 28px;
    display: block;
    object-fit: contain;
  }

  h1 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 16px;
    font-weight: 700;
    letter-spacing: -0.025em;
    color: var(--text-primary);
    flex-shrink: 0;
  }

  .status-pill {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 11px;
    font-weight: 600;
    padding: 3px 9px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
    white-space: nowrap;
    flex-shrink: 0;
  }

  .status-dot {
    width: 6px;
    height: 6px;
    border-radius: var(--radius-pill);
    background: var(--text-muted);
    flex-shrink: 0;
  }

  .status-pill.online {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: 0 2px 10px -4px rgba(16, 185, 129, 0.32);
  }

  .status-pill.online .status-dot {
    background: var(--accent-emerald);
  }

  .status-pill.standby {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .status-pill.standby .status-dot {
    background: var(--accent-amber);
  }

  .cable-pill {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 11px;
    font-weight: 600;
    padding: 3px 9px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    white-space: nowrap;
    cursor: pointer;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .cable-pill:active {
    transform: scale(0.97);
  }

  .cable-pill.ready {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: 0 2px 10px -4px rgba(16, 185, 129, 0.3);
  }

  .cable-pill.ready:hover {
    border-color: var(--accent-emerald);
    box-shadow: 0 4px 14px -4px rgba(16, 185, 129, 0.42);
  }

  .cable-pill.missing {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    box-shadow: 0 2px 10px -4px rgba(245, 158, 11, 0.28);
  }

  .cable-pill.missing:hover {
    border-color: var(--accent-amber);
    box-shadow: 0 4px 14px -4px rgba(245, 158, 11, 0.4);
  }

  .nav-center {
    display: flex;
    justify-content: center;
    min-width: 0;
    flex-shrink: 0;
  }

  .top-actions {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-shrink: 0;
  }

  .top-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 5px;
    height: 30px;
    padding: 0 10px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 11.5px;
    font-weight: 600;
    white-space: nowrap;
    cursor: pointer;
    box-shadow: inset 0 1px 0 var(--border-specular);
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .top-btn:hover {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }

  .top-btn:active {
    transform: scale(0.96);
  }

  .top-btn.icon-only {
    width: 30px;
    padding: 0;
    color: var(--text-secondary);
  }

  .top-btn.icon-only:hover {
    color: var(--text-primary);
  }

  .back-normal-btn {
    color: var(--text-secondary);
  }

  .back-normal-btn:hover {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .top-btn.is-pending {
    opacity: 0.65;
  }

  @media (max-width: 1080px) {
    .topbar {
      padding: 8px 16px;
      gap: 8px;
    }
    .console-body {
      padding: 14px 16px 24px;
    }
    .cable-pill {
      padding: 3px 8px;
      font-size: 11px;
    }
    .top-btn {
      padding: 0 8px;
      font-size: 11px;
    }
  }

  @media (max-width: 960px) {
    .topbar {
      flex-wrap: wrap;
    }
    .nav-center {
      order: 3;
      width: 100%;
    }
  }

  @media (min-width: 1680px) {
    .topbar {
      padding: 10px 32px;
    }
    .console-body {
      padding: 24px 32px 36px;
      gap: 20px;
    }
  }

  /* =========================================================================
   * For Nerds Secondary Studio Toolbar & Workspace Grid
   * ========================================================================= */
  .nerds-console {
    display: flex;
    flex-direction: column;
    gap: 12px;
    min-width: 0;
  }

  .studio-toolbar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    flex-wrap: wrap;
    padding: 8px 12px;
    background: var(--bg-card-glass);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-card);
  }

  .toolbar-right {
    display: flex;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
  }

  .tray-switch {
    display: inline-flex;
    align-items: center;
    gap: 7px;
    color: var(--text-secondary);
  }

  .tray-switch :global(.tray-ico) {
    color: var(--text-muted);
    flex-shrink: 0;
  }

  .xrun-pill {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 3px 9px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    font-size: 11px;
    font-weight: 600;
    color: var(--text-secondary);
    white-space: nowrap;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  .xrun-dot {
    width: 6px;
    height: 6px;
    border-radius: var(--radius-pill);
    background: var(--accent-emerald);
  }

  .xrun-dot.warn {
    background: var(--accent-amber);
  }

  .workspace-grid {
    display: grid;
    grid-template-columns: minmax(0, 1.85fr) minmax(340px, 1fr);
    gap: 16px;
    align-items: start;
    width: 100%;
  }

  @media (min-width: 1680px) {
    .workspace-grid {
      grid-template-columns: minmax(0, 2.05fr) minmax(420px, 1fr);
      gap: 20px;
    }
  }

  .left-pane,
  .right-pane {
    display: flex;
    flex-direction: column;
    gap: 14px;
    min-width: 0;
  }

  .strips-row {
    display: flex;
    gap: 8px;
    overflow-x: auto;
    padding: 12px;
    background: var(--bg-card-glass);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-card);
  }

  .strips-row > :global(*) {
    flex: 1 0 118px;
  }

  @media (max-width: 1140px) {
    .workspace-grid {
      grid-template-columns: minmax(0, 1fr) minmax(280px, 320px);
    }
  }

  @media (max-width: 920px) {
    .workspace-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }

  /* =========================================================================
   * Alerts & Banners
   * ========================================================================= */
  .alerts-stack {
    display: flex;
    flex-direction: column;
    gap: 7px;
  }

  .banner {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    padding: 9px 13px;
    border-radius: var(--radius-lg);
    font-size: 12px;
    border: 1px solid var(--border-subtle);
  }

  .banner-msg {
    display: inline-flex;
    align-items: center;
    gap: 8px;
    min-width: 0;
  }

  .banner button {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    background: var(--bg-card);
    color: var(--text-primary);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-sm);
    padding: 5px 10px;
    font-size: 11.5px;
    font-weight: 600;
    white-space: nowrap;
    cursor: pointer;
    flex-shrink: 0;
    transition: background-color var(--dur-fast) var(--ease-out);
  }

  .banner button:hover {
    background: var(--bg-hover);
  }

  .banner-btns {
    display: flex;
    gap: 6px;
    flex-shrink: 0;
  }

  .banner.info {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .banner.warn {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .banner.error {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  /* =========================================================================
   * Offline / Standby State Cards
   * ========================================================================= */
  .state-card {
    position: relative;
    isolation: isolate;
    background: var(--bg-card-glass);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-xl);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-elevated);
    padding: 24px;
    display: flex;
    flex-direction: column;
    gap: 16px;
    max-width: 560px;
    width: 100%;
    margin: 56px auto;
  }

  .state-head {
    display: flex;
    align-items: flex-start;
    gap: 14px;
  }

  .state-icon-well {
    width: 40px;
    height: 40px;
    border-radius: var(--radius-md);
    display: grid;
    place-items: center;
    flex-shrink: 0;
  }

  .state-icon-well.warn {
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .state-icon-well.ok {
    background: var(--accent-emerald-soft);
    border: 1px solid var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .state-card h2 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 17px;
    font-weight: 700;
    letter-spacing: -0.02em;
    color: var(--text-primary);
  }

  .state-card p {
    margin: 5px 0 0;
    font-size: 12.5px;
    color: var(--text-secondary);
    line-height: 1.5;
  }

  .state-err {
    padding: 8px 11px;
    border-radius: var(--radius-md);
    background: var(--accent-rose-soft);
    border: 1px solid var(--accent-rose-border);
    color: var(--accent-rose-ink);
    font-size: 12px;
  }

  .state-actions {
    display: flex;
    gap: 8px;
    flex-wrap: wrap;
  }

  .action-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    height: 34px;
    padding: 0 13px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    color: var(--text-primary);
    border-radius: var(--radius-sm);
    font-size: 12px;
    font-weight: 600;
    white-space: nowrap;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .action-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }

  .action-btn:active:not(:disabled) {
    transform: scale(0.97);
  }

  .action-btn:disabled {
    opacity: 0.55;
    cursor: not-allowed;
  }

  .action-btn.primary {
    background: var(--accent-indigo);
    border-color: var(--accent-indigo);
    color: var(--accent-indigo-contrast);
    box-shadow:
      inset 0 1px 0 hsla(232, 80%, 96%, 0.28),
      var(--shadow-glow-indigo);
  }

  .action-btn.primary:hover:not(:disabled) {
    background: var(--accent-indigo-hover);
    border-color: var(--accent-indigo-hover);
    box-shadow:
      inset 0 1px 0 hsla(232, 80%, 96%, 0.34),
      0 0 0 1px rgba(117, 120, 248, 0.36),
      0 12px 30px -8px rgba(99, 102, 241, 0.54);
  }

  .action-btn.danger-ghost:hover:not(:disabled) {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow: 0 4px 14px -6px rgba(244, 63, 94, 0.36);
  }

  /* =========================================================================
   * Diagnostics Modal
   * ========================================================================= */
  .diag-backdrop {
    position: fixed;
    inset: 0;
    background: var(--bg-backdrop);
    backdrop-filter: blur(6px);
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 16px;
    z-index: 60;
  }

  .diag-modal {
    position: relative;
    isolation: isolate;
    width: 100%;
    max-width: 700px;
    background: var(--bg-panel);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-xl);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-modal);
    padding: 18px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }

  .diag-head {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
  }

  .diag-title {
    display: flex;
    align-items: center;
    gap: 8px;
  }

  .diag-title :global(.diag-ico) {
    color: var(--accent-indigo-ink);
  }

  .diag-head h2 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 15.5px;
    font-weight: 700;
    letter-spacing: -0.015em;
  }

  .diag-pre {
    margin: 0;
    min-height: 220px;
    max-height: 360px;
    overflow: auto;
    padding: 12px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    font-size: 11px;
    line-height: 1.5;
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
    color: var(--accent-emerald-ink);
    word-break: break-all;
  }

  /* =========================================================================
   * Floating Toast Notification
   * ========================================================================= */
  .feedback-toast {
    position: fixed;
    isolation: isolate;
    bottom: 18px;
    right: 18px;
    z-index: 90;
    display: inline-flex;
    align-items: center;
    gap: 8px;
    padding: 10px 14px;
    border-radius: var(--radius-lg);
    background: var(--bg-panel);
    backdrop-filter: blur(18px) saturate(145%);
    -webkit-backdrop-filter: blur(18px) saturate(145%);
    border: 1px solid var(--border-strong);
    color: var(--text-primary);
    font-size: 12.5px;
    font-weight: 500;
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-modal);
  }

  .feedback-toast.tone-success {
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-glow-emerald),
      var(--shadow-modal);
  }

  .feedback-toast.tone-info {
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-glow-indigo),
      var(--shadow-modal);
  }

  .feedback-toast.tone-error {
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-glow-rose),
      var(--shadow-modal);
  }
</style>
