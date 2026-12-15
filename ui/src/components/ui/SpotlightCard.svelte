<script lang="ts">
  export let active = false;
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' | 'neutral' = 'indigo';
  export let interactive = true;
  export let padding: 'none' | 'sm' | 'md' | 'lg' = 'md';
  export let testId = '';
  export let className = '';
</script>

<div
  class={`hardware-deck pad-${padding} accent-${accent} ${className}`.trim()}
  class:active
  class:interactive
  data-testid={testId || undefined}
>
  <span class="deck-specular" aria-hidden="true"></span>
  <div class="deck-content">
    <slot />
  </div>
</div>

<style>
  .hardware-deck {
    --deck-border: var(--accent-indigo-border);
    --deck-accent: var(--accent-indigo);

    position: relative;
    overflow: hidden;
    border-radius: var(--radius-lg);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-card);
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .hardware-deck.accent-indigo {
    --deck-border: var(--accent-indigo-border);
    --deck-accent: var(--accent-indigo);
  }

  .hardware-deck.accent-emerald {
    --deck-border: var(--accent-emerald-border);
    --deck-accent: var(--accent-emerald);
  }

  .hardware-deck.accent-amber {
    --deck-border: var(--accent-amber-border);
    --deck-accent: var(--accent-amber);
  }

  .hardware-deck.accent-rose {
    --deck-border: var(--accent-rose-border);
    --deck-accent: var(--accent-rose);
  }

  .hardware-deck.accent-neutral {
    --deck-border: var(--border-strong);
    --deck-accent: var(--text-secondary);
  }

  .hardware-deck.pad-none {
    padding: 0;
  }

  .hardware-deck.pad-sm {
    padding: 12px;
  }

  .hardware-deck.pad-md {
    padding: 16px;
  }

  .hardware-deck.pad-lg {
    padding: 20px;
  }

  .hardware-deck.interactive:hover {
    border-color: var(--border-strong);
  }

  .hardware-deck.active {
    border-color: var(--deck-border);
  }

  .hardware-deck.active.interactive:hover {
    border-color: var(--deck-accent);
  }

  /* Machined hairline specular bevel along top edge when active */
  .deck-specular {
    pointer-events: none;
    position: absolute;
    top: 0;
    left: 0;
    right: 0;
    height: 1px;
    background: var(--deck-accent);
    opacity: 0;
    transition: opacity var(--dur-med) var(--ease-out);
    z-index: 1;
  }

  .hardware-deck.active .deck-specular {
    opacity: 0.72;
  }

  .deck-content {
    position: relative;
    z-index: 2;
    height: 100%;
  }

  @media (prefers-reduced-motion: reduce) {
    .hardware-deck,
    .deck-specular {
      transition: none;
    }
  }
</style>
