# Contributing to Banix

Thank you for contributing! Please review [AGENTS.md](AGENTS.md) before modifying real-time engine or audio code.

## Non-Negotiable Real-Time Rules
Any code running on WASAPI callbacks, mixer pulls, resamplers, or DSP paths must **never**:
- Allocate or free heap memory (`new`, `malloc`, `std::vector` growth)
- Lock a mutex or wait on non-RT primitives
- Log, do file/pipe I/O, throw exceptions, use `std::function`, or call extra COM APIs
- Call into UI threads

## Local Development & Verification

1. **Engine + Tests (MSVC Release):**
   ```powershell
   .\scripts\verify-m1.ps1 -Preset release
   .\scripts\verify-m3.ps1 -Preset release
   ```
2. **UI Frontend & Tauri Shell:**
   ```powershell
   npm --prefix ui install
   npm --prefix ui test
   cargo test --manifest-path ui\src-tauri\Cargo.toml
   ```
3. **Pull Requests:** Ensure CI (`windows-msvc` + `linux-tsan-rt`) passes and avoid changing host system audio settings in automated tests.
