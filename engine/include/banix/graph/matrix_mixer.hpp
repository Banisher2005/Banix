#pragma once

#include "banix/dsp/delay_line.hpp"
#include "banix/dsp/mic_chain.hpp"
#include "banix/dsp/resampler.hpp"
#include "banix/rt/drift_controller.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace banix::graph {

inline constexpr std::size_t kMaxSources = 12;
inline constexpr std::size_t kMaxBuses = 16;  // 0=A1, 1=A2, 2=B1 (Virtual Mic), 3=B2 (Stream), 4..15=A3..A14
inline constexpr std::size_t kBusB1 = 2;
inline constexpr std::size_t kMicSpectrumBands = 32;

inline constexpr bool isPhysicalBus(std::size_t bus) noexcept {
  return bus < kMaxBuses && bus != 2 && bus != 3;
}

enum class SourceRole : std::uint8_t {
  Mic = 0,
  System = 1,
  Game = 2,
  Chat = 3,
  Media = 4,
  Aux = 5,
  PinnedApp = 6,
  Soundboard = 7,
  App5 = 8,
  App6 = 9,
  App7 = 10,
  App8 = 11,
};

enum class BusRole : std::uint8_t {
  A1 = 0,   // Primary Headphones
  A2 = 1,   // Secondary Speakers
  B1 = 2,   // Virtual Mic (mix-minus: NEVER includes Chat)
  B2 = 3,   // Stream Mix
  A3 = 4,
  A4 = 5,
  A5 = 6,
  A6 = 7,
  A7 = 8,
  A8 = 9,
  A9 = 10,
  A10 = 11,
  A11 = 12,
  A12 = 13,
  A13 = 14,
  A14 = 15,
};

enum class RouteError : std::uint8_t {
  Ok = 0,
  InvalidSource,
  InvalidBus,
  MixMinusViolation,  // Pitfall P1: Chat -> B1 rejected
  CycleDetected,      // Pitfall P1: Routing cycle rejected
};

struct CrosspointState {
  bool enabled{false};
  float gainDb{0.0f};
  float gainLinear{1.0f};
};

struct SourceControl {
  SourceRole role{SourceRole::Aux};
  float gainDb{0.0f};
  float gainLinear{1.0f};
  bool muted{false};
  bool active{false};
};

struct BusControl {
  BusRole role{BusRole::A1};
  float gainDb{0.0f};
  float gainLinear{1.0f};
  bool muted{false};
  bool active{false};
  float delayMs{0.0f};
  std::int8_t mirrorSourceBus{-1};
  bool linkedToMaster{true};
};

// Immutable routing/parameter snapshot swapped atomically into the RT thread.
struct RoutingSnapshot {
  std::array<SourceControl, kMaxSources> sources{};
  std::array<BusControl, kMaxBuses> buses{};
  std::array<std::array<CrosspointState, kMaxBuses>, kMaxSources> matrix{};
  // Optional physical/virtual feedback links (e.g. bus b feeds back into source s externally)
  std::array<std::array<bool, kMaxSources>, kMaxBuses> busFeedsSource{};
  bool autoDuckEnabled{true};
  float autoDuckDb{-10.0f};
  float musicBalance{0.5f};  // 0.0 = more voice, 0.5 = balanced (0dB/0dB), 1.0 = more music
  float physicalMasterGainDb{0.0f};
  float physicalMasterGainLinear{1.0f};
  bool physicalMasterMuted{false};
};

// Command-layer validator and manager for RoutingSnapshot (non-RT).
class RoutingPolicy {
public:
  RoutingPolicy();

  RouteError setRoute(std::size_t src, std::size_t bus, float gainDb, bool enabled);
  RouteError setSourceGainDb(std::size_t src, float gainDb);
  RouteError setSourceMuted(std::size_t src, bool muted);
  RouteError setSourceActive(std::size_t src, bool active);
  RouteError setSourceRole(std::size_t src, SourceRole role);

