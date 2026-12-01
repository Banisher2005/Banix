#include "banix/platform/policy_config.hpp"

#include <gtest/gtest.h>

namespace {

TEST(PolicyConfigTest, ProbesAvailabilityAndHandlesReadOnlyQuerySafely) {
  banix::platform::PolicyConfig policy;
  const auto st = policy.status();
  EXPECT_GT(st.osBuild, 0u);
  if (!st.available) {
    EXPECT_EQ(st.variant, "unavailable");
    std::wstring dev;
    EXPECT_EQ(policy.getPersistedRenderEndpoint(GetCurrentProcessId(), dev),
              HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
  } else {
    EXPECT_TRUE(st.variant == "v2" || st.variant == "v1");
    std::wstring dev;
    const HRESULT hr = policy.getPersistedRenderEndpoint(GetCurrentProcessId(), dev);
    if (hr == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE)) {
      GTEST_SKIP() << "Windows Audio RPC service unavailable in this environment (hr=0x"
                   << std::hex << hr << ")";
    }
    // For a fresh process without override, Windows returns S_OK (empty) or E_INVALIDARG/E_NOTFOUND.
    EXPECT_TRUE(SUCCEEDED(hr) || hr == E_INVALIDARG || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
        << "Unexpected hr=0x" << std::hex << hr;
  }
}

}  // namespace
