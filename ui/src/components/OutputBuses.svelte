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
</script>

<section class="card" aria-label="Output buses">
  <div class="card-head">
    <h2>Output Buses</h2>
    <span class="hint">Per-bus latency sync delay (0–100 ms)</span>
  </div>

  <div class="bus-list">
    {#each buses as b}
      <div class="bus-row" data-testid={`bus-row-${b.index}`}>
        <div class="bus-top">
          <span class="bus-name">{BUS_NAMES[b.index] ?? b.name}</span>
          <div class="bus-controls">
            <select
              aria-label={`${BUS_NAMES[b.index] ?? b.name} device`}
              value={b.device_id}
              on:change={(e) =>
                dispatch('deviceChange', { bus: b.index, deviceId: e.currentTarget.value })}
            >
              <option value="">Default / Unassigned</option>
              {#each renderDevices as dev}
                <option value={dev.id}>{dev.name}</option>
              {/each}
            </select>

            <button
              type="button"
              class="mute-btn"
              class:muted={b.muted}
              on:click={() => dispatch('busMuteToggle', { bus: b.index, muted: !b.muted })}
            >
              {b.muted ? 'Muted' : 'Mute'}
            </button>
          </div>
        </div>

        <div class="delay-row">
          <label for={`delay-${b.index}`}>Delay {b.delay_ms.toFixed(1)} ms</label>
          <input
            id={`delay-${b.index}`}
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
    background: #171a20;
    border: 1px solid #232832;
    border-radius: 6px;
    padding: 12px;
  }
  .card-head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 10px;
  }
  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .hint {
    font-size: 11px;
    color: #8b93a6;
  }
  .bus-list {
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .bus-row {
    display: flex;
    flex-direction: column;
    gap: 6px;
    padding: 8px;
    border-radius: 4px;
    background: #101216;
    border: 1px solid #232832;
  }
  .bus-top {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
  }
  .bus-name {
    font-size: 13px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .bus-controls {
    display: flex;
    gap: 6px;
    align-items: center;
  }
  select {
    background: #171a20;
    color: #c8cfdd;
    border: 1px solid #2c3340;
    border-radius: 4px;
    padding: 3px 6px;
    font-size: 12px;
    max-width: 190px;
  }
  .mute-btn {
    padding: 4px 8px;
    border-radius: 4px;
    border: 1px solid #2c3340;
    background: #1f242d;
    color: #c8cfdd;
    font-size: 11px;
    cursor: pointer;
  }
  .mute-btn.muted {
    background: #4c1d28;
    border-color: #f43f5e;
    color: #ffe4e8;
  }
  .delay-row {
    display: flex;
    align-items: center;
    gap: 10px;
    font-size: 11px;
    color: #8b93a6;
    font-variant-numeric: tabular-nums;
  }
  .delay-row input[type='range'] {
    flex: 1;
    accent-color: #3b82f6;
  }
</style>
