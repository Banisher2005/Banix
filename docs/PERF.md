# Banix Performance, Memory & Latency Report (P5)

> **Scope:** Banix No-Driver Edition (`v0.2.0-preview`) measured on real Windows 11 (`10.0.26340`, 12 logical CPU cores) hardware endpoints (`Speaker (Realtek(R) Audio)` 512-frame `IAudioClient3`, `CABLE Input` 480-frame VB-Audio Virtual Cable, and Windows `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`).

---

## 1. 30-Minute Real-Device Soak (`scripts/p5-soak.ps1`)

Measured across **1800 seconds (30 minutes)** continuously at `48 kHz` (`docs/EVIDENCE/p5-soak-report.txt`, 120 telemetry samples at 15 s intervals in `docs/EVIDENCE/p5-telemetry.csv`):

| Metric | Budget | Measured (`banixd.exe`) | Status |
|---|---|---|---|
| Soak duration | `>= 1800 s` | `1800 s` (`86,411,776` frames, `168,773` callbacks) | PASS |
| Steady-state XRuns (`xruns_delta`) | `0` | `0` (`xruns`: `1` startup -> `1` end) | PASS |
| Idle RAM (`WorkingSet64`) | `< 25 MB` | `14.11 MB` (`Private`: `4.62 MB`, `191` handles) | PASS |
| Active multi-stream RAM (`WorkingSet64`) | `< 25 MB` steady | `min 17.26 MB` / `avg 17.41 MB` / `max 17.45 MB` (`Private`: `7.77–7.95 MB`, `268–276` handles — zero upward leak) | PASS |
| Active CPU (`TotalProcessorTime`, 12 cores) | `< 2.0%` | `avg 0.431%` / `max 0.588%` (`avg 5.167%` of 1 core) | PASS |
| UI Open/Close Cleanup (3 cycles) | Exits cleanly, 0 leak | `ui_exited=true`, `leftover=0`, `daemon_handles`: `208 -> 208 -> 209`, `daemon_ws_mb`: `15.56 -> 15.65 -> 15.71 MB` | PASS |
| 44.1 kHz -> 48 kHz Clock-Skew (`+/-200 ppm`, `1800 s`) | `0` glitches/dropouts | `callbacks=180000`, `xruns=0`, `max_residual=6.477e-07`, `glitches=0`, `dropouts=0` | PASS |

> **Honest Host-Session Scope Note:** During this 30-minute run (`22:09–22:41`), Windows `SessionId=4` was in `WTSDisconnected` state while desktop `SessionId=3` held `ActiveConsoleSessionId` (`docs/BLOCKERS.md`). Windows `audiodg.exe` intentionally zeroes audio mixing for disconnected user sessions, so `ActiveConsoleAudioCapture` did not record non-zero loopback samples in this run; full non-zero real-device signal capture, `-12.00 dB` gain tracking, mute/route-off isolation, and UI crash survival (`0` glitches, `0` dropouts across `14,400,000` frames) are verified in `docs/EVIDENCE/p1-e2e-report.txt` (`300 s`) and `docs/EVIDENCE/p2-e2e-report.txt` while running as the active console session.

---

## 2. Audio Path Latency Breakdown (Code + Hardware Measured)

All endpoint period sizes below were measured directly via `banixctl doctor --json` and `tools/probe-wasapi`:

| Stage / Buffer | Component Calculation | Measured / Configured Latency (`48 kHz`) | Source |
|---|---|---|---|
| App Process Loopback Capture | Event-driven `480` frames/pkt | `10.00 ms` | `probe-process-loopback`, `ploop_diag` |
| Source SPSC Ring (`targetFill`) | `max(1440, 3 * periodFrames)` | `30.00 ms` (`480f` src) / `32.00 ms` (`512f` mic) | [audio_engine.cpp](../engine/src/runtime/audio_engine.cpp#L557-L558) |
| Resampler (`libsoxr` `vr32` `SOXR_HQ`) | ~184 frames initial FIR/FIFO group delay | `~3.83 ms` | `probe-soxr` (`odone=296/480` on block 0) |
| Mic DSP: HPF 80 Hz / Gate / Comp / Limiter | Minimum-phase IIR + zero-lookahead | `0.00 ms` | [mic_chain.cpp](../engine/src/dsp/mic_chain.cpp) |
| Mic DSP: RNNoise (`Voice Clarity`) | Fixed 480-frame staging FIFO prefill (`0 ms` bypassed) | `10.00 ms` | [mic_chain.cpp](../engine/src/dsp/mic_chain.cpp#L104-L106) |
| Master Direct Bus (`A1`, `directMaster=1`) | Pulls `MatrixMixer` directly; 1 WASAPI period | `10.67 ms` (`512f` Realtek) / `10.00 ms` (`480f` VB-Cable) | [audio_engine.cpp](../engine/src/runtime/audio_engine.cpp#L132-L136) |
| Slave Output Bus (`A2`/`B1`, `directMaster=0`) | `max(1440, 3 * periodFrames)` ring + `soxr` + period | `~43.83 ms` (`30.00 + 3.83 + 10.00 ms`) | [audio_engine.cpp](../engine/src/runtime/audio_engine.cpp#L371-L380) |
| Per-Bus Sync Delay (`SetBusDelay`) | User-configurable delay line | `0.00 – 200.00 ms` | [matrix_mixer.cpp](../engine/src/graph/matrix_mixer.cpp#L339-L340) |

### End-to-End Budget Summary (No-Driver Edition, `48 kHz`)
- **App Audio -> Direct Master Monitor (`A1`, Speaker `512f`)**: **`~54.5 ms`** (`10.0 + 30.0 + 3.8 + 10.67 ms`)
- **App Audio -> Slave Output / Virtual Mic (`B1`, VB-Cable `480f`, 0 ms sync delay)**: **`~88.3 ms`** (`43.8 + 30.0 + 3.8 + 10.0 ms`, excluding VB-Cable driver's own 10 ms period to Discord/OBS)
- **Mic (Realtek/AMD `512f`) + Voice Clarity -> Virtual Mic (`B1` master when `A1` unassigned)**: **`~66.5 ms`** (`10.67 + 32.0 + 3.8 + 10.0 [RNNoise] + 10.0 [B1 master] ms`)
- **Why 30 ms (`1440`-frame) SPSC rings instead of 20 ms (`960`-frame)?** Testing on mismatched `512f` (`10.67 ms`) Realtek + `480f` (`10.00 ms`) VB-Cable streams showed periodic beat-phase underruns at `960f`; `1440f` headroom eliminated all steady-state xruns (`xruns_delta=0` over 30 min). Reducing this further (`<= 25 ms` total) is targeted for `v0.2.0` where Banix's WaveRT kernel endpoints share synchronized periods with `banixd`.
