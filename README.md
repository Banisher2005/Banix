# Banix

Low-latency Windows audio routing daemon (`banixd`), headless calibration harness (`banixctl`), and minimal dark console UI (`banix-ui`), built in C++20 and Tauri v2 (Rust + Svelte).

---

## Release Tiers

| Edition | Version | Virtual Audio Endpoints | Contents |
| :--- | :--- | :--- | :--- |
| **No-Driver Preview Edition** | `v0.1.0-preview` *(current)* | Uses per-app Windows Process Loopback, `IAudioPolicyConfigFactory` app routing, physical audio interfaces, and optional VB-Cable fallback (`DriverEndpoints`). | `banix-ui.exe` + `banixd.exe` + `banixctl.exe` + `soxr.dll` (`Banix-Setup-0.1.0-preview.exe` & portable `.zip`). |
| **Driver Edition** | `v0.2.0` *(upcoming)* | Adds native `banixdrv.sys` WaveRT virtual cables (`Banix System/Game/Chat/Media/Aux` + `Mic Feed -> Banix Mic`, HVCI-safe, WHQL attested). | Installer + attested kernel driver (`driver/`). |

---

## Key Capabilities

- **Drift-Compensated Resampling Engine:** Lock-free SPSC ring buffers (`banix::rt::SpscFrameRing`), MMCSS `"Pro Audio"` + FTZ/DAZ guards, PI clock-drift controller, and dynamic `libsoxr` resampling targeting zero xruns across mismatched clocks (e.g., `44.1 kHz` USB mic -> `48 kHz` output).
- **Voice Clarity & Mic DSP Chain:** Real-time `80 Hz HPF -> RNNoise (nnnoiseless 480-frame) -> Noise Gate -> Compressor -> True-Peak Limiter`, accessible via a single **Voice Clarity** toggle plus an **Advanced** DSP drawer.
- **Matrix Mixer & Mix-Minus (`B1`):** Crosspoint gains/mutes, per-bus `0–200 ms` delay alignment, DAG cycle rejection, and automatic mix-minus on chat/stream bus `B1`.
- **Per-App Capture & Routing:** OS-version-guarded Windows Process Loopback (`ActivateAudioInterfaceAsync` excluding `banixd`) and `IAudioPolicyConfigFactory` per-app endpoint assignment.
- **Default-Device Guard & Tray Daemon:** `banixd` persists in the Windows tray, opts out of EcoQoS, handles sleep/resume and device hot-plugs (`IMMNotificationClient`), and backs up/restores the default Windows audio device on exit or crash recovery (`--restore-default-device`).
- **Low-Overhead IPC & Console UI:** MessagePack framed named pipe (`\\.\pipe\banix-control`) + 60 Hz shared-memory meter ring (`Local\banix-meters`) rendered at 30 Hz in Svelte (`banix-ui`). Closing the UI window completely terminates WebView2/Tauri processes while leaving `banixd` running in the tray.

---

## Honest Scope & Verification Status (`v0.1.0-preview`)

### What Works Out of the Box
- **Engine, Matrix Mixer & DSP (`banixd`, `banixctl`):** Lock-free `SpscFrameRing`, MMCSS `"Pro Audio"` + FTZ/DAZ guards, PI clock-drift + dynamic `libsoxr` resampler, zero-allocation RT DSP (`80 Hz HPF -> RNNoise (nnnoiseless) -> Gate -> Compressor -> Limiter`), `N x M` Matrix Mixer with per-bus `0–250 ms` delay alignment and automatic `B1` Mix-Minus enforcement (`Chat` never leaks into `B1`).
- **Windows Integration:** Per-app Process Loopback excluding `banixd`, `IAudioPolicyConfigFactory` app routing (`Win10 1803+ / Win11`), read-only APO/Enhancements detection (`PKEY_AudioEndpoint_Disable_SysFx`), EcoQoS opt-out, crash-safe default-device backup/restore (`DefaultDeviceGuard`), current-user-ACL named pipe (`\\.\pipe\banix-control`), single-writer shared-memory meters (`Local\banix-meters`), JSON presets, and Inno Setup installer/uninstaller.
- **Console UI (`banix-ui`):** 30 Hz live meters, channel strips, routing matrix with locked Mix-Minus, Voice Clarity + Advanced DSP drawer, per-app assignment, push-to-play / `RegisterHotKey` support, and full WebView2 process exit on window close while `banixd` stays in the tray.

