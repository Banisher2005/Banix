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
</script>

<div class="presets-bar" aria-label="Presets">
  <span class="preset-ico" aria-hidden="true">
    <Icon name="preset" size={14} />
  </span>
  <select
    aria-label="Select preset"
    value={presets.length > 0 ? activePreset : ''}
    on:change={(e) => {
      if (e.currentTarget.value) dispatch('load', { name: e.currentTarget.value });
    }}
  >
    {#if presets.length === 0}
      <option value="">default (unsaved)</option>
    {/if}
    {#each presets as p}
      <option value={p}>{p}</option>
    {/each}
  </select>

  <input
    type="text"
    placeholder="Preset name"
    bind:value={newName}
    aria-label="New preset name"
  />
  <button type="button" on:click={onSave}>Save preset</button>
</div>

<style>
  .presets-bar {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .preset-ico {
    display: inline-flex;
    color: var(--accent-primary);
  }
  select,
  input,
  button {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-control);
    padding: 5px 8px;
    font-size: 11.5px;
  }
  input {
    width: 112px;
  }
  button {
    background: var(--bg-elevated);
    cursor: pointer;
    font-weight: 500;
  }
  button:hover {
    background: var(--bg-hover);
  }
</style>
