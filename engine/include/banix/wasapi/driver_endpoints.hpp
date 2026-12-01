#pragma once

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

// Resolves driver routing mode and endpoint IDs from an arbitrary endpoint list
// (pure function so unit tests can exercise BanixDriver, CompatibleCable, and NoDriver).
[[nodiscard]] DriverCableSet resolveDriverCables(const std::vector<EndpointInfo>& endpoints);

// Enumerates active Windows audio endpoints and resolves driver routing mode.
[[nodiscard]] DriverCableSet discoverSystemDriverCables();

}  // namespace banix::wasapi
