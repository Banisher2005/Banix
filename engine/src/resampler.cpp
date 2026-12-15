#include "banix/dsp/resampler.hpp"

#include <soxr.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace banix::dsp {

SoxrResampler::SoxrResampler(double inRate, double outRate, std::uint32_t channels,
                             std::size_t maxOutBlockFrames, double maxSkewPpm)
    : inRate_(std::max(1.0, inRate)),
      outRate_(std::max(1.0, outRate)),
      nominalRatio_(inRate_ / outRate_),
      minDrift_(1.0 - std::clamp(maxSkewPpm, 0.0, 50000.0) * 1e-6),
      maxDrift_(1.0 + std::clamp(maxSkewPpm, 0.0, 50000.0) * 1e-6),
      channels_(std::max<std::uint32_t>(1, channels)),
      maxOutBlockFrames_(std::max<std::size_t>(1, maxOutBlockFrames)),
      maxInFrames_(static_cast<std::size_t>(
                       std::ceil(static_cast<double>(maxOutBlockFrames_) * nominalRatio_ * maxDrift_)) +
                   256),
      inBuf_(maxInFrames_ * channels_, 0.0f),
      prewarmOut_(64 * channels_, 0.0f) {
  const double maxIoRatio = std::max(1.01, nominalRatio_ * maxDrift_ * 1.005);

  soxr_io_spec_t io = soxr_io_spec(SOXR_FLOAT32_I, SOXR_FLOAT32_I);
  soxr_quality_spec_t q = soxr_quality_spec(SOXR_VHQ, SOXR_VR);
  soxr_runtime_spec_t rt = soxr_runtime_spec(1);

  soxr_error_t err = nullptr;
  soxr_ = soxr_create(maxIoRatio, 1.0, channels_, &err, &io, &q, &rt);
  if (err || !soxr_) {
    if (soxr_) {
      soxr_delete(soxr_);
      soxr_ = nullptr;
    }
    return;
  }

  if (soxr_set_io_ratio(soxr_, nominalRatio_, 0) != nullptr) {
    soxr_delete(soxr_);
    soxr_ = nullptr;
    return;
  }

  // Pre-warm vr32 internal FIFOs and FIR preload to steady-state latency so RT callback 0
  // produces full blocks without draining the upstream SPSC ring into libsoxr's internal delay line.
  std::fill(inBuf_.begin(), inBuf_.end(), 0.0f);
  // Step in multiples of 160 output frames (44.1/48k = 147/160 exact integer ratio!)
  const std::size_t outChunk = std::clamp<std::size_t>(maxOutBlockFrames_, 64, 320);
  const std::size_t inChunk = std::clamp<std::size_t>(
      static_cast<std::size_t>(std::llround(static_cast<double>(outChunk) * nominalRatio_)), 1,
      maxInFrames_);
  if (prewarmOut_.size() < outChunk * channels_) {
    prewarmOut_.assign(outChunk * channels_, 0.0f);
  }
  int steadyHits = 0;
  for (int i = 0; i < 64 && steadyHits < 3; ++i) {
    std::size_t idone = 0;
    std::size_t odone = 0;
    if (soxr_process(soxr_, inBuf_.data(), inChunk, &idone, prewarmOut_.data(), outChunk, &odone) !=
        nullptr) {
      break;
    }
    if (odone == outChunk) {
      ++steadyHits;
    }
  }
}

SoxrResampler::~SoxrResampler() {
  if (soxr_) {
    soxr_delete(soxr_);
    soxr_ = nullptr;
  }
}

