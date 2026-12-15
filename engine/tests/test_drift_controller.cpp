#include "banix/rt/drift_controller.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>

namespace {

using banix::rt::DriftController;

struct SkewSimResult {
  double finalFillBeforePull = 0.0;
  double minFillAfterPull = 0.0;
  double maxFillBeforePull = 0.0;
  double finalPpm = 0.0;
  double maxStepPpm = 0.0;
  double steadyMaxStepPpm = 0.0;
  bool underrun = false;
  bool overrun = false;
};

SkewSimResult runClosedLoopSim(double inRate, double outRate, double skewPpm,
                               std::size_t outBlockFrames, std::size_t ringCapacityFrames,
                               double targetFillFrames, std::size_t callbacks) {
  DriftController ctrl(targetFillFrames, 500.0);
  double fill = targetFillFrames;
  double inFrac = 0.0;

  const double nominalRatio = inRate / outRate;
  const double trueInPerOutCallback =
      static_cast<double>(outBlockFrames) * nominalRatio * (1.0 + skewPpm * 1e-6);

  SkewSimResult res{};
  res.minFillAfterPull = fill;
  res.maxFillBeforePull = fill;
  double prevRatio = 1.0;

  for (std::size_t i = 0; i < callbacks; ++i) {
    // Consumer sees current ring fill before pulling its block
    res.maxFillBeforePull = std::max(res.maxFillBeforePull, fill);
    res.finalFillBeforePull = fill;

    const double driftFactor = ctrl.update(fill);
    const double stepPpm = std::abs(driftFactor - prevRatio) * 1e6;
    res.maxStepPpm = std::max(res.maxStepPpm, stepPpm);
    if (i > callbacks / 2) {
      res.steadyMaxStepPpm = std::max(res.steadyMaxStepPpm, stepPpm);
    }
    prevRatio = driftFactor;

    const double consumed = static_cast<double>(outBlockFrames) * nominalRatio * driftFactor;
    fill -= consumed;
    if (fill < 0.0) {
      res.underrun = true;
      fill = 0.0;
    }
    res.minFillAfterPull = std::min(res.minFillAfterPull, fill);
    res.finalPpm = ctrl.lastDeviationPpm();

    // Producer pushes frames arriving over the interval before next pull
    inFrac += trueInPerOutCallback;
    const auto produced = static_cast<double>(std::floor(inFrac));
    inFrac -= produced;
    fill += produced;
    if (fill > static_cast<double>(ringCapacityFrames)) {
      res.overrun = true;
      fill = static_cast<double>(ringCapacityFrames);
    }
  }
  return res;
}

TEST(DriftControllerTest, TracksPositive200PpmSkewFrom44100To48000) {
  // 10 ms callbacks (480 frames @ 48 kHz), 60000 callbacks = 10 minutes
  const auto res = runClosedLoopSim(44100.0, 48000.0, +200.0, 480, 4096, 960.0, 60000);
  EXPECT_FALSE(res.underrun);
  EXPECT_FALSE(res.overrun);
  EXPECT_GT(res.minFillAfterPull, 450.0);
  EXPECT_LT(res.maxFillBeforePull, 1200.0);
  EXPECT_NEAR(res.finalFillBeforePull, 960.0, 5.0);
  EXPECT_NEAR(res.finalPpm, +200.0, 1.0);
  EXPECT_LT(res.maxStepPpm, 15.0);
  EXPECT_LT(res.steadyMaxStepPpm, 1.0);
}

TEST(DriftControllerTest, TracksNegative200PpmSkewFrom44100To48000) {
  const auto res = runClosedLoopSim(44100.0, 48000.0, -200.0, 480, 4096, 960.0, 60000);
  EXPECT_FALSE(res.underrun);
  EXPECT_FALSE(res.overrun);
  EXPECT_GT(res.minFillAfterPull, 450.0);
  EXPECT_LT(res.maxFillBeforePull, 1200.0);
  EXPECT_NEAR(res.finalFillBeforePull, 960.0, 5.0);
  EXPECT_NEAR(res.finalPpm, -200.0, 1.0);
  EXPECT_LT(res.maxStepPpm, 15.0);
  EXPECT_LT(res.steadyMaxStepPpm, 1.0);
}

TEST(DriftControllerTest, ClampsAtMaxPpmAndResetsCleanly) {
  DriftController ctrl(1000.0, 500.0);
  for (int i = 0; i < 5000; ++i) {
    const double r = ctrl.update(5000.0);
    EXPECT_LE(r, 1.0005 + 1e-12);
    EXPECT_GE(r, 0.9995 - 1e-12);
  }
  EXPECT_NEAR(ctrl.lastDeviationPpm(), 500.0, 1.0);
  ctrl.reset();
  EXPECT_DOUBLE_EQ(ctrl.lastDeviationPpm(), 0.0);
}

TEST(DriftControllerTest, IgnoresNormalWasapiPacketJitterWithoutModulatingRate) {
  DriftController ctrl(2160.0, 500.0);
  for (int i = 0; i < 500; ++i) {
    // Alternating +/-14% packet cadence jitter (10-20 ms WASAPI burstiness) with zero mean skew
    const double fill = (i % 2 == 0) ? (2160.0 * 1.14) : (2160.0 * 0.86);
    const double r = ctrl.update(fill);
    EXPECT_DOUBLE_EQ(r, 1.0);
    EXPECT_DOUBLE_EQ(ctrl.lastDeviationPpm(), 0.0);
  }
}

}  // namespace