  RouteError setBusGainDb(std::size_t bus, float gainDb);
  RouteError setBusMuted(std::size_t bus, bool muted);
  RouteError setBusActive(std::size_t bus, bool active);
  RouteError setBusDelayMs(std::size_t bus, float delayMs);
  RouteError setBusMirrorSource(std::size_t bus, std::int8_t mirrorSourceBus);
  RouteError setBusLinkedToMaster(std::size_t bus, bool linked);

  void setPhysicalMasterGainDb(float db) noexcept;
  void setPhysicalMasterMuted(bool muted) noexcept;

  void setAutoDucking(bool enabled, float depthDb = -10.0f) noexcept;
  void setMusicBalance(float balance) noexcept;

  // Declares an external loopback edge (bus b -> source s) for DAG cycle validation.
  RouteError setExternalFeedbackLink(std::size_t bus, std::size_t src, bool linked);

  const RoutingSnapshot& snapshot() const noexcept { return current_; }

  static float dbToLinear(float db) noexcept;

private:
  bool hasCycle(const RoutingSnapshot& candidate) const noexcept;

  RoutingSnapshot current_{};
};

struct MatrixSourceConfig {
  std::size_t index{0};
  SourceRole role{SourceRole::Aux};
  rt::SpscFrameRing* ring{nullptr};
  double sampleRate{48000.0};
  std::uint32_t channels{2};
  double targetFillFrames{960.0};
  bool active{false};
};

struct MatrixBusConfig {
  std::size_t index{0};
  BusRole role{BusRole::A1};
  rt::SpscFrameRing* outRing{nullptr};  // Optional secondary render ring written by mixer
  bool active{false};
};

struct MatrixMetersSnapshot {
  std::array<float, kMaxSources> sourcePeak{};
  std::array<float, kMaxSources> sourceRms{};
  std::array<float, kMaxBuses> busPeak{};
  std::array<float, kMaxBuses> busRms{};
  std::array<std::uint64_t, kMaxSources> sourceUnderruns{};
  std::array<double, kMaxSources> sourceDriftPpm{};
  float micRawLevel{0.0f};
  std::array<float, kMicSpectrumBands> micBands{};
  std::uint32_t busClipMask{0};
  float autoDuckGain{1.0f};
  std::uint64_t callbacks{0};
  std::uint64_t totalFrames{0};
};

// N-source x M-bus RT matrix mixer operating at 48 kHz stereo nominal engine format.
// Zero allocations and zero locks on processBlock().
class MatrixMixer {
public:
  MatrixMixer(double engineSampleRate, std::uint32_t engineChannels,
              std::size_t maxBlockFrames,
              const std::vector<MatrixSourceConfig>& sources,
              const std::vector<MatrixBusConfig>& buses);

  // Non-RT: atomically publishes a validated snapshot from RoutingPolicy.
  void publishRouting(const RoutingSnapshot& snapshot) noexcept;
  void setMicChainParams(const dsp::MicChainParams& params) noexcept;

  // Non-RT or pre-RT rebinding of a source/bus ring (only when RT stream is stopped).
  void bindSourceRing(std::size_t srcIdx, rt::SpscFrameRing* ring, double sampleRate,
                      std::uint32_t channels, double targetFillFrames);
  void bindBusOutRing(std::size_t busIdx, rt::SpscFrameRing* outRing);
  // Non-RT lock-free toggle for safely enabling/disabling RT writes into a pre-allocated bus outRing.
  // When disabling, waits for any in-flight RT write on that bus to finish before returning.
  void setBusOutRingEnabled(std::size_t busIdx, bool enabled) noexcept;

  // RT-safe: pulls all active sources, runs MicChain on Mic source, mixes N x M crosspoints,
  // applies per-bus DelayLine + master gain + PeakLimiter, updates meters, and writes any
  // configured bus outRings. If `directOutBus0` is non-null, writes bus 0 output directly to it.
  void processBlock(std::size_t frames, float* directOutBus0 = nullptr,
                    std::size_t directBusIdx = 0) noexcept;

