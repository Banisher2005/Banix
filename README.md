# Banix

Low-latency Windows audio routing, drift-compensated mixing, and virtual audio engine (`banixd` / `banixctl`).

## Milestone 1 (Current)
- Real-time lock-free SPSC frame ring (`banix::rt::SpscFrameRing`)
- MMCSS `"Pro Audio"` + FTZ/DAZ thread guard (`banix::rt::RtThreadScope`)
- PI drift controller + dynamic `libsoxr` variable-rate resampler
- Event-driven WASAPI capture, loopback, and render loops
- 2-input Milestone 1 mixer + headless CLI (`banixctl`)
- Verification tools: `clock-skew-sim`, `glitch-detect`, and hardware probes (`tools/probe-*`)

## Build (Windows, MSVC, C++20, Ninja, vcpkg)
```powershell
# Ensure VCPKG_ROOT is set (e.g. C:\Users\tanu\vcpkg) and VS Developer Shell is active
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
```

See [docs/PROGRESS.md](docs/PROGRESS.md), [docs/DECISIONS.md](docs/DECISIONS.md), and [docs/BLOCKERS.md](docs/BLOCKERS.md).
