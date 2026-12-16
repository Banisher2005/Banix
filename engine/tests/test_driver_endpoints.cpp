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

TEST(DriverEndpointsTest, DetectsWindowsRenamedVbCableAndSkips16Ch) {
  std::vector<EndpointInfo> eps = {
      makeEp(L"{r-16ch}", L"CABLE In 16 Ch (2- VB-Audio Virtual Cable)", EndpointFlow::Render),
      makeEp(L"{r-vb2}", L"Speakers (2- VB-Audio Virtual Cable)", EndpointFlow::Render),
      makeEp(L"{c-vb2}", L"CABLE Output (2- VB-Audio Virtual Cable)", EndpointFlow::Capture),
      makeEp(L"{r-spk}", L"Speaker (Realtek(R) Audio)", EndpointFlow::Render),
  };
  const auto res = resolveDriverCables(eps);
  EXPECT_EQ(res.mode, DriverRoutingMode::CompatibleCable);
  EXPECT_TRUE(res.hasVirtualMicOutput());
  EXPECT_EQ(res.compatibleCableRenderId, L"{r-vb2}");
  EXPECT_EQ(res.compatibleCableCaptureId, L"{c-vb2}");
  EXPECT_TRUE(banix::wasapi::isVirtualCable16ChName(L"CABLE In 16 Ch (2- VB-Audio Virtual Cable)"));
  EXPECT_FALSE(banix::wasapi::isVirtualCable16ChName(L"Speakers (2- VB-Audio Virtual Cable)"));
}

TEST(DriverEndpointsTest, SmartCaptureSelectorProtectsBluetoothA2dpFromHfpHijack) {
  EndpointInfo btHfp = makeEp(L"{c-bt}", L"Headset (OnePlus Nord Buds 3)", EndpointFlow::Capture);
  btHfp.isBluetooth = true;
  btHfp.isDefaultConsole = true;
  btHfp.mixFormat.sampleRate = 16000;
  btHfp.mixFormat.channels = 1;

  EndpointInfo vbOut =
      makeEp(L"{c-vb}", L"CABLE Output (2- VB-Audio Virtual Cable)", EndpointFlow::Capture);

  EndpointInfo laptopMic =
      makeEp(L"{c-amd}", L"Microphone Array (AMD Audio Device)", EndpointFlow::Capture);
  laptopMic.mixFormat.sampleRate = 48000;
  laptopMic.mixFormat.channels = 2;

  const std::vector<EndpointInfo> eps = {btHfp, vbOut, laptopMic};

  // Even if Windows temporarily sets BT Headset as Default Console capture, Banix must choose
  // Microphone Array (48 kHz) so BT headphones stay in high-bitrate A2DP stereo mode!
  const auto autoPicked = banix::wasapi::selectPreferredCaptureEndpoint(eps);
  ASSERT_TRUE(autoPicked.has_value());
  EXPECT_EQ(autoPicked->id, L"{c-amd}");

  // Explicit user pin is respected while active, and falls back cleanly when unplugged.
  const auto pinned = banix::wasapi::selectPreferredCaptureEndpoint(eps, L"{c-bt}");
  ASSERT_TRUE(pinned.has_value());
  EXPECT_EQ(pinned->id, L"{c-bt}");

  const auto unpluggedPin = banix::wasapi::selectPreferredCaptureEndpoint(eps, L"{c-missing}");
  ASSERT_TRUE(unpluggedPin.has_value());
  EXPECT_EQ(unpluggedPin->id, L"{c-amd}");
}

TEST(DriverEndpointsTest, DefaultRenderSelectorSkipsVirtualCables) {
  EndpointInfo vbRender =
      makeEp(L"{r-vb}", L"Speakers (2- VB-Audio Virtual Cable)", EndpointFlow::Render);
  vbRender.isDefaultConsole = true;

  EndpointInfo buds =
      makeEp(L"{r-buds}", L"Headphones (OnePlus Nord Buds 3)", EndpointFlow::Render);
  buds.isBluetooth = true;
  buds.isDefaultCommunications = true;

  const auto picked = banix::wasapi::selectPreferredDefaultRenderEndpoint({vbRender, buds});
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(picked->id, L"{r-buds}");
}

TEST(DriverEndpointsTest, LiveDiscoveryDoesNotCrashWithoutDriver) {
  const auto res = discoverSystemDriverCables();
  EXPECT_FALSE(res.summary.empty());
}

}  // namespace
