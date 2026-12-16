<script lang="ts">
  import { createEventDispatcher, onDestroy } from 'svelte';
  import type {
    AudioDevice,
    BusState,
    CableCheckStatus,
    EngineState,
    MetersSnapshot,
  } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';
  import { LevelMeter, Slider, SpotlightCard, Switch } from './ui';

  export let state: EngineState;
  export let devices: AudioDevice[] = [];
  export let meters: MetersSnapshot;
  export let cableStatus: CableCheckStatus | null = null;
  export let busy = false;

  const SYNC_PRESETS = [0, 120, 200, 300] as const;

  const dispatch = createEventDispatcher<{
    addOutput: { device_id: string; isDefault: boolean };
    removeOutput: { bus: number; device_id: string };
    busGain: { bus: number; db: number };
    busMute: { bus: number; muted: boolean };
    busDelay: { bus: number; delayMs: number };
    busLinkMaster: { bus: number; linked: boolean };
    physicalMaster: { db?: number; muted?: boolean };
    deviceOsVolume: { device_id: string; volume?: number; muted?: boolean };
    copyCable: { name: string };
    openSetup: void;
  }>();

  let copiedCable = false;
  let copyTimer: ReturnType<typeof setTimeout> | null = null;

  onDestroy(() => {
    if (copyTimer) clearTimeout(copyTimer);
  });

  function isVirtualCableInput(name: string): boolean {
    const lower = name.toLowerCase();
    return (
      lower.includes('cable input') ||
      lower.includes('cable in ') ||
      lower.includes('vb-audio') ||
      lower.includes('banix mic feed')
    );
  }

  function isDefaultDevice(dev: AudioDevice): boolean {
    return Boolean(
      dev.default_console || (dev as AudioDevice & { is_default?: boolean }).is_default,
    );
  }

  function isBluetoothDevice(dev: AudioDevice): boolean {
    if (dev.is_bluetooth) return true;
    return /nord|buds|airpods|\bbt\b|bluetooth|sony\s*(wh|wf)|galaxy\s*buds|bose\s*qc|beats/i.test(
      dev.name,
    );
  }

  function deviceIcon(dev: AudioDevice): IconName {
    if (isBluetoothDevice(dev)) return 'bluetooth';
    const name = dev.name;
    if (/headphone|headset|hyperx|steelseries|earphone|razer|arctis|cloud|earbud/i.test(name)) {
      return 'headphones';
    }
    if (/hdmi|displayport|\bdp\b|monitor|\blg\b|samsung|nvidia|amd\s*high|dell|asus|benq|acer/i.test(name)) {
      return 'monitor';
    }
    if (/\bdac\b|\busb\b|focusrite|scarlett|fiio|schiit|sound\s*blaster/i.test(name)) {
      return 'usb';
    }
    return 'speaker';
  }

  function slotLabel(busIndex: number): string {
    if (busIndex === 0) return 'A1';
    if (busIndex === 1) return 'A2';
    if (busIndex >= 4) return `A${busIndex - 1}`;
    return `Bus ${busIndex + 1}`;
  }

  function formatDb(db: number): string {
    if (db <= -59.5) return '-∞ dB';
    const rounded = Math.round(db * 10) / 10;
    const sign = rounded > 0 ? '+' : '';
    return `${sign}${rounded.toFixed(1)} dB`;
  }

  $: physicalDevices = (() => {
    const filtered = devices.filter(
      (d) => d.flow === 'render' && !isVirtualCableInput(d.name),
    );
    // Keep stable order: Windows default first, then preserve reported order so toggling never jumps cards
    const defaults = filtered.filter((d) => isDefaultDevice(d));
    const others = filtered.filter((d) => !isDefaultDevice(d));
    return [...defaults, ...others];
  })();

  $: physicalBuses = (state?.buses ?? []).filter(
    (b) => b.index !== 2 && b.index !== 3 && b.is_physical !== false,
  );

  $: activePhysicalBuses = physicalBuses.filter(
    (b) => b.active && Boolean(b.device_id) && b.device_id !== 'none',
  );

  $: activeCount = activePhysicalBuses.length;

  $: unpluggedBuses = activePhysicalBuses.filter(
    (b) =>
      !physicalDevices.some((d) => d.id === b.device_id || d.name === b.device_id),
  );

  $: hasActiveBluetooth = activePhysicalBuses.some((b) => {
    const dev = physicalDevices.find((d) => d.id === b.device_id || d.name === b.device_id);
    return dev ? isBluetoothDevice(dev) : false;
  });

  $: anyDelayActive = activePhysicalBuses.some((b) => (b.delay_ms ?? 0) > 0.5);

  $: masterDb = state?.physical_master?.gain_db ?? 0;
  $: masterMuted = Boolean(state?.physical_master?.muted);

  $: masterSubtitle =
    activeCount >= 2
      ? `Streaming simultaneously to ${activeCount} outputs`
      : activeCount === 1
        ? 'Streaming to 1 output. Toggle another below to play simultaneously.'
        : 'Toggle any speakers or headphones below to play audio on multiple outputs at once.';

  $: cableBus = (state?.buses ?? []).find((b) => b.index === 2);
  $: cableReady = Boolean(
    (cableStatus?.has_cable_input && cableStatus?.has_cable_output) ||
      (cableBus?.device_id && cableBus.device_id !== 'none'),
  );
  $: cableName =
    cableStatus?.cable_output_name || 'CABLE Output (VB-Audio Virtual Cable)';
  $: b1Peak = meters?.bus_peak?.[2] ?? 0;
  $: b1Rms = meters?.bus_rms?.[2] ?? b1Peak;
  $: b1Clipping = Boolean((meters?.bus_clip_mask ?? 0) & (1 << 2));

  function busForDevice(dev: AudioDevice, list: BusState[]): BusState | undefined {
    return list.find((b) => b.device_id === dev.id || b.device_id === dev.name);
  }

  function handleToggleDevice(dev: AudioDevice, bus: BusState | undefined, nextChecked: boolean) {
    if (nextChecked) {
      dispatch('addOutput', {
        device_id: dev.id,
        isDefault: isDefaultDevice(dev),
      });
    } else if (bus) {
      dispatch('removeOutput', {
        bus: bus.index,
        device_id: dev.id,
      });
    }
  }

  function handleResetAllSync() {
    for (const b of activePhysicalBuses) {
      if ((b.delay_ms ?? 0) > 0) {
        dispatch('busDelay', { bus: b.index, delayMs: 0 });
      }
    }
  }

  function handleCopyCable() {
    dispatch('copyCable', { name: cableName });
    copiedCable = true;
    if (copyTimer) clearTimeout(copyTimer);
    copyTimer = setTimeout(() => {
      copiedCable = false;
    }, 1800);
  }
