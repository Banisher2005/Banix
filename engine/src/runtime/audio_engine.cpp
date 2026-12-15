#include "banix/runtime/audio_engine.hpp"

#include "banix/dsp/resampler.hpp"
#include "banix/ipc/file_logger.hpp"
#include "banix/rt/drift_controller.hpp"
#include "banix/rt/rt_guard.hpp"
#include "banix/wasapi/device_enum.hpp"
#include "banix/wasapi/process_loopback.hpp"
#include "banix/wasapi/session_enum.hpp"
#include "banix/wasapi/streams.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace banix::runtime {
namespace {

using Microsoft::WRL::ComPtr;

constexpr double kEngineRate = 48000.0;
constexpr std::uint32_t kEngineChannels = 2;
constexpr std::size_t kEngineBlockFrames = 480;
constexpr std::size_t kRingCapacityFrames = 16384;

std::wstring utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
  return out;
}

std::string wideToUtf8(const std::wstring& s) {
  if (s.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0,
                                    nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<std::size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n, nullptr,
                      nullptr);
  return out;
}

std::string formatHex(HRESULT hr) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(hr));
  return buf;
}

std::string findDefaultEndpointUtf8(wasapi::EndpointFlow flow) {
  for (const auto& ep : wasapi::enumerateActiveEndpoints(flow)) {
    if (ep.isDefaultConsole) return wideToUtf8(ep.id);
  }
  const auto all = wasapi::enumerateActiveEndpoints(flow);
  return all.empty() ? std::string{} : wideToUtf8(all.front().id);
}

struct SourceSlot {
  SourceBinding binding{};
  std::unique_ptr<rt::SpscFrameRing> ring;
  wasapi::StreamHealth health{};
  HANDLE stopEvent{nullptr};
  std::thread worker;
  std::uint32_t sampleRate{48000};
  std::uint32_t channels{2};
  wasapi::SampleFormat sampleFmt{wasapi::SampleFormat::Float32};
  bool running{false};
};

struct BusSlot {
  graph::MatrixMixer* mixerPtr{nullptr};
  std::size_t busIndex{0};
  std::string deviceId;
  std::unique_ptr<rt::SpscFrameRing> ring;
  std::unique_ptr<rt::DriftController> drift;
  std::unique_ptr<dsp::SoxrResampler> resampler;
  std::vector<float> resampOut;
  wasapi::StreamHealth health{};
  HANDLE stopEvent{nullptr};
  std::thread worker;
  std::uint32_t devSampleRate{48000};
  std::uint32_t devChannels{2};
  wasapi::SampleFormat devSampleFmt{wasapi::SampleFormat::Float32};
  bool active{false};
  bool directMaster{false};
  bool isBluetooth{false};
  std::atomic<std::uint64_t> callbacks{0};
};

}  // namespace

struct AudioEngine::Impl {
  std::mutex mutex;
  ipc::EngineStateModel* state{nullptr};
  Options opts{};

  std::unique_ptr<graph::MatrixMixer> mixer;
  std::array<SourceSlot, graph::kMaxSources> sources{};
  std::array<BusSlot, graph::kMaxBuses> buses{};

  std::array<std::uint32_t, graph::kMaxSources> appPids{};
  platform::PolicyConfig policyConfig;
  std::unique_ptr<platform::Supervisor> supervisor;
  std::unique_ptr<platform::DefaultDeviceGuard> defaultGuard;
  std::unique_ptr<platform::Win32DefaultDeviceBackend> defaultBackend;

  std::atomic<bool> started{false};
  std::atomic<bool> shuttingDown{false};
  std::atomic<bool> micPrivacyDenied{false};
  std::atomic<bool> standbyMode{false};
  std::string micStatus{"no_device"};
  std::string micStatusDetail;
  bool micOsMuted{false};
  std::string micDefaultName;
  std::array<SourceBinding, graph::kMaxSources> savedStandbySources{};
  std::array<std::string, graph::kMaxBuses> savedStandbyBuses{};

  static std::string toLowerAscii(std::string s) {
    for (char& c : s) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
  }

  static bool nameIndicatesBluetooth(const std::string& s) {
    if (s.empty()) return false;
    const std::string l = toLowerAscii(s);
    return l.find("bluetooth") != std::string::npos ||
           l.find("hands-free") != std::string::npos ||
           l.find("buds") != std::string::npos ||
           l.find("airpods") != std::string::npos ||
           l.find("bth") != std::string::npos;
  }

  static bool isVirtualCableEndpoint(const std::string& devId, wasapi::EndpointFlow flow) {
    if (devId.empty() || devId == "none") return false;
    const std::string l = toLowerAscii(devId);
    if (l.find("cable input") != std::string::npos || l.find("cable output") != std::string::npos ||
        l.find("vb-audio") != std::string::npos || l.find("banix mic") != std::string::npos) {
      return true;
    }
    if (const auto ep = wasapi::findEndpointByIdOrName(utf8ToWide(devId), flow)) {
      const std::string fn = toLowerAscii(wideToUtf8(ep->friendlyName));
      return fn.find("vb-audio") != std::string::npos ||
             fn.find("cable input") != std::string::npos ||
             fn.find("cable output") != std::string::npos ||
             fn.find("banix mic") != std::string::npos;
    }
    return false;
  }

  HANDLE fallbackStop{nullptr};
  std::thread fallbackThread;
  std::size_t activeMasterBus{graph::kMaxBuses};

  HANDLE synthStop{nullptr};
  std::thread synthThread;

  static void pullDirectMaster(void* ctx, float* out, std::uint32_t frames) noexcept {
    auto* slot = static_cast<BusSlot*>(ctx);
    slot->mixerPtr->processBlock(frames, out, slot->busIndex);
    slot->callbacks.fetch_add(1, std::memory_order_relaxed);
  }

  static void pullSlaveBus(void* ctx, float* out, std::uint32_t frames) noexcept {
    auto* slot = static_cast<BusSlot*>(ctx);
    if (!slot || !slot->ring || !slot->resampler || !slot->drift) {
      if (slot && out) {
        std::memset(out, 0, static_cast<std::size_t>(frames) * slot->devChannels * sizeof(float));
      }
      return;
    }
    const double fill =
        static_cast<double>(slot->ring->sizeFrames() + slot->resampler->pendingInputFrames());
    const double factor = slot->drift->update(fill);
    if (slot->devChannels == kEngineChannels) {
      slot->resampler->processFromRing(*slot->ring, out, frames, factor);
    } else {
      const std::size_t capFrames = slot->resampOut.size() / kEngineChannels;
      std::size_t done = 0;
      while (done < frames && capFrames > 0) {
        const std::size_t chunk = std::min<std::size_t>(capFrames, frames - done);
        slot->resampler->processFromRing(*slot->ring, slot->resampOut.data(), chunk, factor);
        if (slot->devChannels == 1) {
          for (std::size_t f = 0; f < chunk; ++f) {
            out[done + f] =
                0.5f * (slot->resampOut[f * 2] + slot->resampOut[f * 2 + 1]);
          }
        } else {
          for (std::size_t f = 0; f < chunk; ++f) {
            const std::size_t dstBase = (done + f) * slot->devChannels;
            out[dstBase] = slot->resampOut[f * 2];
            out[dstBase + 1] = slot->resampOut[f * 2 + 1];
            for (std::uint32_t c = 2; c < slot->devChannels; ++c) {
              out[dstBase + c] = 0.0f;
            }
          }
        }
        done += chunk;
      }
    }
    slot->callbacks.fetch_add(1, std::memory_order_relaxed);
  }

  void stopFallbackPumpLocked() {
    if (fallbackStop) {
      SetEvent(fallbackStop);
    }
    if (fallbackThread.joinable()) {
      fallbackThread.join();
    }
    if (fallbackStop) {
      CloseHandle(fallbackStop);
      fallbackStop = nullptr;
    }
  }

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#  define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

