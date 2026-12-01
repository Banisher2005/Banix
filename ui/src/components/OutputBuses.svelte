<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { BUS_NAMES, type AudioDevice, type BusState } from '../lib/ipc';
  import VuMeter from './VuMeter.svelte';

  export let buses: BusState[] = [];
  export let renderDevices: AudioDevice[] = [];
  export let busPeaks: number[] = [0, 0, 0, 0];
  export let busRms: number[] = [0, 0, 0, 0];

  const dispatch = createEventDispatcher<{
    delayChange: { bus: number; ms: number };
    deviceChange: { bus: number; deviceId: string };
    busMuteToggle: { bus: number; muted: boolean };
  }>();

  function isDeviceMissing(deviceId: string): boolean {
    if (!deviceId || deviceId === 'none') return false;
    return !renderDevices.some((d) => d.id === deviceId || d.name === deviceId);
  }
</script>

<section class="card" aria-label="Output buses">
  <div class="card-head">
    <h2>Outputs</h2>
    <span class="hint">Hardware speakers, headphones & virtual mic</span>
  </div>

  <div class="bus-list">
    {#each buses as b}
      {@const missing = isDeviceMissing(b.device_id)}
      <div class="bus-row" class:missing data-testid={`bus-row-${b.index}`}>
        <div class="bus-top">
          <div class="bus-title">
            <span class="bus-name">{BUS_NAMES[b.index] ?? b.name}</span>
            {#if missing}
              <span class="unplugged-tag" title="Previously assigned output device is disconnected">
                Unplugged
              </span>
            {/if}
          </div>
          <button
            type="button"
            class="mute-btn"
            class:muted={b.muted}
            on:click={() => dispatch('busMuteToggle', { bus: b.index, muted: !b.muted })}
          >
            {b.muted ? 'Muted' : 'Mute'}
          </button>
        </div>

        <select
          class="dev-select"
          aria-label={`${BUS_NAMES[b.index] ?? b.name} device`}
          value={b.device_id}
          on:change={(e) =>
            dispatch('deviceChange', { bus: b.index, deviceId: e.currentTarget.value })}
        >
          <option value="">Default / Unassigned</option>
          {#if missing}
            <option value={b.device_id}>Disconnected device (reconnect or pick new)</option>
          {/if}
          {#each renderDevices as dev}
            <option value={dev.id}>{dev.name}</option>
          {/each}
        </select>

        <div class="delay-row">
          <label for={`delay-${b.index}`}>Latency Sync: {b.delay_ms.toFixed(1)} ms</label>
          <input
            id={`delay-${b.index}`}
            class="studio-slider-h"
            type="range"
            min="0"
            max="100"
            step="0.5"
            value={b.delay_ms}
            aria-label={`${BUS_NAMES[b.index] ?? b.name} delay ms`}
            on:input={(e) =>
              dispatch('delayChange', { bus: b.index, ms: Number(e.currentTarget.value) })}
          />
        </div>

        <VuMeter
          peak={busPeaks[b.index] ?? 0}
          rms={busRms[b.index] ?? 0}
          orientation="horizontal"
        />
      </div>
    {/each}
  </div>
</section>

<style>
  .card {
    background: var(--bg-surface);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    padding: 12px;
  }
  .card-head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    gap: 8px;
    margin-bottom: 10px;
  }
  h2 {
    margin: 0;
    font-size: 13px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .hint {
    font-size: 11px;
    color: var(--text-secondary);
  }
  .bus-list {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }
  .bus-row {
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    padding: 8px 10px;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .bus-row.missing {
    border-color: var(--warn);
  }
  .bus-top {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }
  .bus-title {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }
  .bus-name {
    font-size: 12px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .unplugged-tag {
    font-size: 10px;
    font-weight: 600;
    padding: 1px 6px;
    border-radius: var(--radius-sm);
    background: var(--warn-soft);
    color: var(--warn-text);
  }
  .dev-select {
    width: 100%;
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 4px 8px;
    font-size: 11.5px;
  }
  .mute-btn {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 3px 9px;
    font-size: 11px;
    cursor: pointer;
    flex-shrink: 0;
  }
  .mute-btn.muted {
    background: var(--danger-soft);
    border-color: var(--danger);
    color: var(--danger-text);
  }
  .delay-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    font-size: 11px;
    color: var(--text-secondary);
    font-variant-numeric: tabular-nums;
  }
  .delay-row input {
    width: 110px;
  }
</style>
