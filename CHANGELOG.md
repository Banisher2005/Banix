# Changelog

All notable changes to Banix are documented in this file.

## [0.3.0-preview] - 2026-12-03 (UI v2 Preview)
- **Functional fixes:** Fixed Bluetooth HFP/A2DP jitter & enumerator detection (`PKEY_Device_EnumeratorName` + keyword fallback, `40 ms` ring fill), bumped `BanixShmMeters` to `v2` (`stateGen`, pre-gate `micRawLevel`, 32 zero-allocation Goertzel spectrum bands), added explicit mic diagnostic statuses (`access_denied`/`in_use`/`no_device`/`muted`/`wrong_default`) + 2s/focus `RecheckMic`, fixed WebView2 HTML5 drag-and-drop (`dragDropEnabled: false` + `appsForChannel` reactivity + `dragenter`), added VB-Cable `CABLE Output -> CABLE Input` feedback loop rejection + `glitch-detect --loop-check`, and implemented one-click `Back to normal` (`BackToNormal`/`TurnBanixOn` + `DefaultDeviceGuard` render & capture snapshots).
- **Simple Mode default UI & Visual layer:** Made plain-language 3-card Simple Mode (`Your voice`, `Play music in my mic`, `Hear myself`, plus VB-Cable `Last step` bar) the non-blocking default view with `For Nerds` toggle, added live `ogl` `Orb` + 5 switcher modes (`Bars`, `Radial`, `Grid`, `Line`, `Dots`), added subtle interactive `ogl` topographic contour background (`20 fps`, `DPR <= 1.5`, static PNG fallback & `prefers-reduced-motion` pause) with `<= 6` frosted-glass containers, and added dev-only `?mock=1` daemon harness.
- **Verification:** Verified cleanly across CTest (`54/54`), `banixctl doctor`, Vitest (`6/6`), `cargo test --locked` (`4/4`), live `BackToNormal`/watchdog crash recovery, and Playwright QA at `900x600`/`1100x720`/`1440x900` (`minContrast >= 8.43`, `0` console/page errors, `2.22%` idle main-thread CPU). (Note: live audio loopback tests require an active desktop console session and microphone privacy permission on the host.)

## [0.2.0-preview] - 2026-12-02 (No-Driver Production Preview)
- **P0:** Added rotating file loggers (`%LOCALAPPDATA%\Banix\logs\{banixd,banix-ui,banixctl}.log`), `banixctl doctor [--json]`, `scripts/verify-all.ps1`, empirical installed-build symptom reproduction (`docs/EVIDENCE/p0-*`), and root-cause analysis (`docs/ROOT_CAUSES.md`).
- **P1:** Implemented real WASAPI multi-stream `AudioEngine` (`Capture`, `Loopback`, `ProcessLoopback` `IncludeTree`, `A1` master + `A2`/`B1`/`B2` Drift+`soxr` slave render buses, live `IAudioSessionManager2` `ListSessions`, `SetBusDevice`, `SetSourceDevice`, `AssignApp`, Supervisor PnP churn recovery), fixed VB-Cable 128-frame period-lock conflict (`0x8889000a`), and verified 5-minute host-safe real-device E2E audio routing (`0` glitches, `0` steady-state xruns, exact `-12.00 dB` gain tracking, `docs/EVIDENCE/p1-e2e-report.txt`).
- **P2:** Wired `banix-ui.exe` sibling auto-launch of `banixd.exe`, removed fake offline state & silent bypasses, promoted active `48 kHz` WASAPI render buses cleanly to hardware master clock (eliminating B1-only sleep-timer glitches), and verified real `banix-ui` <-> `banixd` <-> VB-Cable E2E (`scripts/e2e-ui-daemon.ps1`, `docs/EVIDENCE/p2-e2e-report.txt`).
- **P3:** Redesigned studio mixer console (`tokens.css` dark + light theme, 60 fps peak-hold meters, calibrated channel strips with Solo & Send-To chips, drag-and-drop & accessible app routing, plain-language Mic Clarity drawer & mic test meter, 3-step First-Run Wizard, Diagnostics modal, persisted window geometry, enhanced tray menu) and completed 4 WebView2 visual QA screenshot rounds (`docs/EVIDENCE/ui-final-*.png`).
- **P4:** Fixed release packaging (`tauri build --no-bundle` custom-protocol embed), hardened Inno Setup installer with WebView2 & VC++ x64 checks plus uninstall artifact cleanup, added `banixd.exe --watchdog` crash auto-restart + crash-backup default-device recovery (`docs/EVIDENCE/p4-report.txt`), PII-redacted `"Report a problem (.zip)"` exporter, and opt-in GitHub Releases update check.
- **P5:** Executed 30-minute (`1800 s`, `48 kHz`) real-WASAPI soak (`scripts/p5-soak.ps1`: `168,773` callbacks, `86,411,776` frames, `0` steady-state xruns, `14.11 MB` idle RAM, `17.41 MB` avg active RAM, `0.431%` avg CPU, 3 UI open/close cycles with zero leaks, 1800s `44.1k->48k` skew WAV `0` glitches/dropouts) and published latency budget & telemetry in `docs/PERF.md` (`docs/EVIDENCE/p5-*`).
- **P6:** Updated production `README.md` with embedded screenshots, 2-minute Quick Start, VB-Cable & mic-privacy guidance, FAQ, clean uninstall instructions, bumped release manifests to `0.2.0-preview`, cleaned `docs/BLOCKERS.md`, and verified `v0.2.0-preview` installer & portable release artifacts.

