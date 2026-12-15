# Banix Architecture & Engineering Decisions

This log records conservative engineering decisions made when the specification left implementation details open.

## D-001: Repository License (`MIT` for Banix source; dynamic `soxr.dll` remains LGPL)
- **What:** Added `MIT` as the repository `LICENSE` for Banix-authored code while keeping `libsoxr` dynamically linked (`soxr.dll`) per ADR-9.
- **Why:** ADR-9 requires dynamic linking of LGPL `soxr` and a `LICENSE` file in the root layout, without specifying the project's own permissive license. MIT is standard, permissive, and compatible with dynamic LGPL linking.
- **How to reverse:** Replace `LICENSE` with Apache-2.0 or another license before public release.

## D-002: `vcpkg` location and manifest-mode dependency pinning
- **What:** Installed/used `vcpkg` under `%USERPROFILE%\vcpkg` (with `VCPKG_ROOT` override support in `CMakePresets.json`) and manifest mode (`vcpkg.json`) with `x64-windows` triplet (dynamic DLLs by default).
- **Why:** No system `vcpkg` was present on the machine. `%USERPROFILE%\vcpkg` is writable without elevated privileges, and `x64-windows` satisfies ADR-9's requirement to dynamically link `libsoxr`.
- **How to reverse:** Set `VCPKG_ROOT` to another `vcpkg` root directory; `CMakePresets.json` reads `$env{VCPKG_ROOT}` when set and falls back cleanly in helper scripts.

## D-003: Test framework (`GoogleTest` via vcpkg)
- **What:** Selected `gtest` (`GTest::gtest_main`) via `vcpkg.json` for C++20 unit and simulation tests under `CTest`.
- **Why:** Widely supported in `vcpkg` and `CMake` (`gtest_discover_tests`), zero custom test runner maintenance, and clean integration with MSVC + GitHub Actions CI.
- **How to reverse:** Swap `gtest` in `vcpkg.json` and `engine/tests/CMakeLists.txt` for Catch2 or doctest.

## D-004: Sanitizer strategy on Windows vs Linux CI
- **What:** Use MSVC AddressSanitizer (`/fsanitize=address`) + high-iteration multi-threaded stress tests on Windows, and run ThreadSanitizer (Clang `-fsanitize=thread`) in CI (`ubuntu-latest`) on the portable `rt`/`dsp`/`graph` unit tests.
- **Why:** MSVC on Windows does not support ThreadSanitizer (`-fsanitize=thread`). Splitting platform-independent RT/DSP/graph code cleanly from Win32/WASAPI allows real TSan verification in CI while keeping Windows ASan active locally.
- **How to reverse:** If `clang-cl` / LLVM TSan support becomes available on Windows, add a `windows-tsan` CMake preset.

## D-005: `IAudioClient3` fallback to `IAudioClient::Initialize`
- **What:** `InitLowLatencyShared` tries `IAudioClient3::InitializeSharedAudioStream` at `minP`, and falls back to `IAudioClient::Initialize` with `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` and `defaultPeriod` when unsupported (e.g., virtual audio drivers like VB-Cable or loopback endpoints).
- **Why:** `IAudioClient3` low-latency periods are driver-dependent and often unsupported on virtual cables or certain loopback configurations (marked `VERIFY:` in §9.4).
- **How to reverse:** Adjust `InitLowLatencyShared` once `tools/probe-wasapi` results across target devices are reviewed.

## D-006: `DriftController` PI Gain Tuning (`kp = 5.0e-3`, `ki = 2.5e-6`)
- **What:** Tuned `DriftController` gains from starting values (`2.0e-4`, `2.0e-7`) to `kp_ = 5.0e-3`, `ki_ = 2.5e-6`.
- **Why:** Closed-loop simulation (`test_drift_controller`) showed the starting gains had damping ratio `zeta ≈ 0.15` and ~207 s oscillation period, dipping ring fill from `960` down to `116` frames under `-200 ppm` skew. With `kp = 5.0e-3, ki = 2.5e-6`, `zeta ≈ 1.07` (critically damped), tracking `±200 ppm` with minimal overshoot and `< 5 ppm` per-callback slew.
- **How to reverse:** Adjust `kp_` / `ki_` in `engine/include/banix/rt/drift_controller.hpp`.