  // Lock-free trigger to play a brief L->R stereo headphone verification tone on A1 (bus 0)
  // or a built-in stereo music clip into bus B1 (bus 2) for Setup Guide step verification.
  void triggerHeadphoneTestTone() noexcept;
  void triggerSetupMusicClip() noexcept;

  MatrixMetersSnapshot readMeters() const noexcept;
  float micVadProbability() const noexcept {
    return micChain_ ? micChain_->vadProbability() : 0.0f;
  }
  float micGateGain() const noexcept { return micGateGain_.load(std::memory_order_relaxed); }
  float micGrDb() const noexcept { return micGrDb_.load(std::memory_order_relaxed); }

private:
  struct SourceRuntime {
    rt::SpscFrameRing* ring{nullptr};
    std::uint32_t channels{2};
    std::unique_ptr<rt::DriftController> drift;
    std::unique_ptr<dsp::SoxrResampler> resampler;
    std::vector<float> scratch;
    std::atomic<float> peak{0.0f};
    std::atomic<float> rms{0.0f};
    std::atomic<double> driftPpm{0.0};
    std::atomic<std::uint64_t> underruns{0};
  };

  struct BusRuntime {
    rt::SpscFrameRing* outRing{nullptr};
    std::atomic<bool> outRingEnabled{false};
    std::atomic<bool> outRingWriting{false};
    dsp::DelayLine delay;
    dsp::PeakLimiter limiter;
    std::vector<float> preMixScratch;
    std::vector<float> scratch;
    std::atomic<float> peak{0.0f};
    std::atomic<float> rms{0.0f};
    std::size_t clipHoldFrames{0};
    std::atomic<bool> clipped{false};

    BusRuntime(double sampleRate, std::uint32_t channels, std::size_t maxBlockFrames);
  };

  static float sampleForChannel(const float* buf, std::size_t frame, std::uint32_t srcCh,
                                std::uint32_t dstCh) noexcept;

  double engineRate_;
  std::uint32_t engineChannels_;
  std::size_t maxBlockFrames_;

  std::unique_ptr<dsp::MicChain> micChain_;
  std::array<SourceRuntime, kMaxSources> sources_{};
  std::vector<std::unique_ptr<BusRuntime>> buses_;

  // Lock-free double-buffered snapshot exchange
  std::array<RoutingSnapshot, 2> snapshotSlots_{};
  std::atomic<std::uint32_t> publishedSlot_{0};

  std::atomic<std::uint64_t> callbacks_{0};
  std::atomic<std::uint64_t> totalFrames_{0};

  // Precomputed 32-band Goertzel resonators for real pre-DSP mic spectrum (RT-safe, 0 alloc).
  std::array<float, kMicSpectrumBands> goertzelCoeff_{};
  std::atomic<float> micRawLevel_{0.0f};
  std::atomic<float> micGateGain_{1.0f};
  std::atomic<float> micGrDb_{0.0f};
  std::array<std::atomic<float>, kMicSpectrumBands> micBands_{};

  // Auto-ducking ("Lower music when I talk") & built-in setup test tone generators (RT-safe, 0 alloc).
  float duckAttackCoef_{0.0f};
  float duckReleaseCoef_{0.0f};
  std::size_t duckHoldSamples_{0};
  std::size_t duckHoldRemaining_{0};
  float duckGain_{1.0f};
  std::vector<float> duckGainBuf_;
  std::atomic<float> autoDuckGain_{1.0f};

  std::atomic<std::uint64_t> hpToneRemaining_{0};
  std::uint64_t hpToneTotal_{0};
  double hpTonePhaseL_{0.0};
  double hpTonePhaseR_{0.0};

  std::atomic<std::uint64_t> musicClipRemaining_{0};
  std::uint64_t musicClipTotal_{0};
  double musicClipPhase1_{0.0};
  double musicClipPhase2_{0.0};
};

}  // namespace banix::graph
