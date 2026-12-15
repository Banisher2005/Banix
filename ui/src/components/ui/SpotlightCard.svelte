<script lang="ts">
  export let active = false;
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' | 'neutral' = 'indigo';
  export let interactive = true;
  export let padding: 'none' | 'sm' | 'md' | 'lg' = 'md';
  export let testId = '';
  export let className = '';

  let cardEl: HTMLDivElement | null = null;
  let mx = 0;
  let my = 0;
  let hovering = false;

  function onPointerMove(e: PointerEvent) {
    if (!interactive || !cardEl) return;
    const rect = cardEl.getBoundingClientRect();
    mx = e.clientX - rect.left;
    my = e.clientY - rect.top;
    hovering = true;
  }

  function onPointerEnter(e: PointerEvent) {
    if (!interactive || !cardEl) return;
    const rect = cardEl.getBoundingClientRect();
    mx = e.clientX - rect.left;
    my = e.clientY - rect.top;
    hovering = true;
  }

  function onPointerLeave() {
    hovering = false;
  }
</script>

<div
  bind:this={cardEl}
  class={`spotlight-card pad-${padding} accent-${accent} ${className}`.trim()}
  class:active
  class:interactive
  class:hovering
  style={`--mx:${mx}px;--my:${my}px;`}
  data-testid={testId || undefined}
  on:pointermove={onPointerMove}
  on:pointerenter={onPointerEnter}
  on:pointerleave={onPointerLeave}
>
  <span class="glow-border" aria-hidden="true"></span>
  <span class="glow-wash" aria-hidden="true"></span>
  <span class="deck-specular" aria-hidden="true"></span>
  <div class="deck-content">
    <slot />
  </div>
</div>

