<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { MicChainState } from '../lib/ipc';

  export let micChain: MicChainState;
  export let vadProb = 0;

  let advancedOpen = false;

  const dispatch = createEventDispatcher<{
    update: MicChainState;
  }>();

  function emitUpdate(patch: Partial<MicChainState>) {
    dispatch('update', { ...micChain, ...patch });
  }
</script>

<section class="card" aria-label="Microphone processing">
  <div class="top-row">
    <div>
      <h2>Microphone DSP</h2>
      <span class="sub">
        80 Hz HPF, RNNoise, gate, compressor, limiter · VAD {(vadProb * 100).toFixed(0)}%
      </span>
    </div>

    <div class="actions">
      <label class="clarity-toggle">
        <input
          type="checkbox"
          checked={micChain.rnnoise_enabled}
          on:change={(e) => emitUpdate({ rnnoise_enabled: e.currentTarget.checked })}
        />
        <span>Voice Clarity</span>
      </label>

      <button
        type="button"
        class="adv-btn"
        aria-expanded={advancedOpen}
        on:click={() => (advancedOpen = !advancedOpen)}
      >
        {advancedOpen ? 'Hide Advanced' : 'Advanced'}
      </button>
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
          HPF ({micChain.hpf_hz} Hz)
        </label>
        <input
          type="range"
          min="40"
          max="180"
          step="5"
          value={micChain.hpf_hz}
          aria-label="HPF cutoff Hz"
          on:input={(e) => emitUpdate({ hpf_hz: Number(e.currentTarget.value) })}
        />
      </div>

      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.gate_enabled}
            on:change={(e) => emitUpdate({ gate_enabled: e.currentTarget.checked })}
          />
          Noise Gate ({micChain.gate_open_db.toFixed(0)} dBFS)
        </label>
        <input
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
      </div>

      <div class="param">
        <label>
          <input
            type="checkbox"
            checked={micChain.comp_enabled}
            on:change={(e) => emitUpdate({ comp_enabled: e.currentTarget.checked })}
          />
          Compressor ({micChain.comp_threshold_db.toFixed(0)} dB, {micChain.comp_ratio.toFixed(1)}:1)
        </label>
        <input
          type="range"
          min="-40"
          max="-4"
          step="1"
          value={micChain.comp_threshold_db}
          aria-label="Compressor threshold dB"
          on:input={(e) => emitUpdate({ comp_threshold_db: Number(e.currentTarget.value) })}
        />
        <input
          type="range"
          min="1"
          max="10"
          step="0.5"
          value={micChain.comp_ratio}
          aria-label="Compressor ratio"
          on:input={(e) => emitUpdate({ comp_ratio: Number(e.currentTarget.value) })}
        />
      </div>
    </div>
  {/if}
</section>

<style>
  .card {
    background: #171a20;
    border: 1px solid #232832;
    border-radius: 6px;
    padding: 12px;
  }
  .top-row {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
  }
  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .sub {
    font-size: 11px;
    color: #8b93a6;
    font-variant-numeric: tabular-nums;
  }
  .actions {
    display: flex;
    align-items: center;
    gap: 10px;
  }
  .clarity-toggle {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 13px;
    color: #e6e9ef;
    cursor: pointer;
  }
  .adv-btn {
    padding: 5px 10px;
    border-radius: 4px;
    border: 1px solid #2c3340;
    background: #1f242d;
    color: #c8cfdd;
    font-size: 12px;
    cursor: pointer;
  }
  .adv-drawer {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(190px, 1fr));
    gap: 12px;
    margin-top: 12px;
    padding-top: 12px;
    border-top: 1px solid #232832;
  }
  .param {
    display: flex;
    flex-direction: column;
    gap: 6px;
    font-size: 12px;
    color: #c8cfdd;
  }
  input[type='range'] {
    accent-color: #3b82f6;
  }
</style>