## D-007: Re-activate fresh `IAudioClient` on `IAudioClient3` fallback (`0x88890021` on loopback)
- **What:** In `InitLowLatencyShared`, if `IAudioClient3::InitializeSharedAudioStream` fails (or when `loopback == true`), activate a fresh `IAudioClient` (or skip `InitializeSharedAudioStream` for loopback) and call `IAudioClient::Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, mixFmt, nullptr)`.
- **Why:** `tools/probe-wasapi` empirically proved on Realtek(R) Audio that `IAudioClient3::InitializeSharedAudioStream` with `AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK` fails with `0x88890021` (`AUDCLNT_E_INVALID_DEVICE_PERIOD`), while `IAudioClient::Initialize` succeeds with `S_OK` (`bufFrames=1126`).
- **How to reverse:** Update `InitLowLatencyShared` in `engine/include/banix/wasapi/streams.hpp`.

## D-008: `nnnoiseless` (BSD-3-Clause) staticlib for cross-platform RNNoise
- **What:** Build `third_party/rnnoise_ffi` using `cargo` and `nnnoiseless = "0.5.2"` (`default-features = false`, BSD-3-Clause, derived from Xiph RNNoise with embedded weights) exposing a C ABI (`banix_rnnoise_create/destroy/process_frame`).
- **Why:** vcpkg's `rnnoise` port is marked `"supports": "!windows & !arm"` because it relies on autotools (`vcpkg-make`). Using `nnnoiseless` via `cargo` avoids non-package-manager network downloads, works identically on Windows MSVC and Linux CI, and executes 480-sample 48 kHz RNNoise denoising with zero RT-thread allocations.
- **How to reverse:** Replace `third_party/rnnoise_ffi` target linkage with upstream C `rnnoise` if/when built with CMake on Windows.

## D-009: `nlohmann-json` for MessagePack IPC and JSON presets
- **What:** Use `nlohmann-json` (`vcpkg.json`) in C++ for both MessagePack binary IPC encoding/decoding (`json::to_msgpack`/`from_msgpack`) and versioned JSON presets (`%APPDATA%\Banix`), paired with `rmp-serde` + `serde_json` in the Rust Tauri shell.
- **Why:** Single small header-only vcpkg dependency that covers both MessagePack and JSON without Boost macro overhead while preserving standard MessagePack wire interoperability.
- **How to reverse:** Swap `nlohmann::json` serialization in `engine/src/ipc/` for `msgpack-cxx` or FlatBuffers while keeping `ipc/schema/` unchanged.

## D-010: Process Loopback verified on Windows 11 Build `26340`
- **What:** `tools/probe-process-loopback` verified `ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK)` with `AUDCLNT_ACTIVATION_TYPE_PROCESS_LOOPBACK` and `PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE` on OS build `10.0.26340` (`hr=0x00000000`, `bufFrames=480`, `Start()` `S_OK`).
- **Why:** Confirms explicit 48 kHz stereo `WAVEFORMATEXTENSIBLE` float32 format works without `GetMixFormat` and `RtlGetVersion` gates unsupported builds (`< 19041`) with graceful fallback.
- **How to reverse:** Update build floor in `isProcessLoopbackOsSupported()` inside `engine/src/wasapi/process_loopback.cpp`.

## D-011: `IAudioPolicyConfigFactory` version-guarded wrapper (`{AB3D4648-...}` verified on Build `26340`)
- **What:** Wrapped `Windows.Media.Internal.AudioPolicyConfig` in `engine/src/platform/policy_config.cpp`, probing V2 `{AB3D4648-E242-459F-B02F-541C70306324}` (Win10 21H2+ / Win11) and V1 `{2A59116D-6C4F-45E0-A74F-707E3FEF9258}` (Win10 1803–20H2) with runtime OS guard (`>= 17134`) and `"feature unavailable"` fallback.
- **Why:** `tools/probe-policy-config` empirically confirmed on build `26340` that `V2` is implemented (while `V1` returns `E_NOINTERFACE` `0x80004002`), and `IInspectable::GetIids()` lists `{AB3D4648-E242-459F-B02F-541C70306324}` as the active factory interface.
- **How to reverse:** Add new Windows build IIDs/vtable adapters inside `engine/src/platform/policy_config.cpp` without changing `PolicyConfig` public API.

