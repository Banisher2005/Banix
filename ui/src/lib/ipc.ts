export interface SourceState {
  index: number;
  name: string;
  role: number;
  gain_db: number;
  muted: boolean;
  active: boolean;
}

export interface BusState {
  index: number;
  name: string;
  role?: number;
  gain_db: number;
  muted: boolean;
  active: boolean;
  delay_ms: number;
  device_id: string;
  mirror_source_bus?: number;
  linked_to_master?: boolean;
  is_physical?: boolean;
}

export interface RouteEntry {
  src: number;
  bus: number;
  gain_db: number;
  enabled: boolean;
}

export interface MicChainState {
  hpf_enabled: boolean;
  hpf_hz: number;
  rnnoise_enabled: boolean;
  gate_enabled: boolean;
  gate_open_db: number;
  gate_close_db: number;
  comp_enabled: boolean;
  comp_threshold_db: number;
  comp_ratio: number;
  comp_makeup_db: number;
  limiter_enabled: boolean;
  limiter_ceiling_db: number;
}

export interface MetersSnapshot {
  connected: boolean;
  seq: number;
  state_gen?: number;
  callbacks: number;
  xruns: number;
  vad_prob: number;
  mic_gate_gain?: number;
  mic_gr_db?: number;
  mic_raw_level?: number;
  mic_bands?: number[];
  source_peak: number[];
  source_rms: number[];
  bus_peak: number[];
  bus_rms: number[];
  bus_clip_mask?: number;
  auto_duck_gain?: number;
}

export type MicStatusKind =
  | 'ok'
  | 'access_denied'
  | 'in_use'
  | 'no_device'
  | 'muted'
  | 'wrong_default';

export type HotkeyAction =
  | 'mute_mic'
  | 'stop_all_app_to_mic'
  | 'toggle_voice_clarity'
  | 'mute_source'
  | 'mute_bus'
  | 'back_to_normal';

export interface HotkeyBinding {
  id: string | number;
  label: string;
  combo: string;
  action?: HotkeyAction;
  mode?: 'toggle-mute' | 'push-to-play';
  targetKind?: 'source' | 'bus';
  targetIndex?: number;
}

export interface HotkeyTriggeredEvent {
  id: string;
  action: HotkeyAction | string;
  target_index: number;
  combo: string;
}

export interface AppToMicEntry {
  slot: number;
  pid: number;
  exe: string;
  display_name: string;
  gain_db: number;
  muted: boolean;
  to_mic: boolean;
}

export interface SendAppToMicArgs {
  pid: number;
  enabled: boolean;
  gain_db?: number;
  exe?: string;
  display_name?: string;
  slot?: number;
}

export interface UnassignAppArgs {
  pid?: number;
  channel?: number;
}

export interface EngineState {
  active_preset: string;
  standby: boolean;
  state_gen: number;
  auto_duck_enabled: boolean;
  auto_duck_db: number;
  music_balance: number;
  physical_master?: {
    gain_db: number;
    muted: boolean;
  };
  source_devices?: string[];
  app_to_mic?: AppToMicEntry[];
  sources: SourceState[];
  buses: BusState[];
  routes: RouteEntry[];
  mic_chain: MicChainState;
  mic_privacy_denied?: boolean;
  mic_status?: MicStatusKind;
  mic_status_detail?: string;
  mic_os_muted?: boolean;
  mic_default_name?: string;
  driver_mode?: string;
  cable_check?: CableCheckStatus;
  source_bindings?: SourceBindingTelemetry[];
}

export interface AppAssignment {
  pid: number;
  exe: string;
  channel: number;
}

export interface LiveSession {
  pid: number;
  name: string;
  display_name: string;
  endpoint_id: string;
  active: boolean;
  channel: number;
}

export interface SourceBindingTelemetry {
  index: number;
  kind: number;
  device_id: string;
  pid: number;
  active: boolean;
  diagnostic: string;
  device_lost: boolean;
}

export interface AudioDevice {
  id: string;
  name: string;
  flow: 'render' | 'capture';
  sample_rate: number;
  channels: number;
  device_sample_rate?: number;
  device_channels?: number;
  device_bits?: number;
  default_console: boolean;
  enhancements_enabled?: boolean;
  is_bluetooth?: boolean;
  form_factor?: number;
  os_volume?: number;
  os_muted?: boolean;
}

export interface CableCheckStatus {
  has_cable_input: boolean;
  has_cable_output: boolean;
  has_16ch_cable: boolean;
  using_16ch_cable: boolean;
  cable_input_id?: string;
  cable_output_name?: string;
  device_rate: number;
  device_channels: number;
  device_bits: number;
  enhancements_enabled: boolean;
  format_ok: boolean;
}

