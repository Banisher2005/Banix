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

std::uint32_t effectiveRate(const EndpointInfo& ep) noexcept {
  return ep.deviceSampleRate > 0 ? ep.deviceSampleRate : ep.mixFormat.sampleRate;
}

bool nameIndicatesBt(const std::wstring& name) {
  const std::wstring l = toLowerWide(name);
  return l.find(L"bluetooth") != std::wstring::npos ||
         l.find(L"hands-free") != std::wstring::npos ||
         l.find(L"buds") != std::wstring::npos ||
         l.find(L"airpods") != std::wstring::npos ||
         l.find(L"bth") != std::wstring::npos ||
         l.find(L"hfp") != std::wstring::npos ||
         l.find(L"ag audio") != std::wstring::npos;
}

}  // namespace

bool isVirtualCable16ChName(const std::wstring& friendlyName) noexcept {
  const std::wstring l = toLowerWide(friendlyName);
  const bool hasCable =
      l.find(L"cable") != std::wstring::npos || l.find(L"vb-audio") != std::wstring::npos;
  const bool has16 =
      l.find(L"16ch") != std::wstring::npos || l.find(L"16 ch") != std::wstring::npos;
  return hasCable && has16;
}

bool isVirtualCableEndpointName(const std::wstring& friendlyName) noexcept {
  const std::wstring l = toLowerWide(friendlyName);
  return l.find(L"vb-audio") != std::wstring::npos ||
         l.find(L"cable input") != std::wstring::npos ||
         l.find(L"cable output") != std::wstring::npos ||
         l.find(L"cable in ") != std::wstring::npos ||
         l.find(L"cable out") != std::wstring::npos ||
         l.find(L"banix mic") != std::wstring::npos ||
         l.find(L"banix system") != std::wstring::npos ||
         l.find(L"banix game") != std::wstring::npos ||
         l.find(L"banix chat") != std::wstring::npos ||
         l.find(L"banix media") != std::wstring::npos ||
         l.find(L"banix aux") != std::wstring::npos;
}

bool isBluetoothHfpCaptureEndpoint(const EndpointInfo& ep) noexcept {
  if (ep.flow != EndpointFlow::Capture) {
    return false;
  }
  const bool isBt = ep.isBluetooth || nameIndicatesBt(ep.friendlyName);
  if (isBt) {
    // Opening ANY Bluetooth capture endpoint on Windows switches the BT radio to SCO/HFP mode,
    // collapsing A2DP 48 kHz stereo headphones into muffled 8-16 kHz mono call audio.
    return true;
  }
  const std::uint32_t rate = effectiveRate(ep);
  const std::wstring l = toLowerWide(ep.friendlyName);
  const bool hfpName = l.find(L"hands-free") != std::wstring::npos ||
                       l.find(L"ag audio") != std::wstring::npos ||
                       l.find(L"hfp") != std::wstring::npos;
  return hfpName || (rate > 0 && rate <= 16000 && l.find(L"headset") != std::wstring::npos);
}

