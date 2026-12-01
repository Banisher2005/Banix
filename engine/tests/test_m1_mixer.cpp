#include "banix/graph/m1_mixer.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

constexpr double kTwoPi = 2.0 * 3.14159265358979323846;

TEST(M1MixerTest, MixesMonoMicAndStereoAppWithSoftLimiterAndMute) {
  banix::rt::SpscFrameRing micRing(1, 4096);
  banix::rt::SpscFrameRing appRing(2, 4096);
  banix::rt::SpscFrameRing tapRing(2, 4096);

  // Fill both rings with steady DC-offset-free signals
  std::vector<float> micIn(2048, 0.3f);
  std::vector<float> appIn(2048 * 2);
  for (std::size_t i = 0; i < 2048; ++i) {
    appIn[i * 2] = 0.4f;
    appIn[i * 2 + 1] = -0.2f;
  }
  ASSERT_EQ(micRing.write(micIn.data(), 2048), 2048u);
  ASSERT_EQ(appRing.write(appIn.data(), 2048), 2048u);

  banix::graph::MixerInputSpec micSpec{&micRing, 44100.0, 1, 960.0, true};
  banix::graph::MixerInputSpec appSpec{&appRing, 48000.0, 2, 960.0, true};
  banix::graph::M1Mixer mixer(micSpec, appSpec, 48000.0, 2, 512, &tapRing);
  ASSERT_TRUE(mixer.valid());

  std::vector<float> out(480 * 2, 0.0f);
  for (int i = 0; i < 3; ++i) {
    banix::graph::M1Mixer::pullCallback(&mixer, out.data(), 480);
  }

  // Last frame should reflect 0.3 + 0.4 = 0.7 on L, 0.3 - 0.2 = 0.1 on R (linear region <= 0.85)
  EXPECT_NEAR(out[479 * 2], 0.7f, 0.02f);
  EXPECT_NEAR(out[479 * 2 + 1], 0.1f, 0.02f);
  EXPECT_EQ(mixer.callbacks(), 3u);
  EXPECT_EQ(mixer.outputFrames(), 3u * 480u);
  EXPECT_EQ(tapRing.sizeFrames(), 3u * 480u);

  // Test hot-unplug / deactivation of mic: output cleanly drops to app-only without underruns
  mixer.setActive(0, false);
  banix::graph::M1Mixer::pullCallback(&mixer, out.data(), 480);
  EXPECT_NEAR(out[479 * 2], 0.4f, 0.02f);
  EXPECT_NEAR(out[479 * 2 + 1], -0.2f, 0.02f);
  EXPECT_EQ(mixer.resamplerUnderruns(0), 0u);
}

TEST(M1MixerTest, SoftLimiterPreventsHardClippingAboveUnity) {
  banix::rt::SpscFrameRing micRing(2, 4096);
  banix::rt::SpscFrameRing appRing(2, 4096);
  std::vector<float> hot(2048 * 2, 0.9f);
  ASSERT_EQ(micRing.write(hot.data(), 2048), 2048u);
  ASSERT_EQ(appRing.write(hot.data(), 2048), 2048u);

  banix::graph::MixerInputSpec s0{&micRing, 48000.0, 2, 960.0, true};
  banix::graph::MixerInputSpec s1{&appRing, 48000.0, 2, 960.0, true};
  banix::graph::M1Mixer mixer(s0, s1, 48000.0, 2, 512);
  ASSERT_TRUE(mixer.valid());

  std::vector<float> out(480 * 2, 0.0f);
  for (int i = 0; i < 3; ++i) {
    mixer.pull(out.data(), 480);
  }
  for (float v : out) {
    EXPECT_LE(std::abs(v), 1.0f);
  }
  EXPECT_GT(out[479 * 2], 0.95f);
  EXPECT_LT(out[479 * 2], 1.0f);
}

TEST(M1MixerTest, PreservesPureSineBelowLimiterKnee) {
  banix::rt::SpscFrameRing micRing(1, 8192);
  banix::rt::SpscFrameRing appRing(2, 8192);
  std::vector<float> silence(4096, 0.0f);
  micRing.write(silence.data(), 4096);

  std::vector<float> sine(4096 * 2);
  double phase = 0.0;
  const double dPhase = kTwoPi * 1000.0 / 48000.0;
  for (std::size_t i = 0; i < 4096; ++i) {
    const float v = static_cast<float>(0.5 * std::sin(phase));
    sine[i * 2] = v;
    sine[i * 2 + 1] = v;
    phase += dPhase;
  }
  appRing.write(sine.data(), 4096);

  banix::graph::MixerInputSpec s0{&micRing, 48000.0, 1, 960.0, false};
  banix::graph::MixerInputSpec s1{&appRing, 48000.0, 2, 960.0, true};
  banix::graph::M1Mixer mixer(s0, s1, 48000.0, 2, 480);
  ASSERT_TRUE(mixer.valid());

  std::vector<float> out(480 * 2);
  for (int i = 0; i < 4; ++i) {
    mixer.pull(out.data(), 480);
  }
  EXPECT_NEAR(mixer.outputPeak(), 0.5f, 0.01f);
}

}  // namespace
