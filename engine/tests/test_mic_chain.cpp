#include "banix/dsp/mic_chain.hpp"
#include "banix/rt/rt_guard.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr double kTwoPi = 2.0 * 3.14159265358979323846;

double computeRms(const std::vector<float>& buf, std::size_t start, std::size_t end) {
  double sum = 0.0;
  for (std::size_t i = start; i < end; ++i) {
    sum += static_cast<double>(buf[i]) * static_cast<double>(buf[i]);
  }
  return std::sqrt(sum / static_cast<double>(end - start));
}

TEST(MicChainStagesTest, Hpf80HzAttenuatesSubBassAndPassesSpeechBand) {
  constexpr double fs = 48000.0;
  banix::dsp::BiquadHpf hpf(fs, 1, 80.0f);

  // 20 Hz rumble should be heavily attenuated (> 20 dB)
  std::vector<float> low(4800);
  for (std::size_t i = 0; i < low.size(); ++i) {
    low[i] = static_cast<float>(0.5 * std::sin(kTwoPi * 20.0 * i / fs));
  }
  hpf.process(low.data(), low.size());
  const double lowRms = computeRms(low, 2400, 4800);
  EXPECT_LT(lowRms, 0.03);

  // 1000 Hz speech tone should pass near unity
  hpf.reset();
  std::vector<float> mid(4800);
  for (std::size_t i = 0; i < mid.size(); ++i) {
    mid[i] = static_cast<float>(0.5 * std::sin(kTwoPi * 1000.0 * i / fs));
  }
  hpf.process(mid.data(), mid.size());
  const double midRms = computeRms(mid, 2400, 4800);
  EXPECT_NEAR(midRms, 0.5 / std::sqrt(2.0), 0.01);
}

TEST(MicChainStagesTest, RnnoiseLowersBroadbandNoiseFloorAndPreservesTone) {
  constexpr double fs = 48000.0;
  constexpr std::size_t totalFrames = 48000;  // 1.0 second
  banix::dsp::RnnoiseStage rn(1, 512);

  // Deterministic pseudo-random white noise (LCG) + 440 Hz tone burst in second half
  std::uint32_t rng = 0x12345678u;
  auto nextNoise = [&]() -> float {
    rng = rng * 1664525u + 1013904223u;
    const float u = static_cast<float>(rng >> 8) / static_cast<float>(1u << 24);
    return (u * 2.0f - 1.0f) * 0.05f;
  };

  std::vector<float> noisy(totalFrames);
  for (std::size_t i = 0; i < totalFrames; ++i) {
    const float n = nextNoise();
    const float tone =
        (i >= 24000) ? static_cast<float>(0.35 * std::sin(kTwoPi * 440.0 * i / fs)) : 0.0f;
    noisy[i] = n + tone;
  }

  const double inputNoiseRms = computeRms(noisy, 4800, 24000);
  std::vector<float> processed = noisy;

  // Feed in non-480-aligned blocks (e.g. 128 frames) to test staging buffer thoroughly
  for (std::size_t off = 0; off < totalFrames;) {
    const std::size_t chunk = std::min<std::size_t>(128, totalFrames - off);
    rn.process(processed.data() + off, chunk);
    off += chunk;
  }

  const double outputNoiseRms = computeRms(processed, 9600, 24000);
  const double outputToneRms = computeRms(processed, 28800, 48000);

  // RNNoise must measurably suppress broadband noise floor by at least 6 dB (>2x amplitude)
  EXPECT_LT(outputNoiseRms, inputNoiseRms * 0.5);
  // Active tone region should remain clearly audible
  EXPECT_GT(outputToneRms, 0.12);
}

TEST(MicChainStagesTest, NoiseGateAttenuatesQuietAndOpensForLoud) {
  constexpr double fs = 48000.0;
  banix::dsp::NoiseGate gate(fs, 1);
  banix::dsp::NoiseGateParams p{};
  p.openThresholdDb = -30.0f;
  p.closeThresholdDb = -35.0f;
  p.attackMs = 2.0f;
  p.holdMs = 10.0f;
  p.releaseMs = 20.0f;
  p.floorDb = -60.0f;
  gate.setParams(p);

  std::vector<float> quiet(4800, 0.002f);  // -54 dB
  gate.process(quiet.data(), quiet.size());
  EXPECT_LT(std::abs(quiet.back()), 0.0001f);

  std::vector<float> loud(4800, 0.25f);  // -12 dB
  gate.process(loud.data(), loud.size());
  EXPECT_NEAR(loud.back(), 0.25f, 0.01f);
}

TEST(MicChainStagesTest, CompressorAndLimiterControlPeaksAndCeiling) {
  constexpr double fs = 48000.0;
  banix::dsp::Compressor comp(fs, 1);
  banix::dsp::CompressorParams cp{};
  cp.thresholdDb = -20.0f;
  cp.ratio = 4.0f;
  cp.attackMs = 2.0f;
  cp.releaseMs = 50.0f;
  comp.setParams(cp);

  std::vector<float> hot(4800, 0.5f);  // -6 dBFS -> 14 dB over -20 -> ~10.5 dB GR
  comp.process(hot.data(), hot.size());
  EXPECT_GT(comp.lastGainReductionDb(), 8.0f);
  EXPECT_LT(hot.back(), 0.25f);

  banix::dsp::PeakLimiter lim(fs, 1);
  banix::dsp::LimiterParams lp{};
  lp.ceilingDb = -1.0f;  // ~0.89125
  lim.setParams(lp);
  std::vector<float> over(480, 1.5f);
  lim.process(over.data(), over.size());
  for (float s : over) {
    EXPECT_LE(std::abs(s), 0.892f);
  }
}

TEST(MicChainStagesTest, FullMicChainRunsUnderRtScopeAndLowersNoiseFloor) {
  banix::rt::RtThreadScope rtScope;
  constexpr double fs = 48000.0;
  banix::dsp::MicChain chain(fs, 1, 512);

  std::uint32_t rng = 0xCAFEBABEu;
  auto nextNoise = [&]() -> float {
    rng = rng * 1664525u + 1013904223u;
    const float u = static_cast<float>(rng >> 8) / static_cast<float>(1u << 24);
    return (u * 2.0f - 1.0f) * 0.03f;
  };

  std::vector<float> buf(48000);
  for (std::size_t i = 0; i < buf.size(); ++i) {
    const float rumble = static_cast<float>(0.2 * std::sin(kTwoPi * 20.0 * i / fs));
    const float tone =
        (i >= 24000) ? static_cast<float>(0.5 * std::sin(kTwoPi * 440.0 * i / fs)) : 0.0f;
    buf[i] = rumble + nextNoise() + tone;
  }

  const double inQuietRms = computeRms(buf, 4800, 24000);
  for (std::size_t off = 0; off < buf.size(); off += 480) {
    chain.process(buf.data() + off, 480);
  }
  const double outQuietRms = computeRms(buf, 9600, 24000);
  const double outSpeechRms = computeRms(buf, 28800, 48000);

  EXPECT_LT(outQuietRms, inQuietRms * 0.2);
  EXPECT_GT(outSpeechRms, 0.10);
  for (float s : buf) {
    EXPECT_LE(std::abs(s), 0.90f);
  }
}

}  // namespace
