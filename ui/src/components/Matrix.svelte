<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { BUS_NAMES, SOURCE_NAMES, type RouteEntry } from '../lib/ipc';
  import { Icon } from '../lib/icons';

  export let routes: RouteEntry[] = [];
  export let sourceCount = 6;

  const dispatch = createEventDispatcher<{
    routeToggle: { src: number; bus: number; enabled: boolean; gainDb: number };
  }>();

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
    <h2>Advanced matrix</h2>
    <span class="hint">B1 Virtual Mic automatically blocks Chat (mix-minus)</span>
  </div>

  <div class="table-wrap">
    <table class="matrix">
      <thead>
        <tr>
          <th>Source</th>
          {#each BUS_NAMES as bName}
            <th>{bName}</th>
          {/each}
        </tr>
      </thead>
      <tbody>
        {#each SOURCE_NAMES.slice(0, sourceCount) as sName, sIdx}
          <tr>
            <td class="src-label">{sName}</td>
            {#each BUS_NAMES as _, bIdx}
              {@const locked = isMixMinusLocked(sIdx, bIdx)}
              {@const active = isEnabled(sIdx, bIdx)}
              <td>
                <button
                  type="button"
                  class="cell-btn"
                  class:active
                  class:locked
                  disabled={locked}
                  aria-label={`${sName} to ${BUS_NAMES[bIdx]}`}
                  aria-pressed={active}
                  data-testid={`route-${sIdx}-${bIdx}`}
                  on:click={() => toggleCell(sIdx, bIdx)}
                >
                  {#if locked}
                    <Icon name="mute" size={11} />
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
  }
  .card-head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 8px;
    gap: 8px;
    flex-wrap: wrap;
  }
  h2 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    color: var(--text-primary);
  }
  .hint {
    font-size: 11px;
    color: var(--text-secondary);
  }
  .table-wrap {
    overflow-x: auto;
  }
  .matrix {
    width: 100%;
    border-collapse: collapse;
    font-size: 11.5px;
  }
  th,
  td {
    padding: 4px;
    text-align: center;
    border-bottom: 1px solid var(--border-subtle);
  }
  th {
    color: var(--text-secondary);
    font-weight: 600;
    font-size: 11px;
  }
  .src-label {
    text-align: left;
    color: var(--text-primary);
    font-weight: 600;
    white-space: nowrap;
  }
  .cell-btn {
    width: 100%;
    min-width: 72px;
    padding: 5px 6px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 4px;
    border-radius: var(--radius-control);
    border: 1px solid var(--border-subtle);
    background: var(--bg-input);
    color: var(--text-secondary);
    font-size: 11px;
    font-weight: 500;
    cursor: pointer;
  }
  .cell-btn:hover:not(:disabled) {
    background: var(--bg-hover);
  }
  .cell-btn.active {
    background: var(--accent-soft);
    border-color: var(--accent-border);
    color: var(--accent-text);
    font-weight: 600;
  }
  .cell-btn.locked {
    background: var(--danger-soft);
    border-color: var(--danger-border);
    color: var(--danger-text);
    cursor: not-allowed;
    font-size: 10.5px;
  }
</style>
