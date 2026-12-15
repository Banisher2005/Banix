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
  import { createEventDispatcher } from 'svelte';
  import { ICONS, Icon, type IconName } from '../../lib/icons';

  export let tabs: SegmentedTabItem[] = [];
  export let activeId = '';

  const dispatch = createEventDispatcher<{
    select: { id: string };
  }>();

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
        const parent = (event.currentTarget as HTMLElement).parentElement;
        const buttons = parent?.querySelectorAll<HTMLButtonElement>('[role="tab"]');
        buttons?.[nextIdx]?.focus();
      }
    }
  }
</script>

<div class="segmented-tabs" role="tablist">
  {#each tabs as tab, idx (tab.id)}
    {@const active = tab.id === activeId}
    {@const tone = tab.badgeTone ?? 'neutral'}
    <button
      type="button"
      role="tab"
      aria-selected={active}
      tabindex={active ? 0 : -1}
      data-testid={tab.testId || undefined}
      class="seg-tab"
      class:active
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
    display: inline-flex;
    align-items: center;
    gap: 3px;
    padding: 3px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    max-width: 100%;
    overflow-x: auto;
  }

  .seg-tab {
    position: relative;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    padding: 6px 12px;
    border: 1px solid transparent;
    border-radius: calc(var(--radius-md) - 3px);
    background: transparent;
    color: var(--text-secondary);
    font-size: 12.5px;
    font-weight: 500;
    line-height: 1.2;
    white-space: nowrap;
    cursor: pointer;
    transition:
      color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .seg-tab:hover:not(.active) {
    color: var(--text-primary);
    background: rgba(255, 255, 255, 0.04);
  }

  :global(:root[data-theme='light']) .seg-tab:hover:not(.active) {
    background: rgba(9, 9, 11, 0.04);
  }

  .seg-tab.active {
    color: var(--text-primary);
    background: var(--bg-elevated);
    border-color: var(--border-strong);
    box-shadow:
      0 1px 2px rgba(0, 0, 0, 0.32),
      inset 0 1px 0 var(--border-specular);
  }

  :global(:root[data-theme='light']) .seg-tab.active {
    background: #ffffff;
    box-shadow: 0 1px 3px rgba(20, 21, 24, 0.08);
  }

  .seg-tab :global(.seg-icon) {
    opacity: 0.78;
    transition: opacity var(--dur-fast) var(--ease-out);
  }

  .seg-tab.active :global(.seg-icon),
  .seg-tab:hover :global(.seg-icon) {
    opacity: 1;
  }

  .seg-badge {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    font-size: 10.5px;
    font-weight: 600;
    line-height: 1.35;
    border: 1px solid transparent;
  }

  .seg-badge.tone-neutral {
    background: rgba(255, 255, 255, 0.07);
    color: var(--text-secondary);
    border-color: var(--border-subtle);
  }

  :global(:root[data-theme='light']) .seg-badge.tone-neutral {
    background: rgba(9, 9, 11, 0.06);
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
    .seg-tab,
    .seg-tab :global(.seg-icon) {
      transition: none;
    }
  }
</style>
