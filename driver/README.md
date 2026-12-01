# Banix Virtual Audio Cable Driver (`banix-drv`)

Minimal WaveRT virtual cable driver derived from the Microsoft SysVAD pattern (MS-PL).
Zero mixing logic in kernel: exposes paired endpoints only.

## Endpoints Exposed
- **Virtual Loopback Cables (Render, 48 kHz stereo float32, exclusive mode disabled):**
  - `Banix System`
  - `Banix Game`
  - `Banix Chat`
  - `Banix Media`
  - `Banix Aux`
- **Virtual Microphone Pair (48 kHz stereo float32, exclusive mode disabled):**
  - `Banix Mic Feed` (render; hidden/disabled in UI, fed by `banixd`)
  - `Banix Mic` (capture; selected by Discord / OBS / games)

## HVCI & Signing Requirements
- Uses `NonPagedPoolNx` (`POOL_FLAG_NON_PAGED`) exclusively — no executable non-paged pool.
- Linked with `/INTEGRITYCHECK` and built for `x64` and `ARM64` separately.
- Never install test-signed drivers on a daily/gaming host (Vanguard/EAC reject test-signing).
  Use a Hyper-V VM via `scripts/testsign-vm.ps1` and production signing via `docs/signing.md`.
