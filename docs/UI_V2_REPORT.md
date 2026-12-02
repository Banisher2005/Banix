# Banix UI v2 Verification & Release Report (`0.3.0-preview`)

**Branch:** `ui-v2` (local preview build; not pushed or tagged)
**Installer:** `dist-release/Banix-Setup-0.3.0-preview.exe` (`5,076,404` bytes, SHA-256 `2cc37bb376b90e34e12e69178705ba9bfd8ebec4dec62ac5d82a9b7f64c40485`)
**Portable ZIP:** `dist-release/Banix-0.3.0-preview-portable.zip` (`4,419,799` bytes, SHA-256 `4f05e8a57d90e3f062bed49f99acbec87224dc09df98ba42b78e33a141868b92`)

---

## 1. Release Gates Summary (G1–G6)

| Gate | Requirement | Command / Evidence | Status | Observed Result |
| :--- | :--- | :--- | :--- | :--- |
| **G1 Build & Unit Tests** | C++ engine, CTest, Vitest, Tauri Rust tests, `svelte-check`, local installer | `scripts/verify-all.ps1 -Preset release -SkipRealAudio`, `scripts/release-dry-run.ps1 -Version 0.3.0-preview`, `npx --prefix ui svelte-check` | **PASS** | `54/54` CTest passed (incl. M1 clock-skew soak & M3 WASAPI/IPC), `6/6` Vitest passed, `4/4` `cargo test --locked` passed, `svelte-check` `0` errors / `0` warnings, silent install/uninstall smoke check passed |
| **G2 Visual & Contrast QA** | Simple default, For Nerds, Mic Error at `900x600`, `1100x720`, `1440x900`; contrast `>= 4.5:1`; `<= 6` blurred cards; keyboard Tab; reduced motion | `node scripts/ui-v2-qa.mjs final` + `docs/EVIDENCE/ui-v2-final-*.png` | **PASS** | `0` horizontal overflow, `0` overlapping controls, `0` console/page errors, `blurredCount` `5` (Simple) / `6` (For Nerds), pixel contrast `>= 7.94:1` (`minContrast 11.68` Simple / `8.43`–`11.83` For Nerds), Tab `:focus-visible` `2px solid`, `0` RAF ticks over 600ms under `prefers-reduced-motion: reduce` |
| **G3 Interactive Contract** | Instant click/state feedback (`< 100 ms`), confirmed `< 500 ms`, reject toast+revert, `Copy name`, HTML5 drag-and-drop | `node scripts/ui-v2-qa.mjs final` (`?mock=1`, `?mockReject=1`) | **PASS** | Toggle feedback `59 ms`, confirmed `64 ms`; `Copy name` -> `✓ Copied`; `Back to normal` <-> `Turn Banix on` round-trip ok; `?mockReject=1` reverts toggle + shows toast; HTML5 drag-and-drop (`Brave Browser` onto `Game` strip) `assignedBrave: true` |
| **G4 Real Audio & Loop Check** | Live WASAPI capture + Bluetooth/VB-Cable routing + `glitch-detect --loop-check` | Host check: `banixctl doctor`, `ProcessIdToSessionId` vs `WTSGetActiveConsoleSessionId` | **NOT VERIFIED ON REAL AUDIO** | Automation ran in non-console session `4` while active desktop console session was `3`, and `banixctl doctor` reported `mic_permission: E_ACCESSDENIED` on `Microphone Array (AMD Audio Device)` (`glitch-detect --loop-check` verified cleanly on synthetic WAVs in P1; real hardware loopback left for Step 5 below) |
| **G5 Safety & Recovery** | `BackToNormal`, `TurnBanixOn`, OS render+capture defaults snapshot, watchdog crash respawn | Live `banixd.exe --watchdog` pipe probe + `BanixSupervisorTest` | **PASS** | `default_device_backup.json` (`version: 2`) captured both `prev_console` and `prev_capture_console`; `BackToNormal` -> `standby: true`; `TurnBanixOn` -> `standby: false`; forced `taskkill /F` on child `banixd.exe` recovered and respawned pipe (`recoveredAfterChildKill: true`, clean shutdown `exit 0`) |
| **G6 Idle CPU Budget** | Animated WebGL topographic backdrop + Orb calm silence `<= 3%` of 1 core over 5s | CDP `Performance.getMetrics` in `scripts/ui-v2-qa.mjs final` (`1100x720`) | **PASS** | Over 5s idle: `TaskDuration = 0.1108 s` (`mainThreadCpuPct = 2.22%`), `ScriptDuration = 0.0282 s` (`scriptCpuPct = 0.56%`) |

