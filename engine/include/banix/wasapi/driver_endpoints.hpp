#pragma once

#include <optional>
#include <string>
#include <vector>

#include "banix/wasapi/device_enum.hpp"

namespace banix::wasapi {

enum class DriverRoutingMode {
  BanixDriver,
  CompatibleCable,
  NoDriver,
};

struct DriverCableSet {
  DriverRoutingMode mode = DriverRoutingMode::NoDriver;

  // Banix virtual driver endpoints (Milestone 2 / v0.2.0)
  std::wstring systemRenderId;
  std::wstring gameRenderId;
  std::wstring chatRenderId;
  std::wstring mediaRenderId;
  std::wstring auxRenderId;
  std::wstring micFeedRenderId;
  std::wstring banixMicCaptureId;

  // Third-party compatible cable fallback (e.g. VB-Cable in v0.1.0-preview)
  std::wstring compatibleCableRenderId;
  std::wstring compatibleCableCaptureId;

  std::string summary;

  [[nodiscard]] bool hasVirtualMicOutput() const noexcept {
    return mode == DriverRoutingMode::BanixDriver || mode == DriverRoutingMode::CompatibleCable;
  }
};

// Classifies virtual cable endpoint names (VB-Cable including Windows-renamed instances, Banix driver).
[[nodiscard]] bool isVirtualCable16ChName(const std::wstring& friendlyName) noexcept;
[[nodiscard]] bool isVirtualCableEndpointName(const std::wstring& friendlyName) noexcept;

// Returns true if a capture endpoint is a Bluetooth Hands-Free (HFP/HSP) microphone that would
// force Bluetooth headphones out of high-bitrate 48 kHz A2DP stereo into muffled mono call mode.
[[nodiscard]] bool isBluetoothHfpCaptureEndpoint(const EndpointInfo& ep) noexcept;

// Selects the highest-quality active physical capture endpoint while protecting Bluetooth A2DP
// playback from accidental HFP activation and preventing virtual-cable feedback loops.
// If pinnedDeviceId is non-empty and matches an active non-virtual capture endpoint, honors it.
[[nodiscard]] std::optional<EndpointInfo> selectPreferredCaptureEndpoint(
    const std::vector<EndpointInfo>& captureEndpoints, const std::wstring& pinnedDeviceId = {});

// Selects the active Windows default physical render endpoint (skipping virtual cables).
[[nodiscard]] std::optional<EndpointInfo> selectPreferredDefaultRenderEndpoint(
    const std::vector<EndpointInfo>& renderEndpoints);

// Resolves driver routing mode and endpoint IDs from an arbitrary endpoint list
// (pure function so unit tests can exercise BanixDriver, CompatibleCable, and NoDriver).
[[nodiscard]] DriverCableSet resolveDriverCables(const std::vector<EndpointInfo>& endpoints);

// Enumerates active Windows audio endpoints and resolves driver routing mode.
[[nodiscard]] DriverCableSet discoverSystemDriverCables();

}  // namespace banix::wasapi
