#include "banix/graph/matrix_mixer.hpp"
#include "banix/dsp/delay_line.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <memory>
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

TEST(RoutingPolicyTest, DoesNotDoublePlayMediaOntoHeadphonesByDefault) {
  RoutingPolicy policy;
  // Media (4) is captured via ProcessInclude from Windows playback already audible on A1;
  // routing Media -> A1 by default causes a ~40ms doubled echo!
  EXPECT_FALSE(policy.snapshot().matrix[static_cast<std::size_t>(SourceRole::Media)][0].enabled);
  EXPECT_TRUE(policy.snapshot().matrix[static_cast<std::size_t>(SourceRole::Media)][2].enabled);
}

TEST(MatrixMixerTest, B1EnforcesMinusOneDbfsCeilingAndVoiceClarityBypassOnMusic) {
  constexpr double rate = 48000.0;
  constexpr double kPi = 3.14159265358979323846;

  banix::rt::SpscFrameRing micRing(1, 16384);
  banix::rt::SpscFrameRing mediaRing(2, 16384);
  banix::rt::SpscFrameRing b1OutRing(2, 16384);

  std::vector<float> micZero(480 * 8, 0.0f);
  std::vector<float> mediaClip(480 * 8 * 2, 0.0f);
  for (std::size_t f = 0; f < 480 * 8; ++f) {
    const double t = static_cast<double>(f) / rate;
    mediaClip[f * 2] = 0.25f * static_cast<float>(std::sin(2.0 * kPi * 440.0 * t));
    mediaClip[f * 2 + 1] = 0.18f * static_cast<float>(std::sin(2.0 * kPi * 1100.0 * t));
  }

  auto runPass = [&](bool clarityOn) {
    micRing.discard(micRing.sizeFrames());
    mediaRing.discard(mediaRing.sizeFrames());
    b1OutRing.discard(b1OutRing.sizeFrames());
    micRing.write(micZero.data(), 480 * 8);
    mediaRing.write(mediaClip.data(), 480 * 8);

    std::vector<MatrixSourceConfig> srcs{
        {0, SourceRole::Mic, &micRing, rate, 1, 960.0, true},
        {4, SourceRole::Media, &mediaRing, rate, 2, 960.0, true},
    };
    std::vector<MatrixBusConfig> buses{
        {0, BusRole::A1, nullptr, true},
        {2, BusRole::B1, &b1OutRing, true},
    };
    MatrixMixer mixer(rate, 2, 480, srcs, buses);
    RoutingPolicy policy;
    policy.setSourceActive(0, true);
    policy.setSourceActive(4, true);
    banix::dsp::MicChainParams mc;
    mc.hpf.enabled = clarityOn;
    mc.rnnoise.enabled = clarityOn;
    mc.gate.enabled = clarityOn;
    mc.compressor.enabled = clarityOn;
    mixer.setMicChainParams(mc);
    mixer.publishRouting(policy.snapshot());

    std::vector<float> a1(480 * 2, 0.0f);
    std::vector<float> b1(480 * 4 * 2, 0.0f);
    for (int i = 0; i < 4; ++i) {
      mixer.processBlock(480, a1.data(), 0);
    }
    EXPECT_EQ(b1OutRing.read(b1.data(), 480 * 4), 480u * 4u);
    return b1;
  };

  const auto b1ClarityOn = runPass(true);
  const auto b1ClarityOff = runPass(false);
  ASSERT_EQ(b1ClarityOn.size(), b1ClarityOff.size());
  for (std::size_t i = 0; i < b1ClarityOn.size(); ++i) {
    EXPECT_NEAR(b1ClarityOn[i], b1ClarityOff[i], 1e-6f);
  }

  // Test -1.0 dBFS limiter ceiling on loud sum (Mic 0.75 + Media 0.75 > 1.0)
  banix::rt::SpscFrameRing micLoud(1, 8192);
  banix::rt::SpscFrameRing mediaLoud(2, 8192);
  banix::rt::SpscFrameRing b1Loud(2, 8192);
  std::vector<float> mLoud(480 * 6, 0.75f);
  std::vector<float> sLoud(480 * 6 * 2, 0.75f);
  micLoud.write(mLoud.data(), 480 * 6);
  mediaLoud.write(sLoud.data(), 480 * 6);
  std::vector<MatrixSourceConfig> lSrcs{
      {0, SourceRole::Mic, &micLoud, rate, 1, 960.0, true},
      {4, SourceRole::Media, &mediaLoud, rate, 2, 960.0, true},
  };
  std::vector<MatrixBusConfig> lBuses{
      {0, BusRole::A1, nullptr, true},
      {2, BusRole::B1, &b1Loud, true},
  };
  MatrixMixer limitMixer(rate, 2, 480, lSrcs, lBuses);
  RoutingPolicy lPolicy;
  lPolicy.setSourceActive(0, true);
  lPolicy.setSourceActive(4, true);
  banix::dsp::MicChainParams cleanMic;
  cleanMic.hpf.enabled = false;
  cleanMic.rnnoise.enabled = false;
  cleanMic.gate.enabled = false;
  cleanMic.compressor.enabled = false;
  cleanMic.limiter.enabled = false;
  limitMixer.setMicChainParams(cleanMic);
  limitMixer.publishRouting(lPolicy.snapshot());
  std::vector<float> tmpA1(480 * 2);
  for (int i = 0; i < 4; ++i) {
    limitMixer.processBlock(480, tmpA1.data(), 0);
  }
  std::vector<float> out(480 * 4 * 2);
  ASSERT_EQ(b1Loud.read(out.data(), 480 * 4), 480u * 4u);
  float peak = 0.0f;
  for (float v : out) peak = std::max(peak, std::abs(v));
  EXPECT_LE(peak, 0.892f);  // -1.0 dBFS ceiling (~0.89125)
  const auto lm = limitMixer.readMeters();
  EXPECT_NE(lm.busClipMask & (1u << 2), 0u);
}

