<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { BusState, RouteEntry } from '../lib/ipc';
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
  export let activeBuses: BusState[] = [];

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

  interface SendTarget {
    bus: number;
    label: string;
    title: string;
    isVirtual: boolean;
  }

  function isPhysicalBus(b: BusState): boolean {
    return b.is_physical !== undefined ? b.is_physical : b.index !== 2 && b.index !== 3;
  }

  function busShortLabel(busIdx: number): string {
    if (busIdx === 0) return 'A1';
    if (busIdx === 1) return 'A2';
    if (busIdx === 2) return 'B1';
    if (busIdx === 3) return 'B2';
    return `A${busIdx - 1}`;
  }

  function busTitle(busIdx: number, busName?: string): string {
    if (busIdx === 0) return 'Send to A1 Headphones';
    if (busIdx === 1) return 'Send to A2 Speakers';
    if (busIdx === 2) return 'Send to B1 Virtual Mic';
    if (busIdx === 3) return 'Send to B2 Stream';
    return `Send to ${busName || `A${busIdx - 1} Output`}`;
  }

  const fallbackTargets: SendTarget[] = [
    { bus: 0, label: 'A1', title: 'Send to A1 Headphones', isVirtual: false },
    { bus: 1, label: 'A2', title: 'Send to A2 Speakers', isVirtual: false },
    { bus: 2, label: 'B1', title: 'Send to B1 Virtual Mic', isVirtual: true },
    { bus: 3, label: 'B2', title: 'Send to B2 Stream', isVirtual: true },
  ];

  $: sendTargets = (() => {
    if (!activeBuses || activeBuses.length === 0) return fallbackTargets;

    const physical = activeBuses
      .filter((b) => isPhysicalBus(b) && (b.active || Boolean(b.device_id) || b.index === 0))
      .sort((a, b) => a.index - b.index)
      .map((b) => ({
        bus: b.index,
        label: busShortLabel(b.index),
        title: busTitle(b.index, b.name),
        isVirtual: false,
      }));

    if (physical.length === 0) {
      physical.push({ bus: 0, label: 'A1', title: 'Send to A1 Headphones', isVirtual: false });
    }

    const b1 = activeBuses.find((b) => b.index === 2);
    const b2 = activeBuses.find((b) => b.index === 3);

    const out: SendTarget[] = [
      ...physical,
      {
        bus: 2,
        label: 'B1',
        title: busTitle(2, b1?.name),
        isVirtual: true,
      },
    ];

    if (b2 && (b2.active || Boolean(b2.device_id))) {
      out.push({
        bus: 3,
        label: 'B2',
        title: busTitle(3, b2.name),
        isVirtual: true,
      });
    }

    return out;
  })();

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
    return 'layers';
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
    const raw =
      e.dataTransfer?.getData('application/x-banix-app') || e.dataTransfer?.getData('text/plain');
    if (!raw) return;
    try {
      const parsed = JSON.parse(raw) as { pid?: number; exe?: string };
      if (parsed.pid && parsed.pid > 0) {
        dispatch('dropApp', {
          pid: parsed.pid,
          exe: parsed.exe || `PID ${parsed.pid}`,
          channel: index,
        });
      }
    } catch {
      // Ignore malformed drop payload
    }
  }
</script>

<div
  class="strip"
  class:muted
  class:soloed
  class:drop-hover={dropHover}
  data-testid={`channel-strip-${index}`}
  on:dragenter={onDragOver}
  on:dragover={onDragOver}
  on:dragleave={() => (dropHover = false)}
  on:drop={onDrop}
  role="group"
  aria-label={`${name} channel strip`}
