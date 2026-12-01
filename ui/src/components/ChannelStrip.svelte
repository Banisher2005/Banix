<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import VuMeter from './VuMeter.svelte';

  export let index: number;
  export let name: string;
  export let gainDb = 0;
  export let muted = false;
  export let peak = 0;
  export let rms = 0;

  const dispatch = createEventDispatcher<{
    gainChange: { index: number; db: number };
    muteToggle: { index: number; muted: boolean };
  }>();

  function onInput(e: Event) {
    const val = Number((e.currentTarget as HTMLInputElement).value);
    dispatch('gainChange', { index, db: val });
  }

  function toggleMute() {
    dispatch('muteToggle', { index, muted: !muted });
  }
</script>

<div class="strip" data-testid={`channel-strip-${index}`}>
  <div class="strip-header">
    <span class="name">{name}</span>
    <span class="db">{gainDb > 0 ? `+${gainDb.toFixed(1)}` : gainDb.toFixed(1)} dB</span>
  </div>

  <div class="strip-body">
    <input
      class="fader"
      type="range"
      min="-60"
      max="12"
      step="0.5"
      value={gainDb}
      aria-label={`${name} gain`}
      on:input={onInput}
    />
    <VuMeter {peak} {rms} />
  </div>

  <button
    class="mute-btn"
    class:muted
    type="button"
    aria-pressed={muted}
    on:click={toggleMute}
  >
    {muted ? 'Muted' : 'Mute'}
  </button>
</div>

<style>
  .strip {
    display: flex;
    flex-direction: column;
    gap: 10px;
    padding: 10px;
    background: #171a20;
    border: 1px solid #232832;
    border-radius: 6px;
    min-width: 112px;
  }
  .strip-header {
    display: flex;
    flex-direction: column;
    gap: 2px;
  }
  .name {
    font-size: 13px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .db {
    font-size: 11px;
    font-variant-numeric: tabular-nums;
    color: #8b93a6;
  }
  .strip-body {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }
  .fader {
    writing-mode: vertical-lr;
    direction: rtl;
    height: 112px;
    width: 24px;
    accent-color: #3b82f6;
    cursor: pointer;
  }
  .mute-btn {
    padding: 5px 8px;
    border-radius: 4px;
    border: 1px solid #2c3340;
    background: #1f242d;
    color: #c8cfdd;
    font-size: 12px;
    cursor: pointer;
  }
  .mute-btn.muted {
    background: #4c1d28;
    border-color: #f43f5e;
    color: #ffe4e8;
  }
</style>
