#pragma once

#include "banix/rt/spsc_ring.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

struct soxr;

namespace banix::dsp {

// Variable-rate resampler backed by dynamic libsoxr (SOXR_VR).
// All buffers and soxr state are allocated in the constructor; processFromRing() is RT-safe.
class SoxrResampler {
public:
  SoxrResampler(double inRate, double outRate, std::uint32_t channels,
                std::size_t maxOutBlockFrames, double maxSkewPpm = 500.0);
  ~SoxrResampler();

  SoxrResampler(const SoxrResampler&) = delete;
  SoxrResampler& operator=(const SoxrResampler&) = delete;

  // RT-safe: pulls from `ring`, slews io_ratio smoothly over `outFrames`, writes `outFrames`
  // interleaved float frames to `out`. Zero-fills smoothly via resampler on underrun.
  std::size_t processFromRing(rt::SpscFrameRing& ring, float* out, std::size_t outFrames,
                              double driftFactor) noexcept;

  bool valid() const noexcept { return soxr_ != nullptr; }
  double nominalRatio() const noexcept { return nominalRatio_; }
  std::uint32_t channels() const noexcept { return channels_; }
  std::size_t pendingInputFrames() const noexcept { return pendingCount_; }
  std::uint64_t underruns() const noexcept { return underruns_; }

private:
  double inRate_;
  double outRate_;
  double nominalRatio_;
  double minDrift_;
  double maxDrift_;
  std::uint32_t channels_;
  std::size_t maxOutBlockFrames_;
  std::size_t maxInFrames_;

  soxr* soxr_{nullptr};
  std::vector<float> inBuf_;
  std::vector<float> prewarmOut_;
  std::size_t pendingOffset_{0};
  std::size_t pendingCount_{0};
  std::uint64_t underruns_{0};
};

}  // namespace banix::dsp