std::size_t SoxrResampler::processFromRing(rt::SpscFrameRing& ring, float* out,
                                           std::size_t outFrames, double driftFactor) noexcept {
  if (!out || outFrames == 0) {
    return 0;
  }
  if (!soxr_) {
    std::memset(out, 0, outFrames * channels_ * sizeof(float));
    return 0;
  }

  const double clampedDrift = std::clamp(driftFactor, minDrift_, maxDrift_);
  const bool unityLocked =
      (std::abs(inRate_ - outRate_) < 0.5 && std::abs(clampedDrift - 1.0) < 1e-7);
  const double ioRatio = unityLocked ? 1.0 : (nominalRatio_ * clampedDrift);

  std::size_t totalOut = 0;
  std::size_t realOut = 0;

  // Handle arbitrary outFrames by capping each inner slice to maxOutBlockFrames_
  while (totalOut < outFrames) {
    const std::size_t blockTarget = std::min(maxOutBlockFrames_, outFrames - totalOut);
    soxr_set_io_ratio(soxr_, ioRatio, blockTarget);

    std::size_t blockOut = 0;
    bool hadUnderrunThisBlock = false;

    for (int iter = 0; iter < 32 && blockOut < blockTarget; ++iter) {
      const std::size_t remOut = blockTarget - blockOut;
      if (pendingCount_ == 0) {
        pendingOffset_ = 0;
      } else if (pendingOffset_ > 0) {
        std::memmove(inBuf_.data(), inBuf_.data() + pendingOffset_ * channels_,
                     pendingCount_ * channels_ * sizeof(float));
        pendingOffset_ = 0;
      }

      std::size_t idone = 0;
      std::size_t odone = 0;

      // Always drain any surplus samples already buffered inside soxr before pulling from ring.
      if (iter == 0) {
        const soxr_error_t drainErr =
            soxr_process(soxr_, inBuf_.data(), 0, &idone,
                         out + (totalOut + blockOut) * channels_, remOut, &odone);
        blockOut += odone;
        if (odone > 0) {
          realOut += odone;
        }
        if (drainErr != nullptr || blockOut >= blockTarget) {
          continue;
        }
      }

      const std::size_t stillNeedOut = blockTarget - blockOut;
      // Use floor() so we never over-feed soxr's internal FIFO beyond what the output block needs.
      const std::size_t estIn = std::clamp<std::size_t>(
          static_cast<std::size_t>(std::floor(static_cast<double>(stillNeedOut) * ioRatio)), 1,
          maxInFrames_);

      if (pendingCount_ < estIn) {
        const std::size_t toRead = estIn - pendingCount_;
        const std::size_t got = ring.read(inBuf_.data() + pendingCount_ * channels_, toRead);
        pendingCount_ += got;
      }

      if (pendingCount_ == 0) {
        // True underrun: feed silence through resampler so output decays smoothly.
        std::memset(inBuf_.data(), 0, estIn * channels_ * sizeof(float));
        pendingCount_ = estIn;
        pendingOffset_ = 0;
        if (!hadUnderrunThisBlock) {
          ++underruns_;
          hadUnderrunThisBlock = true;
        }
      }

      const soxr_error_t err =
          soxr_process(soxr_, inBuf_.data() + pendingOffset_ * channels_, pendingCount_, &idone,
                       out + (totalOut + blockOut) * channels_, stillNeedOut, &odone);
      pendingOffset_ += idone;
      pendingCount_ -= idone;
      if (pendingCount_ == 0) {
        pendingOffset_ = 0;
      }
      blockOut += odone;

      if (!hadUnderrunThisBlock) {
        realOut += odone;
      }

      if (err != nullptr || (idone == 0 && odone == 0)) {
        const std::size_t left = blockTarget - blockOut;
        if (left > 0) {
          std::memset(out + (totalOut + blockOut) * channels_, 0,
                      left * channels_ * sizeof(float));
          blockOut += left;
        }
        break;
      }
    }

    if (blockOut < blockTarget) {
      std::memset(out + (totalOut + blockOut) * channels_, 0,
                  (blockTarget - blockOut) * channels_ * sizeof(float));
    }
    totalOut += blockTarget;
  }

  return realOut;
}

}  // namespace banix::dsp
