import type {
  AppToMicEntry,
  BanixIpcTransport,
  HotkeyBinding,
  MetersSnapshot,
  SendAppToMicArgs,
  UnassignAppArgs,
} from './ipc';

export interface MockDaemonController {
  transport: BanixIpcTransport;
  getMeters: () => MetersSnapshot;
  dispose: () => void;
}

interface MockBusRecord {
  index: number;
  name: string;
  role: number;
  gain_db: number;
  muted: boolean;
  active: boolean;
  delay_ms: number;
  device_id: string;
  mirror_source_bus: number;
  linked_to_master: boolean;
  is_physical: boolean;
}

const PHYSICAL_BUS_ORDER = [0, 1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15] as const;

function clamp(v: number, lo: number, hi: number): number {
  return Math.max(lo, Math.min(hi, v));
}

function dbToLinear(db: number): number {
  if (db <= -60) return 0;
  return Math.pow(10, db / 20);
}

function defaultBusName(index: number): string {
  if (index === 0) return 'A1 Headphones';
  if (index === 1) return 'A2 Speakers';
  if (index === 2) return 'B1 Virtual Mic';
  if (index === 3) return 'B2 Stream';
  return `A${index - 1} Output`;
}

/**
 * Dev-only mock daemon activated strictly via `?mock=1` when `import.meta.env.DEV` is true.
 * Stripped completely out of production release bundles by Vite dead-code elimination.
 */
