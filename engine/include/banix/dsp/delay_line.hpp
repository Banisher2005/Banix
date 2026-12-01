#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace banix::dsp {

// Pre-allocated per-bus circular delay line (0..maxDelayMs). RT-safe, zero allocations.
class DelayLine {
public:
  DelayLine(double sampleRate, std::uint32_t channels, float maxDelayMs = 250.0f)
      : sampleRate_(std::max(1000.0, sampleRate)),
        channels_(std::max<std::uint32_t>(1, channels)),
        maxDelayFrames_(static_cast<std::size_t>(
                            std::ceil(std::max(1.0f, maxDelayMs) * 0.001f *
                                      static_cast<float>(sampleRate_))) +
                        1),
        buffer_(maxDelayFrames_ * channels_, 0.0f) {}

  void setDelayMs(float delayMs) noexcept {
    const float clamped = std::clamp(delayMs, 0.0f, maxDelayMs());
    delayFrames_ = static_cast<std::size_t>(
        std::llround(static_cast<double>(clamped) * 0.001 * sampleRate_));
    if (delayFrames_ >= maxDelayFrames_) {
      delayFrames_ = maxDelayFrames_ - 1;
    }
  }

  float delayMs() const noexcept {
    return static_cast<float>(static_cast<double>(delayFrames_) * 1000.0 / sampleRate_);
  }

  float maxDelayMs() const noexcept {
    return static_cast<float>(static_cast<double>(maxDelayFrames_ - 1) * 1000.0 / sampleRate_);
  }

  void reset() noexcept {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    writePos_ = 0;
  }

  void process(float* interleaved, std::size_t frames) noexcept {
    if (!interleaved || frames == 0) {
      return;
    }
    const std::size_t delay = delayFrames_;
    for (std::size_t f = 0; f < frames; ++f) {
      const std::size_t readPos =
          (writePos_ + maxDelayFrames_ - delay) % maxDelayFrames_;
      for (std::uint32_t ch = 0; ch < channels_; ++ch) {
        const float in = interleaved[f * channels_ + ch];
        buffer_[writePos_ * channels_ + ch] = in;
        interleaved[f * channels_ + ch] = buffer_[readPos * channels_ + ch];
      }
      if (++writePos_ >= maxDelayFrames_) {
        writePos_ = 0;
      }
    }
  }

private:
  double sampleRate_;
  std::uint32_t channels_;
  std::size_t maxDelayFrames_;
  std::size_t delayFrames_{0};
  std::size_t writePos_{0};
  std::vector<float> buffer_;
};

}  // namespace banix::dsp
