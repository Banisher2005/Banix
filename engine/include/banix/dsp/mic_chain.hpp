#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

struct BanixRnnoise;

namespace banix::dsp {

struct HpfParams {
  bool enabled{true};
  float cutoffHz{80.0f};
};

struct RnnoiseParams {
  bool enabled{true};
};

struct NoiseGateParams {
  bool enabled{true};
  float openThresholdDb{-45.0f};
  float closeThresholdDb{-50.0f};
  float attackMs{5.0f};
  float holdMs{60.0f};
  float releaseMs{120.0f};
  float floorDb{-60.0f};
};

struct CompressorParams {
  bool enabled{true};
  float thresholdDb{-18.0f};
  float ratio{3.0f};
  float attackMs{5.0f};
  float releaseMs{80.0f};
  float makeupDb{0.0f};
};

struct LimiterParams {
  bool enabled{true};
  float ceilingDb{-1.0f};
  float releaseMs{50.0f};
};

struct MicChainParams {
  HpfParams hpf{};
  RnnoiseParams rnnoise{};
  NoiseGateParams gate{};
  CompressorParams compressor{};
  LimiterParams limiter{};
};

// 2nd-order Butterworth high-pass filter (default 80 Hz). RT-safe, zero allocations.
class BiquadHpf {
public:
  BiquadHpf(double sampleRate, std::uint32_t channels, float cutoffHz = 80.0f);

  void configure(float cutoffHz, bool enabled) noexcept;
  void reset() noexcept;
  void process(float* interleaved, std::size_t frames) noexcept;

private:
  struct ChannelState {
    float z1{0.0f};
    float z2{0.0f};
  };

  double sampleRate_;
  std::uint32_t channels_;
  bool enabled_{true};
  float cutoffHz_{80.0f};
  float b0_{1.0f}, b1_{0.0f}, b2_{0.0f}, a1_{0.0f}, a2_{0.0f};
  std::vector<ChannelState> state_;
};

// RNNoise stage running strictly in 480-sample (10 ms @ 48 kHz) frames with pre-allocated staging.
class RnnoiseStage {
public:
  static constexpr std::size_t kFrameSize = 480;

  explicit RnnoiseStage(std::uint32_t channels, std::size_t maxBlockFrames = 2048);
  ~RnnoiseStage();

  RnnoiseStage(const RnnoiseStage&) = delete;
  RnnoiseStage& operator=(const RnnoiseStage&) = delete;

  void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
  bool enabled() const noexcept { return enabled_; }
  void reset() noexcept;

  // RT-safe: supports arbitrary `frames` without heap allocation.
  void process(float* interleaved, std::size_t frames) noexcept;

  float lastVadProb() const noexcept { return lastVad_.load(std::memory_order_relaxed); }

private:
  struct ChannelFifo {
    BanixRnnoise* state{nullptr};
    std::vector<float> inFifo;
    std::vector<float> outFifo;
    std::size_t inCount{0};
    std::size_t outRead{0};
    std::size_t outCount{0};
  };

  std::uint32_t channels_;
  bool enabled_{true};
  std::vector<ChannelFifo> channelsData_;
  std::array<float, kFrameSize> tmpIn_{};
  std::array<float, kFrameSize> tmpOut_{};
  std::atomic<float> lastVad_{0.0f};
};

// Smooth hysteresis noise gate. RT-safe.
class NoiseGate {
public:
  explicit NoiseGate(double sampleRate, std::uint32_t channels);

  void setParams(const NoiseGateParams& p) noexcept;
  void reset() noexcept;
  void process(float* interleaved, std::size_t frames) noexcept;
  float currentGain() const noexcept { return gain_; }

private:
  double sampleRate_;
  std::uint32_t channels_;
  NoiseGateParams params_{};
  float openThreshLin_{0.0056234f};
  float closeThreshLin_{0.0031623f};
  float floorLin_{0.001f};
  float attackCoef_{0.0f};
  float releaseCoef_{0.0f};
  std::size_t holdSamples_{0};
  std::size_t holdRemaining_{0};
  bool isOpen_{false};
  float env_{0.0f};
  float gain_{1.0f};
};

// Feed-forward peak/RMS compressor. RT-safe.
class Compressor {
public:
  explicit Compressor(double sampleRate, std::uint32_t channels);

  void setParams(const CompressorParams& p) noexcept;
  void reset() noexcept;
  void process(float* interleaved, std::size_t frames) noexcept;
  float lastGainReductionDb() const noexcept { return lastGrDb_; }

private:
  double sampleRate_;
  std::uint32_t channels_;
  CompressorParams params_{};
  float attackCoef_{0.0f};
  float releaseCoef_{0.0f};
  float makeupLin_{1.0f};
  float envDb_{-120.0f};
  float lastGrDb_{0.0f};
};

// Peak limiter with smooth release and hard safety ceiling. RT-safe.
class PeakLimiter {
public:
  explicit PeakLimiter(double sampleRate, std::uint32_t channels);

  void setParams(const LimiterParams& p) noexcept;
  void reset() noexcept;
  void process(float* interleaved, std::size_t frames) noexcept;

private:
  double sampleRate_;
  std::uint32_t channels_;
  LimiterParams params_{};
  float ceilingLin_{0.89125f};
  float releaseCoef_{0.0f};
  float gain_{1.0f};
};

// Complete ADR-9 Mic DSP chain: HPF (80 Hz) -> RNNoise -> Noise Gate -> Compressor -> Limiter.
class MicChain {
public:
  MicChain(double sampleRate, std::uint32_t channels, std::size_t maxBlockFrames = 2048);

  // Thread-safe parameter update via atomic slot (applied lock-free at start of process()).
  void setParams(const MicChainParams& params) noexcept;
  MicChainParams params() const noexcept;

  // RT-safe: zero allocations, zero locks.
  void process(float* interleaved, std::size_t frames) noexcept;

  float vadProbability() const noexcept { return rnnoise_.lastVadProb(); }
  float gateGain() const noexcept { return gate_.currentGain(); }
  float compressorGainReductionDb() const noexcept { return comp_.lastGainReductionDb(); }

private:
  void applyParams(const MicChainParams& p) noexcept;

  BiquadHpf hpf_;
  RnnoiseStage rnnoise_;
  NoiseGate gate_;
  Compressor comp_;
  PeakLimiter limiter_;

  // Lock-free double-buffered param snapshot for cross-thread updates
  std::array<MicChainParams, 2> paramSlots_{};
  std::atomic<std::uint32_t> activeSlot_{0};
  std::uint32_t appliedGeneration_{0};
  std::atomic<std::uint32_t> paramGeneration_{0};
};

}  // namespace banix::dsp
