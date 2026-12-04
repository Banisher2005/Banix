<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { AudioDevice, MicChainState } from '../lib/ipc';
  import { Icon } from '../lib/icons';
  import VuMeter from './VuMeter.svelte';

  export let micChain: MicChainState;
  export let vadProb = 0;
  export let micPeak = 0;
  export let micRms = 0;
  export let captureDevices: AudioDevice[] = [];
  export let selectedMicDeviceId = '';

  let advancedOpen = false;

  const dispatch = createEventDispatcher<{
    update: MicChainState;
    micDeviceChange: { deviceId: string };
  }>();

  function emitUpdate(patch: Partial<MicChainState>) {
    dispatch('update', { ...micChain, ...patch });
  }
</script>

<section class="panel" aria-label="Microphone processing">
  <div class="top-row">
    <div class="headline">
      <div class="title-line">
        <Icon name="mic" size={16} class="head-icon" />
        <h2>Mic clarity</h2>
        <span class="vad-pill" class:speaking={vadProb >= 0.45}>
          {#if vadProb >= 0.45}
            <Icon name="check" size={11} />
          {/if}
          <span>{vadProb >= 0.45 ? 'Speech detected' : 'Quiet / ready'}</span>
        </span>
      </div>
      <p class="sub">
        Automatically removes keyboard taps, fan hum, and harsh peaks before sending to B1.
      </p>
    </div>

    <div class="actions">
      <label class="clarity-toggle">
        <input
          type="checkbox"
          checked={micChain.rnnoise_enabled}
          on:change={(e) => emitUpdate({ rnnoise_enabled: e.currentTarget.checked })}
        />
        <span>Voice clarity</span>
      </label>

      <button
        type="button"
        class="adv-btn"
        aria-expanded={advancedOpen}
        on:click={() => (advancedOpen = !advancedOpen)}
      >
        <Icon name="settings" size={13} />
        <span>{advancedOpen ? 'Hide advanced' : 'Advanced'}</span>
      </button>
    </div>
  </div>

  <div class="mic-test-row">
    {#if captureDevices.length > 0}
      <select
        class="mic-select"
        aria-label="Microphone input device"
        value={selectedMicDeviceId}
        on:change={(e) => dispatch('micDeviceChange', { deviceId: e.currentTarget.value })}
      >
        <option value="">Default Windows mic</option>
        {#each captureDevices as dev}
          <option value={dev.id}>{dev.name}</option>
        {/each}
      </select>
    {/if}

    <div class="test-meter" data-testid="mic-test-meter">
      <span class="test-label">Mic test level</span>
      <VuMeter peak={micPeak} rms={micRms} orientation="horizontal" />
    </div>
  </div>

  {#if advancedOpen}
    <div class="adv-drawer" data-testid="mic-advanced-drawer">
      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.hpf_enabled}
            on:change={(e) => emitUpdate({ hpf_enabled: e.currentTarget.checked })}
          />
          <span>Rumble cut ({micChain.hpf_hz} Hz)</span>
        </label>
        <input
          class="studio-slider-h"
          type="range"
          min="40"
          max="180"
          step="5"
          value={micChain.hpf_hz}
          aria-label="HPF cutoff Hz"
          on:input={(e) => emitUpdate({ hpf_hz: Number(e.currentTarget.value) })}
        />
        <span class="help">Removes AC hum and desk thuds.</span>
      </div>

      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.gate_enabled}
            on:change={(e) => emitUpdate({ gate_enabled: e.currentTarget.checked })}
          />
          <span>Silence gate ({micChain.gate_open_db.toFixed(0)} dBFS)</span>
        </label>
        <input
          class="studio-slider-h"
          type="range"
          min="-70"
          max="-20"
          step="1"
          value={micChain.gate_open_db}
          aria-label="Gate threshold dB"
          on:input={(e) => {
            const openDb = Number(e.currentTarget.value);
            emitUpdate({ gate_open_db: openDb, gate_close_db: openDb - 5 });
          }}
        />
        <span class="help">Mutes mic when quieter than speech threshold.</span>
      </div>

      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.comp_enabled}
            on:change={(e) => emitUpdate({ comp_enabled: e.currentTarget.checked })}
          />
          <span>Voice leveler ({micChain.comp_ratio.toFixed(1)}:1)</span>
        </label>
        <input
          class="studio-slider-h"
          type="range"
          min="1"
          max="8"
          step="0.5"
          value={micChain.comp_ratio}
          aria-label="Compressor ratio"
          on:input={(e) => emitUpdate({ comp_ratio: Number(e.currentTarget.value) })}
        />
        <span class="help">Keeps whispers and excited calls consistent.</span>
      </div>

      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.limiter_enabled}
            on:change={(e) => emitUpdate({ limiter_enabled: e.currentTarget.checked })}
          />
          <span>Clip protection ({micChain.limiter_ceiling_db.toFixed(1)} dB)</span>
        </label>
        <input
          class="studio-slider-h"
          type="range"
          min="-6"
          max="-0.5"
          step="0.5"
          value={micChain.limiter_ceiling_db}
          aria-label="Limiter ceiling dB"
          on:input={(e) => emitUpdate({ limiter_ceiling_db: Number(e.currentTarget.value) })}
        />
        <span class="help">Stops loud shout distortion cleanly.</span>
      </div>
    </div>
  {/if}
</section>

<style>
  .panel {
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    padding: 14px;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .top-row {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
  }
  .headline {
    display: flex;
    flex-direction: column;
    gap: 2px;
    flex: 1 1 auto;
    min-width: 0;
  }
  .title-line {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .title-line :global(.head-icon) {
    color: var(--accent-primary);
  }
  h2 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .vad-pill {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 11px;
    font-weight: 600;
    padding: 2px 8px;
    border-radius: var(--radius-control);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }
  .vad-pill.speaking {
    background: var(--ok-soft);
    border-color: var(--ok-border);
    color: var(--ok-text);
  }
  .sub {
    margin: 0;
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .actions {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }
  .clarity-toggle {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 12px;
    font-weight: 600;
    color: var(--accent-text);
    background: var(--accent-soft);
    border: 1px solid var(--accent-border);
    padding: 5px 10px;
    border-radius: var(--radius-control);
    cursor: pointer;
  }
  .clarity-toggle input {
    accent-color: var(--accent-primary);
  }
  .adv-btn {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    background: var(--bg-card);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 6px 10px;
    font-size: 11.5px;
    cursor: pointer;
  }
  .adv-btn:hover {
    background: var(--bg-hover);
  }
  .mic-test-row {
    display: flex;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
    width: 100%;
    min-width: 0;
  }
  .mic-select {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 5px 8px;
    font-size: 11.5px;
    max-width: 250px;
    min-width: 0;
    flex: 0 1 240px;
  }
  .test-meter {
    flex: 1 1 200px;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 8px;
    overflow: hidden;
  }
  .test-label {
    font-size: 11.5px;
    color: var(--text-secondary);
    white-space: nowrap;
  }
  .adv-drawer {
    display: grid;
    grid-template-columns: 1.1fr 1fr;
    gap: 8px;
    padding-top: 10px;
    border-top: 1px solid var(--border-subtle);
  }
  .param {
    display: flex;
    flex-direction: column;
    gap: 4px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-card);
    padding: 9px 10px;
  }
  .param label {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: 11.5px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .param input[type='checkbox'] {
    accent-color: var(--accent-primary);
  }
  .help {
    font-size: 10.5px;
    color: var(--text-secondary);
  }
  @media (max-width: 680px) {
    .adv-drawer {
      grid-template-columns: 1fr;
    }
  }
</style>
