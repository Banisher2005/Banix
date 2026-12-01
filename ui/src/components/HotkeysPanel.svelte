<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { HotkeyBinding } from '../lib/ipc';

  export let bindings: HotkeyBinding[] = [
    { id: 1, label: 'Toggle Mic Mute', combo: 'Ctrl+Shift+M', mode: 'toggle-mute', targetKind: 'source', targetIndex: 0 },
    { id: 2, label: 'Soundboard Push-to-Play', combo: 'F9', mode: 'push-to-play', targetKind: 'source', targetIndex: 7 },
  ];

  const dispatch = createEventDispatcher<{
    register: HotkeyBinding;
  }>();
</script>

<section class="card" aria-label="Hotkeys">
  <div class="head">
    <h2>Hotkeys</h2>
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
  .card {
    background: var(--bg-surface);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    padding: 12px;
  }
  .head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 8px;
    gap: 8px;
  }
  h2 {
    margin: 0;
    font-size: 13px;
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
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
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
    border-radius: var(--radius-sm);
    color: var(--accent-primary);
    font-size: 11px;
  }
  button {
    background: var(--bg-surface);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 4px 10px;
    font-size: 11px;
    cursor: pointer;
  }
  button:hover {
    background: var(--bg-hover);
  }
</style>
