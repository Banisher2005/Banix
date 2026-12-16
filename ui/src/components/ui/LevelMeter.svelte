<script lang="ts">
  import { dbToMeterPct, linearToDb } from '../../lib/ipc';

  export let level = 0;
  export let peak = 0;
  export let segments = 24;
  export let orientation: 'horizontal' | 'vertical' = 'horizontal';
  export let clipping = false;
  export let muted = false;
  export let compact = false;

  $: safeSegments = Math.max(4, Math.min(48, Math.round(segments)));
  $: indices = Array.from({ length: safeSegments }, (_, i) => i);

  $: effectiveLevel = muted ? 0 : Math.max(0, level);
  $: effectivePeak = muted ? 0 : Math.max(effectiveLevel, peak);

  $: levelPct = effectiveLevel > 0 ? dbToMeterPct(linearToDb(effectiveLevel)) : 0;
  $: peakPct = effectivePeak > 0 ? dbToMeterPct(linearToDb(effectivePeak)) : 0;

  $: activeSegs = Math.round((levelPct / 100) * safeSegments);
  $: peakSegIdx =
    peakPct > 2
      ? Math.min(safeSegments - 1, Math.max(0, Math.ceil((peakPct / 100) * safeSegments) - 1))
      : -1;

  function zoneForSegment(idx: number, total: number): 'emerald' | 'amber' | 'rose' {
    const pct = ((idx + 1) / total) * 100;
    if (pct >= 88) return 'rose';
    if (pct >= 70) return 'amber';
    return 'emerald';
  }
</script>

<div
  class="level-meter"
  class:vertical={orientation === 'vertical'}
  class:compact
  class:muted
  class:clipping={clipping && !muted}
  role="meter"
  aria-label="Audio level meter"
  aria-valuemin={0}
  aria-valuemax={100}
  aria-valuenow={Math.round(levelPct)}
>
  {#each indices as rawIdx}
    {@const segIndex = orientation === 'vertical' ? safeSegments - 1 - rawIdx : rawIdx}
    {@const zone = zoneForSegment(segIndex, safeSegments)}
    {@const lit = !muted && segIndex < activeSegs}
    {@const isPeakCap = !muted && !lit && segIndex === peakSegIdx}
    {@const isClipCap = clipping && !muted && segIndex === safeSegments - 1}
    <span
      class={`led zone-${zone}`}
      class:lit
      class:peak-cap={isPeakCap}
      class:clip-cap={isClipCap}
    ></span>
  {/each}
</div>

<style>
  .level-meter {
    position: relative;
    isolation: isolate;
    overflow: hidden;
    display: flex;
    align-items: stretch;
    gap: 2px;
    padding: 2px;
    width: 100%;
    height: 10px;
    min-width: 0;
    background: var(--meter-track);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-xs);
    box-shadow: var(--bezel-recessed);
    transition:
      border-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  /* Subtle hairline phosphor scanline texture inside the recessed hardware well */
  .level-meter::after {
    content: '';
    position: absolute;
    inset: 0;
    border-radius: inherit;
    pointer-events: none;
    background-image: repeating-linear-gradient(
      0deg,
      var(--scanline-color) 0px,
      var(--scanline-color) 1px,
      transparent 1px,
      transparent 3px
    );
    z-index: 2;
  }

  .level-meter.compact {
    height: 7px;
    padding: 1.5px;
    gap: 1.5px;
  }

  .level-meter.vertical {
    flex-direction: column;
    width: 11px;
    height: 112px;
    flex-shrink: 0;
  }

  .level-meter.vertical.compact {
    width: 8px;
    height: 76px;
  }

  .level-meter.clipping {
    border-color: var(--accent-rose-border);
    box-shadow:
      var(--bezel-recessed),
      0 0 10px -2px rgba(244, 63, 94, 0.35);
  }

  .led {
    position: relative;
    z-index: 1;
    flex: 1 1 0%;
    min-width: 2px;
    min-height: 2px;
    border-radius: 1.5px;
    background: var(--meter-cell-off);
    transition:
      background-color 70ms linear,
      opacity 70ms linear,
      box-shadow 70ms linear;
  }

  .led.zone-emerald.lit {
    background: var(--accent-emerald);
    box-shadow: 0 0 6px -1px rgba(16, 185, 129, 0.55);
  }

  .led.zone-amber.lit {
    background: var(--accent-amber);
    box-shadow: 0 0 6px -1px rgba(245, 158, 11, 0.55);
  }

  .led.zone-rose.lit {
    background: var(--accent-rose);
    box-shadow: 0 0 7px -1px rgba(244, 63, 94, 0.62);
  }

  :global(:root[data-theme='light']) .led.lit {
    box-shadow: none;
  }

  .led.zone-emerald.peak-cap {
    background: var(--accent-emerald-ink);
    opacity: 0.84;
  }

  .led.zone-amber.peak-cap {
    background: var(--accent-amber-ink);
    opacity: 0.9;
  }

  .led.zone-rose.peak-cap {
    background: var(--accent-rose-ink);
    opacity: 0.95;
  }

  .led.clip-cap {
    background: var(--accent-rose);
    opacity: 1;
    box-shadow: 0 0 8px rgba(244, 63, 94, 0.7);
  }

  .level-meter.muted .led {
    opacity: 0.45;
    box-shadow: none;
  }

  @media (prefers-reduced-motion: reduce) {
    .level-meter,
    .led {
      transition: none;
    }
  }
</style>
