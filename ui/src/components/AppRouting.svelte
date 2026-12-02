<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { SOURCE_NAMES, type AppAssignment, type LiveSession } from '../lib/ipc';

  export let apps: AppAssignment[] = [];
  export let sessions: LiveSession[] = [];
  export let policyAvailable = true;

  let pidInput = '';
  let exeInput = '';
  let channelInput = 2;
  let manualOpen = false;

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

  function onDragStart(session: LiveSession, e: DragEvent) {
    const payload = JSON.stringify({
      pid: session.pid,
      exe: session.display_name || session.name || `PID ${session.pid}`,
    });
    if (e.dataTransfer) {
      e.dataTransfer.effectAllowed = 'copyMove';
      e.dataTransfer.setData('application/x-banix-app', payload);
      e.dataTransfer.setData('text/plain', payload);
    }
  }
</script>

<section class="card" aria-label="App routing">
  <div class="head">
    <div>
      <h2>Apps</h2>
      <span class="sub">Drag an app onto a mixer strip or pick a channel</span>
    </div>
    <button
      type="button"
      class="manual-toggle"
      aria-expanded={manualOpen}
      on:click={() => (manualOpen = !manualOpen)}
    >
      {manualOpen ? 'Hide PID' : 'By PID'}
    </button>
  </div>

  {#if sessions.length > 0}
    <ul class="session-list" data-testid="live-sessions-list">
      {#each sessions as s}
        <li
          class="session-row"
          draggable="true"
          on:dragstart={(e) => onDragStart(s, e)}
          title="Drag onto a mixer strip to route this app"
        >
          <span class="session-info">
            <span class="grip" aria-hidden="true">::</span>
            <span class="dot" class:active={s.active}></span>
            <span class="app-name" title={s.display_name || s.name}>{s.display_name || s.name}</span>
            <span class="pid">{s.pid}</span>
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
    <div class="empty-state" data-testid="empty-sessions-state">
      <p>No active app audio streams yet.</p>
      <span>Start a game, browser, or voice chat playing sound to route it individually.</span>
    </div>
  {/if}

  <div class="assign-form" class:collapsed={!manualOpen}>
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
    <div class="badge-bar">
      <span class="badge" class:unavailable={!policyAvailable}>
        {apps.length} app{apps.length === 1 ? '' : 's'} routed cleanly via Process Loopback
      </span>
    </div>
  {/if}
</section>

<style>
  .card {
    background: var(--bg-surface);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    padding: 12px;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 8px;
  }
  h2 {
    margin: 0;
    font-size: 13px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .sub {
    font-size: 11px;
    color: var(--text-secondary);
  }
  .manual-toggle {
    background: var(--bg-elevated);
    color: var(--text-secondary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 3px 8px;
    font-size: 11px;
    cursor: pointer;
    flex-shrink: 0;
  }
  .session-list {
    list-style: none;
    margin: 0;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .session-row {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
    padding: 6px 8px;
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    font-size: 12px;
    color: var(--text-primary);
    cursor: grab;
    user-select: none;
    -webkit-user-select: none;
  }
  .session-row:active {
    cursor: grabbing;
  }
  .session-info {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }
  .grip {
    color: var(--text-muted);
    font-size: 11px;
    user-select: none;
  }
  .dot {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: var(--text-muted);
    flex-shrink: 0;
  }
  .dot.active {
    background: var(--ok);
  }
  .app-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .pid {
    font-size: 10.5px;
    font-variant-numeric: tabular-nums;
    color: var(--text-muted);
    flex-shrink: 0;
  }
  .empty-state {
    background: var(--bg-elevated);
    border: 1px dashed var(--border-subtle);
    border-radius: var(--radius-md);
    padding: 12px;
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .empty-state p {
    margin: 0 0 2px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .assign-form {
    display: flex;
    gap: 6px;
    flex-wrap: wrap;
    padding-top: 6px;
    border-top: 1px solid var(--border-subtle);
  }
  .assign-form.collapsed {
    position: absolute;
    width: 1px;
    height: 1px;
    overflow: hidden;
    clip: rect(0, 0, 0, 0);
    white-space: nowrap;
  }
  input,
  select,
  button {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 4px 8px;
    font-size: 11.5px;
  }
  input[type='number'] {
    width: 72px;
  }
  button {
    background: var(--bg-elevated);
    cursor: pointer;
  }
  button:hover {
    background: var(--bg-hover);
  }
  .badge-bar {
    font-size: 11px;
    color: var(--ok-text);
  }
  .badge.unavailable {
    color: var(--warn-text);
  }
</style>
