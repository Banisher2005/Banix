#pragma once

#include "banix/dsp/mic_chain.hpp"
#include "banix/graph/matrix_mixer.hpp"
#include "banix/ipc/protocol.hpp"
#include "banix/platform/default_device_guard.hpp"
#include "banix/platform/policy_config.hpp"
#include "banix/platform/supervisor.hpp"
#include "banix/rt/spsc_ring.hpp"
#include "banix/wasapi/driver_endpoints.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace banix::runtime {

enum class SourceBindingKind {
  None = 0,
  CaptureDevice,
  LoopbackDevice,
  ProcessInclude,
  ProcessExclude,
  Synthetic,
};

struct SourceBinding {
  SourceBindingKind kind{SourceBindingKind::None};
  std::string deviceId;  // UTF-8 endpoint ID (or empty for default mic on src 0)
  std::uint32_t pid{0};
  std::string diagnostic;
  bool active{false};
};

// Classifies microphone capture initialization/runtime state into user-actionable categories.
std::string classifyMicStatus(long hr, const std::string& internalDiag, bool osMuted,
                              bool wrongDefaultVirtual) noexcept;

// Real-time multi-stream WASAPI audio engine backing banixd and E2E tests.
// Owns MatrixMixer, per-source capture/loopback/process-loopback streams,
// per-bus render streams (A1/A2/B1/B2), Supervisor churn recovery, and PolicyConfig.
class AudioEngine {
public:
  AudioEngine();
  ~AudioEngine();

  AudioEngine(const AudioEngine&) = delete;
  AudioEngine& operator=(const AudioEngine&) = delete;

  struct Options {
    bool synthetic{false};
    bool noDefaultAutoBind{false};
    std::filesystem::path crashBackupPath;
    // Optional external mutex (e.g., daemon routerMutex) acquired BEFORE internal engine mutex
    // whenever background Supervisor events mutate EngineStateModel.
    std::mutex* stateMutex{nullptr};
    // Optional notification invoked whenever EngineStateModel::stateGen increments asynchronously.
    std::function<void(std::uint64_t)> onStateGenChanged;
  };

  bool start(ipc::EngineStateModel& state, const Options& opts);
  void stop();

  void applyState(const graph::RoutingSnapshot& snap, const dsp::MicChainParams& mic);

  // Rebinds output bus b (0..15) to UTF-8 endpoint ID ("" or "none" detaches output stream).
  std::pair<bool, std::string> setBusDevice(std::size_t busIdx, const std::string& deviceIdUtf8);

  // Rebinds input source s (0..11) to a real WASAPI capture, render loopback, or process loopback stream.
  std::pair<bool, std::string> setSourceBinding(std::size_t srcIdx, const SourceBinding& binding);

  // Assigns running process PID to source channel (process loopback IncludeTree) and/or PolicyConfig.
  std::pair<bool, std::string> assignApp(std::uint32_t pid, std::size_t channel,
                                         const std::string& mode = "process_loopback");

  // Stops process loopback capture on source channel, clears appPids[channel], and marks inactive.
  bool unassignApp(std::size_t channel);

  // If B1 (bus 2) is unbound, attempts auto-binding to an installed virtual cable render endpoint.
  bool ensureVirtualMicReady();

  // Checks all assigned appPids and automatically unassigns any process that has exited.
  std::size_t pruneDeadAppPids();

  nlohmann::json listDevicesJson() const;
  nlohmann::json listSessionsJson() const;
  nlohmann::json engineTelemetryJson() const;

  std::pair<bool, std::string> enterBackToNormal();
  std::pair<bool, std::string> leaveBackToNormal();
  std::pair<bool, std::string> recheckMic();
  std::pair<bool, std::string> setDeviceOsVolume(const std::string& deviceId, bool applyVol,
                                                 float volume, bool applyMute, bool muted);
  std::pair<bool, std::string> playHeadphoneTestTone();
  nlohmann::json runSetupMusicTest();
  nlohmann::json checkCableStatusJson() const;

  graph::MatrixMetersSnapshot readMeters() const noexcept;
  float micVadProbability() const noexcept;
  float micGateGain() const noexcept;
  float micGrDb() const noexcept;
  bool micPrivacyDenied() const noexcept;
  std::uint64_t busRenderCallbacks(std::size_t busIdx) const noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace banix::runtime
