#include "banix/wasapi/device_enum.hpp"
#include "banix/wasapi/streams.hpp"

#include <gtest/gtest.h>

#include <wrl/client.h>

namespace {

using Microsoft::WRL::ComPtr;

TEST(WasapiStreamsTest, EnumeratesAndInitializesLoopbackIfRenderEndpointPresent) {
  const auto renderEps = banix::wasapi::enumerateActiveEndpoints(banix::wasapi::EndpointFlow::Render);
  if (renderEps.empty()) {
    GTEST_SKIP() << "No active WASAPI render endpoints present on this machine.";
  }

  banix::wasapi::ComThreadScope com;
  ComPtr<IMMDeviceEnumerator> enumerator;
  ASSERT_TRUE(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                         __uuidof(IMMDeviceEnumerator),
                                         reinterpret_cast<void**>(enumerator.GetAddressOf()))));

  ComPtr<IMMDevice> dev;
  ASSERT_TRUE(SUCCEEDED(enumerator->GetDevice(renderEps.front().id.c_str(), &dev)));

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ASSERT_NE(ev, nullptr);

  ComPtr<IAudioClient> client;
  WAVEFORMATEX* mixFmt = nullptr;
  UINT32 bufferFrames = 0;
  UINT32 periodFrames = 0;
  bool usedClient3 = false;

  const HRESULT hr = banix::wasapi::InitLowLatencyShared(
      dev.Get(), true, ev, client, &mixFmt, bufferFrames, periodFrames, &usedClient3);
  EXPECT_TRUE(SUCCEEDED(hr)) << "hr=0x" << std::hex << hr;
  if (SUCCEEDED(hr)) {
    EXPECT_NE(mixFmt, nullptr);
    EXPECT_GT(bufferFrames, 0u);
    EXPECT_GT(periodFrames, 0u);
    EXPECT_FALSE(usedClient3);
    CoTaskMemFree(mixFmt);
  }
  CloseHandle(ev);
}

}  // namespace
