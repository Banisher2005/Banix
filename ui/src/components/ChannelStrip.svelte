<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { RouteEntry } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';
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
    { bus: 0, label: 'A1', title: 'Send to A1 headphones' },
    { bus: 1, label: 'A2', title: 'Send to A2 speakers' },
    { bus: 2, label: 'B1', title: 'Send to B1 virtual mic' },
  ];

  // Calibrated dB tick marks along -60 dB .. +12 dB fader travel
  const faderTicks: { label: string; topPct: number; major?: boolean }[] = [
    { label: '+12', topPct: 0, major: true },
    { label: '+6', topPct: 8.3 },
    { label: '0', topPct: 16.7, major: true },
    { label: '-6', topPct: 25 },
    { label: '-12', topPct: 33.3, major: true },
    { label: '-24', topPct: 50 },
    { label: '-48', topPct: 83.3 },
    { label: '-inf', topPct: 100 },
  ];

  function sourceIcon(idx: number): IconName {
    if (idx === 0) return 'mic';
    if (idx === 1) return 'speaker';
    if (idx === 2 || idx === 4) return 'app';
    if (idx === 3) return 'headphones';
    return 'plug';
  }

  function clampDb(db: number): number {
    return Math.round(Math.max(-60, Math.min(12, db)) * 2) / 2;
  }

  function onInput(e: Event) {
    const val = Number((e.currentTarget as HTMLInputElement).value);
    dispatch('gainChange', { index, db: val });
  }

  function onFaderKeydown(e: KeyboardEvent) {
    let next: number | null = null;
    if (e.key === 'PageUp') next = clampDb(gainDb + 6);
    else if (e.key === 'PageDown') next = clampDb(gainDb - 6);
    else if (e.key === 'Home') next = 12;
    else if (e.key === 'End') next = -60;
    else if (e.key === '0' || e.key === 'Delete') next = 0;
    if (next !== null) {
      e.preventDefault();
      dispatch('gainChange', { index, db: next });
    }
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
    if (index === 0) return;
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
      <span class="src-title">
        <Icon name={sourceIcon(index)} size={13} class="src-icon" />
        <span class="name" title={name}>{name}</span>
      </span>
      <button
        type="button"
        class="solo-btn"
        class:active={soloed}
        aria-pressed={soloed}
        title={`Solo ${name} in headphones`}
        aria-label={`Solo ${name}`}
        on:click={() => dispatch('soloToggle', { index })}
      >
        <Icon name="solo" size={12} />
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
        aria-valuetext={`${gainDb.toFixed(1)} dB`}
        title="Drag or use arrow / Page keys; double-click or press 0 to reset to 0 dB"
        on:input={onInput}
        on:keydown={onFaderKeydown}
        on:dblclick={() => dispatch('gainChange', { index, db: 0 })}
      />
    </div>
    <div class="scale-col" aria-hidden="true">
      {#each faderTicks as t}
        <span class="tick-row" class:major={t.major} style={`top: ${t.topPct}%`}>
          <i class="tick-mark"></i>
          <b class="tick-lbl">{t.label}</b>
        </span>
      {/each}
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
        title={locked ? 'Locked (Mix-Minus prevents chat echo into virtual mic)' : t.title}
        on:pointerdown={() => !locked && press(fKey)}
        on:click={() => {
          press(fKey);
          toggleSend(t.bus);
        }}
      >
        <span>{t.label}</span>
        {#if active}
          <Icon name="check" size={11} />
        {/if}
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
    <Icon name={muted ? 'mute' : 'speaker'} size={13} />
    <span>{muted ? 'Muted' : 'Mute'}</span>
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
    gap: 8px;
    padding: 9px 6px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-card);
    min-width: 90px;
    flex: 1 1 92px;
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
  .src-title {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    min-width: 0;
  }
  .src-title :global(.src-icon) {
    color: var(--text-secondary);
  }
  .name {
    font-size: 12.5px;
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
    display: grid;
    place-items: center;
    border-radius: var(--radius-control);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-secondary);
    cursor: pointer;
    flex-shrink: 0;
  }
  .solo-btn.active {
    background: var(--accent-primary);
    border-color: var(--accent-primary);
    color: var(--accent-ink);
  }
  .db {
    font-size: 11px;
    font-variant-numeric: tabular-nums;
    color: var(--text-secondary);
  }
  .strip-body {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 4px;
    height: 136px;
    padding: 4px 0;
  }
  .fader-col {
    display: flex;
    align-items: center;
  }
  .scale-col {
    position: relative;
    width: 28px;
    height: 118px;
    margin: 5px 0;
    font-size: 9px;
    font-variant-numeric: tabular-nums;
    color: var(--text-muted);
    user-select: none;
  }
  .tick-row {
    position: absolute;
    left: 0;
    transform: translateY(-50%);
    display: flex;
    align-items: center;
    gap: 2px;
    line-height: 1;
  }
  .tick-mark {
    display: inline-block;
    width: 4px;
    height: 1px;
    background: var(--fader-tick);
  }
  .tick-row.major .tick-mark {
    width: 7px;
    background: var(--text-secondary);
  }
  .tick-lbl {
    font-weight: 500;
  }
  .tick-row.major .tick-lbl {
    color: var(--text-secondary);
  }
  .send-chips {
    display: flex;
    gap: 3px;
  }
  .chip {
    flex: 1 1 0%;
    padding: 4px 3px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 2px;
    border-radius: var(--radius-control);
    border: 1px solid var(--border-subtle);
    background: var(--bg-input);
    color: var(--text-secondary);
    font-size: 10.5px;
    font-weight: 600;
    cursor: pointer;
    transition: transform 90ms ease, background-color 120ms ease, border-color 120ms ease;
  }
  .chip.active {
    background: var(--accent-soft);
    border-color: var(--accent-border);
    color: var(--accent-text);
  }
  .chip.locked {
    opacity: 0.45;
    cursor: not-allowed;
    text-decoration: line-through;
  }
  .mute-btn {
    padding: 5px 6px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 5px;
    border-radius: var(--radius-control);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-size: 11.5px;
    font-weight: 500;
    cursor: pointer;
    transition: transform 90ms ease, background-color 120ms ease, border-color 120ms ease;
  }
  .mute-btn:hover {
    background: var(--bg-hover);
  }
  .mute-btn.muted {
    background: var(--danger-soft);
    border-color: var(--danger-border);
    color: var(--danger-text);
    font-weight: 600;
  }
  .chip.is-pressed,
  .mute-btn.is-pressed {
    transform: scale(0.96);
  }
  .chip.is-pending,
  .mute-btn.is-pending {
    opacity: 0.72;
  }
  .chip.is-error,
  .mute-btn.is-error {
    border-color: var(--danger);
  }
  .app-pills {
    display: flex;
    align-items: center;
    gap: 4px;
    font-size: 10.5px;
  }
  .app-pill {
    flex: 1 1 auto;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    padding: 2px 6px;
    border-radius: var(--radius-control);
    background: var(--bg-input);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }
  .app-more {
    flex-shrink: 0;
    color: var(--text-muted);
    font-variant-numeric: tabular-nums;
  }
</style>