<style>
  .spotlight-card {
    --deck-border: var(--accent-indigo-border);
    --deck-accent: var(--accent-indigo);
    --deck-glow-shadow: var(--shadow-glow-indigo);
    --glow-primary: rgba(99, 102, 241, 0.92);
    --glow-secondary: rgba(56, 189, 248, 0.78);
    --glow-tertiary: rgba(16, 185, 129, 0.55);
    --wash-color: rgba(99, 102, 241, 0.11);

    position: relative;
    overflow: hidden;
    border-radius: var(--radius-lg);
    background: var(--bg-card);
    background: var(--bg-card-glass);
    backdrop-filter: blur(16px) saturate(135%);
    -webkit-backdrop-filter: blur(16px) saturate(135%);
    border: 1px solid var(--border-subtle);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-card);
    transition:
      border-color var(--dur-med) var(--ease-out),
      box-shadow var(--dur-med) var(--ease-out),
      background-color var(--dur-med) var(--ease-out);
  }

  .spotlight-card.accent-indigo {
    --deck-border: var(--accent-indigo-border);
    --deck-accent: var(--accent-indigo);
    --deck-glow-shadow: var(--shadow-glow-indigo);
    --glow-primary: rgba(99, 102, 241, 0.95);
    --glow-secondary: rgba(56, 189, 248, 0.8);
    --glow-tertiary: rgba(16, 185, 129, 0.52);
    --wash-color: rgba(99, 102, 241, 0.11);
  }

  .spotlight-card.accent-emerald {
    --deck-border: var(--accent-emerald-border);
    --deck-accent: var(--accent-emerald);
    --deck-glow-shadow: var(--shadow-glow-emerald);
    --glow-primary: rgba(16, 185, 129, 0.95);
    --glow-secondary: rgba(56, 189, 248, 0.78);
    --glow-tertiary: rgba(99, 102, 241, 0.5);
    --wash-color: rgba(16, 185, 129, 0.1);
  }

  .spotlight-card.accent-amber {
    --deck-border: var(--accent-amber-border);
    --deck-accent: var(--accent-amber);
    --deck-glow-shadow: var(--shadow-glow-amber);
    --glow-primary: rgba(245, 158, 11, 0.95);
    --glow-secondary: rgba(251, 191, 36, 0.72);
    --glow-tertiary: rgba(99, 102, 241, 0.42);
    --wash-color: rgba(245, 158, 11, 0.09);
  }

  .spotlight-card.accent-rose {
    --deck-border: var(--accent-rose-border);
    --deck-accent: var(--accent-rose);
    --deck-glow-shadow: var(--shadow-glow-rose);
    --glow-primary: rgba(244, 63, 94, 0.95);
    --glow-secondary: rgba(251, 113, 133, 0.72);
    --glow-tertiary: rgba(99, 102, 241, 0.45);
    --wash-color: rgba(244, 63, 94, 0.09);
  }

  .spotlight-card.accent-neutral {
    --deck-border: var(--border-strong);
    --deck-accent: var(--text-secondary);
    --deck-glow-shadow: var(--shadow-card);
    --glow-primary: rgba(147, 160, 255, 0.65);
    --glow-secondary: rgba(56, 189, 248, 0.48);
    --glow-tertiary: rgba(255, 255, 255, 0.35);
    --wash-color: rgba(255, 255, 255, 0.04);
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
  }

  .spotlight-card.active {
    border-color: var(--deck-border);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--deck-glow-shadow);
  }

  .spotlight-card.active.interactive:hover {
    border-color: var(--deck-accent);
  }

  /* 21st.dev GlowingEffect pointer-tracked border highlight */
  .glow-border {
    pointer-events: none;
    position: absolute;
    inset: -1px;
    border-radius: inherit;
    padding: 1.25px;
    background: radial-gradient(
      260px circle at var(--mx, 50%) var(--my, 50%),
      var(--glow-primary) 0%,
      var(--glow-secondary) 38%,
      var(--glow-tertiary) 64%,
      transparent 82%
    );
    -webkit-mask:
      linear-gradient(#fff 0 0) content-box,
      linear-gradient(#fff 0 0);
    -webkit-mask-composite: xor;
    mask:
      linear-gradient(#fff 0 0) content-box,
      linear-gradient(#fff 0 0);
    mask-composite: exclude;
    opacity: 0;
    transition: opacity 220ms var(--ease-out);
    z-index: 1;
  }

  .spotlight-card.interactive.hovering .glow-border {
    opacity: 0.95;
  }

  :global(:root[data-theme='light']) .spotlight-card.interactive.hovering .glow-border {
    opacity: 0.65;
  }

  /* Subtle interior pointer spotlight wash */
  .glow-wash {
    pointer-events: none;
    position: absolute;
    inset: 0;
    border-radius: inherit;
    background: radial-gradient(
      340px circle at var(--mx, 50%) var(--my, 50%),
      var(--wash-color) 0%,
      transparent 72%
    );
    opacity: 0;
    transition: opacity 240ms var(--ease-out);
    z-index: 1;
  }

  .spotlight-card.interactive.hovering .glow-wash {
    opacity: 1;
  }

  :global(:root[data-theme='light']) .spotlight-card.interactive.hovering .glow-wash {
    opacity: 0.55;
  }

  /* Luminous top specular rim highlight */
  .deck-specular {
    pointer-events: none;
    position: absolute;
    top: 0;
    left: 8%;
    right: 8%;
    height: 1px;
    background: linear-gradient(
      90deg,
      transparent 0%,
      var(--deck-accent) 32%,
      var(--accent-cyan) 68%,
      transparent 100%
    );
    opacity: 0.16;
    transition: opacity var(--dur-med) var(--ease-out);
    z-index: 2;
  }

  .spotlight-card.active .deck-specular {
    opacity: 0.9;
  }

  .deck-content {
    position: relative;
    z-index: 3;
    height: 100%;
  }

  @media (prefers-reduced-motion: reduce) {
    .spotlight-card,
    .glow-border,
    .glow-wash,
    .deck-specular {
      transition: none;
    }
    .glow-border,
    .glow-wash {
      display: none;
    }
  }
</style>