## [0.1.0-preview] - 2026-12-01 (No-Driver Preview Edition)

### Added
- **Real-Time Audio Engine (`banixd`, `banixctl`):**
  - Lock-free SPSC frame rings (`SpscFrameRing`), MMCSS `"Pro Audio"` + FTZ/DAZ thread guard (`RtThreadScope`), PI drift controller + dynamic `libsoxr` resampler, event-driven WASAPI capture/loopback/render streams.
  - Full `N x M` Matrix Mixer with crosspoint gain/mute, per-bus delay compensation (`0–200 ms`), soft limiter, routing cycle rejection, and broadcast/chat Mix-Minus enforcement (`B1` blocks mic + chat loopback).
  - Real-time Mic DSP chain: `80 Hz HPF -> RNNoise (nnnoiseless 480-frame) -> Gate -> Compressor -> True-Peak/Ceiling Limiter`, plus `Voice Clarity` smart macro.
  - Windows Per-App Capture & Routing: OS-version-guarded process loopback (`ActivateAudioInterfaceAsync` with `banixd` self-exclusion) and `IAudioPolicyConfigFactory` wrapper.
  - Supervisor & Default-Device Guard: `IMMNotificationClient` hot-plug handling, crash-safe default-device backup/restore, EcoQoS opt-out.
- **IPC & Daemon (`banixd`):**
  - MessagePack framed named pipe (`\\.\pipe\banix-control`, current-user DACL) and 60 Hz shared-memory meters (`Local\banix-meters`), versioned JSON presets (`%APPDATA%\Banix\presets`), Windows tray icon & Run-key autostart support.
- **Console UI (`banix-ui`, Tauri v2 + Svelte):**
  - Dark minimal mixer console: channel strips + 30 Hz live VU meters, routing matrix, output buses with delay sliders, Mic Clarity card + Advanced DSP drawer, presets switcher, per-app routing table, global/push-to-play hotkeys, and first-run microphone privacy + VB-Cable setup banner.
- **Virtual Cable Blueprint (`driver/`):**
  - SysVAD-derived WaveRT kernel driver source (`System/Game/Chat/Media/Aux` + `Mic Feed -> Banix Mic`, `48 kHz` stereo float32, x64 + ARM64 INF, HVCI/Spectre build project), `DriverEndpoints` user-mode detector, `docs/signing.md`, `scripts/testsign-vm.ps1`, and `scripts/attest-submit.ps1` (shipping compiled & signed in `v0.2.0`).
- **Installer & Release Tooling:**
  - Inno Setup installer/uninstaller (`installer/banix.iss`), portable zip + `SHA256SUMS.txt`, GitHub Actions CI & Release workflows, `glitch-detect` + `clock-skew-sim` verification tools.