>
  <span class="top-rail" aria-hidden="true"></span>

  <div class="strip-head">
    <div class="title-row">
      <span class="src-icon-wrap" aria-hidden="true">
        <Icon name={sourceIcon(index)} size={13} />
      </span>
      <span class="name" title={name}>{name}</span>
    </div>
    <div class="db-badge mono" class:boosted={gainDb > 0.25} class:attenuated={gainDb <= -59.5}>
      {gainDb <= -59.5 ? '-inf' : gainDb > 0 ? `+${gainDb.toFixed(1)}` : gainDb.toFixed(1)} dB
    </div>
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
          <b class="tick-lbl mono">{t.label}</b>
        </span>
      {/each}
    </div>
    <VuMeter {peak} {rms} />
  </div>

  <div
    class="send-chips"
    class:compact-grid={sendTargets.length >= 4}
    aria-label={`${name} output sends`}
  >
    {#each sendTargets as t (t.bus)}
      {@const locked = index === 3 && t.bus === 2}
      {@const active = !locked && isBusOn(t.bus)}
      {@const fKey = `route-${index}-${t.bus}`}
      <button
        type="button"
        class="chip"
        class:active
        class:virtual={t.isVirtual}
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
        {#if locked}
          <Icon name="shield" size={10} />
        {/if}
        <span class="mono">{t.label}</span>
        {#if active}
          <span class="chip-dot" aria-hidden="true"></span>
        {/if}
      </button>
    {/each}
  </div>

  <div class="action-row">
    <button
      type="button"
      class="tactile-btn solo-btn"
      class:active={soloed}
      class:is-pressed={pressedKey === `solo-${index}`}
      aria-pressed={soloed}
      title={`Solo ${name} in headphones`}
      aria-label={`Solo ${name}`}
      on:pointerdown={() => press(`solo-${index}`)}
      on:click={() => {
        press(`solo-${index}`);
        dispatch('soloToggle', { index });
      }}
    >
      <span>Solo</span>
    </button>

    <button
      type="button"
      class="tactile-btn mute-btn"
      class:muted
      class:is-pressed={pressedKey === `mute-${index}`}
      class:is-pending={Boolean(pendingKeys[`mute-${index}`])}
      class:is-error={Boolean(errorKeys[`mute-${index}`])}
      aria-pressed={muted}
      on:pointerdown={() => press(`mute-${index}`)}
      on:click={() => {
        press(`mute-${index}`);
        dispatch('muteToggle', { index, muted: !muted });
      }}
    >
      <Icon name={muted ? 'volume-x' : 'volume-2'} size={12} />
      <span>{muted ? 'Muted' : 'Mute'}</span>
    </button>
  </div>

  {#if assignedApps.length > 0}
    <div class="app-pills" title={assignedApps.join(', ')}>
      <span class="app-pill">{assignedApps[0]}</span>
      {#if assignedApps.length > 1}
        <span class="app-more mono">+{assignedApps.length - 1}</span>
      {/if}
    </div>
  {/if}
</div>

<style>
  .strip {
    position: relative;
    display: flex;
    flex-direction: column;
    gap: 8px;
    padding: 10px 8px 9px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-lg);
    min-width: 112px;
    flex: 1 1 114px;
    box-shadow: var(--shadow-card);
    overflow: hidden;
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-med) var(--ease-out);
  }

  .strip:hover {
    border-color: var(--border-strong);
    background: var(--bg-hover);
  }

  .strip.soloed {
    border-color: var(--accent-amber-border);
    box-shadow: var(--shadow-glow-amber);
  }

  .strip.muted {
    border-color: var(--accent-rose-border);
  }

  .strip.drop-hover {
    border-color: var(--accent-indigo);
    background: var(--accent-indigo-soft);
    box-shadow: var(--shadow-glow-indigo);
  }

  .top-rail {
    position: absolute;
    top: 0;
    left: 14%;
    right: 14%;
    height: 2px;
    border-radius: 0 0 2px 2px;
    background: transparent;
    transition: background-color var(--dur-med) var(--ease-out);
  }

  .strip.soloed .top-rail {
    background: var(--accent-amber);
  }

  .strip.muted .top-rail {
    background: var(--accent-rose);
  }

  .strip-head {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }

  .title-row {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .src-icon-wrap {
    width: 22px;
    height: 22px;
    border-radius: var(--radius-sm);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--accent-indigo-ink);
    display: inline-grid;
    place-items: center;
    flex-shrink: 0;
  }

  .strip.muted .src-icon-wrap {
    color: var(--accent-rose-ink);
    border-color: var(--accent-rose-border);
    background: var(--accent-rose-soft);
  }

  .name {
    font-size: 12px;
    font-weight: 600;
    letter-spacing: -0.01em;
    color: var(--text-primary);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .db-badge {
    font-size: 10.5px;
    font-weight: 600;
    color: var(--text-secondary);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 2px 6px;
    text-align: center;
  }

  .db-badge.boosted {
    color: var(--accent-amber-ink);
    border-color: var(--accent-amber-border);
    background: var(--accent-amber-soft);
  }

  .db-badge.attenuated {
    color: var(--text-muted);
  }

  .strip-body {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 5px;
    height: 140px;
    padding: 6px 4px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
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
    font-size: 8.5px;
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
    display: grid;
    grid-template-columns: repeat(3, minmax(0, 1fr));
    gap: 4px;
  }

  .send-chips.compact-grid {
    grid-template-columns: repeat(2, minmax(0, 1fr));
  }

  .chip {
    padding: 4px 5px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 3px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    font-size: 10px;
    font-weight: 600;
    cursor: pointer;
    transition:
      transform 90ms var(--ease-spring),
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .chip:hover:not(:disabled) {
    border-color: var(--border-strong);
    color: var(--text-primary);
    background: var(--bg-elevated);
  }

  .chip.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.08);
  }

  .chip.active.virtual {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .chip-dot {
    width: 5px;
    height: 5px;
    border-radius: var(--radius-pill);
    background: currentColor;
    flex-shrink: 0;
  }

  .chip.locked {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    opacity: 0.72;
    cursor: not-allowed;
  }

  .action-row {
    display: grid;
    grid-template-columns: auto 1fr;
    gap: 4px;
  }

  .tactile-btn {
    height: 27px;
    padding: 0 7px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 4px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-secondary);
    font-size: 11px;
    font-weight: 600;
    cursor: pointer;
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.05);
    transition:
      transform 90ms var(--ease-spring),
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .tactile-btn:hover {
    background: var(--bg-hover);
    border-color: var(--border-strong);
    color: var(--text-primary);
  }

  .solo-btn.active {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    box-shadow: var(--shadow-glow-amber);
  }

  .mute-btn {
    color: var(--text-primary);
  }

  .mute-btn.muted {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow: var(--shadow-glow-rose);
  }

  .chip.is-pressed,
  .tactile-btn.is-pressed {
    transform: scale(0.95);
  }

  .chip.is-pending,
  .tactile-btn.is-pending {
    opacity: 0.7;
  }

  .chip.is-error,
  .tactile-btn.is-error {
    border-color: var(--danger);
  }

  .app-pills {
    display: flex;
    align-items: center;
    gap: 4px;
    font-size: 10px;
  }

  .app-pill {
    flex: 1 1 auto;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    padding: 2px 6px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }

  .app-more {
    flex-shrink: 0;
    color: var(--accent-indigo-ink);
    font-weight: 600;
  }
</style>
