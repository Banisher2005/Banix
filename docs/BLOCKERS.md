# Banix Blockers & Human-Only Action Items

## Human-Only Items (Milestone 1)

### H-001: Real-Hardware 30-Minute Soak & Listening Test with VB-Cable
- **Why human-only:** Requires physical microphone (with desktop app microphone access enabled in Windows Privacy), installed VB-Cable virtual device (not currently present per `probe-wasapi`), and audible/hardware listening verification without altering host Windows settings programmatically.
- **Exact steps to run:**
  1. Ensure **VB-Cable** is installed and **Microphone access for desktop apps** is enabled (`ms-settings:privacy-microphone`; `probe-wasapi` currently sees `0x80070005` `E_ACCESSDENIED` on `Microphone Array (AMD Audio Device)`).
  2. Set physical mic to `44.1 kHz` and target playback endpoint to `48 kHz` in Windows Sound settings.
  3. Run the single-script hardware soak helper (first without args to list endpoints, then with your endpoint IDs/names while playing a `1000 Hz` sine tone):
     ```powershell
     .\scripts\run-m1-hw-soak.ps1
     .\scripts\run-m1-hw-soak.ps1 -Mic "<MIC_ID_OR_NAME>" -AppEndpoint "<APP_RENDER_ID_OR_NAME>" -Out "CABLE Input" -DurationSec 1800
     ```
  4. Test hot-unplugging the USB mic mid-run and confirm `banixctl` continues rendering app audio with zero crashes.

### H-002: Remote GitHub Actions CI Run
- **Why human-only / policy boundary:** Local CI build & tests run via `scripts\verify-m1.ps1`, while triggering `.github/workflows/ci.yml` on GitHub requires pushing commits to `origin` (`https://github.com/Banisher2005/Banix.git`).
- **Exact steps to run:**
  ```powershell
  git push -u origin main
  gh run watch
  ```

## Future Milestone Human-Only Items (`v0.2.0` Virtual Driver)
- **H-003 (M2 — Driver Unbuilt Locally):** **WDK not installed on build host** (`Windows Kits\10\Include\10.0.26100.0\km` absent). All driver source, cyclic `Mic Feed -> Banix Mic` header/implementation, HVCI-safe `banixdrv.vcxproj`, x64/ARM64 `banixdrv.inf`, `docs/signing.md`, `scripts/testsign-vm.ps1`, and `scripts/attest-submit.ps1` are in place. To compile `banixdrv.sys`:
  1. Install WDK `10.0.26100.0` matching VS 2022/2026 Build Tools + Specter-mitigated MSVC libs.
  2. Build `msbuild driver\src\banixdrv.vcxproj /p:Configuration=Release /p:Platform=x64` (and `ARM64`).
- **H-004 (M2):** EV code-signing certificate acquisition & Microsoft Hardware Dev Center registration (see `docs/signing.md`).
- **H-005 (M2):** Hyper-V test VM provisioning (`.\scripts\testsign-vm.ps1 -Package`), test-signed driver install (`pnputil /add-driver banixdrv.inf /install`), reboot, Driver Verifier + HVCI check, and OBS/Discord listening verification.
- **H-006 (M2):** Driver CAB attestation submission on Hardware Dev Center (`.\scripts\attest-submit.ps1`) and WHQL release for `v0.2.0`.
