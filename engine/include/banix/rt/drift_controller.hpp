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
    const double err = (fillFrames - target_) / target_;         // normalized
    integ_ = std::clamp(integ_ + err * ki_, -maxDev_, maxDev_);   // anti-windup
    const double dev = std::clamp(err * kp_ + integ_, -maxDev_, maxDev_);
    smoothed_ += 0.02 * (dev - smoothed_);                        // slew limit: no audible pitch steps
    return 1.0 + smoothed_;
  }

  void reset() noexcept {
    integ_ = 0.0;
    smoothed_ = 0.0;
  }

  double targetFrames() const noexcept { return target_; }
  double lastDeviationPpm() const noexcept { return smoothed_ * 1e6; }

private:
  double target_;
  double maxDev_;
  double kp_ = 5.0e-3;
  double ki_ = 2.5e-6;
  double integ_ = 0.0;
  double smoothed_ = 0.0;
};

}  // namespace banix::rt
