#include "banix/ipc/preset_store.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>

namespace banix::ipc {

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
  for (unsigned char c : name) {
    if (!(std::isalnum(c) || c == '-' || c == '_' || c == ' ')) {
      return false;
    }
  }
  return name.find("..") == std::string::npos;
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
  if (root.value("version", 0u) != kPresetSchemaVersion) {
    outError = "preset_version_mismatch";
    return false;
  }

  EngineStateModel candidate = outState;
  candidate.policy = graph::RoutingPolicy();

  if (root.contains("sources") && root["sources"].is_array()) {
    for (const auto& item : root["sources"]) {
      if (!item.is_object()) continue;
      const std::size_t idx = item.value("index", static_cast<std::size_t>(999));
      if (idx >= graph::kMaxSources) continue;
      candidate.policy.setSourceGainDb(idx, item.value("gain_db", 0.0f));
      candidate.policy.setSourceMuted(idx, item.value("muted", false));
      candidate.policy.setSourceActive(idx, item.value("active", false));
    }
  }

  if (root.contains("buses") && root["buses"].is_array()) {
    for (const auto& item : root["buses"]) {
      if (!item.is_object()) continue;
      const std::size_t idx = item.value("index", static_cast<std::size_t>(999));
      if (idx >= graph::kMaxBuses) continue;
      candidate.policy.setBusGainDb(idx, item.value("gain_db", 0.0f));
      candidate.policy.setBusMuted(idx, item.value("muted", false));
      candidate.policy.setBusActive(idx, item.value("active", idx == 0 || idx == 2));
      candidate.policy.setBusDelayMs(idx, item.value("delay_ms", 0.0f));
      candidate.busDevices[idx] = item.value("device_id", std::string{});
    }
  }

  if (root.contains("routes") && root["routes"].is_array()) {
    for (const auto& item : root["routes"]) {
      if (!item.is_object()) continue;
      const std::size_t src = item.value("src", static_cast<std::size_t>(999));
      const std::size_t bus = item.value("bus", static_cast<std::size_t>(999));
      const float gainDb = item.value("gain_db", 0.0f);
      const bool enabled = item.value("enabled", false);
      const auto err = candidate.policy.setRoute(src, bus, gainDb, enabled);
      if (err != graph::RouteError::Ok) {
        outError = (err == graph::RouteError::MixMinusViolation) ? "mix_minus_violation"
                                                                 : "invalid_route_in_preset";
        return false;
      }
    }
  }

  if (root.contains("mic_chain") && root["mic_chain"].is_object()) {
    const auto& mc = root["mic_chain"];
    candidate.micChain.hpf.enabled = mc.value("hpf_enabled", true);
    candidate.micChain.hpf.cutoffHz = mc.value("hpf_hz", 80.0f);
    candidate.micChain.rnnoise.enabled = mc.value("rnnoise_enabled", true);
    candidate.micChain.gate.enabled = mc.value("gate_enabled", true);
    candidate.micChain.gate.openThresholdDb = mc.value("gate_open_db", -45.0f);
    candidate.micChain.gate.closeThresholdDb = mc.value("gate_close_db", -50.0f);
    candidate.micChain.compressor.enabled = mc.value("comp_enabled", true);
    candidate.micChain.compressor.thresholdDb = mc.value("comp_threshold_db", -18.0f);
    candidate.micChain.compressor.ratio = mc.value("comp_ratio", 3.0f);
    candidate.micChain.compressor.makeupDb = mc.value("comp_makeup_db", 0.0f);
    candidate.micChain.limiter.enabled = mc.value("limiter_enabled", true);
    candidate.micChain.limiter.ceilingDb = mc.value("limiter_ceiling_db", -1.0f);
  }

  candidate.activePreset = name;
  outState = std::move(candidate);
  return true;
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
