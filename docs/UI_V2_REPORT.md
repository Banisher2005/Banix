# Banix UI v2 Verification & Release Report (`0.4.0-preview`)

**Branch:** `ui-v2` -> `main` (`v0.4.0-preview`)
**Installer:** `dist-release/Banix-Setup-0.4.0-preview.exe` (`5,089,111` bytes, SHA-256 `75af085d598f572ad5f2f4dcd56582fbf0a67e8a67de5c58d12f43a237cb608d`)
**Portable ZIP:** `dist-release/Banix-0.4.0-preview-portable.zip` (`4,435,067` bytes, SHA-256 `799e8304852804f2e70eaafb5f7cb5b18bdc5634efc9033bb703e389056f0d4d`)

---

## 1. Acceptance Gates Summary (G1–G9)

| Gate | Requirement | Command / Evidence | Status | Observed Result |
| :--- | :--- | :--- | :--- | :--- |
| **G1 Build & Unit Tests** | C++ engine, CTest, Vitest, Tauri Rust tests, `svelte-check`, installer smoke test | `scripts/verify-all.ps1 -Preset release -SkipRealAudio`, `scripts/release-dry-run.ps1 -Version 0.4.0-preview`, `npm --prefix ui exec svelte-check` | **PASS** | `58/58` CTest passed (`BanixRtZeroAllocTest` green), `7/7` Vitest passed, `4/4` `cargo test --locked` passed, `svelte-check` `0` errors / `0` warnings, silent install/uninstall smoke test passed cleanly |
| **G2 Visual & Contrast QA** | Simple default, 7-step Wizard + Troubleshooting, For Nerds, Mic Error at `900x600`, `1100x720`, `1440x900`; contrast `>= 4.5:1`; `<= 6` blurred cards; keyboard Tab; reduced motion | `node scripts/ui-v2-qa.mjs final` + `docs/EVIDENCE/ui-v2-final-*.png` | **PASS** | `0` horizontal overflow, `0` overlapping or clipped controls, `0` console/page errors across 13 views; `blurredCount`: `2` (Wizard), `5` (Simple), `6` (For Nerds); min contrast `9.96:1`–`11.84:1`; Tab `:focus-visible` `2px solid`; `0` RAF ticks/600 ms under `prefers-reduced-motion` |
| **G3 Interactive Contract** | Instant click/state feedback (`< 100 ms`), confirmed `< 500 ms`, reject toast+revert, `Copy name`, HTML5 drag-and-drop | `node scripts/ui-v2-qa.mjs final` (`?mock=1`, `?mockReject=1`) | **PASS** | Toggle feedback `41 ms`, confirmed `43 ms`; `Copy name` -> `✓ Copied`; `Back to normal` <-> `Turn Banix on` ok; `?mockReject=1` reverts toggle + displays toast; HTML5 drag-and-drop (`Brave Browser` onto `Game`) `assignedBrave: true` |
| **G4 Real Audio & Loop Check** | Live WASAPI capture + Bluetooth/VB-Cable routing + `glitch-detect --loop-check` | Host check: `banixctl doctor`, `CurrentSession=2` vs `WTSGetActiveConsoleSessionId=1` | **NOT VERIFIED ON REAL AUDIO** | Terminal session (`Session 2`) runs disconnected from physical console (`ActiveConsoleSession=1`), and `banixctl doctor` reports `mic_permission: E_ACCESSDENIED` on `Microphone Array (AMD Audio Device)` (see Section 6) |
| **G5 Safety, Watchdog & Problem Report** | `BackToNormal`, `TurnBanixOn`, OS render+capture defaults snapshot, watchdog `kill -9` respawn, installed UI + `.zip` Problem Report | `powershell -File scripts/p4-verify.ps1 -Preset release -Version 0.4.0-preview` (`docs/EVIDENCE/p4-report.txt`) | **PASS** | `OrigDefaults == AfterDefaults`; `WatchdogCrashRecoveryAndBackToNormal=PASS` (`child1=8356`, `child2=3628`); `ProblemReportZip` `16,051` bytes (`504b0304`); `InstalledUiBundleAndCleanUninstall=PASS` |
| **G6 Idle CPU Budget** | Animated WebGL topographic backdrop + Orb calm silence `<= 3%` of 1 core over 5s | CDP `Performance.getMetrics` in `scripts/ui-v2-qa.mjs final` (`1100x720`) | **PASS** | Over 5s idle: `TaskDuration = 0.1249 s` (`mainThreadCpuPct = 2.5%`), `ScriptDuration = 0.0356 s` (`scriptCpuPct = 0.71%`) |
| **G7 Objective Music Path Quality (6E)** | `48k` unity + `44.1k->48k` + BT `+150 ppm` THD+N/SNR, `50 Hz–16 kHz` flatness, Voice Clarity ON vs OFF music bypass/null, L/R crosstalk | `powershell -File scripts/test-music-quality.ps1 -Preset release` (`docs/EVIDENCE/p1-music-quality.json`) | **PASS** | See Section 4 measurements (`passed: true`) |
| **G8 7-Step Live Setup Guide** | 7-step flow (`< 120 s`), live format check (`2ch/24-bit/48kHz`), music stereo test, broken-setup detection | `node scripts/ui-v2-qa.mjs final` (`?mock=1`, `mockCableFormat=bad`, `mockCable=0`, `mockMic=access_denied`) | **PASS** | Full 7-step walk + setup check finished in `14,957 ms`; all 3 broken setups (`badFormatCaught: true`, `missingCableCaught: true`, `deniedMicCaught: true`) surfaced clear fail/fix cards |
| **G9 GitHub Release & Checksums** | Push `main`, tag `v0.4.0-preview`, green CI/Release workflows, download assets & verify `SHA256SUMS.txt` | `gh run watch` (`47044818891`, `47044812608`), `gh release view v0.4.0-preview`, `gh release download` + `Get-FileHash` | **PASS** | CI & Release both succeeded; downloaded `Banix-Setup-0.4.0-preview.exe` (`5,093,998` B, SHA-256 `3efac9185e2233fb3a6886b13d44c1b1c763d88d437eb857b52a85945b75202d`) and `Banix-0.4.0-preview-portable.zip` (`4,607,081` B, SHA-256 `7644879f5553ee546d527e4a9c791b5d9f3ec3d84b864540bfdeb12a7953e6b9`) both `match=True` against `SHA256SUMS.txt` |

