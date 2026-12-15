#pragma once

#include <algorithm>
#include <cmath>

namespace banix::rt {

// PI controller: ring fill level -> resample ratio factor (input frames consumed per output frame).
// Call once per callback on the consuming thread. All state is local; no allocation.
class DriftController {
public:
  explicit DriftController(double targetFrames, double maxPpm = 500.0) noexcept
      : target_(std::max(1.0, targetFrames)), maxDev_(std::max(0.0, maxPpm) * 1e-6) {}

  // fill > target -> consume slightly faster (ratio > 1); fill < target -> slower.
  double update(double fillFrames) noexcept {
    const double err = (fillFrames - target_) / target_;  // normalized
    // Slow LPF (~670 ms @ 10 ms callbacks) separates sustained clock skew from 10-40 ms WASAPI packet jitter.
    errFilt_ += 0.015 * (err - errFilt_);

    // Deadband: ignore normal <=15% WASAPI packet cadence jitter on fast path, and ignore tiny residual
    // mean ripple (<0.3%) so crystal-locked streams stay at exact 1.0 without audible pitch wobble.
    constexpr double kFastDeadband = 0.15;
    constexpr double kMeanDeadband = 0.003;
    double fastErr = 0.0;
    if (err > kFastDeadband) {
      fastErr = err - kFastDeadband;
    } else if (err < -kFastDeadband) {
      fastErr = err + kFastDeadband;
    }
    double meanErr = 0.0;
    if (errFilt_ > kMeanDeadband) {
      meanErr = errFilt_ - kMeanDeadband;
    } else if (errFilt_ < -kMeanDeadband) {
      meanErr = errFilt_ + kMeanDeadband;
    }
    const double effectiveErr = meanErr + fastErr;

    integ_ = std::clamp(integ_ + effectiveErr * ki_, -maxDev_, maxDev_);  // anti-windup
    const double dev = std::clamp(effectiveErr * kp_ + integ_, -maxDev_, maxDev_);
    smoothed_ += 0.015 * (dev - smoothed_);                               // slew limit: no audible pitch steps
    return 1.0 + smoothed_;
  }

  void reset() noexcept {
    errFilt_ = 0.0;
    integ_ = 0.0;
    smoothed_ = 0.0;
  }

  double targetFrames() const noexcept { return target_; }
  double lastDeviationPpm() const noexcept { return smoothed_ * 1e6; }

private:
  double target_;
  double maxDev_;
  double kp_ = 2.5e-3;
  double ki_ = 1.5e-6;
  double errFilt_ = 0.0;
  double integ_ = 0.0;
  double smoothed_ = 0.0;
};

}  // namespace banix::rt
