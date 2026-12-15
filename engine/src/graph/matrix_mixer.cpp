#include "banix/graph/matrix_mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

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
    current_.buses[b].mirrorSourceBus = -1;
    current_.buses[b].linkedToMaster = isPhysicalBus(b);
  }
  // Safe defaults: Mic + System + Game + Aux -> A1; Mic + Game + Media + Soundboard -> B1 (no Chat!).
  // Leave Media (4) -> A1 (0) disabled by default so ProcessLoopback music apps do not echo over
  // Windows default headphone playback.
  current_.buses[0].active = true;
  current_.buses[kBusB1].active = true;
  for (std::size_t s = 0; s < kMaxSources; ++s) {
    if (s == static_cast<std::size_t>(SourceRole::Media)) continue;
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
  current_.buses[bus].delayMs = std::clamp(delayMs, 0.0f, 500.0f);
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusMirrorSource(std::size_t bus, std::int8_t mirrorSourceBus) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  if (mirrorSourceBus < 0) {
    current_.buses[bus].mirrorSourceBus = -1;
    return RouteError::Ok;
  }
  const auto srcBus = static_cast<std::size_t>(mirrorSourceBus);
  if (srcBus >= kMaxBuses || srcBus == bus) {
    return RouteError::InvalidBus;
  }
  if (current_.buses[bus].role == BusRole::B1) {
    return RouteError::MixMinusViolation;
  }
  // Reject mirror cycles (e.g. A mirrors B while B mirrors A).
  std::size_t cur = srcBus;
  for (std::size_t hops = 0; hops < kMaxBuses; ++hops) {
    const std::int8_t next = current_.buses[cur].mirrorSourceBus;
    if (next < 0 || static_cast<std::size_t>(next) >= kMaxBuses) break;
    if (static_cast<std::size_t>(next) == bus) {
      return RouteError::CycleDetected;
    }
    cur = static_cast<std::size_t>(next);
  }
  current_.buses[bus].mirrorSourceBus = mirrorSourceBus;
  return RouteError::Ok;
}

RouteError RoutingPolicy::setBusLinkedToMaster(std::size_t bus, bool linked) {
  if (bus >= kMaxBuses) return RouteError::InvalidBus;
  current_.buses[bus].linkedToMaster = linked;
  return RouteError::Ok;
}

void RoutingPolicy::setPhysicalMasterGainDb(float db) noexcept {
  const float clamped = std::clamp(db, -60.0f, 12.0f);
  current_.physicalMasterGainDb = clamped;
  current_.physicalMasterGainLinear = dbToLinear(clamped);
}

void RoutingPolicy::setPhysicalMasterMuted(bool muted) noexcept {
  current_.physicalMasterMuted = muted;
}

void RoutingPolicy::setAutoDucking(bool enabled, float depthDb) noexcept {
  current_.autoDuckEnabled = enabled;
  current_.autoDuckDb = std::clamp(depthDb, -24.0f, 0.0f);
}

