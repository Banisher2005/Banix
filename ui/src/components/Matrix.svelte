<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import {
    BUS_NAMES,
    SOURCE_NAMES,
    type BusState,
    type RouteEntry,
    type SourceState,
  } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';

  export let routes: RouteEntry[] = [];
  export let sourceCount = 6;
  export let sources: SourceState[] = [];
  export let activeBuses: BusState[] = [];

  const dispatch = createEventDispatcher<{
    routeToggle: { src: number; bus: number; enabled: boolean; gainDb: number };
  }>();

  interface MatrixBusCol {
    index: number;
    short: string;
    fullName: string;
    isVirtual: boolean;
  }

  interface MatrixSourceRow {
    index: number;
    name: string;
  }

  function isPhysicalBus(b: BusState): boolean {
    return b.is_physical !== undefined ? b.is_physical : b.index !== 2 && b.index !== 3;
  }

  function busShortLabel(idx: number): string {
    if (idx === 0) return 'A1';
    if (idx === 1) return 'A2';
    if (idx === 2) return 'B1';
    if (idx === 3) return 'B2';
    return `A${idx - 1}`;
  }

  function busFullName(idx: number, name?: string): string {
    if (idx === 0) return 'A1 Headphones';
    if (idx === 1) return 'A2 Speakers';
    if (idx === 2) return 'B1 Virtual Mic';
    if (idx === 3) return 'B2 Stream';
    return name || BUS_NAMES[idx] || `A${idx - 1} Output`;
  }

  function sourceIcon(idx: number): IconName {
    if (idx === 0) return 'mic';
    if (idx === 1) return 'speaker';
    if (idx === 2 || idx === 4) return 'app';
    if (idx === 3) return 'headphones';
    return 'layers';
  }

  const fallbackCols: MatrixBusCol[] = [0, 1, 2, 3].map((idx) => ({
    index: idx,
    short: busShortLabel(idx),
    fullName: busFullName(idx),
    isVirtual: idx === 2 || idx === 3,
  }));

  $: busColumns = (() => {
    if (!activeBuses || activeBuses.length === 0) return fallbackCols;

    const filtered = activeBuses.filter(
      (b) => b.active || Boolean(b.device_id) || b.index <= 3,
    );
    const list = filtered.length > 0 ? filtered : activeBuses;

    const physical = list
      .filter((b) => isPhysicalBus(b))
      .sort((a, b) => a.index - b.index);
    const virtual = list
      .filter((b) => !isPhysicalBus(b))
      .sort((a, b) => a.index - b.index);

    const cols: MatrixBusCol[] = [...physical, ...virtual].map((b) => ({
      index: b.index,
      short: busShortLabel(b.index),
      fullName: busFullName(b.index, b.name),
      isVirtual: !isPhysicalBus(b),
    }));

    return cols.length > 0 ? cols : fallbackCols;
  })();

  $: sourceRows = (() => {
    if (sources && sources.length > 0) {
      return sources.map((s) => ({
        index: s.index,
        name: s.name || SOURCE_NAMES[s.index] || (s.index >= 8 ? `App ${s.index - 3}` : `Ch ${s.index}`),
      })) as MatrixSourceRow[];
    }
    const count = Math.max(1, sourceCount);
    return Array.from({ length: count }, (_, idx) => ({
      index: idx,
      name: SOURCE_NAMES[idx] ?? (idx >= 8 ? `App ${idx - 3}` : `Ch ${idx}`),
    })) as MatrixSourceRow[];
  })();

  function isEnabled(src: number, bus: number): boolean {
    const r = routes.find((x) => x.src === src && x.bus === bus);
    return r ? r.enabled : false;
  }

  function isMixMinusLocked(src: number, bus: number): boolean {
    // Pitfall P1: Chat (index 3) -> B1 Virtual Mic (index 2) is permanently locked off
    return src === 3 && bus === 2;
  }

  function toggleCell(src: number, bus: number) {
    if (isMixMinusLocked(src, bus)) return;
    const cur = routes.find((x) => x.src === src && x.bus === bus);
    const next = !(cur?.enabled ?? false);
    dispatch('routeToggle', { src, bus, enabled: next, gainDb: cur?.gain_db ?? 0 });
  }
</script>

