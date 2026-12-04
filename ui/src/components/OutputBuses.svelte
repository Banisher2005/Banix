<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { BUS_NAMES, type AudioDevice, type BusState } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';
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

  function busIcon(idx: number): IconName {
    if (idx === 0) return 'headphones';
    if (idx === 1) return 'speaker';
    if (idx === 2) return 'mic';
    return 'plug';
  }
</script>

<section class="panel" aria-label="Output buses">
  <div class="card-head">
    <h2>Outputs</h2>
    <span class="hint">Hardware speakers, headphones and virtual mic</span>
  </div>

  <div class="bus-list">
    {#each buses as b}
      {@const missing = isDeviceMissing(b.device_id)}
      <div class="bus-row" class:missing data-testid={`bus-row-${b.index}`}>
        <div class="bus-top">
          <div class="bus-title">
            <Icon name={busIcon(b.index)} size={14} class="bus-icon" />
            <span class="bus-name">{BUS_NAMES[b.index] ?? b.name}</span>
            {#if missing}
              <span class="unplugged-tag" title="Previously assigned output device is disconnected">
                <Icon name="warning" size={11} />
                <span>Unplugged</span>
              </span>
            {/if}
          </div>
          <button
            type="button"
            class="mute-btn"
            class:muted={b.muted}
            on:click={() => dispatch('busMuteToggle', { bus: b.index, muted: !b.muted })}
          >
            <Icon name={b.muted ? 'mute' : 'speaker'} size={12} />
            <span>{b.muted ? 'Muted' : 'Mute'}</span>
          </button>
        </div>

        <select
          class="dev-select"
          aria-label={`${BUS_NAMES[b.index] ?? b.name} device`}
          value={b.device_id}
          on:change={(e) =>
            dispatch('deviceChange', { bus: b.index, deviceId: e.currentTarget.value })}
        >
          <option value="">Default / unassigned</option>
          {#if missing}
            <option value={b.device_id}>Disconnected device (reconnect or pick new)</option>
          {/if}
          {#each renderDevices as dev}
            <option value={dev.id}>{dev.name}</option>
          {/each}
        </select>

        <div class="delay-row">
          <label for={`delay-${b.index}`}>Latency sync: {b.delay_ms.toFixed(1)} ms</label>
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
  .panel {
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    padding: 14px;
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
    font-size: 13.5px;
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
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-card);
    padding: 8px 10px;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .bus-row.missing {
    border-color: var(--accent-border);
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
  .bus-title :global(.bus-icon) {
    color: var(--text-secondary);
  }
  .bus-name {
    font-size: 12px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .unplugged-tag {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 10.5px;
    font-weight: 600;
    padding: 1px 6px;
    border-radius: var(--radius-control);
    background: var(--accent-soft);
    color: var(--accent-text);
  }
  .dev-select {
    width: 100%;
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 5px 8px;
    font-size: 11.5px;
  }
  .mute-btn {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 3px 9px;
    font-size: 11px;
    cursor: pointer;
    flex-shrink: 0;
  }
  .mute-btn:hover {
    background: var(--bg-hover);
  }
  .mute-btn.muted {
    background: var(--danger-soft);
    border-color: var(--danger-border);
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
