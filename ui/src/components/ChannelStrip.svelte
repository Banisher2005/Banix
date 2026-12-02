<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { RouteEntry } from '../lib/ipc';
  import VuMeter from './VuMeter.svelte';

  export let index: number;
  export let name: string;
  export let gainDb = 0;
  export let muted = false;
  export let soloed = false;
  export let peak = 0;
  export let rms = 0;
  export let routes: RouteEntry[] = [];
  export let assignedApps: string[] = [];
  export let pendingKeys: Record<string, boolean> = {};
  export let errorKeys: Record<string, boolean> = {};

  let dropHover = false;
  let pressedKey = '';

  function press(key: string) {
    pressedKey = key;
    setTimeout(() => {
      if (pressedKey === key) pressedKey = '';
    }, 180);
  }

  const dispatch = createEventDispatcher<{
    gainChange: { index: number; db: number };
    muteToggle: { index: number; muted: boolean };
    soloToggle: { index: number };
    routeToggle: { src: number; bus: number; enabled: boolean; gainDb: number };
    dropApp: { pid: number; exe: string; channel: number };
  }>();

  const sendTargets = [
    { bus: 0, label: 'A1', title: 'Send to A1 Headphones' },
    { bus: 1, label: 'A2', title: 'Send to A2 Speakers' },
    { bus: 2, label: 'B1', title: 'Send to B1 Virtual Mic' },
  ];

  function onInput(e: Event) {
    const val = Number((e.currentTarget as HTMLInputElement).value);
    dispatch('gainChange', { index, db: val });
  }

  function isBusOn(bus: number): boolean {
    return routes.some((r) => r.src === index && r.bus === bus && r.enabled);
  }

  function toggleSend(bus: number) {
    if (index === 3 && bus === 2) return;
    const cur = routes.find((r) => r.src === index && r.bus === bus);
    dispatch('routeToggle', {
      src: index,
      bus,
      enabled: !(cur?.enabled ?? false),
      gainDb: cur?.gain_db ?? 0,
    });
  }

  function onDragOver(e: DragEvent) {
    if (index === 0) return; // Mic strip takes microphone hardware, not app drops
    e.preventDefault();
    if (e.dataTransfer) e.dataTransfer.dropEffect = 'move';
    dropHover = true;
  }

  function onDrop(e: DragEvent) {
    dropHover = false;
    if (index === 0) return;
    e.preventDefault();
    const raw = e.dataTransfer?.getData('application/x-banix-app') || e.dataTransfer?.getData('text/plain');
    if (!raw) return;
    try {
      const parsed = JSON.parse(raw) as { pid?: number; exe?: string };
      if (parsed.pid && parsed.pid > 0) {
        dispatch('dropApp', { pid: parsed.pid, exe: parsed.exe || `PID ${parsed.pid}`, channel: index });
      }
    } catch {
      // Ignore malformed drop payload
    }
  }
</script>

<div
  class="strip"
  class:muted
  class:drop-hover={dropHover}
  data-testid={`channel-strip-${index}`}
  on:dragenter={onDragOver}
  on:dragover={onDragOver}
  on:dragleave={() => (dropHover = false)}
  on:drop={onDrop}
  role="group"
  aria-label={`${name} channel strip`}
