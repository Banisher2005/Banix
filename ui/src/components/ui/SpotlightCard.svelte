<script lang="ts">
  export let active = false;
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' | 'neutral' = 'indigo';
  export let interactive = true;
  export let padding: 'none' | 'sm' | 'md' | 'lg' = 'md';
  export let testId = '';
  export let className = '';

  let el: HTMLDivElement | null = null;
  let mx = '50%';
  let my = '0%';
  let hovered = false;

  function handlePointerMove(event: PointerEvent) {
    if (!interactive || !el) return;
    const rect = el.getBoundingClientRect();
    mx = `${Math.round(event.clientX - rect.left)}px`;
    my = `${Math.round(event.clientY - rect.top)}px`;
  }

  function handlePointerEnter() {
    if (!interactive) return;
    hovered = true;
  }

  function handlePointerLeave() {
    hovered = false;
  }
</script>

<div
  bind:this={el}
  class={`spotlight-card pad-${padding} accent-${accent} ${className}`.trim()}
  class:active
  class:interactive
  class:hovered
  data-testid={testId || undefined}
  style={`--mx:${mx};--my:${my};`}
  on:pointermove={handlePointerMove}
  on:pointerenter={handlePointerEnter}
  on:pointerleave={handlePointerLeave}
>
  <span class="spotlight-glow" aria-hidden="true"></span>
  <span class="top-highlight" aria-hidden="true"></span>
  <div class="spotlight-content">
    <slot />
  </div>
</div>

<style>
  .spotlight-card {
    --spot-rgb: 99, 102, 241;
    --spot-border: var(--accent-indigo-border);
    --spot-shadow: var(--shadow-glow-indigo);

    position: relative;
    overflow: hidden;
    border-radius: var(--radius-lg);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    box-shadow: var(--shadow-card);
    transition:
      border-color var(--dur-med) var(--ease-out),
      background-color var(--dur-med) var(--ease-out),
      box-shadow var(--dur-med) var(--ease-out);
  }

  .spotlight-card.accent-indigo {
    --spot-rgb: 99, 102, 241;
    --spot-border: var(--accent-indigo-border);
    --spot-shadow: var(--shadow-glow-indigo);
  }

  .spotlight-card.accent-emerald {
    --spot-rgb: 16, 185, 129;
    --spot-border: var(--accent-emerald-border);
    --spot-shadow: var(--shadow-glow-emerald);
  }

  .spotlight-card.accent-amber {
    --spot-rgb: 245, 158, 11;
    --spot-border: var(--accent-amber-border);
    --spot-shadow: var(--shadow-glow-amber);
  }

  .spotlight-card.accent-rose {
    --spot-rgb: 244, 63, 94;
    --spot-border: var(--accent-rose-border);
    --spot-shadow: var(--shadow-glow-rose);
  }

  .spotlight-card.accent-neutral {
    --spot-rgb: 161, 161, 170;
    --spot-border: var(--border-strong);
    --spot-shadow: var(--shadow-elevated);
  }

  .spotlight-card.pad-none {
    padding: 0;
  }

  .spotlight-card.pad-sm {
    padding: 12px;
  }

  .spotlight-card.pad-md {
    padding: 16px;
  }

  .spotlight-card.pad-lg {
    padding: 20px;
  }

  .spotlight-card.interactive:hover {
    border-color: var(--border-strong);
    background: var(--bg-hover);
  }

  .spotlight-card.active {
    border-color: var(--spot-border);
    box-shadow: var(--spot-shadow);
  }

  .spotlight-card.active.interactive:hover {
    border-color: var(--spot-border);
  }

  .spotlight-glow {
    pointer-events: none;
    position: absolute;
    inset: -1px;
    border-radius: inherit;
    opacity: 0;
    background: radial-gradient(
      280px circle at var(--mx) var(--my),
      rgba(var(--spot-rgb), 0.14),
      transparent 72%
    );
    transition: opacity 240ms var(--ease-out);
    z-index: 0;
  }

  .spotlight-card.interactive.hovered .spotlight-glow {
    opacity: 1;
  }

  .top-highlight {
    pointer-events: none;
    position: absolute;
    top: 0;
    left: 12%;
    right: 12%;
    height: 1px;
    opacity: 0;
    background: linear-gradient(
      90deg,
      transparent 0%,
      rgba(var(--spot-rgb), 0.72) 50%,
      transparent 100%
    );
    transition: opacity var(--dur-med) var(--ease-out);
    z-index: 1;
  }

  .spotlight-card.active .top-highlight {
    opacity: 1;
  }

  .spotlight-content {
    position: relative;
    z-index: 2;
  }

  :global(:root[data-theme='light']) .spotlight-card.interactive.hovered .spotlight-glow {
    opacity: 0.75;
  }

  @media (prefers-reduced-motion: reduce) {
    .spotlight-card,
    .spotlight-glow,
    .top-highlight {
      transition: none;
    }

    .spotlight-glow {
      display: none;
    }
  }
</style>
