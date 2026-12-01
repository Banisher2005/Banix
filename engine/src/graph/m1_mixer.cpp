#include "banix/graph/m1_mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace banix::graph {

M1Mixer::InputChannel::InputChannel(const MixerInputSpec& spec, double outRate,
                                    std::size_t maxOutBlockFrames)
    : ring(spec.ring),
      channels(std::max<std::uint32_t>(1, spec.channels)),
      drift(spec.targetFillFrames, 500.0),
      resampler(spec.sampleRate, outRate, channels, maxOutBlockFrames, 500.0),
      scratch(maxOutBlockFrames * channels, 0.0f),
      active(spec.active) {}

M1Mixer::M1Mixer(const MixerInputSpec& micSpec, const MixerInputSpec& appSpec, double outRate,
                 std::uint32_t outChannels, std::size_t maxOutBlockFrames,
                 rt::SpscFrameRing* wavTapRing)
    : outChannels_(std::max<std::uint32_t>(1, outChannels)),
      maxOutBlockFrames_(std::max<std::size_t>(1, maxOutBlockFrames)),
      inputs_{InputChannel(micSpec, outRate, maxOutBlockFrames_),
              InputChannel(appSpec, outRate, maxOutBlockFrames_)},
      wavTapRing_(wavTapRing) {}

bool M1Mixer::valid() const noexcept {
  return inputs_[0].resampler.valid() && inputs_[1].resampler.valid();
}

void M1Mixer::pullCallback(void* ctx, float* out, std::uint32_t frames) noexcept {
  if (ctx) {
    static_cast<M1Mixer*>(ctx)->pull(out, frames);
  } else if (out && frames > 0) {
    std::memset(out, 0, frames * 2 * sizeof(float));
  }
}

float M1Mixer::softLimit(float x) noexcept {
  constexpr float kKnee = 0.85f;
  constexpr float kHeadroom = 1.0f - kKnee;
  const float ax = std::abs(x);
  if (ax <= kKnee) {
    return x;
  }
  const float limited = kKnee + kHeadroom * std::tanh((ax - kKnee) / kHeadroom);
  return std::copysign(limited, x);
}

float M1Mixer::sampleForChannel(const float* buf, std::size_t frame, std::uint32_t srcCh,
                                std::uint32_t dstCh) noexcept {
  if (srcCh == 1) {
    return buf[frame];
  }
  if (dstCh < srcCh) {
    return buf[frame * srcCh + dstCh];
  }
  return buf[frame * srcCh];
}

void M1Mixer::pull(float* out, std::uint32_t frames) noexcept {
  if (!out || frames == 0) {
    return;
  }

  std::uint32_t offset = 0;
  float maxOutPeak = 0.0f;

  while (offset < frames) {
    const std::size_t block =
        std::min<std::size_t>(maxOutBlockFrames_, static_cast<std::size_t>(frames - offset));
    float* dst = out + static_cast<std::size_t>(offset) * outChannels_;

    float gains[2]{};
    bool hasSignal[2]{};

    for (std::size_t i = 0; i < 2; ++i) {
      auto& in = inputs_[i];
      const bool active = in.active.load(std::memory_order_acquire) && in.ring != nullptr;
      const bool muted = in.muted.load(std::memory_order_relaxed);
      gains[i] = muted ? 0.0f : in.gainLinear.load(std::memory_order_relaxed);

      if (active) {
        const double fill = static_cast<double>(in.ring->sizeFrames() +
                                                in.resampler.pendingInputFrames());
        const double factor = in.drift.update(fill);
        in.lastDriftPpm.store(in.drift.lastDeviationPpm(), std::memory_order_relaxed);
        in.resampler.processFromRing(*in.ring, in.scratch.data(), block, factor);
        hasSignal[i] = true;

        float peak = 0.0f;
        const std::size_t totalSamples = block * in.channels;
        for (std::size_t s = 0; s < totalSamples; ++s) {
          peak = std::max(peak, std::abs(in.scratch[s]));
        }
        in.peak.store(peak, std::memory_order_relaxed);
      } else {
        in.peak.store(0.0f, std::memory_order_relaxed);
      }
    }

    for (std::size_t f = 0; f < block; ++f) {
      for (std::uint32_t ch = 0; ch < outChannels_; ++ch) {
        float sum = 0.0f;
        if (hasSignal[0] && gains[0] != 0.0f) {
          sum += gains[0] * sampleForChannel(inputs_[0].scratch.data(), f, inputs_[0].channels, ch);
        }
        if (hasSignal[1] && gains[1] != 0.0f) {
          sum += gains[1] * sampleForChannel(inputs_[1].scratch.data(), f, inputs_[1].channels, ch);
        }
        const float limited = softLimit(sum);
        dst[f * outChannels_ + ch] = limited;
        maxOutPeak = std::max(maxOutPeak, std::abs(limited));
      }
    }

    if (wavTapRing_ && wavTapRing_->channels() == outChannels_) {
      wavTapRing_->write(dst, block);
    }

    offset += static_cast<std::uint32_t>(block);
  }

  outPeak_.store(maxOutPeak, std::memory_order_relaxed);
  callbacks_.fetch_add(1, std::memory_order_relaxed);
  totalOutFrames_.fetch_add(frames, std::memory_order_relaxed);
}

void M1Mixer::setGainDb(std::size_t inputIdx, float db) noexcept {
  if (inputIdx >= inputs_.size()) {
    return;
  }
  const float lin = (db <= -100.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
  inputs_[inputIdx].gainLinear.store(lin, std::memory_order_relaxed);
}

void M1Mixer::setMuted(std::size_t inputIdx, bool muted) noexcept {
  if (inputIdx < inputs_.size()) {
    inputs_[inputIdx].muted.store(muted, std::memory_order_relaxed);
  }
}

void M1Mixer::setActive(std::size_t inputIdx, bool active) noexcept {
  if (inputIdx < inputs_.size()) {
    inputs_[inputIdx].active.store(active, std::memory_order_release);
  }
}

float M1Mixer::inputPeak(std::size_t inputIdx) const noexcept {
  return inputIdx < inputs_.size() ? inputs_[inputIdx].peak.load(std::memory_order_relaxed) : 0.0f;
}

float M1Mixer::outputPeak() const noexcept { return outPeak_.load(std::memory_order_relaxed); }

std::uint64_t M1Mixer::resamplerUnderruns(std::size_t inputIdx) const noexcept {
  return inputIdx < inputs_.size() ? inputs_[inputIdx].resampler.underruns() : 0;
}

double M1Mixer::driftPpm(std::size_t inputIdx) const noexcept {
  return inputIdx < inputs_.size() ? inputs_[inputIdx].lastDriftPpm.load(std::memory_order_relaxed)
                                   : 0.0;
}

}  // namespace banix::graph