void RoutingPolicy::setMusicBalance(float balance) noexcept {
  current_.musicBalance = std::clamp(balance, 0.0f, 1.0f);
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
    : delay(sampleRate, channels, 500.0f),
      limiter(sampleRate, channels),
      preMixScratch(maxBlockFrames * channels, 0.0f),
      scratch(maxBlockFrames * channels, 0.0f) {
  dsp::LimiterParams lp{};
  lp.enabled = true;
  lp.ceilingDb = -1.0f;  // -1.0 dBFS headroom ceiling (~0.89125) per 6E.3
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
      micChain_(std::make_unique<dsp::MicChain>(engineRate_, engineChannels_, maxBlockFrames_)),
      duckGainBuf_(maxBlockFrames_, 1.0f) {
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

  duckAttackCoef_ = static_cast<float>(std::exp(-1.0 / (0.010 * engineRate_)));   // 10 ms fast attack
  duckReleaseCoef_ = static_cast<float>(std::exp(-1.0 / (0.350 * engineRate_)));  // 350 ms slow release
  duckHoldSamples_ = static_cast<std::size_t>(0.180 * engineRate_);               // 180 ms hang
  hpToneTotal_ = static_cast<std::uint64_t>(1.0 * engineRate_);                   // 0.5s L + 0.5s R
  musicClipTotal_ = static_cast<std::uint64_t>(0.7 * engineRate_);                // 0.7s stereo clip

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
    setBusOutRingEnabled(busIdx, false);
    buses_[busIdx]->outRing = outRing;
    if (outRing != nullptr) {
      buses_[busIdx]->outRingEnabled.store(true, std::memory_order_release);
    }
  }
}

void MatrixMixer::setBusOutRingEnabled(std::size_t busIdx, bool enabled) noexcept {
  if (busIdx >= buses_.size() || !buses_[busIdx]) return;
  auto& bus = *buses_[busIdx];
  if (enabled) {
    bus.outRingEnabled.store(true, std::memory_order_release);
  } else {
    bus.outRingEnabled.store(false, std::memory_order_seq_cst);
    while (bus.outRingWriting.load(std::memory_order_seq_cst)) {
      std::this_thread::yield();
    }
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

void MatrixMixer::triggerHeadphoneTestTone() noexcept {
  hpTonePhaseL_ = 0.0;
  hpTonePhaseR_ = 0.0;
  hpToneRemaining_.store(hpToneTotal_, std::memory_order_release);
}

void MatrixMixer::triggerSetupMusicClip() noexcept {
  musicClipPhase1_ = 0.0;
  musicClipPhase2_ = 0.0;
  musicClipRemaining_.store(musicClipTotal_, std::memory_order_release);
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
  const float balance = std::clamp(snap.musicBalance, 0.0f, 1.0f);
  const float voiceBalanceTrim =
      (balance > 0.5f) ? RoutingPolicy::dbToLinear(-18.0f * (balance - 0.5f) / 0.5f) : 1.0f;
  const float musicBalanceTrim =
      (balance < 0.5f) ? RoutingPolicy::dbToLinear(-18.0f * (0.5f - balance) / 0.5f) : 1.0f;
  const float targetDuckLin = RoutingPolicy::dbToLinear(snap.autoDuckDb);
  constexpr float kSpeechThreshLin = 0.01f;  // -40 dBFS post-MicChain speech detector
  constexpr double kTwoPi = 6.28318530717958647692;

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
          micGateGain_.store(1.0f, std::memory_order_relaxed);
          micGrDb_.store(0.0f, std::memory_order_relaxed);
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
        micGateGain_.store(micChain_->gateGain(), std::memory_order_relaxed);
        micGrDb_.store(micChain_->compressorGainReductionDb(), std::memory_order_relaxed);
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

    // Compute per-sample auto-ducking curve on B1 when Voice is speaking (0 alloc, 0 zipper).
    const bool duckSidechainActive =
        snap.autoDuckEnabled && srcReady[0] && !snap.sources[0].muted && snap.matrix[0][2].enabled;
    const float* micPost = sources_[0].scratch.data();
    const std::uint32_t micCh = sources_[0].channels;
    const float micGainLin = snap.sources[0].gainLinear * snap.matrix[0][2].gainLinear;
    if (!duckSidechainActive) {
      duckHoldRemaining_ = 0;
      for (std::size_t f = 0; f < block; ++f) {
        duckGain_ = (duckGain_ >= 0.9999f)
                        ? 1.0f
                        : (duckReleaseCoef_ * duckGain_ + (1.0f - duckReleaseCoef_));
        duckGainBuf_[f] = duckGain_;
      }
    } else {
      for (std::size_t f = 0; f < block; ++f) {
        float mAbs = 0.0f;
        for (std::uint32_t c = 0; c < micCh; ++c) {
          mAbs = std::max(mAbs, std::abs(micPost[f * micCh + c] * micGainLin));
        }
        if (mAbs >= kSpeechThreshLin) {
          duckHoldRemaining_ = duckHoldSamples_;
        } else if (duckHoldRemaining_ > 0) {
          --duckHoldRemaining_;
        }
        const float target = (duckHoldRemaining_ > 0) ? targetDuckLin : 1.0f;
        const float coef = (target < duckGain_) ? duckAttackCoef_ : duckReleaseCoef_;
        duckGain_ = coef * duckGain_ + (1.0f - coef) * target;
        if (target == 1.0f && duckGain_ > 0.9999f) {
          duckGain_ = 1.0f;
        }
        duckGainBuf_[f] = duckGain_;
      }
    }
    autoDuckGain_.store(duckGain_, std::memory_order_relaxed);

    // 2. Mix N sources into each active bus M (with optional bus mirroring + linked physical master)
    const std::size_t nOut = block * engineChannels_;
    std::array<bool, kMaxBuses> busWriteDirect{};
    std::array<bool, kMaxBuses> busRingActive{};
    std::array<bool, kMaxBuses> busNeeded{};
    std::array<bool, kMaxBuses> busEffMuted{};
    std::array<std::size_t, kMaxBuses> busMirrorRoot{};
    std::array<bool, kMaxBuses> busNeedsPreMix{};

    for (std::size_t b = 0; b < kMaxBuses; ++b) {
      auto& bus = *buses_[b];
      const auto& bc = snap.buses[b];
      busWriteDirect[b] = (directOutBus0 != nullptr && b == directBusIdx);
      busRingActive[b] =
          (bus.outRing != nullptr && bus.outRingEnabled.load(std::memory_order_acquire));
      busNeeded[b] = bc.active || busWriteDirect[b] || busRingActive[b];
      busEffMuted[b] =
          bc.muted || (isPhysicalBus(b) && bc.linkedToMaster && snap.physicalMasterMuted);

      std::size_t root = b;
      if (bc.role != BusRole::B1) {
        for (std::size_t hops = 0; hops < kMaxBuses; ++hops) {
          const std::int8_t m = snap.buses[root].mirrorSourceBus;
          if (m < 0 || static_cast<std::size_t>(m) >= kMaxBuses ||
              static_cast<std::size_t>(m) == root) {
            break;
          }
          root = static_cast<std::size_t>(m);
        }
      }
      busMirrorRoot[b] = root;
      if (busNeeded[b] && bc.active && !busEffMuted[b]) {
        busNeedsPreMix[root] = true;
      }
    }

    // 2a. Compute pre-gain/pre-delay source sum for every bus that needs one (own or mirrored target)
    for (std::size_t b = 0; b < kMaxBuses; ++b) {
      if (!busNeedsPreMix[b]) continue;
      auto& bus = *buses_[b];
      const auto& bc = snap.buses[b];
      std::memset(bus.preMixScratch.data(), 0, nOut * sizeof(float));

      for (std::size_t s = 0; s < kMaxSources; ++s) {
        if (!srcReady[s] || snap.sources[s].muted) continue;
        const auto& cp = snap.matrix[s][b];
        if (!cp.enabled) continue;

        // Defense in depth for P1 mix-minus even at RT stage
        if (bc.role == BusRole::B1 && snap.sources[s].role == SourceRole::Chat) continue;

        float g = snap.sources[s].gainLinear * cp.gainLinear;
        if (bc.role == BusRole::B1) {
          g *= (s == 0) ? voiceBalanceTrim : musicBalanceTrim;
        }
        if (g == 0.0f) continue;

        const bool applyDuck = (bc.role == BusRole::B1 && s != 0);
        const float* sBuf = sources_[s].scratch.data();
        const std::uint32_t sCh = sources_[s].channels;
        for (std::size_t f = 0; f < block; ++f) {
          const float gf = applyDuck ? (g * duckGainBuf_[f]) : g;
          for (std::uint32_t c = 0; c < engineChannels_; ++c) {
            bus.preMixScratch[f * engineChannels_ + c] += gf * sampleForChannel(sBuf, f, sCh, c);
          }
        }
      }
    }

    // 2b. Apply per-bus mirror copy, gain + physical master link, delay line (0..500 ms), limiter, & output
    for (std::size_t b = 0; b < kMaxBuses; ++b) {
      auto& bus = *buses_[b];
      const auto& bc = snap.buses[b];
      if (!busNeeded[b]) {
        bus.peak.store(0.0f, std::memory_order_relaxed);
        bus.rms.store(0.0f, std::memory_order_relaxed);
        bus.clipped.store(false, std::memory_order_relaxed);
        continue;
      }

      if (bc.active && !busEffMuted[b]) {
        const std::size_t root = busMirrorRoot[b];
        std::memcpy(bus.scratch.data(), buses_[root]->preMixScratch.data(), nOut * sizeof(float));

        // Apply bus gain + linked physical master gain
        float bg = bc.gainLinear;
        if (isPhysicalBus(b) && bc.linkedToMaster) {
          bg *= snap.physicalMasterGainLinear;
        }
        if (bg != 1.0f) {
          for (std::size_t i = 0; i < nOut; ++i) {
            bus.scratch[i] *= bg;
          }
        }
        bus.delay.setDelayMs(bc.delayMs);
        bus.delay.process(bus.scratch.data(), block);
      } else {
        std::memset(bus.scratch.data(), 0, nOut * sizeof(float));
      }

      // Setup Wizard built-in stereo test tones (injected pre-limiter)
      if (b == 0) {
        std::uint64_t rem = hpToneRemaining_.load(std::memory_order_acquire);
        if (rem > 0) {
          const std::size_t todo = static_cast<std::size_t>(std::min<std::uint64_t>(rem, block));
          const double dpL = kTwoPi * 440.0 / engineRate_;
          const double dpR = kTwoPi * 554.365 / engineRate_;
          const std::uint64_t half = hpToneTotal_ / 2;
          for (std::size_t f = 0; f < todo; ++f) {
            const std::uint64_t pos = hpToneTotal_ - (rem - f);
            const float sampleL = (pos < half) ? 0.063f * static_cast<float>(std::sin(hpTonePhaseL_)) : 0.0f;
            const float sampleR = (pos >= half) ? 0.063f * static_cast<float>(std::sin(hpTonePhaseR_)) : 0.0f;
            hpTonePhaseL_ += dpL;
            hpTonePhaseR_ += dpR;
            bus.scratch[f * engineChannels_] += sampleL;
            if (engineChannels_ > 1) bus.scratch[f * engineChannels_ + 1] += sampleR;
          }
          hpToneRemaining_.fetch_sub(todo, std::memory_order_release);
        }
      } else if (b == kBusB1) {
        std::uint64_t rem = musicClipRemaining_.load(std::memory_order_acquire);
        if (rem > 0) {
          const std::size_t todo = static_cast<std::size_t>(std::min<std::uint64_t>(rem, block));
          const double dp1 = kTwoPi * 440.0 / engineRate_;
          const double dp2 = kTwoPi * 659.255 / engineRate_;
          for (std::size_t f = 0; f < todo; ++f) {
            const float sL = 0.125f * static_cast<float>(std::sin(musicClipPhase1_));
            const float sR = 0.09f * static_cast<float>(std::sin(musicClipPhase2_));
            musicClipPhase1_ += dp1;
            musicClipPhase2_ += dp2;
            bus.scratch[f * engineChannels_] += sL;
            if (engineChannels_ > 1) bus.scratch[f * engineChannels_ + 1] += sR;
          }
          musicClipRemaining_.fetch_sub(todo, std::memory_order_release);
        }
      }

      // Check pre-limiter sum peak for clip warning indicator, then enforce -1.0 dBFS limiter
      float prePeak = 0.0f;
      for (std::size_t i = 0; i < nOut; ++i) {
        prePeak = std::max(prePeak, std::abs(bus.scratch[i]));
      }
      if (prePeak > 0.892f) {
        bus.clipHoldFrames = static_cast<std::size_t>(engineRate_ * 1.5);
      } else if (bus.clipHoldFrames > block) {
        bus.clipHoldFrames -= block;
      } else {
        bus.clipHoldFrames = 0;
      }
      bus.clipped.store(bus.clipHoldFrames > 0, std::memory_order_relaxed);

      bus.limiter.process(bus.scratch.data(), block);

      float bPeak = 0.0f;
      double bSumSq = 0.0;
      for (std::size_t i = 0; i < nOut; ++i) {
        const float v = bus.scratch[i];
        bPeak = std::max(bPeak, std::abs(v));
        bSumSq += static_cast<double>(v) * static_cast<double>(v);
      }
      bus.peak.store(bPeak, std::memory_order_relaxed);
      bus.rms.store(static_cast<float>(std::sqrt(bSumSq / static_cast<double>(std::max<std::size_t>(1, nOut)))),
                    std::memory_order_relaxed);

      if (busWriteDirect[b]) {
        std::memcpy(directOutBus0 + offset * engineChannels_, bus.scratch.data(),
                    nOut * sizeof(float));
      }
      if (busRingActive[b] && bus.outRing->channels() == engineChannels_) {
        bus.outRingWriting.store(true, std::memory_order_seq_cst);
        if (bus.outRingEnabled.load(std::memory_order_seq_cst)) {
          bus.outRing->write(bus.scratch.data(), block);
        }
        bus.outRingWriting.store(false, std::memory_order_release);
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
  std::uint32_t clipMask = 0;
  for (std::size_t b = 0; b < kMaxBuses; ++b) {
    m.busPeak[b] = buses_[b]->peak.load(std::memory_order_relaxed);
    m.busRms[b] = buses_[b]->rms.load(std::memory_order_relaxed);
    if (buses_[b]->clipped.load(std::memory_order_relaxed)) {
      clipMask |= (1u << static_cast<unsigned>(b));
    }
  }
  m.busClipMask = clipMask;
  m.autoDuckGain = autoDuckGain_.load(std::memory_order_relaxed);
  m.micRawLevel = micRawLevel_.load(std::memory_order_relaxed);
  for (std::size_t k = 0; k < kMicSpectrumBands; ++k) {
    m.micBands[k] = micBands_[k].load(std::memory_order_relaxed);
  }
  m.callbacks = callbacks_.load(std::memory_order_relaxed);
  m.totalFrames = totalFrames_.load(std::memory_order_relaxed);
  return m;
}

}  // namespace banix::graph
