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
      return { ok: true, data: {} };
    },
    openMicPrivacySettings: vi.fn(async () => {}),
  };
}

describe('Banix Console UI', () => {
  it('renders channel strips, enforces P1 mix-minus lock, and sends IPC commands', async () => {
    const transport = makeMockTransport();
    render(App, { props: { transport } });

    await vi.waitFor(() => {
      expect(screen.getByText('banixd online')).toBeTruthy();
      expect(screen.getByTestId('vbcable-guidance')).toBeTruthy();
    });

    // B1 mix-minus: Chat (3) -> B1 (2) must be disabled & locked
    const chatToB1 = screen.getByTestId('route-3-2') as HTMLButtonElement;
    expect(chatToB1.disabled).toBe(true);
    expect(chatToB1.textContent?.trim()).toBe('Mix-Minus');

    // Clicking an allowed route dispatches SetRoute
    const micToB1 = screen.getByTestId('route-0-2') as HTMLButtonElement;
    await fireEvent.click(micToB1);
    expect(transport.calls.some((c) => c.cmd === 'SetRoute' && c.args?.src === 0 && c.args?.bus === 2)).toBe(true);

    // Expanding Advanced drawer in MicChain reveals HPF/Gate/Compressor controls
    const advBtn = screen.getByRole('button', { name: 'Advanced' });
    await fireEvent.click(advBtn);
    expect(screen.getByTestId('mic-advanced-drawer')).toBeTruthy();

    // Toggling Voice Clarity sends SetMicChain
    const voiceClarity = screen.getByLabelText('Voice Clarity') as HTMLInputElement;
    await fireEvent.click(voiceClarity);
    expect(transport.calls.some((c) => c.cmd === 'SetMicChain')).toBe(true);

    // Adjusting bus delay slider sends SetBusDelay
    const delaySlider = screen.getByLabelText('A1 Headphones delay ms') as HTMLInputElement;
    await fireEvent.input(delaySlider, { target: { value: '12.5' } });
    expect(transport.calls.some((c) => c.cmd === 'SetBusDelay' && c.args?.bus === 0 && c.args?.ms === 12.5)).toBe(true);

    // Assigning an app sends AssignApp
    const pidInput = screen.getByLabelText('App PID') as HTMLInputElement;
    await fireEvent.input(pidInput, { target: { value: '4242' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Assign App' }));
    expect(transport.calls.some((c) => c.cmd === 'AssignApp' && c.args?.pid === 4242)).toBe(true);

    // Saving preset sends SavePreset
    const presetInput = screen.getByLabelText('New preset name') as HTMLInputElement;
    await fireEvent.input(presetInput, { target: { value: 'stream' } });
    await fireEvent.click(screen.getByRole('button', { name: 'Save Preset' }));
    expect(transport.calls.some((c) => c.cmd === 'SavePreset' && c.args?.name === 'stream')).toBe(true);
  });

  it('shows P5 microphone privacy banner and opens ms-settings when denied', async () => {
    const transport = makeMockTransport(true);
    render(App, { props: { transport } });

    const btn = await screen.findByRole('button', { name: 'Open Microphone Privacy' });
    expect(screen.getByText('Microphone access was denied by Windows Privacy settings.')).toBeTruthy();
    await fireEvent.click(btn);
    expect(transport.openMicPrivacySettings).toHaveBeenCalledTimes(1);
  });
});
