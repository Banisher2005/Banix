#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "banix/rt/rt_guard.hpp"
#include "banix/rt/spsc_ring.hpp"

namespace banix::wasapi {

using Microsoft::WRL::ComPtr;

// Error reporting: RT code only updates atomics; supervisor polls and handles recovery.
struct StreamHealth {
  std::atomic<bool> deviceLost{false};
  std::atomic<bool> running{false};
  std::atomic<std::uint64_t> discontinuities{0};
  std::atomic<HRESULT> lastHr{S_OK};
};

struct ComThreadScope {
  HRESULT hr{E_FAIL};
  ComThreadScope() noexcept : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ComThreadScope() noexcept {
    if (SUCCEEDED(hr)) {
      CoUninitialize();
    }
  }
  ComThreadScope(const ComThreadScope&) = delete;
  ComThreadScope& operator=(const ComThreadScope&) = delete;
};

// Shared-mode, event-driven init. Uses IAudioClient3 low-latency period for non-loopback
// wired streams when supported, and falls back to a fresh IAudioClient::Initialize otherwise.
// When preferGentleShared is true (e.g. Bluetooth A2DP endpoints), skips IAudioClient3 period
// negotiation so already-playing streams on the device are never disrupted or re-clocked.
inline HRESULT InitLowLatencyShared(IMMDevice* dev, bool loopback, HANDLE event,
                                    ComPtr<IAudioClient>& client, WAVEFORMATEX** mixFmt,
                                    UINT32& bufferFrames, UINT32& periodFrames,
                                    bool* usedClient3 = nullptr, bool preferGentleShared = false) {
  if (!dev || !event || !mixFmt) {
    return E_INVALIDARG;
  }
  *mixFmt = nullptr;
  bufferFrames = 0;
  periodFrames = 0;
  if (usedClient3) {
    *usedClient3 = false;
  }

  const DWORD flags =
      AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);

  // Try IAudioClient3 low-latency path for wired non-loopback streams first.
  if (!loopback && !preferGentleShared) {
    ComPtr<IAudioClient3> client3;
    HRESULT hr = dev->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr,
                               reinterpret_cast<void**>(client3.GetAddressOf()));
    if (hr == E_ACCESSDENIED) {
      return hr;
    }
    if (SUCCEEDED(hr) && client3) {
      WAVEFORMATEX* fmt = nullptr;
      hr = client3->GetMixFormat(&fmt);
      if (SUCCEEDED(hr) && fmt) {
        UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
        if (SUCCEEDED(client3->GetSharedModeEnginePeriod(fmt, &defP, &fundP, &minP, &maxP)) &&
            minP > 0) {
          // Avoid sub-5 ms engine-period locks (e.g., 128f on VB-Cable) that trigger
          // AUDCLNT_E_DEVICE_IN_USE (0x8889000a) in coexisting 10 ms shared/loopback clients.
          const UINT32 minSafePeriod = std::max<UINT32>(1, fmt->nSamplesPerSec / 200);
          const UINT32 reqP = (minP < minSafePeriod && defP >= minSafePeriod) ? defP : minP;
          hr = client3->InitializeSharedAudioStream(flags, reqP, fmt, nullptr);
          if (SUCCEEDED(hr)) {
            hr = client3->SetEventHandle(event);
            if (SUCCEEDED(hr) && SUCCEEDED(client3->GetBufferSize(&bufferFrames))) {
              *mixFmt = fmt;
              periodFrames = reqP;
              client = client3;
              if (usedClient3) {
                *usedClient3 = true;
              }
              return S_OK;
            }
          }
        }
        CoTaskMemFree(fmt);
      }
    }
  }

  // Fallback (and primary path for loopback): fresh IAudioClient::Initialize with shared period.
  ComPtr<IAudioClient> client1;
  HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                             reinterpret_cast<void**>(client1.GetAddressOf()));
  if (FAILED(hr) || !client1) {
    return FAILED(hr) ? hr : E_FAIL;
  }

  WAVEFORMATEX* fmt = nullptr;
  hr = client1->GetMixFormat(&fmt);
  if (FAILED(hr) || !fmt) {
    return FAILED(hr) ? hr : E_FAIL;
  }

  REFERENCE_TIME defRt = 0, minRt = 0;
  client1->GetDevicePeriod(&defRt, &minRt);

  hr = client1->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, fmt, nullptr);
  if (FAILED(hr)) {
    CoTaskMemFree(fmt);
    return hr;
  }

  hr = client1->SetEventHandle(event);
  if (FAILED(hr)) {
    CoTaskMemFree(fmt);
    return hr;
  }

  hr = client1->GetBufferSize(&bufferFrames);
  if (FAILED(hr)) {
    CoTaskMemFree(fmt);
    return hr;
  }

  periodFrames =
      defRt > 0 ? static_cast<UINT32>((defRt * fmt->nSamplesPerSec + 5000000LL) / 10000000LL)
                : bufferFrames;
  *mixFmt = fmt;
  client = client1;
  return S_OK;
}

