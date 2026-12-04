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
  let reducedMotion = false;

  $: if (peak > smoothPeak) smoothPeak = peak;
  $: if (rms > smoothRms) smoothRms = rms;
  $: if (peak >= peakHold) {
    peakHold = peak;
    peakHoldTs = typeof performance !== 'undefined' ? performance.now() : Date.now();
  }
  $: if (reducedMotion) {
    smoothPeak = peak;
    smoothRms = rms;
    peakHold = peak;
  }

  onMount(() => {
    reducedMotion =
      typeof window !== 'undefined' &&
      typeof window.matchMedia === 'function' &&
      window.matchMedia('(prefers-reduced-motion: reduce)').matches;

    if (reducedMotion || typeof requestAnimationFrame !== 'function') return;

    let last = performance.now();
    const tick = (now: number) => {
      const dt = Math.min(0.05, Math.max(0.004, (now - last) / 1000));
      last = now;
      // 60 fps exponential ballistics (instant attack, smooth hardware-style release)
      const fall = Math.exp(-dt * 14);
      const nextPeak = peak >= smoothPeak ? peak : smoothPeak * fall + peak * (1 - fall);
      const nextRms = rms >= smoothRms ? rms : smoothRms * fall + rms * (1 - fall);
      smoothPeak = nextPeak < 0.00002 && peak === 0 ? 0 : nextPeak;
      smoothRms = nextRms < 0.00002 && rms === 0 ? 0 : nextRms;

      if (now - peakHoldTs > 900) {
        const nextHold = Math.max(peak, peakHold * Math.exp(-dt * 4.5));
        peakHold = nextHold < 0.00002 && peak === 0 ? 0 : nextHold;
      }
      rafId = requestAnimationFrame(tick);
    };
    rafId = requestAnimationFrame(tick);
  });

  onDestroy(() => {
    if (rafId && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(rafId);
  });

  $: segCount = orientation === 'vertical' ? 20 : 24;
  $: indices = Array.from({ length: segCount }, (_, i) => i);
  $: rawPeakDb = linearToDb(peak);
  $: peakPct = dbToMeterPct(linearToDb(smoothPeak));
  $: rmsPct = dbToMeterPct(linearToDb(smoothRms));
  $: holdPct = dbToMeterPct(linearToDb(peakHold));
  $: activePeakSegs = Math.round((peakPct / 100) * segCount);
  $: activeRmsSegs = Math.round((rmsPct / 100) * segCount);
  $: holdSegIdx = holdPct > 2 ? Math.min(segCount - 1, Math.max(0, Math.ceil((holdPct / 100) * segCount) - 1)) : -1;

  function zoneForSegment(idx: number, total: number): 'green' | 'amber' | 'red' {
    const pct = ((idx + 1) / total) * 100;
    if (pct >= 92) return 'red';
    if (pct >= 76) return 'amber';
    return 'green';
  }
</script>

<div
  class="vu-meter"
  class:horizontal={orientation === 'horizontal'}
  aria-label="VU meter"
  data-peak-db={rawPeakDb.toFixed(1)}
  data-rms-pct={rmsPct.toFixed(0)}
>
  <div class="seg-rail" class:vertical={orientation === 'vertical'}>
    {#each indices as idx}
      {@const segIndex = orientation === 'vertical' ? segCount - 1 - idx : idx}
      {@const zone = zoneForSegment(segIndex, segCount)}
      {@const isRms = segIndex < activeRmsSegs}
      {@const isPeak = !isRms && segIndex < activePeakSegs}
      {@const isHold = segIndex === holdSegIdx}
      <span
        class="seg"
        class:green={zone === 'green'}
        class:amber={zone === 'amber'}
        class:red={zone === 'red'}
        class:lit={isRms}
        class:peak={isPeak}
        class:hold={isHold}
      ></span>
    {/each}
  </div>
</div>

<style>
  .vu-meter {
    display: flex;
    align-items: stretch;
    width: 12px;
    height: 128px;
    flex-shrink: 0;
  }
  .vu-meter.horizontal {
    width: 100%;
    min-width: 0;
    flex: 1 1 0%;
    height: 10px;
  }
  .seg-rail {
    display: flex;
    width: 100%;
    height: 100%;
    gap: 2px;
    padding: 2px;
    background: var(--meter-track);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
  }
  .seg-rail.vertical {
    flex-direction: column;
  }
  .seg {
    flex: 1 1 0%;
    min-height: 2px;
    min-width: 2px;
    border-radius: 2px;
    background: var(--meter-cell-off);
  }
  .seg.green.lit {
    background: var(--ok);
  }
  .seg.amber.lit {
    background: var(--accent-primary);
  }
  .seg.red.lit {
    background: var(--danger);
  }
  .seg.green.peak {
    background: var(--ok);
    opacity: 0.45;
  }
  .seg.amber.peak {
    background: var(--accent-primary);
    opacity: 0.48;
  }
  .seg.red.peak {
    background: var(--danger);
    opacity: 0.52;
  }
  .seg.hold {
    background: var(--meter-peak-cap);
    opacity: 1;
  }
</style>
