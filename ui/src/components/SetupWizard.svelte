<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { AudioDevice, CableCheckStatus, MicStatusKind } from '../lib/ipc';
  import { Icon, type IconName } from '../lib/icons';
  import { VoiceMeterBar } from './ui';

  export let open = false;
  export let step = 1;
  export let captureDevices: AudioDevice[] = [];
  export let renderDevices: AudioDevice[] = [];
  export let selectedMicId = '';
  export let selectedHeadphoneId = '';
  export let selectedVbcableId = '';
  export let micStatus: MicStatusKind = 'ok';
  export let micAccessDenied = false;
  export let virtualCableDetected = false;
  export let cableCheck: CableCheckStatus = {
    has_cable_input: false,
    has_cable_output: false,
    has_16ch_cable: false,
    using_16ch_cable: false,
    device_rate: 48000,
    device_channels: 2,
    device_bits: 24,
    enhancements_enabled: false,
    format_ok: false,
  };
  export let micPeak = 0;
  export let micBands: number[] = [];
  export let onPlayTestTone: () => Promise<boolean> = async () => true;
  export let onRunMusicTest: () => Promise<Record<string, unknown>> = async () => ({ passed: false });
  export let onRecheckAll: () => Promise<void> = async () => {};

  const CABLE_MIC_NAME = 'CABLE Output (VB-Audio Virtual Cable)';
  const STEP_TITLES = [
    'Virtual cable',
    'Cable format',
    'Microphone',
    'Headphones',
    'Music test',
    'Chat apps',
    'Done',
  ];

  let heardSpeech = false;
  let headphoneTonePlayed = false;
  let headphoneToneBusy = false;
  let musicTestBusy = false;
  let musicTestResult: Record<string, unknown> | null = null;
  let setupSummaryBusy = false;
  let setupSummaryRan = false;
  let copiedName = false;
  let troubleshootingOpen = false;

  const dispatch = createEventDispatcher<{
    close: { completed: boolean };
    stepChange: { step: number };
    selectMic: { deviceId: string };
    selectHeadphones: { deviceId: string };
    selectVirtualMic: { deviceId: string };
    openPrivacy: void;
    openSoundSettings: void;
    openVbCableUrl: void;
    fixHearMyselfOff: void;
    fixUnmuteMic: void;
    fixMusicBalanced: void;
    backToNormal: void;
  }>();

  $: if (micStatus === 'ok' && micPeak >= 0.005) {
    heardSpeech = true;
  }
  $: if (micStatus !== 'ok') {
    heardSpeech = false;
  }

  $: activeHeadphone =
    renderDevices.find((d) => d.id === selectedHeadphoneId || d.name === selectedHeadphoneId) ??
    renderDevices.find((d) => d.default_console);
  $: isBluetoothHeadphones = Boolean(activeHeadphone?.is_bluetooth);

  type StepHealth = 'pass' | 'warn' | 'fail';

  $: cableInstalled =
    (cableCheck.has_cable_input && cableCheck.has_cable_output) || virtualCableDetected;
  $: step1Status = (!cableInstalled
    ? 'fail'
    : cableCheck.using_16ch_cable
      ? 'warn'
      : 'pass') as StepHealth;

  $: rateOk = cableCheck.device_rate === 48000;
  $: chOk = cableCheck.device_channels === 2;
  $: bitsOk = cableCheck.device_bits === 24 || cableCheck.device_bits === 32;
  $: enhOk = !cableCheck.enhancements_enabled;
  $: step2Status = (!cableInstalled
    ? 'fail'
    : rateOk && chOk && bitsOk && enhOk && !cableCheck.using_16ch_cable
      ? 'pass'
      : 'warn') as StepHealth;

  $: step3Status = (micStatus !== 'ok'
    ? 'fail'
    : heardSpeech
      ? 'pass'
      : 'warn') as StepHealth;

  $: step4Status = (!activeHeadphone && renderDevices.length === 0
    ? 'fail'
    : headphoneTonePlayed || Boolean(activeHeadphone)
      ? 'pass'
      : 'warn') as StepHealth;

  $: musicTestPassed = Boolean(musicTestResult?.passed);
  $: step5Status = (!cableInstalled
    ? 'fail'
    : musicTestResult === null
      ? 'warn'
      : musicTestPassed
        ? 'pass'
        : 'fail') as StepHealth;

  $: allCorePassed =
    step1Status === 'pass' &&
    step2Status === 'pass' &&
    step3Status !== 'fail' &&
    step4Status === 'pass' &&
    musicTestPassed;

  function goToStep(next: number) {
    step = Math.max(1, Math.min(7, next));
    dispatch('stepChange', { step });
  }

  async function triggerTone() {
    headphoneToneBusy = true;
    try {
      const ok = await onPlayTestTone();
      if (ok) headphoneTonePlayed = true;
    } finally {
      headphoneToneBusy = false;
    }
  }

  async function triggerMusicTest() {
    musicTestBusy = true;
    try {
      musicTestResult = await onRunMusicTest();
    } finally {
      musicTestBusy = false;
    }
  }

  async function runTestMySetup() {
    setupSummaryBusy = true;
    try {
      await onRecheckAll();
      await onPlayTestTone();
      headphoneTonePlayed = true;
      musicTestResult = await onRunMusicTest();
      setupSummaryRan = true;
    } finally {
      setupSummaryBusy = false;
    }
  }

  async function copyCableName() {
    copiedName = true;
    setTimeout(() => {
      copiedName = false;
    }, 1500);
    if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
      try {
        await navigator.clipboard.writeText(CABLE_MIC_NAME);
      } catch {
        // Clipboard unavailable in restricted contexts
      }
    }
  }

  function statusIcon(st: StepHealth): IconName {
    if (st === 'pass') return 'check';
    if (st === 'warn') return 'warning';
    return 'close';
  }

  function statusLabel(st: StepHealth): string {
    if (st === 'pass') return 'Ready';
    if (st === 'warn') return 'Check needed';
    return 'Fix needed';
  }
