# Banix Architecture & Engineering Decisions

This log records conservative engineering decisions made when the specification left implementation details open.

## D-001: Repository License (`MIT` for Banix source; dynamic `soxr.dll` remains LGPL)
- **What:** Added `MIT` as the repository `LICENSE` for Banix-authored code while keeping `libsoxr` dynamically linked (`soxr.dll`) per ADR-9.
- **Why:** ADR-9 requires dynamic linking of LGPL `soxr` and a `LICENSE` file in the root layout, without specifying the project's own permissive license. MIT is standard, permissive, and compatible with dynamic LGPL linking.
- **How to reverse:** Replace `LICENSE` with Apache-2.0 or another license before public release.

## D-002: `vcpkg` location and manifest-mode dependency pinning
- **What:** Installed/used `vcpkg` at `C:\Users\tanu\vcpkg` (with `VCPKG_ROOT` override support in `CMakePresets.json`) and manifest mode (`vcpkg.json`) with `x64-windows` triplet (dynamic DLLs by default).
- **Why:** No system `vcpkg` was present on the machine. `C:\Users\tanu\vcpkg` is writable without elevated privileges, and `x64-windows` satisfies ADR-9's requirement to dynamically link `libsoxr`.
- **How to reverse:** Set `VCPKG_ROOT` to another `vcpkg` root directory; `CMakePresets.json` reads `$env{VCPKG_ROOT}` when set and falls back cleanly in helper scripts.

## D-003: Test framework (`GoogleTest` via vcpkg)
- **What:** Selected `gtest` (`GTest::gtest_main`) via `vcpkg.json` for C++20 unit and simulation tests under `CTest`.
- **Why:** Widely supported in `vcpkg` and `CMake` (`gtest_discover_tests`), zero custom test runner maintenance, and clean integration with MSVC + GitHub Actions CI.
- **How to reverse:** Swap `gtest` in `vcpkg.json` and `engine/tests/CMakeLists.txt` for Catch2 or doctest.

## D-004: Sanitizer strategy on Windows vs Linux CI
- **What:** Use MSVC AddressSanitizer (`/fsanitize=address`) + high-iteration multi-threaded stress tests on Windows, and run ThreadSanitizer (Clang `-fsanitize=thread`) in CI (`ubuntu-latest`) on the portable `rt`/`dsp`/`graph` unit tests.
- **Why:** MSVC on Windows does not support ThreadSanitizer (`-fsanitize=thread`). Splitting platform-independent RT/DSP/graph code cleanly from Win32/WASAPI allows real TSan verification in CI while keeping Windows ASan active locally.
- **How to reverse:** If `clang-cl` / LLVM TSan support becomes available on Windows, add a `windows-tsan` CMake preset.

## D-005: `IAudioClient3` fallback to `IAudioClient::Initialize`
- **What:** `InitLowLatencyShared` tries `IAudioClient3::InitializeSharedAudioStream` at `minP`, and falls back to `IAudioClient::Initialize` with `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` and `defaultPeriod` when unsupported (e.g., virtual audio drivers like VB-Cable or loopback endpoints).
- **Why:** `IAudioClient3` low-latency periods are driver-dependent and often unsupported on virtual cables or certain loopback configurations (marked `VERIFY:` in §9.4).
- **How to reverse:** Adjust `InitLowLatencyShared` once `tools/probe-wasapi` results across target devices are reviewed.
