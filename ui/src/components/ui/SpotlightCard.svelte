<script context="module" lang="ts">
  type PointerSubscriber = (x: number, y: number, active: boolean) => void;

  const subscribers = new Set<PointerSubscriber>();
  let listening = false;
  let rafPending: number | null = null;
  let pointerX = -9999;
  let pointerY = -9999;
  let pointerActive = false;

  function flushPointer() {
    rafPending = null;
    for (const notify of subscribers) {
      notify(pointerX, pointerY, pointerActive);
    }
  }

  function scheduleFlush() {
    if (rafPending !== null) return;
    if (typeof requestAnimationFrame === 'function') {
      rafPending = requestAnimationFrame(flushPointer);
    } else {
      flushPointer();
    }
  }

  function handleWindowPointerMove(e: PointerEvent) {
    pointerX = e.clientX;
    pointerY = e.clientY;
    pointerActive = true;
    scheduleFlush();
  }

  function handleWindowPointerLeave() {
    pointerActive = false;
    scheduleFlush();
  }

  function subscribePointer(fn: PointerSubscriber): () => void {
    subscribers.add(fn);
    if (!listening && typeof window !== 'undefined') {
      listening = true;
      window.addEventListener('pointermove', handleWindowPointerMove, { passive: true });
      window.addEventListener('blur', handleWindowPointerLeave, { passive: true });
      if (typeof document !== 'undefined') {
        document.addEventListener('mouseleave', handleWindowPointerLeave, { passive: true });
      }
    }
    if (pointerActive) {
      fn(pointerX, pointerY, true);
    }
    return () => {
      subscribers.delete(fn);
      if (subscribers.size === 0 && listening && typeof window !== 'undefined') {
        listening = false;
        window.removeEventListener('pointermove', handleWindowPointerMove);
        window.removeEventListener('blur', handleWindowPointerLeave);
        if (typeof document !== 'undefined') {
          document.removeEventListener('mouseleave', handleWindowPointerLeave);
        }
        if (rafPending !== null && typeof cancelAnimationFrame === 'function') {
          cancelAnimationFrame(rafPending);
          rafPending = null;
        }
      }
    };
  }
</script>

<script lang="ts">
  import { onMount } from 'svelte';

  export let active = false;
  export let accent: 'indigo' | 'emerald' | 'amber' | 'rose' | 'neutral' = 'indigo';
  export let interactive = true;
  export let padding: 'none' | 'sm' | 'md' | 'lg' = 'md';
  export let testId = '';
  export let className = '';

  const PROXIMITY_RADIUS = 260;

  let cardEl: HTMLDivElement | null = null;
  let mx = 0;
  let my = 0;
  let proximity = 0;
  let hovering = false;

  function updateFromGlobalPointer(winX: number, winY: number, isPointerActive: boolean) {
    if (!interactive || !cardEl || !isPointerActive) {
      if (proximity !== 0) proximity = 0;
      if (hovering) hovering = false;
      return;
    }

    const rect = cardEl.getBoundingClientRect();
    if (rect.width === 0 && rect.height === 0) return;

    mx = winX - rect.left;
    my = winY - rect.top;

    const dx = Math.max(rect.left - winX, 0, winX - rect.right);
    const dy = Math.max(rect.top - winY, 0, winY - rect.bottom);
    const dist = Math.hypot(dx, dy);

    if (dist <= PROXIMITY_RADIUS) {
      const t = 1 - dist / PROXIMITY_RADIUS;
      // Smooth cubic falloff so neighboring cards softly catch light
      proximity = t * t * (3 - 2 * t);
    } else {
      proximity = 0;
    }

    hovering = dist === 0;
  }

  function onPointerEnter(e: PointerEvent) {
    if (!interactive || !cardEl) return;
    const rect = cardEl.getBoundingClientRect();
    mx = e.clientX - rect.left;
    my = e.clientY - rect.top;
    proximity = 1;
    hovering = true;
  }

  function onPointerLeave() {
    hovering = false;
  }

  onMount(() => {
    if (!interactive) return;
    return subscribePointer(updateFromGlobalPointer);
  });
</script>

