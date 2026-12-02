#include "banix/graph/matrix_mixer.hpp"
#include "banix/dsp/delay_line.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

using banix::graph::BusRole;
using banix::graph::kMaxBuses;
using banix::graph::kMaxSources;
using banix::graph::MatrixBusConfig;
using banix::graph::MatrixMixer;
using banix::graph::MatrixSourceConfig;
using banix::graph::RouteError;
using banix::graph::RoutingPolicy;
using banix::graph::SourceRole;

TEST(DelayLineTest, DelaysSignalByExactSampleCount) {
  banix::dsp::DelayLine delay(48000.0, 2, 100.0f);
  delay.setDelayMs(10.0f);  // 480 frames @ 48 kHz
  EXPECT_NEAR(delay.delayMs(), 10.0f, 0.05f);

  std::vector<float> buf(960 * 2, 0.0f);
  buf[0] = 0.75f;
  buf[1] = -0.5f;
  delay.process(buf.data(), 960);

  // Impulse at frame 0 must appear at frame 480
  EXPECT_FLOAT_EQ(buf[0], 0.0f);
  EXPECT_FLOAT_EQ(buf[479 * 2], 0.0f);
  EXPECT_FLOAT_EQ(buf[480 * 2], 0.75f);
  EXPECT_FLOAT_EQ(buf[480 * 2 + 1], -0.5f);
}

TEST(RoutingPolicyTest, EnforcesB1MixMinusAndRejectsDagCycles) {
  RoutingPolicy policy;

  // Pitfall P1: Chat (index 3) -> B1 (index 2) must be rejected
  EXPECT_EQ(policy.setRoute(3, 2, 0.0f, true), RouteError::MixMinusViolation);
  EXPECT_FALSE(policy.snapshot().matrix[3][2].enabled);

  // Reassigning source role to Chat while routed to B1 must also be rejected
  EXPECT_EQ(policy.setRoute(4, 2, 0.0f, true), RouteError::Ok);
  EXPECT_EQ(policy.setSourceRole(4, SourceRole::Chat), RouteError::MixMinusViolation);

  // Cycle rejection: Bus A1 (0) feeds Source Game (2) externally; enabling Game -> A1 creates cycle
  EXPECT_EQ(policy.setRoute(2, 0, 0.0f, true), RouteError::Ok);
  EXPECT_EQ(policy.setExternalFeedbackLink(0, 2, true), RouteError::CycleDetected);

  // If Game -> A1 is disabled first, external link A1 -> Game succeeds, and re-enabling Game -> A1 fails
  EXPECT_EQ(policy.setRoute(2, 0, 0.0f, false), RouteError::Ok);
  EXPECT_EQ(policy.setExternalFeedbackLink(0, 2, true), RouteError::Ok);
  EXPECT_EQ(policy.setRoute(2, 0, 0.0f, true), RouteError::CycleDetected);
}

TEST(MatrixMixerTest, RoutesMultiBusWithDelayAndEnforcesMixMinus) {
  banix::rt::SpscFrameRing gameRing(2, 8192);
  banix::rt::SpscFrameRing chatRing(2, 8192);
  banix::rt::SpscFrameRing b1OutRing(2, 8192);

  std::vector<float> gameIn(4096 * 2, 0.3f);
  std::vector<float> chatIn(4096 * 2, 0.4f);
  ASSERT_EQ(gameRing.write(gameIn.data(), 4096), 4096u);
  ASSERT_EQ(chatRing.write(chatIn.data(), 4096), 4096u);

  std::vector<MatrixSourceConfig> srcs{
      {static_cast<std::size_t>(SourceRole::Game), SourceRole::Game, &gameRing, 48000.0, 2, 960.0, true},
      {static_cast<std::size_t>(SourceRole::Chat), SourceRole::Chat, &chatRing, 48000.0, 2, 960.0, true},
  };
  std::vector<MatrixBusConfig> buses{
      {0, BusRole::A1, nullptr, true},
      {2, BusRole::B1, &b1OutRing, true},
  };

  MatrixMixer mixer(48000.0, 2, 480, srcs, buses);
  RoutingPolicy policy;
  ASSERT_EQ(policy.setSourceActive(static_cast<std::size_t>(SourceRole::Game), true), RouteError::Ok);
  ASSERT_EQ(policy.setSourceActive(static_cast<std::size_t>(SourceRole::Chat), true), RouteError::Ok);
  ASSERT_EQ(policy.setBusDelayMs(0, 10.0f), RouteError::Ok);  // 480 frames delay on A1
  mixer.publishRouting(policy.snapshot());

  std::vector<float> a1Block0(480 * 2, 1.0f);
  std::vector<float> a1Block1(480 * 2, 0.0f);
  std::vector<float> a1Block2(480 * 2, 0.0f);
  std::vector<float> b1Out(480 * 2, 0.0f);

  // Pull 3 blocks so resampler & 10ms (480-frame) delay line reach steady state
  mixer.processBlock(480, a1Block0.data(), 0);
  // First 480 frames on A1 must be zero due to 10 ms delay line
  for (float s : a1Block0) {
    EXPECT_FLOAT_EQ(s, 0.0f);
  }
  mixer.processBlock(480, a1Block1.data(), 0);
  mixer.processBlock(480, a1Block2.data(), 0);

  // A1 gets Game (0.3) + Chat (0.4) = 0.7
  EXPECT_NEAR(a1Block2[479 * 2], 0.7f, 0.02f);

  // B1 got 3 * 480 = 1440 frames; read last block and verify Chat (0.4) is excluded (only Game = 0.3)
  ASSERT_EQ(b1OutRing.discard(960), 960u);
  ASSERT_EQ(b1OutRing.read(b1Out.data(), 480), 480u);
  EXPECT_NEAR(b1Out[479 * 2], 0.3f, 0.02f);

  const auto meters = mixer.readMeters();
  EXPECT_GT(meters.busPeak[0], 0.65f);
  EXPECT_GT(meters.busPeak[2], 0.25f);
  EXPECT_LT(meters.busPeak[2], 0.35f);
}