enum class SampleFormat : std::uint8_t {
  Float32 = 0,
  Pcm16 = 1,
  Pcm24 = 2,
  Pcm32 = 3,
};

inline SampleFormat detectSampleFormat(const WAVEFORMATEX* fmt) noexcept {
  if (!fmt) return SampleFormat::Float32;
  WORD tag = fmt->wFormatTag;
  WORD validBits = fmt->wBitsPerSample;
  if (tag == WAVE_FORMAT_EXTENSIBLE &&
      fmt->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
    if (IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
      return SampleFormat::Float32;
    }
    if (IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
      tag = WAVE_FORMAT_PCM;
      validBits = ext->Samples.wValidBitsPerSample > 0 ? ext->Samples.wValidBitsPerSample
                                                        : fmt->wBitsPerSample;
    }
  }
  if (tag == WAVE_FORMAT_PCM) {
    if (fmt->wBitsPerSample == 16) return SampleFormat::Pcm16;
    if (fmt->wBitsPerSample == 24) return SampleFormat::Pcm24;
    if (fmt->wBitsPerSample == 32 && validBits <= 24) return SampleFormat::Pcm32;
    if (fmt->wBitsPerSample == 32) return SampleFormat::Pcm32;
  }
  return SampleFormat::Float32;
}

// ---- Capture loop: device -> float32 SPSC ring (supports float32 + PCM16/24/32 fallback). ----
inline void CaptureLoopWithFormat(IAudioClient* client, IAudioCaptureClient* cap, HANDLE ev,
                                  HANDLE stop, std::uint32_t channels, rt::SpscFrameRing& ring,
                                  StreamHealth& health,
                                  SampleFormat sampleFmt = SampleFormat::Float32) {
  ComThreadScope com;
  rt::RtThreadScope rtScope;
  channels = std::max<std::uint32_t>(1, channels);

  if (!client || !cap || !ev || !stop) {
    health.lastHr.store(E_INVALIDARG, std::memory_order_relaxed);
    health.deviceLost.store(true, std::memory_order_release);
    return;
  }

  HRESULT hr = client->Start();
  if (FAILED(hr)) {
    health.lastHr.store(hr, std::memory_order_relaxed);
    health.deviceLost.store(true, std::memory_order_release);
    return;
  }
  health.running.store(true, std::memory_order_release);

  constexpr std::size_t kChunkFrames = 256;
  float tmpFloat[kChunkFrames * 16]{};

  HANDLE waits[2] = {ev, stop};
  for (;;) {
    const DWORD w = WaitForMultipleObjects(2, waits, FALSE, 2000);
    if (w == WAIT_OBJECT_0 + 1 || w == WAIT_FAILED) {
      break;
    }
    if (w == WAIT_TIMEOUT) {
      continue;  // loopback: no packets while silent (pitfall P3)
    }

    UINT32 packet = 0;
    while (SUCCEEDED(cap->GetNextPacketSize(&packet)) && packet > 0) {
      BYTE* data = nullptr;
      UINT32 frames = 0;
      DWORD flags = 0;
      hr = cap->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
      if (FAILED(hr)) {
        health.lastHr.store(hr, std::memory_order_relaxed);
        health.deviceLost.store(true, std::memory_order_release);
        goto done;
      }
      if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) {
        health.discontinuities.fetch_add(1, std::memory_order_relaxed);
      }
      if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || data == nullptr) {
        ring.writeSilence(frames);
      } else if (sampleFmt == SampleFormat::Float32 || channels > 16) {
        ring.write(reinterpret_cast<const float*>(data), frames);
      } else {
        std::size_t pos = 0;
        while (pos < frames) {
          const std::size_t todo = std::min<std::size_t>(kChunkFrames, frames - pos);
          const std::size_t samples = todo * channels;
          if (sampleFmt == SampleFormat::Pcm16) {
            const auto* src = reinterpret_cast<const std::int16_t*>(data) + pos * channels;
            for (std::size_t i = 0; i < samples; ++i) {
              tmpFloat[i] = static_cast<float>(src[i]) / 32768.0f;
            }
          } else if (sampleFmt == SampleFormat::Pcm24) {
            const BYTE* src = data + (pos * channels * 3);
            for (std::size_t i = 0; i < samples; ++i) {
              std::int32_t v = (static_cast<std::int32_t>(static_cast<std::int8_t>(src[i * 3 + 2])) << 16) |
                               (static_cast<std::int32_t>(src[i * 3 + 1]) << 8) |
                               static_cast<std::int32_t>(src[i * 3]);
              tmpFloat[i] = static_cast<float>(v) / 8388608.0f;
            }
          } else {
            const auto* src = reinterpret_cast<const std::int32_t*>(data) + pos * channels;
            for (std::size_t i = 0; i < samples; ++i) {
              tmpFloat[i] = static_cast<float>(static_cast<double>(src[i]) / 2147483648.0);
            }
          }
          ring.write(tmpFloat, todo);
          pos += todo;
        }
      }
      cap->ReleaseBuffer(frames);
    }
  }