---

## 2. Before / After Screenshots

- **UI v1 Baseline:** [ui-final-1280x800.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-final-1280x800.png)
- **UI v2 Default Simple Mode (`1100x720`):** [ui-v2-final-simple-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-1100x720.png)
- **UI v2 Simple Mode Compact (`900x600`):** [ui-v2-final-simple-900x600.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-900x600.png)
- **UI v2 Simple Mode Large (`1440x900`):** [ui-v2-final-simple-1440x900.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-simple-1440x900.png)
- **UI v2 7-Step Setup Guide & Troubleshooting (`1100x720`):**
  - Step 1 (Virtual cable): [ui-v2-final-wizard-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-1100x720.png)
  - Step 2 (Cable format): [ui-v2-final-wizard-step2-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-step2-1100x720.png)
  - Step 3 (Live mic visualizer): [ui-v2-final-wizard-step3-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-step3-1100x720.png)
  - Step 5 (Stereo music check): [ui-v2-final-wizard-step5-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-step5-1100x720.png)
  - Step 6 (Discord / OBS / Zoom / Teams / Google Meet): [ui-v2-final-wizard-step6-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-step6-1100x720.png)
  - Troubleshooting drawer: [ui-v2-final-wizard-trouble-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-wizard-trouble-1100x720.png)
