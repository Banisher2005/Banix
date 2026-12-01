<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { SOURCE_NAMES, type AppAssignment, type LiveSession } from '../lib/ipc';

  export let apps: AppAssignment[] = [];
  export let sessions: LiveSession[] = [];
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

  function onSessionChannelChange(session: LiveSession, e: Event) {
    const channel = Number((e.currentTarget as HTMLSelectElement).value);
    if (!Number.isFinite(channel) || channel < 1) return;
    dispatch('assign', {
      pid: session.pid,
      exe: session.display_name || session.name || `PID ${session.pid}`,
      channel,
    });
  }
</script>

<section class="card" aria-label="App routing">
  <div class="head">
    <h2>Per-App Routing</h2>
    <span class="badge" class:unavailable={!policyAvailable}>
      {policyAvailable ? 'Process Loopback Active' : 'Fallback Mode'}
    </span>
  </div>

  {#if sessions.length > 0}
    <ul class="session-list" data-testid="live-sessions-list">
      {#each sessions as s}
        <li class="session-row">
          <span class="session-info">
            <span class="dot" class:active={s.active}></span>
            <span>{s.display_name || s.name}</span>
            <span class="pid">PID {s.pid}</span>
          </span>
          <select
            aria-label={`Assign ${s.name} (${s.pid}) to channel`}
            value={s.channel >= 1 ? s.channel : ''}
            on:change={(e) => onSessionChannelChange(s, e)}
          >
            <option value="">Default System</option>
            {#each SOURCE_NAMES.slice(1, 7) as name, i}
              <option value={i + 1}>{name}</option>
            {/each}
          </select>
        </li>
      {/each}
    </ul>
  {:else}
    <p class="empty-note">No active app audio streams detected yet. Play audio in any app to see it here.</p>
  {/if}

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
  .app-list,
  .session-list {
    list-style: none;
    margin: 0 0 10px;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .session-row {
    align-items: center;
    gap: 8px;
  }
  .session-info {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .dot {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: #4b5563;
  }
  .dot.active {
    background: #4ade80;
  }
  .pid {
    font-size: 11px;
    color: #8b93a6;
  }
  .empty-note {
    margin: 0 0 10px;
    font-size: 12px;
    color: #8b93a6;
  }
  .app-list {
    margin: 10px 0 0;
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
