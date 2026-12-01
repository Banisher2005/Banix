#include <gtest/gtest.h>

#include "banix/wasapi/driver_endpoints.hpp"

namespace {

using banix::wasapi::DriverRoutingMode;
using banix::wasapi::EndpointFlow;
using banix::wasapi::EndpointInfo;
using banix::wasapi::discoverSystemDriverCables;
using banix::wasapi::resolveDriverCables;

EndpointInfo makeEp(const wchar_t* id, const wchar_t* name, EndpointFlow flow) {
  EndpointInfo ep;
  ep.id = id;
  ep.friendlyName = name;
  ep.flow = flow;
  ep.mixFormat.sampleRate = 48000;
  ep.mixFormat.channels = 2;
  ep.mixFormat.bitsPerSample = 32;
  ep.mixFormat.isFloat = true;
  return ep;
}

TEST(DriverEndpointsTest, DetectsCompleteBanixDriverSuite) {
  std::vector<EndpointInfo> eps = {
      makeEp(L"{r-sys}", L"Banix System (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{r-game}", L"Banix Game (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{r-chat}", L"Banix Chat (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{r-media}", L"Banix Media (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{r-aux}", L"Banix Aux (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{r-micf}", L"Banix Mic Feed (Banix Virtual Audio)", EndpointFlow::Render),
      makeEp(L"{c-mic}", L"Banix Mic (Banix Virtual Audio)", EndpointFlow::Capture),
      makeEp(L"{r-spk}", L"Speakers (Realtek Audio)", EndpointFlow::Render),
  };
  const auto res = resolveDriverCables(eps);
  EXPECT_EQ(res.mode, DriverRoutingMode::BanixDriver);
  EXPECT_TRUE(res.hasVirtualMicOutput());
  EXPECT_EQ(res.systemRenderId, L"{r-sys}");
  EXPECT_EQ(res.micFeedRenderId, L"{r-micf}");
  EXPECT_EQ(res.banixMicCaptureId, L"{c-mic}");
}

TEST(DriverEndpointsTest, FallsBackToCompatibleCableWhenDriverAbsent) {
  std::vector<EndpointInfo> eps = {
      makeEp(L"{r-vb}", L"CABLE Input (VB-Audio Virtual Cable)", EndpointFlow::Render),
      makeEp(L"{c-vb}", L"CABLE Output (VB-Audio Virtual Cable)", EndpointFlow::Capture),
      makeEp(L"{r-spk}", L"Speakers (Realtek Audio)", EndpointFlow::Render),
  };
  const auto res = resolveDriverCables(eps);
  EXPECT_EQ(res.mode, DriverRoutingMode::CompatibleCable);
  EXPECT_TRUE(res.hasVirtualMicOutput());
  EXPECT_EQ(res.compatibleCableRenderId, L"{r-vb}");
  EXPECT_EQ(res.compatibleCableCaptureId, L"{c-vb}");
}

TEST(DriverEndpointsTest, PartialDriverFallsBackGracefullyToNoDriver) {
  std::vector<EndpointInfo> eps = {
      makeEp(L"{r-sys}", L"Banix System (Partial)", EndpointFlow::Render),
      makeEp(L"{r-spk}", L"Speakers (Realtek Audio)", EndpointFlow::Render),
  };
  const auto res = resolveDriverCables(eps);
  EXPECT_EQ(res.mode, DriverRoutingMode::NoDriver);
  EXPECT_FALSE(res.hasVirtualMicOutput());
}

TEST(DriverEndpointsTest, LiveDiscoveryDoesNotCrashWithoutDriver) {
  const auto res = discoverSystemDriverCables();
  EXPECT_FALSE(res.summary.empty());
}

}  // namespace
