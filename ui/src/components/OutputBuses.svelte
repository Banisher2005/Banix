<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import { BUS_NAMES, type AudioDevice, type BusState } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';
  import { LevelMeter, Slider, SpotlightCard } from './ui';

  export let buses: BusState[] = [];
  export let renderDevices: AudioDevice[] = [];
  export let busPeaks: number[] = [0, 0, 0, 0];
  export let busRms: number[] = [0, 0, 0, 0];
  export let busClipMask = 0;

  let addDeviceId = '';

  const dispatch = createEventDispatcher<{
    delayChange: { bus: number; ms: number };
    delay: { bus: number; delayMs: number };
    deviceChange: { bus: number; deviceId: string };
    busMuteToggle: { bus: number; muted: boolean };
    busGain: { bus: number; db: number };
    busLinkMaster: { bus: number; linked: boolean };
    addOutput: { device_id: string };
    removeOutput: { bus: number };
  }>();

  function isPhysicalBus(b: BusState): boolean {
    return b.is_physical !== undefined ? b.is_physical : b.index !== 2 && b.index !== 3;
  }

  function isVirtualCableDevice(d: AudioDevice): boolean {
    const lower = d.name.toLowerCase();
    return lower.includes('cable input') || lower.includes('vb-audio') || lower.includes('banix');
  }

  function getBusLabel(b: BusState): string {
    if (b.index === 0) return 'A1 Headphones';
    if (b.index === 1) return 'A2 Speakers';
    if (b.index === 2) return 'B1 Virtual Mic';
    if (b.index === 3) return 'B2 Stream';
    if (b.name && b.name.trim()) return b.name;
    return BUS_NAMES[b.index] ?? `A${b.index - 1} Output`;
  }

  function getBusBadge(b: BusState): string {
    if (b.index === 0) return 'A1';
    if (b.index === 1) return 'A2';
    if (b.index === 2) return 'B1';
    if (b.index === 3) return 'B2';
    return `A${b.index - 1}`;
  }

  function isDeviceMissing(deviceId: string): boolean {
    if (!deviceId || deviceId === 'none') return false;
    return renderDevices.length > 0 && !renderDevices.some((d) => d.id === deviceId || d.name === deviceId);
  }

  function busIcon(b: BusState): IconName {
    if (b.index === 0) return 'headphones';
    if (b.index === 2) return 'mic';
    if (b.index === 3) return 'radio';
    const dev = renderDevices.find((d) => d.id === b.device_id);
    if (dev?.is_bluetooth) return 'bluetooth';
    if (dev?.name.toLowerCase().includes('hdmi') || dev?.name.toLowerCase().includes('monitor')) {
      return 'monitor';
    }
    if (dev?.name.toLowerCase().includes('usb')) return 'usb';
    return 'speaker';
  }

  function formatDb(db: number): string {
    if (db <= -59.5) return '-inf dB';
    return `${db > 0 ? '+' : ''}${db.toFixed(1)} dB`;
  }

  $: activePhysicalBuses = buses
    .filter((b) => isPhysicalBus(b) && (b.active || Boolean(b.device_id) || b.index === 0))
    .sort((a, b) => a.index - b.index);

  $: virtualBuses = buses
    .filter((b) => b.index === 2 || b.index === 3)
    .sort((a, b) => a.index - b.index);

  $: displayedBuses = [...activePhysicalBuses, ...virtualBuses];

  $: assignedPhysicalIds = new Set(
    activePhysicalBuses.map((b) => b.device_id).filter((id) => Boolean(id)),
  );

  $: availableAddDevices = (() => {
    const physicalCandidates = renderDevices.filter(
      (d) => !isVirtualCableDevice(d) && !assignedPhysicalIds.has(d.id),
    );
    if (physicalCandidates.length > 0) return physicalCandidates;
    return renderDevices.filter((d) => !assignedPhysicalIds.has(d.id));
  })();

  $: canAddMorePhysical = activePhysicalBuses.length < 14;

  $: if (addDeviceId && !availableAddDevices.some((d) => d.id === addDeviceId)) {
    addDeviceId = '';
  }

  function handleAddOutput() {
    const targetId = addDeviceId || availableAddDevices[0]?.id || '';
    if (!targetId) return;
    dispatch('addOutput', { device_id: targetId });
    addDeviceId = '';
  }

  function emitDelay(busIdx: number, ms: number) {
    dispatch('delayChange', { bus: busIdx, ms });
    dispatch('delay', { bus: busIdx, delayMs: ms });
  }
</script>