>
  <div class="strip-head">
    <div class="title-row">
      <span class="name" title={name}>{name}</span>
      <button
        type="button"
        class="solo-btn"
        class:active={soloed}
        aria-pressed={soloed}
        title={`Solo ${name} in headphones`}
        aria-label={`Solo ${name}`}
        on:click={() => dispatch('soloToggle', { index })}
      >
        S
      </button>
    </div>
    <span class="db">{gainDb > 0 ? `+${gainDb.toFixed(1)}` : gainDb.toFixed(1)} dB</span>
  </div>

  <div class="strip-body">
    <div class="fader-col">
      <input
        class="studio-fader-v"
        type="range"
        min="-60"
        max="12"
        step="0.5"
        value={gainDb}
        aria-label={`${name} gain`}
        on:input={onInput}
      />
    </div>
    <div class="scale-col" aria-hidden="true">
      <span style="top: 1%">+12</span>
      <span style="top: 17%">0</span>
      <span style="top: 33%">-12</span>
      <span style="top: 50%">-24</span>
      <span style="top: 83%">-48</span>
    </div>
    <VuMeter {peak} {rms} />
  </div>

  <div class="send-chips" aria-label={`${name} output sends`}>
    {#each sendTargets as t}
      {@const locked = index === 3 && t.bus === 2}
      {@const active = !locked && isBusOn(t.bus)}
      {@const fKey = `route-${index}-${t.bus}`}
      <button
        type="button"
        class="chip"
        class:active
        class:locked
        class:is-pressed={pressedKey === fKey}
        class:is-pending={Boolean(pendingKeys[fKey])}
        class:is-error={Boolean(errorKeys[fKey])}
        disabled={locked}
        aria-pressed={active}
        data-testid={`strip-send-${index}-${t.bus}`}
        title={locked ? 'Locked (Mix-Minus prevents Chat echo into Virtual Mic)' : t.title}
        on:pointerdown={() => !locked && press(fKey)}
        on:click={() => {
          press(fKey);
          toggleSend(t.bus);
        }}
      >
        {t.label}{#if active} &#10003;{/if}
      </button>
    {/each}
  </div>

  <button
    class="mute-btn"
    class:muted
    class:is-pressed={pressedKey === `mute-${index}`}
    class:is-pending={Boolean(pendingKeys[`mute-${index}`])}
    class:is-error={Boolean(errorKeys[`mute-${index}`])}
    type="button"
    aria-pressed={muted}
    on:pointerdown={() => press(`mute-${index}`)}
    on:click={() => {
      press(`mute-${index}`);
      dispatch('muteToggle', { index, muted: !muted });
    }}
  >
    {muted ? '✓ Muted' : 'Mute'}
  </button>

  {#if assignedApps.length > 0}
    <div class="app-pills" title={assignedApps.join(', ')}>
      <span class="app-pill">{assignedApps[0]}</span>
      {#if assignedApps.length > 1}
        <span class="app-more">+{assignedApps.length - 1}</span>
      {/if}
    </div>
  {/if}
</div>

<style>
  .strip {
    display: flex;
    flex-direction: column;
    gap: 7px;
    padding: 9px 8px;
    background: var(--bg-surface);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    min-width: 92px;
    flex: 1 1 96px;
    transition: border-color 120ms ease, background-color 120ms ease;
  }
  .strip.drop-hover {
    border-color: var(--accent-primary);
    background: var(--accent-soft);
  }
  .strip-head {
    display: flex;
    flex-direction: column;
    gap: 3px;
  }
  .title-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 4px;
  }
  .name {
    font-size: 13px;
    font-weight: 600;
    color: var(--text-primary);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .solo-btn {
    width: 20px;
    height: 20px;
    padding: 0;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-secondary);
    font-size: 11px;
    font-weight: 700;
    cursor: pointer;
    flex-shrink: 0;
  }
  .solo-btn.active {
    background: var(--warn-soft);
    border-color: var(--warn);
    color: var(--warn-text);
  }
  .db {
    font-size: 11px;
    font-variant-numeric: tabular-nums;
    color: var(--text-secondary);
  }
  .strip-body {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 4px;
    padding: 2px 0;
  }
  .fader-col {
    display: flex;
    align-items: center;
    justify-content: center;
  }
  .scale-col {
    position: relative;
    width: 18px;
    height: 112px;
    font-size: 9px;
    font-variant-numeric: tabular-nums;
    color: var(--text-muted);
    user-select: none;
  }
  .scale-col span {
    position: absolute;
    left: 0;
    transform: translateY(-50%);
    line-height: 1;
  }
  .send-chips {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 4px;
  }
  .chip {
    padding: 3px 2px;
    font-size: 10px;
    font-weight: 600;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-input);
    color: var(--text-secondary);
    cursor: pointer;
  }
  .chip:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }
  .chip.active {
    background: var(--accent-soft);
    border-color: var(--accent-primary);
    color: var(--text-primary);
  }
  .chip.is-pressed,
  .mute-btn.is-pressed {
    transform: scale(0.96);
    filter: brightness(1.15);
  }
  .chip.is-pending,
  .mute-btn.is-pending {
    opacity: 0.72;
  }
  .chip.is-error,
  .mute-btn.is-error {
    border-color: var(--danger);
    animation: ctrlShake 320ms ease;
  }
  @keyframes ctrlShake {
    0%, 100% { transform: translateX(0); }
    25% { transform: translateX(-3px); }
    75% { transform: translateX(3px); }
  }
  .chip.locked {
    opacity: 0.48;
    cursor: not-allowed;
    text-decoration: line-through;
  }
  .mute-btn {
    padding: 5px 8px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 12px;
    font-weight: 500;
    cursor: pointer;
  }
  .mute-btn:hover {
    background: var(--bg-hover);
  }
  .mute-btn.muted {
    background: var(--danger-soft);
    border-color: var(--danger);
    color: var(--danger-text);
  }
  .app-pills {
    display: flex;
    align-items: center;
    gap: 4px;
    font-size: 10px;
    color: var(--text-secondary);
  }
  .app-pill {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 1px 5px;
  }
  .app-more {
    color: var(--accent-primary);
    font-weight: 600;
    flex-shrink: 0;
  }
</style>