</script>

{#if open}
  <div
    class="wiz-backdrop"
    role="dialog"
    aria-modal="true"
    aria-labelledby="wizard-title"
    data-testid="setup-wizard"
  >
    <div class="wiz-shell">
      <header class="wiz-head">
        <div>
          <h2 id="wizard-title">Banix setup guide</h2>
          <p class="step-label">Step {step} of 7: {STEP_TITLES[step - 1]}</p>
        </div>
        <div class="head-actions">
          <button
            type="button"
            class="wiz-btn"
            class:is-on={troubleshootingOpen}
            data-testid="wizard-troubleshooting-toggle"
            on:click={() => (troubleshootingOpen = !troubleshootingOpen)}
          >
            <Icon name="settings" size={13} />
            <span>{troubleshootingOpen ? 'Hide troubleshooting' : 'Troubleshooting'}</span>
          </button>
          <button
            type="button"
            class="wiz-btn"
            data-testid="wizard-skip-btn"
            on:click={() => dispatch('close', { completed: false })}
          >
            Skip setup
          </button>
        </div>
      </header>

      <nav class="step-strip" aria-label="Setup steps">
        {#each STEP_TITLES as label, i}
          {@const idx = i + 1}
          {@const st =
            idx === 1
              ? step1Status
              : idx === 2
                ? step2Status
                : idx === 3
                  ? step3Status
                  : idx === 4
                    ? step4Status
                    : idx === 5
                      ? step5Status
                      : idx === 7 && setupSummaryRan
                        ? allCorePassed
                          ? 'pass'
                          : 'fail'
                        : 'pass'}
          <button
            type="button"
            class="step-chip"
            class:current={step === idx}
            class:st-pass={idx <= 5 && st === 'pass'}
            class:st-warn={idx <= 5 && st === 'warn'}
            class:st-fail={idx <= 5 && st === 'fail'}
            on:click={() => goToStep(idx)}
          >
            <span>{idx}. {label}</span>
          </button>
        {/each}
      </nav>

      <div class="wiz-body">
        {#if troubleshootingOpen}
          <section class="trouble-panel" data-testid="wizard-troubleshooting-panel">
            <h3>Troubleshooting</h3>
            <p class="desc">Common issues and one-click fixes:</p>
            <div class="trouble-list">
              <div class="trouble-row">
                <div>
                  <strong>No mic level</strong>
                  <span>Windows microphone privacy is blocking access or wrong mic chosen.</span>
                </div>
                <button type="button" class="wiz-btn accent" on:click={() => dispatch('openPrivacy')}>
                  Open mic settings
                </button>
              </div>
              <div class="trouble-row">
                <div>
                  <strong>Others cannot hear me</strong>
                  <span>Discord or OBS is not set to CABLE Output, or voice is muted in Banix.</span>
                </div>
                <button
                  type="button"
                  class="wiz-btn accent"
                  on:click={() => {
                    dispatch('fixUnmuteMic');
                    void copyCableName();
                  }}
                >
                  Unmute and copy name
                </button>
              </div>
              <div class="trouble-row">
                <div>
                  <strong>Music sounds thin or distorted</strong>
                  <span>Chat app noise suppression is squashing music, or cable format is not 48 kHz stereo.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => { troubleshootingOpen = false; goToStep(2); }}>
                  Check format
                </button>
              </div>
              <div class="trouble-row">
                <div>
                  <strong>Echo or loop</strong>
                  <span>Hear myself on Bluetooth (~0.2 s delay) or chat app feeding back.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => dispatch('fixHearMyselfOff')}>
                  Turn off Hear myself
                </button>
              </div>
              <div class="trouble-row">
                <div>
                  <strong>Music too quiet or too loud</strong>
                  <span>Music loudness or voice/music balance needs resetting.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => dispatch('fixMusicBalanced')}>
                  Reset balanced (75%)
                </button>
              </div>
              <div class="trouble-row">
                <div>
                  <strong>Windows sound is stuck on the cable</strong>
                  <span>Restore your normal Windows playback and recording devices now.</span>
                </div>
                <button type="button" class="wiz-btn danger" on:click={() => dispatch('backToNormal')}>
                  Back to normal
                </button>
              </div>
            </div>
          </section>
        {:else if step === 1}
          <section class="step-card" data-testid="wizard-step-1">
            <div class="step-head-row">
              <h3>1. Virtual cable</h3>
              <span class="status-badge {step1Status}" data-testid="wizard-status-1">
                <Icon name={statusIcon(step1Status)} size={13} />
                <span>{statusLabel(step1Status)}</span>
              </span>
            </div>
            <p class="desc">
              Banix uses a free virtual cable (VB-Cable) so apps like Discord or OBS hear your
              cleaned voice plus any music you mix in.
            </p>

            {#if !cableInstalled}
              <div class="alert fail">
                <div>
                  <strong>VB-Cable is not detected yet.</strong>
                  <span>Both <code>CABLE Input</code> and <code>CABLE Output</code> are required. Download and run the free installer, then click Check again.</span>
                </div>
                <div class="btn-row">
                  <button type="button" class="wiz-btn accent" on:click={() => dispatch('openVbCableUrl')}>
                    <Icon name="plug" size={13} />
                    <span>Download VB-Cable</span>
                  </button>
                  <button type="button" class="wiz-btn" on:click={() => onRecheckAll()}>
                    Check again
                  </button>
                </div>
              </div>
            {:else if cableCheck.using_16ch_cable}
              <div class="alert warn">
                <div>
                  <strong>16-channel VB-Cable endpoint is active.</strong>
                  <span>Switch to the standard 2-channel <code>CABLE Input</code> so stereo music does not drop or fold channels.</span>
                </div>
                <button
                  type="button"
                  class="wiz-btn accent"
                  on:click={() => {
                    if (cableCheck.cable_input_id) {
                      dispatch('selectVirtualMic', { deviceId: cableCheck.cable_input_id });
                    }
                  }}
                >
                  Use 2-ch CABLE Input
                </button>
              </div>
            {:else}
              <div class="alert pass">
                <div>
                  <strong>VB-Cable is installed and ready.</strong>
                  <span>Found both <code>CABLE Input</code> and <code>CABLE Output (VB-Audio Virtual Cable)</code> in stereo mode.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => onRecheckAll()}>
                  Check again
                </button>
              </div>
            {/if}

            {#if cableInstalled && renderDevices.length > 0}
              <label class="field">
                <span>Virtual mic target</span>
                <select
                  aria-label="Wizard Virtual Cable"
                  value={selectedVbcableId}
                  on:change={(e) => dispatch('selectVirtualMic', { deviceId: e.currentTarget.value })}
                >
                  <option value="">Not assigned</option>
                  {#each renderDevices as dev}
                    <option value={dev.id}>{dev.name}</option>
                  {/each}
                </select>
              </label>
            {/if}
          </section>
        {:else if step === 2}
          <section class="step-card" data-testid="wizard-step-2">
            <div class="step-head-row">
              <h3>2. Cable format</h3>
              <span class="status-badge {step2Status}" data-testid="wizard-status-2">
                <Icon name={statusIcon(step2Status)} size={13} />
                <span>{statusLabel(step2Status)}</span>
              </span>
            </div>
            <p class="desc">
              For distortion-free music, your virtual cable must run at <strong>2 channels, 24-bit, 48000 Hz</strong> with audio enhancements and exclusive mode turned off.
            </p>

            <div class="metric-grid">
              <div class="metric-box">
                <span class="m-lbl">Detected format</span>
                <strong>
                  {cableCheck.device_channels || 0} ch, {cableCheck.device_bits || 0}-bit, {cableCheck.device_rate || 0} Hz
                </strong>
              </div>
              <div class="metric-box">
                <span class="m-lbl">Audio enhancements</span>
                <strong>{cableCheck.enhancements_enabled ? 'On (turn off)' : 'Off'}</strong>
              </div>
            </div>

            {#if step2Status === 'pass'}
              <div class="alert pass">
                <div>
                  <strong>Cable format looks clean.</strong>
                  <span>Running 2-channel 48000 Hz with no extra Windows audio enhancements.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => onRecheckAll()}>Re-check</button>
              </div>
            {:else}
              <div class="alert warn">
                <div>
                  <strong>Format or enhancement adjustment needed.</strong>
                  <span>Open Windows <strong>Sound settings &gt; More sound settings &gt; CABLE Input &gt; Properties &gt; Advanced</strong>: choose <strong>2 channel, 24 bit, 48000 Hz</strong>, uncheck <em>Allow applications to take exclusive control</em>, and turn off <em>Audio enhancements</em>.</span>
                </div>
                <div class="btn-row">
                  <button type="button" class="wiz-btn accent" on:click={() => dispatch('openSoundSettings')}>
                    <Icon name="settings" size={13} />
                    <span>Open Sound settings</span>
                  </button>
                  <button type="button" class="wiz-btn" on:click={() => onRecheckAll()}>
                    Re-check
                  </button>
                </div>
              </div>
            {/if}
          </section>
        {:else if step === 3}
          <section class="step-card" data-testid="wizard-step-3">
            <div class="step-head-row">
              <h3>3. Microphone</h3>
              <span class="status-badge {step3Status}" data-testid="wizard-status-3">
                <Icon name={statusIcon(step3Status)} size={13} />
                <span>{step3Status === 'pass' ? 'Mic heard' : step3Status === 'fail' ? 'Fix needed' : 'Speak to test'}</span>
              </span>
            </div>
            <p class="desc">Pick your microphone and say a few words. This step turns green once Banix hears your voice.</p>

            <label class="field">
              <span>Microphone</span>
              <select
                aria-label="Wizard Microphone"
                value={selectedMicId}
                on:change={(e) => dispatch('selectMic', { deviceId: e.currentTarget.value })}
              >
                <option value="">Default Windows microphone</option>
                {#each captureDevices as dev}
                  <option value={dev.id}>{dev.name}</option>
                {/each}
              </select>
            </label>

            <div class="viz-holder">
              <VoiceMeterBar
                bands={micBands}
                rawLevel={micPeak}
                vadProb={heardSpeech && micPeak >= 0.005 ? 0.85 : 0}
                active={micStatus === 'ok'}
                muted={false}
              />
            </div>

            {#if micStatus === 'access_denied' || micAccessDenied}
              <div class="alert fail">
                <div>
                  <strong>Windows is blocking your microphone.</strong>
                  <span>Turn on desktop app microphone access in Windows Privacy settings.</span>
                </div>
                <button type="button" class="wiz-btn accent" on:click={() => dispatch('openPrivacy')}>
                  <Icon name="settings" size={13} />
                  <span>Open mic settings</span>
                </button>
              </div>
            {:else if micStatus !== 'ok'}
              <div class="alert fail">
                <div>
                  <strong>Microphone check issue ({micStatus}).</strong>
                  <span>Check Windows Sound settings and make sure your microphone is unmuted and connected.</span>
                </div>
                <button type="button" class="wiz-btn" on:click={() => onRecheckAll()}>Check again</button>
              </div>
            {:else if heardSpeech}
              <div class="alert pass">
                <div>
                  <strong>Hearing you well.</strong>
                  <span>Real microphone audio reached the Banix engine cleanly.</span>
                </div>
              </div>
            {:else}
              <div class="alert warn">
                <div>
                  <strong>Say "hello" into your mic.</strong>
                  <span>Waiting for real microphone signal above -46 dBFS...</span>
                </div>
              </div>
            {/if}
          </section>
        {:else if step === 4}
          <section class="step-card" data-testid="wizard-step-4">
            <div class="step-head-row">
              <h3>4. Headphones</h3>
              <span class="status-badge {step4Status}" data-testid="wizard-status-4">
                <Icon name={statusIcon(step4Status)} size={13} />
                <span>{statusLabel(step4Status)}</span>
              </span>
            </div>
            <p class="desc">Choose where you listen, then play a quick quiet stereo chime (left ear, then right ear).</p>

            <label class="field">
              <span>Headphones / speakers</span>
              <select
                aria-label="Wizard Headphones"
                value={selectedHeadphoneId}
                on:change={(e) => dispatch('selectHeadphones', { deviceId: e.currentTarget.value })}
              >
                <option value="">Default Windows playback</option>
                {#each renderDevices as dev}
                  <option value={dev.id}>{dev.name}</option>
                {/each}
              </select>
            </label>

            <div class="btn-row">
              <button
                type="button"
                class="wiz-btn accent"
                disabled={headphoneToneBusy}
                data-testid="wizard-tone-btn"
                on:click={triggerTone}
              >
                <Icon name={headphoneTonePlayed ? 'check' : 'headphones'} size={14} />
                <span>
                  {headphoneToneBusy
                    ? 'Playing left-right chime...'
                    : headphoneTonePlayed
                      ? 'Play test tone again'
                      : 'Play stereo test tone'}
                </span>
              </button>
            </div>

            {#if isBluetoothHeadphones}
              <div class="alert warn">
                <div>
                  <strong>Bluetooth headphones detected ({activeHeadphone?.name ?? 'Bluetooth'}).</strong>
                  <span>Bluetooth adds about 0.2 s of delay, so you'd hear an echo if "Hear myself" is on. Best with wired headphones.</span>
                </div>
              </div>
            {/if}
          </section>
        {:else if step === 5}
          <section class="step-card" data-testid="wizard-step-5">
            <div class="step-head-row">
              <h3>5. Music test</h3>
              <span class="status-badge {step5Status}" data-testid="wizard-status-5">
                <Icon name={musicTestResult === null ? 'warning' : musicTestPassed ? 'check' : 'close'} size={13} />
                <span>{musicTestResult === null ? 'Ready to run' : musicTestPassed ? 'Stereo OK' : 'Fix needed'}</span>
              </span>
            </div>
            <p class="desc">
              Banix plays a built-in stereo music clip into the virtual cable and measures it back to confirm clean left/right channels and zero clipping.
            </p>

            <div class="btn-row">
              <button
                type="button"
                class="wiz-btn accent"
                disabled={musicTestBusy}
                data-testid="wizard-music-test-btn"
                on:click={triggerMusicTest}
              >
                <Icon name="speaker" size={14} />
                <span>{musicTestBusy ? 'Testing stereo music path...' : 'Run music test'}</span>
              </button>
            </div>

            {#if musicTestResult}
              {#if musicTestPassed}
                <div class="alert pass" data-testid="wizard-music-pass">
                  <div>
                    <strong>Music arrived cleanly in stereo with no clipping.</strong>
                    <span>
                      Level: {Number(musicTestResult.rms_db ?? -18).toFixed(1)} dBFS, stereo balance OK, clipping none.
                    </span>
                  </div>
                </div>
              {:else}
                <div class="alert fail" data-testid="wizard-music-fail">
                  <div>
                    <strong>Music test did not pass ({String(musicTestResult.error ?? 'check_cable')}).</strong>
                    <span>Make sure VB-Cable is installed in Step 1 and format is 2-ch 48000 Hz in Step 2.</span>
                  </div>
                  <button type="button" class="wiz-btn" on:click={() => goToStep(1)}>Fix in Step 1</button>
                </div>
              {/if}
            {/if}
          </section>
        {:else if step === 6}
          <section class="step-card" data-testid="wizard-step-6">
            <div class="step-head-row">
              <h3>6. Pick it in your chat app</h3>
              <button type="button" class="wiz-btn accent" on:click={copyCableName}>
                <Icon name={copiedName ? 'check' : 'preset'} size={14} />
                <span>{copiedName ? 'Copied CABLE Output' : 'Copy mic name'}</span>
              </button>
            </div>
            <p class="desc">
              Choose <code>{CABLE_MIC_NAME}</code> as your microphone, then turn off the app's voice filters if you plan to play music (voice filters treat music as background noise and squash it).
            </p>

            <div class="apps-cards">
              <div class="app-tip-card">
                <strong>Discord</strong>
                <span><em>User Settings &gt; Voice &amp; Video &gt; Input Device</em>: pick <code>CABLE Output</code>. Set <strong>Noise Suppression</strong> to <strong>None</strong> and switch off <strong>Echo Cancellation</strong> &amp; <strong>Automatic Gain Control</strong> (labels can vary slightly by version).</span>
              </div>
              <div class="app-tip-card">
                <strong>OBS Studio</strong>
                <span><em>Sources &gt; + &gt; Audio Input Capture</em>: pick <code>CABLE Output</code>. Skip adding a <strong>Noise Suppression</strong> filter when sharing music (labels can vary slightly by version).</span>
              </div>
              <div class="app-tip-card">
                <strong>Zoom / Microsoft Teams</strong>
                <span>Zoom: <em>Settings &gt; Audio &gt; Microphone Modes</em> &gt; <strong>Original sound for musicians</strong>. Teams: <em>Settings &gt; Devices</em> &gt; <strong>High fidelity music mode</strong> (labels can vary slightly by version).</span>
              </div>
              <div class="app-tip-card">
                <strong>Google Meet (browser)</strong>
                <span><em>Settings &gt; Audio &gt; Microphone</em>: pick <code>CABLE Output</code>. Turn off <strong>Noise cancellation</strong> / <strong>Studio sound</strong> when playing music (labels can vary slightly by version).</span>
              </div>
            </div>
          </section>
        {:else}
          <section class="step-card" data-testid="wizard-step-7">
            <div class="step-head-row">
              <h3>7. Ready to go</h3>
              <button
                type="button"
                class="wiz-btn accent"
                disabled={setupSummaryBusy}
                data-testid="wizard-test-setup-btn"
                on:click={runTestMySetup}
              >
                <Icon name="check" size={14} />
                <span>{setupSummaryBusy ? 'Running checks...' : 'Test my setup'}</span>
              </button>
            </div>

            <div class="summary-rows" data-testid="wizard-summary-rows">
              <div class="sum-row {step1Status}">
                <span>1. Virtual cable</span>
                <strong class="sum-val">
                  <Icon name={statusIcon(step1Status)} size={13} />
                  <span>{step1Status === 'pass' ? 'Ready' : 'Missing or 16ch'}</span>
                </strong>
              </div>
              <div class="sum-row {step2Status}">
                <span>2. Cable format (2 ch, 24-bit, 48000 Hz)</span>
                <strong class="sum-val">
                  <Icon name={statusIcon(step2Status)} size={13} />
                  <span>{step2Status === 'pass' ? 'Clean' : 'Check Sound settings'}</span>
                </strong>
              </div>
              <div class="sum-row {step3Status}">
                <span>3. Microphone</span>
                <strong class="sum-val">
                  <Icon name={step3Status === 'fail' ? 'close' : 'check'} size={13} />
                  <span>
                    {step3Status === 'pass'
                      ? 'Hearing you'
                      : step3Status === 'fail'
                        ? 'Blocked / missing'
                        : 'Permission OK (speak in Step 3)'}
                  </span>
                </strong>
              </div>
              <div class="sum-row {step4Status}">
                <span>4. Headphones</span>
                <strong class="sum-val">
                  <Icon name={activeHeadphone ? 'check' : 'close'} size={13} />
                  <span>{activeHeadphone ? `${activeHeadphone.name}` : 'None detected'}</span>
                </strong>
              </div>
              <div class="sum-row {step5Status}">
                <span>5. Music test</span>
                <strong class="sum-val">
                  <Icon name={musicTestResult === null ? 'warning' : musicTestPassed ? 'check' : 'close'} size={13} />
                  <span>{musicTestResult === null ? 'Not tested yet' : musicTestPassed ? 'Stereo verified' : 'Failed'}</span>
                </strong>
              </div>
            </div>

            {#if setupSummaryRan && !allCorePassed}
              <div class="alert fail" data-testid="wizard-overall-fail">
                <div>
                  <strong>One or more checks failed.</strong>
                  <span>Review any red/amber row above and click its step tab to fix it.</span>
                </div>
              </div>
            {:else if setupSummaryRan && allCorePassed}
              <div class="alert pass" data-testid="wizard-overall-pass">
                <div>
                  <strong>Everything passed. You are ready in Simple mode.</strong>
                </div>
              </div>
            {/if}
          </section>
        {/if}
      </div>

      <footer class="wiz-foot">
        <button
          type="button"
          class="wiz-btn"
          disabled={step === 1 && !troubleshootingOpen}
          on:click={() => {
            if (troubleshootingOpen) troubleshootingOpen = false;
            else goToStep(step - 1);
          }}
        >
          Back
        </button>

        <div class="btn-row">
          {#if step < 7}
            <button
              type="button"
              class="wiz-btn accent"
              data-testid="wizard-next-btn"
              on:click={() => {
                troubleshootingOpen = false;
                goToStep(step + 1);
              }}
            >
              Next step
            </button>
          {:else}
            <button
              type="button"
              class="wiz-btn accent"
              data-testid="wizard-finish-btn"
              on:click={() => dispatch('close', { completed: true })}
            >
              <Icon name="check" size={14} />
              <span>Finish</span>
            </button>
          {/if}
        </div>
      </footer>
    </div>
  </div>
{/if}

<style>
  .wiz-backdrop {
    flex: 1;
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 4px 0;
  }
  .wiz-shell {
    width: 100%;
    max-width: 940px;
    max-height: calc(100vh - 92px);
    background: var(--bg-panel);
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-panel);
    box-shadow: var(--shadow-modal);
    padding: 20px 22px;
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
  .wiz-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
    flex-wrap: wrap;
  }
  h2 {
    margin: 0;
    font-size: 17px;
    font-weight: 600;
    letter-spacing: -0.015em;
    color: var(--text-primary);
  }
  h3 {
    margin: 0;
    font-size: 15px;
    font-weight: 600;
    letter-spacing: -0.01em;
    color: var(--text-primary);
  }
  .step-label,
  .desc {
    margin: 3px 0 0;
    font-size: 12.5px;
    color: var(--text-secondary);
  }
  .head-actions,
  .btn-row {
    display: flex;
    gap: 8px;
    flex-wrap: wrap;
    align-items: center;
  }
  .step-strip {
    display: grid;
    grid-template-columns: repeat(7, minmax(0, 1fr));
    gap: 6px;
    padding: 4px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
  }
  .step-chip {
    border-radius: var(--radius-sm);
    border: 1px solid transparent;
    background: transparent;
    color: var(--text-secondary);
    padding: 6px 6px;
    font-size: 11px;
    font-weight: 500;
    cursor: pointer;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }
  .step-chip:hover:not(.current) {
    background: var(--bg-hover);
    color: var(--text-primary);
  }
  .step-chip.current {
    border-color: var(--accent-indigo-border);
    background: var(--accent-indigo-soft);
    color: var(--accent-indigo-ink);
    font-weight: 600;
  }
  .step-chip.st-pass:not(.current) {
    border-color: var(--accent-emerald-border);
    background: var(--accent-emerald-soft);
    color: var(--accent-emerald-ink);
  }
  .step-chip.st-warn:not(.current) {
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }
  .step-chip.st-fail:not(.current) {
    border-color: var(--accent-rose-border);
    background: var(--accent-rose-soft);
    color: var(--accent-rose-ink);
  }
  .wiz-body {
    flex: 1;
    overflow-y: auto;
    min-height: 220px;
    padding-right: 2px;
  }
  .step-card,
  .trouble-panel {
    display: flex;
    flex-direction: column;
    gap: 11px;
  }
  .step-head-row {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
  }
  .status-badge {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 11.5px;
    font-weight: 600;
    padding: 3px 10px;
    border-radius: var(--radius-pill);
  }
  .status-badge.pass {
    background: var(--ok-soft);
    border: 1px solid var(--ok-border);
    color: var(--ok-text);
  }
  .status-badge.warn {
    background: var(--warn-soft);
    border: 1px solid var(--warn-border);
    color: var(--warn-text);
  }
  .status-badge.fail {
    background: var(--danger-soft);
    border: 1px solid var(--danger-border);
    color: var(--danger-text);
  }
  .alert {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    flex-wrap: wrap;
    padding: 11px 13px;
    border-radius: var(--radius-md);
    font-size: 12.5px;
  }
  .alert div:first-child {
    display: flex;
    flex-direction: column;
    gap: 3px;
    flex: 1;
  }
  .alert.pass {
    background: var(--ok-soft);
    border: 1px solid var(--ok-border);
    color: var(--ok-text);
  }
  .alert.warn {
    background: var(--warn-soft);
    border: 1px solid var(--warn-border);
    color: var(--warn-text);
  }
  .alert.fail {
    background: var(--danger-soft);
    border: 1px solid var(--danger-border);
    color: var(--danger-text);
  }
  .field {
    display: flex;
    flex-direction: column;
    gap: 5px;
    font-size: 12.5px;
    font-weight: 500;
    color: var(--text-secondary);
  }
  .field select {
    background: var(--bg-input);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 8px 10px;
    font-size: 12.5px;
    cursor: pointer;
    transition: border-color var(--dur-fast) var(--ease-out);
  }
  .field select:hover {
    border-color: var(--border-strong);
  }
  .metric-grid,
  .apps-cards {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 9px;
  }
  .metric-box,
  .app-tip-card {
    padding: 11px 13px;
    border-radius: var(--radius-md);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    display: flex;
    flex-direction: column;
    gap: 4px;
    font-size: 12px;
    color: var(--text-secondary);
  }
  .metric-box strong,
  .app-tip-card strong {
    color: var(--text-primary);
    font-size: 12.5px;
    font-variant-numeric: tabular-nums;
  }
  .viz-holder {
    max-width: 440px;
    width: 100%;
  }
  .summary-rows,
  .trouble-list {
    display: flex;
    flex-direction: column;
    gap: 7px;
  }
  .sum-row,
  .trouble-row {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
    padding: 9px 13px;
    border-radius: var(--radius-md);
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    font-size: 12.5px;
  }
  .sum-row.pass {
    border-color: var(--ok-border);
  }
  .sum-row.fail {
    border-color: var(--danger-border);
  }
  .sum-val {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 12px;
  }
  .trouble-row div {
    display: flex;
    flex-direction: column;
    gap: 2px;
  }
  .trouble-row div span {
    font-size: 11.5px;
    color: var(--text-secondary);
  }
  .wiz-btn {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    border-radius: var(--radius-sm);
    padding: 7px 12px;
    font-size: 12.5px;
    font-weight: 500;
    cursor: pointer;
    border: 1px solid var(--border-subtle);
    background: var(--bg-elevated);
    color: var(--text-primary);
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out);
  }
  .wiz-btn:hover:not(:disabled) {
    background: var(--bg-hover);
    border-color: var(--border-strong);
  }
  .wiz-btn.accent {
    background: var(--accent-primary);
    border-color: var(--accent-primary);
    color: var(--accent-ink);
    font-weight: 600;
  }
  .wiz-btn.accent:hover:not(:disabled) {
    background: var(--accent-primary-hover);
    box-shadow: var(--shadow-glow-indigo);
  }
  .wiz-btn.danger {
    background: var(--danger-soft);
    border-color: var(--danger-border);
    color: var(--danger-text);
  }
  .wiz-btn.is-on {
    border-color: var(--accent-border);
    background: var(--accent-soft);
    color: var(--accent-text);
  }
  .wiz-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }
  .wiz-foot {
    display: flex;
    justify-content: space-between;
    align-items: center;
    padding-top: 10px;
    border-top: 1px solid var(--border-subtle);
  }
  code {
    padding: 1px 6px;
    border-radius: var(--radius-xs);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    color: var(--accent-text);
  }
  @media (max-height: 690px) {
    .wiz-shell {
      max-height: calc(100vh - 64px);
      padding: 12px 16px;
      gap: 8px;
    }
    .wiz-body {
      min-height: 160px;
    }
  }
  @media (max-width: 720px) {
    .step-strip {
      grid-template-columns: repeat(4, minmax(0, 1fr));
    }
    .metric-grid,
    .apps-cards {
      grid-template-columns: 1fr;
    }
  }
</style>