---

## 2. Before / After Evidence

- **UI v1 Baseline:** [ui-final-1280x800.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-final-1280x800.png)
- **UI v2 Default Simple Mode (`1100x720`):** [ui-v2-final-simple-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-1100x720.png)
- **UI v2 Simple Mode Compact (`900x600`):** [ui-v2-final-simple-900x600.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-900x600.png)
- **UI v2 Simple Mode Large (`1440x900`):** [ui-v2-final-simple-1440x900.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-1440x900.png)
- **UI v2 Mic Permission / Error Banner (`1100x720`):** [ui-v2-final-mic-error-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-mic-error-1100x720.png)
- **UI v2 `For Nerds` Mixer Mode (`900x600` / `1100x720` / `1440x900`):**
  - [ui-v2-final-nerds-900x600.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-900x600.png)
  - [ui-v2-final-nerds-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-1100x720.png)
  - [ui-v2-final-nerds-1440x900.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-1440x900.png)

---

## 3. Architecture & Product Decisions

Logged in [DECISIONS.md](file:///C:/Users/tanu/Desktop/Banix/docs/DECISIONS.md):
- **D-025:** Bluetooth detection via `PKEY_Device_EnumeratorName` (`"bth"` prefix + friendly-name fallback), `40 ms` Bluetooth jitter ring fill + `16 kHz` HFP scaling, SHM v2 (`448` B) pre-gate `micRawLevel` + 32 zero-allocation Goertzel `micBands` + `stateGen`, `DefaultDeviceGuard` `version: 2` render+capture backup + `BackToNormal`/`TurnBanixOn`, VB-Cable `CABLE Output -> CABLE Input` feedback loop guard, `glitch-detect --loop-check`, Tauri `dragDropEnabled: false`, optimistic toggle states.
- **D-026:** First-run opens directly into non-blocking `Simple` Mode (`Setup guide` remains available in top bar; `SetupWizard` auto-open stays scoped to `For Nerds`), `TopographicBg` capped at ~20 fps (`DPR <= 1.5`), idle-skipping `Orb`, and strict `<= 6` blurred glass surfaces (`5` Simple, `6` For Nerds).

---

## 4. Self-Critique Loop Summary (3 Loops)

### Defects Caught & Fixed Across Loops 1–3
1. **Loop 1:** `"Copy name"` button over bright contour ridge dipped to `4.28:1` on `900x600` -> darkened `.ctrl-btn.accent` / `.is-on` backing (`11.68:1` pixel contrast).
2. **Loop 1:** Tight bottom edge at `900x600` -> added compact `@media (max-height: 660px)` padding/visualizer height rules so all 3 cards + `Last step` bar fit inside `600px`.
3. **Loop 1:** `VoiceVisualizer` kept scheduling `requestAnimationFrame` under `prefers-reduced-motion: reduce` (`14` RAFs / 600ms) -> disabled continuous RAF scheduling when reduced motion is active (`0` RAFs / 600ms).
4. **Loop 2:** `"✓ Copied"` waited on async `navigator.clipboard.writeText` resolution -> updated `copiedName = true` immediately on click.
5. **Loop 2/3:** Real drag-and-drop failure exposed missing `on:dragenter={onDragOver}` in `ChannelStrip.svelte` and non-reactive `appsForChannel(src.index)` closure in `App.svelte` (Svelte 4 didn't invalidate strip app pills on `apps` changes) -> fixed `appsForChannel(src.index, apps)` reactivity (`DND_TEST assignedBrave: true`).
6. **Loop 3:** `"Mic off"` badge inside `.viz-wrap` sat slightly high relative to centered orb ring + idle orb kept recomputing 32-band arrays -> moved badge inside `.viz-stage` center and skipped 32-band math when `style === 'orb'` (`2.22%` idle main-thread CPU).

### Fresh-Eyes Walkthrough (Last Loop)
- **Top bar:** `[BX] Banix` identity, green `Ready` engine pill, `Virtual mic ready` status pill, red-accented `Back to normal` emergency restore button, `Setup guide` modal trigger, `For Nerds` mode toggle.
- **Card 1 (`Your voice`):** Plain-language title + subtitle, microphone device dropdown, glowing purple/cyan WebGL `Orb` (or `Bars`/`Radial`/`Grid`/`Line`/`Dots`), live green/red status indicator (`Hearing you well` / exact Windows mic fix button), `Voice Clarity` toggle, `Mute my voice` button.
- **Card 2 (`Play music in my mic`):** Clear `Send to my mic: On/Off` pill, active app dropdown (`● playing now — Spotify`), `Music loudness in mic` `0–100%` slider + footnote explaining headphone volume stays in Windows.
- **Card 3 (`Hear myself`):** Toggle chip (`On`/`Off`) + honest amber warning when Bluetooth headphones are active (`~0.2 s` delay).
- **Footer (`Last step`):** Exact virtual mic string (`CABLE Output (VB-Audio Virtual Cable)`) + instant `Copy name` -> `✓ Copied` button.

### Final Self-Scores (1–5)
- **Readability:** `5 / 5` (`Inter` / `Segoe UI Variable`, crisp labels, zero clipped strings, zero jargon in Simple Mode)
- **Contrast:** `5 / 5` (lowest measured text-over-glass contrast ratio across all 7 screenshots is `7.94:1`, well above WCAG AA `4.5:1`)
- **Visual Hierarchy:** `5 / 5` (`Your voice` hero spans left column, secondary music & sidetone stack cleanly on right, copyable virtual-mic name anchors footer)
- **Interactive Clarity:** `5 / 5` (`< 65 ms` click feedback + confirmed badges, toast + revert on errors, drag-and-drop & picker both verified)
- **Clutter Reduction:** `5 / 5` (3 cards + footer vs raw 6-strip matrix console; advanced DSP, Delay, Apps matrix, Hotkeys neatly behind `For Nerds`)
- **Calming Polish:** `5 / 5` (dark `#07080c` canvas, subtle 20 fps contour ridges reacting gently to cursor/voice, smooth 60/250 ms orb ballistics, `2.22%` idle CPU)

---

## 5. Human-Only Items

1. Enable **Let desktop apps access your microphone** in Windows Settings (`ms-settings:privacy-microphone`) so `Microphone Array (AMD Audio Device)` stops returning `E_ACCESSDENIED`.
2. Run live audio tests from your active desktop login (`Session 3`) if automated CI/loopback capture is desired: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/e2e-real-audio.ps1`.

---

## 6. 2-Minute Real-Earbud Smoke Test (`Banix-Setup-0.3.0-preview.exe`)

1. Run `dist-release\Banix-Setup-0.3.0-preview.exe` and open **Banix** (starts in **Simple Mode**). Confirm Windows desktop mic permission is enabled if prompted by `Open Windows mic settings`.
2. Put on earbuds (`Headphones (OnePlus Nord Buds 3)` or wired headphones) and speak into your mic: confirm the glowing `Orb` pulses smoothly and reads **Hearing you well** with **Voice Clarity ✓ On**. (Click **Bars / Radial / Grid / Line / Dots** to verify style switching.)
3. Start Spotify/YouTube, select it under **Play music in my mic**, set loudness around `35%`, and click **Send to my mic: On**.
4. Click **Copy name** in **Last step** (`CABLE Output (VB-Audio Virtual Cable)`), select it as Input Device in **Discord Mic Test** (or OBS Audio Input Capture), speak while music plays — confirm friends/recording hear clean voice + music with zero stutter, metallic echo, or crackling.
5. Click **Back to normal** in the top bar: confirm Windows playback & recording defaults immediately return to normal and closing Banix leaves clean audio.
