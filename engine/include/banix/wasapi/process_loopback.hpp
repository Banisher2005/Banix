#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

namespace banix::wasapi {

struct OsBuildInfo {
  std::uint32_t major{0};
  std::uint32_t minor{0};
  std::uint32_t build{0};
};

// Queries real OS version via RtlGetVersion (no manifest required).
OsBuildInfo queryOsBuildInfo() noexcept;

// Documented for Win10 build 20348+ / Win11 (with optional 19041+ probe check).
bool isProcessLoopbackOsSupported() noexcept;

enum class ProcessLoopbackMode {
  IncludeTree,
  ExcludeTree,
};

struct ProcessLoopbackInitResult {
  HRESULT hr{E_FAIL};
  bool osSupported{false};
  std::uint32_t osBuild{0};
  Microsoft::WRL::ComPtr<IAudioClient> client;
  Microsoft::WRL::ComPtr<IAudioCaptureClient> captureClient;
  UINT32 bufferFrames{0};
  std::uint32_t sampleRate{48000};
  std::uint16_t channels{2};
  std::string diagnostic;
};

// Initializes Windows process loopback (ActivateAudioInterfaceAsync + VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK).
// Uses an explicit 48 kHz IEEE float32 stereo format (no GetMixFormat on process loopback).
// When mode == ExcludeTree and targetPid == 0, automatically excludes GetCurrentProcessId() (banixd).
ProcessLoopbackInitResult initProcessLoopback(DWORD targetPid, ProcessLoopbackMode mode,
                                              HANDLE eventHandle,
                                              std::uint32_t sampleRate = 48000,
                                              std::uint16_t channels = 2);

}  // namespace banix::wasapi