export const SOURCE_NAMES = [
  'Mic',
  'System',
  'Game',
  'Chat',
  'Media',
  'Aux',
  'Pinned App',
  'Soundboard',
];

export const BUS_NAMES = ['A1 Headphones', 'A2 Speakers', 'B1 Virtual Mic', 'B2 Stream'];

export interface BanixIpcTransport {
  sendCommand(cmd: string, args?: Record<string, unknown>): Promise<Record<string, unknown>>;
  sendAppToMic?(args: SendAppToMicArgs): Promise<Record<string, unknown>>;
  unassignApp?(args: UnassignAppArgs): Promise<Record<string, unknown>>;
  stopAllAppToMic?(): Promise<Record<string, unknown>>;
  registerHotkey?(binding: HotkeyBinding): Promise<void>;
  unregisterHotkey?(id: string): Promise<void>;
  listHotkeys?(): Promise<HotkeyBinding[]>;
  openMicPrivacySettings(): Promise<void>;
  openSoundSettings?(): Promise<void>;
  startEngine?(): Promise<Record<string, unknown>>;
  getDiagnostics?(): Promise<string>;
  exportProblemReport?(): Promise<string>;
  openLogsFolder?(): Promise<void>;
  openExternalUrl?(url: string): Promise<void>;
  getKeepRunning?(): Promise<boolean>;
  setKeepRunning?(enabled: boolean): Promise<void>;
  toggleFullscreen?(): Promise<boolean>;
  isFullscreen?(): Promise<boolean>;
  quitApp?(): Promise<void>;
}

const isTauri = () =>
  typeof window !== 'undefined' &&
  Boolean((window as unknown as Record<string, unknown>).__TAURI_INTERNALS__);

export const tauriTransport: BanixIpcTransport = {
  async sendCommand(cmd: string, args: Record<string, unknown> = {}) {
    if (!isTauri()) {
      return { ok: false, error: 'banixd_not_running' };
    }
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<Record<string, unknown>>('ipc_command', {
      payload: { v: 1, id: String(Date.now()), cmd, ...args },
    });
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
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('register_hotkey', { binding });
  },
  async unregisterHotkey(id: string) {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('unregister_hotkey', { id });
  },
  async listHotkeys() {
    if (!isTauri()) return [];
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<HotkeyBinding[]>('list_hotkeys');
  },
  async startEngine() {
    if (!isTauri()) {
      return { ok: false, error: 'tauri_unavailable' };
    }
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<Record<string, unknown>>('start_engine');
  },
  async openMicPrivacySettings() {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('open_mic_privacy');
  },
  async openSoundSettings() {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('open_sound_settings');
  },
  async getDiagnostics() {
    if (!isTauri()) {
      return JSON.stringify({ error: 'banixd_not_running' }, null, 2);
    }
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<string>('get_diagnostics');
  },
  async exportProblemReport() {
    if (!isTauri()) {
      throw new Error('Desktop app required to export zip bundle.');
    }
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<string>('export_problem_report');
  },
  async openLogsFolder() {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('open_logs_folder');
  },
  async openExternalUrl(url: string) {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('open_external_url', { url });
  },
  async getKeepRunning() {
    if (!isTauri()) return false;
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<boolean>('get_keep_running');
  },
  async setKeepRunning(enabled: boolean) {
    if (!isTauri()) return;
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('set_keep_running', { enabled });
  },
  async toggleFullscreen() {
    if (!isTauri()) return false;
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<boolean>('toggle_fullscreen');
  },
  async isFullscreen() {
    if (!isTauri()) return false;
    const { invoke } = await import('@tauri-apps/api/core');
    return await invoke<boolean>('is_fullscreen');
  },
  async quitApp() {
    if (!isTauri()) return;
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().close();
  },
};

export function createDefaultMeters(): MetersSnapshot {
  return {
    connected: false,
    seq: 0,
    state_gen: 0,
    callbacks: 0,
    xruns: 0,
    vad_prob: 0,
    mic_gate_gain: 1,
    mic_gr_db: 0,
    mic_raw_level: 0,
    mic_bands: Array(32).fill(0),
    source_peak: Array(12).fill(0),
    source_rms: Array(12).fill(0),
    bus_peak: Array(16).fill(0),
    bus_rms: Array(16).fill(0),
    bus_clip_mask: 0,
    auto_duck_gain: 1,
  };
}

export function linearToDb(lin: number): number {
  if (lin <= 1e-5) return -100;
  return 20 * Math.log10(lin);
}

export function dbToMeterPct(db: number): number {
  const clamped = Math.max(-60, Math.min(0, db));
  return ((clamped + 60) / 60) * 100;
}
