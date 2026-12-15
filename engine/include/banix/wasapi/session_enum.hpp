#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace banix::wasapi {

struct AudioSessionInfo {
  std::uint32_t pid{0};
  std::string processName;
  std::string displayName;
  std::string endpointId;
  bool active{false};
};

// Enumerates active/inactive WASAPI audio render sessions via IAudioSessionManager2.
// Excludes the current process (banixd) and deduplicates by PID across render endpoints,
// merging active state (active || isActive) and keeping the best non-empty names.
std::vector<AudioSessionInfo> enumerateAudioSessions();

}  // namespace banix::wasapi