## D-012: Virtual Audio Driver baseline (SysVAD WaveRT over ACX/UMDF) & Dual-Tier Engine Fallback
- **What:** `driver/` targets a SysVAD-derived WaveRT kernel miniport driver (`System/Game/Chat/Media/Aux` render + `Mic Feed -> Banix Mic` internal cyclic loopback, fixed `48 kHz` stereo float32, `DisableExclusiveMode=1`, `/INTEGRITYCHECK` + Spectre + CFG for HVCI) rather than ACX/UMDF, paired with `DriverEndpoints` (`BanixDriver` / `CompatibleCable` / `NoDriver`) in `engine/`.
- **Why:** Microsoft SysVAD provides the proven WHQL/HVCI-ready multi-endpoint virtual cable WaveRT pattern with x64 + ARM64 INF support while `DriverEndpoints` lets `v0.1.0-preview` ("No-Driver Edition") ship and pass all checks without requiring WDK or EV signing on first release.
- **How to reverse:** Swap `driver/src/` to ACX when targeting Windows 11 24H2+-only ACX audio class extensions; `DriverEndpoints` matches by endpoint friendly name + flow so user-mode engine code stays decoupled.

## D-013: Release Tiers & Per-User Inno Setup Installer (`v0.1.0-preview`)
- **What:** Ship `v0.1.0-preview` as the No-Driver Preview Edition using Inno Setup 6 (`installer/banix.iss`) with `PrivilegesRequired=lowest` (per-user `%LOCALAPPDATA%\Programs\Banix`), optional Run-key autostart (`banixd.exe --install-autostart`), and `--restore-default-device` on uninstall, deferring `banixdrv.sys` (`-DIncludeDriver`) to `v0.2.0`.
- **Why:** Allows users to install and test `banix-ui`, `banixd`, `banixctl`, Voice Clarity DSP, Process Loopback, and VB-Cable compatibility immediately with zero UAC elevation, no test-signing, and no reboot, while keeping `-DIncludeDriver` ready once `v0.2.0` passes VM + WHQL attestation.
- **How to reverse:** Build installer with `ISCC.exe -DIncludeDriver` once `banixdrv.sys` and `banixdrv.cat` are staged in `driver\`, and bump tag to `v0.2.0`.

## D-014: Audit — SHM Single-Writer Enforcement & `banixd` Second-Instance Refusal
- **What:** Updated `ShmMetersWriter::open()` (`engine/src/ipc/shm_meters.cpp`) to apply owner-only SDDL (`D:(A;;GA;;;OW)`) and fail cleanly if `GetLastError() == ERROR_ALREADY_EXISTS`, and updated `banixd` (`daemon/src/main.cpp`) to exit with status `3` if `shmWriter.open()` fails.
- **Why:** Previously `CreateFileMappingW` opened an existing mapping and `std::memset`'d live SHM while a second `banixd` process could also bind duplicate named-pipe instances.
- **How to reverse:** Switch to an explicit named mutex if multi-session side-by-side daemons are ever supported.

## D-015: Audit — Pipe Server Client-Thread Reaping & Type-Safe Preset / Crash-Backup Loading
- **What:** Reap finished client threads in `PipeServer::runLoop()`, reject Windows reserved device names / leading-trailing spaces in `PresetStore::isValidPresetName()`, replace raw `nlohmann::json::value(...)` calls in `PresetStore::load()` and `DefaultDeviceGuard::recoverFromCrashBackup()` with type-checked finite getters, and wire `mic_privacy_denied` into `ui/src/App.svelte`.
- **Why:** Prevents unbounded thread growth after client crashes, prevents uncaught `nlohmann::json::type_error` / NaN crashes on corrupted preset or backup JSON files, and activates the previously unreachable P5 privacy banner in `App.svelte`.
- **How to reverse:** Revert strict JSON validation if schema adds relaxed migration rules in v2 presets.

## D-016: Audit — Read-Only APO/Enhancements Detection (Pitfall P6)
- **What:** Added read-only `PKEY_AudioEndpoint_Disable_SysFx` inspection (`STGM_READ`) in `engine/src/wasapi/device_enum.cpp`, exposing `enhancementsKnown`/`enhancementsDisabled`/`enhancementsActive()` on `EndpointInfo`, CLI `[APO/Enhancements ON]` notices in `banixctl list`, and `"enhancements_enabled"` in `banixd` `ListDevices`.
- **Why:** Satisfies P6 detection & user visibility without ever modifying Windows endpoint properties.
- **How to reverse:** Remove SysFx property query in `appendFlowEndpoints()` if unnecessary.

## D-017: Audit — RT Allocation Audit, Win32 ACL Test & Pitfalls Gate
- **What:** Added `test_rt_alloc.cpp` (`banix_rt_alloc_test` global `operator new`/`delete` trap proving 0 allocations across 500 blocks of `MatrixMixer::processBlock` + `MicChain::process`), `test_pitfalls_audit.cpp` (P3/P5/P6/P9/P10), `AuthzAccessCheck` pipe ACL test, and removed host-specific paths from tracked scripts/docs (`$env:USERPROFILE\vcpkg` fallback).
- **Why:** Audits and enforces RT invariants, security boundaries, and release reproducibility without relying on mock assumptions.
- **How to reverse:** Adjust test targets in `engine/tests/CMakeLists.txt`.

## D-018: Audit — Locked Cargo Builds & Pinned Release Toolchain
- **What:** Added `--locked` to `cargo build` / `cargo test` in `third_party/rnnoise_ffi/CMakeLists.txt`, `.github/workflows/{ci,release}.yml`, and `scripts/release-dry-run.ps1`, and pinned Inno Setup `6.7.3` in `.github/workflows/release.yml`.
- **Why:** Ensures lockfile enforcement (`Cargo.lock`, `package-lock.json`, `vcpkg` baseline `ed403b33...`) so release builds are bit-deterministic with respect to dependency versions.
- **How to reverse:** Update pinned Inno Setup version or Cargo lockfiles intentionally in dedicated dependency-bump commits.

## D-019: P1 — Live `AudioEngine` Architecture & Real WASAPI Stream Clocking
- **What:** Added `banix::runtime::AudioEngine` (`engine/include/banix/runtime/audio_engine.hpp`, `engine/src/runtime/audio_engine.cpp`) and `enumerateAudioSessions()` (`engine/src/wasapi/session_enum.cpp`) backing `banixd.exe`, driving real capture, render loopback, process loopback (`IncludeTree` excluding `banixd`), `A1` master render clock, drift+`soxr` resampled `A2`/`B1`/`B2` slave render buses, and fallback 10 ms mixer clock when no A1 device is bound.
- **Why:** Prior `banixd` without `--synthetic` ran a timer loop with zero WASAPI streams and returned an empty session array; `AudioEngine` makes every UI/CLI bus, fader, mute, delay, and per-app route operate on live hardware endpoints.
- **How to reverse:** Pass `--synthetic` to `banixd.exe` for driverless synthetic testing.

## D-020: P1 — VB-Cable Period-Lock Mitigation & Single-Pin Constraint
- **What:** Updated `InitLowLatencyShared()` (`engine/include/banix/wasapi/streams.hpp`) so shared endpoints reporting `minPeriod < sampleRate / 200` (`< 5 ms`, such as VB-Cable's `128`-frame minimum) initialize at `defaultPeriod` (`480` frames / 10 ms) rather than locking hardware to `minPeriod`, avoiding `0x8889000a` (`AUDCLNT_E_DEVICE_IN_USE`) for concurrent loopback/shared clients.
- **Why:** Empirically probed on host VB-Cable (`CABLE Input`): locking at `128` frames blocked subsequent loopback capture readers; also `CABLE In 16ch` and `CABLE Input` share the single VB-Cable WaveRT kernel pin and cannot open simultaneously.
- **How to reverse:** Adjust the `sampleRate / 200` threshold in `InitLowLatencyShared()`.

## D-021: P1 — Windows 11 Build 26100 Process Loopback vs. `IAudioPolicyConfigFactory`
- **What:** Verified live on host (`docs/EVIDENCE/p1-e2e-report.txt`) that Windows Process Loopback (`IncludeTree` by PID) captures app audio cleanly (`0` glitches, `0` steady-state xruns, `-33.02 dBFS` RMS, `-12.00 dB` fader tracking) even when Windows endpoint volume is `0%`, while `IAudioPolicyConfigFactory` / `IPolicyConfig` returned `0x80070057` (`E_INVALIDARG`) for dynamic per-app reassignment on Build 26100.
- **Why:** Keeps `ProcessLoopback` (`mode="process_loopback"`) as the primary reliable per-app capture/routing mechanism while retaining `PolicyConfig` strictly behind its guarded wrapper.
- **How to reverse:** Update `engine/src/platform/policy_config.cpp` if Windows adds a documented public per-app routing API.

## D-022: P2 — UI Sibling `banixd` Auto-Launch, Honest Offline State & Active-Bus Master Clock Promotion
- **What:** Added `ensure_banixd_running_impl()` + `start_engine` + `ERROR_PIPE_BUSY` backoff in `ui/src-tauri/src/{lib,pipe_client}.rs`, removed fabricated offline channel strips/presets and the silent `offline_preview` bypass in `ui/src/App.svelte`, added `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` fallback timing plus dynamic active-bus WASAPI master clock promotion (`directMaster`) in `AudioEngine` (`engine/src/runtime/audio_engine.cpp`), and verified the live WebView2 <-> `banixd` <-> VB-Cable contract via `scripts/e2e-ui-daemon.ps1`.
- **Why:** In `v0.1.0-preview`, `banix-ui` left users stranded in an unresponsive "offline preview" when `banixd` wasn't already started, AND detaching `A1` caused `B1`-only configurations to rely on coarse 15.6 ms OS sleep timers causing periodic buffer glitches (`glitches=73` -> `glitches=0` once promoted to hardware WASAPI event timing).
- **How to reverse:** Require explicit manual daemon launch or bind `A1` exclusively as clock master.

## D-023: P3 — Studio Design System, First-Run Wizard, Enhanced Tray & 4-Round Visual QA
- **What:** Added `ui/src/styles/tokens.css` (dark + optional light theme), 60 fps peak-hold `VuMeter`, calibrated studio channel strips with Send-To (`A1`/`A2`/`B1`) chips, Solo, and drag-and-drop app drops alongside accessible dropdowns, `SetupWizard` 3-step onboarding, `Diagnostics` modal (`banixctl doctor --json` + `Copy diagnostics` + `Open Logs Folder`), window geometry persistence in `%LOCALAPPDATA%\Banix\window-state.json`, and Win32 tray menu (`Mute All`, `Mute Mic`, `Switch Preset`, `Open Logs`, single-click focus/launch).
- **Why:** Verified across 4 Playwright/WebView2 visual QA rounds (`1280x800`, `1024x680`, `150% DPI`, Wizard, Light+Advanced, Diagnostics, Offline), catching and fixing Mic Test bar horizontal flex overflow, compact strip clipping at 1024px, blank empty-preset select box, fader scale calibration, and modal loading state (`docs/EVIDENCE/ui-final-*.png`).
- **How to reverse:** Revert `ui/src/` theme tokens or adjust layout grid breakpoints in `App.svelte`.

## D-024: P4 — Installer Runtime Checks, `custom-protocol` Release Packaging, Crash Watchdog & PII-Redacted Problem Report
- **What:** Updated `.github/workflows/release.yml` and `scripts/release-dry-run.ps1` to package `banix-ui.exe` via `npm --prefix ui run tauri build -- --no-bundle -- --locked` (`custom-protocol`), hardened `installer/banix.iss` with WebView2 + VC++ x64 redistributable detection and `[UninstallDelete]` cleanup, added `banixd.exe --watchdog` crash respawn + `DefaultDeviceGuard` recovery, added non-blocking `spawn_blocking` `get_diagnostics` + `export_problem_report` stored ZIP exporter with `%USERNAME%`/`%USERPROFILE%` redaction, and explicit read-only GitHub Releases update check.
- **Why:** Plain `cargo build --release` omitted Tauri's `custom-protocol` feature (which would have shipped a `localhost:1420` connection error inside release installers), and synchronous `Command::output()` on Tauri's main UI thread stalled concurrent `banixctl doctor` diagnostics runs.
- **How to reverse:** Remove `--watchdog` flag or replace stored ZIP helper with `zip` crate if compression is desired later.

## D-025: UI v2 P1 — Bluetooth Detection, SHM v2 Spectrum/Sync, Loop Guard & Back-to-Normal
- **What:** (1) Bluetooth endpoints detected via `PKEY_Device_EnumeratorName` (`"bth"` enumerator prefix) with friendly-name keyword fallback (`buds`, `airpods`, `bluetooth`, `hands-free`, `bth`), plus `40 ms` jitter ring target and rate-scaled Bluetooth HFP (`16 kHz`) buffering; (2) `BanixShmMeters` bumped to `v2` (`448` B) carrying `stateGen`, pre-gate/pre-mute `micRawLevel`, and 32 zero-allocation Goertzel `micBands`; (3) `DefaultDeviceGuard` snapshots/restores both `eRender` and `eCapture` endpoints at startup into `default_device_backup.json` and backs `BackToNormal` / `TurnBanixOn` / clean-exit default restoration; (4) VB-Cable `CABLE Output -> CABLE Input` feedback loop guard rejects `loop_detected`, and `glitch-detect --loop-check` validates autocorrelation (20–500 ms) and repeated blocks; (5) Tauri `dragDropEnabled: false` restores HTML5 app strip drag-and-drop and UI adds optimistic pressed/pending/error-revert control feedback.
- **Why:** Fixes every root cause reported by the owner (dead Mic Test under mute/gate/unclassified errors, invisible button state, Tauri intercepting HTML5 DnD, VB-Cable/Bluetooth feedback & HFP echo, missing one-click Back to Normal).
- **How to reverse:** Revert `BANIX_SHM_VERSION` or adjust thresholds in `audio_engine.cpp` / `glitch-detect`.

## D-026: UI v2 P2/P3 — Simple Mode First-Launch Without Blocking Wizard & Glass Blur Budget
- **What:** Scoped `SetupWizard` auto-open cleanly to `viewMode === 'nerds'` on first launch while leaving `Setup guide` one click away in the top bar for `Simple` mode; kept interactive `ogl` topographic backdrop at ~20 fps (`DPR <= 1.5`) + idle-skipping `Orb` shader + frosted-glass cards strictly `<= 6` blurred containers (`5` in Simple, `6` in For Nerds); updated `banix.iss` & visual tokens (`#07080c`, `rgba(16, 18, 22, 0.56)`).
- **Why:** In Simple Mode (`Your voice`, `Play music in my mic`, `Hear myself`, `Last step`), users already get live mic checks, device selection, and VB-Cable guidance immediately on launch without a modal dialog hiding the hero card; keeping blur <= 6 surfaces + 20 fps shader keeps idle UI CPU < 3% of 1 core (`~2.22%` measured via CDP over 5s).
- **How to reverse:** Remove `viewMode === 'nerds'` guard on `wizardOpen` in `ui/src/App.svelte`, or restore 30 fps cap in `TopographicBg.svelte`.

