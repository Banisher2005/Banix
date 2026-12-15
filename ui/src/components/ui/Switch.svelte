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
    opacity: 0.48;
  }

  .switch-track {
    --sw-accent: var(--accent-indigo);
    --sw-glow: rgba(99, 102, 241, 0.36);

    position: relative;
    display: inline-flex;
    align-items: center;
    padding: 2px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-strong);
    background: var(--bg-well);
    cursor: pointer;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .switch-track.accent-indigo {
    --sw-accent: var(--accent-indigo);
    --sw-glow: rgba(99, 102, 241, 0.38);
  }

  .switch-track.accent-emerald {
    --sw-accent: var(--accent-emerald);
    --sw-glow: rgba(16, 185, 129, 0.36);
  }

  .switch-track.accent-amber {
    --sw-accent: var(--accent-amber);
    --sw-glow: rgba(245, 158, 11, 0.36);
  }

  .switch-track.accent-rose {
    --sw-accent: var(--accent-rose);
    --sw-glow: rgba(244, 63, 94, 0.38);
  }

  .switch-track.size-sm {
    width: 32px;
    height: 18px;
  }

  .switch-track.size-md {
    width: 40px;
    height: 22px;
  }

  .switch-track:hover:not(:disabled) {
    border-color: var(--text-muted);
  }

  .switch-track.checked {
    background: var(--sw-accent);
    border-color: var(--sw-accent);
    box-shadow: 0 0 14px -2px var(--sw-glow);
  }

  .switch-track:disabled {
    cursor: not-allowed;
  }

  .switch-track:focus-visible {
    outline: 2px solid var(--sw-accent);
    outline-offset: 2px;
  }

  .switch-thumb {
    display: block;
    border-radius: var(--radius-pill);
    background: #ffffff;
    box-shadow: 0 1px 3px rgba(0, 0, 0, 0.45);
    transform: translateX(0);
    transition: transform 220ms var(--ease-spring);
  }

  .switch-track.size-sm .switch-thumb {
    width: 12px;
    height: 12px;
  }

  .switch-track.size-md .switch-thumb {
    width: 16px;
    height: 16px;
  }

  .switch-track.size-sm.checked .switch-thumb {
    transform: translateX(14px);
  }

  .switch-track.size-md.checked .switch-thumb {
    transform: translateX(18px);
  }

  .switch-label {
    font-size: 12.5px;
    font-weight: 500;
    color: var(--text-primary);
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
