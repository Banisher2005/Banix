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
- [ ] **B.1** `ipc/` contract: versioned MessagePack schema + `static_assert`'ed `Local\banix-meters` shared memory layout
- [ ] **B.2** Engine IPC & command queue: named pipe server (`\\.\pipe\banix-control`, current-user ACL), 60 Hz shm meter writer, lock-free command queue into RT graph, versioned JSON presets in `%APPDATA%\Banix`
- [ ] **B.3** Tray-resident `banixd` daemon + Windows Run-key autostart + protocol tests (round-trips, version mismatch, cycle rejection, decoder fuzzing)
- [ ] **B.4** Phase B Gate: `verify-m3` + headless IPC integration test (`banixd` pipe + shm meters) green

## Phase C: Milestone 4 UI (Tauri v2 + Svelte)
- [ ] **C.1** `ui/` Tauri v2 + Svelte scaffold (Rust pipe client + shm reader + 30 Hz meter events, full UI exit on window close while `banixd` stays alive)
- [ ] **C.2** Dark minimal UI views: channel strips + VU meters, routing matrix, output devices + delay sliders, Mic card (Voice Clarity + Advanced drawer), presets, app-assignment list, hotkeys (`RegisterHotKey`/Raw Input push-to-play), first-run mic privacy help
- [ ] **C.3** UI component tests (`vitest`) + WebView2/smoke verification + RAM measurement (`docs/PERF.md`)

## Phase D: Milestone 2 Virtual Driver (Source & Packaging, No Host Install)
- [ ] **D.1** `driver/` SysVAD-derived Banix cable driver source (`System/Game/Chat/Media/Aux` + `Mic Feed -> Banix Mic`, 48 kHz stereo, exclusive off, HVCI-safe), INF, x64/ARM64 packaging, `docs/signing.md`, `scripts/testsign-vm.ps1`, `scripts/attest-submit.ps1`
- [ ] **D.2** Engine `DriverEndpoints` module (reads Banix cables via loopback, feeds `Mic Feed`, graceful "no driver present" mode) + WDK status logged in `docs/BLOCKERS.md` if WDK unavailable

## Phase E: Release Engineering (`v0.1.0-preview`)
- [ ] **E.1** `installer/` Inno Setup / WiX installer & uninstaller (`banixd` + UI + autostart + default-device restore; Driver edition hook)
- [ ] **E.2** `.github/workflows/release.yml` (tags `v*.*.*`, Release x64 build, tests, UI + installer, `Banix-Setup-<ver>.exe`, `Banix-<ver>-portable.zip`, `SHA256SUMS.txt`, GitHub Release)
- [ ] **E.3** Docs & notices (`README.md`, `CHANGELOG.md`, `THIRD_PARTY_NOTICES.md`, `SECURITY.md`, `CONTRIBUTING.md`, `.github/ISSUE_TEMPLATE/*`)
- [ ] **E.4** Release tiers & `scripts/release-dry-run.ps1` + silent install/uninstall smoke test + local tag `v0.1.0-preview` + `RELEASE_STEPS.md`
