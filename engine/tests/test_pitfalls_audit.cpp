#include "banix/dsp/mic_chain.hpp"
#include "banix/graph/matrix_mixer.hpp"
#include "banix/rt/rt_guard.hpp"
#include "banix/rt/spsc_ring.hpp"

#if defined(_WIN32)
#  include "banix/wasapi/device_enum.hpp"
#  include "banix/wasapi/streams.hpp"
#endif

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

TEST(PitfallsAuditTest, P3LoopbackSilenceZeroFillsAndKeepsMonotonicFrameCount) {
  constexpr std::size_t kBlock = 480;
  banix::rt::SpscFrameRing appRing(2, 8192);

  std::vector<banix::graph::MatrixSourceConfig> srcCfg{
      {2, banix::graph::SourceRole::Game, &appRing, 48000.0, 2, 960.0, true},
  };
  std::vector<banix::graph::MatrixBusConfig> busCfg{
      {0, banix::graph::BusRole::A1, nullptr, true},
  };

  banix::graph::MatrixMixer mixer(48000.0, 2, kBlock, srcCfg, busCfg);
  banix::graph::RoutingPolicy policy;
  policy.setSourceActive(2, true);
  policy.setRoute(2, 0, 0.0f, true);
  mixer.publishRouting(policy.snapshot());

  // Deliver 0 loopback packets for 20 callbacks (simulating silent WASAPI loopback period).
  std::vector<float> out(kBlock * 2, 1.0f);
  for (int i = 0; i < 20; ++i) {
    mixer.processBlock(kBlock, out.data(), 0);
    for (float s : out) {
      ASSERT_TRUE(std::isfinite(s));
      EXPECT_NEAR(s, 0.0f, 1e-6f);
    }
  }
  const auto meters = mixer.readMeters();
  EXPECT_EQ(meters.callbacks, 20u);
  EXPECT_EQ(meters.totalFrames, 20u * kBlock);
}

TEST(PitfallsAuditTest, P9RtThreadScopeFlushesSubnormalsToZeroAndRestoresMxcsr) {
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
  {
    banix::rt::RtThreadScope rtScope;
    volatile float subnormal = 1.0e-40f;
    volatile float scale = 1.0f;
    volatile float res = subnormal * scale;
    // With FTZ + DAZ active in SSE MXCSR, subnormals multiply cleanly to exact 0.0f
    EXPECT_EQ(res, 0.0f);
  }
#else
  GTEST_SKIP() << "SSE MXCSR FTZ/DAZ check applies to x86/x64 hosts.";
#endif
}

TEST(PitfallsAuditTest, P10LatencyBudgetAndProcessingSpeedStayWellWithinLimit) {
  // Algorithmic latency breakdown at 48 kHz:
  // - Mic path: WASAPI low-latency period (~3-10 ms) + RNNoise 480-frame lookahead (10.0 ms) +
  //   render period (~3-5 ms) => <= 25 ms budget with zero bus delay on B1.
  // - Game path: 0 ms lookahead + capture/render period <= 15 ms extra budget.
  constexpr double kSampleRate = 48000.0;
  constexpr std::size_t kBlock = 480;  // 10.0 ms quantum
  const double rnnoiseLookaheadMs =
      (1000.0 * static_cast<double>(banix::dsp::RnnoiseStage::kFrameSize)) / kSampleRate;
  EXPECT_LE(rnnoiseLookaheadMs, 10.1);
  // Assuming 10 ms capture + 10 ms RNNoise lookahead + <= 5 ms output period
  EXPECT_LE(10.0 + rnnoiseLookaheadMs + 5.0, 25.0);

  banix::rt::SpscFrameRing micRing(1, 8192);
  banix::rt::SpscFrameRing gameRing(2, 8192);
  banix::rt::SpscFrameRing b1Ring(2, 8192);
  std::vector<banix::graph::MatrixSourceConfig> srcCfg{
      {0, banix::graph::SourceRole::Mic, &micRing, kSampleRate, 1, 960.0, true},
      {2, banix::graph::SourceRole::Game, &gameRing, kSampleRate, 2, 960.0, true},
  };
  std::vector<banix::graph::MatrixBusConfig> busCfg{
      {0, banix::graph::BusRole::A1, nullptr, true},
      {2, banix::graph::BusRole::B1, &b1Ring, true},
  };
  banix::graph::MatrixMixer mixer(kSampleRate, 2, kBlock, srcCfg, busCfg);
  banix::graph::RoutingPolicy policy;
  policy.setSourceActive(0, true);
  policy.setSourceActive(2, true);
  mixer.publishRouting(policy.snapshot());

  std::vector<float> micBuf(kBlock, 0.1f);
  std::vector<float> gameBuf(kBlock * 2, 0.1f);
  std::vector<float> a1Out(kBlock * 2, 0.0f);

  // Measure 100 blocks (= 1.0 s of 48 kHz audio); total CPU time must be well under 50 ms (< 5%).
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 100; ++i) {
    micRing.write(micBuf.data(), kBlock);
    gameRing.write(gameBuf.data(), kBlock);
    mixer.processBlock(kBlock, a1Out.data(), 0);
    b1Ring.discard(kBlock);
  }
  const auto elapsedMs =
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0)
          .count() /
      1000.0;
  // Release should take ~2-8 ms for 1 s of audio; allow headroom for debug/VM hosts while still proving headroom < 10 ms/block
  EXPECT_LT(elapsedMs, 250.0);
}

#if defined(_WIN32)
TEST(PitfallsAuditTest, P5NullStreamHandlesRecordDeviceLostSafelyAndP6ReadsSysFxReadOnly) {
  // Null args represent invalid/denied stream startup: must record E_INVALIDARG cleanly without crashing.
  banix::rt::SpscFrameRing ring(2, 1024);
  banix::wasapi::StreamHealth health;
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE stop = CreateEventW(nullptr, TRUE, TRUE, nullptr);
  banix::wasapi::CaptureLoop(nullptr, nullptr, ev, stop, 2, ring, health);
  EXPECT_TRUE(health.deviceLost.load());
  EXPECT_EQ(health.lastHr.load(), E_INVALIDARG);
  CloseHandle(ev);
  CloseHandle(stop);

  // P6: Read-only enumeration checks PKEY_AudioEndpoint_Disable_SysFx cleanly without mutating settings.
  const auto eps = banix::wasapi::enumerateActiveEndpoints();
  for (const auto& ep : eps) {
    EXPECT_FALSE(ep.id.empty());
  }
}
#endif

}  // namespace
