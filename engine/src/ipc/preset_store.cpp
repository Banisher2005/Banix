#include "banix/ipc/preset_store.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>

namespace banix::ipc {
namespace {

bool readBool(const nlohmann::json& obj, const char* key, bool fallback, bool& corrupted) {
  const auto it = obj.find(key);
  if (it == obj.end()) return fallback;
  if (!it->is_boolean()) {
    corrupted = true;
    return fallback;
  }
  return it->get<bool>();
}

float readFloat(const nlohmann::json& obj, const char* key, float fallback, bool& corrupted) {
  const auto it = obj.find(key);
  if (it == obj.end()) return fallback;
  if (!it->is_number()) {
    corrupted = true;
    return fallback;
  }
  const float val = it->get<float>();
  if (!std::isfinite(val)) {
    corrupted = true;
    return fallback;
  }
  return val;
}

std::size_t readIndex(const nlohmann::json& obj, const char* key, bool& corrupted) {
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_number_unsigned()) {
    corrupted = true;
    return static_cast<std::size_t>(999);
  }
  return it->get<std::size_t>();
}

std::string readString(const nlohmann::json& obj, const char* key, const std::string& fallback,
                       bool& corrupted) {
  const auto it = obj.find(key);
  if (it == obj.end()) return fallback;
  if (!it->is_string()) {
    corrupted = true;
    return fallback;
  }
  return it->get<std::string>();
}

}  // namespace

std::filesystem::path PresetStore::defaultPresetsDir() {
#if defined(_WIN32)
  if (const char* appData = std::getenv("APPDATA"); appData && *appData) {
    return std::filesystem::path(appData) / "Banix" / "presets";
  }
#endif
  return std::filesystem::current_path() / "presets";
}

bool PresetStore::isValidPresetName(const std::string& name) {
  if (name.empty() || name.size() > 64) {
    return false;
  }
  if (name.front() == ' ' || name.back() == ' ') {
    return false;
  }
  for (unsigned char c : name) {
    if (!(std::isalnum(c) || c == '-' || c == '_' || c == ' ')) {
      return false;
    }
  }
  if (name.find("..") != std::string::npos) {
    return false;
  }
  std::string upper;
  upper.reserve(name.size());
  for (unsigned char c : name) {
    upper.push_back(static_cast<char>(std::toupper(c)));
  }
  static constexpr const char* kReserved[] = {
      "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
      "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
  for (const char* r : kReserved) {
    if (upper == r) return false;
  }
  return true;
}

bool PresetStore::save(const std::filesystem::path& dir, const std::string& name,
                       const EngineStateModel& state, std::string& outError) {
  if (!isValidPresetName(name)) {
    outError = "invalid_preset_name";
    return false;
  }

  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    outError = "create_dir_failed";
    return false;
  }

  const auto& snap = state.policy.snapshot();
  nlohmann::json sourcesJson = nlohmann::json::array();
  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    sourcesJson.push_back({
        {"index", s},
        {"role", static_cast<int>(snap.sources[s].role)},
        {"gain_db", snap.sources[s].gainDb},
        {"muted", snap.sources[s].muted},
        {"active", snap.sources[s].active},
    });
  }

  nlohmann::json busesJson = nlohmann::json::array();
  for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
    busesJson.push_back({
        {"index", b},
        {"gain_db", snap.buses[b].gainDb},
        {"muted", snap.buses[b].muted},
        {"active", snap.buses[b].active},
        {"delay_ms", snap.buses[b].delayMs},
        {"device_id", state.busDevices[b]},
        {"mirror_source_bus", static_cast<int>(snap.buses[b].mirrorSourceBus)},
        {"linked_to_master", snap.buses[b].linkedToMaster},
    });
  }

  nlohmann::json routesJson = nlohmann::json::array();
  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      routesJson.push_back({
          {"src", s},
          {"bus", b},
          {"gain_db", snap.matrix[s][b].gainDb},
          {"enabled", snap.matrix[s][b].enabled},
      });
    }
  }

  const auto& mc = state.micChain;
  nlohmann::json root{
      {"version", kPresetSchemaVersion},
      {"name", name},
      {"auto_duck_enabled", snap.autoDuckEnabled},
      {"auto_duck_db", snap.autoDuckDb},
      {"music_balance", snap.musicBalance},
      {"physical_master",
       {
           {"gain_db", snap.physicalMasterGainDb},
           {"muted", snap.physicalMasterMuted},
       }},
      {"source_devices", state.sourceDevices},
      {"sources", std::move(sourcesJson)},
      {"buses", std::move(busesJson)},
      {"routes", std::move(routesJson)},
      {"mic_chain",
       {
           {"hpf_enabled", mc.hpf.enabled},
           {"hpf_hz", mc.hpf.cutoffHz},
           {"rnnoise_enabled", mc.rnnoise.enabled},
           {"gate_enabled", mc.gate.enabled},
           {"gate_open_db", mc.gate.openThresholdDb},
           {"gate_close_db", mc.gate.closeThresholdDb},
           {"comp_enabled", mc.compressor.enabled},
           {"comp_threshold_db", mc.compressor.thresholdDb},
           {"comp_ratio", mc.compressor.ratio},
           {"comp_makeup_db", mc.compressor.makeupDb},
           {"limiter_enabled", mc.limiter.enabled},
           {"limiter_ceiling_db", mc.limiter.ceilingDb},
       }},
  };

  const auto filePath = dir / (name + ".json");
  std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    outError = "file_open_failed";
    return false;
  }
  ofs << root.dump(2);
  if (!ofs.good()) {
    outError = "file_write_failed";
    return false;
  }
  return true;
}