<div
  bind:this={cardEl}
  class={`spotlight-card pad-${padding} accent-${accent} ${className}`.trim()}
  class:active
  class:interactive
  class:hovering
  style={`--mx:${mx}px;--my:${my}px;--prox:${proximity.toFixed(3)};`}
  data-testid={testId || undefined}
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
    --glow-primary: rgba(99, 102, 241, 0.96);
    --glow-secondary: rgba(56, 189, 248, 0.86);
    --glow-tertiary: rgba(16, 185, 129, 0.62);
    --wash-color: rgba(99, 102, 241, 0.14);

    position: relative;
    isolation: isolate;
    overflow: hidden;
    border-radius: var(--radius-lg);
    background: var(--bg-card);
    background: var(--bg-card-glass);
    backdrop-filter: blur(24px) saturate(160%);
    -webkit-backdrop-filter: blur(24px) saturate(160%);
    border: 1px solid var(--border-subtle);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      var(--shadow-card);
    transition:
      border-color var(--dur-med) var(--ease-out),
      box-shadow var(--dur-med) var(--ease-out),
      background-color var(--dur-med) var(--ease-out),
      transform var(--dur-med) var(--ease-out);
  }

  .spotlight-card.accent-indigo {
    --deck-border: var(--accent-indigo-border);
    --deck-accent: var(--accent-indigo);
    --deck-glow-shadow: var(--shadow-glow-indigo);
    --glow-primary: rgba(99, 102, 241, 0.96);
    --glow-secondary: rgba(56, 189, 248, 0.86);
    --glow-tertiary: rgba(16, 185, 129, 0.62);
    --wash-color: rgba(99, 102, 241, 0.14);
  }

  .spotlight-card.accent-emerald {
    --deck-border: var(--accent-emerald-border);
    --deck-accent: var(--accent-emerald);
    --deck-glow-shadow: var(--shadow-glow-emerald);
    --glow-primary: rgba(16, 185, 129, 0.96);
    --glow-secondary: rgba(56, 189, 248, 0.84);
    --glow-tertiary: rgba(99, 102, 241, 0.58);
    --wash-color: rgba(16, 185, 129, 0.14);
  }

  .spotlight-card.accent-amber {
    --deck-border: var(--accent-amber-border);
    --deck-accent: var(--accent-amber);
    --deck-glow-shadow: var(--shadow-glow-amber);
    --glow-primary: rgba(245, 158, 11, 0.95);
    --glow-secondary: rgba(251, 191, 36, 0.78);
    --glow-tertiary: rgba(56, 189, 248, 0.48);
    --wash-color: rgba(245, 158, 11, 0.12);
  }

  .spotlight-card.accent-rose {
    --deck-border: var(--accent-rose-border);
    --deck-accent: var(--accent-rose);
    --deck-glow-shadow: var(--shadow-glow-rose);
    --glow-primary: rgba(244, 63, 94, 0.95);
    --glow-secondary: rgba(251, 113, 133, 0.76);
    --glow-tertiary: rgba(99, 102, 241, 0.5);
    --wash-color: rgba(244, 63, 94, 0.12);
  }

  .spotlight-card.accent-neutral {
    --deck-border: var(--border-strong);
    --deck-accent: var(--text-secondary);
    --deck-glow-shadow: var(--shadow-card);
    --glow-primary: rgba(147, 160, 255, 0.72);
    --glow-secondary: rgba(56, 189, 248, 0.56);
    --glow-tertiary: rgba(16, 185, 129, 0.42);
    --wash-color: rgba(255, 255, 255, 0.06);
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

  .spotlight-card.interactive.hovering {
    transform: translateY(-1px);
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

  /* Window-wide proximity pointer-tracked rim highlight (eased multi-stop gradient) */
  .glow-border {
    pointer-events: none;
    position: absolute;
    inset: -1px;
    border-radius: inherit;
    padding: 1.4px;
    background: radial-gradient(
      340px circle at var(--mx, 50%) var(--my, 50%),
      var(--glow-primary) 0%,
      var(--glow-secondary) 28%,
      var(--glow-tertiary) 54%,
      color-mix(in srgb, var(--glow-tertiary) 32%, transparent) 72%,
      color-mix(in srgb, var(--glow-tertiary) 8%, transparent) 84%,
      transparent 94%
    );
    -webkit-mask:
      linear-gradient(#fff 0 0) content-box,
      linear-gradient(#fff 0 0);
    -webkit-mask-composite: xor;
    mask:
      linear-gradient(#fff 0 0) content-box,
      linear-gradient(#fff 0 0);
    mask-composite: exclude;
    opacity: calc(var(--prox, 0) * 0.96);
    transition: opacity 90ms var(--ease-out);
    z-index: 1;
  }

  .spotlight-card:not(.interactive) .glow-border {
    opacity: 0;
  }

  :global(:root[data-theme='light']) .spotlight-card.interactive .glow-border {
    opacity: calc(var(--prox, 0) * 0.68);
  }

  /* Silky frosted-glass specular surface bloom on direct hover (eased multi-stop) */
  .glow-wash {
    pointer-events: none;
    position: absolute;
    inset: 0;
    border-radius: inherit;
    background: radial-gradient(
      380px circle at var(--mx, 50%) var(--my, 50%),
      var(--wash-color) 0%,
      color-mix(in srgb, var(--wash-color) 62%, transparent) 26%,
      color-mix(in srgb, var(--wash-color) 24%, transparent) 52%,
      color-mix(in srgb, var(--wash-color) 6%, transparent) 70%,
      transparent 86%
    );
    opacity: 0;
    transition: opacity 220ms var(--ease-out);
    z-index: 1;
  }

  .spotlight-card.interactive.hovering .glow-wash {
    opacity: 1;
  }

  :global(:root[data-theme='light']) .spotlight-card.interactive.hovering .glow-wash {
    opacity: 0.55;
  }

  /* Luminous top specular rim highlight (eased multi-stop rolloff) */
  .deck-specular {
    pointer-events: none;
    position: absolute;
    top: 0;
    left: 6%;
    right: 6%;
    height: 1px;
    background: linear-gradient(
      90deg,
      transparent 0%,
      color-mix(in srgb, var(--deck-accent) 18%, transparent) 14%,
      color-mix(in srgb, var(--deck-accent) 72%, transparent) 30%,
      var(--deck-accent) 44%,
      var(--accent-cyan) 58%,
      color-mix(in srgb, var(--accent-cyan) 68%, transparent) 72%,
      color-mix(in srgb, var(--accent-cyan) 16%, transparent) 86%,
      transparent 100%
    );
    opacity: 0.18;
    transition: opacity var(--dur-med) var(--ease-out);
    z-index: 2;
  }

  .spotlight-card.active .deck-specular {
    opacity: 0.94;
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
    .spotlight-card.interactive.hovering {
      transform: none;
    }
    .glow-border,
    .glow-wash {
      display: none;
    }
  }
</style>
