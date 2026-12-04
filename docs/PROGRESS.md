# Banix Progress Tracker

## Milestone 1: Headless CLI Prototype (`banixctl`)
- [x] **M1.0** Repo scaffold (`CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `.gitignore`, `README.md`, `LICENSE`, `AGENTS.md`, `docs/*`, `.github/workflows/ci.yml`)
- [x] **M1.1** `engine/include/banix/rt/spsc_ring.hpp` + unit & multi-thread concurrency stress tests (`test_spsc_ring`)
- [x] **M1.2** `engine/include/banix/rt/rt_guard.hpp` + unit verification (`test_rt_guard`)
- [x] **M1.3** `engine/include/banix/rt/drift_controller.hpp` + ±200 ppm closed-loop simulation test (`test_drift_controller`)
- [x] **M1.4** `soxr` probe (`tools/probe-soxr`) & variable-rate resampler (`engine/include/banix/dsp/resampler.hpp` + `engine/src/resampler.cpp`) + test (`test_resampler`)
- [x] **M1.5** WASAPI endpoint enumeration & `tools/probe-wasapi` (verify `GetMixFormat`, `IAudioClient3` vs fallback, loopback behavior on real machine)
- [x] **M1.6** WASAPI event-driven capture & render streams (`engine/include/banix/wasapi/streams.hpp` + `IAudioClient::Initialize` fallback + format adaptation)
- [x] **M1.7** 2-input Milestone 1 mixer (`engine/include/banix/graph/m1_mixer.hpp` + `engine/src/graph/m1_mixer.cpp`) + offline deterministic test (`test_m1_mixer`)
- [x] **M1.8** `cli/` (`banixctl list-devices` and `banixctl run --mic <id> --app-endpoint <id> --out <id>`)
- [x] **M1.9** `tools/glitch-detect` & `tools/clock-skew-sim` + automated M1 acceptance script (`scripts/verify-m1.ps1`)
- [x] **M1.10** Local M1 gate verified (`scripts/verify-m1.ps1` green on Release 30-min sim + ASan; human-only H-001 hardware soak & H-002 remote CI logged in `docs/BLOCKERS.md`)

## Phase A: Milestone 3 Core Engine (No Driver Needed)
- [x] **A.1** Mic DSP chain (`HPF 80 Hz -> RNNoise [480-frame staging] -> noise gate -> compressor -> limiter`, RT-safe, unit tests per stage + measurable noise-floor reduction test)
- [x] **A.2** Matrix mixer (`N sources x M buses`, crosspoint gain/mute, per-bus delay line, master gain, limiter, DAG cycle rejection & B1 mix-minus enforcement + unit tests)
- [x] **A.3** Process loopback probe (`tools/probe-process-loopback`) & module (`ActivateAudioInterfaceAsync`, OS detection, graceful fallback, `EXCLUDE_TARGET_PROCESS_TREE` of `banixd`)
- [x] **A.4** Per-app endpoint assignment probe (`tools/probe-policy-config`) & version-guarded `IAudioPolicyConfigFactory` wrapper with fallback
- [x] **A.5** Supervisor (`IMMNotificationClient` device churn, stream rebuild, sleep/resume, EcoQoS opt-out, default-device fail-safe guard P2)
- [x] **A.6** Phase A Gate: `scripts/verify-m1.ps1` + `scripts/verify-m3.ps1` green

## Phase B: IPC + `banixd` Daemon
- [x] **B.1** `ipc/` contract: versioned MessagePack schema + `static_assert`'ed `Local\banix-meters` shared memory layout
- [x] **B.2** Engine IPC & command queue: named pipe server (`\\.\pipe\banix-control`, current-user ACL), 60 Hz shm meter writer, lock-free command queue into RT graph, versioned JSON presets in `%APPDATA%\Banix`
- [x] **B.3** Tray-resident `banixd` daemon + Windows Run-key autostart + protocol tests (round-trips, version mismatch, cycle rejection, decoder fuzzing)
- [x] **B.4** Phase B Gate: `verify-m3` + headless IPC integration test (`banixd` pipe + shm meters) green

## Phase C: Milestone 4 UI (Tauri v2 + Svelte)
- [x] **C.1** `ui/` Tauri v2 + Svelte scaffold (Rust pipe client + shm reader + 30 Hz meter events, full UI exit on window close while `banixd` stays alive)
- [x] **C.2** Dark minimal UI views: channel strips + VU meters, routing matrix, output devices + delay sliders, Mic card (Voice Clarity + Advanced drawer), presets, app-assignment list, hotkeys (`RegisterHotKey`/Raw Input push-to-play), first-run mic privacy help
- [x] **C.3** UI component tests (`vitest`) + WebView2/smoke verification + RAM measurement (`docs/PERF.md`)

## Phase D: Milestone 2 Virtual Driver (Source & Packaging, No Host Install)
- [x] **D.1** `driver/` SysVAD-derived Banix cable driver source (`System/Game/Chat/Media/Aux` + `Mic Feed -> Banix Mic`, 48 kHz stereo, exclusive off, HVCI-safe), INF, x64/ARM64 packaging, `docs/signing.md`, `scripts/testsign-vm.ps1`, `scripts/attest-submit.ps1`
- [x] **D.2** Engine `DriverEndpoints` module (reads Banix cables via loopback, feeds `Mic Feed`, graceful "no driver present" mode) + WDK status logged in `docs/BLOCKERS.md` if WDK unavailable

## Phase E: Release Engineering (`v0.1.0-preview`)
- [x] **E.1** `installer/` Inno Setup / WiX installer & uninstaller (`banixd` + UI + autostart + default-device restore; Driver edition hook)
- [x] **E.2** `.github/workflows/release.yml` (tags `v*.*.*`, Release x64 build, tests, UI + installer, `Banix-Setup-<ver>.exe`, `Banix-<ver>-portable.zip`, `SHA256SUMS.txt`, GitHub Release)
- [x] **E.3** Docs & notices (`README.md`, `CHANGELOG.md`, `THIRD_PARTY_NOTICES.md`, `SECURITY.md`, `CONTRIBUTING.md`, `.github/ISSUE_TEMPLATE/*`)
- [x] **E.4** Release tiers & `scripts/release-dry-run.ps1` + silent install/uninstall smoke test + local tag `v0.1.0-preview` + `RELEASE_STEPS.md`

---

## Production-Grade Autonomous Run (Real Audio, Redesign, Evidence & Release)

### P0: Root Cause Diagnosis, Logging & `banixctl doctor`
- [x] **P0.1** Audit GitHub Actions CI & Release runs (verify fix, capture failed log `46723610515`, ensure `scripts/verify-all.ps1` scaffold works)
- [x] **P0.2** Add structured rotating non-RT file logging (`%LOCALAPPDATA%\Banix\logs`) for `banixd`, `banix-ui`, and `banixctl`
- [x] **P0.3** Implement `banixctl doctor` (OS build, process loopback, `IAudioClient3`, mic permission, VB-Cable/virtual cable, default devices, EcoQoS, daemon running/pipe/shm/version match)
- [x] **P0.4** Reproduce user symptoms with installed (`Banix-Setup` in temp prefix) build, capture `docs/EVIDENCE/p0-*`, write `docs/ROOT_CAUSES.md` (symptom -> cause -> fix), and push milestone

### P1: Core Audio Works End-to-End on Real Devices (`banixd` Real WASAPI Wiring)
- [x] **P1.1** Wire real WASAPI capture, loopback, process loopback, and multi-bus render (`A1`/`A2`/`B1`) streams + supervisor stream rebuild into `banixd.exe` (no longer synthetic-only!)
- [x] **P1.2** Implement live `ListSessions` audio session enumeration (`IAudioSessionManager2`) & live `AssignApp` (`IAudioPolicyConfigFactory`) + `SetBusDevice` dynamic stream routing in `banixd`
- [x] **P1.3** Build host-safe `scripts/e2e-real-audio.ps1` (snapshot & restore defaults + watchdog; real signal -> `banixd` -> real/VB-Cable outputs -> WAV `glitch-detect` over `>= 5 min`; multi-output delay/mute/gain, Mic->B1 mix-minus, DSP noise-floor difference, process loopback of scripted player) and capture `docs/EVIDENCE/p1-*`; fix every real failure; push milestone

### P2: Daemon <-> UI Contract Proven on Real Stack (Zero Fake Data)
- [x] **P2.1** Auto-start `banixd.exe` cleanly from `banix-ui.exe` if offline (one-click/auto-launch with sibling path lookup), remove/compile-gate all fabricated/mock UI state
- [x] **P2.2** End-to-end integration test spawning real `banixd` + real `banix-ui` proving device list, live signal meters, fader -> real WAV level change, mute, routing toggle, preset round-trip, UI crash survival, UI reconnect after daemon restart (`docs/EVIDENCE/p2-*`); push

### P3: UI Redesign & Mandatory Visual QA Loop
- [x] **P3.1** Implement design tokens CSS (calm Sonar/Wave Link dark + optional light theme, Segoe UI Variable, 8px grid, WCAG AA contrast, keyboard navigation + focus rings, 60 fps interpolated meters)
- [x] **P3.2** Redesign layout: Top bar, horizontal Strip Mixer with Send-To chips + Advanced Matrix, Right Panel (Outputs + drag-and-drop/dropdown Apps list), Mic Clarity card + plain-language Advanced drawer + live mic test meter, 3-step skippable First-Run Wizard, complete state coverage (loading/empty/unplugged/offline/error + Copy Diagnostics), enhanced tray controls, persisted window size/position
- [x] **P3.3** Run `>= 3` Playwright/WebView visual QA rounds at `1280x800`, `1024x680`, and `150%` DPI across all states, inspect screenshots ourselves, iterate & push improvements; save final PNGs to `docs/EVIDENCE/ui-*.png` and embed in `README.md`

### P4: First-Run, Install, Recovery & Diagnostics
- [x] **P4.1** Harden installer (`installer/banix.iss`): WebView2 & VC++ runtime check/bootstrapper hook, clean Start Menu/autostart, clean uninstall restoring default devices & removing artifacts
- [x] **P4.2** Daemon watchdog crash recovery + `kill -9` default-device restore test, in-app "Report a problem" zip exporter (logs + `doctor`), and optional read-only GitHub Releases update check (`docs/EVIDENCE/p4-*`); push

### P5: Performance & 30-Minute Real-Device Soak
- [x] **P5.1** Execute host-safe 30-minute real-device soak (`>= 1800 s` at `48 kHz`), verify `xruns == 0` / clean `glitch-detect`, CPU `< 2%`, `banixd` idle RAM `< 25 MB`, UI close cleanup, and measure actual round-trip latencies vs budget in `docs/PERF.md` + `docs/EVIDENCE/p5-*`; push

### P6: Production Release Engineering (`v0.2.0-preview`) & Final Docs
- [x] **P6.1** Complete production `README.md` (screenshots, 2-min quick start, VB-Cable guide, FAQ, honest limits, uninstall), notices, verified `verify-all.ps1` + `release-dry-run.ps1`, green CI & published GitHub Release `v0.2.0-preview` (`Banix-Setup-0.2.0-preview.exe`, portable `.zip`, `SHA256SUMS.txt`), clean `docs/BLOCKERS.md`

---

## UI v2 Clean Music Mix, 7-Step Setup Guide & Release (`v0.4.0-preview`)
- [x] **UI-v2 P0** Recon music quality defects, probe `PKEY_AudioEngine_DeviceFormat` (`probe-wasapi`), audit Discord/OBS/Zoom/Teams/Meet menus, write `docs/UI_V2_PLAN.md`
- [x] **UI-v2 P1** Fix `Media -> A1` double playback, `SOXR_VHQ` steady prewarm, `pullSlaveBus` channel stride, PCM16/24/32 fallback, `-1.0 dBFS` limiter + `busClipMask`, `-10 dB` auto-ducking, balance control, and `tools/music-quality-check` (`scripts/test-music-quality.ps1`)
- [x] **UI-v2 P2/P3** Add Simple Mode ducking/balance/clip UI + 7-step live-checking `SetupWizard` + 6-item Troubleshooting panel + automated Playwright QA (`scripts/ui-v2-qa.mjs`)
- [x] **UI-v2 P4** Fix `banixctl doctor` BT HFP/privacy stall & Tauri `For Nerds` diagnostics/zip hang; re-verify `verify-all.ps1`, `test-music-quality.ps1`, `ui-v2-qa.mjs final`, and `p4-verify.ps1`
- [x] **UI-v2 P5** Bump version to `0.4.0-preview`, update `README.md`/`CHANGELOG.md`/`UI_V2_REPORT.md`, run full `release-dry-run.ps1` + installer smoke test, merge `ui-v2` -> `main`, tag & verify GitHub Release `v0.4.0-preview` (Gate G9)
- [x] **UI-Polish** 3-round visual polish pass: unified 24px/1.6px SVG icons, matte slate + single amber `#e3b23c` tokens, 6/10/16 radii hierarchy, 60 fps segmented peak-hold VU meters, calibrated dB tick faders, 14-view visual QA (`docs/EVIDENCE/ui-final-*.png`), updated `README.md`, and static `web/` Vercel download site
