#include "banix/dsp/mic_chain.hpp"

#include "banix_rnnoise.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace banix::dsp {
namespace {

constexpr double kPi = 3.14159265358979323846;

inline float dbToLin(float db) noexcept {
  return (db <= -120.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}

inline float linToDb(float lin) noexcept {
  return (lin <= 1e-6f) ? -120.0f : 20.0f * std::log10(lin);
}

inline float timeMsToCoef(float ms, double sampleRate) noexcept {
  const double sec = std::max(0.05, static_cast<double>(ms)) * 0.001;
  return static_cast<float>(std::exp(-1.0 / (sec * std::max(1.0, sampleRate))));
}

inline float undenormal(float x) noexcept { return (std::abs(x) < 1e-24f) ? 0.0f : x; }

}  // namespace

// ---- BiquadHpf ----

BiquadHpf::BiquadHpf(double sampleRate, std::uint32_t channels, float cutoffHz)
    : sampleRate_(std::max(1000.0, sampleRate)),
      channels_(std::max<std::uint32_t>(1, channels)),
      state_(channels_) {
  configure(cutoffHz, true);
}

void BiquadHpf::configure(float cutoffHz, bool enabled) noexcept {
  enabled_ = enabled;
  cutoffHz_ = std::clamp(cutoffHz, 10.0f, static_cast<float>(sampleRate_ * 0.45));
  const double w0 = 2.0 * kPi * static_cast<double>(cutoffHz_) / sampleRate_;
  const double cosW0 = std::cos(w0);
  const double alpha = std::sin(w0) / std::sqrt(2.0);
  const double a0 = 1.0 + alpha;

  b0_ = static_cast<float>(((1.0 + cosW0) * 0.5) / a0);
  b1_ = static_cast<float>(-(1.0 + cosW0) / a0);
  b2_ = static_cast<float>(((1.0 + cosW0) * 0.5) / a0);
  a1_ = static_cast<float>((-2.0 * cosW0) / a0);
  a2_ = static_cast<float>((1.0 - alpha) / a0);
}

void BiquadHpf::reset() noexcept {
  for (auto& s : state_) {
    s.z1 = 0.0f;
    s.z2 = 0.0f;
  }
}

void BiquadHpf::process(float* interleaved, std::size_t frames) noexcept {
  if (!enabled_ || !interleaved || frames == 0) {
    return;
  }
  for (std::size_t f = 0; f < frames; ++f) {
    for (std::uint32_t ch = 0; ch < channels_; ++ch) {
      auto& st = state_[ch];
      const float x = interleaved[f * channels_ + ch];
      const float y = b0_ * x + st.z1;
      st.z1 = undenormal(b1_ * x - a1_ * y + st.z2);
      st.z2 = undenormal(b2_ * x - a2_ * y);
      interleaved[f * channels_ + ch] = y;
    }
  }
}

// ---- RnnoiseStage ----

RnnoiseStage::RnnoiseStage(std::uint32_t channels, std::size_t maxBlockFrames)
    : channels_(std::max<std::uint32_t>(1, channels)), channelsData_(channels_) {
  const std::size_t cap = kFrameSize + std::max<std::size_t>(kFrameSize, maxBlockFrames) + 64;
  for (auto& ch : channelsData_) {
    ch.state = banix_rnnoise_create();
    ch.inFifo.assign(cap, 0.0f);
    ch.outFifo.assign(cap * 2, 0.0f);
  }
  reset();
}

RnnoiseStage::~RnnoiseStage() {
  for (auto& ch : channelsData_) {
    if (ch.state) {
      banix_rnnoise_destroy(ch.state);
      ch.state = nullptr;
    }
  }
}

void RnnoiseStage::reset() noexcept {
  for (auto& ch : channelsData_) {
    ch.inCount = 0;
    ch.outRead = 0;
    // Pre-fill 480 frames (10 ms) of zero latency buffer so arbitrary block sizes drain cleanly.
    std::fill_n(ch.outFifo.data(), kFrameSize, 0.0f);
    ch.outCount = kFrameSize;
  }
  lastVad_.store(0.0f, std::memory_order_relaxed);
}

void RnnoiseStage::process(float* interleaved, std::size_t frames) noexcept {
  if (!enabled_ || !interleaved || frames == 0) {
    return;
  }

  constexpr float kScaleTo16Bit = 32768.0f;
  constexpr float kScaleFrom16Bit = 1.0f / 32768.0f;
  float vadSum = 0.0f;
  std::uint32_t vadCount = 0;

  for (std::uint32_t c = 0; c < channels_; ++c) {
    auto& ch = channelsData_[c];
    std::size_t pos = 0;

    while (pos < frames) {
      const std::size_t space = ch.inFifo.size() - ch.inCount;
      const std::size_t take = std::min(frames - pos, space);

      for (std::size_t i = 0; i < take; ++i) {
        ch.inFifo[ch.inCount + i] = interleaved[(pos + i) * channels_ + c];
      }
      ch.inCount += take;

      while (ch.inCount >= kFrameSize) {
        for (std::size_t i = 0; i < kFrameSize; ++i) {
          tmpIn_[i] = ch.inFifo[i] * kScaleTo16Bit;
        }
        const float vad =
            ch.state ? banix_rnnoise_process_frame(ch.state, tmpOut_.data(), tmpIn_.data()) : 0.0f;
        vadSum += vad;
        ++vadCount;

        // Shift remaining input down (at most < 480 floats)
        const std::size_t remIn = ch.inCount - kFrameSize;
        if (remIn > 0) {
          std::memmove(ch.inFifo.data(), ch.inFifo.data() + kFrameSize, remIn * sizeof(float));
        }
        ch.inCount = remIn;

        // Compact outFifo if needed and append 480 denoised frames
        if (ch.outRead > 0 && ch.outRead + ch.outCount + kFrameSize > ch.outFifo.size()) {
          if (ch.outCount > 0) {
            std::memmove(ch.outFifo.data(), ch.outFifo.data() + ch.outRead,
                         ch.outCount * sizeof(float));
          }
          ch.outRead = 0;
        }
        if (ch.outCount + kFrameSize <= ch.outFifo.size()) {
          for (std::size_t i = 0; i < kFrameSize; ++i) {
            ch.outFifo[ch.outRead + ch.outCount + i] = tmpOut_[i] * kScaleFrom16Bit;
          }
          ch.outCount += kFrameSize;
        }
      }

      const std::size_t availOut = std::min(take, ch.outCount);
      for (std::size_t i = 0; i < availOut; ++i) {
        interleaved[(pos + i) * channels_ + c] = ch.outFifo[ch.outRead + i];
      }
      ch.outRead += availOut;
      ch.outCount -= availOut;
      if (ch.outCount == 0) {
        ch.outRead = 0;
      }
      for (std::size_t i = availOut; i < take; ++i) {
        interleaved[(pos + i) * channels_ + c] = 0.0f;
      }

      pos += take;
    }
  }

  if (vadCount > 0) {
    lastVad_.store(vadSum / static_cast<float>(vadCount), std::memory_order_relaxed);
  }
}

// ---- NoiseGate ----

NoiseGate::NoiseGate(double sampleRate, std::uint32_t channels)
    : sampleRate_(std::max(1000.0, sampleRate)),
      channels_(std::max<std::uint32_t>(1, channels)) {
  setParams(NoiseGateParams{});
}

void NoiseGate::setParams(const NoiseGateParams& p) noexcept {
  params_ = p;
  openThreshLin_ = dbToLin(p.openThresholdDb);
  closeThreshLin_ = dbToLin(std::min(p.closeThresholdDb, p.openThresholdDb));
  floorLin_ = dbToLin(p.floorDb);
  attackCoef_ = timeMsToCoef(p.attackMs, sampleRate_);
  releaseCoef_ = timeMsToCoef(p.releaseMs, sampleRate_);
  holdSamples_ =
      static_cast<std::size_t>(std::max(0.0f, p.holdMs) * 0.001f * static_cast<float>(sampleRate_));
}

void NoiseGate::reset() noexcept {
  env_ = 0.0f;
  gain_ = 1.0f;
  isOpen_ = false;
  holdRemaining_ = 0;
}

void NoiseGate::process(float* interleaved, std::size_t frames) noexcept {
  if (!params_.enabled || !interleaved || frames == 0) {
    gain_ = 1.0f;
    return;
  }

  for (std::size_t f = 0; f < frames; ++f) {
    float peak = 0.0f;
    for (std::uint32_t c = 0; c < channels_; ++c) {
      peak = std::max(peak, std::abs(interleaved[f * channels_ + c]));
    }

    const float envCoef = (peak > env_) ? attackCoef_ : releaseCoef_;
    env_ = undenormal(envCoef * env_ + (1.0f - envCoef) * peak);

    if (env_ >= openThreshLin_) {
      isOpen_ = true;
      holdRemaining_ = holdSamples_;
    } else if (isOpen_) {
      if (holdRemaining_ > 0) {
        --holdRemaining_;
      } else if (env_ < closeThreshLin_) {
        isOpen_ = false;
      }
    }

    const float targetGain = isOpen_ ? 1.0f : floorLin_;
    const float gCoef = (targetGain > gain_) ? attackCoef_ : releaseCoef_;
    gain_ = undenormal(gCoef * gain_ + (1.0f - gCoef) * targetGain);

    for (std::uint32_t c = 0; c < channels_; ++c) {
      interleaved[f * channels_ + c] *= gain_;
    }
  }
}

// ---- Compressor ----

Compressor::Compressor(double sampleRate, std::uint32_t channels)
    : sampleRate_(std::max(1000.0, sampleRate)),
      channels_(std::max<std::uint32_t>(1, channels)) {
  setParams(CompressorParams{});
}

void Compressor::setParams(const CompressorParams& p) noexcept {
  params_ = p;
  params_.ratio = std::max(1.0f, p.ratio);
  attackCoef_ = timeMsToCoef(p.attackMs, sampleRate_);
  releaseCoef_ = timeMsToCoef(p.releaseMs, sampleRate_);
  makeupLin_ = dbToLin(p.makeupDb);
}

void Compressor::reset() noexcept {
  envDb_ = -120.0f;
  lastGrDb_ = 0.0f;
}

void Compressor::process(float* interleaved, std::size_t frames) noexcept {
  if (!params_.enabled || !interleaved || frames == 0) {
    lastGrDb_ = 0.0f;
    return;
  }

  float maxGr = 0.0f;
  for (std::size_t f = 0; f < frames; ++f) {
    float peak = 0.0f;
    for (std::uint32_t c = 0; c < channels_; ++c) {
      peak = std::max(peak, std::abs(interleaved[f * channels_ + c]));
    }
    const float inDb = linToDb(peak);
    const float coef = (inDb > envDb_) ? attackCoef_ : releaseCoef_;
    envDb_ = coef * envDb_ + (1.0f - coef) * inDb;

    float grDb = 0.0f;
    if (envDb_ > params_.thresholdDb) {
      const float over = envDb_ - params_.thresholdDb;
      grDb = over * (1.0f - 1.0f / params_.ratio);
    }
    maxGr = std::max(maxGr, grDb);

    const float gain = dbToLin(-grDb) * makeupLin_;
    for (std::uint32_t c = 0; c < channels_; ++c) {
      interleaved[f * channels_ + c] *= gain;
    }
  }
  lastGrDb_ = maxGr;
}

// ---- PeakLimiter ----

PeakLimiter::PeakLimiter(double sampleRate, std::uint32_t channels)
    : sampleRate_(std::max(1000.0, sampleRate)),
      channels_(std::max<std::uint32_t>(1, channels)) {
  setParams(LimiterParams{});
}

void PeakLimiter::setParams(const LimiterParams& p) noexcept {
  params_ = p;
  ceilingLin_ = std::clamp(dbToLin(p.ceilingDb), 0.05f, 1.0f);
  // Smooth 70 ms minimum release prevents pumping/roughness on music & speech peaks.
  releaseCoef_ = timeMsToCoef(std::max(p.releaseMs, 70.0f), sampleRate_);
}

void PeakLimiter::reset() noexcept { gain_ = 1.0f; }

void PeakLimiter::process(float* interleaved, std::size_t frames) noexcept {
  if (!params_.enabled || !interleaved || frames == 0) {
    return;
  }

  // Creamy 2.5 dB C2-continuous soft-knee starting at ceiling - 2.5 dB paired with a
  // 70 ms smooth-release peak envelope limiter for over-ceiling surges (strictly <= ceilingLin_).
  constexpr float kSoftKneeStartRatio = 0.7498942f;  // 10^(-2.5 / 20)
  const float kneeLin = ceilingLin_ * kSoftKneeStartRatio;
  const float headroom = std::max(1e-5f, ceilingLin_ - kneeLin);

  for (std::size_t f = 0; f < frames; ++f) {
    float peak = 0.0f;
    for (std::uint32_t c = 0; c < channels_; ++c) {
      peak = std::max(peak, std::abs(interleaved[f * channels_ + c]));
    }

    const float targetGain = (peak > ceilingLin_) ? (ceilingLin_ / peak) : 1.0f;
    if (targetGain < gain_) {
      gain_ = targetGain;  // Instant attack prevents over-ceiling clipping
    } else {
      gain_ = releaseCoef_ * gain_ + (1.0f - releaseCoef_) * targetGain;
    }

    // Stereo-linked 2.5 dB soft-knee shaping smoothly approaches ceilingLin_ without pumping.
    const float postEnvPeak = peak * gain_;
    float totalGain = gain_;
    if (postEnvPeak > kneeLin) {
      const float over = postEnvPeak - kneeLin;
      const float shapedPeak = kneeLin + headroom * std::tanh(over / headroom);
      totalGain = gain_ * (shapedPeak / postEnvPeak);
    }

    for (std::uint32_t c = 0; c < channels_; ++c) {
      interleaved[f * channels_ + c] =
          std::clamp(interleaved[f * channels_ + c] * totalGain, -ceilingLin_, ceilingLin_);
    }
  }
}

// ---- MicChain ----

MicChain::MicChain(double sampleRate, std::uint32_t channels, std::size_t maxBlockFrames)
    : hpf_(sampleRate, channels, 80.0f),
      rnnoise_(channels, maxBlockFrames),
      gate_(sampleRate, channels),
      comp_(sampleRate, channels),
      limiter_(sampleRate, channels) {
  MicChainParams def{};
  paramSlots_[0] = def;
  paramSlots_[1] = def;
  applyParams(def);
}

void MicChain::setParams(const MicChainParams& params) noexcept {
  const std::uint32_t nextSlot = 1u - activeSlot_.load(std::memory_order_relaxed);
  paramSlots_[nextSlot] = params;
  activeSlot_.store(nextSlot, std::memory_order_release);
  paramGeneration_.fetch_add(1, std::memory_order_release);
}

MicChainParams MicChain::params() const noexcept {
  return paramSlots_[activeSlot_.load(std::memory_order_acquire)];
}

void MicChain::applyParams(const MicChainParams& p) noexcept {
  hpf_.configure(p.hpf.cutoffHz, p.hpf.enabled);
  rnnoise_.setEnabled(p.rnnoise.enabled);
  gate_.setParams(p.gate);
  comp_.setParams(p.compressor);
  limiter_.setParams(p.limiter);
}

void MicChain::process(float* interleaved, std::size_t frames) noexcept {
  const std::uint32_t gen = paramGeneration_.load(std::memory_order_acquire);
  if (gen != appliedGeneration_) {
    const std::uint32_t slot = activeSlot_.load(std::memory_order_acquire);
    applyParams(paramSlots_[slot]);
    appliedGeneration_ = gen;
  }

  hpf_.process(interleaved, frames);
  rnnoise_.process(interleaved, frames);
  gate_.process(interleaved, frames);
  comp_.process(interleaved, frames);
  limiter_.process(interleaved, frames);
}

}  // namespace banix::dsp
