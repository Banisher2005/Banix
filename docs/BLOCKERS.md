# Banix Blockers & Human-Only Action Items

## Human-Only Items (Milestone 1)

### H-001: Real-Hardware 30-Minute Soak & Listening Test with VB-Cable
- **Why human-only:** Requires physical microphone (with desktop app microphone access enabled in Windows Privacy), installed VB-Cable virtual device (not currently present per `probe-wasapi`), and audible/hardware listening verification without altering host Windows settings programmatically.
- **Exact steps to run:**
  1. Ensure **VB-Cable** is installed and **Microphone access for desktop apps** is enabled (`ms-settings:privacy-microphone`; `probe-wasapi` currently sees `0x80070005` `E_ACCESSDENIED` on `Microphone Array (AMD Audio Device)`).
  2. Set physical mic to `44.1 kHz` and target playback endpoint to `48 kHz` in Windows Sound settings.
  3. Run `scripts\probe-devices.ps1` (or `banixctl list-devices`) to find `--mic`, `--app-endpoint`, and `--out` (VB-Cable `CABLE Input`) IDs.
  4. Run a 30-minute soak while playing a `1000 Hz` sine tone into the app endpoint and recording `CABLE Output` (or using `--dump-wav`):
     ```powershell
     .\build\release\cli\banixctl.exe run --mic "<MIC_ID>" --app-endpoint "<APP_ID>" --out "<VBCABLE_ID>" --duration-sec 1800 --dump-wav m1_soak.wav
     .\build\release\tools\glitch-detect\glitch-detect.exe --input m1_soak.wav --freq 1000
     ```
  5. Test hot-unplugging the USB mic mid-run and confirm `banixctl` continues rendering app audio with zero crashes.

### H-002: Remote GitHub Actions CI Run
- **Why human-only / policy boundary:** Local CI build & tests run via `scripts\verify-m1.ps1`, while triggering `.github/workflows/ci.yml` on GitHub requires pushing commits to `origin` (`https://github.com/Banisher2005/Banix.git`).
- **Exact steps to run:**
  ```powershell
  git push -u origin main
  gh run watch
  ```

## Future Milestone Human-Only Items (M2–M4)
- **H-003 (M2):** EV code-signing certificate acquisition & Microsoft Hardware Dev Center registration.
- **H-004 (M2):** Hyper-V test VM provisioning (`bcdedit /set testsigning on`, Secure Boot off, KDNET), driver install, and reboot.
- **H-005 (M2):** Driver CAB attestation submission on Hardware Dev Center.