## D-027: UI v2 P1 — Music-into-Mic Clean Path, DeviceFormat Probe, Auto-Ducking & -1 dBFS Limiter
- **What:** (1) Verified via `probe-wasapi` on host that `PKEY_AudioEngine_DeviceFormat` reliably reads Windows Sound default format (`48000 Hz, 2 ch, 24-bit` on VB-Cable `CABLE Input` / `CABLE Output`) whereas `{B3F8FA53-0004-438E-9003-51A46E139BFC},3` (`AllowExclusive`) returns `VT_EMPTY` by default; (2) Disabled `Media (4) -> A1 (0)` in default `RoutingPolicy` so Windows Process Loopback music apps do not echo twice into headphones; (3) Upgraded `SoxrResampler` to `SOXR_VHQ` (`maxIoRatio` `>= 1.01`), fixed `pullSlaveBus` channel stride mismatch for non-2ch devices (`1ch` BT HFP / `16ch` cables), and added RT-safe PCM16/24/32 <-> float32 support in `streams.hpp`; (4) Set bus `PeakLimiter` ceiling to `-1.0 dBFS` with `busClipMask` SHM telemetry, enabled `-10 dB` RT auto-ducking (`autoDuckEnabled = true`) + balanced headroom `musicBalance = 0.5`, and enforced default-device restore on clean daemon shutdown.
- **Why:** Fixes "loopy" double-playback of Spotify/music apps into headphones and guarantees lossless/hi-fi stereo music routing into VB-Cable with automatic voice clarity ducking and zero clipping.
- **How to reverse:** Adjust `RoutingPolicy` defaults, `SOXR_VHQ`, or `-1.0f` limiter ceiling in `matrix_mixer.cpp` / `resampler.cpp`.

