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
  let activePreset = 'default';
  let selectedMicId = '{mock-mic-1}';
  let a1DeviceId = unpluggedMode
    ? '{unplugged-usb-dac}'
    : btMode
      ? '{mock-bt-buds}'
      : '{mock-wired-sp}';
  let b1DeviceId = cable16chMode ? '{mock-cable-16ch}' : '{mock-cable-in}';

  const micBands = Array(32).fill(0);
  const startMs = Date.now();

  const devices = [
    {
      id: '{mock-bt-buds}',
      name: 'Headphones (OnePlus Nord Buds 3)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      default_console: btMode,
      is_bluetooth: true,
    },
    {
      id: '{mock-wired-sp}',
      name: 'Speakers (USB Audio)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      default_console: !btMode,
      is_bluetooth: false,
    },
    {
      id: '{mock-cable-in}',
      name: 'CABLE Input (VB-Audio Virtual Cable)',
      flow: 'render',
      sample_rate: 48000,
      channels: 2,
      device_sample_rate: badFormatMode ? 44100 : 48000,
      device_channels: badFormatMode ? 1 : 2,
      device_bits: badFormatMode ? 16 : 24,
      default_console: false,
      enhancements_enabled: badFormatMode,
      is_bluetooth: false,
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
            enhancements_enabled: false,
            is_bluetooth: false,
          },
        ]
      : []),
    {
      id: '{mock-mic-1}',
      name: 'Microphone Array (AMD Audio Device)',
      flow: 'capture',
      sample_rate: 48000,
      channels: 2,
      default_console: true,
      is_bluetooth: false,
    },
    {
      id: '{mock-cable-out}',
      name: 'CABLE Output (VB-Audio Virtual Cable)',
      flow: 'capture',
      sample_rate: 48000,
      channels: 2,
      default_console: false,
      is_bluetooth: false,
    },
  ];

  const sessions = [
    {
      pid: 4242,
      name: 'Spotify.exe',
      display_name: 'Spotify',
      endpoint_id: a1DeviceId,
      active: true,
      channel: 4,
    },
    {
      pid: 7788,
      name: 'brave.exe',
      display_name: 'Brave Browser',
      endpoint_id: a1DeviceId,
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
            mic_privacy_denied: micMode === 'access_denied',
            mic_status: micMode,
            mic_status_detail: micStatusDetail,
            driver_mode: params.get('mockCable') === '0' ? 'no_driver' : 'compatible_cable',
            cable_check: {
              has_cable_input: params.get('mockCable') !== '0',
              has_cable_output: params.get('mockCable') !== '0',
              has_16ch_cable: cable16chMode,
              using_16ch_cable: b1DeviceId === '{mock-cable-16ch}',
              cable_input_id: '{mock-cable-in}',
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
              { index: 0, role: 0, gain_db: 0, muted: micMuted, active: !standby },
              { index: 1, role: 1, gain_db: 0, muted: false, active: false },
              { index: 2, role: 2, gain_db: 0, muted: false, active: false },
              { index: 3, role: 3, gain_db: 0, muted: false, active: false },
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
                gain_db: assignedApps[idx]?.gain_db ?? 0,
                muted: assignedApps[idx]?.muted ?? false,
                active: !standby && Boolean(assignedApps[idx]),
              })),
            ],
            app_to_mic: Object.values(assignedApps).sort((a, b) => a.slot - b.slot),
            buses: [
              { index: 0, gain_db: 0, muted: false, active: !standby, delay_ms: 0, device_id: a1DeviceId },
              { index: 1, gain_db: 0, muted: false, active: false, delay_ms: 0, device_id: '' },
              { index: 2, gain_db: 0, muted: false, active: !standby, delay_ms: 0, device_id: b1DeviceId },
              { index: 3, gain_db: 0, muted: false, active: false, delay_ms: 0, device_id: '' },
            ],
            routes: [
              { src: 0, bus: 0, gain_db: 0, enabled: micToHeadphones },
              { src: 0, bus: 2, gain_db: 0, enabled: true },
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
        const list = params.get('mockCable') === '0' ? devices.filter((d) => !d.id.includes('cable')) : devices;
        return { ok: true, data: { devices: list } };
      }

      if (cmd === 'ListSessions') {
        return {
          ok: true,
          data: {
            sessions:
              params.get('mockEmptyApps') === '1'
                ? []
                : sessions.map((s) => ({ ...s, channel: appChannels[s.pid] ?? -1 })),
          },
        };
      }

      if (cmd === 'ListPresets') {
        return { ok: true, data: { presets: ['default', 'music-in-mic'] } };
      }

      if (cmd === 'SetMute') {
        if (args.target === 'source' && args.index === 0) micMuted = Boolean(args.muted);
        if (args.target === 'source' && args.index === 4) musicMuted = Boolean(args.muted);
        if (args.target === 'source' && typeof args.index === 'number' && assignedApps[args.index]) {
          assignedApps[args.index].muted = Boolean(args.muted);
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetChannelGain') {
        if (args.ch === 4 && typeof args.db === 'number') musicGainDb = args.db;
        if (typeof args.ch === 'number' && typeof args.db === 'number' && assignedApps[args.ch]) {
          assignedApps[args.ch].gain_db = args.db;
        }
        stateGen++;
        return { ok: true, data: {} };
      }

      if (cmd === 'SetRoute') {
        if (args.src === 0 && args.bus === 0) micToHeadphones = Boolean(args.enabled);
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
        if (args.bus === 0 && typeof args.device_id === 'string') a1DeviceId = args.device_id;
        if (args.bus === 2 && typeof args.device_id === 'string') b1DeviceId = args.device_id;
        stateGen++;
        return { ok: true, data: {} };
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
          return { ok: false, error: 'stereo_channel_mismatch', data: { passed: false, stereo_ok: false, clipped: false, error: 'stereo_channel_mismatch' } };
        }
        return {
          ok: true,
          data: { passed: true, loopback_verified: true, clipped: false, stereo_ok: true, rms_db: -18.2 },
        };
      }

      if (cmd === 'CheckCableStatus') {
        return {
          ok: true,
          data: {
            has_cable_input: params.get('mockCable') !== '0',
            has_cable_output: params.get('mockCable') !== '0',
            has_16ch_cable: cable16chMode,
            using_16ch_cable: b1DeviceId === '{mock-cable-16ch}',
            cable_input_id: '{mock-cable-in}',
            cable_output_name: 'CABLE Output (VB-Audio Virtual Cable)',
            device_rate: badFormatMode ? 44100 : 48000,
            device_channels: badFormatMode ? 1 : 2,
            device_bits: badFormatMode ? 16 : 24,
            enhancements_enabled: badFormatMode,
            format_ok: params.get('mockCable') !== '0' && !badFormatMode && b1DeviceId !== '{mock-cable-16ch}',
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
            display_name: typeof args.display_name === 'string' ? args.display_name : (sess?.display_name ?? ''),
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

        let slot = Object.values(assignedApps).find((a) => a.slot >= 4 && pid > 0 && a.pid === pid)?.slot ?? -1;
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
    async getDiagnostics() {
      return JSON.stringify({ mock: true, standby, micMode, btMode }, null, 2);
    },
  };

  const getMeters = (): MetersSnapshot => {
    seq++;
    const elapsed = (Date.now() - startMs) / 1000;
    const isSilentMock = params.get('mockSilent') === '1' || micMode !== 'ok' || standby;
    // When active mock audio is requested (?mock=1 without mockSilent), pulse smoothly around speech bands
    const rawLevel = isSilentMock
      ? 0
      : Math.max(0.02, 0.28 + 0.14 * Math.sin(elapsed * 3.1) * Math.cos(elapsed * 1.4));
    for (let i = 0; i < 32; i++) {
      const fDist = Math.abs(i - 10) / 10;
      micBands[i] = isSilentMock ? 0 : Math.max(0, rawLevel * (1 - fDist * 0.65));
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
      source_peak: [micMuted ? 0 : rawLevel, 0, 0, 0, standby || musicMuted ? 0 : 0.18, 0, 0, 0, 0, 0, 0, 0],
      source_rms: [micMuted ? 0 : rawLevel * 0.65, 0, 0, 0, 0.11, 0, 0, 0, 0, 0, 0, 0],
      bus_peak: [standby ? 0 : 0.15, 0, standby ? 0 : 0.22, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
      bus_rms: [standby ? 0 : 0.1, 0, standby ? 0 : 0.15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
      bus_clip_mask: params.get('mockClip') === '1' ? 4 : 0,
      auto_duck_gain: 1,
    };
  };

  return {
    transport,
    getMeters,
    dispose: () => {},
  };
}
