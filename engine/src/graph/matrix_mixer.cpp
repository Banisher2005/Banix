#include "banix/graph/matrix_mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace banix::graph {

float RoutingPolicy::dbToLinear(float db) noexcept {
  return (db <= -100.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}

RoutingPolicy::RoutingPolicy() {
  for (std::size_t s = 0; s < kMaxSources; ++s) {
    current_.sources[s].role = static_cast<SourceRole>(s);
  }
  for (std::size_t b = 0; b < kMaxBuses; ++b) {
    current_.buses[b].role = static_cast<BusRole>(b);
  }
  // Safe defaults: Mic + System + Game + Media + Aux -> A1; Mic + Game + Media + Soundboard -> B1 (no Chat!)
  current_.buses[0].active = true;
  current_.buses[2].active = true;
  for (std::size_t s = 0; s < kMaxSources; ++s) {
    current_.matrix[s][0] = CrosspointState{true, 0.0f, 1.0f};
  }
  current_.matrix[static_cast<std::size_t>(SourceRole::Mic)][2] = CrosspointState{true, 0.0f, 1.0f};
  current_.matrix[static_cast<std::size_t>(SourceRole::Game)][2] = CrosspointState{true, 0.0f, 1.0f};
  current_.matrix[static_cast<std::size_t>(SourceRole::Media)][2] = CrosspointState{true, 0.0f, 1.0f};
  current_.matrix[static_cast<std::size_t>(SourceRole::Soundboard)][2] =
      CrosspointState{true, 0.0f, 1.0f};
}

bool RoutingPolicy::hasCycle(const RoutingSnapshot& candidate) const noexcept {
  // Bipartite directed graph: nodes 0..kMaxSources-1 (sources), kMaxSources..kMaxSources+kMaxBuses-1 (buses).
  // Edges: source s -> bus b (if matrix[s][b].enabled) and bus b -> source s (if busFeedsSource[b][s]).
  constexpr std::size_t kN = kMaxSources + kMaxBuses;
  std::array<std::uint8_t, kN> color{};  // 0=unvisited, 1=visiting, 2=done

  auto dfs = [&](auto& self, std::size_t u) -> bool {
    color[u] = 1;
    if (u < kMaxSources) {
      for (std::size_t b = 0; b < kMaxBuses; ++b) {
        if (candidate.matrix[u][b].enabled) {
          const std::size_t v = kMaxSources + b;
          if (color[v] == 1) return true;
          if (color[v] == 0 && self(self, v)) return true;
        }
      }
    } else {
      const std::size_t b = u - kMaxSources;
      for (std::size_t s = 0; s < kMaxSources; ++s) {
        if (candidate.busFeedsSource[b][s]) {
          if (color[s] == 1) return true;
          if (color[s] == 0 && self(self, s)) return true;
        }
      }
    }
    color[u] = 2;
    return false;
  };

  for (std::size_t i = 0; i < kN; ++i) {
    if (color[i] == 0 && dfs(dfs, i)) {
      return true;
    }
  }
  return false;
}

RouteError RoutingPolicy::setRoute(std::size_t src, std::size_t bus, float gainDb, bool enabled) {
  if (src >= kMaxSources) return RouteError::InvalidSource;
  if (bus >= kMaxBuses) return RouteError::InvalidBus;

  // Pitfall P1: B1 (virtual mic) must never contain the Chat channel.
  if (enabled && current_.buses[bus].role == BusRole::B1 &&
      current_.sources[src].role == SourceRole::Chat) {
    return RouteError::MixMinusViolation;
  }

  RoutingSnapshot next = current_;
  next.matrix[src][bus].enabled = enabled;
  next.matrix[src][bus].gainDb = gainDb;
  next.matrix[src][bus].gainLinear = dbToLinear(gainDb);

  if (enabled && hasCycle(next)) {
    return RouteError::CycleDetected;
  }

  current_ = next;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setSourceGainDb(std::size_t src, float gainDb) {
  if (src >= kMaxSources) return RouteError::InvalidSource;
  current_.sources[src].gainDb = gainDb;
  current_.sources[src].gainLinear = dbToLinear(gainDb);
  return RouteError::Ok;
}

RouteError RoutingPolicy::setSourceMuted(std::size_t src, bool muted) {
  if (src >= kMaxSources) return RouteError::InvalidSource;
  current_.sources[src].muted = muted;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setSourceActive(std::size_t src, bool active) {
  if (src >= kMaxSources) return RouteError::InvalidSource;
  current_.sources[src].active = active;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setSourceRole(std::size_t src, SourceRole role) {
  if (src >= kMaxSources) return RouteError::InvalidSource;
  RoutingSnapshot next = current_;
  next.sources[src].role = role;
  for (std::size_t b = 0; b < kMaxBuses; ++b) {
    if (next.buses[b].role == BusRole::B1 && role == SourceRole::Chat &&
        next.matrix[src][b].enabled) {
      return RouteError::MixMinusViolation;
    }
  }
  current_ = next;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusGainDb(std::size_t bus, float gainDb) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  current_.buses[bus].gainDb = gainDb;
  current_.buses[bus].gainLinear = dbToLinear(gainDb);
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusMuted(std::size_t bus, bool muted) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  current_.buses[bus].muted = muted;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusActive(std::size_t bus, bool active) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  current_.buses[bus].active = active;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusDelayMs(std::size_t bus, float delayMs) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  current_.buses[bus].delayMs = std::clamp(delayMs, 0.0f, 250.0f);
  return RouteError::Ok;
}

RouteError RoutingPolicy::setExternalFeedbackLink(std::size_t bus, std::size_t src, bool linked) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  if (src >= kMaxSources) return RouteError::InvalidSource;
  RoutingSnapshot next = current_;
  next.busFeedsSource[bus][src] = linked;
  if (linked && hasCycle(next)) {
    return RouteError::CycleDetected;
  }
  current_ = next;
  return RouteError::Ok;
}

// ---- MatrixMixer ----

MatrixMixer::BusRuntime::BusRuntime(double sampleRate, std::uint32_t channels,
                                    std::size_t maxBlockFrames)
    : delay(sampleRate, channels, 250.0f),
      limiter(sampleRate, channels),
      scratch(maxBlockFrames * channels, 0.0f) {
  dsp::LimiterParams lp{};
  lp.enabled = true;
  lp.ceilingDb = -0.5f;  // ~0.944 safety ceiling
  lp.releaseMs = 40.0f;
  limiter.setParams(lp);
}

MatrixMixer::MatrixMixer(double engineSampleRate, std::uint32_t engineChannels,
                         std::size_t maxBlockFrames,
                         const std::vector<MatrixSourceConfig>& sources,
                         const std::vector<MatrixBusConfig>& buses)
    : engineRate_(std::max(8000.0, engineSampleRate)),
      engineChannels_(std::max<std::uint32_t>(1, engineChannels)),
      maxBlockFrames_(std::max<std::size_t>(1, maxBlockFrames)),
      micChain_(std::make_unique<dsp::MicChain>(engineRate_, engineChannels_, maxBlockFrames_)) {
  for (std::size_t s = 0; s < kMaxSources; ++s) {
    sources_[s].scratch.assign(maxBlockFrames_ * engineChannels_, 0.0f);
  }
  buses_.reserve(kMaxBuses);
  for (std::size_t b = 0; b < kMaxBuses; ++b) {
    buses_.push_back(std::make_unique<BusRuntime>(engineRate_, engineChannels_, maxBlockFrames_));
  }

  for (const auto& sc : sources) {
    if (sc.index < kMaxSources) {
      bindSourceRing(sc.index, sc.ring, sc.sampleRate, sc.channels, sc.targetFillFrames);
    }
  }
  for (const auto& bc : buses) {
    if (bc.index < kMaxBuses) {
      bindBusOutRing(bc.index, bc.outRing);
    }
  }

  constexpr double kPi = 3.14159265358979323846;
  constexpr double kMinHz = 80.0;
  constexpr double kMaxHz = 12000.0;
  for (std::size_t k = 0; k < kMicSpectrumBands; ++k) {
    const double t = static_cast<double>(k) / static_cast<double>(kMicSpectrumBands - 1);
    const double freq = kMinHz * std::pow(kMaxHz / kMinHz, t);
    const double omega = 2.0 * kPi * freq / engineRate_;
    goertzelCoeff_[k] = static_cast<float>(2.0 * std::cos(omega));
    micBands_[k].store(0.0f, std::memory_order_relaxed);
  }
}

void MatrixMixer::bindSourceRing(std::size_t srcIdx, rt::SpscFrameRing* ring, double sampleRate,
                                 std::uint32_t channels, double targetFillFrames) {
  if (srcIdx >= kMaxSources) return;
  auto& src = sources_[srcIdx];
  src.ring = ring;
  src.channels = std::max<std::uint32_t>(1, channels);
  src.scratch.assign(maxBlockFrames_ * src.channels, 0.0f);
  src.drift = std::make_unique<rt::DriftController>(targetFillFrames, 500.0);
  src.resampler = std::make_unique<dsp::SoxrResampler>(sampleRate, engineRate_, src.channels,
                                                       maxBlockFrames_, 500.0);
  if (srcIdx == static_cast<std::size_t>(SourceRole::Mic)) {
    const auto savedParams = micChain_ ? micChain_->params() : dsp::MicChainParams{};
    micChain_ = std::make_unique<dsp::MicChain>(engineRate_, src.channels, maxBlockFrames_);
    micChain_->setParams(savedParams);
  }
}

void MatrixMixer::bindBusOutRing(std::size_t busIdx, rt::SpscFrameRing* outRing) {
  if (busIdx < buses_.size() && buses_[busIdx]) {
    buses_[busIdx]->outRing = outRing;
  }
}

void MatrixMixer::publishRouting(const RoutingSnapshot& snapshot) noexcept {
  const std::uint32_t next = 1u - publishedSlot_.load(std::memory_order_relaxed);
  snapshotSlots_[next] = snapshot;
  publishedSlot_.store(next, std::memory_order_release);
}

void MatrixMixer::setMicChainParams(const dsp::MicChainParams& params) noexcept {
  if (micChain_) {
    micChain_->setParams(params);
  }
}

float MatrixMixer::sampleForChannel(const float* buf, std::size_t frame, std::uint32_t srcCh,
                                    std::uint32_t dstCh) noexcept {
  if (srcCh == 1) return buf[frame];
  if (dstCh < srcCh) return buf[frame * srcCh + dstCh];
  return buf[frame * srcCh];
}

void MatrixMixer::processBlock(std::size_t frames, float* directOutBus0,
                               std::size_t directBusIdx) noexcept {
  if (frames == 0) return;

  const auto& snap = snapshotSlots_[publishedSlot_.load(std::memory_order_acquire)];

  std::size_t offset = 0;
  while (offset < frames) {
    const std::size_t block = std::min(maxBlockFrames_, frames - offset);

    // 1. Pull & resample each active source once
    std::array<bool, kMaxSources> srcReady{};
    for (std::size_t s = 0; s < kMaxSources; ++s) {
      auto& src = sources_[s];
      const auto& sc = snap.sources[s];
      if (!sc.active || !src.ring || !src.resampler || !src.drift) {
        src.peak.store(0.0f, std::memory_order_relaxed);
        src.rms.store(0.0f, std::memory_order_relaxed);
        if (sc.role == SourceRole::Mic) {
          micRawLevel_.store(0.0f, std::memory_order_relaxed);
          for (std::size_t k = 0; k < kMicSpectrumBands; ++k) {
            micBands_[k].store(0.0f, std::memory_order_relaxed);
          }
        }
        continue;
      }

      const double fill =
          static_cast<double>(src.ring->sizeFrames() + src.resampler->pendingInputFrames());
      const double factor = src.drift->update(fill);
      src.driftPpm.store(src.drift->lastDeviationPpm(), std::memory_order_relaxed);
      src.resampler->processFromRing(*src.ring, src.scratch.data(), block, factor);
      src.underruns.store(src.ring->underruns() + src.resampler->underruns(),
                          std::memory_order_relaxed);

      // Measure raw pre-gate, pre-mute captured mic level & 32-band spectrum for honest UI meters
      if (sc.role == SourceRole::Mic) {
        const std::uint32_t mCh = src.channels;
        float rawPeak = 0.0f;
        for (std::size_t f = 0; f < block; ++f) {
          const float v = std::abs(src.scratch[f * mCh]);
          if (v > rawPeak) rawPeak = v;
        }
        micRawLevel_.store(std::min(1.0f, rawPeak), std::memory_order_relaxed);

        const float norm = (block > 0) ? (2.0f / static_cast<float>(block)) : 0.0f;
        for (std::size_t k = 0; k < kMicSpectrumBands; ++k) {
          const float coeff = goertzelCoeff_[k];
          float q1 = 0.0f;
          float q2 = 0.0f;
          for (std::size_t f = 0; f < block; ++f) {
            const float x = src.scratch[f * mCh];
            const float q0 = coeff * q1 - q2 + x;
            q2 = q1;
            q1 = q0;
          }
          const float power = std::max(0.0f, q1 * q1 + q2 * q2 - coeff * q1 * q2);
          const float mag = std::min(1.0f, std::sqrt(power) * norm);
          micBands_[k].store(mag, std::memory_order_relaxed);
        }
      }

      // Run Mic DSP chain once on the Mic role source at its channel count
      if (sc.role == SourceRole::Mic && micChain_) {
        micChain_->process(src.scratch.data(), block);
      }

      // Compute source post-DSP / post-fader meter
      const float gain = sc.muted ? 0.0f : sc.gainLinear;
      float peak = 0.0f;
      double sumSq = 0.0;
      const std::size_t nSamp = block * src.channels;
      for (std::size_t i = 0; i < nSamp; ++i) {
        const float v = src.scratch[i] * gain;
        peak = std::max(peak, std::abs(v));
        sumSq += static_cast<double>(v) * static_cast<double>(v);
      }
      src.peak.store(peak, std::memory_order_relaxed);
      src.rms.store(static_cast<float>(std::sqrt(sumSq / static_cast<double>(std::max<std::size_t>(1, nSamp)))),
                    std::memory_order_relaxed);
      srcReady[s] = true;
    }

    // 2. Mix N sources into each active bus M
    for (std::size_t b = 0; b < kMaxBuses; ++b) {
      auto& bus = *buses_[b];
      const auto& bc = snap.buses[b];
      const bool writeDirect = (directOutBus0 != nullptr && b == directBusIdx);
      if (!bc.active && !writeDirect && !bus.outRing) {
        bus.peak.store(0.0f, std::memory_order_relaxed);
        bus.rms.store(0.0f, std::memory_order_relaxed);
        continue;
      }

      std::memset(bus.scratch.data(), 0, block * engineChannels_ * sizeof(float));

      if (bc.active && !bc.muted) {
        for (std::size_t s = 0; s < kMaxSources; ++s) {
          if (!srcReady[s] || snap.sources[s].muted) continue;
          const auto& cp = snap.matrix[s][b];
          if (!cp.enabled) continue;

          // Defense in depth for P1 mix-minus even at RT stage
          if (bc.role == BusRole::B1 && snap.sources[s].role == SourceRole::Chat) continue;

          const float g = snap.sources[s].gainLinear * cp.gainLinear;
          if (g == 0.0f) continue;

          const float* sBuf = sources_[s].scratch.data();
          const std::uint32_t sCh = sources_[s].channels;
          for (std::size_t f = 0; f < block; ++f) {
            for (std::uint32_t c = 0; c < engineChannels_; ++c) {
              bus.scratch[f * engineChannels_ + c] += g * sampleForChannel(sBuf, f, sCh, c);
            }
          }
        }

        // Apply bus master gain, delay line, and safety limiter
        const float bg = bc.gainLinear;
        if (bg != 1.0f) {
          const std::size_t nSamp = block * engineChannels_;
          for (std::size_t i = 0; i < nSamp; ++i) {
            bus.scratch[i] *= bg;
          }
        }
        bus.delay.setDelayMs(bc.delayMs);
        bus.delay.process(bus.scratch.data(), block);
        bus.limiter.process(bus.scratch.data(), block);
      }

      float bPeak = 0.0f;
      double bSumSq = 0.0;
      const std::size_t nOut = block * engineChannels_;
      for (std::size_t i = 0; i < nOut; ++i) {
        const float v = bus.scratch[i];
        bPeak = std::max(bPeak, std::abs(v));
        bSumSq += static_cast<double>(v) * static_cast<double>(v);
      }
      bus.peak.store(bPeak, std::memory_order_relaxed);
      bus.rms.store(static_cast<float>(std::sqrt(bSumSq / static_cast<double>(std::max<std::size_t>(1, nOut)))),
                    std::memory_order_relaxed);

      if (writeDirect) {
        std::memcpy(directOutBus0 + offset * engineChannels_, bus.scratch.data(),
                    nOut * sizeof(float));
      }
      if (bus.outRing && bus.outRing->channels() == engineChannels_) {
        bus.outRing->write(bus.scratch.data(), block);
      }
    }

    offset += block;
  }

  callbacks_.fetch_add(1, std::memory_order_relaxed);
  totalFrames_.fetch_add(frames, std::memory_order_relaxed);
}

MatrixMetersSnapshot MatrixMixer::readMeters() const noexcept {
  MatrixMetersSnapshot m{};
  for (std::size_t s = 0; s < kMaxSources; ++s) {
    m.sourcePeak[s] = sources_[s].peak.load(std::memory_order_relaxed);
    m.sourceRms[s] = sources_[s].rms.load(std::memory_order_relaxed);
    m.sourceUnderruns[s] = sources_[s].underruns.load(std::memory_order_relaxed);
    m.sourceDriftPpm[s] = sources_[s].driftPpm.load(std::memory_order_relaxed);
  }
  for (std::size_t b = 0; b < kMaxBuses; ++b) {
    m.busPeak[b] = buses_[b]->peak.load(std::memory_order_relaxed);
    m.busRms[b] = buses_[b]->rms.load(std::memory_order_relaxed);
  }
  m.micRawLevel = micRawLevel_.load(std::memory_order_relaxed);
  for (std::size_t k = 0; k < kMicSpectrumBands; ++k) {
    m.micBands[k] = micBands_[k].load(std::memory_order_relaxed);
  }
  m.callbacks = callbacks_.load(std::memory_order_relaxed);
  m.totalFrames = totalFrames_.load(std::memory_order_relaxed);
  return m;
}

}  // namespace banix::graph