## D-028: UI v2 P2 — First-Launch Auto-Open 7-Step Setup Guide Across Simple & For Nerds Modes
- **What:** Re-enabled automatic first-launch opening of the full-screen 7-step `SetupWizard` across both `Simple` and `For Nerds` modes (while persisting `banix.wizardDone` on skip/finish and `banix.wizardStep` for resume); updated Step 6 Discord/OBS/Zoom/Teams/Google Meet wording per current 2025/2026 UI menus with version hedging.
- **Why:** Ensures non-technical first-time users immediately verify VB-Cable, 2ch 24-bit 48 kHz format, mic permissions, headphones, and stereo music routing before touching controls (per Section 3b).
- **How to reverse:** Gate `wizardOpen` behind `Setup guide` button click in `ui/src/App.svelte`.

## D-029: P4 — Bounded `banixctl doctor` Mic Probe & Synchronous Tauri Diagnostics Handlers
- **What:** (1) Scoped `banixctl doctor` `InitLowLatencyShared` capture probe to the default-console microphone (skipping non-default Bluetooth HFP endpoints) and wrapped it in a bounded `300 ms` worker wait (`cli/src/main.cpp`); (2) Switched `get_diagnostics` and `export_problem_report` in `ui/src-tauri/src/lib.rs` from `async fn` + `spawn_blocking` to direct synchronous `#[tauri::command] fn` handlers alongside `ipc_command`, and updated `scripts/p4-verify.ps1` to validate `BackToNormal`/`TurnBanixOn` + Simple/For Nerds installed UI flow.
- **Why:** Opening `IAudioClient` on non-default BT HFP or from non-repo install dirs (`%TEMP%`, `%LOCALAPPDATA%\Programs`) stalled Windows mic-privacy/driver init indefinitely, and Tauri `async fn` `spawn_blocking` dropped WebView2 IPC callbacks after switching to `For Nerds` (`CB_RUNS: []` while Rust already logged completion); direct `fn` handlers resolved cleanly in `< 0.5 s` and produced valid 16 KB `Banix-Problem-Report-*.zip` bundles.
- **How to reverse:** Revert `shouldProbeMic`/timeout in `cli/src/main.cpp` or restore `async fn` in `ui/src-tauri/src/lib.rs`.

