<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import {
    SOURCE_NAMES,
    type AppAssignment,
    type AppToMicEntry,
    type LiveSession,
    type RouteEntry,
    type SourceState,
  } from '../lib/ipc';
  import { Icon } from '../lib/icons';

  export let apps: AppAssignment[] = [];
  export let sessions: LiveSession[] = [];
  export let policyAvailable = true;
  export let sources: SourceState[] = [];
  export let appToMic: AppToMicEntry[] = [];
  export let routes: RouteEntry[] = [];

  let pidInput = '';
  let exeInput = '';
  let channelInput = 2;
  let manualOpen = false;

  const dispatch = createEventDispatcher<{
    assign: { pid: number; exe: string; channel: number };
    unassign: { pid: number; channel: number };
    sendToMic: { pid: number; enabled: boolean; exe: string; displayName: string };
  }>();

  interface StripOption {
    index: number;
    label: string;
  }

  const defaultStripOptions: StripOption[] = [
    ...SOURCE_NAMES.slice(1).map((label, i) => ({ index: i + 1, label })),
    { index: 8, label: 'App 5' },
    { index: 9, label: 'App 6' },
    { index: 10, label: 'App 7' },
    { index: 11, label: 'App 8' },
  ];

  $: stripOptions = (() => {
    if (!sources || sources.length <= 1) return defaultStripOptions;
    const fromSources = sources
      .filter((s) => s.index >= 1)
      .map((s) => ({
        index: s.index,
        label: s.name || SOURCE_NAMES[s.index] || (s.index >= 8 ? `App ${s.index - 3}` : `Ch ${s.index}`),
      }));
    const seen = new Set(fromSources.map((x) => x.index));
    const extras = defaultStripOptions.filter((x) => !seen.has(x.index));
    return [...fromSources, ...extras].sort((a, b) => a.index - b.index);
  })();

  function isSentToMic(session: LiveSession): boolean {
    if (appToMic.some((a) => a.pid === session.pid && a.to_mic)) return true;
    if (session.channel >= 1 && session.channel !== 3) {
      return routes.some((r) => r.src === session.channel && r.bus === 2 && r.enabled);
    }
    return false;
  }

  function onAssign() {
    const pid = Number(pidInput);
    if (!Number.isFinite(pid) || pid <= 0) return;
    dispatch('assign', { pid, exe: exeInput.trim() || `PID ${pid}`, channel: channelInput });
    pidInput = '';
    exeInput = '';
  }

  function onSessionChannelChange(session: LiveSession, e: Event) {
    const raw = (e.currentTarget as HTMLSelectElement).value;
    if (!raw) {
      if (session.channel >= 1) {
        dispatch('unassign', { pid: session.pid, channel: session.channel });
      }
      return;
    }
    const channel = Number(raw);
    if (!Number.isFinite(channel) || channel < 1) return;
    dispatch('assign', {
      pid: session.pid,
      exe: session.display_name || session.name || `PID ${session.pid}`,
      channel,
    });
  }

  function onToggleSendToMic(session: LiveSession) {
    const currentlyOn = isSentToMic(session);
    dispatch('sendToMic', {
      pid: session.pid,
      enabled: !currentlyOn,
      exe: session.name || session.display_name || `PID ${session.pid}`,
      displayName: session.display_name || session.name || `PID ${session.pid}`,
    });
  }

  function onUnassign(session: LiveSession) {
    dispatch('unassign', { pid: session.pid, channel: session.channel });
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

<section class="panel" aria-label="App routing">
  <div class="head">
    <div class="head-left">
      <div class="head-title">
        <Icon name="app" size={15} class="head-icon" />
        <h2>Apps</h2>
        {#if sessions.length > 0}
          <span class="count-pill mono">{sessions.length} live</span>
        {/if}
      </div>
      <span class="sub">Drag onto a strip, pick a channel, or broadcast 1-click to Mic</span>
    </div>
    <button
      type="button"
      class="manual-toggle"
      class:active={manualOpen}
      aria-expanded={manualOpen}
      on:click={() => (manualOpen = !manualOpen)}
    >
      {manualOpen ? 'Hide PID' : 'By PID'}
    </button>
  </div>

  {#if sessions.length > 0}
    <ul class="session-list" data-testid="live-sessions-list">
      {#each sessions as s (s.pid)}
        {@const onMic = isSentToMic(s)}
        {@const assigned = s.channel >= 1}
        {@const label = s.display_name || s.name}
        <li
          class="session-row"
          class:assigned
          class:on-mic={onMic}
          draggable="true"
          on:dragstart={(e) => onDragStart(s, e)}
          title="Drag onto a mixer strip to route this app"
        >
          <span class="session-info">
            <span class="grip" aria-hidden="true">
              <Icon name="drag-handle" size={13} />
            </span>
            <span class="dot" class:active={s.active} title={s.active ? 'Playing audio' : 'Idle'}></span>
            <span class="app-name" title={label}>{label}</span>
            <span class="pid mono">{s.pid}</span>
          </span>

          <div class="row-actions">
            <button
              type="button"
              class="mic-pill"
              class:active={onMic}
              aria-pressed={onMic}
              aria-label={`Send ${label} to mic`}
              title={onMic ? 'Stop broadcasting app into Virtual Mic' : 'Broadcast app into Virtual Mic (1-click)'}
              on:click={() => onToggleSendToMic(s)}
            >
              <Icon name="mic" size={11} />
              <span>Mic</span>
            </button>

            <select
              class="ch-select"
              aria-label={`Assign ${s.name} (${s.pid}) to channel`}
              value={assigned ? s.channel : ''}
              on:change={(e) => onSessionChannelChange(s, e)}
            >
              <option value="">Default system</option>
              {#each stripOptions as opt (opt.index)}
                <option value={opt.index}>{opt.label}</option>
              {/each}
            </select>

            {#if assigned}
              <button
                type="button"
                class="unassign-btn"
                aria-label={`Unassign ${label}`}
                title="Unassign app from strip"
                on:click={() => onUnassign(s)}
              >
                <Icon name="x" size={12} />
              </button>
            {/if}
          </div>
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
      {#each stripOptions as opt (opt.index)}
        <option value={opt.index}>{opt.label}</option>
      {/each}
    </select>
    <button type="button" class="assign-btn" on:click={onAssign}>Assign app</button>
  </div>

  {#if apps.length > 0}
    <div class="badge-bar">
      <span class="badge" class:unavailable={!policyAvailable}>
        <Icon name={policyAvailable ? 'check-circle' : 'alert-triangle'} size={12} />
        <span>{apps.length} app{apps.length === 1 ? '' : 's'} routed cleanly via Process Loopback</span>
      </span>
    </div>
  {/if}
</section>

<style>
  .panel {
    background: var(--bg-panel);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-panel);
    padding: 14px;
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

  .head-left {
    display: flex;
    flex-direction: column;
    gap: 2px;
    min-width: 0;
  }

  .head-title {
    display: flex;
    align-items: center;
    gap: 6px;
  }

  .head-title :global(.head-icon) {
    color: var(--accent-indigo-ink);
  }

  h2 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    letter-spacing: -0.01em;
    color: var(--text-primary);
  }

  .count-pill {
    font-size: 10px;
    font-weight: 600;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }

  .sub {
    font-size: 11px;
    color: var(--text-secondary);
  }

  .manual-toggle {
    background: var(--bg-well);
    color: var(--text-secondary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-pill);
    padding: 4px 10px;
    font-size: 11px;
    font-weight: 600;
    cursor: pointer;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .manual-toggle:hover,
  .manual-toggle.active {
    background: var(--bg-hover);
    border-color: var(--border-strong);
    color: var(--text-primary);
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
    padding: 7px 9px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    font-size: 12px;
    color: var(--text-primary);
    cursor: grab;
    user-select: none;
    -webkit-user-select: none;
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .session-row:hover {
    border-color: var(--border-strong);
    background: var(--bg-hover);
  }

  .session-row.assigned {
    border-color: var(--accent-indigo-border);
  }

  .session-row.on-mic {
    border-color: var(--accent-emerald-border);
    box-shadow: inset 0 0 0 1px rgba(16, 185, 129, 0.14);
  }

  .session-row:active {
    cursor: grabbing;
  }

  .session-info {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
    flex: 1 1 auto;
  }

  .grip {
    display: inline-flex;
    color: var(--text-muted);
    user-select: none;
    flex-shrink: 0;
  }

  .dot {
    width: 7px;
    height: 7px;
    border-radius: var(--radius-pill);
    background: var(--text-muted);
    opacity: 0.5;
    flex-shrink: 0;
  }

  .dot.active {
    background: var(--accent-emerald);
    opacity: 1;
    box-shadow: 0 0 8px rgba(16, 185, 129, 0.65);
  }

  .app-name {
    font-weight: 500;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .pid {
    font-size: 10px;
    color: var(--text-muted);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-xs);
    padding: 0 4px;
    flex-shrink: 0;
  }

  .row-actions {
    display: flex;
    align-items: center;
    gap: 5px;
    flex-shrink: 0;
  }

  .mic-pill {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    height: 24px;
    padding: 0 8px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    font-size: 10.5px;
    font-weight: 600;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .mic-pill:hover {
    border-color: var(--border-strong);
    color: var(--text-primary);
  }

  .mic-pill:active {
    transform: scale(0.95);
  }

  .mic-pill.active {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: var(--shadow-glow-emerald);
  }

  .ch-select {
    height: 24px;
    background: var(--bg-well);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 0 7px;
    font-size: 11px;
    max-width: 122px;
  }

  .unassign-btn {
    width: 24px;
    height: 24px;
    padding: 0;
    display: inline-grid;
    place-items: center;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .unassign-btn:hover {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .empty-state {
    background: var(--bg-well);
    border: 1px dashed var(--border-strong);
    border-radius: var(--radius-md);
    padding: 14px;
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
    padding-top: 8px;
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

  .assign-form input,
  .assign-form select {
    background: var(--bg-well);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 5px 8px;
    font-size: 11.5px;
  }

  .assign-form input[type='number'] {
    width: 78px;
  }

  .assign-btn {
    background: var(--accent-indigo-soft);
    color: var(--accent-indigo-ink);
    border: 1px solid var(--accent-indigo-border);
    border-radius: var(--radius-sm);
    padding: 5px 10px;
    font-size: 11.5px;
    font-weight: 600;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .assign-btn:hover {
    background: var(--accent-indigo);
    color: var(--accent-indigo-contrast);
  }

  .badge-bar {
    display: flex;
    align-items: center;
    font-size: 11px;
    color: var(--text-secondary);
  }

  .badge {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    color: var(--accent-emerald-ink);
  }

  .badge.unavailable {
    color: var(--warn-text);
  }
</style>
