<script lang="ts">
  import { createEventDispatcher } from 'svelte';

  export let checked = false;
  export let disabled = false;
  export let label = '';
  export let ariaLabel = '';
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' = 'indigo';
  export let size: 'sm' | 'md' = 'md';
  export let testId = '';

  const dispatch = createEventDispatcher<{
    change: { checked: boolean };
  }>();

  function toggle() {
    if (disabled) return;
    dispatch('change', { checked: !checked });
  }
</script>

<div class="switch-wrap" class:disabled>
  <button
    type="button"
    role="switch"
    aria-checked={checked}
    aria-label={ariaLabel || label || undefined}
    {disabled}
    data-testid={testId || undefined}
    class={`switch-track size-${size} accent-${accent}`}
    class:checked
    on:click={toggle}
  >
    <span class="switch-thumb" aria-hidden="true"></span>
  </button>
  {#if label}
    <span class="switch-label" on:click={toggle} aria-hidden="true">{label}</span>
  {/if}
</div>

<style>
  .switch-wrap {
    display: inline-flex;
    align-items: center;
    gap: 8px;
    user-select: none;
  }

  .switch-wrap.disabled {
    isolation: isolate;
    opacity: 0.48;
  }

  .switch-track {
    --sw-accent: var(--accent-indigo);
    --sw-grad: linear-gradient(135deg, #6366f1 0%, #38bdf8 100%);
    --sw-glow: 0 0 14px -2px rgba(99, 102, 241, 0.65);

    position: relative;
    display: inline-flex;
    align-items: center;
    padding: 2px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-strong);
    background: var(--bg-well);
    box-shadow: inset 0 1px 2px rgba(0, 0, 0, 0.35);
    cursor: pointer;
    flex-shrink: 0;
    transition:
      background 220ms var(--ease-out),
      border-color 220ms var(--ease-out),
      box-shadow 220ms var(--ease-out);
  }

  .switch-track.accent-indigo {
    --sw-accent: var(--accent-indigo);
    --sw-grad: linear-gradient(135deg, var(--accent-indigo) 0%, var(--accent-cyan) 100%);
    --sw-glow: 0 0 14px -2px rgba(99, 102, 241, 0.62);
  }

  .switch-track.accent-emerald {
    --sw-accent: var(--accent-emerald);
    --sw-grad: linear-gradient(135deg, var(--accent-emerald) 0%, #34d399 100%);
    --sw-glow: 0 0 14px -2px rgba(16, 185, 129, 0.58);
  }

  .switch-track.accent-amber {
    --sw-accent: var(--accent-amber);
    --sw-grad: linear-gradient(135deg, var(--accent-amber) 0%, #fbbf24 100%);
    --sw-glow: 0 0 14px -2px rgba(245, 158, 11, 0.52);
  }

  .switch-track.accent-rose {
    --sw-accent: var(--accent-rose);
    --sw-grad: linear-gradient(135deg, var(--accent-rose) 0%, #fb7185 100%);
    --sw-glow: 0 0 14px -2px rgba(244, 63, 94, 0.58);
  }

  .switch-track.size-sm {
    width: 34px;
    height: 19px;
  }

  .switch-track.size-md {
    width: 42px;
    height: 23px;
  }

  .switch-track:hover:not(:disabled) {
    border-color: var(--text-muted);
  }

  .switch-track.checked {
    background: var(--sw-grad);
    border-color: transparent;
    box-shadow:
      var(--sw-glow),
      inset 0 1px 0 rgba(255, 255, 255, 0.28);
  }

  .switch-track:disabled {
    cursor: not-allowed;
  }

  .switch-track:focus-visible {
    outline: 2px solid var(--accent-cyan);
    outline-offset: 2px;
    box-shadow: 0 0 0 4px var(--focus-ring-halo);
  }

  /* 21st.dev Fluid Spring Thumb with Active Press Stretch */
  .switch-thumb {
    display: block;
    border-radius: var(--radius-pill);
    background: #ffffff;
    box-shadow:
      0 2px 5px rgba(0, 0, 0, 0.42),
      inset 0 -1px 1px rgba(0, 0, 0, 0.08);
    transform: translateX(0);
    transition:
      transform 280ms cubic-bezier(0.34, 1.45, 0.64, 1),
      width 150ms cubic-bezier(0.22, 1, 0.36, 1);
  }

  .switch-track.size-sm .switch-thumb {
    width: 13px;
    height: 13px;
  }

  .switch-track.size-md .switch-thumb {
    width: 17px;
    height: 17px;
  }

  .switch-track.size-sm.checked .switch-thumb {
    transform: translateX(15px);
  }

  .switch-track.size-md.checked .switch-thumb {
    transform: translateX(19px);
  }

  /* Tactile pill stretch while pressing */
  .switch-track.size-sm:active:not(:disabled) .switch-thumb {
    width: 16px;
  }

  .switch-track.size-sm.checked:active:not(:disabled) .switch-thumb {
    transform: translateX(12px);
  }

  .switch-track.size-md:active:not(:disabled) .switch-thumb {
    width: 21px;
  }

  .switch-track.size-md.checked:active:not(:disabled) .switch-thumb {
    transform: translateX(15px);
  }

  .switch-label {
    font-size: 12.5px;
    font-weight: 500;
    color: var(--text-primary);
    white-space: nowrap;
    cursor: pointer;
  }

  .switch-wrap.disabled .switch-label {
    cursor: not-allowed;
  }

  @media (prefers-reduced-motion: reduce) {
    .switch-track,
    .switch-thumb {
      transition: none;
    }
  }
</style>
