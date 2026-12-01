#include "banix/wasapi/driver_endpoints.hpp"

#include <algorithm>
#include <cwctype>

namespace banix::wasapi {
namespace {

std::wstring toLowerWide(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
    return static_cast<wchar_t>(std::towlower(ch));
  });
  return s;
}

bool containsI(const std::wstring& haystack, const wchar_t* needle) {
  return toLowerWide(haystack).find(toLowerWide(needle)) != std::wstring::npos;
}

}  // namespace

DriverCableSet resolveDriverCables(const std::vector<EndpointInfo>& endpoints) {
  DriverCableSet result;

  for (const auto& ep : endpoints) {
    if (ep.flow == EndpointFlow::Render) {
      if (result.systemRenderId.empty() && containsI(ep.friendlyName, L"banix system")) {
        result.systemRenderId = ep.id;
      } else if (result.gameRenderId.empty() && containsI(ep.friendlyName, L"banix game")) {
        result.gameRenderId = ep.id;
      } else if (result.chatRenderId.empty() && containsI(ep.friendlyName, L"banix chat")) {
        result.chatRenderId = ep.id;
      } else if (result.mediaRenderId.empty() && containsI(ep.friendlyName, L"banix media")) {
        result.mediaRenderId = ep.id;
      } else if (result.auxRenderId.empty() && containsI(ep.friendlyName, L"banix aux")) {
        result.auxRenderId = ep.id;
      } else if (result.micFeedRenderId.empty() && containsI(ep.friendlyName, L"banix mic feed")) {
        result.micFeedRenderId = ep.id;
      } else if (result.compatibleCableRenderId.empty() &&
                 containsI(ep.friendlyName, L"cable input")) {
        result.compatibleCableRenderId = ep.id;
      }
    } else if (ep.flow == EndpointFlow::Capture) {
      if (result.banixMicCaptureId.empty() && containsI(ep.friendlyName, L"banix mic") &&
          !containsI(ep.friendlyName, L"mic feed")) {
        result.banixMicCaptureId = ep.id;
      } else if (result.compatibleCableCaptureId.empty() &&
                 containsI(ep.friendlyName, L"cable output")) {
        result.compatibleCableCaptureId = ep.id;
      }
    }
  }

  const bool allBanixPresent =
      !result.systemRenderId.empty() && !result.gameRenderId.empty() &&
      !result.chatRenderId.empty() && !result.mediaRenderId.empty() &&
      !result.auxRenderId.empty() && !result.micFeedRenderId.empty() &&
      !result.banixMicCaptureId.empty();

  if (allBanixPresent) {
    result.mode = DriverRoutingMode::BanixDriver;
    result.summary = "Banix Virtual Audio Cables detected (6 render + Banix Mic capture).";
    return result;
  }

  if (!result.compatibleCableRenderId.empty() && !result.compatibleCableCaptureId.empty()) {
    result.mode = DriverRoutingMode::CompatibleCable;
    result.summary = "Compatible virtual cable detected (VB-Cable dev fallback).";
    return result;
  }

  result.mode = DriverRoutingMode::NoDriver;
  result.summary =
      "No virtual audio driver installed; running in No-Driver Edition (process loopback + physical render outputs).";
  return result;
}

DriverCableSet discoverSystemDriverCables() {
  return resolveDriverCables(enumerateActiveEndpoints());
}

}  // namespace banix::wasapi