</script>

<div class="outputs-hub" data-testid="outputs-hub">
  <!-- Frosted Glass Master Output Control Bar -->
  <SpotlightCard
    active={activeCount > 0}
    accent="indigo"
    padding="md"
    testId="outputs-master-card"
    className="master-section"
  >
    <div class="master-bar">
      <div class="master-info">
        <div class="master-title-row">
          <div class="title-icon-ring" class:live={activeCount > 0}>
            <Icon name="audio-split" size={18} />
          </div>
          <div class="title-text">
            <div class="title-line">
              <h1>Multi-Output Audio</h1>
              <span
                class="active-pill"
                class:live={activeCount > 0}
                data-testid="active-outputs-badge"
              >
                <span class="live-dot" aria-hidden="true"></span>
                <span>{activeCount} active</span>
              </span>
            </div>
            <p class="subtitle">{masterSubtitle}</p>
          </div>
        </div>
      </div>

      <div class="master-controls">
        <div class="master-slider-wrap">
          <Slider
            value={masterDb}
            min={-60}
            max={12}
            step={0.5}
            zeroValue={0}
            accent="indigo"
            label="Master Volume"
            valueText={masterMuted ? 'Muted' : formatDb(masterDb)}
            ariaLabel="Master output volume"
            testId="master-volume-slider"
            disabled={busy}
            on:input={(e) => dispatch('physicalMaster', { db: e.detail.value })}
          />
        </div>

        <div class="master-buttons">
          <button
            type="button"
            class="tactile-btn"
            class:is-danger={masterMuted}
            aria-pressed={masterMuted}
            disabled={busy}
            data-testid="master-mute-btn"
            on:click={() => dispatch('physicalMaster', { muted: !masterMuted })}
          >
            <Icon name={masterMuted ? 'volume-x' : 'volume-2'} size={15} />
            <span>{masterMuted ? 'Unmute All' : 'Mute All'}</span>
          </button>

          {#if anyDelayActive}
            <button
              type="button"
              class="tactile-btn amber-ghost"
              disabled={busy}
              data-testid="reset-sync-btn"
              title="Set all output sync delays back to 0 ms"
              on:click={handleResetAllSync}
            >
              <Icon name="refresh" size={14} />
              <span>Reset Sync</span>
            </button>
          {/if}
        </div>
      </div>
    </div>
  </SpotlightCard>

  <!-- Physical Playback Devices Bento Grid -->
  {#if physicalDevices.length === 0 && unpluggedBuses.length === 0}
    <SpotlightCard accent="neutral" padding="lg" interactive={false}>
      <div class="empty-outputs">
        <span class="empty-icon">
          <Icon name="speaker" size={22} />
        </span>
        <div>
          <h3>No playback devices found</h3>
          <p>Connect headphones, speakers, or Bluetooth audio. Banix detects them automatically.</p>
        </div>
      </div>
    </SpotlightCard>
  {:else}
    <div class="devices-bento" data-testid="outputs-bento-grid">
      {#each physicalDevices as device, idx (device.id)}
        {@const bus = busForDevice(device, activePhysicalBuses)}
        {@const isActive = Boolean(bus)}
        {@const isDefault = isDefaultDevice(device)}
        {@const isBt = isBluetoothDevice(device)}
        {@const linked = bus ? (bus.linked_to_master ?? true) : true}
        {@const busMuted = bus ? bus.muted : false}
        {@const hasOsVolume = typeof device.os_volume === 'number'}
        {@const osVolume = hasOsVolume ? Math.max(0, Math.min(1, device.os_volume ?? 1)) : 1}
        {@const osVolumePct = Math.round(osVolume * 100)}
        {@const osMuted = Boolean(device.os_muted)}
        {@const useOsControls = isDefault && hasOsVolume}
        {@const effectivelyMuted =
          !isActive || (useOsControls ? osMuted : busMuted || (masterMuted && linked))}
        {@const busPeak = bus ? (meters?.bus_peak?.[bus.index] ?? 0) : 0}
        {@const busRms = bus ? (meters?.bus_rms?.[bus.index] ?? busPeak) : 0}
        {@const displayPeak =
          isActive && isDefault ? Math.max(busPeak, meters?.source_peak?.[1] ?? 0) : busPeak}
        {@const displayRms =
          isActive && isDefault ? Math.max(busRms, meters?.source_rms?.[1] ?? 0) : busRms}
        {@const isClipping = bus ? Boolean((meters?.bus_clip_mask ?? 0) & (1 << bus.index)) : false}
        {@const isOsQuiet = isActive && hasOsVolume && !osMuted && osVolume < 0.15}
        {@const showOsWarning = isActive && (osMuted || isOsQuiet)}

        <SpotlightCard
          active={isActive}
          accent="indigo"
          padding="md"
          testId={`output-card-${device.id}`}
        >
          <div class="device-card" class:inactive={!isActive}>
            <div class="card-top">
              <div class="device-identity">
                <div class="device-icon-well" class:active={isActive} class:bt={isBt}>
                  <Icon name={deviceIcon(device)} size={17} />
                </div>
                <div class="device-meta">
                  <h2 class="device-name" title={device.name}>{device.name}</h2>
                  <div class="badge-row">
                    {#if isDefault}
                      <span class="badge default-badge">Windows Default</span>
                    {/if}
                    {#if bus}
                      <span class="badge slot-badge mono">Slot {slotLabel(bus.index)}</span>
                    {/if}
                    {#if isBt}
                      <span class="badge bt-badge">
                        <Icon name="bluetooth" size={11} />
                        <span>Bluetooth</span>
                      </span>
                    {/if}
                    {#if isActive && !isDefault && hasOsVolume}
                      <span
                        class="badge win-vol-badge mono"
                        class:warn-badge={osMuted || osVolume < 0.15}
                        data-testid={`win-vol-pill-${device.id}`}
                        title="Windows hardware volume for this device"
                      >
                        Win {osMuted ? 'Muted' : `${osVolumePct}%`}
                      </span>
                    {/if}
                  </div>
                </div>
              </div>

              <Switch
                checked={isActive}
                disabled={busy}
                accent="indigo"
                ariaLabel={`Enable ${device.name}`}
                testId={`output-toggle-${idx}`}
                on:change={(e) => handleToggleDevice(device, bus, e.detail.checked)}
              />
            </div>

            <div class="meter-row">
              <LevelMeter
                level={displayRms}
                peak={displayPeak}
                segments={24}
                muted={effectivelyMuted}
                clipping={isClipping}
              />
            </div>

            {#if isActive && bus}
              {#if showOsWarning}
                <div class="os-vol-warn" role="alert" data-testid={`os-vol-warn-${device.id}`}>
                  <span class="os-vol-warn-text">
                    <Icon name="alert-triangle" size={13} />
                    {#if osMuted}
                      <span>Muted in Windows</span>
                    {:else}
                      <span>Windows volume is {osVolumePct}%</span>
                    {/if}
                  </span>
                  <button
                    type="button"
                    class="os-vol-fix-btn"
                    disabled={busy}
                    data-testid={`os-vol-fix-${device.id}`}
                    on:click={() =>
                      dispatch(
                        'deviceOsVolume',
                        osMuted
                          ? osVolume < 0.15
                            ? { device_id: device.id, volume: 0.8, muted: false }
                            : { device_id: device.id, muted: false }
                          : { device_id: device.id, volume: 0.8, muted: false },
                      )}
                  >
                    {osMuted ? 'Unmute' : 'Set to 80%'}
                  </button>
                </div>
              {/if}

              <div class="card-controls">
                <div class="volume-block">
                  {#if useOsControls}
                    <div class="slider-flex">
                      <Slider
                        value={osVolumePct}
                        min={0}
                        max={100}
                        step={1}
                        zeroValue={null}
                        accent="indigo"
                        label="Volume"
                        valueText={osMuted ? 'Muted' : `${osVolumePct}%`}
                        ariaLabel={`${device.name} volume`}
                        disabled={busy}
                        on:input={(e) =>
                          dispatch('deviceOsVolume', {
                            device_id: device.id,
                            volume: e.detail.value / 100,
                          })}
                      />
                    </div>
                    <div class="inline-actions">
                      <button
                        type="button"
                        class="mini-btn"
                        class:is-danger={osMuted}
                        aria-pressed={osMuted}
                        disabled={busy}
                        title={osMuted ? 'Unmute in Windows' : 'Mute in Windows'}
                        data-testid={`output-mute-${device.id}`}
                        on:click={() =>
                          dispatch('deviceOsVolume', {
                            device_id: device.id,
                            muted: !osMuted,
                          })}
                      >
                        <Icon name={osMuted ? 'volume-x' : 'volume-2'} size={13} />
                        <span>{osMuted ? 'Muted' : 'Mute'}</span>
                      </button>

                      <button
                        type="button"
                        class="mini-btn"
                        class:is-linked={linked}
                        aria-pressed={linked}
                        disabled={busy}
                        title={linked
                          ? 'Linked to Master Volume. Click to make independent.'
                          : 'Independent volume. Click to link with Master Volume.'}
                        on:click={() =>
                          dispatch('busLinkMaster', { bus: bus.index, linked: !linked })}
                      >
                        <Icon name={linked ? 'link' : 'unlink'} size={12} />
                        <span>{linked ? 'Linked' : 'Independent'}</span>
                      </button>
                    </div>
                  {:else}
                    <div class="slider-flex">
                      <Slider
                        value={bus.gain_db}
                        min={-60}
                        max={12}
                        step={0.5}
                        zeroValue={0}
                        accent="indigo"
                        label="Volume"
                        valueText={busMuted ? 'Muted' : formatDb(bus.gain_db)}
                        ariaLabel={`${device.name} volume`}
                        disabled={busy}
                        on:input={(e) =>
                          dispatch('busGain', { bus: bus.index, db: e.detail.value })}
                      />
                    </div>
                    <div class="inline-actions">
                      <button
                        type="button"
                        class="mini-btn"
                        class:is-danger={busMuted}
                        aria-pressed={busMuted}
                        disabled={busy}
                        title={busMuted ? 'Unmute output' : 'Mute output'}
                        data-testid={`output-mute-${device.id}`}
                        on:click={() => dispatch('busMute', { bus: bus.index, muted: !busMuted })}
                      >
                        <Icon name={busMuted ? 'volume-x' : 'volume-2'} size={13} />
                        <span>{busMuted ? 'Muted' : 'Mute'}</span>
                      </button>

                      <button
                        type="button"
                        class="mini-btn"
                        class:is-linked={linked}
                        aria-pressed={linked}
                        disabled={busy}
                        title={linked
                          ? 'Linked to Master Volume. Click to make independent.'
                          : 'Independent volume. Click to link with Master Volume.'}
                        on:click={() =>
                          dispatch('busLinkMaster', { bus: bus.index, linked: !linked })}
                      >
                        <Icon name={linked ? 'link' : 'unlink'} size={12} />
                        <span>{linked ? 'Linked' : 'Independent'}</span>
                      </button>
                    </div>
                  {/if}
                </div>

                <div class="delay-block">
                  <Slider
                    value={bus.delay_ms}
                    min={0}
                    max={500}
                    step={5}
                    zeroValue={0}
                    accent="amber"
                    label="Sync Delay"
                    valueText={`${Math.round(bus.delay_ms)} ms`}
                    ariaLabel={`${device.name} sync delay ms`}
                    disabled={busy}
                    on:input={(e) =>
                      dispatch('busDelay', { bus: bus.index, delayMs: e.detail.value })}
                  />

                  <div class="sync-chips" role="group" aria-label={`Quick sync delay for ${device.name}`}>
                    {#each SYNC_PRESETS as ms}
                      <button
                        type="button"
                        class="sync-chip mono"
                        class:selected={Math.round(bus.delay_ms) === ms}
                        disabled={busy}
                        on:click={() => dispatch('busDelay', { bus: bus.index, delayMs: ms })}
                      >
                        {ms} ms
                      </button>
                    {/each}
                  </div>

                  {#if hasActiveBluetooth && !isBt}
                    <p class="sync-hint">Delay wired speakers to match Bluetooth lag</p>
                  {/if}
                </div>
              </div>
            {:else}
              <div class="inactive-hint">
                <span>Toggle on to mirror Windows audio here</span>
              </div>
            {/if}
          </div>
        </SpotlightCard>
      {/each}

      <!-- Any active physical bus whose hardware device was unplugged -->
      {#each unpluggedBuses as bus (bus.index)}
        <SpotlightCard
          active={true}
          accent="amber"
          padding="md"
          testId={`output-card-unplugged-${bus.index}`}
        >
          <div class="device-card unplugged-card">
            <div class="card-top">
              <div class="device-identity">
                <div class="device-icon-well warn">
                  <Icon name="alert-triangle" size={17} />
                </div>
                <div class="device-meta">
                  <h2 class="device-name" title={bus.device_id}>
                    {bus.name || `Output ${slotLabel(bus.index)}`}
                  </h2>
                  <div class="badge-row">
                    <span class="badge warn-badge">Disconnected</span>
                    <span class="badge slot-badge mono">Slot {slotLabel(bus.index)}</span>
                  </div>
                </div>
              </div>

              <Switch
                checked={true}
                disabled={busy}
                accent="amber"
                ariaLabel={`Remove disconnected output ${slotLabel(bus.index)}`}
                on:change={() =>
                  dispatch('removeOutput', { bus: bus.index, device_id: bus.device_id })}
              />
            </div>

            <div class="unplugged-note">
              <span>Device unplugged ({bus.device_id}). Reconnect it or toggle off to release this slot.</span>
            </div>
          </div>
        </SpotlightCard>
      {/each}
    </div>
  {/if}

  <!-- Frosted Glass Bottom Virtual Mic Dock -->
  <div class="virtual-mic-dock-wrap">
    <SpotlightCard
      active={cableReady}
      accent={cableReady ? 'emerald' : 'amber'}
      padding="sm"
      testId="virtual-mic-bar"
      className="virtual-mic-dock"
    >
      <div class="cable-bar">
        <div class="cable-status">
          <span class="cable-dot" class:ready={cableReady} aria-hidden="true"></span>
          <Icon name={cableReady ? 'mic' : 'alert-triangle'} size={15} />
          {#if cableReady}
            <span class="cable-label">
              <strong>Virtual Mic Ready:</strong>
              <code class="cable-code">{cableName}</code>
            </span>
          {:else}
            <span class="cable-label warn-text">
              <strong>Virtual Mic not configured.</strong>
              <span class="cable-sub">Run Setup Guide to install VB-Cable.</span>
            </span>
          {/if}
        </div>

        <div class="cable-meter">
          <LevelMeter
            level={b1Rms}
            peak={b1Peak}
            segments={18}
            compact={true}
            muted={!cableReady || Boolean(cableBus?.muted)}
            clipping={b1Clipping}
          />
        </div>

        <div class="cable-actions">
          {#if !cableReady}
            <button
              type="button"
              class="tactile-btn amber-solid"
              on:click={() => dispatch('openSetup')}
            >
              <Icon name="settings" size={13} />
              <span>Open Setup</span>
            </button>
          {/if}
          <button
            type="button"
            class="tactile-btn"
            class:is-success={copiedCable}
            data-testid="copy-cable-btn"
            on:click={handleCopyCable}
          >
            <Icon name={copiedCable ? 'check' : 'copy'} size={13} />
            <span>{copiedCable ? 'Copied!' : 'Copy mic name'}</span>
          </button>
        </div>
      </div>
    </SpotlightCard>
  </div>
</div>

<style>
  .outputs-hub {
    display: flex;
    flex-direction: column;
    gap: 18px;
    width: 100%;
    min-width: 0;
    flex: 1 1 auto;
  }

  .master-bar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 20px;
    flex-wrap: wrap;
  }

  .master-info {
    flex: 1 1 300px;
    min-width: 0;
  }

  .master-title-row {
    display: flex;
    align-items: center;
    gap: 12px;
  }

  /* Sleek translucent glass ring for audio-split glyph */
  .title-icon-ring {
    width: 38px;
    height: 38px;
    border-radius: var(--radius-pill);
    background: rgba(255, 255, 255, 0.03);
    border: 1px solid var(--border-subtle);
    box-shadow: inset 0 1px 0 var(--border-specular);
    color: var(--text-secondary);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    transition:
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .title-icon-ring.live {
    background: rgba(56, 189, 248, 0.06);
    border-color: rgba(125, 211, 252, 0.34);
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.16),
      0 0 18px -6px rgba(56, 189, 248, 0.45);
    color: var(--accent-cyan-ink);
  }

  :global(:root[data-theme='light']) .title-icon-ring {
    background: rgba(12, 13, 20, 0.03);
  }

  :global(:root[data-theme='light']) .title-icon-ring.live {
    background: rgba(2, 132, 199, 0.07);
    border-color: rgba(2, 132, 199, 0.32);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.85);
    color: var(--accent-cyan-ink);
  }

  .title-text {
    min-width: 0;
  }

  .title-line {
    display: flex;
    align-items: center;
    gap: 10px;
    flex-wrap: wrap;
  }

  h1 {
    margin: 0;
    font-family: var(--font-display);
    font-size: 18px;
    font-weight: 700;
    letter-spacing: -0.02em;
    color: var(--text-primary);
  }

  .subtitle {
    margin: 4px 0 0;
    font-size: 12.5px;
    color: var(--text-secondary);
  }

  .active-pill {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 2px 9px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-muted);
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  .active-pill.live {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow: 0 2px 10px -4px rgba(99, 102, 241, 0.36);
  }

  .live-dot {
    width: 6px;
    height: 6px;
    border-radius: 50%;
    background: var(--text-muted);
  }

  .active-pill.live .live-dot {
    background: var(--accent-indigo);
  }

  .master-controls {
    display: flex;
    align-items: flex-end;
    gap: 14px;
    flex-wrap: wrap;
    flex: 1 1 320px;
    justify-content: flex-end;
  }

  .master-slider-wrap {
    flex: 1 1 200px;
    max-width: 280px;
    min-width: 160px;
  }

  .master-buttons {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  /* Fluid Hardware Output Grid */
  .devices-bento {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(340px, 1fr));
    gap: 14px;
    align-items: stretch;
  }

  .device-card {
    position: relative;
    isolation: isolate;
    display: flex;
    flex-direction: column;
    gap: 12px;
    height: 100%;
  }

  .device-card.inactive {
    isolation: isolate;
    opacity: 0.86;
  }

  .card-top {
    display: flex;
    align-items: flex-start;
    justify-content: space-between;
    gap: 12px;
  }

  .device-identity {
    display: flex;
    align-items: flex-start;
    gap: 10px;
    min-width: 0;
    flex: 1;
  }

  .device-icon-well {
    width: 36px;
    height: 36px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .device-icon-well.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow:
      inset 0 1px 0 hsla(232, 80%, 96%, 0.16),
      0 4px 14px -6px rgba(99, 102, 241, 0.45);
  }

  .device-icon-well.warn {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    box-shadow: 0 4px 14px -6px rgba(245, 158, 11, 0.38);
  }

  .device-meta {
    display: flex;
    flex-direction: column;
    gap: 5px;
    min-width: 0;
    flex: 1;
  }

  .device-name {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    color: var(--text-primary);
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .badge-row {
    display: flex;
    align-items: center;
    gap: 5px;
    flex-wrap: wrap;
  }

  .badge {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    padding: 1px 7px;
    border-radius: var(--radius-pill);
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
  }

  .default-badge {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .slot-badge {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .bt-badge {
    background: var(--bg-elevated);
    border-color: var(--border-strong);
    color: var(--text-secondary);
  }

  .warn-badge {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .win-vol-badge {
    background: var(--bg-well);
    border-color: var(--border-subtle);
    color: var(--text-muted);
  }

  .win-vol-badge.warn-badge {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .os-vol-warn {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 7px 10px;
    border-radius: var(--radius-md);
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
    font-size: 11.5px;
    font-weight: 500;
  }

  .os-vol-warn-text {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .os-vol-fix-btn {
    padding: 3px 9px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--accent-amber);
    background: var(--accent-amber);
    color: var(--accent-amber-contrast);
    font-size: 11px;
    font-weight: 600;
    cursor: pointer;
    white-space: nowrap;
    flex-shrink: 0;
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.24),
      0 3px 10px -3px rgba(245, 158, 11, 0.44);
    transition:
      opacity var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .os-vol-fix-btn:hover:not(:disabled) {
    opacity: 0.9;
  }

  .os-vol-fix-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .meter-row {
    width: 100%;
  }

  .card-controls {
    display: flex;
    flex-direction: column;
    gap: 12px;
    padding-top: 2px;
  }

  .volume-block {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }

  .slider-flex {
    width: 100%;
  }

  .inline-actions {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-wrap: wrap;
  }

  .delay-block {
    display: flex;
    flex-direction: column;
    gap: 7px;
    padding-top: 10px;
    border-top: 1px solid var(--border-subtle);
  }

  .sync-chips {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 5px;
  }

  .sync-chip {
    padding: 4px 6px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-secondary);
    font-size: 11px;
    font-weight: 500;
    white-space: nowrap;
    cursor: pointer;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .sync-chip:hover:not(:disabled) {
    border-color: var(--border-strong);
    color: var(--text-primary);
    background: var(--bg-hover);
  }

  .sync-chip.selected {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(251, 191, 36, 0.24),
      0 3px 12px -4px rgba(245, 158, 11, 0.42);
  }

  .sync-chip:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .sync-hint {
    margin: 0;
    font-size: 11px;
    color: var(--accent-amber-ink);
    opacity: 0.9;
  }

  .inactive-hint {
    margin-top: auto;
    padding: 10px 12px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px dashed var(--border-subtle);
    color: var(--text-muted);
    font-size: 12px;
    text-align: center;
  }

  .unplugged-note {
    padding: 10px 12px;
    border-radius: var(--radius-md);
    background: var(--accent-amber-soft);
    border: 1px solid var(--accent-amber-border);
    color: var(--accent-amber-ink);
    font-size: 12px;
  }

  /* Buttons */
  .tactile-btn,
  .mini-btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    font-weight: 500;
    cursor: pointer;
    white-space: nowrap;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }

  .tactile-btn {
    padding: 7px 12px;
    font-size: 12.5px;
  }

  .mini-btn {
    padding: 4px 9px;
    font-size: 11.5px;
  }

  .tactile-btn:hover:not(:disabled),
  .mini-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }

  .tactile-btn:disabled,
  .mini-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .tactile-btn.is-danger,
  .mini-btn.is-danger {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
    box-shadow:
      inset 0 1px 0 rgba(253, 164, 175, 0.16),
      0 3px 12px -4px rgba(244, 63, 94, 0.36);
  }

  .mini-btn.is-linked {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    box-shadow:
      inset 0 1px 0 hsla(232, 80%, 96%, 0.16),
      0 3px 12px -4px rgba(99, 102, 241, 0.38);
  }

  .tactile-btn.amber-ghost {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
    box-shadow: 0 3px 12px -4px rgba(245, 158, 11, 0.32);
  }

  .tactile-btn.amber-solid {
    background: var(--accent-amber);
    border-color: var(--accent-amber);
    color: var(--accent-amber-contrast);
    font-weight: 600;
    box-shadow:
      inset 0 1px 0 rgba(255, 255, 255, 0.24),
      0 4px 14px -3px rgba(245, 158, 11, 0.44);
  }

  .tactile-btn.is-success {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
    box-shadow: 0 3px 12px -4px rgba(16, 185, 129, 0.36);
  }

  /* Empty State */
  .empty-outputs {
    display: flex;
    align-items: center;
    gap: 14px;
    padding: 8px 4px;
  }

  .empty-icon {
    width: 44px;
    height: 44px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-muted);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }

  .empty-outputs h3 {
    margin: 0;
    font-size: 14px;
    color: var(--text-primary);
  }

  .empty-outputs p {
    margin: 3px 0 0;
    font-size: 12.5px;
    color: var(--text-secondary);
  }

  /* Bottom Frosted Glass Virtual Mic Dock */
  .virtual-mic-dock-wrap {
    margin-top: auto;
  }

  .cable-bar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 14px;
    flex-wrap: wrap;
    padding: 2px 4px;
  }

  .cable-status {
    display: flex;
    align-items: center;
    gap: 8px;
    min-width: 0;
    flex: 1 1 260px;
    color: var(--text-primary);
  }

  .cable-dot {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: var(--accent-amber);
    flex-shrink: 0;
  }

  .cable-dot.ready {
    background: var(--accent-emerald);
  }

  .cable-label {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-wrap: wrap;
    font-size: 12.5px;
    min-width: 0;
  }

  .cable-label.warn-text {
    color: var(--accent-amber-ink);
  }

  .cable-sub {
    color: var(--text-secondary);
    font-weight: 400;
  }

  .cable-code {
    padding: 2px 7px;
    border-radius: var(--radius-xs);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    border-bottom: 2px solid var(--border-strong);
    box-shadow:
      inset 0 1px 0 var(--border-specular),
      0 1px 2px hsla(232, 48%, 2%, 0.34);
    color: var(--accent-emerald-ink);
    font-size: 11.5px;
    font-weight: 500;
    font-variant-numeric: tabular-nums slashed-zero;
    font-feature-settings: 'zero' 1, 'tnum' 1;
  }

  .cable-meter {
    width: 140px;
    flex-shrink: 0;
  }

  .cable-actions {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  @media (max-width: 760px) {
    .devices-bento {
      grid-template-columns: 1fr;
    }

    .cable-meter {
      width: 100%;
    }
  }
</style>
