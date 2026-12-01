<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import { dbToMeterPct, linearToDb } from '../lib/ipc';

  export let peak = 0;
  export let rms = 0;
  export let orientation: 'vertical' | 'horizontal' = 'vertical';

  let smoothPeak = 0;
  let smoothRms = 0;
  let peakHold = 0;
  let peakHoldTs = 0;
  let rafId = 0;

  $: if (peak > smoothPeak) smoothPeak = peak;
  $: if (rms > smoothRms) smoothRms = rms;
  $: if (peak >= peakHold) {
    peakHold = peak;
    peakHoldTs = typeof performance !== 'undefined' ? performance.now() : Date.now();
  }

  onMount(() => {
    const reducedMotion =
      typeof window !== 'undefined' &&
      typeof window.matchMedia === 'function' &&
      window.matchMedia('(prefers-reduced-motion: reduce)').matches;

    if (reducedMotion || typeof requestAnimationFrame !== 'function') return;

    let last = performance.now();
    const tick = (now: number) => {
      const dt = Math.min(0.05, Math.max(0.004, (now - last) / 1000));
      last = now;
      const fall = Math.exp(-dt * 12);
      smoothPeak = peak >= smoothPeak ? peak : smoothPeak * fall + peak * (1 - fall);
      smoothRms = rms >= smoothRms ? rms : smoothRms * fall + rms * (1 - fall);
      if (now - peakHoldTs > 900) {
        peakHold = Math.max(peak, peakHold * Math.exp(-dt * 4));
      }
      rafId = requestAnimationFrame(tick);
    };
    rafId = requestAnimationFrame(tick);
  });

  onDestroy(() => {
    if (rafId && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(rafId);
  });

  $: rawPeakDb = linearToDb(peak);
  $: peakPct = dbToMeterPct(linearToDb(smoothPeak));
  $: rmsPct = dbToMeterPct(linearToDb(smoothRms));
  $: holdPct = dbToMeterPct(linearToDb(peakHold));
  $: clipping = peak >= 0.98;
</script>

<div
  class="vu-meter"
  class:horizontal={orientation === 'horizontal'}
  aria-label="VU Meter"
  data-peak-db={rawPeakDb.toFixed(1)}
>
  <div class="track">
    <div
      class="rms-bar"
      style={orientation === 'vertical' ? `height: ${rmsPct}%` : `width: ${rmsPct}%`}
    ></div>
    <div
      class="peak-bar"
      class:clip={clipping}
      style={orientation === 'vertical' ? `height: ${peakPct}%` : `width: ${peakPct}%`}
    ></div>
    {#if holdPct > 2}
      <div
        class="hold-line"
        class:clip={clipping}
        style={orientation === 'vertical' ? `bottom: calc(${holdPct}% - 1px)` : `left: calc(${holdPct}% - 1px)`}
      ></div>
    {/if}
  </div>
</div>

<style>
  .vu-meter {
    display: flex;
    align-items: stretch;
    width: 10px;
    height: 118px;
    flex-shrink: 0;
  }
  .vu-meter.horizontal {
    width: 100%;
    min-width: 0;
    flex: 1 1 0%;
    height: 8px;
  }
  .track {
    position: relative;
    width: 100%;
    height: 100%;
    background: var(--meter-track);
    border: 1px solid var(--border-subtle);
    border-radius: 3px;
    overflow: hidden;
  }
  .peak-bar,
  .rms-bar {
    position: absolute;
    left: 0;
    bottom: 0;
    width: 100%;
  }
  .horizontal .peak-bar,
  .horizontal .rms-bar {
    top: 0;
    height: 100%;
  }
  .peak-bar {
    background: linear-gradient(to top, #22c55e 0%, #22c55e 75%, #f59e0b 90%, #ef4444 100%);
    opacity: 0.32;
  }
  .horizontal .peak-bar {
    background: linear-gradient(to right, #22c55e 0%, #22c55e 75%, #f59e0b 90%, #ef4444 100%);
  }
  .rms-bar {
    background: linear-gradient(to top, #16a34a 0%, #22c55e 78%, #f59e0b 94%, #ef4444 100%);
    opacity: 0.92;
  }
  .horizontal .rms-bar {
    background: linear-gradient(to right, #16a34a 0%, #22c55e 78%, #f59e0b 94%, #ef4444 100%);
  }
  .hold-line {
    position: absolute;
    left: 0;
    width: 100%;
    height: 2px;
    background: var(--text-primary);
    opacity: 0.85;
  }
  .horizontal .hold-line {
    top: 0;
    width: 2px;
    height: 100%;
  }
  .hold-line.clip,
  .peak-bar.clip {
    background: var(--danger);
    opacity: 1;
  }
</style>
