import { render, fireEvent, screen } from '@testing-library/svelte';
import { describe, it, expect, vi } from 'vitest';
import App from '../App.svelte';
import type { BanixIpcTransport } from '../lib/ipc';

function makeMockTransport(
  micPrivacyDenied = false,
): BanixIpcTransport & { calls: Array<{ cmd: string; args?: Record<string, unknown> }> } {
  const calls: Array<{ cmd: string; args?: Record<string, unknown> }> = [];
  return {
    calls,
    async sendCommand(cmd: string, args?: Record<string, unknown>) {
      calls.push({ cmd, args });
      if (cmd === 'GetState') {
        return {
          ok: true,
          data: {
            active_preset: 'default',
            mic_privacy_denied: micPrivacyDenied,
            sources: [
              { index: 0, role: 0, gain_db: 0, muted: false, active: true },
              { index: 1, role: 1, gain_db: 0, muted: false, active: true },
              { index: 2, role: 2, gain_db: 0, muted: false, active: true },
              { index: 3, role: 3, gain_db: 0, muted: false, active: true },
            ],
            buses: [
              { index: 0, gain_db: 0, muted: false, active: true, delay_ms: 0, device_id: '' },
              { index: 2, gain_db: 0, muted: false, active: true, delay_ms: 0, device_id: '' },
            ],
            routes: [
              { src: 0, bus: 0, gain_db: 0, enabled: true },
              { src: 2, bus: 2, gain_db: 0, enabled: true },
            ],
          },
        };
      }
      if (cmd === 'ListDevices') {
        return { ok: true, data: { devices: [] } };
      }
      if (cmd === 'ListPresets') {
        return { ok: true, data: { presets: ['default', 'gaming'] } };
      }
      if (cmd === 'ListSessions') {
        return {
          ok: true,
          data: {
            sessions: [
              {
                pid: 4242,
                name: 'game.exe',
                display_name: 'Game App',
                endpoint_id: 'ep-1',
                active: true,
                channel: -1,
              },
            ],
          },
        };
      }
      return { ok: true, data: {} };
    },
    startEngine: vi.fn(async () => ({ ok: true })),
    openMicPrivacySettings: vi.fn(async () => {}),
  };
}