TEST(MatrixMixerTest, AutoDuckingLowersMusicWhenTalkingAndPreservesBalance) {
  constexpr double rate = 48000.0;
  constexpr double kPi = 3.14159265358979323846;

  banix::rt::SpscFrameRing micRing(1, 32768);
  banix::rt::SpscFrameRing mediaRing(2, 32768);
  banix::rt::SpscFrameRing b1Ring(2, 32768);

  std::vector<MatrixSourceConfig> srcs{
      {0, SourceRole::Mic, &micRing, rate, 1, 960.0, true},
      {4, SourceRole::Media, &mediaRing, rate, 2, 960.0, true},
  };
  std::vector<MatrixBusConfig> buses{
      {0, BusRole::A1, nullptr, true},
      {2, BusRole::B1, &b1Ring, true},
  };
  MatrixMixer mixer(rate, 2, 480, srcs, buses);
  RoutingPolicy policy;
  policy.setSourceActive(0, true);
  policy.setSourceActive(4, true);
  policy.setRoute(0, 2, 0.0f, true);
  policy.setRoute(4, 2, 0.0f, true);
  ASSERT_TRUE(policy.snapshot().autoDuckEnabled);  // Default ON (-10 dB)
  banix::dsp::MicChainParams cleanMic;
  cleanMic.hpf.enabled = false;
  cleanMic.rnnoise.enabled = false;
  cleanMic.gate.enabled = false;
  cleanMic.compressor.enabled = false;
  cleanMic.limiter.enabled = false;
  mixer.setMicChainParams(cleanMic);
  mixer.publishRouting(policy.snapshot());

  // Phase A (20 blocks = 200ms): Music 1 kHz @ -12 dBFS, Mic silent -> autoDuckGain stays ~1.0
  std::vector<float> a1(480 * 2, 0.0f);
  std::vector<float> b1(480 * 2, 0.0f);
  std::vector<float> mZero(480, 0.0f);
  std::vector<float> musBlk(480 * 2, 0.0f);
  double musPhase = 0.0;
  const double dMus = 2.0 * kPi * 1000.0 / rate;
  const float musAmp = 0.25f;

  auto feedMusic = [&]() {
    for (int i = 0; i < 480; ++i) {
      const float s = musAmp * static_cast<float>(std::sin(musPhase));
      musBlk[i * 2] = s;
      musBlk[i * 2 + 1] = s;
      musPhase += dMus;
    }
    mediaRing.write(musBlk.data(), 480);
  };

  micRing.write(mZero.data(), 480);
  micRing.write(mZero.data(), 480);
  feedMusic();
  feedMusic();

  for (int b = 0; b < 20; ++b) {
    micRing.write(mZero.data(), 480);
    feedMusic();
    mixer.processBlock(480, a1.data(), 0);
    b1Ring.read(b1.data(), 480);
  }
  EXPECT_NEAR(mixer.readMeters().autoDuckGain, 1.0f, 0.01f);

  // Phase B (15 blocks = 150ms): User talks (-12 dBFS 200 Hz voice) -> music must duck by ~ -10 dB (~0.316)
  std::vector<float> mTalk(480, 0.0f);
  double talkPhase = 0.0;
  const double dTalk = 2.0 * kPi * 200.0 / rate;
  for (int b = 0; b < 15; ++b) {
    for (int i = 0; i < 480; ++i) {
      mTalk[i] = 0.25f * static_cast<float>(std::sin(talkPhase));
      talkPhase += dTalk;
    }
    micRing.write(mTalk.data(), 480);
    feedMusic();
    mixer.processBlock(480, a1.data(), 0);
    b1Ring.read(b1.data(), 480);
  }
  const float duckedGain = mixer.readMeters().autoDuckGain;
  EXPECT_GT(duckedGain, 0.28f);
  EXPECT_LT(duckedGain, 0.36f);  // -10 dB = 0.3162

  // Phase C (120 blocks = 1.2s): Mic goes silent -> music smoothly recovers back above 0.85
  for (int b = 0; b < 120; ++b) {
    micRing.write(mZero.data(), 480);
    feedMusic();
    mixer.processBlock(480, a1.data(), 0);
    b1Ring.read(b1.data(), 480);
  }
  EXPECT_GT(mixer.readMeters().autoDuckGain, 0.85f);

  // Phase D: Auto-duck OFF + Music Balance 0.5 stays 1.0 even while talking
  policy.setAutoDucking(false, -10.0f);
  mixer.publishRouting(policy.snapshot());
  for (int b = 0; b < 80; ++b) {
    micRing.write(mTalk.data(), 480);
    feedMusic();
    mixer.processBlock(480, a1.data(), 0);
    b1Ring.read(b1.data(), 480);
  }
  EXPECT_NEAR(mixer.readMeters().autoDuckGain, 1.0f, 0.01f);
}

