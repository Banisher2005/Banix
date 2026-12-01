# Banix Performance & Memory Telemetry

Measured on Windows 11 Build `26340` (x64 Release builds: `banixd.exe` and `banix-ui.exe`, Svelte frontend + Tauri v2 / WebView2).

## Footprint Breakdown (Observed)

| Component / State | Working Set (MB) | Private Bytes (MB) | Notes |
| :--- | ---: | ---: | :--- |
| `banixd.exe --headless --synthetic` | 13.06 | 3.09 | Background engine + matrix mixer + 60 Hz SHM writer + named pipe server |
| `banix-ui.exe` (Tauri v2 shell) | 44.15 | 7.13 | Native window, 30 Hz SHM reader event loop, MessagePack pipe client |
| `msedgewebview2.exe` (1 child process) | 114.35 | 31.82 | Active console UI (WebView2 Chromium instance) |
| **Total While Console Open** | **171.56** | **42.04** | Daemon (13.06 MB) + UI shell + WebView2 |
| **After Console Window Closed** | **13.06** | **3.09** | `UI_EXITED=True`, `wv_after=0`, `daemon_alive=True` (ADR-7 verified) |

## Lifecycle Verification
- Closing `"Banix Audio Console"` (`WM_CLOSE` / titlebar X) terminates `banix-ui.exe` and all `msedgewebview2.exe` child processes cleanly within `< 5 s`, freeing 100% of WebView2 RAM while leaving `banixd.exe` alive in the system tray.
- Shared-memory meter channel (`Local\banix-meters`, `320` bytes) updates lock-free at `60 Hz` in `banixd` and is sampled at `30 Hz` by `banix-ui` without spawning per-frame allocations in the engine audio path.