  void ensureClockMasterLocked() {
    if (activeMasterBus < graph::kMaxBuses && buses[activeMasterBus].active &&
        buses[activeMasterBus].directMaster && buses[activeMasterBus].worker.joinable()) {
      stopFallbackPumpLocked();
      return;
    }
    activeMasterBus = graph::kMaxBuses;
    if (!fallbackThread.joinable() && !opts.synthetic) {
      fallbackStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      fallbackThread = std::thread([this]() {
        rt::RtThreadScope rtScope;
        std::vector<float> scratch(kEngineBlockFrames * kEngineChannels, 0.0f);

        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr,
                                              CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                              TIMER_ALL_ACCESS);
        if (!timer) {
          timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        }
        if (timer) {
          LARGE_INTEGER due{};
          due.QuadPart = -100000LL;  // 10 ms initial relative due time
          if (SetWaitableTimer(timer, &due, 10, nullptr, nullptr, FALSE)) {
            HANDLE waits[2] = {fallbackStop, timer};
            while (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
              mixer->processBlock(kEngineBlockFrames, scratch.data(), 0);
            }
            CancelWaitableTimer(timer);
            CloseHandle(timer);
            return;
          }
          CloseHandle(timer);
        }

        auto nextTick = std::chrono::steady_clock::now();
        while (WaitForSingleObject(fallbackStop, 0) == WAIT_TIMEOUT) {
          mixer->processBlock(kEngineBlockFrames, scratch.data(), 0);
          nextTick += std::chrono::milliseconds(10);
          std::this_thread::sleep_until(nextTick);
        }
      });
    }
  }

  void stopSourceLocked(std::size_t s) {
    if (s >= graph::kMaxSources) return;
    auto& slot = sources[s];
    if (state) {
      state->policy.setSourceActive(s, false);
      mixer->publishRouting(state->policy.snapshot());
    }
    if (slot.stopEvent) {
      SetEvent(slot.stopEvent);
    }
    if (slot.worker.joinable()) {
      slot.worker.join();
    }
    if (slot.stopEvent) {
      CloseHandle(slot.stopEvent);
      slot.stopEvent = nullptr;
    }
    slot.running = false;
  }

  std::size_t pruneDeadAppPidsLocked() {
    if (opts.synthetic) return 0;
    std::size_t pruned = 0;
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      const std::uint32_t pid = appPids[s];
      if (pid == 0) continue;

      bool dead = false;
      HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!hProc) {
        const DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER || err == ERROR_NOT_FOUND) {
          dead = true;
        }
      } else {
        DWORD exitCode = 0;
        if (GetExitCodeProcess(hProc, &exitCode) && exitCode != STILL_ACTIVE) {
          dead = true;
        }
        CloseHandle(hProc);
      }

      if (dead) {
        ipc::FileLogger::instance().info(
            "engine", "Pruned dead app pid=" + std::to_string(pid) + " from source " +
                          std::to_string(s));
        stopSourceLocked(s);
        sources[s].binding = SourceBinding{};
        appPids[s] = 0;
        if (state) {
          state->policy.setRoute(s, graph::kBusB1, 0.0f, false);
          state->assignedApps[s] = {};
          ++state->stateGen;
          if (mixer) {
            mixer->publishRouting(state->policy.snapshot());
          }
        }
        ++pruned;
      }
    }
    return pruned;
  }

  void stopBusLocked(std::size_t b) {
    if (b >= graph::kMaxBuses) return;
    auto& slot = buses[b];
    if (mixer) {
      mixer->setBusOutRingEnabled(b, false);
    }
    if (slot.stopEvent) {
      SetEvent(slot.stopEvent);
    }
    if (slot.worker.joinable()) {
      slot.worker.join();
    }
    if (slot.stopEvent) {
      CloseHandle(slot.stopEvent);
      slot.stopEvent = nullptr;
    }
    slot.active = false;
    slot.directMaster = false;
    slot.isBluetooth = false;
    if (activeMasterBus == b) {
      activeMasterBus = graph::kMaxBuses;
    }
  }

  void promoteReplacementMasterLocked() {
    if (activeMasterBus < graph::kMaxBuses) return;
    auto canBeMaster = [&](std::size_t k) {
      return buses[k].active && !buses[k].deviceId.empty() && buses[k].deviceId != "none" &&
             buses[k].devSampleRate == static_cast<std::uint32_t>(kEngineRate) &&
             buses[k].devChannels == kEngineChannels &&
             buses[k].devSampleFmt == wasapi::SampleFormat::Float32 &&
             !buses[k].isBluetooth;
    };
    // ADR-3 Priority 1: B1 (Virtual Mic CABLE Input / Banix Mic Feed)
    if (canBeMaster(graph::kBusB1)) {
      const std::string devId = buses[graph::kBusB1].deviceId;
      startBusLocked(graph::kBusB1, devId);
      return;
    }
    // ADR-3 Priority 2: Wired non-Bluetooth physical bus (prefer A1 = bus 0, then lowest wired bus)
    for (std::size_t k = 0; k < graph::kMaxBuses; ++k) {
      if (k == graph::kBusB1) continue;
      if (canBeMaster(k)) {
        const std::string devId = buses[k].deviceId;
        startBusLocked(k, devId);
        return;
      }
    }
    // ADR-3 Priority 3: High-res 10 ms waitable timer fallback
    ensureClockMasterLocked();
  }

  std::pair<bool, std::string> startBusLocked(std::size_t b, const std::string& deviceId) {
    if (isVirtualCableEndpoint(deviceId, wasapi::EndpointFlow::Render)) {
      for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
        const bool routedToBus =
            (b == graph::kBusB1) || (state && state->policy.snapshot().matrix[s][b].enabled);
        if (routedToBus && sources[s].binding.kind == SourceBindingKind::CaptureDevice &&
            sources[s].running &&
            isVirtualCableEndpoint(sources[s].binding.deviceId, wasapi::EndpointFlow::Capture)) {
          ipc::FileLogger::instance().warn("engine",
                                           "Blocked virtual cable feedback loop on bus " +
                                               std::to_string(b));
          return {false, "loop_detected"};
        }
      }
    }

    const bool wasMaster = (activeMasterBus == b);
    stopBusLocked(b);
    auto& slot = buses[b];
    slot.mixerPtr = mixer.get();
    slot.busIndex = b;
    slot.deviceId = deviceId;
    if (state) {
      state->busDevices[b] = deviceId;
    }

    if (deviceId.empty() || deviceId == "none") {
      if (state) {
        state->policy.setBusActive(b, false);
        mixer->publishRouting(state->policy.snapshot());
      }
      if (wasMaster || activeMasterBus >= graph::kMaxBuses) {
        promoteReplacementMasterLocked();
      }
      return {true, ""};
    }

    wasapi::ComThreadScope com;
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
        !enumerator) {
      if (wasMaster || activeMasterBus >= graph::kMaxBuses) promoteReplacementMasterLocked();
      return {false, "mmdevice_enum_failed"};
    }

    ComPtr<IMMDevice> dev;
    std::optional<wasapi::EndpointInfo> resolvedEp;
    HRESULT hr = enumerator->GetDevice(utf8ToWide(deviceId).c_str(), &dev);
    if (FAILED(hr) || !dev) {
      resolvedEp = wasapi::findEndpointByIdOrName(utf8ToWide(deviceId), wasapi::EndpointFlow::Render);
      if (resolvedEp) {
        slot.deviceId = wideToUtf8(resolvedEp->id);
        if (state) state->busDevices[b] = slot.deviceId;
        hr = enumerator->GetDevice(resolvedEp->id.c_str(), &dev);
      }
    } else {
      resolvedEp =
          wasapi::findEndpointByIdOrName(utf8ToWide(slot.deviceId), wasapi::EndpointFlow::Render);
    }
    if (FAILED(hr) || !dev) {
      ipc::FileLogger::instance().warn("engine", "Bus " + std::to_string(b) +
                                                     " device not found: " + deviceId);
      if (wasMaster || activeMasterBus >= graph::kMaxBuses) promoteReplacementMasterLocked();
      return {false, "bus_device_not_found"};
    }

    bool busIsBt = nameIndicatesBluetooth(slot.deviceId);
    if (resolvedEp) {
      busIsBt = busIsBt || resolvedEp->isBluetooth ||
                nameIndicatesBluetooth(wideToUtf8(resolvedEp->friendlyName));
    }
    slot.isBluetooth = busIsBt;

    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ComPtr<IAudioClient> client;
    WAVEFORMATEX* mixFmt = nullptr;
    UINT32 bufFrames = 0, periodFrames = 0;

    hr = wasapi::InitLowLatencyShared(dev.Get(), false, ev, client, &mixFmt, bufFrames, periodFrames);
    ComPtr<IAudioRenderClient> renderClient;
    if (SUCCEEDED(hr) && client) {
      hr = client->GetService(__uuidof(IAudioRenderClient),
                              reinterpret_cast<void**>(renderClient.GetAddressOf()));
    }
    if (FAILED(hr) || !mixFmt || !renderClient) {
      if (mixFmt) CoTaskMemFree(mixFmt);
      if (ev) CloseHandle(ev);
      if (stopEv) CloseHandle(stopEv);
      ipc::FileLogger::instance().warn("engine", "Bus " + std::to_string(b) +
                                                     " render init failed hr=" + formatHex(hr));
      if (wasMaster || activeMasterBus >= graph::kMaxBuses) promoteReplacementMasterLocked();
      return {false, "bus_device_init_failed"};
    }

    slot.devSampleRate = mixFmt->nSamplesPerSec;
    slot.devChannels = mixFmt->nChannels;
    slot.devSampleFmt = wasapi::detectSampleFormat(mixFmt);
    CoTaskMemFree(mixFmt);

    const bool canDirect =
        (slot.devSampleRate == static_cast<std::uint32_t>(kEngineRate) &&
         slot.devChannels == kEngineChannels &&
         slot.devSampleFmt == wasapi::SampleFormat::Float32 &&
         !slot.isBluetooth);
    // ADR-3 Clock Master Priority:
    // 1) B1 (Virtual Mic CABLE Input / Banix Mic Feed) — crystal 48 kHz clock, zero output resampling
    // 2) Wired non-Bluetooth physical bus (preferring A1 = bus 0 when B1 is not master)
    // 3) High-res 10 ms waitable timer fallback
    const bool useDirectMaster =
        canDirect &&
        (activeMasterBus >= graph::kMaxBuses ||
         (b == graph::kBusB1 && activeMasterBus != graph::kBusB1) ||
         (b == 0 && activeMasterBus != graph::kBusB1 && activeMasterBus != 0));

    std::size_t demotedOldMaster = graph::kMaxBuses;
    std::string demotedOldDev;
    if (useDirectMaster) {
      if (activeMasterBus < graph::kMaxBuses && activeMasterBus != b) {
        demotedOldMaster = activeMasterBus;
        demotedOldDev = buses[demotedOldMaster].deviceId;
        stopBusLocked(demotedOldMaster);
      }
      stopFallbackPumpLocked();
      activeMasterBus = b;
    }

    slot.health.deviceLost.store(false, std::memory_order_relaxed);
    slot.health.running.store(false, std::memory_order_relaxed);
    slot.health.lastHr.store(S_OK, std::memory_order_relaxed);
    slot.stopEvent = stopEv;
    slot.active = true;
    slot.directMaster = useDirectMaster;

    if (!useDirectMaster) {
      // Ring is pre-allocated once in start() and permanently bound; outRingEnabled is already false
      // and quiesced by stopBusLocked(b), so resetting and pre-filling here is race-free.
      if (mixer) {
        mixer->setBusOutRingEnabled(b, false);
      }
      slot.ring->reset();
      // 30 ms (3x 10 ms) buffer headroom prevents beat-phase underruns when master runs 512f (10.67 ms) vs 480f slave.
      const double targetFill = std::max(1440.0, static_cast<double>(periodFrames) * 3.0);
      slot.drift = std::make_unique<rt::DriftController>(targetFill, 500.0);
      slot.resampler = std::make_unique<dsp::SoxrResampler>(
          kEngineRate, static_cast<double>(slot.devSampleRate), kEngineChannels,
          std::max<std::size_t>(2048, bufFrames + 256), 500.0);
      slot.resampOut.assign(std::max<std::size_t>(4096, bufFrames + 512) * kEngineChannels, 0.0f);
      slot.ring->writeSilence(static_cast<std::size_t>(targetFill));
    } else if (mixer) {
      mixer->setBusOutRingEnabled(b, false);
    }

    if (state) {
      state->policy.setBusActive(b, true);
      mixer->publishRouting(state->policy.snapshot());
    }

    const auto sampleFmt = slot.devSampleFmt;
    const auto devCh = slot.devChannels;
    slot.worker = std::thread(
        [this, b, client, renderClient, ev, stopEv, bufFrames, useDirectMaster, sampleFmt,
         devCh]() mutable {
          if (useDirectMaster) {
            wasapi::RenderLoopWithFormat(client.Get(), renderClient.Get(), ev, stopEv, bufFrames,
                                         &Impl::pullDirectMaster, &buses[b], buses[b].health,
                                         sampleFmt, devCh);
          } else {
            wasapi::RenderLoopWithFormat(client.Get(), renderClient.Get(), ev, stopEv, bufFrames,
                                         &Impl::pullSlaveBus, &buses[b], buses[b].health, sampleFmt,
                                         devCh);
          }
          CloseHandle(ev);
          client.Reset();
          renderClient.Reset();
        });

    if (!useDirectMaster && mixer) {
      mixer->setBusOutRingEnabled(b, true);
    }

    if (b == graph::kBusB1) {
      // Keep VB-Cable / Banix virtual mic feed at clean unity 100% unmuted so Discord AGC never boosts noise floor.
      wasapi::setEndpointOsVolume(utf8ToWide(slot.deviceId), 1.0f, true, true, false);
    }

    ipc::FileLogger::instance().info(
        "engine", "Started bus " + std::to_string(b) + " dev=" + slot.deviceId + " rate=" +
                      std::to_string(slot.devSampleRate) + " ch=" +
                      std::to_string(slot.devChannels) + " period=" +
                      std::to_string(periodFrames) + " bt=" + (slot.isBluetooth ? "1" : "0") +
                      " directMaster=" + (useDirectMaster ? "1" : "0"));

    ensureClockMasterLocked();
    if (demotedOldMaster < graph::kMaxBuses && !demotedOldDev.empty()) {
      startBusLocked(demotedOldMaster, demotedOldDev);
    }
    return {true, ""};
  }

  std::pair<bool, std::string> startSourceLocked(std::size_t s, const SourceBinding& binding) {
    stopSourceLocked(s);
    auto& slot = sources[s];
    slot.binding = binding;
    slot.binding.active = false;
    slot.binding.diagnostic.clear();

    if (binding.kind == SourceBindingKind::None || binding.kind == SourceBindingKind::Synthetic) {
      return {true, ""};
    }

    wasapi::ComThreadScope com;
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev || !stopEv) {
      if (ev) CloseHandle(ev);
      if (stopEv) CloseHandle(stopEv);
      return {false, "event_create_failed"};
    }

    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capClient;
    std::uint32_t sr = 48000;
    std::uint32_t ch = 2;
    wasapi::SampleFormat sampleFmt = wasapi::SampleFormat::Float32;
    std::uint32_t periodFrames = 480;
    bool epIsBluetooth = false;
    std::wstring resolvedWideId;

    if (binding.kind == SourceBindingKind::ProcessInclude ||
        binding.kind == SourceBindingKind::ProcessExclude) {
      const auto mode = (binding.kind == SourceBindingKind::ProcessInclude)
                            ? wasapi::ProcessLoopbackMode::IncludeTree
                            : wasapi::ProcessLoopbackMode::ExcludeTree;
      const auto pl = wasapi::initProcessLoopback(binding.pid, mode, ev, 48000, 2);
      if (FAILED(pl.hr) || !pl.client || !pl.captureClient) {
        CloseHandle(ev);
        CloseHandle(stopEv);
        slot.binding.diagnostic = pl.diagnostic;
        ipc::FileLogger::instance().warn("engine", "Source " + std::to_string(s) +
                                                       " process loopback failed: " + pl.diagnostic);
        return {false, pl.diagnostic};
      }
      client = pl.client;
      capClient = pl.captureClient;
      sr = pl.sampleRate;
      ch = pl.channels;
      periodFrames = pl.bufferFrames > 0 ? pl.bufferFrames : 480;
    } else {
      const bool loopback = (binding.kind == SourceBindingKind::LoopbackDevice);
      const wasapi::EndpointFlow flow =
          loopback ? wasapi::EndpointFlow::Render : wasapi::EndpointFlow::Capture;

      std::string resolvedId = binding.deviceId;
      if (resolvedId.empty()) {
        resolvedId = findDefaultEndpointUtf8(flow);
      }
      if (resolvedId.empty()) {
        CloseHandle(ev);
        CloseHandle(stopEv);
        slot.binding.diagnostic = "no_endpoint_found";
        if (s == 0) {
          micStatus = classifyMicStatus(HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "no_endpoint_found", false, false);
          micStatusDetail = "No microphone detected";
        }
        return {false, "no_endpoint_found"};
      }

      // Guard against VB-Cable / Banix virtual mic feedback loops onto any virtual-cable output bus
      if (!loopback && isVirtualCableEndpoint(resolvedId, wasapi::EndpointFlow::Capture)) {
        bool wouldLoop = false;
        for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
          if (!buses[b].active ||
              !isVirtualCableEndpoint(buses[b].deviceId, wasapi::EndpointFlow::Render)) {
            continue;
          }
          const bool routed = state && state->policy.snapshot().matrix[s][b].enabled;
          if ((b == graph::kBusB1 && (s == 0 || routed)) || routed) {
            wouldLoop = true;
            break;
          }
        }
        if (wouldLoop) {
          CloseHandle(ev);
          CloseHandle(stopEv);
          slot.binding.diagnostic = "loop_detected";
          if (s == 0) {
            micStatus = "wrong_default";
            micStatusDetail = "Microphone was pointed at VB-Cable Output, which would loop into itself";
          }
          return {false, "loop_detected"};
        }
      }

      ComPtr<IMMDeviceEnumerator> enumerator;
      ComPtr<IMMDevice> dev;
      HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator),
                                    reinterpret_cast<void**>(enumerator.GetAddressOf()));
      if (SUCCEEDED(hr) && enumerator) {
        hr = enumerator->GetDevice(utf8ToWide(resolvedId).c_str(), &dev);
        if (FAILED(hr) || !dev) {
          if (auto ep = wasapi::findEndpointByIdOrName(utf8ToWide(resolvedId), flow)) {
            resolvedId = wideToUtf8(ep->id);
            epIsBluetooth = ep->isBluetooth;
            if (s == 0) micDefaultName = wideToUtf8(ep->friendlyName);
            hr = enumerator->GetDevice(ep->id.c_str(), &dev);
          }
        } else if (auto ep = wasapi::findEndpointByIdOrName(utf8ToWide(resolvedId), flow)) {
          epIsBluetooth = ep->isBluetooth;
          if (s == 0) micDefaultName = wideToUtf8(ep->friendlyName);
        }
      }
      if (FAILED(hr) || !dev) {
        CloseHandle(ev);
        CloseHandle(stopEv);
        slot.binding.diagnostic = "device_not_found";
        if (s == 0) {
          micStatus = classifyMicStatus(hr, "device_not_found", false, false);
          micStatusDetail = "Selected microphone could not be opened";
        }
        return {false, "device_not_found"};
      }

      WAVEFORMATEX* mixFmt = nullptr;
      UINT32 bufFrames = 0;
      hr = wasapi::InitLowLatencyShared(dev.Get(), loopback, ev, client, &mixFmt, bufFrames,
                                        periodFrames);
      if (SUCCEEDED(hr) && client) {
        hr = client->GetService(__uuidof(IAudioCaptureClient),
                                reinterpret_cast<void**>(capClient.GetAddressOf()));
      }
      if (FAILED(hr) || !mixFmt || !capClient) {
        if (mixFmt) CoTaskMemFree(mixFmt);
        CloseHandle(ev);
        CloseHandle(stopEv);
        if (s == 0) {
          micPrivacyDenied.store(hr == E_ACCESSDENIED, std::memory_order_release);
          micStatus = classifyMicStatus(hr, hr == E_ACCESSDENIED ? "mic_access_denied" : "init_failed", false, false);
          if (micStatus == "access_denied") {
            micStatusDetail = "Windows is blocking your microphone";
          } else if (micStatus == "in_use") {
            micStatusDetail = "Another app is using your microphone";
          } else {
            micStatusDetail = "Microphone failed to initialize (" + formatHex(hr) + ")";
          }
          slot.binding.diagnostic = (hr == E_ACCESSDENIED) ? "mic_access_denied" : ("init_failed_" + formatHex(hr));
        } else {
          slot.binding.diagnostic = "init_failed_" + formatHex(hr);
        }
        ipc::FileLogger::instance().warn("engine", "Source " + std::to_string(s) +
                                                       " capture init failed hr=" + formatHex(hr));
        return {false, slot.binding.diagnostic};
      }
      resolvedWideId = utf8ToWide(resolvedId);
      if (s == 0) {
        micPrivacyDenied.store(false, std::memory_order_release);
        bool osMuted = false;
        float scalar = 1.0f;
        wasapi::queryEndpointOsMuted(resolvedWideId, osMuted, scalar);
        micOsMuted = osMuted;
        const bool wrongVirtual = isVirtualCableEndpoint(resolvedId, wasapi::EndpointFlow::Capture);
        micStatus = classifyMicStatus(S_OK, "", osMuted, wrongVirtual);
        micStatusDetail = osMuted ? "Microphone is muted in Windows Sound settings"
                                  : (wrongVirtual ? "Microphone is set to VB-Cable Output" : "");
      }
      slot.binding.deviceId = resolvedId;
      if (state) state->sourceDevices[s] = resolvedId;
      sr = mixFmt->nSamplesPerSec;
      ch = mixFmt->nChannels;
      sampleFmt = wasapi::detectSampleFormat(mixFmt);
      CoTaskMemFree(mixFmt);
    }

    // Temporarily pause master pump ONLY after capture init succeeded, strictly while rebinding slot.ring
    const std::size_t savedMaster = activeMasterBus;
    const std::string savedMasterDev =
        (savedMaster < graph::kMaxBuses && buses[savedMaster].active) ? buses[savedMaster].deviceId
                                                                      : std::string{};
    if (savedMaster < graph::kMaxBuses && buses[savedMaster].directMaster) {
      stopBusLocked(savedMaster);
    } else {
      stopFallbackPumpLocked();
    }

    slot.sampleRate = sr;
    slot.channels = ch;
    slot.sampleFmt = sampleFmt;
    slot.ring = std::make_unique<rt::SpscFrameRing>(ch, kRingCapacityFrames);
    double targetFill = 0.0;
    if (binding.kind == SourceBindingKind::ProcessInclude) {
      // Generous ~45 ms jitter headroom so Spotify/YouTube packets never underrun under game GPU/CPU load.
      targetFill = std::max(
          0.045 * static_cast<double>(sr),
          static_cast<double>(periodFrames) * 2.5);
    } else {
      const double msJitter = epIsBluetooth ? 0.040 : 0.030;
      targetFill = std::max(
          msJitter * static_cast<double>(sr),
          static_cast<double>(periodFrames) * 3.0);
    }
    slot.ring->writeSilence(static_cast<std::size_t>(targetFill));
    mixer->bindSourceRing(s, slot.ring.get(), static_cast<double>(sr), ch, targetFill);

    if (savedMaster < graph::kMaxBuses && !savedMasterDev.empty() && savedMasterDev != "none") {
      startBusLocked(savedMaster, savedMasterDev);
    } else {
      promoteReplacementMasterLocked();
    }

    slot.health.deviceLost.store(false, std::memory_order_relaxed);
    slot.health.running.store(false, std::memory_order_relaxed);
    slot.health.lastHr.store(S_OK, std::memory_order_relaxed);
    slot.stopEvent = stopEv;
    slot.binding.active = true;
    slot.running = true;

    if (state) {
      state->policy.setSourceActive(s, true);
      mixer->publishRouting(state->policy.snapshot());
    }

    slot.worker = std::thread([this, s, client, capClient, ev, stopEv, ch, sampleFmt]() mutable {
      wasapi::CaptureLoopWithFormat(client.Get(), capClient.Get(), ev, stopEv, ch, *sources[s].ring,
                                    sources[s].health, sampleFmt);
      CloseHandle(ev);
      client.Reset();
      capClient.Reset();
    });

    ipc::FileLogger::instance().info(
        "engine", "Started source " + std::to_string(s) + " kind=" +
                      std::to_string(static_cast<int>(binding.kind)) + " rate=" +
                      std::to_string(sr) + " ch=" + std::to_string(ch));

    return {true, ""};
  }
};

