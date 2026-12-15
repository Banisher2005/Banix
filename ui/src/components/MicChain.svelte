<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { AudioDevice, MicChainState } from '../lib/ipc';
  import { Icon } from '../lib/icons';
  import { LevelMeter, Slider, SpotlightCard, Switch } from './ui';

  export let micChain: MicChainState;
  export let vadProb = 0;
  export let micPeak = 0;
  export let micRms = 0;
  export let captureDevices: AudioDevice[] = [];
  export let selectedMicDeviceId = '';
  export let gateGain = 1;
  export let grDb = 0;

  let advancedOpen = false;

  const dispatch = createEventDispatcher<{
    update: MicChainState;
    micDeviceChange: { deviceId: string };
  }>();

  $: speaking = vadProb >= 0.45;
  $: gateClosed = micChain.gate_enabled && gateGain < 0.25 && !speaking;

  function emitUpdate(patch: Partial<MicChainState>) {
    dispatch('update', { ...micChain, ...patch });
  }
</script>

<section class="mic-section" aria-label="Microphone processing">
  <SpotlightCard active={micChain.rnnoise_enabled} accent={speaking ? 'emerald' : 'indigo'} padding="md">
    <div class="mic-inner">
      <div class="top-row">
        <div class="headline">
          <div class="title-line">
            <span class="head-ico-wrap" class:speaking aria-hidden="true">
              <Icon name="mic" size={14} />
            </span>
            <h2>Mic clarity</h2>
            <span class="status-pill" class:speaking class:gated={gateClosed}>
              <span class="status-dot" aria-hidden="true"></span>
              <span>
                {speaking
                  ? 'Speech active'
                  : gateClosed
                    ? 'Gate closed'
                    : 'Quiet / ready'}
              </span>
            </span>
            {#if micChain.comp_enabled && grDb < -0.5}
              <span class="gr-pill mono" title="Compressor gain reduction">
                GR {grDb.toFixed(1)} dB
              </span>
            {/if}
          </div>
          <p class="sub">
            AI noise suppression, rumble filter, silence gate, leveler, and clip protection before B1.
          </p>
        </div>

        <div class="actions">
          <div class="clarity-pill" class:on={micChain.rnnoise_enabled}>
            <Switch
              checked={micChain.rnnoise_enabled}
              label="Voice clarity"
              ariaLabel="Voice clarity"
              accent="indigo"
              size="sm"
              on:change={(e) => emitUpdate({ rnnoise_enabled: e.detail.checked })}
            />
          </div>

          <button
            type="button"
            class="adv-btn"
            class:open={advancedOpen}
            aria-expanded={advancedOpen}
            on:click={() => (advancedOpen = !advancedOpen)}
          >
            <Icon name="sliders" size={13} />
            <span>{advancedOpen ? 'Hide advanced' : 'Advanced'}</span>
          </button>
        </div>
      </div>

      <div class="mic-test-row">
        {#if captureDevices.length > 0}
          <select
            class="mic-select"
            aria-label="Microphone input device"
            value={selectedMicDeviceId}
            on:change={(e) => dispatch('micDeviceChange', { deviceId: e.currentTarget.value })}
          >
            <option value="">Default Windows mic</option>
            {#each captureDevices as dev (dev.id)}
              <option value={dev.id}>{dev.name}</option>
            {/each}
          </select>
        {/if}

        <div class="test-meter" data-testid="mic-test-meter">
          <span class="test-label">Mic input</span>
          <LevelMeter
            level={micRms || micPeak}
            peak={micPeak}
            segments={28}
          />
        </div>
      </div>

      {#if advancedOpen}
        <div class="adv-drawer" data-testid="mic-advanced-drawer">
          <div class="dsp-card" class:enabled={micChain.hpf_enabled}>
            <div class="dsp-head">
              <div class="dsp-title">
                <span>Rumble cut HPF</span>
                <span class="dsp-unit mono">{micChain.hpf_hz} Hz</span>
              </div>
              <Switch
                checked={micChain.hpf_enabled}
                ariaLabel="Enable rumble cut HPF"
                accent="indigo"
                size="sm"
                on:change={(e) => emitUpdate({ hpf_enabled: e.detail.checked })}
              />
            </div>
            <Slider
              value={micChain.hpf_hz}
              min={20}
              max={200}
              step={5}
              disabled={!micChain.hpf_enabled}
              accent="indigo"
              ariaLabel="HPF cutoff Hz"
              valueText={`${micChain.hpf_hz} Hz`}
              on:input={(e) => emitUpdate({ hpf_hz: e.detail.value })}
            />
            <span class="help">Cuts AC hum, desk bumps, and plosive sub-bass.</span>
          </div>

          <div class="dsp-card" class:enabled={micChain.gate_enabled}>
            <div class="dsp-head">
              <div class="dsp-title">
                <span>Silence gate</span>
                <span class="dsp-unit mono">{micChain.gate_open_db.toFixed(0)} dBFS</span>
              </div>
              <Switch
                checked={micChain.gate_enabled}
                ariaLabel="Enable silence gate"
                accent="emerald"
                size="sm"
                on:change={(e) => emitUpdate({ gate_enabled: e.detail.checked })}
              />
            </div>
            <Slider
              value={micChain.gate_open_db}
              min={-70}
              max={-10}
              step={1}
              disabled={!micChain.gate_enabled}
              accent="emerald"
              ariaLabel="Gate threshold dB"
              valueText={`${micChain.gate_open_db.toFixed(0)} dBFS`}
              on:input={(e) => {
                const openDb = e.detail.value;
                emitUpdate({ gate_open_db: openDb, gate_close_db: openDb - 5 });
              }}
            />
            <span class="help">Closes mic cleanly between phrases ({(micChain.gate_close_db ?? micChain.gate_open_db - 5).toFixed(0)} dBFS close).</span>
          </div>

          <div class="dsp-card" class:enabled={micChain.comp_enabled}>
            <div class="dsp-head">
              <div class="dsp-title">
                <span>Voice leveler / Compressor</span>
                <span class="dsp-unit mono">{micChain.comp_ratio.toFixed(1)}:1</span>
              </div>
              <Switch
                checked={micChain.comp_enabled}
                ariaLabel="Enable voice leveler compressor"
                accent="indigo"
                size="sm"
                on:change={(e) => emitUpdate({ comp_enabled: e.detail.checked })}
              />
            </div>
            <div class="comp-sliders">
              <Slider
                value={micChain.comp_ratio}
                min={1}
                max={8}
                step={0.5}
                disabled={!micChain.comp_enabled}
                accent="indigo"
                label="Ratio"
                valueText={`${micChain.comp_ratio.toFixed(1)}:1`}
                ariaLabel="Compressor ratio"
                on:input={(e) => emitUpdate({ comp_ratio: e.detail.value })}
              />
              <Slider
                value={micChain.comp_threshold_db}
                min={-40}
                max={-6}
                step={1}
                disabled={!micChain.comp_enabled}
                accent="indigo"
                label="Threshold"
                valueText={`${micChain.comp_threshold_db.toFixed(0)} dB`}
                ariaLabel="Compressor threshold dB"
                on:input={(e) => emitUpdate({ comp_threshold_db: e.detail.value })}
              />
              <Slider
                value={micChain.comp_makeup_db}
                min={0}
                max={18}
                step={0.5}
                zeroValue={0}
                disabled={!micChain.comp_enabled}
                accent="indigo"
                label="Makeup gain"
                valueText={`+${micChain.comp_makeup_db.toFixed(1)} dB`}
                ariaLabel="Compressor makeup dB"
                on:input={(e) => emitUpdate({ comp_makeup_db: e.detail.value })}
              />
            </div>
          </div>

          <div class="dsp-card" class:enabled={micChain.limiter_enabled}>
            <div class="dsp-head">
              <div class="dsp-title">
                <span>Clip protection Limiter</span>
                <span class="dsp-unit mono">{micChain.limiter_ceiling_db.toFixed(1)} dB</span>
              </div>
              <Switch
                checked={micChain.limiter_enabled}
                ariaLabel="Enable clip protection limiter"
                accent="amber"
                size="sm"
                on:change={(e) => emitUpdate({ limiter_enabled: e.detail.checked })}
              />
            </div>
            <Slider
              value={micChain.limiter_ceiling_db}
              min={-6}
              max={-0.1}
              step={0.1}
              disabled={!micChain.limiter_enabled}
              accent="amber"
              ariaLabel="Limiter ceiling dB"
              valueText={`${micChain.limiter_ceiling_db.toFixed(1)} dB`}
              on:input={(e) => emitUpdate({ limiter_ceiling_db: e.detail.value })}
            />
            <span class="help">Brickwall ceiling stops shout clipping into Discord or OBS.</span>
          </div>
        </div>
      {/if}
    </div>
  </SpotlightCard>
</section>

<style>
  .mic-section {
    width: 100%;
  }

  .mic-inner {
    display: flex;
    flex-direction: column;
    gap: 12px;
  }

  .top-row {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
    flex-wrap: wrap;
  }

  .headline {
    display: flex;
    flex-direction: column;
    gap: 4px;
    flex: 1 1 220px;
    min-width: 0;
  }

  .title-line {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
  }

  .head-ico-wrap {
    width: 24px;
    height: 24px;
    border-radius: var(--radius-sm);
    background: var(--accent-indigo-soft);
    border: 1px solid var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
    display: inline-grid;
    place-items: center;
    flex-shrink: 0;
  }

  .head-ico-wrap.speaking {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  h2 {
    margin: 0;
    font-size: 13.5px;
    font-weight: 600;
    letter-spacing: -0.01em;
    color: var(--text-primary);
  }

  .status-pill {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 10.5px;
    font-weight: 600;
    padding: 2px 8px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--text-secondary);
  }

  .status-dot {
    width: 6px;
    height: 6px;
    border-radius: var(--radius-pill);
    background: var(--text-muted);
  }

  .status-pill.speaking {
    background: var(--accent-emerald-soft);
    border-color: var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .status-pill.speaking .status-dot {
    background: var(--accent-emerald);
    box-shadow: 0 0 8px rgba(16, 185, 129, 0.75);
  }

  .status-pill.gated {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .status-pill.gated .status-dot {
    background: var(--accent-amber);
  }

  .gr-pill {
    font-size: 10px;
    font-weight: 600;
    padding: 2px 7px;
    border-radius: var(--radius-pill);
    background: var(--accent-indigo-soft);
    border: 1px solid var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .sub {
    margin: 0;
    font-size: 11.5px;
    color: var(--text-secondary);
  }

  .actions {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  .clarity-pill {
    display: inline-flex;
    align-items: center;
    padding: 5px 10px;
    border-radius: var(--radius-pill);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out);
  }

  .clarity-pill.on {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
  }

  .adv-btn {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    height: 30px;
    padding: 0 11px;
    border-radius: var(--radius-pill);
    border: 1px solid var(--border-subtle);
    background: var(--bg-well);
    color: var(--text-primary);
    font-size: 11.5px;
    font-weight: 600;
    cursor: pointer;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .adv-btn:hover,
  .adv-btn.open {
    background: var(--bg-elevated);
    border-color: var(--border-strong);
  }

  .adv-btn:active {
    transform: scale(0.97);
  }

  .mic-test-row {
    display: flex;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
    width: 100%;
    min-width: 0;
  }

  .mic-select {
    background: var(--bg-well);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 6px 8px;
    font-size: 11.5px;
    max-width: 260px;
    min-width: 0;
    flex: 0 1 240px;
  }

  .test-meter {
    flex: 1 1 200px;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 10px;
  }

  .test-label {
    font-size: 11px;
    font-weight: 600;
    color: var(--text-secondary);
    white-space: nowrap;
  }

  .adv-drawer {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 10px;
    padding-top: 12px;
    border-top: 1px solid var(--border-subtle);
  }

  .dsp-card {
    display: flex;
    flex-direction: column;
    gap: 8px;
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    padding: 11px 12px;
    transition: border-color var(--dur-fast) var(--ease-out);
  }

  .dsp-card.enabled {
    border-color: var(--border-strong);
  }

  .dsp-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }

  .dsp-title {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: 12px;
    font-weight: 600;
    color: var(--text-primary);
    min-width: 0;
  }

  .dsp-unit {
    font-size: 10.5px;
    font-weight: 600;
    color: var(--accent-indigo-ink);
    background: var(--accent-indigo-soft);
    padding: 1px 6px;
    border-radius: var(--radius-pill);
  }

  .comp-sliders {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }

  .help {
    font-size: 10.5px;
    color: var(--text-muted);
    line-height: 1.35;
  }

  @media (max-width: 680px) {
    .adv-drawer {
      grid-template-columns: 1fr;
    }
  }
</style>
