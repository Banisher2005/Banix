<script lang="ts">
  import { dbToMeterPct, linearToDb } from '../../lib/ipc';

  export let bands: number[] = [];
  export let rawLevel = 0;
  export let vadProb = 0;
  export let muted = false;
  export let active = true;
  export let compact = false;
  export let testId = 'voice-meter-bar';

  const BAR_COUNT = 24;

  $: speaking = active && !muted && (vadProb > 0.45 || rawLevel > 0.04);
  $: rmsPct =
    active && !muted && rawLevel > 0 ? dbToMeterPct(linearToDb(Math.min(1, rawLevel))) : 0;

  $: normalizedBars = (() => {
    const out: number[] = new Array(BAR_COUNT);
    if (!active || muted) {
      out.fill(0.08);
      return out;
    }

    const hasBandEnergy = bands.length > 0 && bands.some((v) => v > 0.002);
    for (let i = 0; i < BAR_COUNT; i++) {
      let val = 0;
      if (hasBandEnergy) {
        const mapped = (i / (BAR_COUNT - 1)) * (bands.length - 1);
        const lo = Math.floor(mapped);
        const hi = Math.min(bands.length - 1, lo + 1);
        const frac = mapped - lo;
        const sample = (bands[lo] ?? 0) * (1 - frac) + (bands[hi] ?? 0) * frac;
        // Boost gentle perceptual response so normal voice levels read crisply
        val = Math.pow(Math.min(1, Math.max(0, sample * 1.9)), 0.72);
      } else if (rawLevel > 0.002) {
        // Symmetric studio voice contour when only RMS/rawLevel is provided
        const dist = Math.abs(i - (BAR_COUNT - 1) / 2) / ((BAR_COUNT - 1) / 2);
        const contour = Math.cos(dist * Math.PI * 0.5);
        val = Math.pow(Math.min(1, rawLevel * 2.1 * contour), 0.75);
      }
      out[i] = Math.max(0.08, Math.min(1, val));
    }
    return out;
  })();
</script>

<div
  class="voice-meter-bar"
  class:compact
  class:speaking
  class:muted
  class:inactive={!active}
  data-testid={testId || undefined}
  role="meter"
  aria-label="Microphone voice spectrum"
  aria-valuemin={0}
  aria-valuemax={100}
  aria-valuenow={Math.round(rmsPct)}
>
  <div class="spectrum-stage">
    <svg
      class="spectrum-svg"
      viewBox="0 0 240 44"
      preserveAspectRatio="none"
      aria-hidden="true"
    >
      {#each normalizedBars as h, i}
        {@const barH = Math.max(3.5, h * 38)}
        {@const y = (44 - barH) / 2}
        <rect
          class="spec-bar"
          class:hot={speaking && h > 0.72}
          x={i * 10 + 2}
          {y}
          width="6"
          height={barH}
          rx="3"
        />
      {/each}
    </svg>
  </div>

  <div class="rms-track" aria-hidden="true">
    <div class="rms-fill" style={`width:${rmsPct.toFixed(1)}%`}></div>
  </div>
</div>

<style>
  .voice-meter-bar {
    position: relative;
    isolation: isolate;
    overflow: hidden;
    display: flex;
    flex-direction: column;
    gap: 6px;
    width: 100%;
    padding: 10px 12px 8px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    box-shadow: var(--bezel-recessed);
    transition:
      border-color var(--dur-med) var(--ease-out),
      box-shadow var(--dur-med) var(--ease-out);
  }

  /* Subtle hairline phosphor scanline texture inside the recessed voice meter bezel */
  .voice-meter-bar::after {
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

  .voice-meter-bar.compact {
    padding: 6px 8px 5px;
    gap: 4px;
  }

  .voice-meter-bar.speaking {
    border-color: var(--accent-emerald-border);
    box-shadow:
      var(--bezel-recessed),
      0 0 18px -6px rgba(16, 185, 129, 0.32);
  }

  .voice-meter-bar.muted {
    border-color: var(--accent-rose-border);
    box-shadow:
      var(--bezel-recessed),
      0 0 14px -6px rgba(244, 63, 94, 0.24);
  }

  .spectrum-stage {
    position: relative;
    z-index: 1;
    width: 100%;
    height: 44px;
    display: flex;
    align-items: center;
  }

  .voice-meter-bar.compact .spectrum-stage {
    height: 28px;
  }

  .spectrum-svg {
    width: 100%;
    height: 100%;
    display: block;
    overflow: visible;
  }

  .spec-bar {
    fill: var(--viz-muted);
    opacity: 0.44;
    transition:
      y 85ms var(--ease-out),
      height 85ms var(--ease-out),
      fill 160ms var(--ease-out),
      opacity 160ms var(--ease-out);
  }

  .voice-meter-bar.speaking .spec-bar {
    fill: var(--accent-emerald);
    opacity: 0.94;
  }

  .voice-meter-bar.speaking .spec-bar.hot {
    fill: var(--accent-emerald-ink);
    opacity: 1;
  }

  .voice-meter-bar.muted .spec-bar {
    fill: var(--accent-rose);
    opacity: 0.3;
  }

  .voice-meter-bar.inactive .spec-bar {
    fill: var(--viz-muted);
    opacity: 0.24;
  }

  .rms-track {
    position: relative;
    z-index: 1;
    width: 100%;
    height: 3px;
    border-radius: var(--radius-pill);
    background: var(--meter-cell-off);
    overflow: hidden;
  }

  .rms-fill {
    height: 100%;
    border-radius: var(--radius-pill);
    background: var(--viz-muted);
    transition:
      width 80ms linear,
      background-color 160ms var(--ease-out);
  }

  .voice-meter-bar.speaking .rms-fill {
    background: linear-gradient(90deg, var(--accent-emerald) 0%, var(--accent-emerald-ink) 100%);
    box-shadow: 0 0 8px rgba(16, 185, 129, 0.55);
  }

  :global(:root[data-theme='light']) .voice-meter-bar.speaking .rms-fill {
    box-shadow: none;
  }

  .voice-meter-bar.muted .rms-fill {
    width: 0% !important;
  }

  @media (prefers-reduced-motion: reduce) {
    .voice-meter-bar,
    .spec-bar,
    .rms-fill {
      transition: none;
    }
  }
</style>