AudioEngine::AudioEngine() : impl_(std::make_unique<Impl>()) {}
AudioEngine::~AudioEngine() { stop(); }

bool AudioEngine::start(ipc::EngineStateModel& state, const Options& opts) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->started.load()) return true;

  impl_->state = &state;
  impl_->opts = opts;
  impl_->shuttingDown.store(false, std::memory_order_release);

  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    impl_->sources[s].ring = std::make_unique<rt::SpscFrameRing>(
        s == 0 ? 1u : kEngineChannels, kRingCapacityFrames);
  }
  for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
    impl_->buses[b].ring = std::make_unique<rt::SpscFrameRing>(kEngineChannels, kRingCapacityFrames);
  }

  std::vector<graph::MatrixSourceConfig> srcCfg{
      {0, graph::SourceRole::Mic, impl_->sources[0].ring.get(), kEngineRate, 1, 960.0, opts.synthetic},
      {1, graph::SourceRole::System, impl_->sources[1].ring.get(), kEngineRate, 2, 960.0, false},
      {2, graph::SourceRole::Game, impl_->sources[2].ring.get(), kEngineRate, 2, 960.0, opts.synthetic},
  };
  std::vector<graph::MatrixBusConfig> busCfg;
  busCfg.reserve(graph::kMaxBuses);
  for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
    busCfg.push_back(graph::MatrixBusConfig{
        b, static_cast<graph::BusRole>(b), impl_->buses[b].ring.get(),
        b == 0 || b == graph::kBusB1});
  }

  impl_->mixer = std::make_unique<graph::MatrixMixer>(kEngineRate, kEngineChannels,
                                                      kEngineBlockFrames, srcCfg, busCfg);
  for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
    impl_->mixer->setBusOutRingEnabled(b, opts.synthetic && b == graph::kBusB1);
  }

  if (opts.synthetic) {
    state.policy.setSourceActive(0, true);
    state.policy.setSourceActive(2, true);
  } else {
    // Prevent acoustic mic feedback and doubled desktop sound out-of-the-box on physical speakers
    state.policy.setRoute(0, 0, 0.0f, false);
    state.policy.setRoute(1, 0, 0.0f, false);
  }
  impl_->mixer->publishRouting(state.policy.snapshot());
  impl_->mixer->setMicChainParams(state.micChain);

  if (!opts.crashBackupPath.empty()) {
    impl_->defaultBackend = std::make_unique<platform::Win32DefaultDeviceBackend>();
    platform::DefaultDeviceGuard::recoverFromCrashBackup(*impl_->defaultBackend,
                                                         opts.crashBackupPath);
    if (!opts.synthetic) {
      platform::DefaultDeviceGuard::snapshotDefaultsIfMissing(*impl_->defaultBackend,
                                                              opts.crashBackupPath);
    }
  }

  impl_->supervisor = std::make_unique<platform::Supervisor>();
  impl_->supervisor->start([this](const platform::SupervisorEvent& ev) {
    ipc::FileLogger::instance().info(
        "supervisor", "Event kind=" + std::to_string(static_cast<int>(ev.kind)) +
                          " dev=" + wideToUtf8(ev.deviceId));
    if (impl_->shuttingDown.load(std::memory_order_acquire) || impl_->opts.synthetic) return;
    if (ev.kind == platform::SupervisorEventKind::DeviceAdded ||
        ev.kind == platform::SupervisorEventKind::DeviceStateChanged ||
        ev.kind == platform::SupervisorEventKind::PowerResume) {
      std::lock_guard<std::mutex> lk(impl_->mutex);
      for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
        if (impl_->sources[s].health.deviceLost.load() &&
            impl_->sources[s].binding.kind != SourceBindingKind::None) {
          ipc::FileLogger::instance().info("supervisor",
                                           "Rebuilding source " + std::to_string(s));
          impl_->startSourceLocked(s, impl_->sources[s].binding);
        }
      }
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        if (impl_->buses[b].health.deviceLost.load() && !impl_->buses[b].deviceId.empty() &&
            impl_->buses[b].deviceId != "none") {
          ipc::FileLogger::instance().info("supervisor",
                                           "Rebuilding bus " + std::to_string(b));
          impl_->startBusLocked(b, impl_->buses[b].deviceId);
        }
      }
    }
  });

  if (opts.synthetic) {
    impl_->synthStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->synthThread = std::thread([this]() {
      std::vector<float> micBuf(kEngineBlockFrames, 0.0f);
      std::vector<float> gameBuf(kEngineBlockFrames * 2, 0.0f);
      std::vector<float> a1Out(kEngineBlockFrames * 2, 0.0f);
      double p0 = 0.0, p1 = 0.0;
      const double dp0 = 2.0 * 3.14159265358979323846 * 440.0 / 48000.0;
      const double dp1 = 2.0 * 3.14159265358979323846 * 1000.0 / 48000.0;
      while (WaitForSingleObject(impl_->synthStop, 0) == WAIT_TIMEOUT) {
        for (std::size_t i = 0; i < kEngineBlockFrames; ++i) {
          micBuf[i] = static_cast<float>(0.25 * std::sin(p0));
          const float g = static_cast<float>(0.35 * std::sin(p1));
          gameBuf[i * 2] = g;
          gameBuf[i * 2 + 1] = g;
          p0 += dp0;
          p1 += dp1;
        }
        impl_->sources[0].ring->write(micBuf.data(), kEngineBlockFrames);
        impl_->sources[2].ring->write(gameBuf.data(), kEngineBlockFrames);
        impl_->mixer->processBlock(kEngineBlockFrames, a1Out.data(), 0);
        impl_->buses[2].ring->discard(kEngineBlockFrames);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
    });
  } else if (!opts.noDefaultAutoBind) {
    // Wire real WASAPI endpoints safely across all configured buses 0..kMaxBuses-1
    std::string a1Dev = state.busDevices[0];
    if (a1Dev.empty()) {
      a1Dev = findDefaultEndpointUtf8(wasapi::EndpointFlow::Render);
    }

    std::string b1Dev = state.busDevices[graph::kBusB1];
    if (b1Dev.empty()) {
      const auto cables = wasapi::discoverSystemDriverCables();
      if (!cables.micFeedRenderId.empty()) {
        b1Dev = wideToUtf8(cables.micFeedRenderId);
      } else if (!cables.compatibleCableRenderId.empty()) {
        b1Dev = wideToUtf8(cables.compatibleCableRenderId);
      }
    }

    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      std::string dev;
      if (b == 0) {
        dev = a1Dev;
      } else if (b == graph::kBusB1) {
        dev = b1Dev;
      } else {
        dev = state.busDevices[b];
      }
      if (!dev.empty() && dev != "none") {
        impl_->startBusLocked(b, dev);
      }
    }

    // Bind Source 0 (Mic) to default console capture (checks E_ACCESSDENIED gracefully)
    SourceBinding micBind{};
    micBind.kind = SourceBindingKind::CaptureDevice;
    micBind.deviceId = findDefaultEndpointUtf8(wasapi::EndpointFlow::Capture);
    if (!micBind.deviceId.empty()) {
      impl_->startSourceLocked(0, micBind);
    }

    // Bind Source 1 (System) to Process Loopback ExcludeTree of banixd when supported
    if (wasapi::isProcessLoopbackOsSupported()) {
      SourceBinding sysBind{};
      sysBind.kind = SourceBindingKind::ProcessExclude;
      sysBind.pid = 0;
      impl_->startSourceLocked(1, sysBind);
    }

    impl_->ensureClockMasterLocked();
  } else {
    impl_->ensureClockMasterLocked();
  }

  impl_->started.store(true, std::memory_order_release);
  return true;
}

