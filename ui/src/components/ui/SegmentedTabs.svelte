<script context="module" lang="ts">
  export interface SegmentedTabItem {
    id: string;
    label: string;
    icon?: string;
    badge?: string | number | null;
    badgeTone?: 'indigo' | 'emerald' | 'amber' | 'rose' | 'neutral';
    testId?: string;
  }
</script>

<script lang="ts">
  import { createEventDispatcher, onDestroy, onMount, tick } from 'svelte';
  import { ICONS, Icon, type IconName } from '../../lib/icons';

  export let tabs: SegmentedTabItem[] = [];
  export let activeId = '';

  const dispatch = createEventDispatcher<{
    select: { id: string };
  }>();

  let tablistEl: HTMLDivElement | null = null;
  let tabEls: Array<HTMLButtonElement | null> = [];
  let pillLeft = 0;
  let pillWidth = 0;
  let pillReady = false;
  let resizeObserver: ResizeObserver | null = null;

  function isValidIcon(name?: string): name is IconName {
    return Boolean(name && name in ICONS);
  }

  function hasBadge(badge?: string | number | null): boolean {
    return badge !== undefined && badge !== null && badge !== '';
  }

  function selectTab(id: string) {
    if (id === activeId) return;
    dispatch('select', { id });
  }

  function measureActivePill() {
    const activeIdx = tabs.findIndex((t) => t.id === activeId);
    const el = activeIdx >= 0 ? tabEls[activeIdx] : null;
    if (!el || el.offsetWidth <= 0) {
      pillWidth = 0;
      pillReady = false;
      return;
    }
    pillLeft = el.offsetLeft;
    pillWidth = el.offsetWidth;
    pillReady = true;
  }

  async function syncPill() {
    await tick();
    measureActivePill();
  }

  // Re-measure whenever activeId or tabs (labels/badges) change
  $: activeId, tabs, void syncPill();

  onMount(() => {
    void syncPill();

    if (typeof ResizeObserver !== 'undefined' && tablistEl) {
      try {
        resizeObserver = new ResizeObserver(() => {
          measureActivePill();
        });
        resizeObserver.observe(tablistEl);
      } catch {
        resizeObserver = null;
      }
    }

    const onResize = () => measureActivePill();
    if (typeof window !== 'undefined') {
      window.addEventListener('resize', onResize, { passive: true });
    }

    return () => {
      if (typeof window !== 'undefined') {
        window.removeEventListener('resize', onResize);
      }
    };
  });

  onDestroy(() => {
    if (resizeObserver) {
      resizeObserver.disconnect();
      resizeObserver = null;
    }
  });

  function handleKeyDown(event: KeyboardEvent, idx: number) {
    if (tabs.length < 2) return;
    let nextIdx = -1;
    if (event.key === 'ArrowRight') nextIdx = (idx + 1) % tabs.length;
    else if (event.key === 'ArrowLeft') nextIdx = (idx - 1 + tabs.length) % tabs.length;
    else if (event.key === 'Home') nextIdx = 0;
    else if (event.key === 'End') nextIdx = tabs.length - 1;

    if (nextIdx >= 0) {
      event.preventDefault();
      const target = tabs[nextIdx];
      if (target) {
        dispatch('select', { id: target.id });
        tabEls[nextIdx]?.focus();
      }
    }
  }
</script>

