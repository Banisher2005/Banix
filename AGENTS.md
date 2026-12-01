# Banix — Agent Architecture & Execution Guide

> **Note:** Sections ADR-1, ADR-2, and the beginning of ADR-3 were omitted from the initial pasted prompt; they are marked accordingly below. All other sections are captured directly from the project specification.

## 1. Architecture Decision Records (ADRs)

- **ADR-1 / ADR-2:** *(Omitted from initial prompt excerpt; inferred references from P8 & Section 5: native C++20 `banixd` engine on Windows 10/11 WASAPI with EcoQoS throttling disabled.)*
- **ADR-3. Clock drift & resampling (excerpt):**
  - Smooth-change behavior; never call a fixed-ratio resampler with changing rates.
  - Hard under/overrun: zero-fill or drop whole frames, count it, never block.
  - For B1 the master is the virtual-mic cable's render clock, and the physical mic is the drifting source.
- **ADR-4. Virtual driver: "cables", not a smart driver**
  - Do not put mixing logic in the kernel. Fork SysVAD (Microsoft-PL license) or evaluate ACX (`VERIFY:` current WDK support for UMDF drivers).
  - Paired endpoints: `Banix System / Game / Chat / Media / Aux` (WASAPI loopback, zero custom IOCTLs) and `Banix Mic Feed` -> `Banix Mic`.
  - Endpoint format policy: advertise one format (48 kHz stereo; exact bit depth `VERIFY:`) and disable exclusive mode on virtual endpoints.
- **ADR-5. Driver signing**
  - Dev: Hyper-V VM with `bcdedit /set testsigning on` (Secure Boot off), KDNET. Never test-sign on gaming host.
  - Prod: Microsoft Hardware Dev Center (EV cert), attestation signing (x64 + ARM64), HVCI-compatible, Driver Verifier clean, `pnputil /add-driver /install`.
  - Milestone 1 uses VB-Cable as a dev-only stand-in.
- **ADR-6. Per-app routing**
  - Primary: per-app endpoint assignment (`IAudioPolicyConfigFactory` / `PersistedDefaultAudioEndpoint`, wrapped in one module with version guards, `VERIFY:` per build).
  - Secondary: process loopback (`ActivateAudioInterfaceAsync` + `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`, Win10 20348+ / Win11, `VERIFY:` 19041+), `EXCLUDE_TARGET_PROCESS_TREE` of `banixd`, treat silent/empty reads as silence (P3).
- **ADR-7. UI**
  - Tauri v2 + small web frontend (Svelte/Solid). `banixd` stays tray-resident (~10–25 MB); UI launches only when window opens and exits on close.
- **ADR-8. IPC**
  - Control: named pipe `\\.\pipe\banix-control` (length-prefixed MessagePack/FlatBuffers, ACL to current user, versioned schema in `ipc/`).
  - Meters: shared memory `Local\banix-meters` (cache-line-aligned atomic peak/RMS floats at ~60 Hz engine / 30 Hz UI). UI never touches audio devices.
- **ADR-9. DSP**
  - Mic chain: HPF (80 Hz) -> RNNoise (480 samples / 10 ms at 48 kHz, scaled to 16-bit range) -> noise gate -> compressor -> limiter.
  - Licenses: RNNoise BSD-3, SpeexDSP BSD, `soxr` LGPL (link dynamically and ship `soxr.dll`), SysVAD MS-PL.

## 2. Hidden-Pitfall Checklist (review every PR against this)

- **P1** Feedback loops & mix-minus: B1 must never contain Chat. Routing matrix must be a DAG; reject cycles at command layer.
- **P2** Default-device fail-safe: supervisor restores previous Windows default output on crash/exit.
- **P3** Loopback silence: loopback stops delivering packets when silent; pull model zero-fills on empty and keeps monotonic frame count.
- **P4** Device churn: handle `IMMNotificationClient`, `AUDCLNT_E_DEVICE_INVALIDATED`, unplugs; supervisor rebuilds streams; RT threads only report errors.
- **P5** Mic privacy: handle `E_ACCESSDENIED` with UI message + `ms-settings:privacy-microphone`.
- **P6** Audio enhancements / driver APOs on physical devices: detect and warn; never silently change user settings.
- **P7** Anti-cheat: no hooks, no injection, no overlays; use `RegisterHotKey` or Raw Input (`RIDEV_INPUTSINK`), not `WH_KEYBOARD_LL`.
- **P8** Win11 EcoQoS / Modern Standby / sleep-resume: disable throttling; rebuild streams on resume.
- **P9** Denormals: set FTZ/DAZ on every audio thread.
- **P10** Latency budget: physical mic -> Discord <= 25 ms; game -> headphones <= 15 ms extra.

## 3. Real-Time Invariants (audio threads)

On any RT thread (WASAPI callbacks, mixer, DSP) you **may not**:
- allocate or free
- lock a mutex or wait on a non-RT primitive
- log or do file/pipe I/O
- throw exceptions or use `std::function`
- call into the UI or touch COM beyond the stream's own `GetBuffer`/`ReleaseBuffer`

You **must**:
- pre-allocate everything at graph build time
- set MMCSS `"Pro Audio"` and FTZ/DAZ (`RtThreadScope`)
- receive parameter changes only via SPSC command queue or atomically swapped immutable snapshots
- report errors by pushing small POD events / atomics read by the supervisor

## 4. Autonomous Execution Protocol

- Work unattended; do not ask questions. When ambiguous, pick the most conservative option, record it in `docs/DECISIONS.md` (what, why, how to reverse), and continue.
- Loop: read `docs/PROGRESS.md` -> pick next unchecked task -> implement -> build -> run verification -> fix until green -> commit with descriptive message -> tick task -> repeat.
- Gates: a milestone is complete only when its acceptance script exits 0 and CI is green. Do not start the next milestone before then.
- Retry limit: if the same failure survives 5 distinct fix attempts, stop work on that task, write failure analysis to `docs/BLOCKERS.md`, and move to an independent task. Never disable a test or weaken an acceptance threshold.
- Human-only items (log in `docs/BLOCKERS.md` with exact steps): EV cert & Dev Center registration, driver install/reboot in test VM, attestation submission, listening tests on real hardware.
- Hard rules:
  - Never invent Windows API behavior (mark `VERIFY:` and write a small probe `tools/probe-*` to check it on this machine).
  - Never touch system audio settings or install drivers on the host without an explicit script the user runs.
  - Keep RT rules in Section 3.
  - No network calls beyond package managers.
