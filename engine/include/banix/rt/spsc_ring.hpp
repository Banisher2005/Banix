#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace banix::rt {

inline constexpr std::size_t kCacheLine = 64;

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)  // structure was padded due to alignas(kCacheLine)
#endif

// Single-producer / single-consumer ring of interleaved float frames.
// Allocation happens only in the constructor (never on an RT thread).
// Indices are monotonically increasing 64-bit counters; capacity is a power of two.
class SpscFrameRing {
public:
  SpscFrameRing(std::uint32_t channels, std::size_t minCapacityFrames)
      : channels_(std::max<std::uint32_t>(1, channels)),
        capacity_(std::bit_ceil(std::max<std::size_t>(1, minCapacityFrames))),
        mask_(capacity_ - 1),
        storage_(std::make_unique<float[]>(capacity_ * channels_)) {}

  SpscFrameRing(const SpscFrameRing&) = delete;
  SpscFrameRing& operator=(const SpscFrameRing&) = delete;

  std::uint32_t channels() const noexcept { return channels_; }
  std::size_t capacityFrames() const noexcept { return capacity_; }

  // Producer thread only. Returns frames actually written (may be < frames if full).
  std::size_t write(const float* src, std::size_t frames) noexcept {
    const std::uint64_t head = head_.load(std::memory_order_relaxed);
    std::size_t freeFrames = capacity_ - static_cast<std::size_t>(head - cachedTail_);
    if (freeFrames < frames) {
      cachedTail_ = tail_.load(std::memory_order_acquire);
      freeFrames = capacity_ - static_cast<std::size_t>(head - cachedTail_);
    }
    const std::size_t n = std::min(frames, freeFrames);
    if (n < frames) {
      overruns_.fetch_add(1, std::memory_order_relaxed);
    }
    copyIn(head, src, n);
    head_.store(head + n, std::memory_order_release);
    return n;
  }

  // Writes silence (used for SILENT-flagged packets and gaps). Producer thread only.
  std::size_t writeSilence(std::size_t frames) noexcept {
    const std::uint64_t head = head_.load(std::memory_order_relaxed);
    std::size_t freeFrames = capacity_ - static_cast<std::size_t>(head - cachedTail_);
    if (freeFrames < frames) {
      cachedTail_ = tail_.load(std::memory_order_acquire);
      freeFrames = capacity_ - static_cast<std::size_t>(head - cachedTail_);
    }
    const std::size_t n = std::min(frames, freeFrames);
    if (n < frames) {
      overruns_.fetch_add(1, std::memory_order_relaxed);
    }
    zeroIn(head, n);
    head_.store(head + n, std::memory_order_release);
    return n;
  }

  // Consumer thread only. Returns frames read (may be < frames if empty).
  std::size_t read(float* dst, std::size_t frames) noexcept {
    const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    std::size_t avail = static_cast<std::size_t>(cachedHead_ - tail);
    if (avail < frames) {
      cachedHead_ = head_.load(std::memory_order_acquire);
      avail = static_cast<std::size_t>(cachedHead_ - tail);
    }
    const std::size_t n = std::min(frames, avail);
    copyOut(tail, dst, n);
    tail_.store(tail + n, std::memory_order_release);
    return n;
  }

  // Consumer: read, zero-padding any shortfall; counts an underrun. Returns real frames read.
  std::size_t readOrSilence(float* dst, std::size_t frames) noexcept {
    const std::size_t n = read(dst, frames);
    if (n < frames) {
      if (dst && frames > n) {
        std::memset(dst + n * channels_, 0, (frames - n) * channels_ * sizeof(float));
      }
      underruns_.fetch_add(1, std::memory_order_relaxed);
    }
    return n;
  }

  // Consumer: drop frames (drift correction at hard overflow). Consumer thread only.
  std::size_t discard(std::size_t frames) noexcept {
    const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    cachedHead_ = head;
    const std::size_t avail = static_cast<std::size_t>(head - tail);
    const std::size_t n = std::min(frames, avail);
    tail_.store(tail + n, std::memory_order_release);
    return n;
  }

  // Resets indices and stats. Call ONLY when neither producer nor consumer is active.
  void reset() noexcept {
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    cachedTail_ = 0;
    cachedHead_ = 0;
    underruns_.store(0, std::memory_order_relaxed);
    overruns_.store(0, std::memory_order_relaxed);
  }

  // Approximate fill level; safe from either thread. Feeds the drift controller.
  // Load tail before head so concurrent advance cannot underflow (h - t).
  std::size_t sizeFrames() const noexcept {
    const auto t = tail_.load(std::memory_order_acquire);
    const auto h = head_.load(std::memory_order_acquire);
    return h >= t ? static_cast<std::size_t>(h - t) : 0;
  }

  std::uint64_t underruns() const noexcept { return underruns_.load(std::memory_order_relaxed); }
  std::uint64_t overruns() const noexcept { return overruns_.load(std::memory_order_relaxed); }

private:
  void copyIn(std::uint64_t head, const float* src, std::size_t n) noexcept {
    if (n == 0 || !src) return;
    const std::size_t idx = static_cast<std::size_t>(head) & mask_;
    const std::size_t first = std::min(n, capacity_ - idx);
    std::memcpy(storage_.get() + idx * channels_, src, first * channels_ * sizeof(float));
    if (n > first) {
      std::memcpy(storage_.get(), src + first * channels_, (n - first) * channels_ * sizeof(float));
    }
  }

  void zeroIn(std::uint64_t head, std::size_t n) noexcept {
    if (n == 0) return;
    const std::size_t idx = static_cast<std::size_t>(head) & mask_;
    const std::size_t first = std::min(n, capacity_ - idx);
    std::memset(storage_.get() + idx * channels_, 0, first * channels_ * sizeof(float));
    if (n > first) {
      std::memset(storage_.get(), 0, (n - first) * channels_ * sizeof(float));
    }
  }

  void copyOut(std::uint64_t tail, float* dst, std::size_t n) noexcept {
    if (n == 0 || !dst) return;
    const std::size_t idx = static_cast<std::size_t>(tail) & mask_;
    const std::size_t first = std::min(n, capacity_ - idx);
    std::memcpy(dst, storage_.get() + idx * channels_, first * channels_ * sizeof(float));
    if (n > first) {
      std::memcpy(dst + first * channels_, storage_.get(), (n - first) * channels_ * sizeof(float));
    }
  }

  const std::uint32_t channels_;
  const std::size_t capacity_;
  const std::size_t mask_;
  std::unique_ptr<float[]> storage_;

  // Producer-owned line
  alignas(kCacheLine) std::atomic<std::uint64_t> head_{0};
  std::uint64_t cachedTail_{0};

  // Consumer-owned line
  alignas(kCacheLine) std::atomic<std::uint64_t> tail_{0};
  std::uint64_t cachedHead_{0};

  // Stats line
  alignas(kCacheLine) std::atomic<std::uint64_t> underruns_{0};
  std::atomic<std::uint64_t> overruns_{0};
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

}  // namespace banix::rt
