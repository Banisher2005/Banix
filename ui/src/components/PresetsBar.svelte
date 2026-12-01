<script lang="ts">
  import { createEventDispatcher } from 'svelte';

  export let presets: string[] = ['default'];
  export let activePreset = 'default';

  let newName = '';

  const dispatch = createEventDispatcher<{
    load: { name: string };
    save: { name: string };
  }>();

  function onSave() {
    const clean = newName.trim() || activePreset;
    if (!clean) return;
    dispatch('save', { name: clean });
    newName = '';
  }
</script>

<div class="presets-bar" aria-label="Presets">
  <select
    aria-label="Select preset"
    value={activePreset}
    on:change={(e) => dispatch('load', { name: e.currentTarget.value })}
  >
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
  <button type="button" on:click={onSave}>Save Preset</button>
</div>

<style>
  .presets-bar {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  select,
  input,
  button {
    background: #171a20;
    color: #e6e9ef;
    border: 1px solid #2c3340;
    border-radius: 4px;
    padding: 5px 8px;
    font-size: 12px;
  }
  button {
    background: #1f242d;
    cursor: pointer;
  }
</style>
