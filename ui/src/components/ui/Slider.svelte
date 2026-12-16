<script lang="ts">
  import { createEventDispatcher } from 'svelte';

  export let value = 0;
  export let min = 0;
  export let max = 100;
  export let step = 1;
  export let disabled = false;
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' = 'indigo';
  export let ariaLabel = '';
  export let label = '';
  export let valueText = '';
  export let testId = '';
  export let zeroValue: number | null = null;

  const dispatch = createEventDispatcher<{
    input: { value: number };
    change: { value: number };
  }>();

  let dragging = false;

  $: span = max - min;
  $: clampedValue = Math.min(max, Math.max(min, value));
  $: pct = span > 0 ? ((clampedValue - min) / span) * 100 : 0;
  $: hasZeroMarker = zeroValue !== null && zeroValue > min && zeroValue < max && span > 0;
  $: zeroPct = hasZeroMarker && zeroValue !== null ? ((zeroValue - min) / span) * 100 : 0;

  function handleInput(event: Event) {
    const next = Number((event.currentTarget as HTMLInputElement).value);
    if (!Number.isFinite(next)) return;
    value = next;
    dispatch('input', { value: next });
  }

  function handleChange(event: Event) {
    const next = Number((event.currentTarget as HTMLInputElement).value);
    if (!Number.isFinite(next)) return;
    value = next;
    dispatch('change', { value: next });
  }

  function resetToZero() {
    if (disabled || zeroValue === null) return;
    const clamped = Math.min(max, Math.max(min, zeroValue));
    value = clamped;
    dispatch('input', { value: clamped });
    dispatch('change', { value: clamped });
  }

  function handleKeyDown(event: KeyboardEvent) {
    if (disabled) return;
    if (event.key === '0' && zeroValue !== null) {
      event.preventDefault();
      resetToZero();
    }
  }
</script>