done:
  health.running.store(false, std::memory_order_release);
  client->Stop();
}

inline void CaptureLoop(IAudioClient* client, IAudioCaptureClient* cap, HANDLE ev, HANDLE stop,
                        std::uint32_t channels, rt::SpscFrameRing& ring, StreamHealth& health) {
  CaptureLoopWithFormat(client, cap, ev, stop, channels, ring, health, SampleFormat::Float32);
}

// ---- Render loop: pulls from a mixer callback that always fills `frames` (zero-fills on underrun) ----
using PullFn = void (*)(void* ctx, float* out, std::uint32_t frames) noexcept;

inline void RenderLoopWithFormat(IAudioClient* client, IAudioRenderClient* render, HANDLE ev,
                                 HANDLE stop, UINT32 bufferFrames, PullFn pull, void* ctx,
                                 StreamHealth& health,
                                 SampleFormat sampleFmt = SampleFormat::Float32,
                                 std::uint32_t channels = 2) {
  ComThreadScope com;
  rt::RtThreadScope rtScope;
  channels = std::max<std::uint32_t>(1, channels);

  if (!client || !render || !ev || !stop || !pull || bufferFrames == 0) {
    health.lastHr.store(E_INVALIDARG, std::memory_order_relaxed);
    health.deviceLost.store(true, std::memory_order_release);
    return;
  }

  // Pre-fill one buffer with silence to avoid a startup glitch.
  if (BYTE* d = nullptr; SUCCEEDED(render->GetBuffer(bufferFrames, &d)) && d) {
    render->ReleaseBuffer(bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT);
  }

  HRESULT hr = client->Start();
  if (FAILED(hr)) {
    health.lastHr.store(hr, std::memory_order_relaxed);
    health.deviceLost.store(true, std::memory_order_release);
    return;
  }
  health.running.store(true, std::memory_order_release);

  constexpr std::size_t kChunkFrames = 256;
  float tmpFloat[kChunkFrames * 16]{};

  HANDLE waits[2] = {ev, stop};
  for (;;) {
    const DWORD w = WaitForMultipleObjects(2, waits, FALSE, 2000);
    if (w == WAIT_OBJECT_0 + 1 || w == WAIT_FAILED) {
      break;
    }
    if (w == WAIT_TIMEOUT) {
      continue;
    }

    UINT32 padding = 0;
    hr = client->GetCurrentPadding(&padding);
    if (FAILED(hr)) {
      health.lastHr.store(hr, std::memory_order_relaxed);
      health.deviceLost.store(true, std::memory_order_release);
      break;
    }

    const UINT32 frames = bufferFrames > padding ? (bufferFrames - padding) : 0;
    if (frames == 0) {
      continue;
    }

    BYTE* data = nullptr;
    hr = render->GetBuffer(frames, &data);
    if (FAILED(hr) || !data) {
      health.lastHr.store(FAILED(hr) ? hr : E_FAIL, std::memory_order_relaxed);
      health.deviceLost.store(true, std::memory_order_release);
      break;
    }

    if (sampleFmt == SampleFormat::Float32 || channels > 16) {
      pull(ctx, reinterpret_cast<float*>(data), frames);
    } else {
      std::size_t pos = 0;
      while (pos < frames) {
        const std::uint32_t todo =
            static_cast<std::uint32_t>(std::min<std::size_t>(kChunkFrames, frames - pos));
        pull(ctx, tmpFloat, todo);
        const std::size_t samples = static_cast<std::size_t>(todo) * channels;
        if (sampleFmt == SampleFormat::Pcm16) {
          auto* dst = reinterpret_cast<std::int16_t*>(data) + pos * channels;
          for (std::size_t i = 0; i < samples; ++i) {
            const float c = std::clamp(tmpFloat[i], -1.0f, 1.0f);
            dst[i] = static_cast<std::int16_t>(std::lrint(c * 32767.0f));
          }
        } else if (sampleFmt == SampleFormat::Pcm24) {
          BYTE* dst = data + pos * channels * 3;
          for (std::size_t i = 0; i < samples; ++i) {
            const float c = std::clamp(tmpFloat[i], -1.0f, 1.0f);
            const std::int32_t v = static_cast<std::int32_t>(std::llround(c * 8388607.0));
            dst[i * 3 + 0] = static_cast<BYTE>(v & 0xFF);
            dst[i * 3 + 1] = static_cast<BYTE>((v >> 8) & 0xFF);
            dst[i * 3 + 2] = static_cast<BYTE>((v >> 16) & 0xFF);
          }
        } else {
          auto* dst = reinterpret_cast<std::int32_t*>(data) + pos * channels;
          for (std::size_t i = 0; i < samples; ++i) {
            const float c = std::clamp(tmpFloat[i], -1.0f, 1.0f);
            dst[i] = static_cast<std::int32_t>(std::llround(c * 2147483647.0));
          }
        }
        pos += todo;
      }
    }
    render->ReleaseBuffer(frames, 0);
  }

  health.running.store(false, std::memory_order_release);
  client->Stop();
}

inline void RenderLoop(IAudioClient* client, IAudioRenderClient* render, HANDLE ev, HANDLE stop,
                       UINT32 bufferFrames, PullFn pull, void* ctx, StreamHealth& health) {
  RenderLoopWithFormat(client, render, ev, stop, bufferFrames, pull, ctx, health,
                       SampleFormat::Float32, 2);
}

}  // namespace banix::wasapi