<section class="panel" aria-label="Routing matrix">
  <div class="card-head">
    <div class="head-title">
      <Icon name="layers" size={14} class="head-icon" />
      <h2>Routing Matrix</h2>
      <span class="meta-pill mono">{sourceRows.length}×{busColumns.length}</span>
    </div>
    <span class="hint">
      <Icon name="shield" size={11} />
      <span>B1 Virtual Mic automatically blocks Chat (Mix-Minus)</span>
    </span>
  </div>

  <div class="table-wrap">
    <table class="matrix">
      <thead>
        <tr>
          <th class="col-src">Source</th>
          {#each busColumns as col (col.index)}
            <th title={col.fullName}>
              <div class="bus-th">
                <span
                  class="col-badge mono"
                  class:b1={col.index === 2}
                  class:b2={col.index === 3}
                >
                  {col.short}
                </span>
                <span class="col-sub">{col.fullName.replace(/^(A\d+|B\d+)\s*/, '')}</span>
              </div>
            </th>
          {/each}
        </tr>
      </thead>
      <tbody>
        {#each sourceRows as src (src.index)}
          <tr>
            <td class="src-label">
              <span class="src-cell">
                <Icon name={sourceIcon(src.index)} size={12} class="src-ico" />
                <span>{src.name}</span>
              </span>
            </td>
            {#each busColumns as col (col.index)}
              {@const locked = isMixMinusLocked(src.index, col.index)}
              {@const active = !locked && isEnabled(src.index, col.index)}
              <td>
                <button
                  type="button"
                  class="cell-btn"
                  class:active
                  class:virtual={col.isVirtual}
                  class:locked
                  disabled={locked}
                  aria-label={`${src.name} to ${col.fullName}`}
                  aria-pressed={active}
                  data-testid={`route-${src.index}-${col.index}`}
                  on:click={() => toggleCell(src.index, col.index)}
                >
                  {#if locked}
                    <Icon name="shield" size={11} />
                    <span>Mix-Minus</span>
                  {:else if active}
                    <Icon name="check" size={11} />
                    <span>On</span>
                  {:else}
                    <span>Off</span>
                  {/if}
                </button>
              </td>
            {/each}
          </tr>
        {/each}
      </tbody>
    </table>
  </div>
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

  .card-head {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
  }

  .head-title {
    display: flex;
    align-items: center;
    gap: 7px;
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

  .meta-pill {
    font-size: 10px;
    font-weight: 600;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }

  .hint {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 11px;
    color: var(--text-secondary);
  }

  .table-wrap {
    overflow-x: auto;
    border-radius: var(--radius-md);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
  }

  .matrix {
    width: 100%;
    border-collapse: collapse;
    font-size: 11.5px;
  }

  th,
  td {
    padding: 6px 6px;
    text-align: center;
    border-bottom: 1px solid var(--border-subtle);
  }

  tbody tr:last-child td {
    border-bottom: none;
  }

  tbody tr:hover td {
    background: rgba(255, 255, 255, 0.02);
  }

  th {
    background: var(--bg-card);
    color: var(--text-secondary);
    font-weight: 600;
    font-size: 11px;
    padding: 7px 6px;
  }

  .col-src {
    text-align: left;
    padding-left: 10px;
  }

  .bus-th {
    display: inline-flex;
    flex-direction: column;
    align-items: center;
    gap: 2px;
  }

  .col-badge {
    font-size: 10px;
    font-weight: 700;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    background: var(--accent-indigo-soft);
    border: 1px solid var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .col-badge.b1 {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .col-badge.b2 {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .col-sub {
    font-size: 9.5px;
    font-weight: 500;
    color: var(--text-muted);
    max-width: 82px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .src-label {
    text-align: left;
    padding-left: 10px;
    color: var(--text-primary);
    font-weight: 600;
    white-space: nowrap;
  }

  .src-cell {
    display: inline-flex;
    align-items: center;
    gap: 6px;
  }

  .src-cell :global(.src-ico) {
    color: var(--text-muted);
  }

  .cell-btn {
    width: 100%;
    min-width: 74px;
    height: 26px;
    padding: 0 8px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 4px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-subtle);
    background: var(--bg-card);
    color: var(--text-muted);
    font-size: 10.5px;
    font-weight: 600;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .cell-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
    color: var(--text-primary);
  }

  .cell-btn:active:not(:disabled) {
    transform: scale(0.96);
  }

  .cell-btn.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.08);
  }

  .cell-btn.active.virtual {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .cell-btn.locked {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    cursor: not-allowed;
    font-size: 10px;
  }
</style>