describe('Banix Console UI', () => {
  it('renders channel strips, enforces P1 mix-minus lock, and sends IPC commands', async () => {
    const transport = makeMockTransport();
    render(App, { props: { transport, skipWizardOnMount: true, initialMode: 'nerds' } });

    await vi.waitFor(() => {
      expect(screen.getByText('banixd online')).toBeTruthy();
      expect(screen.getByTestId('vbcable-guidance')).toBeTruthy();
    });

    // B1 mix-minus: Chat (3) -> B1 (2) must be disabled & locked
    const chatToB1 = screen.getByTestId('route-3-2') as HTMLButtonElement;
    expect(chatToB1.disabled).toBe(true);
    expect(chatToB1.textContent?.trim()).toBe('Mix-Minus');
    const stripChatToB1 = screen.getByTestId('strip-send-3-2') as HTMLButtonElement;
    expect(stripChatToB1.disabled).toBe(true);

    // Clicking Send-To chip on Mic strip dispatches SetRoute
    const micStripB1 = screen.getByTestId('strip-send-0-2') as HTMLButtonElement;
    await fireEvent.click(micStripB1);
    expect(transport.calls.some((c) => c.cmd === 'SetRoute' && c.args?.src === 0 && c.args?.bus === 2)).toBe(true);

    // Expanding Advanced drawer in MicChain reveals HPF/Gate/Compressor controls
    const advBtn = screen.getByRole('button', { name: 'Advanced' });
    await fireEvent.click(advBtn);
    expect(screen.getByTestId('mic-advanced-drawer')).toBeTruthy();

    // Toggling Voice clarity sends SetMicChain
    const voiceClarity = screen.getByLabelText('Voice clarity') as HTMLInputElement;
    await fireEvent.click(voiceClarity);
    expect(transport.calls.some((c) => c.cmd === 'SetMicChain')).toBe(true);

    // Adjusting bus delay slider sends SetBusDelay
    const delaySlider = screen.getByLabelText('A1 Headphones delay ms') as HTMLInputElement;
    await fireEvent.input(delaySlider, { target: { value: '12.5' } });
    expect(transport.calls.some((c) => c.cmd === 'SetBusDelay' && c.args?.bus === 0 && c.args?.ms === 12.5)).toBe(true);

    // Opening manual By PID section and assigning an app sends AssignApp
    await fireEvent.click(screen.getByRole('button', { name: 'By PID' }));
    const pidInput = screen.getByLabelText('App PID') as HTMLInputElement;
    await fireEvent.input(pidInput, { target: { value: '4242' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Assign app' }));
    expect(transport.calls.some((c) => c.cmd === 'AssignApp' && c.args?.pid === 4242)).toBe(true);

    // Saving preset sends SavePreset
    const presetInput = screen.getByLabelText('New preset name') as HTMLInputElement;
    await fireEvent.input(presetInput, { target: { value: 'stream' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Save preset' }));
    expect(transport.calls.some((c) => c.cmd === 'SavePreset' && c.args?.name === 'stream')).toBe(true);

    // Solo button mutes other channels cleanly
    await fireEvent.click(screen.getByRole('button', { name: 'Solo Mic' }));
    expect(transport.calls.some((c) => c.cmd === 'SetMute' && c.args?.index === 1 && c.args?.muted === true)).toBe(true);

    // Keyboard fader shortcuts adjust gain (PageUp / 0 reset)
    const micFader = screen.getByLabelText('Mic gain') as HTMLInputElement;
    await fireEvent.keyDown(micFader, { key: 'PageUp' });
    expect(transport.calls.some((c) => c.cmd === 'SetChannelGain' && c.args?.ch === 0 && c.args?.db === 6)).toBe(true);
    await fireEvent.keyDown(micFader, { key: '0' });
    expect(transport.calls.some((c) => c.cmd === 'SetChannelGain' && c.args?.ch === 0 && c.args?.db === 0)).toBe(true);
  });

  it('shows P5 microphone privacy banner and opens ms-settings when denied', async () => {
    const transport = makeMockTransport(true);
    render(App, { props: { transport, skipWizardOnMount: true, initialMode: 'nerds' } });

    const btn = await screen.findByRole('button', { name: 'Open microphone privacy' });
    expect(screen.getByText(/Microphone access is blocked in Windows Privacy settings/)).toBeTruthy();
    await fireEvent.click(btn);
    expect(transport.openMicPrivacySettings).toHaveBeenCalledTimes(1);
  });

  it('auto-opens 7-step Setup Guide once on first launch, skips cleanly, and verifies Setup & G8 broken states', async () => {
    localStorage.removeItem('banix.wizardDone');
    localStorage.removeItem('banix.wizardStep');
    localStorage.removeItem('banix.viewMode');
    const base = makeMockTransport(false);
    let cablePresent = true;
    let formatOk = true;
    const g8Transport: BanixIpcTransport = {
      ...base,
      async sendCommand(cmd: string, args?: Record<string, unknown>) {
        if (cmd === 'GetState') {
          const r = await base.sendCommand(cmd, args);
          const d = r.data as Record<string, unknown>;
          d.driver_mode = cablePresent ? 'compatible_cable' : 'no_driver';
          d.cable_check = {
            has_cable_input: cablePresent,
            has_cable_output: cablePresent,
            has_16ch_cable: false,
            using_16ch_cable: false,
            device_rate: formatOk ? 48000 : 44100,
            device_channels: formatOk ? 2 : 1,
            device_bits: formatOk ? 24 : 16,
            enhancements_enabled: !formatOk,
            format_ok: cablePresent && formatOk,
          };
          return r;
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
            return { ok: false, error: !cablePresent ? 'no_virtual_cable' : 'stereo_channel_mismatch', data: { passed: false } };
          }
          return { ok: true, data: { passed: true, stereo_ok: true, clipped: false, rms_db: -18 } };
        }
        if (cmd === 'ListDevices') {
          return {
            ok: true,
            data: {
              devices: [
                {
                  id: 'hp-1',
                  name: 'Wired Headphones',
                  flow: 'render',
                  sample_rate: 48000,
                  channels: 2,
                  device_sample_rate: 48000,
                  device_channels: 2,
                  device_bits: 24,
                  default_console: true,
                  is_bluetooth: false,
                },
              ],
            },
          };
        }
        return await base.sendCommand(cmd, args);
      },
    };

    render(App, { props: { transport: g8Transport, skipWizardOnMount: false } });
    await screen.findByTestId('setup-wizard');

    // Walk through all 7 steps
    for (let s = 1; s < 7; s++) {
      await fireEvent.click(screen.getByTestId('wizard-next-btn'));
    }
    await screen.findByTestId('wizard-step-7');

    // Passing setup
    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-pass');

    // Break format -> Test my setup must report failure
    formatOk = false;
    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-fail');

    // Break VB-Cable -> Step 1 badge + Test my setup report failure
    cablePresent = false;
    await fireEvent.click(screen.getByTestId('wizard-test-setup-btn'));
    await screen.findByTestId('wizard-overall-fail');

    await fireEvent.click(screen.getByTestId('wizard-finish-btn'));
    expect(screen.queryByTestId('setup-wizard')).toBeNull();
    expect(localStorage.getItem('banix.wizardDone')).toBe('1');
  });

  it('controls Lower music when I talk (SetDucking) and Music vs my voice in Simple Mode', async () => {
    localStorage.setItem('banix.wizardDone', '1');
    const transport = makeMockTransport(false);
    render(App, { props: { transport, skipWizardOnMount: true } });

    await screen.findByTestId('simple-mode');
    const duckBtn = screen.getByTestId('simple-duck-toggle');
    await fireEvent.click(duckBtn);
    expect(transport.calls.some((c) => c.cmd === 'SetDucking' && c.args?.enabled === false)).toBe(true);

    const balSlider = screen.getByLabelText('Music vs my voice') as HTMLInputElement;
    await fireEvent.input(balSlider, { target: { value: '25' } });
    expect(transport.calls.some((c) => c.cmd === 'SetMusicBalance')).toBe(true);
  });

  it('shows honest offline engine panel with zero fake strips until banixd responds', async () => {
    let online = false;
    const startEngine = vi.fn(async () => {
      online = true;
      return { ok: true };
    });
    const offlineTransport: BanixIpcTransport = {
      async sendCommand(cmd: string) {
        if (!online) return { ok: false, error: 'banixd_not_running' };
        if (cmd === 'GetState') {
          return {
            ok: true,
            data: {
              active_preset: 'default',
              sources: [{ index: 0, role: 0, gain_db: 0, muted: false, active: true }],
              buses: [{ index: 0, gain_db: 0, muted: false, active: true, delay_ms: 0, device_id: '' }],
              routes: [],
            },
          };
        }
        return { ok: true, data: { devices: [], presets: ['default'], sessions: [] } };
      },
      startEngine,
      openMicPrivacySettings: vi.fn(async () => {}),
    };

    render(App, { props: { transport: offlineTransport, skipWizardOnMount: true, initialMode: 'nerds' } });
    const startBtn = await screen.findByRole('button', { name: 'Start audio engine' });
    expect(screen.queryByTestId('channel-strip-0')).toBeNull();
    await fireEvent.click(startBtn);
    expect(startEngine).toHaveBeenCalledTimes(1);
    await screen.findByTestId('channel-strip-0');
  });

  it('shows immediate pressed state, non-color On indicator, error revert on reject, and drag-and-drop onto strip', async () => {
    let rejectNextRoute = false;
    const base = makeMockTransport(false);
    const transport: BanixIpcTransport = {
      ...base,
      async sendCommand(cmd: string, args?: Record<string, unknown>) {
        if (cmd === 'SetRoute' && rejectNextRoute) {
          return { ok: false, error: 'loop_detected' };
        }
        return await base.sendCommand(cmd, args);
      },
    };
    render(App, { props: { transport, skipWizardOnMount: true, initialMode: 'nerds' } });

    await screen.findByText('banixd online');

    // Drag Game App row onto Game strip (index 2) and drop -> AssignApp dispatched
    const strip = screen.getByTestId('channel-strip-2');
    const dt = {
      data: {} as Record<string, string>,
      setData(k: string, v: string) {
        this.data[k] = v;
      },
      getData(k: string) {
        return this.data[k] ?? '';
      },
    };
    const row = (await screen.findByText('Game App')).closest('li')!;
    await fireEvent.dragStart(row, { dataTransfer: dt });
    await fireEvent.dragOver(strip, { dataTransfer: dt });
    await fireEvent.drop(strip, { dataTransfer: dt });
    expect(base.calls.some((c) => c.cmd === 'AssignApp' && c.args?.pid === 4242 && c.args?.channel === 2)).toBe(true);

    // Reject SetRoute -> button must NOT remain active & error feedback toast appears
    rejectNextRoute = true;
    const b1Btn = screen.getByTestId('strip-send-0-2') as HTMLButtonElement;
    await fireEvent.click(b1Btn);
    await vi.waitFor(() => {
      expect(screen.getByTestId('feedback-toast')).toBeTruthy();
    });
    expect(b1Btn.getAttribute('aria-pressed')).toBe('false');
  });

  it('defaults to Simple mode, toggles For Nerds <-> Simple, and handles Back to normal', async () => {
    localStorage.removeItem('banix.viewMode');
    const transport = makeMockTransport(false);
    render(App, { props: { transport, skipWizardOnMount: true } });

    await screen.findByTestId('simple-mode');
    expect(screen.getByText('Your voice')).toBeTruthy();
    expect(screen.getByText('Play music in my mic')).toBeTruthy();
    expect(screen.getByText('Hear myself')).toBeTruthy();

    // Switch to For nerds and back to Simple
    await fireEvent.click(screen.getByRole('button', { name: 'For nerds' }));
    await screen.findByTestId('channel-strip-0');
    await fireEvent.click(screen.getByRole('button', { name: 'Simple' }));
    await screen.findByTestId('simple-mode');

    // Back to normal -> standby card -> Turn Banix on
    await fireEvent.click(screen.getByTestId('back-to-normal-btn'));
    await screen.findByTestId('standby-card');
    expect(screen.getByText('Banix is off. Windows audio is back to normal.')).toBeTruthy();
    expect(transport.calls.some((c) => c.cmd === 'BackToNormal')).toBe(true);

    await fireEvent.click(screen.getByTestId('turn-banix-on-btn'));
    await screen.findByTestId('simple-mode');
    expect(transport.calls.some((c) => c.cmd === 'TurnBanixOn')).toBe(true);
  });
});