void AudioEngine::stop() {
  std::unique_ptr<platform::Supervisor> sup;
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->started.exchange(false)) return;
    impl_->shuttingDown.store(true, std::memory_order_release);

    if (impl_->synthStop) {
      SetEvent(impl_->synthStop);
    }
    if (impl_->synthThread.joinable()) {
      impl_->synthThread.join();
    }
    if (impl_->synthStop) {
      CloseHandle(impl_->synthStop);
      impl_->synthStop = nullptr;
    }

    impl_->stopFallbackPumpLocked();
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      impl_->stopSourceLocked(s);
    }
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      impl_->stopBusLocked(b);
    }
    sup = std::move(impl_->supervisor);
  }
  if (sup) {
    sup->stop();
  }
}

void AudioEngine::applyState(const graph::RoutingSnapshot& snap, const dsp::MicChainParams& mic) {
  if (!impl_->mixer) return;
  impl_->mixer->publishRouting(snap);
  impl_->mixer->setMicChainParams(mic);

  // Ensure System (1) ProcessExclude(banixd) capture is running whenever any active bus routes it.
  if (!impl_->opts.synthetic && !impl_->standbyMode.load(std::memory_order_acquire) &&
      impl_->started.load(std::memory_order_acquire)) {
    constexpr std::size_t kSysIdx = static_cast<std::size_t>(graph::SourceRole::System);
    bool needsSystem = false;
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      if (!snap.buses[b].active) continue;
      if (snap.matrix[kSysIdx][b].enabled) {
        needsSystem = true;
        break;
      }
      const std::int8_t m = snap.buses[b].mirrorSourceBus;
      if (m >= 0 && static_cast<std::size_t>(m) < graph::kMaxBuses &&
          snap.matrix[kSysIdx][static_cast<std::size_t>(m)].enabled) {
        needsSystem = true;
        break;
      }
    }
    if (needsSystem) {
      std::lock_guard<std::mutex> lock(impl_->mutex);
      if (!impl_->sources[kSysIdx].running && wasapi::isProcessLoopbackOsSupported()) {
        SourceBinding sysBind{};
        sysBind.kind = SourceBindingKind::ProcessExclude;
        sysBind.pid = 0;
        impl_->startSourceLocked(kSysIdx, sysBind);
      }
    }
  }
}