TEST(MatrixMixerTest, EightSimultaneousPhysicalOutputsWithDelaysMirroringAndMasterLink) {
  constexpr double rate = 48000.0;
  constexpr std::size_t kBlock = 480;

  banix::rt::SpscFrameRing gameRing(2, 65536);
  std::vector<float> gameFill(kBlock * 80 * 2, 0.4f);
  ASSERT_EQ(gameRing.write(gameFill.data(), kBlock * 80), kBlock * 80);

  // 8 physical buses (0, 1, 4, 5, 6, 7, 8, 9) + B1 (2)
  const std::vector<std::size_t> physBuses{0, 1, 4, 5, 6, 7, 8, 9};
  std::array<std::unique_ptr<banix::rt::SpscFrameRing>, kMaxBuses> outRings;
  std::vector<MatrixBusConfig> busCfgs;
  for (std::size_t b : physBuses) {
    if (b != 0) {
      outRings[b] = std::make_unique<banix::rt::SpscFrameRing>(2, 65536);
    }
    busCfgs.push_back({b, static_cast<BusRole>(b), outRings[b].get(), true});
  }
  outRings[2] = std::make_unique<banix::rt::SpscFrameRing>(2, 65536);
  busCfgs.push_back({2, BusRole::B1, outRings[2].get(), true});

  std::vector<MatrixSourceConfig> srcCfgs{
      {static_cast<std::size_t>(SourceRole::Game), SourceRole::Game, &gameRing, rate, 2, 960.0, true},
  };

  MatrixMixer mixer(rate, 2, kBlock, srcCfgs, busCfgs);

  RoutingPolicy policy;
  ASSERT_EQ(policy.setSourceActive(static_cast<std::size_t>(SourceRole::Game), true), RouteError::Ok);
  ASSERT_EQ(policy.setRoute(static_cast<std::size_t>(SourceRole::Game), 0, 0.0f, true), RouteError::Ok);
  ASSERT_EQ(policy.setRoute(static_cast<std::size_t>(SourceRole::Game), 2, 0.0f, true), RouteError::Ok);
  ASSERT_EQ(policy.setRoute(static_cast<std::size_t>(SourceRole::Game), 9, 0.0f, true), RouteError::Ok);

  // Validation checks: self-mirror, B1 mirror (P1), mirror cycle, and 500 ms delay clamp
  EXPECT_EQ(policy.setBusMirrorSource(1, 1), RouteError::InvalidBus);
  EXPECT_EQ(policy.setBusMirrorSource(2, 0), RouteError::MixMinusViolation);
  EXPECT_EQ(policy.setBusMirrorSource(4, 1), RouteError::Ok);
  EXPECT_EQ(policy.setBusMirrorSource(1, 4), RouteError::CycleDetected);
  EXPECT_EQ(policy.setBusMirrorSource(4, -1), RouteError::Ok);
  ASSERT_EQ(policy.setBusDelayMs(5, 650.0f), RouteError::Ok);
  EXPECT_FLOAT_EQ(policy.snapshot().buses[5].delayMs, 500.0f);

  // Configure 8 active physical outputs with independent gains, delays (up to 500 ms), mutes, mirror & master link
  for (std::size_t b : physBuses) {
    ASSERT_EQ(policy.setBusActive(b, true), RouteError::Ok);
  }
  ASSERT_EQ(policy.setBusMirrorSource(1, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusGainDb(1, -6.0206f), RouteError::Ok);  // 0.5x

  ASSERT_EQ(policy.setBusMirrorSource(4, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusDelayMs(4, 300.0f), RouteError::Ok);  // 300 ms (>250 ms)

  ASSERT_EQ(policy.setBusMirrorSource(5, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusDelayMs(5, 500.0f), RouteError::Ok);  // 500 ms max

  ASSERT_EQ(policy.setBusMirrorSource(6, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusMuted(6, true), RouteError::Ok);

  ASSERT_EQ(policy.setBusMirrorSource(7, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusLinkedToMaster(7, false), RouteError::Ok);  // Unlinked from master

  ASSERT_EQ(policy.setBusMirrorSource(8, 0), RouteError::Ok);
  ASSERT_EQ(policy.setBusGainDb(8, 3.0103f), RouteError::Ok);  // ~1.414x
  ASSERT_EQ(policy.setBusDelayMs(8, 10.0f), RouteError::Ok);

  ASSERT_EQ(policy.setBusGainDb(9, -12.0412f), RouteError::Ok);  // 0.25x (direct route, not mirrored)

  mixer.publishRouting(policy.snapshot());

  std::vector<float> a1(kBlock * 2, 0.0f);
  std::vector<float> tmp(kBlock * 2, 0.0f);
  auto readLastSample = [&](std::size_t b) {
    const std::size_t avail = outRings[b]->sizeFrames();
    if (avail > kBlock) outRings[b]->discard(avail - kBlock);
    const std::size_t got = outRings[b]->read(tmp.data(), kBlock);
    return got > 0 ? tmp[(got - 1) * 2] : 0.0f;
  };

  // Phase 1a: Run 5 blocks (50 ms)
  for (int i = 0; i < 5; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_NEAR(a1[(kBlock - 1) * 2], 0.4f, 0.02f);
  EXPECT_NEAR(readLastSample(1), 0.2f, 0.02f);
  EXPECT_FLOAT_EQ(readLastSample(4), 0.0f);  // 300 ms delay still zero
  EXPECT_FLOAT_EQ(readLastSample(5), 0.0f);  // 500 ms delay still zero
  EXPECT_FLOAT_EQ(readLastSample(6), 0.0f);  // Muted
  EXPECT_NEAR(readLastSample(7), 0.4f, 0.02f);
  EXPECT_NEAR(readLastSample(8), 0.565f, 0.03f);
  EXPECT_NEAR(readLastSample(9), 0.1f, 0.015f);
  EXPECT_NEAR(readLastSample(2), 0.4f, 0.02f);

  // Phase 1b: Run 30 more blocks (total 350 ms) -> 300 ms delay arrives, 500 ms still zero
  for (int i = 0; i < 30; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_NEAR(readLastSample(4), 0.4f, 0.02f);
  EXPECT_FLOAT_EQ(readLastSample(5), 0.0f);

  // Phase 1c: Run 20 more blocks (total 550 ms) -> 500 ms delay arrives
  for (int i = 0; i < 20; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_NEAR(readLastSample(5), 0.4f, 0.02f);

  // Phase 2: Muting A1 (bus 0) must NOT silence buses mirroring A1's pre-gain/pre-delay mix
  ASSERT_EQ(policy.setBusMuted(0, true), RouteError::Ok);
  mixer.publishRouting(policy.snapshot());
  for (int i = 0; i < 2; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_FLOAT_EQ(a1[(kBlock - 1) * 2], 0.0f);
  EXPECT_NEAR(readLastSample(1), 0.2f, 0.02f);
  EXPECT_NEAR(readLastSample(7), 0.4f, 0.02f);
  ASSERT_EQ(policy.setBusMuted(0, false), RouteError::Ok);

  // Phase 3: Linked physical master gain (-6 dB) scales linked physical buses only (not unlinked bus 7 or B1)
  policy.setPhysicalMasterGainDb(-6.0206f);
  mixer.publishRouting(policy.snapshot());
  for (int i = 0; i < 2; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_NEAR(a1[(kBlock - 1) * 2], 0.2f, 0.02f);
  EXPECT_NEAR(readLastSample(1), 0.1f, 0.015f);
  EXPECT_NEAR(readLastSample(7), 0.4f, 0.02f);  // Unlinked physical stays 0.4
  EXPECT_NEAR(readLastSample(2), 0.4f, 0.02f);  // Virtual mic B1 unaffected

  // Phase 4: Linked physical master mute silences linked physical buses only
  policy.setPhysicalMasterMuted(true);
  mixer.publishRouting(policy.snapshot());
  for (int i = 0; i < 2; ++i) {
    mixer.processBlock(kBlock, a1.data(), 0);
  }
  EXPECT_FLOAT_EQ(a1[(kBlock - 1) * 2], 0.0f);
  EXPECT_FLOAT_EQ(readLastSample(1), 0.0f);
  EXPECT_FLOAT_EQ(readLastSample(9), 0.0f);
  EXPECT_NEAR(readLastSample(7), 0.4f, 0.02f);  // Unlinked physical stays live
  EXPECT_NEAR(readLastSample(2), 0.4f, 0.02f);  // B1 stays live
}

}  // namespace