TEST(MatrixMixerTest, MuteSilencesOutputToZeroAndComputesPreGateRawMic32Bands) {
  constexpr double rate = 48000.0;
  constexpr double kPi = 3.14159265358979323846;

  banix::rt::SpscFrameRing micRing(1, 8192);
  banix::rt::SpscFrameRing gameRing(2, 8192);
  banix::rt::SpscFrameRing b1OutRing(2, 8192);

  std::vector<float> micBuf(480 * 4);
  std::vector<float> gameBuf(480 * 4 * 2);
  for (std::size_t f = 0; f < 480 * 4; ++f) {
    micBuf[f] = 0.4f * static_cast<float>(std::sin(2.0 * kPi * 1000.0 * static_cast<double>(f) / rate));
    const float g = 0.35f * static_cast<float>(std::sin(2.0 * kPi * 440.0 * static_cast<double>(f) / rate));
    gameBuf[f * 2] = g;
    gameBuf[f * 2 + 1] = g;
  }
  micRing.write(micBuf.data(), micBuf.size());
  gameRing.write(gameBuf.data(), gameBuf.size() / 2);

  std::vector<MatrixSourceConfig> sources{
      {0, SourceRole::Mic, &micRing, rate, 1, 960.0, true},
      {2, SourceRole::Game, &gameRing, rate, 2, 960.0, true},
  };
  std::vector<MatrixBusConfig> buses{
      {0, BusRole::A1, nullptr, true},
      {2, BusRole::B1, &b1OutRing, true},
  };
  MatrixMixer mixer(rate, 2, 480, sources, buses);

  RoutingPolicy policy;
  policy.setSourceActive(0, true);
  policy.setSourceActive(2, true);
  policy.setSourceMuted(0, true);  // Mic muted on outputs, yet raw meter + 32 bands must stay live!
  policy.setRoute(2, 0, 0.0f, true);
  policy.setRoute(2, 2, 0.0f, true);

  banix::dsp::MicChainParams mc;
  mc.gate.enabled = true;
  mc.gate.openThresholdDb = -10.0f;  // Gate forces closed; raw level still measures pre-gate!
  mixer.setMicChainParams(mc);
  mixer.publishRouting(policy.snapshot());

  std::vector<float> a1Out(480 * 2, 0.0f);
  for (int i = 0; i < 3; ++i) {
    mixer.processBlock(480, a1Out.data(), 0);
  }
  const auto mBeforeMute = mixer.readMeters();
  EXPECT_GT(mBeforeMute.micRawLevel, 0.1f);
  float bandMax = 0.0f;
  std::size_t peakBin = 0;
  for (std::size_t b = 0; b < 32; ++b) {
    if (mBeforeMute.micBands[b] > bandMax) {
      bandMax = mBeforeMute.micBands[b];
      peakBin = b;
    }
  }
  EXPECT_GT(bandMax, 0.05f);
  EXPECT_GT(peakBin, 5u);
  EXPECT_LT(peakBin, 24u);
  EXPECT_FLOAT_EQ(mBeforeMute.sourcePeak[0], 0.0f);
  EXPECT_GT(mBeforeMute.busPeak[0], 0.15f);

  // Now mute Game (source 2) and verify A1 output & meters drop to 0.0
  policy.setSourceMuted(2, true);
  mixer.publishRouting(policy.snapshot());
  b1OutRing.discard(b1OutRing.sizeFrames());
  mixer.processBlock(480, a1Out.data(), 0);
  const auto mMuted = mixer.readMeters();
  EXPECT_FLOAT_EQ(mMuted.busPeak[0], 0.0f);
  EXPECT_FLOAT_EQ(mMuted.busPeak[2], 0.0f);
}

}  // namespace
