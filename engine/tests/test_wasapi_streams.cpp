#include "banix/wasapi/device_enum.hpp"
#include "banix/wasapi/session_enum.hpp"
#include "banix/wasapi/streams.hpp"
#include "banix/runtime/audio_engine.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <set>
#include <thread>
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

TEST(SessionEnumTest, EnumeratesWithoutSelfPidAndDeduplicatesByPidEndpoint) {
  const auto sessions = banix::wasapi::enumerateAudioSessions();
  const DWORD selfPid = GetCurrentProcessId();
  std::set<std::pair<std::uint32_t, std::string>> seen;
  for (const auto& s : sessions) {
    EXPECT_NE(s.pid, selfPid);
    EXPECT_NE(s.pid, 0u);
    const auto key = std::make_pair(s.pid, s.endpointId);
    EXPECT_TRUE(seen.insert(key).second) << "Duplicate PID/endpoint session entry: " << s.pid;
  }
}

TEST(AudioEngineTest, SyntheticEngineStartsProducesCallbacksAndAppliesState) {
  banix::ipc::EngineStateModel state;
  banix::runtime::AudioEngine engine;
  banix::runtime::AudioEngine::Options opts;
  opts.synthetic = true;
  opts.noDefaultAutoBind = true;

  ASSERT_TRUE(engine.start(state, opts));
  banix::graph::MatrixMetersSnapshot meters{};
  for (int i = 0; i < 60; ++i) {
    meters = engine.readMeters();
    if (meters.callbacks >= 3 && meters.sourcePeak[0] > 0.01f && meters.busPeak[0] > 0.01f) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  EXPECT_GE(meters.callbacks, 1u);
  EXPECT_GT(meters.sourcePeak[0], 0.0005f);
  EXPECT_GT(meters.sourcePeak[2], 0.05f);
  EXPECT_GT(meters.busPeak[0], 0.01f);

  engine.applyState(state.policy.snapshot(), state.micChain);
  const auto devs = engine.listDevicesJson();
  EXPECT_TRUE(devs.is_array());
  const auto telemetry = engine.engineTelemetryJson();
  EXPECT_TRUE(telemetry.contains("driver_mode"));
  EXPECT_TRUE(telemetry.contains("source_bindings"));
  EXPECT_TRUE(telemetry["source_bindings"].is_array());

  engine.stop();
}

TEST(MicStatusClassificationTest, ClassifiesAllWindowsCaptureFailureModes) {
  EXPECT_EQ(banix::runtime::classifyMicStatus(E_ACCESSDENIED, "", false, false), "access_denied");
  EXPECT_EQ(banix::runtime::classifyMicStatus(S_OK, "mic_access_denied", false, false),
            "access_denied");
  EXPECT_EQ(banix::runtime::classifyMicStatus(AUDCLNT_E_DEVICE_IN_USE, "", false, false), "in_use");
  EXPECT_EQ(banix::runtime::classifyMicStatus(AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED, "", false, false),
            "in_use");
  EXPECT_EQ(banix::runtime::classifyMicStatus(HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "", false, false),
            "no_device");
  EXPECT_EQ(banix::runtime::classifyMicStatus(S_OK, "no_endpoint_found", false, false), "no_device");
  EXPECT_EQ(banix::runtime::classifyMicStatus(S_OK, "", true, false), "muted");
  EXPECT_EQ(banix::runtime::classifyMicStatus(S_OK, "", false, true), "wrong_default");
  EXPECT_EQ(banix::runtime::classifyMicStatus(S_OK, "", false, false), "ok");
}

}  // namespace
