<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { BUS_NAMES, SOURCE_NAMES, type RouteEntry } from '../lib/ipc';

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

<section class="card" aria-label="Routing matrix">
  <div class="card-head">
    <h2>Routing Matrix</h2>
    <span class="hint">B1 Virtual Mic excludes Chat (mix-minus)</span>
  </div>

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
                {locked ? 'Mix-Minus' : active ? 'On' : 'Off'}
              </button>
            </td>
          {/each}
        </tr>
      {/each}
    </tbody>
  </table>
</section>

<style>
  .card {
    background: #171a20;
    border: 1px solid #232832;
    border-radius: 6px;
    padding: 12px;
  }
  .card-head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    margin-bottom: 10px;
    gap: 8px;
  }
  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
    color: #e6e9ef;
  }
  .hint {
    font-size: 11px;
    color: #8b93a6;
  }
  .matrix {
    width: 100%;
    border-collapse: collapse;
    font-size: 12px;
  }
  th {
    text-align: left;
    font-weight: 500;
    color: #8b93a6;
    padding: 4px 6px;
    border-bottom: 1px solid #232832;
  }
  td {
    padding: 4px 6px;
  }
  .src-label {
    color: #e6e9ef;
    font-weight: 500;
  }
  .cell-btn {
    width: 100%;
    padding: 4px 8px;
    border-radius: 4px;
    border: 1px solid #2a303c;
    background: #101216;
    color: #8b93a6;
    font-size: 11px;
    cursor: pointer;
  }
  .cell-btn.active {
    background: #1d3557;
    border-color: #3b82f6;
    color: #e6f0ff;
  }
  .cell-btn.locked {
    background: #22161b;
    border-color: #6b2434;
    color: #fca5a5;
    cursor: not-allowed;
  }
</style>