bool PresetStore::load(const std::filesystem::path& dir, const std::string& name,
                       EngineStateModel& outState, std::string& outError) {
  if (!isValidPresetName(name)) {
    outError = "invalid_preset_name";
    return false;
  }

  const auto filePath = dir / (name + ".json");
  nlohmann::json root;
  {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) {
      outError = "preset_not_found";
      return false;
    }
    root = nlohmann::json::parse(ifs, nullptr, false);
  }
  if (root.is_discarded() || !root.is_object()) {
    outError = "invalid_preset_json";
    return false;
  }
  const auto verIt = root.find("version");
  if (verIt == root.end() || !verIt->is_number_unsigned() ||
      verIt->get<std::uint32_t>() != kPresetSchemaVersion) {
    outError = "preset_version_mismatch";
    return false;
  }

  try {
    bool corrupted = false;
    EngineStateModel candidate = outState;
    candidate.policy = graph::RoutingPolicy();
    candidate.busDevices.fill(std::string{});
    candidate.sourceDevices.fill(std::string{});

    if (const auto sdIt = root.find("source_devices"); sdIt != root.end()) {
      if (!sdIt->is_array()) {
        corrupted = true;
      } else {
        std::size_t idx = 0;
        for (const auto& item : *sdIt) {
          if (idx >= graph::kMaxSources) break;
          if (!item.is_string()) {
            corrupted = true;
            break;
          }
          candidate.sourceDevices[idx++] = item.get<std::string>();
        }
      }
    }

    const bool duckEn = readBool(root, "auto_duck_enabled", true, corrupted);
    const float duckDb = readFloat(root, "auto_duck_db", -10.0f, corrupted);
    const float musicBal = readFloat(root, "music_balance", 0.5f, corrupted);
    candidate.policy.setAutoDucking(duckEn, duckDb);
    candidate.policy.setMusicBalance(musicBal);

    if (const auto pmIt = root.find("physical_master"); pmIt != root.end()) {
      if (!pmIt->is_object()) {
        corrupted = true;
      } else {
        candidate.policy.setPhysicalMasterGainDb(readFloat(*pmIt, "gain_db", 0.0f, corrupted));
        candidate.policy.setPhysicalMasterMuted(readBool(*pmIt, "muted", false, corrupted));
      }
    }

    if (const auto it = root.find("sources"); it != root.end()) {
      if (!it->is_array()) {
        outError = "invalid_preset_json";
        return false;
      }
      for (const auto& item : *it) {
        if (!item.is_object()) {
          corrupted = true;
          break;
        }
        const std::size_t idx = readIndex(item, "index", corrupted);
        if (corrupted || idx >= graph::kMaxSources) {
          corrupted = true;
          break;
        }
        candidate.policy.setSourceGainDb(idx, readFloat(item, "gain_db", 0.0f, corrupted));
        candidate.policy.setSourceMuted(idx, readBool(item, "muted", false, corrupted));
        candidate.policy.setSourceActive(idx, readBool(item, "active", false, corrupted));
        if (corrupted) break;
      }
    }

    if (!corrupted) {
      if (const auto it = root.find("buses"); it != root.end()) {
        if (!it->is_array()) {
          corrupted = true;
        } else {
          for (const auto& item : *it) {
            if (!item.is_object()) {
              corrupted = true;
              break;
            }
            const std::size_t idx = readIndex(item, "index", corrupted);
            if (corrupted || idx >= graph::kMaxBuses) {
              corrupted = true;
              break;
            }
            candidate.policy.setBusGainDb(idx, readFloat(item, "gain_db", 0.0f, corrupted));
            candidate.policy.setBusMuted(idx, readBool(item, "muted", false, corrupted));
            candidate.policy.setBusActive(idx, readBool(item, "active", idx == 0 || idx == 2, corrupted));
            candidate.policy.setBusDelayMs(idx, readFloat(item, "delay_ms", 0.0f, corrupted));
            candidate.busDevices[idx] = readString(item, "device_id", std::string{}, corrupted);
            if (const auto msbIt = item.find("mirror_source_bus"); msbIt != item.end()) {
              if (!msbIt->is_number_integer()) {
                corrupted = true;
              } else {
                const int msb = msbIt->get<int>();
                if (msb < -1 || msb >= static_cast<int>(graph::kMaxBuses) ||
                    candidate.policy.setBusMirrorSource(idx, static_cast<std::int8_t>(msb)) !=
                        graph::RouteError::Ok) {
                  corrupted = true;
                }
              }
            }
            candidate.policy.setBusLinkedToMaster(
                idx, readBool(item, "linked_to_master", graph::isPhysicalBus(idx), corrupted));
            if (corrupted) break;
          }
        }
      }
    }

    if (!corrupted) {
      if (const auto it = root.find("routes"); it != root.end()) {
        if (!it->is_array()) {
          corrupted = true;
        } else {
          for (const auto& item : *it) {
            if (!item.is_object()) {
              corrupted = true;
              break;
            }
            const std::size_t src = readIndex(item, "src", corrupted);
            const std::size_t bus = readIndex(item, "bus", corrupted);
            const float gainDb = readFloat(item, "gain_db", 0.0f, corrupted);
            const bool enabled = readBool(item, "enabled", false, corrupted);
            if (corrupted) break;
            const auto err = candidate.policy.setRoute(src, bus, gainDb, enabled);
            if (err != graph::RouteError::Ok) {
              outError = (err == graph::RouteError::MixMinusViolation) ? "mix_minus_violation"
                                                                       : "invalid_route_in_preset";
              return false;
            }
          }
        }
      }
    }

    if (!corrupted) {
      if (const auto it = root.find("mic_chain"); it != root.end()) {
        if (!it->is_object()) {
          corrupted = true;
        } else {
          const auto& mc = *it;
          candidate.micChain.hpf.enabled = readBool(mc, "hpf_enabled", true, corrupted);
          candidate.micChain.hpf.cutoffHz = readFloat(mc, "hpf_hz", 80.0f, corrupted);
          candidate.micChain.rnnoise.enabled = readBool(mc, "rnnoise_enabled", true, corrupted);
          candidate.micChain.gate.enabled = readBool(mc, "gate_enabled", true, corrupted);
          candidate.micChain.gate.openThresholdDb = readFloat(mc, "gate_open_db", -45.0f, corrupted);
          candidate.micChain.gate.closeThresholdDb = readFloat(mc, "gate_close_db", -50.0f, corrupted);
          candidate.micChain.compressor.enabled = readBool(mc, "comp_enabled", true, corrupted);
          candidate.micChain.compressor.thresholdDb = readFloat(mc, "comp_threshold_db", -18.0f, corrupted);
          candidate.micChain.compressor.ratio = readFloat(mc, "comp_ratio", 3.0f, corrupted);
          candidate.micChain.compressor.makeupDb = readFloat(mc, "comp_makeup_db", 0.0f, corrupted);
          candidate.micChain.limiter.enabled = readBool(mc, "limiter_enabled", true, corrupted);
          candidate.micChain.limiter.ceilingDb = readFloat(mc, "limiter_ceiling_db", -1.0f, corrupted);
        }
      }
    }

    if (corrupted) {
      outError = "invalid_preset_json";
      return false;
    }

    candidate.activePreset = name;
    outState = std::move(candidate);
    return true;
  } catch (...) {
    outError = "invalid_preset_json";
    return false;
  }
}

std::vector<std::string> PresetStore::list(const std::filesystem::path& dir) {
  std::vector<std::string> names;
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec)) {
    return names;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (entry.is_regular_file() && entry.path().extension() == ".json") {
      names.push_back(entry.path().stem().string());
    }
  }
  return names;
}

}  // namespace banix::ipc