## D-030: v0.5.0 — Multi-Output Engine Expansion (`kMaxSources = 12`, `kMaxBuses = 16`), SHM v3 (`640` B), 500 ms Delay Lines & RT Quiescing
- **What:** Expanded `MatrixMixer` and `AudioEngine` to `kMaxSources = 12` and `kMaxBuses = 16` (`A1`, `A2`, `B1`, `B2`, plus dynamic physical buses `A3–A14` for up to 14 simultaneous physical outputs with bus mirroring and linked physical Master Volume); increased per-bus `DelayLine` capacity to `500 ms` (`engine/include/banix/dsp/delay_line.hpp`); bumped `BanixShmMeters` (`ipc/shm_layout.h` & `ui/src-tauri/src/shm.rs`) to `BANIX_SHM_VERSION = 3` (`static_assert(sizeof == 640)` including 12 source meters, 16 bus meters, and `autoDuckGain`); and pre-allocated all 16 bus output SPSC rings once in `AudioEngine::start()` gated by atomic `outRingEnabled` (`setBusOutRingEnabled`) so dynamic bus attach/detach quiesces the RT producer before resetting or pre-filling rings.
- **Why:** Users needed WaveSync/Double-Headphones-style multi-device playback across arbitrary wired + Bluetooth speakers/earbuds with full `0–500 ms` Bluetooth A2DP latency alignment while preserving strict zero-allocation, data-race-free real-time audio callbacks when outputs are added or removed live.
- **How to reverse:** Reduce `kMaxSources`/`kMaxBuses` and `DelayLine` max ms in `matrix_mixer.hpp`/`delay_line.hpp` and bump `BANIX_SHM_VERSION` cleanly in `ipc/shm_layout.h` and `shm.rs`.