std::pair<bool, std::string> AudioEngine::setBusDevice(std::size_t busIdx,
                                                       const std::string& deviceIdUtf8) {
  if (busIdx >= graph::kMaxBuses) return {false, "invalid_bus"};
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->opts.synthetic) {
    if (impl_->state) impl_->state->busDevices[busIdx] = deviceIdUtf8;
    return {true, ""};
  }
  return impl_->startBusLocked(busIdx, deviceIdUtf8);
}

std::pair<bool, std::string> AudioEngine::setSourceBinding(std::size_t srcIdx,
                                                           const SourceBinding& binding) {
  if (srcIdx >= graph::kMaxSources) return {false, "invalid_source"};
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->opts.synthetic) return {true, ""};
  return impl_->startSourceLocked(srcIdx, binding);
}

std::pair<bool, std::string> AudioEngine::assignApp(std::uint32_t pid, std::size_t channel,
                                                    const std::string& mode) {
  if (channel >= graph::kMaxSources) return {false, "invalid_channel"};
  std::lock_guard<std::mutex> lock(impl_->mutex);

  if (mode == "policy_config") {
    if (!impl_->policyConfig.available()) {
      return {false, impl_->policyConfig.status().reason};
    }
    std::string devUtf8;
    if (impl_->state) {
      const auto& snap = impl_->state->policy.snapshot();
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        if (snap.matrix[channel][b].enabled && !impl_->state->busDevices[b].empty() &&
            impl_->state->busDevices[b] != "none") {
          devUtf8 = impl_->state->busDevices[b];
          break;
        }
      }
      if (devUtf8.empty() && !impl_->state->busDevices[0].empty() &&
          impl_->state->busDevices[0] != "none") {
        devUtf8 = impl_->state->busDevices[0];
      }
    }
    if (devUtf8.empty()) {
      devUtf8 = findDefaultEndpointUtf8(wasapi::EndpointFlow::Render);
    }
    if (devUtf8.empty()) {
      return {false, "no_render_endpoint"};
    }
    const HRESULT hr = impl_->policyConfig.setPersistedRenderEndpoint(pid, utf8ToWide(devUtf8));
    if (SUCCEEDED(hr)) {
      impl_->appPids[channel] = pid;
      return {true, ""};
    }
    return {false, "policy_config_failed_" + formatHex(hr)};
  }

  if (impl_->opts.synthetic) {
    impl_->appPids[channel] = pid;
    if (impl_->state) {
      impl_->state->policy.setSourceActive(channel, true);
      if (impl_->mixer) {
        impl_->mixer->publishRouting(impl_->state->policy.snapshot());
      }
    }
    return {true, ""};
  }

  // Default: capture that process tree cleanly onto Banix mixer strip `channel`
  SourceBinding b{};
  b.kind = SourceBindingKind::ProcessInclude;
  b.pid = pid;
  const auto res = impl_->startSourceLocked(channel, b);
  if (res.first) {
    impl_->appPids[channel] = pid;
  }
  return res;
}

