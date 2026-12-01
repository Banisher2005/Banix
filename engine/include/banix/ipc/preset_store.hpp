#pragma once

#include "banix/dsp/mic_chain.hpp"
#include "banix/graph/matrix_mixer.hpp"
#include "banix/ipc/protocol.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace banix::ipc {

inline constexpr std::uint32_t kPresetSchemaVersion = 1;

// Saves/loads versioned JSON presets in %APPDATA%\Banix\presets (or test directory).
// Re-validates routing through RoutingPolicy on load so corrupted/cyclic JSON cannot violate P1.
class PresetStore {
public:
  static std::filesystem::path defaultPresetsDir();

  static bool isValidPresetName(const std::string& name);

  static bool save(const std::filesystem::path& dir, const std::string& name,
                   const EngineStateModel& state, std::string& outError);

  static bool load(const std::filesystem::path& dir, const std::string& name,
                   EngineStateModel& outState, std::string& outError);

  static std::vector<std::string> list(const std::filesystem::path& dir);
};

}  // namespace banix::ipc
