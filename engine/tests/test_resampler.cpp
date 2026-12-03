#include "banix/dsp/resampler.hpp"
#include "banix/rt/drift_controller.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

constexpr double kTwoPi = 2.0 * 3.14159265358979323846;

double maxSampleToSampleJumpFromSine(const std::vector<float>& interleaved, std::uint32_t channels,
                                     double freqHz, double sampleRate, std::size_t skipStartFrames) {
  const double expectedMaxStep = 0.5 * (kTwoPi * freqHz / sampleRate);
  double worstRatio = 0.0;
  const std::size_t frames = interleaved.size() / channels;
  for (std::size_t f = skipStartFrames + 1; f < frames; ++f) {
    const double diff = std::abs(interleaved[f * channels] - interleaved[(f - 1) * channels]);
    worstRatio = std::max(worstRatio, diff / expectedMaxStep);
  }
  return worstRatio;
}

TEST(SoxrResamplerTest, Resamples44100To48000WithDriftAndZeroGlitches) {
  constexpr double inRate = 44100.0;
  constexpr double outRate = 48000.0;
  constexpr std::uint32_t ch = 2;
  constexpr std::size_t outBlock = 480;
  constexpr double skewPpm = 200.0;
  constexpr std::size_t callbacks = 1000;  // 10 seconds

  banix::rt::SpscFrameRing ring(ch, 4096);
  banix::rt::DriftController drift(960.0, 500.0);
  banix::dsp::SoxrResampler resampler(inRate, outRate, ch, outBlock, 500.0);
  ASSERT_TRUE(resampler.valid());

  // Pre-fill ring to target (960 frames) with initial continuous 1000 Hz sine
  double phase = 0.0;
  const double dPhase = kTwoPi * 1000.0 / inRate;
  auto pushSineFrames = [&](std::size_t n) {
    std::vector<float> buf(n * ch);
    for (std::size_t i = 0; i < n; ++i) {
      const float v = static_cast<float>(0.5 * std::sin(phase));
      buf[i * 2] = v;
      buf[i * 2 + 1] = -v;
      phase += dPhase;
    }
    EXPECT_EQ(ring.write(buf.data(), n), n);
  };

  pushSineFrames(960);

  std::vector<float> output(callbacks * outBlock * ch, 0.0f);
  double inFrac = 0.0;
  const double trueInPerCallback =
      static_cast<double>(outBlock) * (inRate / outRate) * (1.0 + skewPpm * 1e-6);

  for (std::size_t c = 0; c < callbacks; ++c) {
    const double fill = static_cast<double>(ring.sizeFrames() + resampler.pendingInputFrames());
    const double factor = drift.update(fill);
    resampler.processFromRing(ring, output.data() + c * outBlock * ch, outBlock, factor);

    inFrac += trueInPerCallback;
    const auto produce = static_cast<std::size_t>(std::floor(inFrac));
    inFrac -= static_cast<double>(produce);
    pushSineFrames(produce);
  }

  EXPECT_EQ(ring.overruns(), 0u);
  EXPECT_EQ(ring.underruns(), 0u);
  EXPECT_EQ(resampler.underruns(), 0u);

  // Skip initial SOXR_VHQ FIR prewarm/transient (480 frames = 10ms) and verify smooth 1 kHz sine continuity
  const double jumpRatio = maxSampleToSampleJumpFromSine(output, ch, 1000.0, outRate, 480);
  EXPECT_LT(jumpRatio, 1.05);

  // Verify signal amplitude reached expected 0.5 peak
  double peak = 0.0;
  for (std::size_t f = 480; f < callbacks * outBlock; ++f) {
    peak = std::max(peak, static_cast<double>(std::abs(output[f * ch])));
  }
  EXPECT_NEAR(peak, 0.5, 0.02);
}

TEST(SoxrResamplerTest, UnderrunZeroFillsAndRecoversWithoutEofLockup) {
  banix::rt::SpscFrameRing ring(2, 4096);
  banix::dsp::SoxrResampler resampler(48000.0, 48000.0, 2, 256, 500.0);
  ASSERT_TRUE(resampler.valid());

  std::vector<float> out(256 * 2, 1.0f);
  // Empty ring triggers smooth underrun
  resampler.processFromRing(ring, out.data(), 256, 1.0);
  EXPECT_EQ(resampler.underruns(), 1u);
  for (float s : out) {
    EXPECT_FLOAT_EQ(s, 0.0f);
  }

  // Subsequent audio still processes normally (EOF was NOT triggered)
  std::vector<float> in(2048 * 2, 0.25f);
  ASSERT_EQ(ring.write(in.data(), 2048), 2048u);
  for (int i = 0; i < 4; ++i) {
    resampler.processFromRing(ring, out.data(), 256, 1.0);
  }
  EXPECT_NEAR(out[255 * 2], 0.25f, 0.01f);
}

TEST(SoxrResamplerTest, Resamples16kHzBluetoothHfpTo48kHzWithJitterZeroUnderruns) {
  constexpr double inRate = 16000.0;
  constexpr double outRate = 48000.0;
  constexpr std::uint32_t ch = 1;
  constexpr std::size_t outBlock = 480;

  banix::rt::SpscFrameRing ring(ch, 8192);
  // 40 ms jitter buffer at 16 kHz = 640 frames (handles bursty Bluetooth HFP packets cleanly)
  banix::rt::DriftController drift(640.0, 500.0);
  banix::dsp::SoxrResampler resampler(inRate, outRate, ch, outBlock, 500.0);
  ASSERT_TRUE(resampler.valid());

  double phase = 0.0;
  const double dPhase = kTwoPi * 500.0 / inRate;
  auto pushFrames = [&](std::size_t n) {
    std::vector<float> buf(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
      buf[i] = 0.4f * static_cast<float>(std::sin(phase));
      phase += dPhase;
    }
    ring.write(buf.data(), n);
  };
  pushFrames(640);

  std::vector<float> output(200 * outBlock, 0.0f);
  for (std::size_t c = 0; c < 200; ++c) {
    if (c % 2 == 0) {
      pushFrames(320);
    }
    const double factor = drift.update(static_cast<double>(ring.sizeFrames() + resampler.pendingInputFrames()));
    resampler.processFromRing(ring, output.data() + c * outBlock, outBlock, factor);
  }

  EXPECT_EQ(resampler.underruns(), 0u);
  EXPECT_LT(maxSampleToSampleJumpFromSine(output, 1, 500.0, outRate, 960), 1.5);
}

}  // namespace