### What Needs VB-Cable (Optional on `v0.1.0-preview` Until `v0.2.0`)
- Because `v0.1.0-preview` ships without a kernel audio driver, exposing a **virtual microphone** (routing Banix's processed `B1` Mix-Minus stream into Discord, OBS, or Zoom) or virtual playback cables (`System/Game/Chat/Media/Aux`) requires **VB-Cable** (`DriverEndpoints` automatically detects `CABLE Input` / `CABLE Output`) until `banixdrv.sys` ships in **`v0.2.0`**.

### What Is Unverified / Pending Human Execution
- **Physical Hardware 30-Min Soak & Listening Test (`H-001`):** Build host lacks VB-Cable and has Windows desktop microphone privacy disabled (`E_ACCESSDENIED`); synthetic `clock-skew-sim` ±200 ppm + `glitch-detect` acceptance passes (`xruns = 0`), while real physical mic + USB hot-unplug listening requires user verification (`.\scripts\run-m1-hw-soak.ps1`).
- **Remote GitHub Actions CI (`H-002`):** Runs once pushed to `origin`.
- **Kernel Driver Build, VM Signing & WHQL Attestation (`H-003`–`H-006`, `v0.2.0`):** `banixdrv.sys` is source-complete in [`driver/`](driver/), but WDK `10.0.26100.0` and an EV code-signing certificate are absent on the build host; Driver Verifier, HVCI, and OBS/Discord virtual-cable verification await VM/WHQL execution (see [`docs/PITFALLS_STATUS.md`](docs/PITFALLS_STATUS.md) and [`docs/BLOCKERS.md`](docs/BLOCKERS.md)).

---

## Quick Start (`v0.1.0-preview`)

1. Download **`Banix-Setup-0.1.0-preview.exe`** (or the portable `.zip`) from Releases and run it (no Administrator prompt or reboot required).
2. Ensure **Settings -> Privacy & security -> Microphone -> Let desktop apps access your microphone** is enabled in Windows if capturing a physical mic.
3. Optional: if you want a virtual microphone output before `v0.2.0` ships `banixdrv.sys`, install VB-Cable (`DriverEndpoints` automatically detects `CABLE Input` / `CABLE Output`).

---

## Building from Source (Windows 10/11 x64)

### Prerequisites
- Visual Studio 2022 / 2026 Build Tools (Desktop C++ workload), Windows SDK `10.0.26100.0`, CMake, Ninja
- `vcpkg` (`VCPKG_ROOT` set cleanly; manifests install `nlohmann-json`, `libsoxr`, `gtest`)
- Rust toolchain (`cargo` for `third_party/rnnoise_ffi` and `ui/src-tauri`)
- Node.js 20+ (`npm`)
- Optional: Inno Setup 6 (`iscc`) for building the Windows installer

### Commands

```powershell
# 1. Milestone 1 unit + 60s ASan + synthetic clock-skew & glitch acceptance
.\scripts\verify-m1.ps1 -Preset release

# 2. Full engine, DSP, Matrix Mixer, IPC, PolicyConfig, Supervisor & DriverEndpoints tests
.\scripts\verify-m3.ps1 -Preset release

# 3. UI frontend & Tauri shell tests
npm --prefix ui install
npm --prefix ui test
cargo test --manifest-path ui\src-tauri\Cargo.toml

# 4. Build installer + portable zip + SHA256SUMS.txt + silent install/uninstall smoke test
.\scripts\release-dry-run.ps1
```

---

## Repository Layout

- [`engine/`](engine/) — Real-time audio engine libraries (`banix_rt`, `banix_dsp`, `banix_graph`, `banix_wasapi`, `banix_platform`, `banix_ipc`)
- [`daemon/`](daemon/) — Tray-resident background audio engine (`banixd.exe`)
- [`cli/`](cli/) — Headless prototype & device/soak CLI (`banixctl.exe`)
- [`ui/`](ui/) — Tauri v2 + Svelte console (`banix-ui.exe`)
- [`driver/`](driver/) — SysVAD WaveRT virtual audio cable driver source & INF (`v0.2.0`)
- [`ipc/`](ipc/) — Shared MessagePack protocol schema & `static_assert`ed SHM struct (`ipc/shm_layout.h`)
- [`tools/`](tools/) — `clock-skew-sim`, `glitch-detect`, and Windows API probe binaries
- [`installer/`](installer/) — Inno Setup 6 Windows installer script (`installer/banix.iss`)
- [`docs/`](docs/) — [`PROGRESS.md`](docs/PROGRESS.md), [`DECISIONS.md`](docs/DECISIONS.md), [`BLOCKERS.md`](docs/BLOCKERS.md), [`PERF.md`](docs/PERF.md), [`signing.md`](docs/signing.md)

---

## License

Banix source code is licensed under the [MIT License](LICENSE). Third-party dependencies (including dynamically linked LGPL `soxr.dll` and BSD-3 `nnnoiseless`) are detailed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
