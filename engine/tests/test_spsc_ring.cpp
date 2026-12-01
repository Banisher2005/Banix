#include "banix/rt/spsc_ring.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace {

using banix::rt::SpscFrameRing;

TEST(SpscFrameRingTest, CapacityRoundsUpToPowerOfTwo) {
  SpscFrameRing ring(2, 100);
  EXPECT_EQ(ring.channels(), 2u);
  EXPECT_EQ(ring.capacityFrames(), 128u);
  EXPECT_EQ(ring.sizeFrames(), 0u);
}

TEST(SpscFrameRingTest, WrapAroundWriteAndReadPreserveSamples) {
  SpscFrameRing ring(2, 8);  // capacity = 8 frames
  std::vector<float> in(6 * 2);
  for (std::size_t i = 0; i < in.size(); ++i) {
    in[i] = static_cast<float>(i + 1);
  }
  EXPECT_EQ(ring.write(in.data(), 6), 6u);
  EXPECT_EQ(ring.sizeFrames(), 6u);

  std::vector<float> out(4 * 2, 0.0f);
  EXPECT_EQ(ring.read(out.data(), 4), 4u);
  for (std::size_t i = 0; i < out.size(); ++i) {
    EXPECT_FLOAT_EQ(out[i], static_cast<float>(i + 1));
  }
  EXPECT_EQ(ring.sizeFrames(), 2u);

  // Now write 5 frames, forcing wrap past index 8
  std::vector<float> in2(5 * 2);
  for (std::size_t i = 0; i < in2.size(); ++i) {
    in2[i] = static_cast<float>(100 + i);
  }
  EXPECT_EQ(ring.write(in2.data(), 5), 5u);
  EXPECT_EQ(ring.sizeFrames(), 7u);

  std::vector<float> out2(7 * 2, -1.0f);
  EXPECT_EQ(ring.read(out2.data(), 7), 7u);
  // First 2 frames are frames 4..5 of `in`
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_FLOAT_EQ(out2[i], static_cast<float>(8 + i + 1));
  }
  // Next 5 frames are `in2`
  for (std::size_t i = 0; i < 10; ++i) {
    EXPECT_FLOAT_EQ(out2[4 + i], static_cast<float>(100 + i));
  }
  EXPECT_EQ(ring.sizeFrames(), 0u);
}

TEST(SpscFrameRingTest, OverrunCountsAndDropsExcess) {
  SpscFrameRing ring(2, 4);  // capacity = 4
  std::vector<float> in(6 * 2, 1.0f);
  EXPECT_EQ(ring.write(in.data(), 6), 4u);
  EXPECT_EQ(ring.overruns(), 1u);
  EXPECT_EQ(ring.writeSilence(2), 0u);
  EXPECT_EQ(ring.overruns(), 2u);
}

TEST(SpscFrameRingTest, WriteSilenceZeroFillsWrapRegion) {
  SpscFrameRing ring(2, 4);
  const float ones[6] = {1, 1, 1, 1, 1, 1};
  EXPECT_EQ(ring.write(ones, 3), 3u);
  float tmp[6]{};
  EXPECT_EQ(ring.read(tmp, 3), 3u);

  EXPECT_EQ(ring.writeSilence(4), 4u);
  float out[8]{9, 9, 9, 9, 9, 9, 9, 9};
  EXPECT_EQ(ring.read(out, 4), 4u);
  for (float v : out) {
    EXPECT_FLOAT_EQ(v, 0.0f);
  }
}

TEST(SpscFrameRingTest, ReadOrSilencePadsAndCountsUnderrun) {
  SpscFrameRing ring(2, 8);
  const float src[4] = {0.25f, -0.25f, 0.5f, -0.5f};
  EXPECT_EQ(ring.write(src, 2), 2u);

  float dst[8] = {9, 9, 9, 9, 9, 9, 9, 9};
  EXPECT_EQ(ring.readOrSilence(dst, 4), 2u);
  EXPECT_EQ(ring.underruns(), 1u);
  EXPECT_FLOAT_EQ(dst[0], 0.25f);
  EXPECT_FLOAT_EQ(dst[3], -0.5f);
  EXPECT_FLOAT_EQ(dst[4], 0.0f);
  EXPECT_FLOAT_EQ(dst[7], 0.0f);
}

TEST(SpscFrameRingTest, DiscardAdvancesTailSafely) {
  SpscFrameRing ring(1, 8);
  const float src[5] = {1, 2, 3, 4, 5};
  EXPECT_EQ(ring.write(src, 5), 5u);
  EXPECT_EQ(ring.discard(3), 3u);
  EXPECT_EQ(ring.sizeFrames(), 2u);

  float dst[2]{};
  EXPECT_EQ(ring.read(dst, 2), 2u);
  EXPECT_FLOAT_EQ(dst[0], 4.0f);
  EXPECT_FLOAT_EQ(dst[1], 5.0f);
  EXPECT_EQ(ring.discard(10), 0u);
}

TEST(SpscFrameRingTest, ConcurrentProducerConsumerStress) {
  constexpr std::uint32_t kChannels = 2;
  constexpr std::size_t kTotalFrames = 2'000'000;
  SpscFrameRing ring(kChannels, 1024);

  std::atomic<bool> start{false};
  std::atomic<std::uint64_t> mismatchCount{0};

  std::thread producer([&] {
    while (!start.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    std::vector<float> buf(97 * kChannels);
    std::size_t sent = 0;
    while (sent < kTotalFrames) {
      const std::size_t chunk = std::min<std::size_t>(97, kTotalFrames - sent);
      for (std::size_t i = 0; i < chunk; ++i) {
        const float val = static_cast<float>((sent + i) & 0xFFFF);
        buf[i * 2] = val;
        buf[i * 2 + 1] = -val;
      }
      const std::size_t written = ring.write(buf.data(), chunk);
      sent += written;
      if (written < chunk) {
        std::this_thread::yield();
      }
    }
  });

  std::thread consumer([&] {
    while (!start.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    std::vector<float> buf(61 * kChannels);
    std::size_t recvd = 0;
    while (recvd < kTotalFrames) {
      const std::size_t want = std::min<std::size_t>(61, kTotalFrames - recvd);
      const std::size_t got = ring.read(buf.data(), want);
      for (std::size_t i = 0; i < got; ++i) {
        const float expected = static_cast<float>((recvd + i) & 0xFFFF);
        if (buf[i * 2] != expected || buf[i * 2 + 1] != -expected) {
          mismatchCount.fetch_add(1, std::memory_order_relaxed);
        }
      }
      recvd += got;
      if (got == 0) {
        std::this_thread::yield();
      }
    }
  });

  start.store(true, std::memory_order_release);
  producer.join();
  consumer.join();

  EXPECT_EQ(mismatchCount.load(), 0u);
  EXPECT_EQ(ring.sizeFrames(), 0u);
}

}  // namespace