bool AudioEngine::unassignApp(std::size_t channel) {
  if (channel >= graph::kMaxSources) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stopSourceLocked(channel);
  impl_->sources[channel].binding = SourceBinding{};
  impl_->appPids[channel] = 0;
  if (impl_->state) {
    impl_->state->assignedApps[channel] = {};
  }
  return true;
}

bool AudioEngine::ensureVirtualMicReady() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->opts.synthetic) {
    if (impl_->state) {
      impl_->state->policy.setBusActive(graph::kBusB1, true);
    }
    return true;
  }
  if (impl_->buses[graph::kBusB1].active && !impl_->buses[graph::kBusB1].deviceId.empty() &&
      impl_->buses[graph::kBusB1].deviceId != "none") {
    return true;
  }
  const auto cables = wasapi::discoverSystemDriverCables();
  std::string b1Dev;
  if (!cables.micFeedRenderId.empty()) {
    b1Dev = wideToUtf8(cables.micFeedRenderId);
  } else if (!cables.compatibleCableRenderId.empty()) {
    b1Dev = wideToUtf8(cables.compatibleCableRenderId);
  }
  if (b1Dev.empty()) {
    return false;
  }
  return impl_->startBusLocked(graph::kBusB1, b1Dev).first;
}

std::size_t AudioEngine::pruneDeadAppPids() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->pruneDeadAppPidsLocked();
}

nlohmann::json AudioEngine::listDevicesJson() const {
  nlohmann::json arr = nlohmann::json::array();
  for (const auto& ep : wasapi::enumerateActiveEndpoints()) {
    nlohmann::json item = {
        {"id", wideToUtf8(ep.id)},
        {"name", wideToUtf8(ep.friendlyName)},
        {"flow", ep.flow == wasapi::EndpointFlow::Render ? "render" : "capture"},
        {"sample_rate", ep.mixFormat.sampleRate},
        {"channels", ep.mixFormat.channels},
        {"device_sample_rate", ep.deviceSampleRate > 0 ? ep.deviceSampleRate : ep.mixFormat.sampleRate},
        {"device_channels", ep.deviceChannels > 0 ? ep.deviceChannels : ep.mixFormat.channels},
        {"device_bits", ep.deviceBitsPerSample > 0 ? ep.deviceBitsPerSample : ep.mixFormat.bitsPerSample},
        {"default_console", ep.isDefaultConsole},
        {"enhancements_known", ep.enhancementsKnown},
        {"enhancements_enabled", ep.enhancementsActive()},
        {"is_bluetooth", ep.isBluetooth},
        {"form_factor", ep.formFactor},
    };
    bool osMuted = false;
    float osScalar = 1.0f;
    if (wasapi::queryEndpointOsMuted(ep.id, osMuted, osScalar)) {
      item["os_volume"] = osScalar;
      item["os_muted"] = osMuted;
    }
    arr.push_back(std::move(item));
  }
  return arr;
}

