#include "banix/rt/rt_guard.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <limits>

namespace {

TEST(RtThreadScopeTest, EnablesAndRestoresFtzDazAndMmcss) {
#if BANIX_HAS_SSE_MXCSR
  const unsigned before = _mm_getcsr();
#endif
  {
    banix::rt::RtThreadScope scope;
#if defined(_WIN32)
    EXPECT_TRUE(scope.mmcssActive());
#endif
#if BANIX_HAS_SSE_MXCSR
    const unsigned inside = _mm_getcsr();
    EXPECT_EQ(inside & 0x8040u, 0x8040u);

    // Volatile prevents compile-time constant folding so SSE executes at runtime.
    volatile float subnormal = std::numeric_limits<float>::denorm_min();
    volatile float two = 2.0f;
    volatile float prod = subnormal * two;
    // With DAZ/FTZ active, subnormal input or subnormal result flushes to 0.0f.
    EXPECT_EQ(prod, 0.0f);
#endif
  }
#if BANIX_HAS_SSE_MXCSR
  const unsigned after = _mm_getcsr();
  EXPECT_EQ(after, before);
#endif
}

}  // namespace