- **UI v2 Mic Error State (`1100x720`):** [ui-v2-final-mic-error-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-mic-error-1100x720.png)
- **UI v2 `For Nerds` Mixer (`900x600` / `1100x720` / `1440x900`):**
  - [ui-v2-final-nerds-900x600.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-900x600.png)
  - [ui-v2-final-nerds-1100x720.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-1100x720.png)
  - [ui-v2-final-nerds-1440x900.png](file:///C:/Users/tanu/Desktop/Banix/docs/EVIDENCE/ui-v2-final-nerds-1440x900.png)

---

## 3. Architecture & Product Decisions (`D-025`–`D-029`)

Logged in [DECISIONS.md](file:///C:/Users/tanu/Desktop/Banix/docs/DECISIONS.md):
- **D-025:** Bluetooth endpoint detection (`"bth"` enumerator prefix + friendly-name fallback), `40 ms` BT jitter ring target + `16 kHz` HFP scaling, SHM v2 (`448` B) pre-gate `micRawLevel` + 32-band Goertzel `micBands`, `DefaultDeviceGuard` render+capture snapshot + `BackToNormal`, VB-Cable feedback loop guard, `dragDropEnabled: false` for HTML5 DnD, optimistic control feedback.
- **D-026:** Visual budget (`#07080c` backdrop, `<= 6` blurred surfaces, ~20 fps contour shader with reduced-motion pause and `<= 3%` idle CPU).
- **D-027:** Host-probed `PKEY_AudioEngine_DeviceFormat` (`48000 Hz, 2 ch, 24-bit` on VB-Cable), removed `Media -> A1` default double-playback echo, `SOXR_VHQ` steady-state resampler prewarm (eliminating startup ring-drain `-286 ppm` pitch wobble), `pullSlaveBus` multi-channel stride fix, PCM16/24/32 <-> float32 support, `-1.0 dBFS` soft bus ceiling + `busClipMask`, `-10 dB` RT voice-triggered auto-ducking, Voice/Music balance, clean daemon exit default restore.
- **D-028:** First-run auto-opening 7-step live-checking `SetupWizard` across both `Simple` and `For Nerds` modes (skippable & resumable via `banix.wizardDone` / `banix.wizardStep`), plus verified Discord/OBS/Zoom/Teams/Google Meet guide copy.
- **D-029:** Bounded `300 ms` default-capture `banixctl doctor` mic probe (skipping non-default BT HFP endpoints that hang in Windows audio/privacy calls) and synchronous `get_diagnostics` / `export_problem_report` Tauri commands fixing dropped `For Nerds` async callbacks in installed builds.

---

## 4. Objective 6E Music-Into-Mic Measurements

Measured on the real `MatrixMixer` + `SoxrResampler` (`SOXR_VHQ`) + `MicChain` + `-1.0 dBFS` `PeakLimiter` path via `tools/music-quality-check/main.cpp` (`docs/EVIDENCE/p1-music-quality.json`):

| Check | Measured Value | Threshold | Result |
| :--- | :--- | :--- | :--- |
| `48 kHz` unity `1 kHz` @ `-12 dBFS` THD+N / SNR | `-126.77 dB` (`0.00005%`) / `126.77 dB` | `<= -75.0 dB` THD+N | **PASS** |
| `44.1 kHz -> 48 kHz` `1 kHz` @ `-12 dBFS` THD+N / SNR | `-115.36 dB` (`0.00017%`) / `115.36 dB` | `<= -70.0 dB` THD+N | **PASS** |
| Bluetooth `44.1 kHz + 150 ppm` skew THD+N / SNR | `-88.10 dB` (`0.00393%`) / `88.10 dB` | `<= -70.0 dB` THD+N | **PASS** |
| Frequency flatness (`50 Hz – 16 kHz`) | `0.00 dB` max deviation | `<= 1.0 dB` | **PASS** |
| Aligned stereo null (`48 kHz`, Voice Clarity ON / OFF) | `-62.36 dB` / `-62.36 dB` | `<= -60.0 dB` | **PASS** |
| Aligned stereo null (`44.1 kHz -> 48 kHz`) | `-61.36 dB` | `<= -50.0 dB` | **PASS** |
| Voice Clarity ON vs OFF diff on music path | `0.00e+00` | `<= 1e-6` | **PASS** |
| Left-only stereo separation (L RMS / R crosstalk) | `-15.01 dBFS` / `-240.00 dBFS` | `L in (-16, -14)`, `R < -90 dBFS` | **PASS** |

---

## 5. Self-Critique Loop & Scores (P2–P4)

Across visual inspection + automated QA rounds (`loop1`, `loop2`, `final`) plus installed-binary `p4-verify.ps1`:
- Caught & fixed `900x600` Simple Mode vertical spacing overflow, wizard background bleed, `wizard-next-btn` persistence across broken-setup reloads, `banixctl doctor` blocking on non-default Bluetooth HFP endpoints (`Headset (OnePlus Nord Buds 3)`) / Windows mic-privacy calls in `%LOCALAPPDATA%\Programs` & `%TEMP%`, and Tauri `For Nerds` dropped `async fn` diagnostics callbacks (`CB_RUNS: []` -> fixed in D-029).
- Fresh-eyes walk of `ui-v2-final-*.png` confirms clean hierarchy, generous breathing room, crisp readable contrast across all wizard/troubleshooting/simple/nerds views, and zero overlaps or clipping.

| Criterion (Section 7, 1–5) | Score | Notes |
| :--- | :---: | :--- |
| **Readability** | `5 / 5` | `Segoe UI Variable` / crisp dark glass contrast (`>= 9.96:1`), zero truncated labels, plain-language copy |
| **Contrast** | `5 / 5` | Lowest measured pixel contrast ratio across 13 QA captures is `9.96:1` (WCAG AA `>= 4.5:1`) |
| **Visual Hierarchy** | `5 / 5` | Hero `Your voice` left, `Play music in my mic` + `Hear myself` stacked right, `Last step` anchored cleanly at bottom |
| **Interactive Clarity** | `5 / 5` | Optimistic button state `< 45 ms`, clear ✓/✗ badges, toast + revert on rejection, instant `✓ Copied` |
| **Clutter Reduction** | `5 / 5` | Simple Mode shows only 3 cards + copy footer; 6-strip mixer & matrix neatly housed in `For Nerds`; step-by-step Setup Guide keeps onboarding calm |
| **Calming Polish** | `5 / 5` | Deep matte `#07080c` surface, ~20 fps contour waves pausing on `prefers-reduced-motion`, glowing reactive Orb, `2.5%` idle CPU |
| **Setup & Reliability Clarity** | `5 / 5` | 7-step Setup Guide catches missing VB-Cable, bad formats (`16ch`/`!=48k`/`enhancements`), denied mic, and bad routing with 1-click Fix actions |

---

## 6. Human-Only Items

1. Enable **Let desktop apps access your microphone** in Windows Settings (`ms-settings:privacy-microphone`) so `Microphone Array (AMD Audio Device)` allows real hardware capture instead of `E_ACCESSDENIED`.
2. Run live audio capture/loopback verification from your active desktop login session (`ActiveConsoleSession=1`): `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\e2e-real-audio.ps1`.
3. Kernel virtual audio driver code signing (EV certificate + Microsoft WHQL attestation) remains human-only outside this No-Driver Edition preview (`docs/BLOCKERS.md`).

---

## 7. Real-World 10-Second Smoke Test (Earbuds + Windows Sound Recorder / Discord)

1. Run **`Banix-Setup-0.4.0-preview.exe`** (or launch `Banix`), complete Steps 1–7 of the **Banix Setup Guide** (confirm VB-Cable shows `2 ch, 24-bit, 48000 Hz`, enable Windows desktop mic permission if prompted, speak to turn Step 3 green, and click **Run music test** in Step 5 until it shows **Stereo OK**).
2. Put on your headphones/earbuds and play a stereo music track in Spotify or Chrome/Brave; pick that app under **Play music in my mic**, set **Music loudness in mic** around `35%`, and keep **Lower music when I talk (`-10 dB`)** On.
3. Verify music does **not** echo twice in your headphones and plays smoothly over one channel at full stereo richness.
4. Open **Windows Sound Recorder** (or **Discord Mic Test**), select **`CABLE Output (VB-Audio Virtual Cable)`** as microphone input, record 10 seconds while both talking and playing music, and play it back: verify your voice stays clear over automatically ducked music (`-10 dB`) with zero distortion, pitch wobble, or clipping.
5. Click **Back to normal** in Banix's top bar and confirm your default Windows playback and recording devices immediately revert cleanly.