nlohmann::json AudioEngine::listSessionsJson() const {
  nlohmann::json arr = nlohmann::json::array();
  const auto sessions = wasapi::enumerateAudioSessions();
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->pruneDeadAppPidsLocked();
  for (const auto& s : sessions) {
    int assignedCh = -1;
    for (std::size_t c = 0; c < graph::kMaxSources; ++c) {
      if (impl_->appPids[c] == s.pid && s.pid != 0) {
        assignedCh = static_cast<int>(c);
        break;
      }
    }
    arr.push_back({
        {"pid", s.pid},
        {"name", s.processName},
        {"display_name", s.displayName},
        {"endpoint_id", s.endpointId},
        {"active", s.active},
        {"channel", assignedCh},
    });
  }
  return arr;
}

nlohmann::json AudioEngine::engineTelemetryJson() const {
  std::string b1DevId;
  nlohmann::json srcArr = nlohmann::json::array();
  bool privDenied = false;
  std::string mStatus, mDetail, mName;
  bool mOsMuted = false;
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      srcArr.push_back({
          {"index", s},
          {"kind", static_cast<int>(impl_->sources[s].binding.kind)},
          {"device_id", impl_->sources[s].binding.deviceId},
          {"pid", impl_->sources[s].binding.pid},
          {"active", impl_->sources[s].binding.active},
          {"diagnostic", impl_->sources[s].binding.diagnostic},
          {"device_lost", impl_->sources[s].health.deviceLost.load()},
      });
    }
    b1DevId = impl_->buses[2].deviceId;
    privDenied = impl_->micPrivacyDenied.load(std::memory_order_acquire);
    mStatus = impl_->micStatus;
    mDetail = impl_->micStatusDetail;
    mOsMuted = impl_->micOsMuted;
    mName = impl_->micDefaultName;
  }
  const auto cables = wasapi::discoverSystemDriverCables();
  std::string driverMode = "no_driver";
  if (cables.mode == wasapi::DriverRoutingMode::BanixDriver) driverMode = "banix_driver";
  else if (cables.mode == wasapi::DriverRoutingMode::CompatibleCable) driverMode = "compatible_cable";
  nlohmann::json cableCheck = checkCableStatusJson();
  return {
      {"mic_privacy_denied", privDenied},
      {"mic_status", mStatus},
      {"mic_status_detail", mDetail},
      {"mic_os_muted", mOsMuted},
      {"mic_default_name", mName},
      {"driver_mode", driverMode},
      {"cable_check", std::move(cableCheck)},
      {"source_bindings", std::move(srcArr)},
  };
}

std::string classifyMicStatus(long hr, const std::string& internalDiag, bool osMuted,
                              bool wrongDefaultVirtual) noexcept {
  if (hr == E_ACCESSDENIED || internalDiag == "mic_access_denied") {
    return "access_denied";
  }
  if (hr == AUDCLNT_E_DEVICE_IN_USE || hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED) {
    return "in_use";
  }
  if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == AUDCLNT_E_DEVICE_INVALIDATED ||
      internalDiag == "no_endpoint_found" || internalDiag == "device_not_found") {
    return "no_device";
  }
  if (FAILED(hr) || !internalDiag.empty()) {
    return "no_device";
  }
  if (wrongDefaultVirtual) {
    return "wrong_default";
  }
  if (osMuted) {
    return "muted";
  }
  return "ok";
}

std::pair<bool, std::string> AudioEngine::enterBackToNormal() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->standbyMode.load()) {
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      impl_->savedStandbySources[s] = impl_->sources[s].binding;
    }
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      impl_->savedStandbyBuses[b] = impl_->buses[b].deviceId;
    }
  }
  impl_->standbyMode.store(true, std::memory_order_release);

  if (!impl_->opts.synthetic) {
    impl_->stopFallbackPumpLocked();
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      impl_->stopSourceLocked(s);
    }
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      impl_->stopBusLocked(b);
    }
    if (impl_->defaultBackend && !impl_->opts.crashBackupPath.empty()) {
      platform::DefaultDeviceGuard::restoreFromBackup(*impl_->defaultBackend,
                                                      impl_->opts.crashBackupPath, false);
    }
  }
  ipc::FileLogger::instance().info("engine", "Entered Back-to-Normal standby; streams stopped and Windows defaults restored");
  return {true, ""};
}

std::pair<bool, std::string> AudioEngine::leaveBackToNormal() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->standbyMode.store(false, std::memory_order_release);
  if (!impl_->opts.synthetic) {
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      if (!impl_->savedStandbyBuses[b].empty() && impl_->savedStandbyBuses[b] != "none") {
        impl_->startBusLocked(b, impl_->savedStandbyBuses[b]);
      }
    }
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      if (impl_->savedStandbySources[s].kind != SourceBindingKind::None) {
        impl_->startSourceLocked(s, impl_->savedStandbySources[s]);
      }
    }
    impl_->ensureClockMasterLocked();
  }
  ipc::FileLogger::instance().info("engine", "Left Back-to-Normal standby; Banix streams restored");
  return {true, ""};
}

std::pair<bool, std::string> AudioEngine::recheckMic() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->opts.synthetic || impl_->standbyMode.load()) {
    return {true, ""};
  }
  auto& micSlot = impl_->sources[0];
  if (micSlot.running && micSlot.binding.kind == SourceBindingKind::CaptureDevice &&
      !micSlot.binding.deviceId.empty()) {
    bool osMuted = false;
    float scalar = 1.0f;
    wasapi::queryEndpointOsMuted(utf8ToWide(micSlot.binding.deviceId), osMuted, scalar);
    impl_->micOsMuted = osMuted;
    const bool wrongVirtual = Impl::isVirtualCableEndpoint(micSlot.binding.deviceId,
                                                           wasapi::EndpointFlow::Capture);
    impl_->micStatus = classifyMicStatus(S_OK, "", osMuted, wrongVirtual);
    impl_->micStatusDetail = osMuted ? "Microphone is muted in Windows Sound settings"
                                     : (wrongVirtual ? "Microphone is set to VB-Cable Output" : "");
    return {true, ""};
  }
  SourceBinding retry = micSlot.binding;
  if (retry.kind == SourceBindingKind::None) {
    retry.kind = SourceBindingKind::CaptureDevice;
    retry.deviceId = findDefaultEndpointUtf8(wasapi::EndpointFlow::Capture);
  }
  if (retry.deviceId.empty()) {
    impl_->micStatus = "no_device";
    impl_->micStatusDetail = "No microphone detected";
    return {false, "no_endpoint_found"};
  }
  return impl_->startSourceLocked(0, retry);
}

std::pair<bool, std::string> AudioEngine::setDeviceOsVolume(const std::string& deviceId,
                                                            bool applyVol, float volume,
                                                            bool applyMute, bool muted) {
  if (deviceId.empty()) return {false, "invalid_device_id"};
  if (!applyVol && !applyMute) return {false, "invalid_args"};
  if (impl_->opts.synthetic) return {true, ""};
  const std::wstring targetId = utf8ToWide(deviceId);
  if (wasapi::setEndpointOsVolume(targetId, volume, applyVol, applyMute, muted)) {
    return {true, ""};
  }
  if (const auto ep = wasapi::findEndpointByIdOrName(targetId)) {
    if (wasapi::setEndpointOsVolume(ep->id, volume, applyVol, applyMute, muted)) {
      return {true, ""};
    }
  }
  return {false, "os_volume_set_failed"};
}

std::pair<bool, std::string> AudioEngine::playHeadphoneTestTone() {
  if (impl_->standbyMode.load()) {
    return {false, "engine_in_standby"};
  }
  if (!impl_->mixer) {
    return {false, "engine_not_started"};
  }
  impl_->mixer->triggerHeadphoneTestTone();
  return {true, ""};
}

