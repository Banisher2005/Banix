import { render, fireEvent, screen, within } from '@testing-library/svelte';
import { beforeEach, describe, it, expect, vi } from 'vitest';
import App from '../App.svelte';
import type {
  AppToMicEntry,
  AudioDevice,
  BanixIpcTransport,
  BusState,
  HotkeyBinding,
  LiveSession,
  RouteEntry,
} from '../lib/ipc';

interface MockTransportOptions {
  micPrivacyDenied?: boolean;
  cablePresent?: boolean;
  formatOk?: boolean;
  initialActivePhysical?: number; // 1 = A1 only
  initialAppToMic?: boolean;
  offline?: boolean;
  withOsVolumes?: boolean;
}

interface StatefulMockTransport extends BanixIpcTransport {
  calls: Array<{ cmd: string; args?: Record<string, unknown> }>;
  setRejectNextRoute: (val: boolean) => void;
  setCablePresent: (val: boolean) => void;
  setFormatOk: (val: boolean) => void;
  setOnline: (val: boolean) => void;
  hotkeys: HotkeyBinding[];
}

function makeStatefulTransport(opts: MockTransportOptions = {}): StatefulMockTransport {
  const calls: Array<{ cmd: string; args?: Record<string, unknown> }> = [];
  let micPrivacyDenied = opts.micPrivacyDenied ?? false;
  let cablePresent = opts.cablePresent ?? true;
  let formatOk = opts.formatOk ?? true;
  let online = !(opts.offline ?? false);
  let rejectNextRoute = false;
  let standby = false;
  let stateGen = 1;
  let autoDuckEnabled = true;
  let autoDuckDb = -10;
  let musicBalance = 0.5;
  const physicalMaster = { gain_db: 0, muted: false };
  const presets = ['default', 'gaming'];
  let activePreset = 'default';
  let micChain = {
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

  const renderDevices: AudioDevice[] = [
    {
      id: '{dev-bt-buds}',
      name: 'OnePlus Nord Buds 3 (Bluetooth)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: 48000,
      device_channels: 2,
      device_bits: 24,
      default_console: true,
      is_bluetooth: true,
      ...(opts.withOsVolumes ? { os_volume: 0.72, os_muted: false } : {}),
    },
    {
      id: '{dev-usb-headset}',
      name: 'HyperX Cloud III Wireless (USB)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: 48000,
      device_channels: 2,
      device_bits: 24,
      default_console: false,
      is_bluetooth: false,
      ...(opts.withOsVolumes ? { os_volume: 0.85, os_muted: true } : {}),
    },
    {
      id: '{dev-speakers}',
      name: 'Realtek Desk Speakers (3.5mm)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: 48000,
      device_channels: 2,
      device_bits: 24,
      default_console: false,
      is_bluetooth: false,
      ...(opts.withOsVolumes ? { os_volume: 0.02, os_muted: false } : {}),
    },
    {
      id: '{dev-hdmi}',
      name: 'LG UltraGear HDMI Audio',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: 48000,
      device_channels: 2,
      device_bits: 24,
      default_console: false,
      is_bluetooth: false,
    },
  ];

  const captureDevices: AudioDevice[] = [
    {
      id: '{dev-mic}',
      name: 'HyperX SoloCast (USB Mic)',
      flow: 'capture',
      sample_rate: 48000,
      channels: 2,
      default_console: true,
      is_bluetooth: false,
    },
  ];

  const cableDevices: AudioDevice[] = [
    {
      id: '{dev-cable-in}',
      name: 'CABLE Input (VB-Audio Virtual Cable)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: 48000,
      device_channels: 2,
      device_bits: 24,
      default_console: false,
      is_bluetooth: false,
    },
    {
      id: '{dev-cable-out}',
      name: 'CABLE Output (VB-Audio Virtual Cable)',
      flow: 'capture',
      sample_rate: 48000,
      channels: 2,
      default_console: false,
      is_bluetooth: false,
    },
  ];

  const PHYSICAL_SLOTS = [0, 1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15];
  const buses: BusState[] = Array.from({ length: 16 }, (_, idx) => {
    const isPhysical = idx !== 2 && idx !== 3;
    return {
      index: idx,
      name:
        idx === 0
          ? 'A1 Headphones'
          : idx === 1
            ? 'A2 Speakers'
            : idx === 2
              ? 'B1 Virtual Mic'
              : idx === 3
                ? 'B2 Stream'
                : `A${idx - 1} Output`,
      role: idx,
      gain_db: 0,
      muted: false,
      active: idx === 0 || idx === 2,
      delay_ms: 0,
      device_id: idx === 0 ? '{dev-bt-buds}' : idx === 2 && cablePresent ? '{dev-cable-in}' : '',
      mirror_source_bus: -1,
      linked_to_master: isPhysical,
      is_physical: isPhysical,
    };
  });

  const sources = Array.from({ length: 12 }, (_, idx) => ({
    index: idx,
    role: idx,
    gain_db: 0,
    muted: false,
    active: idx <= 1,
  }));

  const routes: RouteEntry[] = [
    { src: 0, bus: 0, gain_db: 0, enabled: false },
    { src: 0, bus: 2, gain_db: 0, enabled: true },
    { src: 1, bus: 0, gain_db: 0, enabled: true },
    { src: 2, bus: 2, gain_db: 0, enabled: true },
  ];

  const sessions: LiveSession[] = [
    {
      pid: 4242,
      name: 'Spotify.exe',
      display_name: 'Spotify',
      endpoint_id: '{dev-bt-buds}',
      active: true,
      channel: opts.initialAppToMic ? 4 : -1,
    },
    {
      pid: 7788,
      name: 'brave.exe',
      display_name: 'YouTube — Brave',
      endpoint_id: '{dev-bt-buds}',
      active: true,
      channel: -1,
    },
    {
      pid: 6100,
      name: 'Discord.exe',
      display_name: 'Discord',
      endpoint_id: '{dev-bt-buds}',
      active: true,
      channel: -1,
    },
  ];

  const appToMicMap = new Map<number, AppToMicEntry>();
  if (opts.initialAppToMic) {
    appToMicMap.set(4, {
      slot: 4,
      pid: 4242,
      exe: 'Spotify.exe',
      display_name: 'Spotify',
      gain_db: -4,
      muted: false,
      to_mic: true,
    });
    routes.push({ src: 4, bus: 2, gain_db: 0, enabled: true });
  }

  let selectedMicId = '{dev-mic}';
  const hotkeys: HotkeyBinding[] = [];

  function setRouteState(src: number, bus: number, enabled: boolean, gainDb = 0) {
    const existing = routes.find((r) => r.src === src && r.bus === bus);
    if (existing) {
      existing.enabled = enabled;
      existing.gain_db = gainDb;
    } else {
      routes.push({ src, bus, gain_db: gainDb, enabled });
    }
  }

  const transport: StatefulMockTransport = {
    calls,
    hotkeys,
    setRejectNextRoute(val: boolean) {
      rejectNextRoute = val;
    },
    setCablePresent(val: boolean) {
      cablePresent = val;
      buses[2].device_id = val ? '{dev-cable-in}' : '';
    },
    setFormatOk(val: boolean) {
      formatOk = val;
    },
    setOnline(val: boolean) {
      online = val;
    },
    async sendCommand(cmd: string, args?: Record<string, unknown>) {
      calls.push({ cmd, args });
      if (!online) {
        return { ok: false, error: 'banixd_not_running' };
      }

      if (cmd === 'GetState') {
        return {
          ok: true,
          data: {
            active_preset: activePreset,
            standby,
            state_gen: stateGen,
            auto_duck_enabled: autoDuckEnabled,
            auto_duck_db: autoDuckDb,
            music_balance: musicBalance,
            physical_master: { ...physicalMaster },
            mic_privacy_denied: micPrivacyDenied,
            mic_status: micPrivacyDenied ? 'access_denied' : 'ok',
            driver_mode: cablePresent ? 'compatible_cable' : 'no_driver',
            cable_check: {
              has_cable_input: cablePresent,
              has_cable_output: cablePresent,
              has_16ch_cable: false,
              using_16ch_cable: false,
              cable_output_name: 'CABLE Output (VB-Audio Virtual Cable)',
              device_rate: formatOk ? 48000 : 44100,
              device_channels: formatOk ? 2 : 1,
              device_bits: formatOk ? 24 : 16,
              enhancements_enabled: !formatOk,
              format_ok: cablePresent && formatOk,
            },
            source_bindings: [
              {
                index: 0,
                kind: 1,
                device_id: selectedMicId,
                pid: 0,
                active: !micPrivacyDenied && !standby,
                diagnostic: micPrivacyDenied ? 'mic_access_denied' : '',
                device_lost: false,
              },
            ],
            sources: sources.map((s) => ({ ...s })),
            buses: buses.map((b) => ({ ...b })),
            routes: routes.map((r) => ({ ...r })),
            app_to_mic: Array.from(appToMicMap.values()).map((a) => ({ ...a })),
            mic_chain: { ...micChain },
          },
        };
      }

      if (cmd === 'ListDevices') {
        const list = cablePresent
          ? [...renderDevices, ...cableDevices, ...captureDevices]
          : [...renderDevices, ...captureDevices];
        return { ok: true, data: { devices: list } };
      }

      if (cmd === 'ListPresets') {
        return { ok: true, data: { presets: [...presets] } };
      }

      if (cmd === 'ListSessions') {
        return { ok: true, data: { sessions: sessions.map((s) => ({ ...s })) } };
      }

      if (cmd === 'AddPhysicalOutput') {
        const devId = String(args?.device_id ?? '');
        let target = buses.find((b) => b.is_physical && b.active && b.device_id === devId);
        if (!target) {
          for (const slot of PHYSICAL_SLOTS) {
            if (!buses[slot].active || !buses[slot].device_id) {
              target = buses[slot];
              break;
            }
          }
        }
        if (!target) return { ok: false, error: 'no_free_output_slot' };
        target.device_id = devId;
        target.active = true;
        target.linked_to_master =
          typeof args?.linked_to_master === 'boolean' ? args.linked_to_master : true;
        if (args?.mirror_system === true) {
          setRouteState(1, target.index, true, 0);
        }
        stateGen++;
        return { ok: true, data: { bus: target.index, device_id: devId } };
      }

      if (cmd === 'RemovePhysicalOutput') {
        const busIdx = typeof args?.bus === 'number' ? args.bus : -1;
        const target =
          busIdx >= 0
            ? buses[busIdx]
            : buses.find((b) => b.is_physical && b.device_id === args?.device_id);
        if (!target || !target.is_physical) return { ok: false, error: 'invalid_bus' };
        target.active = false;
        target.device_id = '';
        target.delay_ms = 0;
        target.gain_db = 0;
        target.muted = false;
        setRouteState(1, target.index, false, 0);
        stateGen++;
        return { ok: true, data: { bus: target.index } };
      }

      if (cmd === 'SetBusGain') {
        const busIdx = Number(args?.bus);
        const db = Number(args?.db);
        if (buses[busIdx]) buses[busIdx].gain_db = db;
        stateGen++;
        return { ok: true, data: { bus: busIdx, gain_db: db } };
      }

      if (cmd === 'SetBusDelay') {
        const busIdx = Number(args?.bus);
        const ms = Number(args?.ms);
        if (buses[busIdx]) buses[busIdx].delay_ms = ms;
        stateGen++;
        return { ok: true, data: { bus: busIdx, delay_ms: ms } };
      }

      if (cmd === 'SetBusConfig') {
        const busIdx = Number(args?.bus);
        if (buses[busIdx] && typeof args?.linked_to_master === 'boolean') {
          buses[busIdx].linked_to_master = args.linked_to_master;
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetPhysicalMaster') {
        if (typeof args?.db === 'number') physicalMaster.gain_db = args.db;
        if (typeof args?.muted === 'boolean') physicalMaster.muted = args.muted;
        stateGen++;
        return { ok: true, data: { ...physicalMaster } };
      }

      if (cmd === 'SetDeviceOsVolume') {
        const devId = String(args?.device_id ?? '');
        const dev = renderDevices.find((d) => d.id === devId);
        if (!dev) return { ok: false, error: 'os_volume_set_failed' };
        if (typeof args?.volume === 'number') dev.os_volume = args.volume;
        if (typeof args?.muted === 'boolean') dev.os_muted = args.muted;
        stateGen++;
        return { ok: true, data: { device_id: devId } };
      }

      if (cmd === 'SetMute') {
        const muted = Boolean(args?.muted);
        const idx = Number(args?.index);
        if (args?.target === 'source' && sources[idx]) sources[idx].muted = muted;
        if (args?.target === 'bus' && buses[idx]) buses[idx].muted = muted;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetChannelGain') {
        const ch = Number(args?.ch);
        const db = Number(args?.db);
        if (sources[ch]) sources[ch].gain_db = db;
        const app = appToMicMap.get(ch);
        if (app) app.gain_db = db;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetRoute') {
        if (rejectNextRoute) {
          rejectNextRoute = false;
          return { ok: false, error: 'loop_detected' };
        }
        const src = Number(args?.src);
        const bus = Number(args?.bus);
        const enabled = Boolean(args?.enabled);
        const gainDb = Number(args?.gain_db ?? 0);
        if (src === 3 && bus === 2 && enabled) {
          return { ok: false, error: 'mix_minus_violation' };
        }
        setRouteState(src, bus, enabled, gainDb);
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetMicChain') {
        micChain = { ...micChain, ...(args as Partial<typeof micChain>) };
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetSourceDevice') {
        if (args?.ch === 0 && typeof args?.device_id === 'string') {
          selectedMicId = args.device_id;
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SendAppToMic') {
        const enabled = Boolean(args?.enabled);
        const pid = Number(args?.pid ?? 0);
        if (enabled) {
          let slot =
            Array.from(appToMicMap.values()).find((a) => a.pid === pid)?.slot ?? -1;
          if (slot < 0) {
            for (let s = 4; s < 12; s++) {
              if (!appToMicMap.has(s)) {
                slot = s;
                break;
              }
            }
          }
          if (slot < 0) return { ok: false, error: 'all app-to-mic slots in use' };
          const sess = sessions.find((s) => s.pid === pid);
          const gainDb = typeof args?.gain_db === 'number' ? args.gain_db : 0;
          appToMicMap.set(slot, {
            slot,
            pid,
            exe: String(args?.exe ?? sess?.name ?? ''),
            display_name: String(args?.display_name ?? sess?.display_name ?? `PID ${pid}`),
            gain_db: gainDb,
            muted: false,
            to_mic: true,
          });
          if (sess) sess.channel = slot;
          setRouteState(slot, 2, true, 0);
          sources[slot].gain_db = gainDb;
          stateGen++;
          return { ok: true, data: { slot, pid, enabled: true } };
        }
        const entry = Array.from(appToMicMap.values()).find((a) => a.pid === pid);
        if (entry) {
          appToMicMap.delete(entry.slot);
          setRouteState(entry.slot, 2, false, 0);
          const sess = sessions.find((s) => s.pid === pid);
          if (sess) sess.channel = -1;
        }
        stateGen++;
        return { ok: true, data: { pid, enabled: false } };
      }

      if (cmd === 'StopAllAppToMic') {
        for (const entry of Array.from(appToMicMap.values())) {
          setRouteState(entry.slot, 2, false, 0);
          const sess = sessions.find((s) => s.pid === entry.pid);
          if (sess) sess.channel = -1;
        }
        appToMicMap.clear();
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'AssignApp') {
        const pid = Number(args?.pid);
        const channel = Number(args?.channel);
        const sess = sessions.find((s) => s.pid === pid);
        if (sess) sess.channel = channel;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'UnassignApp') {
        const pid = typeof args?.pid === 'number' ? args.pid : 0;
        const ch = typeof args?.channel === 'number' ? args.channel : -1;
        for (const sess of sessions) {
          if ((pid > 0 && sess.pid === pid) || (ch >= 1 && sess.channel === ch)) {
            sess.channel = -1;
          }
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetDucking') {
        if (typeof args?.enabled === 'boolean') autoDuckEnabled = args.enabled;
        if (typeof args?.depth_db === 'number') autoDuckDb = args.depth_db;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetMusicBalance') {
        if (typeof args?.balance === 'number') musicBalance = args.balance;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SavePreset') {
        const name = String(args?.name ?? 'default');
        if (!presets.includes(name)) presets.push(name);
        activePreset = name;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'BackToNormal') {
        standby = true;
        stateGen++;
        return { ok: true, data: { standby: true } };
      }

      if (cmd === 'TurnBanixOn') {
        standby = false;
        stateGen++;
        return { ok: true, data: { standby: false } };
      }

      if (cmd === 'CheckCableStatus') {
        return {
          ok: true,
          data: {
            has_cable_input: cablePresent,
            has_cable_output: cablePresent,
            device_rate: formatOk ? 48000 : 44100,
            device_channels: formatOk ? 2 : 1,
            device_bits: formatOk ? 24 : 16,
            enhancements_enabled: !formatOk,
            format_ok: cablePresent && formatOk,
          },
        };
      }

      if (cmd === 'RunSetupMusicTest') {
        if (!cablePresent || !formatOk) {
          return {
            ok: false,
            error: !cablePresent ? 'no_virtual_cable' : 'stereo_channel_mismatch',
            data: { passed: false },
          };
        }
        return { ok: true, data: { passed: true, stereo_ok: true, clipped: false, rms_db: -18 } };
      }

      return { ok: true, data: {} };
    },
    startEngine: vi.fn(async () => {
      online = true;
      return { ok: true };
    }),
    openMicPrivacySettings: vi.fn(async () => {}),
    registerHotkey: vi.fn(async (binding: HotkeyBinding) => {
      const idx = hotkeys.findIndex((h) => String(h.id) === String(binding.id));
      if (idx >= 0) hotkeys[idx] = binding;
      else hotkeys.push(binding);
    }),
    unregisterHotkey: vi.fn(async (id: string) => {
      const idx = hotkeys.findIndex((h) => String(h.id) === id);
      if (idx >= 0) hotkeys.splice(idx, 1);
    }),
    listHotkeys: vi.fn(async () => [...hotkeys]),
  };

  return transport;
}

describe('Banix 21st.dev Studio UI', () => {
  beforeEach(() => {
    localStorage.clear();
  });

  it('1. OutputsHub: opens on Outputs by default, lists all 4 physical outputs, enables 2nd & 3rd devices, adjusts volume, sync delay, master, and removes output', async () => {
    const transport = makeStatefulTransport();
    render(App, { props: { transport, skipWizardOnMount: true } });

    await screen.findByTestId('outputs-hub');
    expect(screen.getByText('banixd online')).toBeTruthy();

    // All 4 physical output devices rendered (and VB-Cable Input is NOT shown as a speaker card)
    expect(await screen.findByText('OnePlus Nord Buds 3 (Bluetooth)')).toBeTruthy();
    expect(screen.getByText('HyperX Cloud III Wireless (USB)')).toBeTruthy();
    expect(screen.getByText('Realtek Desk Speakers (3.5mm)')).toBeTruthy();
    expect(screen.getByText('LG UltraGear HDMI Audio')).toBeTruthy();
    expect(screen.queryByTestId('output-card-{dev-cable-in}')).toBeNull();

    // Initially 1 active physical output (Windows default A1)
    expect(screen.getByTestId('active-outputs-badge').textContent).toContain('1 active');

    // Toggle ON 2nd device (HyperX USB Headset) -> AddPhysicalOutput with mirror_system: true
    await fireEvent.click(screen.getByTestId('output-toggle-1'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'AddPhysicalOutput' &&
            c.args?.device_id === '{dev-usb-headset}' &&
            c.args?.mirror_system === true &&
            c.args?.linked_to_master === true,
        ),
      ).toBe(true);
      expect(screen.getByTestId('active-outputs-badge').textContent).toContain('2 active');
    });

    // Toggle ON 3rd device (Realtek Desk Speakers) -> AddPhysicalOutput with mirror_system: true
    await fireEvent.click(screen.getByTestId('output-toggle-2'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'AddPhysicalOutput' &&
            c.args?.device_id === '{dev-speakers}' &&
            c.args?.mirror_system === true,
        ),
      ).toBe(true);
      expect(screen.getByTestId('active-outputs-badge').textContent).toContain('3 active');
    });

    // Per-device volume adjustment -> SetBusGain
    const speakersVol = screen.getByLabelText(
      'Realtek Desk Speakers (3.5mm) volume',
    ) as HTMLInputElement;
    await fireEvent.input(speakersVol, { target: { value: '-6' } });
    expect(
      transport.calls.some((c) => c.cmd === 'SetBusGain' && c.args?.bus === 4 && c.args?.db === -6),
    ).toBe(true);

    // Per-device 0-500ms sync delay slider & quick preset chip -> SetBusDelay
    const speakersDelay = screen.getByLabelText(
      'Realtek Desk Speakers (3.5mm) sync delay ms',
    ) as HTMLInputElement;
    await fireEvent.input(speakersDelay, { target: { value: '220' } });
    expect(
      transport.calls.some(
        (c) => c.cmd === 'SetBusDelay' && c.args?.bus === 4 && c.args?.ms === 220,
      ),
    ).toBe(true);

    // Master volume slider & Mute All -> SetPhysicalMaster
    const masterSlider = screen.getByTestId('master-volume-slider') as HTMLInputElement;
    await fireEvent.input(masterSlider, { target: { value: '-9' } });
    expect(
      transport.calls.some((c) => c.cmd === 'SetPhysicalMaster' && c.args?.db === -9),
    ).toBe(true);

    await fireEvent.click(screen.getByTestId('master-mute-btn'));
    expect(
      transport.calls.some((c) => c.cmd === 'SetPhysicalMaster' && c.args?.muted === true),
    ).toBe(true);

    // Disable 3rd device -> RemovePhysicalOutput
    await fireEvent.click(screen.getByTestId('output-toggle-2'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'RemovePhysicalOutput' &&
            c.args?.bus === 4 &&
            c.args?.device_id === '{dev-speakers}',
        ),
      ).toBe(true);
      expect(screen.getByTestId('active-outputs-badge').textContent).toContain('2 active');
    });
  });

  it('2. MicAppsHub: legacy Orb/Bars/Radial visualizer is gone, VoiceMeterBar renders, streams multiple apps to mic, kills all, toggles Voice Clarity & Auto-Duck, and copies cable name', async () => {
    const writeText = vi.fn(async () => {});
    Object.defineProperty(navigator, 'clipboard', {
      value: { writeText },
      configurable: true,
    });

    const transport = makeStatefulTransport({ initialAppToMic: false });
    render(App, { props: { transport, skipWizardOnMount: true } });

    await screen.findByTestId('outputs-hub');
    await fireEvent.click(screen.getByTestId('tab-mic'));
    await screen.findByTestId('mic-apps-hub');

    // Legacy 6-style visualizer is completely gone; crisp VoiceMeterBar is rendered
    expect(screen.getByTestId('voice-meter-bar')).toBeTruthy();
    for (const legacyStyle of ['Orb', 'Bars', 'Radial', 'Grid', 'Line', 'Dots']) {
      expect(screen.queryByRole('button', { name: legacyStyle })).toBeNull();
    }

    // One-click Send to Mic on Spotify (PID 4242) AND YouTube — Brave (PID 7788)
    await fireEvent.click(screen.getByTestId('send-mic-btn-4242'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SendAppToMic' &&
            c.args?.pid === 4242 &&
            c.args?.enabled === true &&
            c.args?.display_name === 'Spotify',
        ),
      ).toBe(true);
      expect(screen.getByTestId('live-apps-count-badge').textContent).toContain('1 app live');
    });

    await fireEvent.click(screen.getByTestId('send-mic-btn-7788'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SendAppToMic' &&
            c.args?.pid === 7788 &&
            c.args?.enabled === true &&
            c.args?.display_name === 'YouTube — Brave',
        ),
      ).toBe(true);
      expect(screen.getByTestId('live-apps-count-badge').textContent).toContain('2 apps live');
    });

    // Per-app mic gain slider -> SetChannelGain
    const spotifyGain = screen.getByLabelText('Spotify mic volume') as HTMLInputElement;
    await fireEvent.input(spotifyGain, { target: { value: '-8' } });
    expect(
      transport.calls.some((c) => c.cmd === 'SetChannelGain' && c.args?.ch === 4 && c.args?.db === -8),
    ).toBe(true);

    // Kill All to Mic -> StopAllAppToMic
    await fireEvent.click(screen.getByTestId('kill-all-mic-btn'));
    await vi.waitFor(() => {
      expect(transport.calls.some((c) => c.cmd === 'StopAllAppToMic')).toBe(true);
      expect(screen.queryByTestId('live-apps-count-badge')).toBeNull();
    });

    // Toggle Voice Clarity -> SetMicChain
    await fireEvent.click(screen.getByTestId('simple-voice-clarity'));
    expect(
      transport.calls.some(
        (c) =>
          c.cmd === 'SetMicChain' &&
          c.args?.rnnoise_enabled === false &&
          c.args?.hpf_enabled === false &&
          c.args?.gate_enabled === false,
      ),
    ).toBe(true);

    // Toggle Auto-Duck -> SetDucking
    await fireEvent.click(screen.getByTestId('simple-duck-toggle'));
    expect(
      transport.calls.some((c) => c.cmd === 'SetDucking' && c.args?.enabled === false),
    ).toBe(true);

    // Voice vs apps balance -> SetMusicBalance
    const balanceSlider = screen.getByLabelText('Voice vs apps balance') as HTMLInputElement;
    await fireEvent.input(balanceSlider, { target: { value: '30' } });
    expect(
      transport.calls.some((c) => c.cmd === 'SetMusicBalance' && c.args?.balance === 0.3),
    ).toBe(true);

    // Copy virtual mic name -> clipboard + toast
    await fireEvent.click(screen.getByTestId('copy-cable-btn'));
    expect(writeText).toHaveBeenCalledWith('CABLE Output (VB-Audio Virtual Cable)');
    expect(screen.getByTestId('feedback-toast').textContent).toContain('CABLE Output');
  });

  it('3. For Nerds Console: strips, P1 mix-minus lock, fader shortcuts, Solo, MicChain Advanced, OutputBuses add & delay, AppRouting PID/unassign, Presets, and Hotkeys', async () => {
    const transport = makeStatefulTransport({ cablePresent: false });
    render(App, { props: { transport, skipWizardOnMount: true, initialTab: 'nerds' } });

    await vi.waitFor(() => {
      expect(screen.getByText('banixd online')).toBeTruthy();
      expect(screen.getByTestId('vbcable-guidance')).toBeTruthy();
    });

    // P1 Mix-Minus lock: Chat (3) -> B1 (2) must be permanently disabled
    const chatToB1 = screen.getByTestId('route-3-2') as HTMLButtonElement;
    expect(chatToB1.disabled).toBe(true);
    expect(chatToB1.textContent?.trim()).toBe('Mix-Minus');
    const stripChatToB1 = screen.getByTestId('strip-send-3-2') as HTMLButtonElement;
    expect(stripChatToB1.disabled).toBe(true);

    // Keyboard fader shortcuts adjust gain (PageUp / 0 reset)
    const micFader = screen.getByLabelText('Mic gain') as HTMLInputElement;
    await fireEvent.keyDown(micFader, { key: 'PageUp' });
    expect(
      transport.calls.some((c) => c.cmd === 'SetChannelGain' && c.args?.ch === 0 && c.args?.db === 6),
    ).toBe(true);
    await fireEvent.keyDown(micFader, { key: '0' });
    expect(
      transport.calls.some((c) => c.cmd === 'SetChannelGain' && c.args?.ch === 0 && c.args?.db === 0),
    ).toBe(true);

    // Solo button mutes other channels cleanly
    await fireEvent.click(screen.getByRole('button', { name: 'Solo Mic' }));
    expect(
      transport.calls.some((c) => c.cmd === 'SetMute' && c.args?.index === 1 && c.args?.muted === true),
    ).toBe(true);

    // Expanding MicChain Advanced drawer reveals HPF/Gate/Compressor/Limiter controls
    await fireEvent.click(screen.getByRole('button', { name: 'Advanced' }));
    expect(screen.getByTestId('mic-advanced-drawer')).toBeTruthy();

    // Toggling Voice clarity inside MicChain sends SetMicChain
    await fireEvent.click(screen.getByRole('switch', { name: 'Voice clarity' }));
    expect(transport.calls.some((c) => c.cmd === 'SetMicChain')).toBe(true);

    // OutputBuses: + Add Physical Output & Delay sync slider
    await fireEvent.click(screen.getByTestId('add-physical-output-btn'));
    await vi.waitFor(() => {
      expect(transport.calls.some((c) => c.cmd === 'AddPhysicalOutput')).toBe(true);
    });
    const delaySlider = screen.getByLabelText('A1 Headphones delay ms') as HTMLInputElement;
    await fireEvent.input(delaySlider, { target: { value: '12.5' } });
    expect(
      transport.calls.some(
        (c) => c.cmd === 'SetBusDelay' && c.args?.bus === 0 && c.args?.ms === 12.5,
      ),
    ).toBe(true);

    // AppRouting: manual By PID assignment + Unassign button
    await fireEvent.click(screen.getByRole('button', { name: 'By PID' }));
    const pidInput = screen.getByLabelText('App PID') as HTMLInputElement;
    await fireEvent.input(pidInput, { target: { value: '4242' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Assign app' }));
    expect(transport.calls.some((c) => c.cmd === 'AssignApp' && c.args?.pid === 4242)).toBe(true);

    const unassignBtn = await screen.findByRole('button', { name: 'Unassign Spotify' });
    await fireEvent.click(unassignBtn);
    expect(transport.calls.some((c) => c.cmd === 'UnassignApp' && c.args?.pid === 4242)).toBe(true);

    // Saving preset sends SavePreset
    const presetInput = screen.getByLabelText('New preset name') as HTMLInputElement;
    await fireEvent.input(presetInput, { target: { value: 'stream' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Save preset' }));
    expect(transport.calls.some((c) => c.cmd === 'SavePreset' && c.args?.name === 'stream')).toBe(
      true,
    );

    // Hotkeys: clicking a quick preset registers & then unbinding unregisters
    const muteMicHotkeyBtn = screen.getByRole('button', { name: /Mute Mic.*Ctrl\+Shift\+M/i });
    await fireEvent.click(muteMicHotkeyBtn);
    await vi.waitFor(() => {
      expect(transport.registerHotkey).toHaveBeenCalledTimes(1);
      expect(screen.getByTestId('active-hotkeys-list')).toBeTruthy();
    });

    const unbindBtn = within(screen.getByTestId('active-hotkeys-list')).getByRole('button', {
      name: /Unbind Mute Mic/i,
    });
    await fireEvent.click(unbindBtn);
    await vi.waitFor(() => {
      expect(transport.unregisterHotkey).toHaveBeenCalledWith('preset-mute-mic');
    });
  });

  it('4. SetupWizard 7-step flow, Back to normal / Standby recovery, Mic privacy, Offline panel, and Error Toast rollback', async () => {
    // 4a. SetupWizard 7-step flow + format/cable failure detection
    const wizardTransport = makeStatefulTransport({ cablePresent: true, formatOk: true });
    const { unmount } = render(App, {
      props: { transport: wizardTransport, skipWizardOnMount: false },
    });

    await screen.findByTestId('setup-wizard');
    for (let s = 1; s < 7; s++) {
      await fireEvent.click(screen.getByTestId('wizard-next-btn'));
    }
    await screen.findByTestId('wizard-step-7');

    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-pass');

    wizardTransport.setFormatOk(false);
    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-fail');

    wizardTransport.setCablePresent(false);
    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-fail');

    await fireEvent.click(screen.getByTestId('wizard-finish-btn'));
    expect(screen.queryByTestId('setup-wizard')).toBeNull();
    expect(localStorage.getItem('banix.wizardDone')).toBe('1');

    // 4b. Back to normal -> Standby card -> Turn Banix on
    await fireEvent.click(screen.getByTestId('back-to-normal-btn'));
    await screen.findByTestId('standby-card');
    expect(screen.getByText('Banix is off. Windows audio is back to normal.')).toBeTruthy();
    expect(wizardTransport.calls.some((c) => c.cmd === 'BackToNormal')).toBe(true);

    await fireEvent.click(screen.getByTestId('turn-banix-on-btn'));
    await screen.findByTestId('outputs-hub');
    expect(wizardTransport.calls.some((c) => c.cmd === 'TurnBanixOn')).toBe(true);
    unmount();

    // 4c. Mic privacy denied banner -> opens ms-settings
    const privacyTransport = makeStatefulTransport({ micPrivacyDenied: true });
    const privView = render(App, {
      props: { transport: privacyTransport, skipWizardOnMount: true, initialTab: 'mic' },
    });
    const fixBtn = await screen.findByTestId('mic-fix-btn');
    await fireEvent.click(fixBtn);
    expect(privacyTransport.openMicPrivacySettings).toHaveBeenCalledTimes(1);
    privView.unmount();

    // 4d. Offline engine panel with zero fake strips until Start audio engine clicked
    const offlineTransport = makeStatefulTransport({ offline: true });
    const offView = render(App, {
      props: { transport: offlineTransport, skipWizardOnMount: true, initialTab: 'nerds' },
    });
    const startBtn = await screen.findByRole('button', { name: 'Start audio engine' });
    expect(screen.queryByTestId('channel-strip-0')).toBeNull();
    await fireEvent.click(startBtn);
    expect(offlineTransport.startEngine).toHaveBeenCalledTimes(1);
    await screen.findByTestId('channel-strip-0');

    // 4e. Route rejection reverts button state & shows error toast
    offlineTransport.setRejectNextRoute(true);
    const micB1Chip = screen.getByTestId('strip-send-0-2') as HTMLButtonElement;
    const prevPressed = micB1Chip.getAttribute('aria-pressed');
    await fireEvent.click(micB1Chip);
    await vi.waitFor(() => {
      expect(screen.getByTestId('feedback-toast')).toBeTruthy();
      expect(screen.getByTestId('feedback-toast').textContent).toContain('feedback loop');
    });
    expect(micB1Chip.getAttribute('aria-pressed')).toBe(prevPressed);
    offView.unmount();
  });

  it('5. OutputsHub Windows OS volume: default slider/mute sends SetDeviceOsVolume, quiet/muted warnings & 1-click fixes work, and Win pill displays on secondary devices', async () => {
    const transport = makeStatefulTransport({ withOsVolumes: true });
    render(App, { props: { transport, skipWizardOnMount: true } });

    await screen.findByTestId('outputs-hub');
    await screen.findByText('OnePlus Nord Buds 3 (Bluetooth)');

    // Default device volume slider controls Windows endpoint volume (0..100%)
    const defaultVol = screen.getByLabelText(
      'OnePlus Nord Buds 3 (Bluetooth) volume',
    ) as HTMLInputElement;
    expect(defaultVol.min).toBe('0');
    expect(defaultVol.max).toBe('100');
    expect(defaultVol.value).toBe('72');

    await fireEvent.input(defaultVol, { target: { value: '60' } });
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SetDeviceOsVolume' &&
            c.args?.device_id === '{dev-bt-buds}' &&
            c.args?.volume === 0.6,
        ),
      ).toBe(true);
    });

    // Default device Mute button toggles Windows mute
    await fireEvent.click(screen.getByTestId('output-mute-{dev-bt-buds}'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SetDeviceOsVolume' &&
            c.args?.device_id === '{dev-bt-buds}' &&
            c.args?.muted === true,
        ),
      ).toBe(true);
    });

    // Enable muted secondary device (HyperX) -> shows "Muted in Windows" + Unmute button
    await fireEvent.click(screen.getByTestId('output-toggle-1'));
    const mutedWarn = await screen.findByTestId('os-vol-warn-{dev-usb-headset}');
    expect(mutedWarn.textContent).toContain('Muted in Windows');
    expect(screen.getByTestId('win-vol-pill-{dev-usb-headset}').textContent).toContain('Win Muted');

    await fireEvent.click(screen.getByTestId('os-vol-fix-{dev-usb-headset}'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SetDeviceOsVolume' &&
            c.args?.device_id === '{dev-usb-headset}' &&
            c.args?.muted === false,
        ),
      ).toBe(true);
      expect(screen.queryByTestId('os-vol-warn-{dev-usb-headset}')).toBeNull();
      expect(screen.getByTestId('win-vol-pill-{dev-usb-headset}').textContent).toContain('Win 85%');
    });

    // Enable quiet secondary device (Realtek at 2%) -> shows "Windows volume is 2%" + "Set to 80%" button
    await fireEvent.click(screen.getByTestId('output-toggle-2'));
    const quietWarn = await screen.findByTestId('os-vol-warn-{dev-speakers}');
    expect(quietWarn.textContent).toContain('Windows volume is 2%');
    expect(screen.getByTestId('win-vol-pill-{dev-speakers}').textContent).toContain('Win 2%');

    await fireEvent.click(screen.getByTestId('os-vol-fix-{dev-speakers}'));
    await vi.waitFor(() => {
      expect(
        transport.calls.some(
          (c) =>
            c.cmd === 'SetDeviceOsVolume' &&
            c.args?.device_id === '{dev-speakers}' &&
            c.args?.volume === 0.8 &&
            c.args?.muted === false,
        ),
      ).toBe(true);
      expect(screen.queryByTestId('os-vol-warn-{dev-speakers}')).toBeNull();
      expect(screen.getByTestId('win-vol-pill-{dev-speakers}').textContent).toContain('Win 80%');
    });
  });
});