<div class={`slider-root accent-${accent}`} class:disabled class:dragging>
  {#if label || valueText}
    <div class="slider-head">
      {#if label}
        <span class="slider-label">{label}</span>
      {/if}
      {#if valueText}
        <span class="slider-value mono">{valueText}</span>
      {/if}
    </div>
  {/if}

  <div class="slider-control">
    <div class="slider-rail" aria-hidden="true">
      <div class="slider-fill" style={`width:${pct.toFixed(2)}%`}></div>
      {#if hasZeroMarker}
        <span class="zero-detent" style={`left:${zeroPct.toFixed(2)}%`}></span>
      {/if}
    </div>

    <input
      type="range"
      class="slider-native"
      {min}
      {max}
      {step}
      {disabled}
      value={clampedValue}
      aria-label={ariaLabel || label || undefined}
      aria-valuetext={valueText || undefined}
      data-testid={testId || undefined}
      on:input={handleInput}
      on:change={handleChange}
      on:keydown={handleKeyDown}
      on:dblclick={resetToZero}
      on:pointerdown={() => (dragging = true)}
      on:pointerup={() => (dragging = false)}
      on:pointercancel={() => (dragging = false)}
      on:blur={() => (dragging = false)}
    />

    <span class="slider-thumb" style={`left:${pct.toFixed(2)}%`} aria-hidden="true"></span>
  </div>
</div>

<style>
  .slider-root {
    --sl-accent: var(--accent-indigo);
    --sl-grad: linear-gradient(90deg, var(--accent-indigo) 0%, var(--accent-cyan) 100%);
    --sl-ring: var(--accent-indigo-soft);
    --sl-glow: rgba(99, 102, 241, 0.55);

    display: flex;
    flex-direction: column;
    gap: 6px;
    width: 100%;
    min-width: 0;
  }

  .slider-root.accent-indigo {
    --sl-accent: var(--accent-indigo);
    --sl-grad: linear-gradient(90deg, var(--accent-indigo) 0%, var(--accent-cyan) 100%);
    --sl-ring: var(--accent-indigo-soft);
    --sl-glow: rgba(99, 102, 241, 0.52);
  }

  .slider-root.accent-emerald {
    --sl-accent: var(--accent-emerald);
    --sl-grad: linear-gradient(90deg, var(--accent-emerald) 0%, #34d399 100%);
    --sl-ring: var(--accent-emerald-soft);
    --sl-glow: rgba(16, 185, 129, 0.52);
  }

  .slider-root.accent-amber {
    --sl-accent: var(--accent-amber);
    --sl-grad: linear-gradient(90deg, var(--accent-amber) 0%, #fbbf24 100%);
    --sl-ring: var(--accent-amber-soft);
    --sl-glow: rgba(245, 158, 11, 0.5);
  }

  .slider-root.accent-rose {
    --sl-accent: var(--accent-rose);
    --sl-grad: linear-gradient(90deg, var(--accent-rose) 0%, #fb7185 100%);
    --sl-ring: var(--accent-rose-soft);
    --sl-glow: rgba(244, 63, 94, 0.52);
  }

  .slider-root.disabled {
    isolation: isolate;
    opacity: 0.48;
  }

  .slider-head {
    display: flex;
    align-items: baseline;
    justify-content: space-between;
    gap: 8px;
  }

  .slider-label {
    font-size: 12px;
    font-weight: 500;
    color: var(--text-secondary);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .slider-value {
    font-size: 11.5px;
    font-weight: 600;
    color: var(--text-primary);
    flex-shrink: 0;
    white-space: nowrap;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  .slider-control {
    position: relative;
    height: 22px;
    display: flex;
    align-items: center;
  }

  .slider-rail {
    position: relative;
    width: 100%;
    height: 5px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    overflow: visible;
  }

  .slider-fill {
    position: absolute;
    top: -1px;
    bottom: -1px;
    left: -1px;
    border-radius: var(--radius-pill);
    background: var(--sl-grad);
    box-shadow: 0 0 10px -1px var(--sl-glow);
    pointer-events: none;
  }

  :global(:root[data-theme='light']) .slider-fill {
    box-shadow: none;
  }

  .zero-detent {
    position: absolute;
    top: -4px;
    width: 2px;
    height: 11px;
    transform: translateX(-50%);
    border-radius: 1px;
    background: var(--fader-tick);
    pointer-events: none;
  }

  .slider-thumb {
    position: absolute;
    top: 50%;
    width: 14px;
    height: 14px;
    border-radius: var(--radius-pill);
    background: var(--fader-thumb);
    border: 2px solid var(--sl-accent);
    box-shadow:
      0 2px 6px rgba(0, 0, 0, 0.5),
      0 0 8px -1px var(--sl-glow);
    transform: translate(-50%, -50%) scale(1);
    pointer-events: none;
    transition:
      transform 140ms var(--ease-spring),
      box-shadow 140ms var(--ease-out);
  }

  .slider-control:hover .slider-thumb,
  .slider-root.dragging .slider-thumb {
    transform: translate(-50%, -50%) scale(1.16);
    box-shadow:
      0 2px 8px rgba(0, 0, 0, 0.55),
      0 0 0 4px var(--sl-ring),
      0 0 14px var(--sl-glow);
  }

  .slider-root.disabled .slider-control:hover .slider-thumb {
    transform: translate(-50%, -50%) scale(1);
    box-shadow: 0 1px 4px rgba(0, 0, 0, 0.4);
  }

  .slider-native {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    margin: 0;
    opacity: 0;
    cursor: pointer;
    z-index: 2;
  }

  .slider-native:disabled {
    cursor: not-allowed;
  }

  .slider-native:focus-visible + .slider-thumb {
    box-shadow:
      0 0 0 2px var(--bg-card),
      0 0 0 4px var(--accent-cyan),
      0 0 0 6px var(--focus-ring-halo),
      0 0 12px var(--sl-glow);
  }

  @media (prefers-reduced-motion: reduce) {
    .slider-thumb {
      transition: none;
    }
  }
</style>
