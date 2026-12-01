<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { SOURCE_NAMES, type AppAssignment } from '../lib/ipc';

  export let apps: AppAssignment[] = [];
  export let policyAvailable = true;

  let pidInput = '';
  let exeInput = '';
  let channelInput = 2;

  const dispatch = createEventDispatcher<{
    assign: { pid: number; exe: string; channel: number };
  }>();

  function onAssign() {
    const pid = Number(pidInput);
    if (!Number.isFinite(pid) || pid <= 0) return;
    dispatch('assign', { pid, exe: exeInput.trim() || `PID ${pid}`, channel: channelInput });
    pidInput = '';
    exeInput = '';
  }
</script>

<section class="card" aria-label="App routing">
  <div class="head">
    <h2>Per-App Routing</h2>
    <span class="badge" class:unavailable={!policyAvailable}>
      {policyAvailable ? 'AudioPolicyConfig Ready' : 'Fallback: Process Loopback'}
    </span>
  </div>

  <div class="assign-form">
    <input type="number" min="1" placeholder="PID" bind:value={pidInput} aria-label="App PID" />
    <input type="text" placeholder="App label" bind:value={exeInput} aria-label="App name" />
    <select bind:value={channelInput} aria-label="Target channel">
      {#each SOURCE_NAMES.slice(1, 7) as name, i}
        <option value={i + 1}>{name}</option>
      {/each}
    </select>
    <button type="button" on:click={onAssign}>Assign App</button>
  </div>

  {#if apps.length > 0}
    <ul class="app-list">
      {#each apps as app}
        <li>
          <span>{app.exe} (PID {app.pid})</span>
          <span class="tag">{SOURCE_NAMES[app.channel] ?? `Ch ${app.channel}`}</span>
        </li>
      {/each}
    </ul>
  {/if}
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
    align-items: center;
    margin-bottom: 10px;
  }
  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .badge {
    font-size: 11px;
    color: #86efac;
  }
  .badge.unavailable {
    color: #fcd34d;
  }
  .assign-form {
    display: flex;
    gap: 6px;
    flex-wrap: wrap;
  }
  input,
  select,
  button {
    background: #101216;
    color: #e6e9ef;
    border: 1px solid #2c3340;
    border-radius: 4px;
    padding: 5px 8px;
    font-size: 12px;
  }
  input[type='number'] {
    width: 84px;
  }
  button {
    background: #1f242d;
    cursor: pointer;
  }
  .app-list {
    list-style: none;
    margin: 10px 0 0;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  li {
    display: flex;
    justify-content: space-between;
    font-size: 12px;
    color: #c8cfdd;
    padding: 4px 6px;
    background: #101216;
    border-radius: 4px;
  }
  .tag {
    color: #93c5fd;
  }
</style>