<div bind:this={tablistEl} class="segmented-tabs" role="tablist">
  <span
    class="sliding-pill"
    class:ready={pillReady}
    style={`transform:translateX(${pillLeft}px);width:${pillWidth}px;`}
    aria-hidden="true"
  ></span>

  {#each tabs as tab, idx (tab.id)}
    {@const active = tab.id === activeId}
    {@const tone = tab.badgeTone ?? 'neutral'}
    <button
      bind:this={tabEls[idx]}
      type="button"
      role="tab"
      aria-selected={active}
      tabindex={active ? 0 : -1}
      data-testid={tab.testId || undefined}
      class="seg-tab"
      class:active
      class:fallback-active={active && !pillReady}
      on:click={() => selectTab(tab.id)}
      on:keydown={(e) => handleKeyDown(e, idx)}
    >
      {#if isValidIcon(tab.icon)}
        <Icon name={tab.icon} size={14} class="seg-icon" />
      {/if}
      <span class="seg-label">{tab.label}</span>
      {#if hasBadge(tab.badge)}
        <span class={`seg-badge tone-${tone} mono`}>{tab.badge}</span>
      {/if}
    </button>
  {/each}
</div>

<style>
  .segmented-tabs {
    position: relative;
    isolation: isolate;
    display: inline-flex;
    align-items: center;
    gap: 3px;
    padding: 3px;
    border-radius: 10px;
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    box-shadow: var(--bezel-recessed);
    max-width: 100%;
    overflow-x: auto;
    overflow-y: hidden;
  }

  /* Animated Sliding Frosted Pill — Concentric (10px - 3px = 7px) + Hue-Tinted Elevation */
  .sliding-pill {
    position: absolute;
    top: 3px;
    bottom: 3px;
    left: 0;
    border-radius: 7px;
    background: linear-gradient(
      180deg,
      rgba(99, 102, 241, 0.28) 0%,
      rgba(79, 84, 198, 0.20) 38%,
      hsla(232, 30%, 15%, 0.94) 100%
    );
    border: 1px solid rgba(154, 167, 255, 0.38);
    box-shadow:
      0 3px 12px -2px rgba(99, 102, 241, 0.44),
      0 1px 6px -1px rgba(56, 189, 248, 0.18),
      inset 0 1px 0 hsla(232, 80%, 96%, 0.24);
    pointer-events: none;
    z-index: 0;
    opacity: 0;
    will-change: transform, width;
    transition:
      transform 320ms cubic-bezier(0.22, 1, 0.36, 1),
      width 320ms cubic-bezier(0.22, 1, 0.36, 1),
      opacity 180ms ease;
  }

  .sliding-pill.ready {
    opacity: 1;
  }

  :global(:root[data-theme='light']) .sliding-pill {
    background: linear-gradient(180deg, hsl(232, 45%, 100%) 0%, hsl(232, 36%, 97%) 100%);
    border-color: rgba(79, 70, 229, 0.28);
    box-shadow:
      0 3px 10px -2px rgba(79, 70, 229, 0.20),
      0 1px 3px hsla(232, 32%, 14%, 0.08),
      inset 0 1px 0 #ffffff;
  }

  .seg-tab {
    position: relative;
    z-index: 1;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    padding: 6px 12px;
    border: 1px solid transparent;
    border-radius: 7px;
    background: transparent;
    color: var(--text-secondary);
    font-size: 12.5px;
    font-weight: 500;
    line-height: 1.2;
    white-space: nowrap;
    cursor: pointer;
    transition:
      color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .seg-label {
    white-space: nowrap;
  }

  .seg-tab:hover:not(.active) {
    color: var(--text-primary);
    background: hsla(232, 45%, 94%, 0.05);
  }

  :global(:root[data-theme='light']) .seg-tab:hover:not(.active) {
    background: hsla(232, 28%, 12%, 0.05);
  }

  .seg-tab.active {
    color: var(--text-primary);
    font-weight: 600;
  }

  /* Fallback highlight when offsetWidth is 0 (e.g., jsdom / SSR before layout) */
  .seg-tab.fallback-active {
    background: var(--bg-elevated);
    border-color: var(--accent-indigo-border);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      0 2px 10px -3px rgba(99, 102, 241, 0.34);
  }

  .seg-tab :global(.seg-icon) {
    opacity: 0.74;
    transition:
      opacity var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .seg-tab.active :global(.seg-icon) {
    opacity: 1;
    color: var(--accent-indigo-ink);
  }

  .seg-tab:hover :global(.seg-icon) {
    opacity: 1;
  }

  .seg-badge {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    line-height: 1.3;
    white-space: nowrap;
    border: 1px solid transparent;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  .seg-badge.tone-neutral {
    background: hsla(232, 45%, 94%, 0.07);
    color: var(--text-secondary);
    border-color: var(--border-subtle);
  }

  :global(:root[data-theme='light']) .seg-badge.tone-neutral {
    background: hsla(232, 28%, 12%, 0.06);
  }

  .seg-badge.tone-indigo {
    background: var(--accent-indigo-soft);
    color: var(--accent-indigo-ink);
    border-color: var(--accent-indigo-border);
  }

  .seg-badge.tone-emerald {
    background: var(--accent-emerald-soft);
    color: var(--accent-emerald-ink);
    border-color: var(--accent-emerald-border);
  }

  .seg-badge.tone-amber {
    background: var(--accent-amber-soft);
    color: var(--accent-amber-ink);
    border-color: var(--accent-amber-border);
  }

  .seg-badge.tone-rose {
    background: var(--accent-rose-soft);
    color: var(--accent-rose-ink);
    border-color: var(--accent-rose-border);
  }

  @media (prefers-reduced-motion: reduce) {
    .sliding-pill,
    .seg-tab,
    .seg-tab :global(.seg-icon) {
      transition: none;
    }
  }
</style>
