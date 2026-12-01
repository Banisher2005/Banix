<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { AudioDevice } from '../lib/ipc';
  import VuMeter from './VuMeter.svelte';

  export let open = false;
  export let captureDevices: AudioDevice[] = [];
  export let renderDevices: AudioDevice[] = [];
  export let selectedMicId = '';
  export let selectedHeadphoneId = '';
  export let selectedVbcableId = '';
  export let micAccessDenied = false;
  export let virtualCableDetected = false;
  export let micPeak = 0;
  export let micRms = 0;

  let step = 1;

  const dispatch = createEventDispatcher<{
    close: { completed: boolean };
    selectMic: { deviceId: string };
    selectHeadphones: { deviceId: string };
    selectVirtualMic: { deviceId: string };
    openPrivacy: void;
    openVbCableUrl: void;
  }>();
</script>

{#if open}
  <div class="backdrop" role="dialog" aria-modal="true" aria-labelledby="wizard-title" data-testid="setup-wizard">
    <div class="modal">
      <header class="wiz-head">
        <div>
          <h2 id="wizard-title">Welcome to Banix Setup</h2>
          <p class="step-label">Step {step} of 3 — ready in under 2 minutes</p>
        </div>
        <button
          type="button"
          class="ghost"
          on:click={() => dispatch('close', { completed: false })}
        >
          Skip setup
        </button>
      </header>

      <div class="progress-dots" aria-hidden="true">
        <span class:active={step >= 1}></span>
        <span class:active={step >= 2}></span>
        <span class:active={step >= 3}></span>
      </div>

      {#if step === 1}
        <div class="wiz-body">
          <h3>1. Pick your Microphone & Headphones</h3>
          <p class="desc">Choose the devices you speak into and listen with. Leave defaults if unsure.</p>

          <label class="field">
            <span>Microphone (Input)</span>
            <select
              aria-label="Wizard Microphone"
              value={selectedMicId}
              on:change={(e) => dispatch('selectMic', { deviceId: e.currentTarget.value })}
            >
              <option value="">Default Windows Microphone</option>
              {#each captureDevices as dev}
                <option value={dev.id}>{dev.name}</option>
              {/each}
            </select>
          </label>

          <label class="field">
            <span>Headphones (A1 Output)</span>
            <select
              aria-label="Wizard Headphones"
              value={selectedHeadphoneId}
              on:change={(e) => dispatch('selectHeadphones', { deviceId: e.currentTarget.value })}
            >
              <option value="">Default Windows Playback</option>
              {#each renderDevices as dev}
                <option value={dev.id}>{dev.name}</option>
              {/each}
            </select>
          </label>

          {#if micAccessDenied}
            <div class="alert warn">
              <span>Windows Microphone Privacy is blocking desktop access.</span>
              <button type="button" on:click={() => dispatch('openPrivacy')}>
                Open Microphone Privacy
              </button>
            </div>
          {/if}
        </div>
      {:else if step === 2}
        <div class="wiz-body">
          <h3>2. Virtual Microphone Cable (B1)</h3>
          <p class="desc">
            Discord and OBS read your cleaned voice from a virtual cable output. The No-Driver
            Edition pairs cleanly with VB-Cable (free virtual cable).
          </p>

          {#if virtualCableDetected}
            <div class="alert ok">
              <span>Virtual cable detected! Select it below for B1 Virtual Mic:</span>
            </div>
            <label class="field">
              <span>B1 Virtual Mic Output Target</span>
              <select
                aria-label="Wizard Virtual Cable"
                value={selectedVbcableId}
                on:change={(e) => dispatch('selectVirtualMic', { deviceId: e.currentTarget.value })}
              >
                <option value="">Not Assigned</option>
                {#each renderDevices as dev}
                  <option value={dev.id}>{dev.name}</option>
                {/each}
              </select>
            </label>
          {:else}
            <div class="alert warn">
              <span>No VB-Cable virtual endpoint found yet. Install VB-Cable, then click Refresh Devices.</span>
              <button type="button" on:click={() => dispatch('openVbCableUrl')}>
                Download VB-Cable
              </button>
            </div>
          {/if}
        </div>
      {:else}
        <div class="wiz-body">
          <h3>3. Connect Discord / OBS & Test Your Mic</h3>
          <p class="desc">
            In Discord or OBS, choose <strong>CABLE Output (VB-Audio Virtual Cable)</strong> as your
            microphone input. Banix automatically blocks Chat loopback so teammates never hear echo.
          </p>

          <div class="test-box">
            <span>Live Microphone Input Check</span>
            <VuMeter peak={micPeak} rms={micRms} orientation="horizontal" />
          </div>
        </div>
      {/if}

      <footer class="wiz-foot">
        <button
          type="button"
          class="ghost"
          disabled={step === 1}
          on:click={() => (step = Math.max(1, step - 1))}
        >
          Back
        </button>

        {#if step < 3}
          <button type="button" class="primary" on:click={() => (step += 1)}>
            Next Step
          </button>
        {:else}
          <button
            type="button"
            class="primary"
            on:click={() => dispatch('close', { completed: true })}
          >
            Finish & Open Mixer
          </button>
        {/if}
      </footer>
    </div>
  </div>
{/if}

<style>
  .backdrop {
    position: fixed;
    inset: 0;
    background: rgba(6, 9, 14, 0.72);
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 16px;
    z-index: 40;
  }
  .modal {
    width: 100%;
    max-width: 540px;
    background: var(--bg-surface);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-lg);
    box-shadow: var(--shadow-modal);
    padding: 20px;
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
  .wiz-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
  }
  h2,
  h3 {
    margin: 0;
    color: var(--text-primary);
  }
  h2 {
    font-size: 16px;
  }
  h3 {
    font-size: 14px;
    margin-bottom: 6px;
  }
  .step-label,
  .desc {
    margin: 2px 0 0;
    font-size: 12px;
    color: var(--text-secondary);
  }
  .progress-dots {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 6px;
  }
  .progress-dots span {
    height: 4px;
    border-radius: 999px;
    background: var(--border-subtle);
  }
  .progress-dots span.active {
    background: var(--accent-primary);
  }
  .wiz-body {
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .field {
    display: flex;
    flex-direction: column;
    gap: 4px;
    font-size: 12px;
    color: var(--text-primary);
  }
  .field select {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 6px 8px;
  }
  .alert {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
    padding: 10px;
    border-radius: var(--radius-md);
    font-size: 12px;
  }
  .alert.warn {
    background: var(--warn-soft);
    border: 1px solid var(--warn);
    color: var(--warn-text);
  }
  .alert.ok {
    background: var(--ok-soft);
    border: 1px solid var(--ok);
    color: var(--ok-text);
  }
  .test-box {
    background: var(--bg-elevated);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    padding: 12px;
    display: flex;
    flex-direction: column;
    gap: 8px;
    font-size: 12px;
    color: var(--text-secondary);
  }
  .wiz-foot {
    display: flex;
    justify-content: space-between;
    align-items: center;
    padding-top: 8px;
    border-top: 1px solid var(--border-subtle);
  }
  button {
    border-radius: var(--radius-sm);
    padding: 6px 12px;
    font-size: 12px;
    cursor: pointer;
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
  }
  button.primary {
    background: var(--accent-primary);
    border-color: var(--accent-primary);
    color: #09131d;
    font-weight: 600;
  }
  button.ghost:disabled {
    opacity: 0.4;
    cursor: not-allowed;
  }
</style>
