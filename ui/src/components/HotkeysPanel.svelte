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
    <span class="hint">RegisterHotKey & Raw Input (no hooks, anti-cheat safe)</span>
  </div>

  <div class="list">
    {#each bindings as b}
      <div class="row">
        <span>{b.label}</span>
        <span class="meta">{b.mode}</span>
        <code>{b.combo}</code>
        <button type="button" on:click={() => dispatch('register', b)}>Bind</button>
      </div>
    {/each}
  </div>
</section>

<style>
  .card {
    background: #171a20;
    border: 1px solid #232832;
    border-radius: 6px;
    padding: 12px;
  }
  .head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 10px;
  }
  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .hint {
    font-size: 11px;
    color: #8b93a6;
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
    background: #101216;
    border-radius: 4px;
    font-size: 12px;
    color: #e6e9ef;
  }
  .meta {
    color: #8b93a6;
    font-size: 11px;
  }
  code {
    background: #1f242d;
    padding: 2px 6px;
    border-radius: 3px;
    color: #93c5fd;
  }
  button {
    background: #1f242d;
    color: #e6e9ef;
    border: 1px solid #2c3340;
    border-radius: 4px;
    padding: 4px 8px;
    font-size: 11px;
    cursor: pointer;
  }
</style>
