# Banix Progress Tracker

## Milestone 1: Headless CLI Prototype (`banixctl`)

- [x] **M1.0** Repo scaffold (`CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `.gitignore`, `README.md`, `LICENSE`, `AGENTS.md`, `docs/*`, `.github/workflows/ci.yml`)
- [x] **M1.1** `engine/include/banix/rt/spsc_ring.hpp` + unit & multi-thread concurrency stress tests (`test_spsc_ring`)
- [x] **M1.2** `engine/include/banix/rt/rt_guard.hpp` + unit verification (`test_rt_guard`)
- [x] **M1.3** `engine/include/banix/rt/drift_controller.hpp` + ±200 ppm closed-loop simulation test (`test_drift_controller`)
- [x] **M1.4** `soxr` probe (`tools/probe-soxr`) & variable-rate resampler (`engine/include/banix/dsp/resampler.hpp` + `engine/src/resampler.cpp`) + test (`test_resampler`)
- [x] **M1.5** WASAPI endpoint enumeration & `tools/probe-wasapi` (verify `GetMixFormat`, `IAudioClient3` vs fallback, loopback behavior on real machine)
- [x] **M1.6** WASAPI event-driven capture & render streams (`engine/include/banix/wasapi/streams.hpp` + `IAudioClient::Initialize` fallback + format adaptation)
- [x] **M1.7** 2-input Milestone 1 mixer (`engine/include/banix/graph/m1_mixer.hpp` + `engine/src/m1_mixer.cpp`) + offline deterministic test (`test_m1_mixer`)
- [x] **M1.8** `cli/` (`banixctl list-devices` and `banixctl run --mic <id> --app-endpoint <id> --out <id>`)
- [x] **M1.9** `tools/glitch-detect` & `tools/clock-skew-sim` + automated M1 acceptance script (`scripts/verify-m1.ps1`)
- [ ] **M1.10** CI workflow validation & M1 gate sign-off (local Release 30-min sim + ASan green; awaiting human-only `H-001` VB-Cable hardware soak & `H-002` `git push` remote CI green in `docs/BLOCKERS.md`)

## Milestone 2: Virtual Driver & Default-Device Fail-Safe (Pending M1 Gate)
- [ ] Not started (blocked by M1 gate)

## Milestone 3: Per-App Capture & Mic DSP (Pending M2 Gate)
- [ ] Not started (blocked by M2 gate)

## Milestone 4: UI, Presets, Hotkeys & Installer (Pending M3 Gate)
- [ ] Not started (blocked by M3 gate)
