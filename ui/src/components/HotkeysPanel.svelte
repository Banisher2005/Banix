<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { HotkeyBinding } from '../lib/ipc';
  import { Icon } from '../lib/icons';

  export let bindings: HotkeyBinding[] = [
    { id: 1, label: 'Toggle mic mute', combo: 'Ctrl+Shift+M', mode: 'toggle-mute', targetKind: 'source', targetIndex: 0 },
    { id: 2, label: 'Soundboard push-to-play', combo: 'F9', mode: 'push-to-play', targetKind: 'source', targetIndex: 7 },
  ];

  const dispatch = createEventDispatcher<{
    register: HotkeyBinding;
  }>();
</script>

<section class="panel" aria-label="Hotkeys">
  <div class="head">
    <div class="head-title">
      <Icon name="settings" size={14} class="head-icon" />
      <h2>Hotkeys</h2>
    </div>
    <span class="hint">Anti-cheat safe global keys</span>
  </div>

  <div class="list">
    {#each bindings as b}
      <div class="row">
        <span class="lbl">{b.label}</span>
        <code>{b.combo}</code>
        <button type="button" on:click={() => dispatch('register', b)}>Bind</button>
      </div>
    {/each}
  </div>
</section>

<style>
  .panel {
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    padding: 14px;
  }
  .head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 8px;
    gap: 8px;
  }
  .head-title {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .head-title :global(.head-icon) {
    color: var(--accent-primary);
  }
  h2 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .hint {
    font-size: 11px;
    color: var(--text-secondary);
  }
  .list {
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 6px 8px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-card);
    font-size: 11.5px;
    color: var(--text-primary);
  }
  .lbl {
    flex: 1 1 auto;
  }
  code {
    background: var(--bg-input);
    border: 1px solid var(--border-subtle);
    padding: 2px 6px;
    border-radius: var(--radius-control);
    color: var(--accent-text);
    font-size: 11px;
  }
  button {
    background: var(--bg-elevated);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 4px 10px;
    font-size: 11px;
    cursor: pointer;
  }
  button:hover {
    background: var(--bg-hover);
  }
</style>