## D-031: v0.5.0 — Multi-App-to-Mic Slot Allocation (`SendAppToMic` / `StopAllAppToMic`) & P7-Safe Win32 `RegisterHotKey` Global Hotkeys
- **What:** Added one-click `SendAppToMic`, `UnassignApp`, and `StopAllAppToMic` IPC commands (`engine/src/ipc/protocol.cpp`) that automatically allocate available app capture slots (supporting multiple simultaneous apps routed into `B1` with per-app send gain and automatic virtual-cable readiness via `ensureVirtualMicReady()`), paired with dead-PID auto-pruning (`pruneDeadAppPids`) and multi-session deduplication (`session_enum.cpp`); implemented global hotkeys in `ui/src-tauri/src/hotkeys.rs` strictly via Win32 `RegisterHotKey` / `UnregisterHotKey` (`MOD_NOREPEAT`) on a dedicated `GetMessageW` thread rather than low-level keyboard hooks.
- **Why:** Eliminates manual channel-slot juggling when broadcasting Spotify, YouTube, and Soundpad into Discord/Valorant/OBS simultaneously, cleans up exited app captures automatically, and upholds Pitfall P7 anti-cheat safety by avoiding `SetWindowsHookEx(WH_KEYBOARD_LL)` or process injection.
- **How to reverse:** Replace slot auto-allocation with explicit channel-index `AssignApp` calls only, or swap hotkey backend behind `hotkeys.rs` while keeping the Tauri command contract unchanged.

