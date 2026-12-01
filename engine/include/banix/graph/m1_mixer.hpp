#pragma once

#include "banix/dsp/resampler.hpp"
#include "banix/rt/drift_controller.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace banix::graph {

struct MixerInputSpec {
  rt::SpscFrameRing* ring{nullptr};
  double sampleRate{48000.0};
  std::uint32_t channels{2};
  double targetFillFrames{960.0};
  bool active{true};
};

// Milestone 1 2-input RT mixer: pulls from 2 SPSC rings via per-input DriftController +
// SoxrResampler, adapts channels, applies gain/mute, sums, soft-limits, and updates meters.
// Also optionally mirrors output to a non-blocking SPSC tap ring for offline WAV dumping.
class M1Mixer {
public:
  M1Mixer(const MixerInputSpec& micSpec, const MixerInputSpec& appSpec, double outRate,
          std::uint32_t outChannels, std::size_t maxOutBlockFrames,
          rt::SpscFrameRing* wavTapRing = nullptr);

  M1Mixer(const M1Mixer&) = delete;
  M1Mixer& operator=(const M1Mixer&) = delete;

  // RT callback target matching banix::wasapi::PullFn signature.
  static void pullCallback(void* ctx, float* out, std::uint32_t frames) noexcept;

  void pull(float* out, std::uint32_t frames) noexcept;

  // Thread-safe parameter updates (from CLI/supervisor thread).
  void setGainDb(std::size_t inputIdx, float db) noexcept;
  void setMuted(std::size_t inputIdx, bool muted) noexcept;
  void setActive(std::size_t inputIdx, bool active) noexcept;

  // Thread-safe telemetry (from CLI/supervisor thread).
  float inputPeak(std::size_t inputIdx) const noexcept;
  float outputPeak() const noexcept;
  std::uint64_t resamplerUnderruns(std::size_t inputIdx) const noexcept;
  double driftPpm(std::size_t inputIdx) const noexcept;
  std::uint64_t callbacks() const noexcept { return callbacks_.load(std::memory_order_relaxed); }
  std::uint64_t outputFrames() const noexcept {
    return totalOutFrames_.load(std::memory_order_relaxed);
  }
  bool valid() const noexcept;

private:
  struct InputChannel {
    rt::SpscFrameRing* ring{nullptr};
    std::uint32_t channels{2};
    rt::DriftController drift;
    dsp::SoxrResampler resampler;
    std::vector<float> scratch;
    std::atomic<float> gainLinear{1.0f};
    std::atomic<bool> muted{false};
    std::atomic<bool> active{true};
    std::atomic<float> peak{0.0f};
    std::atomic<double> lastDriftPpm{0.0};

    InputChannel(const MixerInputSpec& spec, double outRate, std::size_t maxOutBlockFrames);
  };

  static float softLimit(float x) noexcept;
  static float sampleForChannel(const float* buf, std::size_t frame, std::uint32_t srcCh,
                                std::uint32_t dstCh) noexcept;

  std::uint32_t outChannels_;
  std::size_t maxOutBlockFrames_;
  std::array<InputChannel, 2> inputs_;
  rt::SpscFrameRing* wavTapRing_{nullptr};

  std::atomic<float> outPeak_{0.0f};
  std::atomic<std::uint64_t> callbacks_{0};
  std::atomic<std::uint64_t> totalOutFrames_{0};
};

}  // namespace banix::graph
