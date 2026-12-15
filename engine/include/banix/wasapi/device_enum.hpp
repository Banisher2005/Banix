#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace banix::wasapi {

enum class EndpointFlow {
  Render,
  Capture,
};

struct MixFormatInfo {
  std::uint32_t sampleRate{0};
  std::uint16_t channels{0};
  std::uint16_t bitsPerSample{0};
  std::uint16_t formatTag{0};
  bool isFloat{false};
  bool isPcm{false};
};

struct EndpointInfo {
  std::wstring id;
  std::wstring friendlyName;
  EndpointFlow flow{EndpointFlow::Render};
  bool isDefaultConsole{false};
  bool isDefaultCommunications{false};
  bool enhancementsKnown{false};
  bool enhancementsDisabled{false};
  bool isBluetooth{false};
  std::uint32_t formFactor{0};
  MixFormatInfo mixFormat;
  std::uint32_t deviceSampleRate{0};
  std::uint16_t deviceChannels{0};
  std::uint16_t deviceBitsPerSample{0};

  // True when Windows audio enhancements / driver APOs are known to be enabled (Pitfall P6).
  [[nodiscard]] bool enhancementsActive() const noexcept {
    return enhancementsKnown && !enhancementsDisabled;
  }
};

// Enumerates active WASAPI endpoints (read-only; never changes system audio settings).
std::vector<EndpointInfo> enumerateActiveEndpoints(std::optional<EndpointFlow> filter = std::nullopt);

std::optional<EndpointInfo> findEndpointByIdOrName(const std::wstring& query,
                                                   std::optional<EndpointFlow> filter = std::nullopt);

// Read-only OS endpoint mute + low-volume check via IAudioEndpointVolume.
bool queryEndpointOsMuted(const std::wstring& endpointId, bool& outMuted, float& outScalar);

// Sets OS endpoint volume scalar (0.0..1.0) and/or mute state via IAudioEndpointVolume.
bool setEndpointOsVolume(const std::wstring& deviceId, float scalar, bool applyVolume,
                         bool applyMute, bool muted);

}  // namespace banix::wasapi