<section class="panel" aria-label="Output buses">
  <div class="card-head">
    <div class="head-left">
      <div class="title-row">
        <Icon name="speaker" size={15} class="head-icon" />
        <h2>Outputs Rack</h2>
        <span class="count-pill mono">
          {activePhysicalBuses.length} physical
        </span>
      </div>
      <span class="hint">Unlimited physical outputs (A1–A14) &amp; virtual buses</span>
    </div>
  </div>

  <div class="add-output-bar" data-testid="add-physical-output-bar">
    <select
      class="add-select"
      aria-label="Select physical output to add"
      bind:value={addDeviceId}
      disabled={!canAddMorePhysical || availableAddDevices.length === 0}
    >
      {#if availableAddDevices.length === 0}
        <option value="">
          {renderDevices.length === 0
            ? 'No render devices detected'
            : 'All available render devices added'}
        </option>
      {:else}
        <option value="">Pick output device to add...</option>
        {#each availableAddDevices as dev (dev.id)}
          <option value={dev.id}>{dev.name}</option>
        {/each}
      {/if}
    </select>
    <button
      type="button"
      class="add-btn"
      data-testid="add-physical-output-btn"
      disabled={!canAddMorePhysical || availableAddDevices.length === 0}
      on:click={handleAddOutput}
    >
      <Icon name="plus" size={13} />
      <span>Add Physical Output</span>
    </button>
  </div>

  <div class="bus-list">
    {#each displayedBuses as b (b.index)}
      {@const physical = isPhysicalBus(b)}
      {@const busLabel = getBusLabel(b)}
      {@const missing = isDeviceMissing(b.device_id)}
      {@const clipping = (busClipMask & (1 << b.index)) !== 0}
      {@const linked = b.linked_to_master ?? true}
      {@const canRemove = physical && b.index !== 0}
      {@const cardAccent = b.muted || clipping ? 'rose' : b.index === 2 ? 'emerald' : b.index === 3 ? 'amber' : 'indigo'}

      <SpotlightCard
        active={!b.muted && (b.active || Boolean(b.device_id))}
        accent={cardAccent}
        padding="sm"
        testId={`bus-row-${b.index}`}
        className={missing ? 'bus-card-missing' : ''}
      >
        <div class="bus-card">
          <div class="bus-top">
            <div class="bus-title">
              <span
                class="bus-badge mono"
                class:virtual={!physical}
                class:b1={b.index === 2}
                class:b2={b.index === 3}
              >
                {getBusBadge(b)}
              </span>
              <Icon name={busIcon(b)} size={13} class="bus-icon" />
              <span class="bus-name" title={busLabel}>{busLabel}</span>
              {#if missing}
                <span
                  class="tag warn"
                  title="Previously assigned output device is disconnected"
                >
                  <Icon name="alert-triangle" size={11} />
                  <span>Unplugged</span>
                </span>
              {/if}
              {#if clipping && !b.muted}
                <span class="tag danger mono">CLIP</span>
              {/if}
            </div>

            <div class="bus-controls">
              {#if physical}
                <button
                  type="button"
                  class="pill-btn link-btn"
                  class:active={linked}
                  aria-pressed={linked}
                  title={linked
                    ? 'Linked to Physical Master volume'
                    : 'Independent from Physical Master volume'}
                  on:click={() => dispatch('busLinkMaster', { bus: b.index, linked: !linked })}
                >
                  <Icon name={linked ? 'link' : 'unlink'} size={11} />
                  <span>Link Master</span>
                </button>
              {/if}

              <button
                type="button"
                class="pill-btn mute-btn"
                class:muted={b.muted}
                aria-pressed={b.muted}
                on:click={() => dispatch('busMuteToggle', { bus: b.index, muted: !b.muted })}
              >
                <Icon name={b.muted ? 'volume-x' : 'volume-2'} size={12} />
                <span>{b.muted ? 'Muted' : 'Mute'}</span>
              </button>

              {#if canRemove}
                <button
                  type="button"
                  class="icon-btn remove-btn"
                  aria-label={`Remove ${busLabel}`}
                  title={`Remove ${busLabel}`}
                  on:click={() => dispatch('removeOutput', { bus: b.index })}
                >
                  <Icon name="trash" size={12} />
                </button>
              {/if}
            </div>
          </div>

          <select
            class="dev-select"
            aria-label={`${busLabel} device`}
            value={b.device_id}
            on:change={(e) =>
              dispatch('deviceChange', { bus: b.index, deviceId: e.currentTarget.value })}
          >
            <option value="">Default / unassigned</option>
            {#if missing}
              <option value={b.device_id}>Disconnected device (reconnect or pick new)</option>
            {/if}
            {#each renderDevices as dev (dev.id)}
              <option value={dev.id}>{dev.name}</option>
            {/each}
          </select>

          <LevelMeter
            level={busRms[b.index] ?? busPeaks[b.index] ?? 0}
            peak={busPeaks[b.index] ?? 0}
            {clipping}
            muted={b.muted}
            segments={24}
            compact
          />

          <div class="sliders-grid">
            <Slider
              value={b.gain_db}
              min={-60}
              max={12}
              step={0.5}
              zeroValue={0}
              accent={b.index === 2 ? 'emerald' : 'indigo'}
              label="Gain"
              valueText={formatDb(b.gain_db)}
              ariaLabel={`${busLabel} gain`}
              on:input={(e) => dispatch('busGain', { bus: b.index, db: e.detail.value })}
            />

            <Slider
              value={b.delay_ms}
              min={0}
              max={500}
              step={0.5}
              accent="amber"
              label="Delay sync"
              valueText={`${b.delay_ms.toFixed(1)} ms`}
              ariaLabel={`${busLabel} delay ms`}
              on:input={(e) => emitDelay(b.index, e.detail.value)}
            />
          </div>
        </div>
      </SpotlightCard>
    {/each}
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
    align-items: flex-start;
    gap: 8px;
  }

  .head-left {
    display: flex;
    flex-direction: column;
    gap: 2px;
  }

  .title-row {
    display: flex;
    align-items: center;
    gap: 7px;
  }

  .title-row :global(.head-icon) {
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
    font-size: 10.5px;
    font-weight: 600;
    padding: 1px 7px;
    border-radius: var(--radius-pill);
    background: var(--accent-indigo-soft);
    border: 1px solid var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .hint {
    font-size: 11px;
    color: var(--text-secondary);
  }

  .add-output-bar {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 6px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px dashed var(--border-strong);
  }

  .add-select {
    flex: 1 1 auto;
    min-width: 0;
    background: var(--bg-card);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 5px 8px;
    font-size: 11.5px;
  }

  .add-btn {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    flex-shrink: 0;
    padding: 5px 10px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--accent-indigo-border);
    background: var(--accent-indigo-soft);
    color: var(--accent-indigo-ink);
    font-size: 11.5px;
    font-weight: 600;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .add-btn:hover:not(:disabled) {
    background: var(--accent-indigo);
    border-color: var(--accent-indigo);
    color: var(--accent-indigo-contrast);
  }

  .add-btn:active:not(:disabled) {
    transform: scale(0.97);
  }

  .add-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .bus-list {
    display: flex;
    flex-direction: column;
    gap: 9px;
  }

  .bus-list :global(.bus-card-missing) {
    border-color: var(--accent-amber-border);
  }

  .bus-card {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }

  .bus-top {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    flex-wrap: wrap;
  }

  .bus-title {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .bus-title :global(.bus-icon) {
    color: var(--text-secondary);
  }

  .bus-badge {
    font-size: 10px;
    font-weight: 700;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
    background: var(--accent-indigo-soft);
    border: 1px solid var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    flex-shrink: 0;
  }

  .bus-badge.b1 {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .bus-badge.b2 {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .bus-name {
    font-size: 12px;
    font-weight: 600;
    color: var(--text-primary);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .tag {
    display: inline-flex;
    align-items: center;
    gap: 3px;
    font-size: 10px;
    font-weight: 600;
    padding: 1px 6px;
    border-radius: var(--radius-pill);
  }

  .tag.warn {
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .tag.danger {
    background: var(--accent-rose-soft);
    border: 1px solid var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .bus-controls {
    display: flex;
    align-items: center;
    gap: 4px;
    flex-shrink: 0;
  }

  .pill-btn,
  .icon-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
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
      transform 90ms var(--ease-spring);
  }

  .icon-btn {
    width: 24px;
    padding: 0;
  }

  .pill-btn:hover,
  .icon-btn:hover {
    border-color: var(--border-strong);
    color: var(--text-primary);
    background: var(--bg-elevated);
  }

  .pill-btn:active,
  .icon-btn:active {
    transform: scale(0.95);
  }

  .link-btn.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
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

  .remove-btn:hover {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .dev-select {
    width: 100%;
    background: var(--bg-well);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 6px 8px;
    font-size: 11.5px;
    transition: border-color var(--dur-fast) var(--ease-out);
  }

  .dev-select:hover {
    border-color: var(--border-strong);
  }

  .sliders-grid {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 10px;
    padding-top: 2px;
  }

  @media (max-width: 520px) {
    .sliders-grid {
      grid-template-columns: 1fr;
    }
  }
</style>
