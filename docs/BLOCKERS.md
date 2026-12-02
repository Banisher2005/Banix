# Banix Blockers & Human-Only Action Items

All core audio routing, UI redesign, installer/watchdog hardening, 30-minute soak telemetry, and GitHub CI items for **`v0.2.0-preview` (No-Driver Edition)** are complete and verified. Only host-desktop permissions/session items and future kernel-driver release tasks remain human-only.

## Host Environment Items (Optional Local Verification)

### H-001: Windows Desktop App Microphone Privacy Toggle
- **Why human-only:** Windows privacy policy blocks programmatic override of *Let desktop apps access your microphone*; on this build host `Microphone Array (AMD Audio Device)` returns `0x80070005` (`E_ACCESSDENIED`) until enabled interactively by the user.
- **Exact steps to enable & verify:**
  1. Open `ms-settings:privacy-microphone` (**Settings -> Privacy & security -> Microphone**).
  2. Turn ON **Microphone access** and **Let desktop apps access your microphone**.
  3. Verify `banixctl doctor` reports `[PASS] mic_permission`:
     ```powershell
     .\build\release\cli\banixctl.exe doctor
     ```

### H-002: Active Console Session Required for Live Loopback Amplitude Checks
- **Why human-only:** Windows Audio Engine (`audiodg.exe`) zeroes cross-process loopback and render mixing when a user session is in `WTSDisconnected` state during Fast User Switching (e.g., another Windows account holds the physical console). Hardware `IAudioClient3` callbacks and `xruns_delta == 0` still verify cleanly, while non-zero loopback WAV capture requires running from the active desktop session.
- **Exact steps to run live real-device WAV E2E + soak when signed into the desktop:**
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify-all.ps1 -Preset release
  ```

---

## Future `v0.2.0` Kernel Driver Edition Human-Only Items

### H-003: WDK `10.0.26100.0` Driver Compilation (`banixdrv.sys`)
- **Why human-only:** Windows Driver Kit (`Windows Kits\10\Include\10.0.26100.0\km`) is not installed on the build host. Driver source, HVCI/Spectre project (`driver\src\banixdrv.vcxproj`), x64/ARM64 INF (`driver\src\banixdrv.inf`), [`docs/signing.md`](signing.md), `scripts\testsign-vm.ps1`, and `scripts\attest-submit.ps1` are ready in the repository.
- **Exact steps:**
  1. Install WDK `10.0.26100.0` + Spectre-mitigated MSVC libraries.
  2. Build:
     ```powershell
     msbuild driver\src\banixdrv.vcxproj /p:Configuration=Release /p:Platform=x64
     ```

### H-004: EV Code-Signing Certificate & Microsoft Hardware Dev Center Account
- **Why human-only:** Requires commercial identity verification, hardware token / cloud HSM EV certificate, and Microsoft Partner Center / Hardware Dev Center registration (see [`docs/signing.md`](signing.md)).

### H-005: Hyper-V Test VM Driver Install, Reboot, HVCI & Listening Check
- **Why human-only:** Requires elevated VM/kernel test-signing, Driver Verifier, reboot, and physical OBS/Discord listening verification (`.\scripts\testsign-vm.ps1 -Package`).

### H-006: WHQL Attestation Submission (`banixdrv.cab`)
- **Why human-only:** Requires signed EV CAB submission and Microsoft attestation counter-signing (`.\scripts\attest-submit.ps1`).