## D-032: v0.5.0 — 21st.dev-Inspired 3-Tab Studio UI Architecture (`Outputs`, `Mic & Apps`, `For Nerds`)
- **What:** Replaced `SimpleHome.svelte`, `VoiceVisualizer.svelte`, and WebGL `Orb.svelte` with a 3-tab Dark & Light desktop layout in `ui/src/App.svelte`: `OutputsHub.svelte` (multi-device simultaneous playback, linked Master Volume, `0 / 120 / 200 / 300 ms` Bluetooth sync delay presets), `MicAppsHub.svelte` (24-bar real-time `VoiceMeterBar`, one-click app-to-mic cards with per-app gain, `-8 / -10 / -14 dB` auto-ducking presets, `Kill All to Mic` panic button, and hotkey bindings), and upgraded `For Nerds` console (`ChannelStrip`, `Matrix`, `OutputBuses`, `AppRouting`, `MicChain`, `HotkeysPanel`), built on reusable `ui/src/components/ui/` primitives (`SpotlightCard`, `SegmentedTabs`, `Switch`, `Slider`, `LevelMeter`, `VoiceMeterBar`).
- **Why:** Separates the two primary everyday workflows (multi-device audio sharing and app-to-mic broadcasting) cleanly from full studio routing while dropping WebGL canvas overhead in favor of a lightweight, crisp, high-contrast studio meter and tactile controls across both dark and light themes (`docs/EVIDENCE/v05-*.png`).
- **How to reverse:** Restore `SimpleHome.svelte`/`VoiceVisualizer.svelte` from git history or adjust top-level tab routing in `ui/src/App.svelte`.
