#include "banix/wasapi/process_loopback.hpp"
#include "banix/wasapi/streams.hpp"

#include <gtest/gtest.h>

namespace {

TEST(ProcessLoopbackTest, ReportsOsVersionAndInitializesSelfExclusionWhenSupported) {
  banix::wasapi::ComThreadScope com;
  const auto os = banix::wasapi::queryOsBuildInfo();
  EXPECT_GE(os.major, 10u);

  if (!banix::wasapi::isProcessLoopbackOsSupported()) {
    GTEST_SKIP() << "Process loopback unsupported on OS build " << os.build;
  }

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ASSERT_NE(ev, nullptr);

  const auto res = banix::wasapi::initProcessLoopback(
      0, banix::wasapi::ProcessLoopbackMode::ExcludeTree, ev, 48000, 2);
  if (res.hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) || res.hr == E_NOTIMPL ||
      res.hr == AUDCLNT_E_SERVICE_NOT_RUNNING ||
      res.hr == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE)) {
    CloseHandle(ev);
    GTEST_SKIP() << "Process loopback / Windows Audio service unavailable in this environment (hr=0x"
                 << std::hex << res.hr << ")";
  }
  EXPECT_TRUE(SUCCEEDED(res.hr)) << "hr=0x" << std::hex << res.hr << " " << res.diagnostic;
  EXPECT_NE(res.client.Get(), nullptr);
  EXPECT_NE(res.captureClient.Get(), nullptr);
  EXPECT_GT(res.bufferFrames, 0u);
  CloseHandle(ev);
}

TEST(ProcessLoopbackTest, RejectsZeroPidForIncludeMode) {
  banix::wasapi::ComThreadScope com;
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ASSERT_NE(ev, nullptr);
  const auto res = banix::wasapi::initProcessLoopback(
      0, banix::wasapi::ProcessLoopbackMode::IncludeTree, ev, 48000, 2);
  EXPECT_TRUE(FAILED(res.hr));
  CloseHandle(ev);
}

}  // namespace
