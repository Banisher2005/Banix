<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { Icon } from '../lib/icons';

  export let presets: string[] = [];
  export let activePreset = '';

  let newName = '';

  const dispatch = createEventDispatcher<{
    load: { name: string };
    save: { name: string };
  }>();

  function onSave() {
    const clean = newName.trim() || activePreset || 'default';
    dispatch('save', { name: clean });
    newName = '';
  }

  function onKeydown(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      e.preventDefault();
      onSave();
    }
  }
</script>

<div class="presets-bar" aria-label="Presets">
  <span class="preset-ico" aria-hidden="true">
    <Icon name="preset" size={13} />
  </span>

  <select
    class="preset-select"
    aria-label="Select preset"
    value={presets.length > 0 ? activePreset : ''}
    on:change={(e) => {
      if (e.currentTarget.value) dispatch('load', { name: e.currentTarget.value });
    }}
  >
    {#if presets.length === 0}
      <option value="">default (unsaved)</option>
    {/if}
    {#each presets as p (p)}
      <option value={p}>{p}</option>
    {/each}
  </select>

  <span class="divider" aria-hidden="true"></span>

  <input
    class="preset-input"
    type="text"
    placeholder="New preset..."
    bind:value={newName}
    aria-label="New preset name"
    on:keydown={onKeydown}
  />

  <button type="button" class="save-btn" on:click={onSave}>
    <span>Save preset</span>
  </button>
</div>

<style>
  .presets-bar {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    padding: 3px 4px 3px 9px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.03);
  }

  .preset-ico {
    display: inline-flex;
    color: var(--accent-indigo-ink);
    flex-shrink: 0;
  }

  .preset-select {
    background: transparent;
    color: var(--text-primary);
    border: none;
    border-radius: var(--radius-pill);
    padding: 4px 6px;
    font-size: 11.5px;
    font-weight: 500;
    cursor: pointer;
    max-width: 132px;
  }

  .preset-select option {
    background: var(--bg-card);
    color: var(--text-primary);
  }

  .divider {
    width: 1px;
    height: 16px;
    background: var(--border-subtle);
    flex-shrink: 0;
  }

  .preset-input {
    width: 106px;
    background: var(--bg-card);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-pill);
    padding: 4px 9px;
    font-size: 11.5px;
    transition: border-color var(--dur-fast) var(--ease-out);
  }

  .preset-input::placeholder {
    color: var(--text-muted);
  }

  .preset-input:hover,
  .preset-input:focus {
    border-color: var(--border-strong);
  }

  .save-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    padding: 4px 11px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--accent-indigo-border);
    background: var(--accent-indigo-soft);
    color: var(--accent-indigo-ink);
    font-size: 11.5px;
    font-weight: 600;
    cursor: pointer;
    white-space: nowrap;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .save-btn:hover {
    background: var(--accent-indigo);
    border-color: var(--accent-indigo);
    color: var(--accent-indigo-contrast);
  }

  .save-btn:active {
    transform: scale(0.96);
  }
</style>
