# Banix

**Per-app Windows audio router, music-into-mic mixer, and real-time voice clarity console (`v0.4.0-preview` — No-Driver Edition).**

Talk clearly over music in Discord, OBS, Zoom, Teams, or Google Meet — without echo, pitch wobble, or driver risk. Opens in calm **Simple Mode** by default, walks through a 7-step live-checking Setup Guide in under 2 minutes, and offers full `For Nerds` studio mixing when you want it.

![Banix Simple Mode](docs/EVIDENCE/ui-final-simple-1280x800.png)

---

## 2-Minute Quick Start (`v0.4.0-preview`)

1. **Download & Install**
   Grab **`Banix-Setup-0.4.0-preview.exe`** (or **`Banix-0.4.0-preview-portable.zip`**) from the [Releases](https://github.com/Banisher2005/Banix/releases) page and run it. No Administrator prompt or reboot required.
   > **Windows SmartScreen Note:** Because this preview build is currently unsigned, Windows may show *"Windows protected your PC"*. Click **More info** -> **Run anyway**.

2. **Complete the 7-Step Live Setup Guide**
   Banix automatically launches `banixd.exe` and opens the first-run **Banix Setup Guide**:
   - **Step 1 & 2 (Virtual Cable & Clean Format):** Verifies [VB-Cable](https://vb-audio.com/Cable/) (`CABLE Input` + `CABLE Output`) and checks Windows Sound format (`2 channels, 24-bit, 48000 Hz`, audio enhancements off) so shared music never sounds thin or crunchy.
   - **Step 3 & 4 (Microphone & Headphones):** Displays a live voice visualizer turning green only on real mic signal, plus a stereo left/right headphone test tone (with Bluetooth `~0.2 s` sidetone echo warning).
   - **Step 5 & 6 (Music Stereo Test & Chat App Setup):** Sends a built-in stereo clip through the virtual cable to verify zero clipping/crosstalk, then shows exact Discord, OBS Studio, Zoom, Microsoft Teams, and Google Meet settings with a one-click **Copy mic name** button.
   - Includes a 6-item **Troubleshooting** drawer with one-click fixes.

   ![Banix 7-Step Setup Guide](docs/EVIDENCE/ui-final-wizard.png)

3. **Everyday Use in Simple Mode (or `For Nerds`)**
   - **Your voice:** Live glowing **Orb** (or switch between `Orb / Bars / Radial / Grid / Line / Dots`), one-click **Voice Clarity** (`80 Hz HPF -> RNNoise -> Gate -> Compressor -> Limiter`, bypassed on music), and **Mute my voice**.
   - **Play music in my mic:** Pick any running app (e.g. Spotify), dial **Music loudness in mic**, adjust **Music vs my voice** (`More mic / Balanced / More music`), and keep **Lower music when I talk (`-10 dB`)** active for smooth auto-ducking. Music is routed strictly into the virtual mic without double-playing back over your headphones.
   - **Last step & Instant Safety:** Click **Copy name** (`CABLE Output (VB-Audio Virtual Cable)`) for Discord/OBS, or hit **Back to normal** in the top bar anytime to restore normal Windows playback & recording devices immediately. Switch to **For Nerds** anytime for the full 6-strip mixer, routing matrix, delay sync, app drag-and-drop, and diagnostics.

   ![Banix For Nerds Console](docs/EVIDENCE/ui-final-1280x800.png)

   ![Banix Light Theme](docs/EVIDENCE/ui-final-light-advanced.png)

---

## Why VB-Cable? (No-Driver vs Kernel Driver Edition)

Windows does not include a built-in user-space virtual microphone endpoint, and shipping an unsigned kernel audio driver triggers Windows Driver Signature Enforcement.

- **`v0.4.0-preview` (No-Driver Edition — Current):** Installs safely in user space with **zero kernel drivers** (`no reboot, no anti-cheat hooks`). Pair it with the free **[VB-Audio Virtual Cable (VB-Cable)](https://vb-audio.com/Cable/)** when you want a virtual microphone output (`B1` -> `CABLE Input` -> Discord/OBS `CABLE Output`). Multi-output speaker/headphone monitoring and per-app Process Loopback work even without VB-Cable.
- **Upcoming Kernel Driver Edition:** Source and INF for native WaveRT virtual cables (`Banix System / Game / Chat / Media / Aux` + `Banix Mic`) live in [`driver/`](driver/) and await EV code signing + Microsoft WHQL attestation (`docs/BLOCKERS.md`).

---

## Key Features & Measured Performance

- **Ultra-Low Overhead Engine (`banixd.exe`):** Lock-free SPSC ring buffers, MMCSS `"Pro Audio"` real-time priority, FTZ/DAZ denormal protection, EcoQoS opt-out, PI clock-drift compensation + dynamic `libsoxr` resampling across mismatched hardware clocks (`44.1 kHz` <-> `48 kHz`), and automatic fallback master-clock promotion.
- **Crash-Safe Recovery:** `--watchdog` monitors `banixd`, restores Windows's previous default audio device from crash backup if killed abnormally, and restarts the engine cleanly.
- **Measured 30-Minute Stability & Footprint ([`docs/PERF.md`](docs/PERF.md)):**
  - **Idle Memory:** `14.11 MB` Working Set (`4.62 MB` Private)
  - **30-Min Active Multi-Stream Soak (`1800 s`, `48 kHz`):** `168,773` WASAPI callbacks (`86,411,776` frames), **`0` steady-state xruns**, `17.41 MB` avg Working Set (zero leaks), `0.431%` avg CPU across 12 cores (`docs/EVIDENCE/p5-soak-report.txt`)
  - **UI Close Hygiene:** Closing the window exits `banix-ui.exe` and WebView2 completely while `banixd.exe` stays running in the Windows system tray.

---

## Troubleshooting & FAQ

- **My microphone says `Access Denied` (`0x80070005`):**
  Open Windows **Settings -> Privacy & security -> Microphone** (`ms-settings:privacy-microphone`) and turn ON **Let desktop apps access your microphone**.
- **An app stays on the old output device (`PolicyConfig unavailable`):**
  Some Windows 11 builds restrict undocumented `IAudioPolicyConfigFactory`. Banix automatically falls back to **Windows Process Loopback (`ActivateAudioInterfaceAsync`)**, capturing audio directly from that app's process tree (mute the app on your direct default speaker or set Speaker as your monitor output inside Banix).
- **Audio seems stuck or default device changed after a forced kill:**
  Right-click the **Banix** tray icon and click **Restore Default Audio Device**, or run:
  ```powershell
  banixd.exe --restore-default-device
  ```
- **Where are logs & how do I report a bug?**
  Open **Diagnostics** in the top bar (or run `banixctl doctor`) and click **"Report a problem (.zip)"** to export redacted logs (`%LOCALAPPDATA%\Banix\logs`) + system diagnostics without personal username paths.
- **Does Banix work with kernel anti-cheat games?**
  Banix uses documented user-mode WASAPI & Process Loopback APIs only — no DLL injection, API hooking, or unsigned kernel drivers in `v0.4.0-preview`.

---

## Clean Uninstall

1. Open Windows **Settings -> Apps -> Installed apps -> Banix -> Uninstall** (or run the uninstaller from Banix's Start Menu folder).
2. The uninstaller stops `banixd.exe` / `banix-ui.exe`, automatically invokes `banixd.exe --restore-default-device`, removes the autostart registry entry (if enabled), and cleans `%LOCALAPPDATA%\Banix\{logs,reports,window-state.json,default_device_backup.json}`.

---

## Building from Source (Windows 10/11 x64)

### Prerequisites
- Visual Studio 2022 / 2026 Build Tools (Desktop C++ workload), Windows SDK `10.0.26100.0`, CMake, Ninja
- `vcpkg` (`VCPKG_ROOT` set; manifests install `nlohmann-json`, `libsoxr`, `gtest`)
- Rust toolchain (`cargo` for `third_party/rnnoise_ffi` and `ui/src-tauri`) & Node.js 22 (`npm`)
- Optional: Inno Setup 6 (`iscc`) for building `Banix-Setup-<version>.exe`

### Verification & Release Packaging Commands

```powershell
# 1. C++ engine, DSP, Matrix Mixer, 60s M1 clock-skew soak, IPC & Pitfall tests (Release)
.\scripts\verify-m3.ps1 -Preset release

# 2. Full verification (C++ tests + Vitest + Cargo tests + doctor + host-safe real-device E2E)
powershell -File .\scripts\verify-all.ps1 -Preset release

# 3. Objective music-path quality suite (THD+N, SNR, frequency flatness, L/R crosstalk)
powershell -File .\scripts\test-music-quality.ps1 -Preset release

# 4. Build Banix-Setup-0.4.0-preview.exe + portable zip + SHA256SUMS.txt + silent install smoke test
powershell -File .\scripts\release-dry-run.ps1 -Version 0.4.0-preview
```

---

## Repository Layout

- [`engine/`](engine/) — Real-time audio engine libraries (`banix_rt`, `banix_dsp`, `banix_graph`, `banix_wasapi`, `banix_platform`, `banix_ipc`)
- [`daemon/`](daemon/) — Tray-resident background engine & `--watchdog` (`banixd.exe`)
- [`cli/`](cli/) — Diagnostics & IPC CLI (`banixctl.exe`)
- [`ui/`](ui/) — Tauri v2 + Svelte desktop console (`banix-ui.exe`)
- [`driver/`](driver/) — SysVAD WaveRT virtual audio cable driver blueprint & INF (for signed Driver Edition)
- [`ipc/`](ipc/) — Shared MessagePack protocol schema & `static_assert`ed SHM struct (`ipc/shm_layout.h`)
- [`tools/`](tools/) — `clock-skew-sim`, `glitch-detect`, `e2e-audio-helper`, and Windows API probes
- [`installer/`](installer/) — Inno Setup 6 Windows installer script (`installer/banix.iss`)
- [`docs/`](docs/) — [`PERF.md`](docs/PERF.md), [`ROOT_CAUSES.md`](docs/ROOT_CAUSES.md), [`PITFALLS_STATUS.md`](docs/PITFALLS_STATUS.md), [`PROGRESS.md`](docs/PROGRESS.md), [`DECISIONS.md`](docs/DECISIONS.md), [`BLOCKERS.md`](docs/BLOCKERS.md)

## License & Third-Party Notices

Banix source code is licensed under the [MIT License](LICENSE). Third-party components (dynamically linked LGPL-2.1 `soxr.dll`, BSD-3 `nnnoiseless`, MIT `nlohmann/json`, MIT/Apache-2.0 Tauri/Svelte) are documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
