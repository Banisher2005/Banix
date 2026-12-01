#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>

namespace banix::platform {

struct PolicyConfigStatus {
  bool available{false};
  std::uint32_t osBuild{0};
  std::string variant;  // "v2", "v1", or "unavailable"
  std::string reason;
};

// Version-guarded wrapper around Windows.Media.Internal.AudioPolicyConfig (ADR-6).
// Degrades cleanly to "feature unavailable" on unsupported builds.
class PolicyConfig {
public:
  PolicyConfig();
  ~PolicyConfig();

  PolicyConfig(const PolicyConfig&) = delete;
  PolicyConfig& operator=(const PolicyConfig&) = delete;

  PolicyConfigStatus status() const noexcept { return status_; }
  bool available() const noexcept { return status_.available; }

  // Read-only query of a process's persisted render endpoint (empty string if none).
  HRESULT getPersistedRenderEndpoint(DWORD pid, std::wstring& outDeviceId) const;

  // Assigns a process's persisted default render endpoint (empty string clears override).
  HRESULT setPersistedRenderEndpoint(DWORD pid, const std::wstring& deviceId) const;

  HRESULT clearAllPersistedEndpoints() const;

private:
  struct Impl;
  Impl* impl_{nullptr};
  PolicyConfigStatus status_{};
};

}  // namespace banix::platform