export function createMockDaemonTransport(): MockDaemonController {
  const params =
    typeof window !== 'undefined' ? new URLSearchParams(window.location.search) : new URLSearchParams();
  const micMode = params.get('mockMic') ?? 'ok';
  const rejectMode = params.get('mockReject') === '1';
  const btMode = params.get('mockBt') !== '0';
  const badFormatMode = params.get('mockCableFormat') === 'bad';
  const cable16chMode = params.get('mockCable16ch') === '1';
  let offlineMode = params.get('mockOffline') === '1';
  const unpluggedMode = params.get('mockUnplugged') === '1';

  let standby = false;
  let stateGen = 1;
  let seq = 1;
  let micMuted = false;
  let musicMuted = false;
  let musicGainDb = -6;
  let micToHeadphones = false;
  let musicToB1 = true;
  let voiceClarity = true;
  let autoDuckEnabled = true;
  let autoDuckDb = -10;
  let musicBalance = 0.5;
  const physicalMaster = {
    gain_db: 0,
    muted: false,
  };

  const sourceMutes: Record<number, boolean> = {};
  const sourceGains: Record<number, number> = {};
  const systemRoutes: Record<number, boolean> = { 0: true };

  const appChannels: Record<number, number> = { 4242: 4 };
  const assignedApps: Record<number, AppToMicEntry> = {
    4: {
      slot: 4,
      pid: 4242,
      exe: 'Spotify.exe',
      display_name: 'Spotify',
      gain_db: -6,
      muted: false,
      to_mic: true,
    },
  };
  const registeredHotkeys = new Map<string, HotkeyBinding>();
  const presetList = ['default', 'music-in-mic'];
  let activePreset = 'default';
  let selectedMicId = '{mock-mic}';

  const initialA1DeviceId = unpluggedMode
    ? '{unplugged-usb-dac}'
    : btMode
      ? '{mock-bt-buds}'
      : '{mock-wired-sp}';
  const initialB1DeviceId = cable16chMode ? '{mock-cable-16ch}' : '{mock-vbcable-in}';

  const buses: MockBusRecord[] = Array.from({ length: 16 }, (_, idx) => {
    const isPhysical = idx !== 2 && idx !== 3;
    return {
      index: idx,
      name: defaultBusName(idx),
      role: idx,
      gain_db: 0,
      muted: false,
      active: idx === 0 || idx === 2,
      delay_ms: 0,
      device_id: idx === 0 ? initialA1DeviceId : idx === 2 ? initialB1DeviceId : '',
      mirror_source_bus: -1,
      linked_to_master: isPhysical,
      is_physical: isPhysical,
    };
  });

  const micBands = Array(32).fill(0);
  const startMs = Date.now();

  const devices = [
    {
      id: '{mock-bt-buds}',
      name: 'OnePlus Nord Buds 3 (Bluetooth)',
      flow: 'render' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: btMode,
      is_default: btMode,
      is_bluetooth: true,
      os_volume: 0.85,
      os_muted: false,
    },
    {
      id: '{mock-usb-headset}',
      name: 'HyperX Cloud III Wireless (USB)',
      flow: 'render' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: false,
      is_default: false,
      is_bluetooth: false,
      os_volume: 0.85,
      os_muted: false,
    },
    {
      id: '{mock-wired-sp}',
      name: 'Realtek Desk Speakers (3.5mm)',
      flow: 'render' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: !btMode,
      is_default: !btMode,
      is_bluetooth: false,
      os_volume: 0.85,
      os_muted: false,
    },
    {
      id: '{mock-hdmi-mon}',
      name: 'LG UltraGear HDMI Audio',
      flow: 'render' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: false,
      is_default: false,
      is_bluetooth: false,
      os_volume: 0.85,
      os_muted: false,
    },
    {
      id: '{mock-vbcable-in}',
      name: 'CABLE Input (VB-Audio Virtual Cable)',
      flow: 'render' as const,
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: badFormatMode ? 44100 : 48000,
      device_channels: badFormatMode ? 1 : 2,
      device_bits: badFormatMode ? 16 : 24,
      default_console: false,
      is_default: false,
      enhancements_enabled: badFormatMode,
      is_bluetooth: false,
      os_volume: 0.85,
      os_muted: false,
    },
    ...(cable16chMode
      ? [
          {
            id: '{mock-cable-16ch}',
            name: 'CABLE In 16ch (VB-Audio Virtual Cable)',
            flow: 'render' as const,
            sample_rate: 48000,
            channels: 16,
            device_sample_rate: 48000,
            device_channels: 16,
            device_bits: 24,
            default_console: false,
            is_default: false,
            enhancements_enabled: false,
            is_bluetooth: false,
            os_volume: 0.85,
            os_muted: false,
          },
        ]
      : []),
    {
      id: '{mock-mic}',
      name: 'HyperX SoloCast (USB Mic)',
      flow: 'capture' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: true,
      is_default: true,
      is_bluetooth: false,
    },
    {
      id: '{mock-vbcable-out}',
      name: 'CABLE Output (VB-Audio Virtual Cable)',
      flow: 'capture' as const,
      sample_rate: 48000,
      channels: 2,
      default_console: false,
      is_default: false,
      is_bluetooth: false,
    },
  ];

  const sessions = [
    {
      pid: 4242,
      name: 'Spotify.exe',
      exe: 'Spotify.exe',
      display_name: 'Spotify',
      endpoint_id: initialA1DeviceId,
      active: true,
      channel: 4,
    },
    {
      pid: 7788,
      name: 'brave.exe',
      exe: 'brave.exe',
      display_name: 'YouTube — Brave',
      endpoint_id: initialA1DeviceId,
      active: true,
      channel: -1,
    },
    {
      pid: 5510,
      name: 'Soundpad.exe',
      exe: 'Soundpad.exe',
      display_name: 'Soundpad',
      endpoint_id: initialA1DeviceId,
      active: false,
      channel: -1,
    },
    {
      pid: 6100,
      name: 'Discord.exe',
      exe: 'Discord.exe',
      display_name: 'Discord',
      endpoint_id: initialA1DeviceId,
      active: true,
      channel: -1,
    },
  ];

  const transport: BanixIpcTransport = {
    async sendCommand(cmd: string, args: Record<string, unknown> = {}) {
      await new Promise((r) => setTimeout(r, 35));

      if (offlineMode) {
        return { ok: false, error: 'banixd_not_running' };
      }

      if (rejectMode && (cmd === 'SetRoute' || cmd === 'SetMute' || cmd === 'SetMicChain')) {
        return { ok: false, error: 'loop_detected' };
      }

      if (cmd === 'GetState') {
        const b1DeviceId = buses[2].device_id;
        const micStatusDetail =
          micMode === 'access_denied'
            ? 'Windows is blocking your microphone'
            : micMode === 'in_use'
              ? 'Another app is using your microphone'
              : micMode === 'muted'
                ? 'Microphone is muted in Windows Sound settings'
                : micMode === 'no_device'
                  ? 'No microphone detected'
                  : '';
        return {
          ok: true,
          data: {
            active_preset: activePreset,
            standby,
            state_gen: stateGen,
            auto_duck_enabled: autoDuckEnabled,
            auto_duck_db: autoDuckDb,
            music_balance: musicBalance,
            physical_master: {
              gain_db: physicalMaster.gain_db,
              muted: physicalMaster.muted,
            },
            mic_privacy_denied: micMode === 'access_denied',
            mic_status: micMode,
            mic_status_detail: micStatusDetail,
            driver_mode: params.get('mockCable') === '0' ? 'no_driver' : 'compatible_cable',
            cable_check: {
              has_cable_input: params.get('mockCable') !== '0',
              has_cable_output: params.get('mockCable') !== '0',
              has_16ch_cable: cable16chMode,
              using_16ch_cable: b1DeviceId === '{mock-cable-16ch}',
              cable_input_id: '{mock-vbcable-in}',
              cable_output_name: 'CABLE Output (VB-Audio Virtual Cable)',
              device_rate: badFormatMode ? 44100 : 48000,
              device_channels: badFormatMode ? 1 : 2,
              device_bits: badFormatMode ? 16 : 24,
              enhancements_enabled: badFormatMode,
              format_ok:
                params.get('mockCable') !== '0' &&
                !badFormatMode &&
                b1DeviceId !== '{mock-cable-16ch}',
            },
            sources: [
              { index: 0, role: 0, gain_db: sourceGains[0] ?? 0, muted: micMuted, active: !standby },
              {
                index: 1,
                role: 1,
                gain_db: sourceGains[1] ?? 0,
                muted: sourceMutes[1] ?? false,
                active: !standby,
              },
              {
                index: 2,
                role: 2,
                gain_db: sourceGains[2] ?? 0,
                muted: sourceMutes[2] ?? false,
                active: false,
              },
              {
                index: 3,
                role: 3,
                gain_db: sourceGains[3] ?? 0,
                muted: sourceMutes[3] ?? false,
                active: false,
              },
              {
                index: 4,
                role: 4,
                gain_db: assignedApps[4]?.gain_db ?? musicGainDb,
                muted: assignedApps[4]?.muted ?? musicMuted,
                active: !standby && Boolean(assignedApps[4]),
              },
              ...[5, 6, 7, 8, 9, 10, 11].map((idx) => ({
                index: idx,
                role: idx,
                gain_db: assignedApps[idx]?.gain_db ?? sourceGains[idx] ?? 0,
                muted: assignedApps[idx]?.muted ?? sourceMutes[idx] ?? false,
                active: !standby && Boolean(assignedApps[idx]),
              })),
            ],
            app_to_mic: Object.values(assignedApps).sort((a, b) => a.slot - b.slot),
            buses: buses.map((b) => ({
              ...b,
              active: !standby && b.active,
            })),
            routes: [
              { src: 0, bus: 0, gain_db: 0, enabled: micToHeadphones },
              { src: 0, bus: 2, gain_db: 0, enabled: true },
              ...Object.entries(systemRoutes)
                .filter(([, enabled]) => enabled)
                .map(([busIdx]) => ({ src: 1, bus: Number(busIdx), gain_db: 0, enabled: true })),
              { src: 4, bus: 2, gain_db: 0, enabled: assignedApps[4]?.to_mic ?? musicToB1 },
              ...Object.values(assignedApps)
                .filter((a) => a.slot !== 4)
                .map((a) => ({ src: a.slot, bus: 2, gain_db: 0, enabled: a.to_mic })),
            ],
            source_bindings: [
              {
                index: 0,
                kind: 1,
                device_id: selectedMicId,
                pid: 0,
                active: micMode === 'ok' && !standby,
                diagnostic: micMode === 'access_denied' ? 'mic_access_denied' : '',
                device_lost: false,
              },
            ],
            mic_chain: {
              hpf_enabled: true,
              hpf_hz: 80,
              rnnoise_enabled: voiceClarity,
              gate_enabled: true,
              gate_open_db: -45,
              gate_close_db: -50,
              comp_enabled: true,
              comp_threshold_db: -18,
              comp_ratio: 3,
              comp_makeup_db: 0,
              limiter_enabled: true,
              limiter_ceiling_db: -1,
            },
          },
        };
      }

      if (cmd === 'ListDevices') {
        const list =
          params.get('mockCable') === '0'
            ? devices.filter((d) => !d.id.includes('cable'))
            : devices;
        return { ok: true, data: { devices: list } };
      }

      if (cmd === 'ListSessions') {
        return {
          ok: true,
          data: {
            sessions:
              params.get('mockEmptyApps') === '1'
                ? []
                : sessions.map((s) => ({
                    ...s,
                    endpoint_id: buses[0].device_id || initialA1DeviceId,
                    channel: appChannels[s.pid] ?? -1,
                  })),
          },
        };
      }

      if (cmd === 'ListPresets') {
        return { ok: true, data: { presets: [...presetList] } };
      }

      if (cmd === 'SavePreset') {
        if (typeof args.name === 'string' && args.name.trim()) {
          const clean = args.name.trim();
          if (!presetList.includes(clean)) presetList.push(clean);
          activePreset = clean;
          stateGen++;
        }
        return { ok: true, data: {} };
      }

      if (cmd === 'SetMute') {
        const muted = Boolean(args.muted);
        if (args.target === 'source' && typeof args.index === 'number') {
          if (args.index === 0) micMuted = muted;
          if (args.index === 4) musicMuted = muted;
          sourceMutes[args.index] = muted;
          if (assignedApps[args.index]) {
            assignedApps[args.index].muted = muted;
          }
        } else if (args.target === 'bus' && typeof args.index === 'number') {
          const b = buses[args.index];
          if (!b) return { ok: false, error: 'invalid_bus' };
          b.muted = muted;
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetChannelGain') {
        if (typeof args.ch === 'number' && typeof args.db === 'number') {
          const db = clamp(args.db, -60, 12);
          sourceGains[args.ch] = db;
          if (args.ch === 4) musicGainDb = db;
          if (assignedApps[args.ch]) {
            assignedApps[args.ch].gain_db = db;
          }
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetRoute') {
        if (args.src === 0 && args.bus === 0) micToHeadphones = Boolean(args.enabled);
        if (args.src === 1 && typeof args.bus === 'number' && args.bus >= 0 && args.bus < 16) {
          systemRoutes[args.bus] = Boolean(args.enabled);
        }
        if (args.src === 4 && args.bus === 2) musicToB1 = Boolean(args.enabled);
        if (typeof args.src === 'number' && args.bus === 2 && assignedApps[args.src]) {
          assignedApps[args.src].to_mic = Boolean(args.enabled);
        }
        if (args.src === 3 && args.bus === 2 && args.enabled) {
          return { ok: false, error: 'mix_minus_violation' };
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetMicChain') {
        if (typeof args.rnnoise_enabled === 'boolean') voiceClarity = args.rnnoise_enabled;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetSourceDevice') {
        if (args.ch === 0 && typeof args.device_id === 'string') {
          if (args.device_id.includes('cable-out')) return { ok: false, error: 'loop_detected' };
          selectedMicId = args.device_id;
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetBusDevice') {
        const busIdx = typeof args.bus === 'number' ? args.bus : -1;
        if (busIdx < 0 || busIdx >= 16) return { ok: false, error: 'invalid_bus' };
        if (typeof args.device_id === 'string') {
          buses[busIdx].device_id = args.device_id;
          if (args.device_id.length > 0) {
            buses[busIdx].active = true;
          } else if (busIdx !== 0 && busIdx !== 2) {
            buses[busIdx].active = false;
          }
        }
        stateGen++;
        return { ok: true, data: { bus: busIdx, device_id: buses[busIdx].device_id } };
      }

      if (cmd === 'AddPhysicalOutput') {
        const deviceId = typeof args.device_id === 'string' ? args.device_id.trim() : '';
        if (!deviceId) return { ok: false, error: 'invalid_args' };

        let targetBus = buses.find((b) => b.is_physical && b.active && b.device_id === deviceId);
        if (!targetBus) {
          for (const slot of PHYSICAL_BUS_ORDER) {
            if (!buses[slot].active || !buses[slot].device_id) {
              targetBus = buses[slot];
              break;
            }
          }
        }
        if (!targetBus) return { ok: false, error: 'no_free_physical_bus' };

        targetBus.device_id = deviceId;
        targetBus.active = true;
        if (typeof args.gain_db === 'number') targetBus.gain_db = clamp(args.gain_db, -60, 12);
        if (typeof args.delay_ms === 'number') targetBus.delay_ms = clamp(args.delay_ms, 0, 500);
        if (typeof args.linked_to_master === 'boolean') {
          targetBus.linked_to_master = args.linked_to_master;
        }
        if (typeof args.mirror_source_bus === 'number') {
          targetBus.mirror_source_bus = args.mirror_source_bus;
        } else if (targetBus.index !== 0 && args.mirror_system !== false) {
          systemRoutes[targetBus.index] = true;
        }
        if (args.mirror_system === true) {
          systemRoutes[targetBus.index] = true;
        }
        stateGen++;
        return { ok: true, data: { bus: targetBus.index, device_id: targetBus.device_id } };
      }

      if (cmd === 'RemovePhysicalOutput') {
        let targetBus: MockBusRecord | undefined;
        if (typeof args.bus === 'number') {
          const candidate = buses[args.bus];
          if (!candidate || !candidate.is_physical) return { ok: false, error: 'invalid_bus' };
          targetBus = candidate;
        } else if (typeof args.device_id === 'string' && args.device_id.trim()) {
          targetBus = buses.find((b) => b.is_physical && b.device_id === args.device_id);
        }
        if (!targetBus) return { ok: false, error: 'not_found' };

        targetBus.active = false;
        targetBus.device_id = '';
        targetBus.gain_db = 0;
        targetBus.delay_ms = 0;
        targetBus.muted = false;
        targetBus.mirror_source_bus = -1;
        targetBus.linked_to_master = true;
        delete systemRoutes[targetBus.index];
        stateGen++;
        return { ok: true, data: { bus: targetBus.index } };
      }

      if (cmd === 'SetBusGain') {
        const busIdx = typeof args.bus === 'number' ? args.bus : -1;
        if (busIdx < 0 || busIdx >= 16 || typeof args.db !== 'number') {
          return { ok: false, error: 'invalid_bus' };
        }
        buses[busIdx].gain_db = clamp(args.db, -60, 12);
        stateGen++;
        return { ok: true, data: { bus: busIdx, gain_db: buses[busIdx].gain_db } };
      }

      if (cmd === 'SetBusDelay') {
        const busIdx = typeof args.bus === 'number' ? args.bus : -1;
        if (busIdx < 0 || busIdx >= 16 || typeof args.ms !== 'number') {
          return { ok: false, error: 'invalid_bus' };
        }
        buses[busIdx].delay_ms = clamp(args.ms, 0, 500);
        stateGen++;
        return { ok: true, data: { bus: busIdx, delay_ms: buses[busIdx].delay_ms } };
      }

      if (cmd === 'SetBusConfig') {
        const busIdx = typeof args.bus === 'number' ? args.bus : -1;
        if (busIdx < 0 || busIdx >= 16) return { ok: false, error: 'invalid_bus' };
        if (typeof args.mirror_source_bus === 'number') {
          if (busIdx === 2 && args.mirror_source_bus >= 0) {
            return { ok: false, error: 'mix_minus_violation' };
          }
          buses[busIdx].mirror_source_bus = args.mirror_source_bus;
        }
        if (typeof args.linked_to_master === 'boolean') {
          buses[busIdx].linked_to_master = args.linked_to_master;
        }
        if (typeof args.active === 'boolean') {
          buses[busIdx].active = args.active;
        }
        stateGen++;
        return { ok: true, data: { bus: busIdx } };
      }

      if (cmd === 'SetPhysicalMaster') {
        if (typeof args.db === 'number') {
          physicalMaster.gain_db = clamp(args.db, -60, 12);
        }
        if (typeof args.muted === 'boolean') {
          physicalMaster.muted = args.muted;
        }
        stateGen++;
        return {
          ok: true,
          data: { gain_db: physicalMaster.gain_db, muted: physicalMaster.muted },
        };
      }

      if (cmd === 'SetDeviceOsVolume') {
        const devId = typeof args.device_id === 'string' ? args.device_id : '';
        if (!devId) return { ok: false, error: 'invalid_args' };
        const dev = devices.find((d) => d.id === devId || d.name === devId) as
          | ({ id: string; os_volume?: number; os_muted?: boolean })
          | undefined;
        if (!dev) return { ok: false, error: 'os_volume_set_failed' };
        if (typeof args.volume === 'number') {
          dev.os_volume = clamp(args.volume, 0, 1);
        }
        if (typeof args.muted === 'boolean') {
          dev.os_muted = args.muted;
        }
        stateGen++;
        return {
          ok: true,
          data: {
            device_id: devId,
            ...(typeof args.volume === 'number' ? { volume: dev.os_volume } : {}),
            ...(typeof args.muted === 'boolean' ? { muted: dev.os_muted } : {}),
          },
        };
      }

      if (cmd === 'SetDucking') {
        if (typeof args.enabled === 'boolean') autoDuckEnabled = args.enabled;
        if (typeof args.depth_db === 'number') autoDuckDb = args.depth_db;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetMusicBalance') {
        if (typeof args.balance === 'number') musicBalance = args.balance;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'PlayTestTone') {
        return { ok: true, data: {} };
      }

      if (cmd === 'RunSetupMusicTest') {
        if (params.get('mockCable') === '0') {
          return { ok: false, error: 'no_virtual_cable', data: { passed: false, error: 'no_virtual_cable' } };
        }
        if (badFormatMode) {
          return {
            ok: false,
            error: 'stereo_channel_mismatch',
            data: { passed: false, stereo_ok: false, clipped: false, error: 'stereo_channel_mismatch' },
          };
        }
        return {
          ok: true,
          data: { passed: true, loopback_verified: true, clipped: false, stereo_ok: true, rms_db: -18.2 },
        };
      }

      if (cmd === 'CheckCableStatus') {
        const b1DeviceId = buses[2].device_id;
        return {
          ok: true,
          data: {
            has_cable_input: params.get('mockCable') !== '0',
            has_cable_output: params.get('mockCable') !== '0',
            has_16ch_cable: cable16chMode,
            using_16ch_cable: b1DeviceId === '{mock-cable-16ch}',
            cable_input_id: '{mock-vbcable-in}',
            cable_output_name: 'CABLE Output (VB-Audio Virtual Cable)',
            device_rate: badFormatMode ? 44100 : 48000,
            device_channels: badFormatMode ? 1 : 2,
            device_bits: badFormatMode ? 16 : 24,
            enhancements_enabled: badFormatMode,
            format_ok:
              params.get('mockCable') !== '0' &&
              !badFormatMode &&
              b1DeviceId !== '{mock-cable-16ch}',
          },
        };
      }

      if (cmd === 'AssignApp') {
        if (typeof args.pid === 'number' && typeof args.channel === 'number') {
          appChannels[args.pid] = args.channel;
          const sess = sessions.find((s) => s.pid === args.pid);
          assignedApps[args.channel] = {
            slot: args.channel,
            pid: args.pid,
            exe: typeof args.exe === 'string' ? args.exe : (sess?.name ?? ''),
            display_name:
              typeof args.display_name === 'string' ? args.display_name : (sess?.display_name ?? ''),
            gain_db: args.channel === 4 ? musicGainDb : 0,
            muted: false,
            to_mic: args.channel === 4 ? musicToB1 : false,
          };
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SendAppToMic') {
        const enabled = Boolean(args.enabled);
        const pid = typeof args.pid === 'number' ? args.pid : 0;
        if (enabled) {
          if (pid <= 0) return { ok: false, error: 'invalid_args' };
          let slot = Object.values(assignedApps).find((a) => a.slot >= 4 && a.pid === pid)?.slot ?? -1;
          if (slot < 0) {
            for (let s = 4; s < 12; s++) {
              if (!assignedApps[s]) {
                slot = s;
                break;
              }
            }
          }
          if (slot < 0) return { ok: false, error: 'all app-to-mic slots in use' };
          const sess = sessions.find((s) => s.pid === pid);
          const prev = assignedApps[slot];
          const gainDb = typeof args.gain_db === 'number' ? args.gain_db : (prev?.gain_db ?? 0);
          assignedApps[slot] = {
            slot,
            pid,
            exe: typeof args.exe === 'string' ? args.exe : (prev?.exe || sess?.name || ''),
            display_name:
              typeof args.display_name === 'string'
                ? args.display_name
                : (prev?.display_name || sess?.display_name || ''),
            gain_db: gainDb,
            muted: false,
            to_mic: true,
          };
          appChannels[pid] = slot;
          if (slot === 4) {
            musicToB1 = true;
            musicGainDb = gainDb;
          }
          stateGen++;
          return { ok: true, data: { slot, pid, enabled: true, bus: 2 } };
        }

        let slot =
          Object.values(assignedApps).find((a) => a.slot >= 4 && pid > 0 && a.pid === pid)?.slot ??
          -1;
        if (slot < 0 && typeof args.slot === 'number' && args.slot >= 4 && assignedApps[args.slot]) {
          slot = args.slot;
        }
        if (slot < 0) {
          return { ok: true, data: { enabled: false, pid, slot: -1 } };
        }
        const clearedPid = pid > 0 ? pid : assignedApps[slot].pid;
        delete appChannels[assignedApps[slot].pid];
        delete assignedApps[slot];
        if (slot === 4) musicToB1 = false;
        stateGen++;
        return { ok: true, data: { slot, pid: clearedPid, enabled: false } };
      }

      if (cmd === 'UnassignApp') {
        if (typeof args.channel === 'number') {
          if (args.channel < 1 || args.channel >= 12) return { ok: false, error: 'invalid_source' };
          const prev = assignedApps[args.channel];
          if (prev) {
            delete appChannels[prev.pid];
            delete assignedApps[args.channel];
          }
          if (args.channel === 4) musicToB1 = false;
          stateGen++;
          return { ok: true, data: { channel: args.channel, pid: prev?.pid ?? 0, unassigned: true } };
        }
        if (typeof args.pid === 'number') {
          let firstSlot = -1;
          let count = 0;
          for (const entry of Object.values(assignedApps)) {
            if (entry.slot >= 1 && entry.pid === args.pid) {
              if (firstSlot < 0) firstSlot = entry.slot;
              delete appChannels[entry.pid];
              delete assignedApps[entry.slot];
              if (entry.slot === 4) musicToB1 = false;
              count++;
            }
          }
          if (count > 0) stateGen++;
          return {
            ok: true,
            data: { pid: args.pid, channel: firstSlot, unassigned: count > 0, unassigned_count: count },
          };
        }
        return { ok: false, error: 'invalid_args' };
      }

      if (cmd === 'StopAllAppToMic') {
        let stoppedCount = 0;
        for (let s = 4; s < 12; s++) {
          if (assignedApps[s]?.to_mic) {
            delete appChannels[assignedApps[s].pid];
            delete assignedApps[s];
            if (s === 4) musicToB1 = false;
            stoppedCount++;
          }
        }
        if (stoppedCount > 0) stateGen++;
        return { ok: true, data: { stopped_count: stoppedCount } };
      }

      if (cmd === 'LoadPreset') {
        if (typeof args.name === 'string') activePreset = args.name;
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'BackToNormal') {
        standby = true;
        micMuted = false;
        musicMuted = false;
        stateGen++;
        return { ok: true, data: { standby: true } };
      }

      if (cmd === 'TurnBanixOn') {
        standby = false;
        stateGen++;
        return { ok: true, data: { standby: false } };
      }

      return { ok: true, data: {} };
    },
    async sendAppToMic(args: SendAppToMicArgs) {
      return await this.sendCommand('SendAppToMic', args as unknown as Record<string, unknown>);
    },
    async unassignApp(args: UnassignAppArgs) {
      return await this.sendCommand('UnassignApp', args as unknown as Record<string, unknown>);
    },
    async stopAllAppToMic() {
      return await this.sendCommand('StopAllAppToMic', {});
    },
    async registerHotkey(binding: HotkeyBinding) {
      registeredHotkeys.set(String(binding.id), { ...binding, id: String(binding.id) });
    },
    async unregisterHotkey(id: string) {
      registeredHotkeys.delete(id);
    },
    async listHotkeys() {
      return Array.from(registeredHotkeys.values());
    },
    async startEngine() {
      offlineMode = false;
      return { ok: true };
    },
    async openMicPrivacySettings() {},
    async openExternalUrl() {},
    async toggleFullscreen() {
      return false;
    },
    async isFullscreen() {
      return false;
    },
    async getDiagnostics() {
      return JSON.stringify(
        {
          mock: true,
          standby,
          micMode,
          btMode,
          activePhysicalBuses: buses.filter((b) => b.is_physical && b.active).map((b) => b.index),
        },
        null,
        2,
      );
    },
  };

  const getMeters = (): MetersSnapshot => {
    seq++;
    const elapsed = (Date.now() - startMs) / 1000;
    const isSilentMock = params.get('mockSilent') === '1' || micMode !== 'ok' || standby;
    const rawLevel = isSilentMock
      ? 0
      : Math.max(0.02, 0.28 + 0.14 * Math.sin(elapsed * 3.1) * Math.cos(elapsed * 1.4));

    for (let i = 0; i < 32; i++) {
      const fDist = Math.abs(i - 10) / 10;
      const harmonic = 0.86 + 0.14 * Math.sin(elapsed * 6.2 + i * 0.45);
      micBands[i] = isSilentMock ? 0 : Math.max(0, rawLevel * harmonic * (1 - fDist * 0.62));
    }

    const sourcePeak = Array(12).fill(0);
    const sourceRms = Array(12).fill(0);

    // Slot 0: Mic
    const micOut = micMuted || isSilentMock ? 0 : rawLevel * dbToLinear(sourceGains[0] ?? 0);
    sourcePeak[0] = clamp(micOut, 0, 1);
    sourceRms[0] = clamp(micOut * 0.65, 0, 1);

    // Slot 1: Desktop System playback base signal
    const sysBase = standby || sourceMutes[1]
      ? 0
      : clamp(
          (0.2 + 0.11 * Math.sin(elapsed * 2.4) + 0.05 * Math.cos(elapsed * 5.1)) *
            dbToLinear(sourceGains[1] ?? 0),
          0,
          1,
        );
    sourcePeak[1] = sysBase;
    sourceRms[1] = sysBase * 0.68;

    // Slots 4..11: App-to-Mic sources
    let appToMicMix = 0;
    for (let s = 4; s < 12; s++) {
      const app = assignedApps[s];
      if (!app || standby || app.muted || (s === 4 && musicMuted)) continue;
      const phase = s * 1.37;
      const groove = 0.22 + 0.12 * Math.sin(elapsed * (2.6 + (s % 3) * 0.5) + phase) * Math.cos(elapsed * 1.3 + phase);
      const gainLin = dbToLinear(app.gain_db);
      const peak = clamp(groove * gainLin, 0, 1);
      sourcePeak[s] = peak;
      sourceRms[s] = peak * 0.64;
      if (app.to_mic) {
        appToMicMix = Math.min(1, appToMicMix + peak * 0.72);
      }
    }

    // 16 Bus meters (physical outputs + B1 virtual mic)
    const busPeak = Array(16).fill(0);
    const busRms = Array(16).fill(0);
    const masterGainLin = physicalMaster.muted ? 0 : dbToLinear(physicalMaster.gain_db);

    for (let i = 0; i < 16; i++) {
      const b = buses[i];
      if (!b.active || standby || b.muted) continue;

      const busGainLin = dbToLinear(b.gain_db);
      if (b.is_physical) {
        const linkedScale = b.linked_to_master ? masterGainLin : 1;
        const monitorMix = i === 0 && micToHeadphones ? micOut * 0.45 : 0;
        const busVariation = 0.92 + 0.08 * Math.sin(elapsed * 1.9 + i * 0.8);
        const peak = clamp((sysBase * busVariation + monitorMix) * busGainLin * linkedScale, 0, 1);
        busPeak[i] = peak;
        busRms[i] = peak * 0.66;
      } else if (i === 2) {
        const peak = clamp((micOut * 0.78 + appToMicMix) * busGainLin, 0, 1);
        busPeak[i] = peak;
        busRms[i] = peak * 0.68;
      }
    }

    return {
      connected: !offlineMode,
      seq,
      state_gen: stateGen,
      callbacks: seq * 3,
      xruns: 0,
      vad_prob: isSilentMock ? 0 : 0.85,
      mic_gate_gain: isSilentMock ? 0.001 : 1,
      mic_gr_db: 0,
      mic_raw_level: rawLevel,
      mic_bands: [...micBands],
      source_peak: sourcePeak,
      source_rms: sourceRms,
      bus_peak: busPeak,
      bus_rms: busRms,
      bus_clip_mask: params.get('mockClip') === '1' ? 4 : 0,
      auto_duck_gain: autoDuckEnabled && !isSilentMock && !micMuted ? dbToLinear(autoDuckDb) : 1,
    };
  };

  return {
    transport,
    getMeters,
    dispose: () => {},
  };
}