std::optional<EndpointInfo> selectPreferredCaptureEndpoint(
    const std::vector<EndpointInfo>& captureEndpoints, const std::wstring& pinnedDeviceId) {
  auto isValidCapture = [](const EndpointInfo& ep) {
    return ep.flow == EndpointFlow::Capture && !ep.id.empty() &&
           !isVirtualCableEndpointName(ep.friendlyName);
  };

  // 1. Honor explicit user-pinned physical microphone when it is currently active.
  if (!pinnedDeviceId.empty()) {
    const std::wstring pinnedLower = toLowerWide(pinnedDeviceId);
    for (const auto& ep : captureEndpoints) {
      if (!isValidCapture(ep)) continue;
      if (ep.id == pinnedDeviceId || toLowerWide(ep.friendlyName) == pinnedLower) {
        return ep;
      }
    }
  }

  // 2. Follow Windows default console mic if it is physical and NOT Bluetooth HFP.
  for (const auto& ep : captureEndpoints) {
    if (isValidCapture(ep) && ep.isDefaultConsole && !isBluetoothHfpCaptureEndpoint(ep)) {
      return ep;
    }
  }

  // 3. Check Windows default communications mic if it is physical and NOT Bluetooth HFP.
  for (const auto& ep : captureEndpoints) {
    if (isValidCapture(ep) && ep.isDefaultCommunications && !isBluetoothHfpCaptureEndpoint(ep)) {
      return ep;
    }
  }

  // 4. Pick the best active non-BT-HFP physical mic (prefer high sample rate & built-in/array/USB).
  const EndpointInfo* bestNonBt = nullptr;
  int bestScore = -1;
  for (const auto& ep : captureEndpoints) {
    if (!isValidCapture(ep) || isBluetoothHfpCaptureEndpoint(ep)) continue;
    int score = 0;
    const std::uint32_t rate = effectiveRate(ep);
    if (rate >= 48000) score += 100;
    else if (rate >= 44100) score += 80;
    else if (rate >= 24000) score += 40;
    if (ep.mixFormat.channels >= 2) score += 10;
    const std::wstring l = toLowerWide(ep.friendlyName);
    if (l.find(L"microphone array") != std::wstring::npos ||
        l.find(L"microphone") != std::wstring::npos) {
      score += 20;
    }
    if (!bestNonBt || score > bestScore) {
      bestNonBt = &ep;
      bestScore = score;
    }
  }
  if (bestNonBt) {
    return *bestNonBt;
  }

  // 5. Absolute last resort: only if NO non-BT physical mic exists on the machine at all.
  for (const auto& ep : captureEndpoints) {
    if (isValidCapture(ep) && ep.isDefaultConsole) {
      return ep;
    }
  }
  for (const auto& ep : captureEndpoints) {
    if (isValidCapture(ep)) {
      return ep;
    }
  }
  return std::nullopt;
}

std::optional<EndpointInfo> selectPreferredDefaultRenderEndpoint(
    const std::vector<EndpointInfo>& renderEndpoints) {
  auto isValidPhysicalRender = [](const EndpointInfo& ep) {
    return ep.flow == EndpointFlow::Render && !ep.id.empty() &&
           !isVirtualCableEndpointName(ep.friendlyName);
  };

  for (const auto& ep : renderEndpoints) {
    if (isValidPhysicalRender(ep) && ep.isDefaultConsole) {
      return ep;
    }
  }
  for (const auto& ep : renderEndpoints) {
    if (isValidPhysicalRender(ep) && ep.isDefaultCommunications) {
      return ep;
    }
  }
  for (const auto& ep : renderEndpoints) {
    if (isValidPhysicalRender(ep)) {
      return ep;
    }
  }
  return std::nullopt;
}

DriverCableSet resolveDriverCables(const std::vector<EndpointInfo>& endpoints) {
  DriverCableSet result;
  std::wstring fallbackVbRenderId;
  std::wstring fallbackVbCaptureId;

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
                 containsI(ep.friendlyName, L"cable input") &&
                 !isVirtualCable16ChName(ep.friendlyName)) {
        result.compatibleCableRenderId = ep.id;
      } else if (fallbackVbRenderId.empty() && containsI(ep.friendlyName, L"vb-audio") &&
                 !isVirtualCable16ChName(ep.friendlyName)) {
        // Windows sometimes renames "CABLE Input (VB-Audio Virtual Cable)" to
        // "Speakers (2- VB-Audio Virtual Cable)" after driver re-enumeration.
        fallbackVbRenderId = ep.id;
      }
    } else if (ep.flow == EndpointFlow::Capture) {
      if (result.banixMicCaptureId.empty() && containsI(ep.friendlyName, L"banix mic") &&
          !containsI(ep.friendlyName, L"mic feed")) {
        result.banixMicCaptureId = ep.id;
      } else if (result.compatibleCableCaptureId.empty() &&
                 containsI(ep.friendlyName, L"cable output") &&
                 !isVirtualCable16ChName(ep.friendlyName)) {
        result.compatibleCableCaptureId = ep.id;
      } else if (fallbackVbCaptureId.empty() && containsI(ep.friendlyName, L"vb-audio") &&
                 !isVirtualCable16ChName(ep.friendlyName)) {
        fallbackVbCaptureId = ep.id;
      }
    }
  }

  if (result.compatibleCableRenderId.empty() && !fallbackVbRenderId.empty()) {
    result.compatibleCableRenderId = fallbackVbRenderId;
  }
  if (result.compatibleCableCaptureId.empty() && !fallbackVbCaptureId.empty()) {
    result.compatibleCableCaptureId = fallbackVbCaptureId;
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
