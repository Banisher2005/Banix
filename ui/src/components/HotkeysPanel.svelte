<script lang="ts">
  import { createEventDispatcher } from 'svelte';
  import type { HotkeyAction, HotkeyBinding } from '../lib/ipc';
  import { Icon } from '../lib/icons';

  export let hotkeys: HotkeyBinding[] = [];
  export let bindings: HotkeyBinding[] = [];

  type HotkeyRegisterEvent = HotkeyBinding & {
    id: string;
    action: HotkeyAction;
    target_index: number;
    combo: string;
  };

  const dispatch = createEventDispatcher<{
    register: HotkeyRegisterEvent;
    unregister: { id: string };
  }>();

  interface QuickPreset {
    id: string;
    label: string;
    action: HotkeyAction;
    target_index: number;
    combo: string;
    hint: string;
  }

  const quickPresets: QuickPreset[] = [
    {
      id: 'preset-mute-mic',
      label: 'Mute Mic',
      action: 'mute_mic',
      target_index: 0,
      combo: 'Ctrl+Shift+M',
      hint: 'Instant Discord / Valorant mic mute',
    },
    {
      id: 'preset-stop-apps-mic',
      label: 'Kill All Apps to Mic',
      action: 'stop_all_app_to_mic',
      target_index: 0,
      combo: 'Ctrl+Shift+K',
      hint: 'Panic kill every app broadcasting to B1',
    },
    {
      id: 'preset-voice-clarity',
      label: 'Toggle Voice Clarity',
      action: 'toggle_voice_clarity',
      target_index: 0,
      combo: 'Ctrl+Shift+V',
      hint: 'Toggle AI noise suppression live',
    },
    {
      id: 'preset-back-normal',
      label: 'Back to Normal',
      action: 'back_to_normal',
      target_index: 0,
      combo: 'Ctrl+Shift+B',
      hint: 'Enter standby and restore Windows audio',
    },
  ];

  const actionOptions: { value: HotkeyAction; label: string }[] = [
    { value: 'mute_mic', label: 'Mute Mic' },
    { value: 'stop_all_app_to_mic', label: 'Kill All Apps to Mic' },
    { value: 'toggle_voice_clarity', label: 'Toggle Voice Clarity' },
    { value: 'back_to_normal', label: 'Back to Normal' },
    { value: 'mute_source', label: 'Mute Source Strip' },
    { value: 'mute_bus', label: 'Mute Output Bus' },
  ];

  let customAction: HotkeyAction = 'mute_mic';
  let customTargetIndex = 0;
  let customCombo = '';
  let capturing = false;

  $: activeHotkeys = hotkeys.length > 0 ? hotkeys : bindings;

  function actionLabel(action?: string, targetIndex?: number): string {
    switch (action) {
      case 'mute_mic':
        return 'Mute Mic';
      case 'stop_all_app_to_mic':
        return 'Kill All Apps to Mic';
      case 'toggle_voice_clarity':
        return 'Toggle Voice Clarity';
      case 'back_to_normal':
        return 'Back to Normal';
      case 'mute_source':
        return `Mute Source #${targetIndex ?? 0}`;
      case 'mute_bus':
        return `Mute Bus #${targetIndex ?? 0}`;
      default:
        return action || 'Hotkey';
    }
  }

  function isPresetActive(preset: QuickPreset): boolean {
    return activeHotkeys.some(
      (hk) =>
        String(hk.id) === preset.id ||
        (hk.action === preset.action && hk.combo.toLowerCase() === preset.combo.toLowerCase()),
    );
  }

  function togglePreset(preset: QuickPreset) {
    const existing = activeHotkeys.find(
      (hk) =>
        String(hk.id) === preset.id ||
        (hk.action === preset.action && hk.combo.toLowerCase() === preset.combo.toLowerCase()),
    );
    if (existing) {
      dispatch('unregister', { id: String(existing.id) });
      return;
    }
    dispatch('register', {
      id: preset.id,
      label: preset.label,
      action: preset.action,
      target_index: preset.target_index,
      targetIndex: preset.target_index,
      combo: preset.combo,
    });
  }

  function formatCapturedCombo(e: KeyboardEvent): string | null {
    const key = e.key;
    if (key === 'Control' || key === 'Shift' || key === 'Alt' || key === 'Meta') {
      return null;
    }
    const parts: string[] = [];
    if (e.ctrlKey) parts.push('Ctrl');
    if (e.altKey) parts.push('Alt');
    if (e.shiftKey) parts.push('Shift');
    if (e.metaKey) parts.push('Win');

    let normalizedKey = key;
    if (key === ' ') normalizedKey = 'Space';
    else if (key.length === 1) normalizedKey = key.toUpperCase();
    else if (/^F\d{1,2}$/i.test(key)) normalizedKey = key.toUpperCase();

    parts.push(normalizedKey);
    return parts.join('+');
  }

  function onCaptureKeydown(e: KeyboardEvent) {
    if (!capturing) return;
    if (e.key === 'Escape') {
      e.preventDefault();
      capturing = false;
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    const combo = formatCapturedCombo(e);
    if (combo) {
      customCombo = combo;
      capturing = false;
    }
  }

  function onRegisterCustom() {
    const cleanCombo = customCombo.trim();
    if (!cleanCombo) return;
    const needsTarget = customAction === 'mute_source' || customAction === 'mute_bus';
    const targetIdx = needsTarget ? Math.max(0, Math.floor(customTargetIndex)) : 0;
    const id = `custom-${customAction}-${targetIdx}-${cleanCombo.toLowerCase().replace(/[^a-z0-9]+/g, '-')}`;
    dispatch('register', {
      id,
      label: actionLabel(customAction, targetIdx),
      action: customAction,
      target_index: targetIdx,
      targetIndex: targetIdx,
      combo: cleanCombo,
    });
    customCombo = '';
    capturing = false;
  }
</script>

<section class="panel" aria-label="Hotkeys">
  <div class="head">
    <div class="head-title">
      <Icon name="keyboard" size={15} class="head-icon" />
      <h2>Global Hotkeys</h2>
    </div>
    <span class="safe-badge" title="Uses standard Windows RegisterHotKey API — zero keyboard hooks">
      <Icon name="shield" size={11} />
      <span>P7 Anti-Cheat Safe (Win32 RegisterHotKey)</span>
    </span>
  </div>

  <div class="presets-grid" aria-label="Quick hotkey presets">
    {#each quickPresets as preset (preset.id)}
      {@const active = isPresetActive(preset)}
      <button
        type="button"
        class="preset-btn"
        class:active
        aria-pressed={active}
        title={preset.hint}
        on:click={() => togglePreset(preset)}
      >
        <span class="preset-top">
          <span class="preset-label">{preset.label}</span>
          {#if active}
            <Icon name="check" size={11} />
          {/if}
        </span>
        <kbd class="combo-pill mono">{preset.combo}</kbd>
      </button>
    {/each}
  </div>

  <div class="custom-editor">
    <div class="editor-row">
      <select
        class="action-select"
        aria-label="Hotkey action"
        bind:value={customAction}
      >
        {#each actionOptions as opt (opt.value)}
          <option value={opt.value}>{opt.label}</option>
        {/each}
      </select>

      {#if customAction === 'mute_source' || customAction === 'mute_bus'}
        <input
          type="number"
          class="idx-input mono"
          min="0"
          max="15"
          bind:value={customTargetIndex}
          aria-label="Hotkey target index"
          title="Strip or Bus index"
        />
      {/if}
    </div>

    <div class="editor-row">
      <input
        type="text"
        class="combo-input mono"
        class:capturing
        placeholder={capturing ? 'Press keys now...' : 'e.g. Ctrl+Shift+F9'}
        aria-label="Hotkey combination"
        bind:value={customCombo}
        on:keydown={onCaptureKeydown}
      />

      <button
        type="button"
        class="capture-btn"
        class:active={capturing}
        on:click={() => (capturing = !capturing)}
      >
        {capturing ? 'Press keys...' : 'Capture'}
      </button>

      <button
        type="button"
        class="bind-btn"
        disabled={!customCombo.trim()}
        on:click={onRegisterCustom}
      >
        <Icon name="plus" size={12} />
        <span>Bind</span>
      </button>
    </div>
  </div>

  {#if activeHotkeys.length > 0}
    <div class="list" data-testid="active-hotkeys-list">
      {#each activeHotkeys as b (b.id)}
        <div class="row">
          <span class="lbl">{b.label || actionLabel(b.action, b.targetIndex)}</span>
          <kbd class="combo-pill active mono">{b.combo}</kbd>
          <button
            type="button"
            class="unbind-btn"
            aria-label={`Unbind ${b.label || b.combo}`}
            title="Unbind hotkey"
            on:click={() => dispatch('unregister', { id: String(b.id) })}
          >
            <Icon name="trash" size={12} />
            <span>Unbind</span>
          </button>
        </div>
      {/each}
    </div>
  {:else}
    <p class="empty-note">Click any quick preset above or record a custom key combo.</p>
  {/if}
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

  .head {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
  }

  .head-title {
    display: flex;
    align-items: center;
    gap: 6px;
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

  .safe-badge {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    font-size: 10px;
    font-weight: 600;
    padding: 2px 7px;
    border-radius: var(--radius-pill);
    background: var(--accent-emerald-soft);
    border: 1px solid var(--accent-emerald-border);
    color: var(--accent-emerald-ink);
  }

  .presets-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .preset-btn {
    display: flex;
    flex-direction: column;
    align-items: flex-start;
    gap: 5px;
    padding: 8px 9px;
    border-radius: var(--radius-md);
    border: 1px solid var(--border-subtle);
    background: var(--bg-card);
    color: var(--text-primary);
    text-align: left;
    cursor: pointer;
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background-color var(--dur-fast) var(--ease-out),
      box-shadow var(--dur-fast) var(--ease-out),
      transform 90ms var(--ease-spring);
  }

  .preset-btn:hover {
    border-color: var(--border-strong);
    background: var(--bg-hover);
  }

  .preset-btn:active {
    transform: scale(0.98);
  }

  .preset-btn.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    box-shadow: var(--shadow-glow-indigo);
  }

  .preset-top {
    width: 100%;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 4px;
    color: var(--text-primary);
  }

  .preset-btn.active .preset-top {
    color: var(--accent-indigo-ink);
  }

  .preset-label {
    font-size: 11.5px;
    font-weight: 600;
    line-height: 1.2;
  }

  .combo-pill {
    display: inline-flex;
    align-items: center;
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
    padding: 2px 6px;
    border-radius: var(--radius-xs);
    color: var(--text-secondary);
    font-size: 10px;
    font-weight: 600;
  }

  .preset-btn.active .combo-pill,
  .combo-pill.active {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .custom-editor {
    display: flex;
    flex-direction: column;
    gap: 6px;
    padding: 8px;
    border-radius: var(--radius-md);
    background: var(--bg-well);
    border: 1px solid var(--border-subtle);
  }

  .editor-row {
    display: flex;
    align-items: center;
    gap: 6px;
  }

  .action-select,
  .combo-input,
  .idx-input {
    background: var(--bg-card);
    color: var(--text-primary);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-sm);
    padding: 5px 8px;
    font-size: 11.5px;
  }

  .action-select {
    flex: 1 1 auto;
    min-width: 0;
  }

  .idx-input {
    width: 58px;
    flex-shrink: 0;
  }

  .combo-input {
    flex: 1 1 auto;
    min-width: 0;
  }

  .combo-input.capturing {
    border-color: var(--accent-amber-border);
    box-shadow: 0 0 0 2px var(--accent-amber-soft);
  }

  .capture-btn,
  .bind-btn {
    display: inline-flex;
    align-items: center;
    gap: 4px;
    height: 27px;
    padding: 0 9px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--border-subtle);
    background: var(--bg-card);
    color: var(--text-primary);
    font-size: 11px;
    font-weight: 600;
    cursor: pointer;
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .capture-btn:hover {
    border-color: var(--border-strong);
    background: var(--bg-hover);
  }

  .capture-btn.active {
    background: var(--accent-amber-soft);
    border-color: var(--accent-amber-border);
    color: var(--accent-amber-ink);
  }

  .bind-btn {
    background: var(--accent-indigo-soft);
    border-color: var(--accent-indigo-border);
    color: var(--accent-indigo-ink);
  }

  .bind-btn:hover:not(:disabled) {
    background: var(--accent-indigo);
    color: var(--accent-indigo-contrast);
  }

  .bind-btn:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }

  .list {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }

  .row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 6px 9px;
    background: var(--bg-card);
    border: 1px solid var(--border-subtle);
    border-radius: var(--radius-md);
    font-size: 11.5px;
    color: var(--text-primary);
  }

  .lbl {
    flex: 1 1 auto;
    min-width: 0;
    font-weight: 500;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .unbind-btn {
    display: inline-flex;
    align-items: center;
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
    flex-shrink: 0;
    transition:
      background-color var(--dur-fast) var(--ease-out),
      border-color var(--dur-fast) var(--ease-out),
      color var(--dur-fast) var(--ease-out);
  }

  .unbind-btn:hover {
    background: var(--accent-rose-soft);
    border-color: var(--accent-rose-border);
    color: var(--accent-rose-ink);
  }

  .empty-note {
    margin: 0;
    font-size: 11px;
    color: var(--text-muted);
    text-align: center;
    padding: 4px 0 2px;
  }
</style>