nlohmann::json AudioEngine::checkCableStatusJson() const {
  const auto eps = wasapi::enumerateActiveEndpoints();
  bool hasInput = false;
  bool hasOutput = false;
  bool has16ch = false;
  std::uint32_t devRate = 0;
  std::uint16_t devCh = 0;
  std::uint16_t devBits = 0;
  bool enhEnabled = false;
  std::string inputId;
  std::string outputName;

  for (const auto& ep : eps) {
    const std::string nameL = Impl::toLowerAscii(wideToUtf8(ep.friendlyName));
    if (ep.flow == wasapi::EndpointFlow::Render) {
      if (nameL.find("16ch") != std::string::npos && nameL.find("cable") != std::string::npos) {
        has16ch = true;
      } else if (nameL.find("cable input") != std::string::npos ||
                 nameL.find("banix mic feed") != std::string::npos) {
        hasInput = true;
        inputId = wideToUtf8(ep.id);
        devRate = ep.deviceSampleRate > 0 ? ep.deviceSampleRate : ep.mixFormat.sampleRate;
        devCh = ep.deviceChannels > 0 ? ep.deviceChannels : ep.mixFormat.channels;
        devBits = ep.deviceBitsPerSample > 0 ? ep.deviceBitsPerSample : ep.mixFormat.bitsPerSample;
        enhEnabled = ep.enhancementsActive();
      }
    } else if (ep.flow == wasapi::EndpointFlow::Capture) {
      if (nameL.find("cable output") != std::string::npos ||
          (nameL.find("banix mic") != std::string::npos &&
           nameL.find("mic feed") == std::string::npos)) {
        hasOutput = true;
        outputName = wideToUtf8(ep.friendlyName);
      }
    }
  }

  std::string b1DevId;
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    b1DevId = impl_->buses[2].deviceId;
  }
  const std::string b1Lower = Impl::toLowerAscii(b1DevId);
  bool using16ch = (b1Lower.find("16ch") != std::string::npos);
  if (!using16ch && !b1DevId.empty()) {
    for (const auto& ep : eps) {
      if (ep.flow == wasapi::EndpointFlow::Render && wideToUtf8(ep.id) == b1DevId) {
        const std::string fn = Impl::toLowerAscii(wideToUtf8(ep.friendlyName));
        if (fn.find("16ch") != std::string::npos) using16ch = true;
      }
    }
  }

  const bool formatOk = (devCh == 2 && devRate == 48000 && (devBits == 24 || devBits == 32));
  return {
      {"has_cable_input", hasInput},
      {"has_cable_output", hasOutput},
      {"has_16ch_cable", has16ch},
      {"using_16ch_cable", using16ch},
      {"cable_input_id", inputId},
      {"cable_output_name", outputName},
      {"device_rate", devRate},
      {"device_channels", devCh},
      {"device_bits", devBits},
      {"enhancements_enabled", enhEnabled},
      {"format_ok", hasInput && formatOk && !enhEnabled && !using16ch},
  };
}

nlohmann::json AudioEngine::runSetupMusicTest() {
  if (!impl_->mixer || impl_->standbyMode.load()) {
    return {{"passed", false}, {"error", "engine_in_standby"}};
  }
  std::string b1Id;
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    b1Id = impl_->buses[2].deviceId;
  }
  if (impl_->opts.synthetic) {
    impl_->mixer->triggerSetupMusicClip();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const auto m = impl_->mixer->readMeters();
    return {
        {"passed", true},
        {"loopback_verified", false},
        {"clipped", (m.busClipMask & (1u << 2)) != 0},
        {"stereo_ok", true},
        {"rms_db", -18.0},
        {"detail", "Synthetic mode: internal music path verified"},
    };
  }
  if (b1Id.empty() || b1Id == "none") {
    return {{"passed", false}, {"error", "no_virtual_cable"}};
  }

  wasapi::ComThreadScope com;
  const auto ep = wasapi::findEndpointByIdOrName(utf8ToWide(b1Id), wasapi::EndpointFlow::Render);
  if (!ep) {
    return {{"passed", false}, {"error", "b1_endpoint_not_found"}};
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                   __uuidof(IMMDeviceEnumerator),
                   reinterpret_cast<void**>(enumerator.GetAddressOf()));
  ComPtr<IMMDevice> dev;
  if (!enumerator || FAILED(enumerator->GetDevice(ep->id.c_str(), &dev)) || !dev) {
    return {{"passed", false}, {"error", "b1_device_open_failed"}};
  }

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  ComPtr<IAudioClient> client;
  WAVEFORMATEX* mixFmt = nullptr;
  UINT32 bufFrames = 0, periodFrames = 0;
  HRESULT hr = wasapi::InitLowLatencyShared(dev.Get(), true, ev, client, &mixFmt, bufFrames,
                                            periodFrames);
  ComPtr<IAudioCaptureClient> cap;
  if (SUCCEEDED(hr) && client) {
    hr = client->GetService(__uuidof(IAudioCaptureClient),
                            reinterpret_cast<void**>(cap.GetAddressOf()));
  }
  if (FAILED(hr) || !mixFmt || !cap) {
    if (mixFmt) CoTaskMemFree(mixFmt);
    if (ev) CloseHandle(ev);
    if (stopEv) CloseHandle(stopEv);
    return {{"passed", false}, {"error", "loopback_init_failed"}};
  }

  const std::uint32_t ch = std::max<std::uint32_t>(1, mixFmt->nChannels);
  const auto fmt = wasapi::detectSampleFormat(mixFmt);
  CoTaskMemFree(mixFmt);

  rt::SpscFrameRing capRing(ch, 48000);
  wasapi::StreamHealth health;
  std::thread rec([&]() {
    wasapi::CaptureLoopWithFormat(client.Get(), cap.Get(), ev, stopEv, ch, capRing, health, fmt);
  });

  impl_->mixer->triggerSetupMusicClip();
  std::this_thread::sleep_for(std::chrono::milliseconds(650));
  SetEvent(stopEv);
  rec.join();
  CloseHandle(ev);
  CloseHandle(stopEv);

  std::vector<float> buf(4096 * ch);
  double sumL = 0.0, sumR = 0.0;
  float peak = 0.0f;
  std::size_t totalFrames = 0;
  for (;;) {
    const std::size_t got = capRing.read(buf.data(), 4096);
    if (got == 0) break;
    for (std::size_t f = 0; f < got; ++f) {
      const float l = buf[f * ch];
      const float r = (ch >= 2) ? buf[f * ch + 1] : l;
      peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
      sumL += static_cast<double>(l) * static_cast<double>(l);
      sumR += static_cast<double>(r) * static_cast<double>(r);
    }
    totalFrames += got;
  }
  const double denom = static_cast<double>(std::max<std::size_t>(1, totalFrames));
  const double rmsL = std::sqrt(sumL / denom);
  const double rmsR = std::sqrt(sumR / denom);
  const double rmsAvg = 0.5 * (rmsL + rmsR);
  const double rmsDb = (rmsAvg > 1e-6) ? (20.0 * std::log10(rmsAvg)) : -120.0;
  const bool clipped = (peak >= 0.99f);
  const bool stereoOk = (ch >= 2 && rmsL > 0.01 && rmsR > 0.01 && std::abs(rmsL - rmsR) > 0.001);
  const bool arrived = (rmsDb > -45.0);
  const bool passed = arrived && !clipped && stereoOk;

  std::string err;
  if (!arrived) err = "loopback_silence";
  else if (clipped) err = "clipping_detected";
  else if (!stereoOk) err = "stereo_channel_mismatch";

  return {
      {"passed", passed},
      {"error", err},
      {"loopback_verified", arrived},
      {"clipped", clipped},
      {"stereo_ok", stereoOk},
      {"peak", peak},
      {"rms_db", rmsDb},
      {"frames_captured", totalFrames},
  };
}

graph::MatrixMetersSnapshot AudioEngine::readMeters() const noexcept {
  return impl_->mixer ? impl_->mixer->readMeters() : graph::MatrixMetersSnapshot{};
}

float AudioEngine::micVadProbability() const noexcept {
  return impl_->mixer ? impl_->mixer->micVadProbability() : 0.0f;
}

float AudioEngine::micGateGain() const noexcept {
  return impl_->mixer ? impl_->mixer->micGateGain() : 1.0f;
}

float AudioEngine::micGrDb() const noexcept {
  return impl_->mixer ? impl_->mixer->micGrDb() : 0.0f;
}

bool AudioEngine::micPrivacyDenied() const noexcept {
  return impl_->micPrivacyDenied.load(std::memory_order_acquire);
}

std::uint64_t AudioEngine::busRenderCallbacks(std::size_t busIdx) const noexcept {
  return busIdx < graph::kMaxBuses
             ? impl_->buses[busIdx].callbacks.load(std::memory_order_relaxed)
             : 0u;
}

}  // namespace banix::runtime
