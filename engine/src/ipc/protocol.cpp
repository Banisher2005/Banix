#include "banix/ipc/protocol.hpp"
#include "banix/ipc/preset_store.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace banix::ipc {
namespace {

const char* routeErrorStr(graph::RouteError err) noexcept {
  switch (err) {
    case graph::RouteError::Ok: return "ok";
    case graph::RouteError::InvalidSource: return "invalid_source";
    case graph::RouteError::InvalidBus: return "invalid_bus";
    case graph::RouteError::MixMinusViolation: return "mix_minus_violation";
    case graph::RouteError::CycleDetected: return "cycle_detected";
  }
  return "unknown_route_error";
}

}  // namespace

std::vector<std::uint8_t> encodeFrame(const nlohmann::json& obj) {
  std::vector<std::uint8_t> payload = nlohmann::json::to_msgpack(obj);
  std::vector<std::uint8_t> frame(4 + payload.size());
  const std::uint32_t len = static_cast<std::uint32_t>(payload.size());
  frame[0] = static_cast<std::uint8_t>(len & 0xFFu);
  frame[1] = static_cast<std::uint8_t>((len >> 8) & 0xFFu);
  frame[2] = static_cast<std::uint8_t>((len >> 16) & 0xFFu);
  frame[3] = static_cast<std::uint8_t>((len >> 24) & 0xFFu);
  if (!payload.empty()) {
    std::memcpy(frame.data() + 4, payload.data(), payload.size());
  }
  return frame;
}

DecodedMessage decodePayload(const std::uint8_t* data, std::size_t size) noexcept {
  DecodedMessage res{};
  if (!data || size == 0 || size > kMaxFrameBytes) {
    res.error = "invalid_frame_size";
    return res;
  }
  try {
    nlohmann::json parsed = nlohmann::json::from_msgpack(data, data + size, true, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
      res.error = "malformed_msgpack";
      return res;
    }
    if (!parsed.contains("v") || !parsed["v"].is_number_integer()) {
      res.error = "missing_version";
      return res;
    }
    const std::int64_t verSigned = parsed["v"].get<std::int64_t>();
    if (verSigned <= 0 || verSigned > 0xFFFFFFFFLL) {
      res.error = "invalid_version";
      return res;
    }
    res.version = static_cast<std::uint32_t>(verSigned);
    if (res.version != kProtocolVersion) {
      res.error = "version_mismatch";
      return res;
    }
    if (!parsed.contains("cmd") || !parsed["cmd"].is_string()) {
      res.error = "missing_cmd";
      return res;
    }
    res.cmd = parsed["cmd"].get<std::string>();
    if (res.cmd.empty() || res.cmd.size() > 64) {
      res.error = "invalid_cmd";
      return res;
    }
    res.payload = std::move(parsed);
    res.ok = true;
    return res;
  } catch (...) {
    res.ok = false;
    res.error = "decode_exception";
    return res;
  }
}

nlohmann::json makeResponse(bool ok, const std::string& id, const std::string& error,
                            nlohmann::json data) {
  nlohmann::json resp{
      {"v", kProtocolVersion},
      {"ok", ok},
      {"id", id},
      {"data", std::move(data)},
  };
  if (!ok) {
    resp["error"] = error.empty() ? "error" : error;
  }
  return resp;
}

CommandRouter::CommandRouter(EngineStateModel& state, std::filesystem::path presetsDir,
                             RuntimeCallbacks callbacks)
    : state_(state), presetsDir_(std::move(presetsDir)), callbacks_(std::move(callbacks)) {}

nlohmann::json CommandRouter::exportStateJson() const {
  const auto& snap = state_.policy.snapshot();
  nlohmann::json sources = nlohmann::json::array();
  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    sources.push_back({
        {"index", s},
        {"role", static_cast<int>(snap.sources[s].role)},
        {"gain_db", snap.sources[s].gainDb},
        {"muted", snap.sources[s].muted},
        {"active", snap.sources[s].active},
    });
  }
  nlohmann::json buses = nlohmann::json::array();
  for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
    buses.push_back({
        {"index", b},
        {"role", static_cast<int>(snap.buses[b].role)},
        {"gain_db", snap.buses[b].gainDb},
        {"muted", snap.buses[b].muted},
        {"active", snap.buses[b].active},
        {"delay_ms", snap.buses[b].delayMs},
        {"device_id", state_.busDevices[b]},
        {"mirror_source_bus", static_cast<int>(snap.buses[b].mirrorSourceBus)},
        {"linked_to_master", snap.buses[b].linkedToMaster},
        {"is_physical", graph::isPhysicalBus(b)},
    });
  }
  nlohmann::json routes = nlohmann::json::array();
  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      routes.push_back({
          {"src", s},
          {"bus", b},
          {"gain_db", snap.matrix[s][b].gainDb},
          {"enabled", snap.matrix[s][b].enabled},
      });
    }
  }
  nlohmann::json appToMic = nlohmann::json::array();
  for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
    const auto& app = state_.assignedApps[s];
    if (app.pid != 0) {
      appToMic.push_back({
          {"slot", s},
          {"pid", app.pid},
          {"exe", app.exe},
          {"display_name", app.displayName},
          {"gain_db", snap.sources[s].gainDb},
          {"muted", snap.sources[s].muted},
          {"to_mic", app.toMic && snap.matrix[s][graph::kBusB1].enabled},
      });
    }
  }
  const auto& mc = state_.micChain;
  return {
      {"active_preset", state_.activePreset},
      {"standby", state_.standby},
      {"state_gen", state_.stateGen},
      {"auto_duck_enabled", snap.autoDuckEnabled},
      {"auto_duck_db", snap.autoDuckDb},
      {"music_balance", snap.musicBalance},
      {"physical_master",
       {
           {"gain_db", snap.physicalMasterGainDb},
           {"muted", snap.physicalMasterMuted},
       }},
      {"source_devices", state_.sourceDevices},
      {"app_to_mic", std::move(appToMic)},
      {"sources", std::move(sources)},
      {"buses", std::move(buses)},
      {"routes", std::move(routes)},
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
}

nlohmann::json CommandRouter::handleRawPayload(const std::uint8_t* data, std::size_t size) {
  const auto decoded = decodePayload(data, size);
  return handle(decoded);
}

nlohmann::json CommandRouter::handle(const DecodedMessage& msg) {
  std::string reqId;
  if (msg.payload.is_object() && msg.payload.contains("id") && msg.payload["id"].is_string()) {
    reqId = msg.payload["id"].get<std::string>();
  }

  if (!msg.ok) {
    return makeResponse(false, reqId, msg.error);
  }

  const auto& p = msg.payload;
  const std::string& cmd = msg.cmd;

  auto publish = [&]() {
    ++state_.stateGen;
    if (callbacks_.applyEngineState) {
      callbacks_.applyEngineState(state_.policy.snapshot(), state_.micChain);
    }
  };

  auto saveActivePreset = [&]() {
    if (!presetsDir_.empty()) {
      std::string ignoredErr;
      PresetStore::save(presetsDir_, "default", state_, ignoredErr);
    }
  };

  if (cmd == "Ping") {
    return makeResponse(true, reqId, {}, {{"pong", true}, {"protocol_version", kProtocolVersion}});
  }

  if (cmd == "GetState") {
    nlohmann::json data = exportStateJson();
    if (callbacks_.extraStateJson) {
      const nlohmann::json extra = callbacks_.extraStateJson();
      if (extra.is_object()) {
        for (auto it = extra.begin(); it != extra.end(); ++it) {
          data[it.key()] = it.value();
        }
      }
    }
    return makeResponse(true, reqId, {}, std::move(data));
  }

  if (cmd == "ListDevices") {
    nlohmann::json devs = callbacks_.listDevices ? callbacks_.listDevices() : nlohmann::json::array();
    return makeResponse(true, reqId, {}, {{"devices", std::move(devs)}});
  }

  if (cmd == "ListSessions") {
    nlohmann::json sess =
        callbacks_.listSessions ? callbacks_.listSessions() : nlohmann::json::array();
    return makeResponse(true, reqId, {}, {{"sessions", std::move(sess)}});
  }

  if (cmd == "SetChannelGain") {
    if (!p.contains("ch") || !p["ch"].is_number_unsigned() || !p.contains("db") ||
        !p["db"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto ch = p["ch"].get<std::size_t>();
    const auto db = p["db"].get<float>();
    const auto err = state_.policy.setSourceGainDb(ch, db);
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetMute") {
    if (!p.contains("target") || !p["target"].is_string() || !p.contains("index") ||
        !p["index"].is_number_unsigned() || !p.contains("muted") || !p["muted"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto target = p["target"].get<std::string>();
    const auto idx = p["index"].get<std::size_t>();
    const bool muted = p["muted"].get<bool>();
    graph::RouteError err = graph::RouteError::InvalidSource;
    if (target == "channel" || target == "source") {
      err = state_.policy.setSourceMuted(idx, muted);
    } else if (target == "bus") {
      err = state_.policy.setBusMuted(idx, muted);
    } else {
      return makeResponse(false, reqId, "invalid_target");
    }
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetRoute") {
    if (!p.contains("src") || !p["src"].is_number_unsigned() || !p.contains("bus") ||
        !p["bus"].is_number_unsigned() || !p.contains("gain_db") || !p["gain_db"].is_number() ||
        !p.contains("enabled") || !p["enabled"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto src = p["src"].get<std::size_t>();
    const auto bus = p["bus"].get<std::size_t>();
    const auto gainDb = p["gain_db"].get<float>();
    const bool enabled = p["enabled"].get<bool>();
    if (enabled && bus == 2 && src < graph::kMaxSources) {
      auto lowerContains = [](const std::string& haystack, const char* needle) {
        std::string l = haystack;
        for (char& c : l) {
          if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return l.find(needle) != std::string::npos;
      };
      const auto& srcDev = state_.sourceDevices[src];
      const auto& b1Dev = state_.busDevices[2];
      if ((lowerContains(srcDev, "cable output") || lowerContains(srcDev, "vb-audio")) &&
          (b1Dev.empty() || lowerContains(b1Dev, "cable input") || lowerContains(b1Dev, "vb-audio"))) {
        return makeResponse(false, reqId, "loop_detected");
      }
    }
    const auto err = state_.policy.setRoute(src, bus, gainDb, enabled);
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    if (bus == graph::kBusB1 && src < graph::kMaxSources && state_.assignedApps[src].pid != 0) {
      state_.assignedApps[src].toMic = enabled;
    }
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetExternalFeedbackLink") {
    if (!p.contains("bus") || !p["bus"].is_number_unsigned() || !p.contains("src") ||
        !p["src"].is_number_unsigned() || !p.contains("linked") || !p["linked"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto err = state_.policy.setExternalFeedbackLink(
        p["bus"].get<std::size_t>(), p["src"].get<std::size_t>(), p["linked"].get<bool>());
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    return makeResponse(true, reqId);
  }

  if (cmd == "SetBusDelay") {
    if (!p.contains("bus") || !p["bus"].is_number_unsigned() || !p.contains("ms") ||
        !p["ms"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto err = state_.policy.setBusDelayMs(p["bus"].get<std::size_t>(), p["ms"].get<float>());
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetBusGain") {
    if (!p.contains("bus") || !p["bus"].is_number_unsigned() || !p.contains("db") ||
        !p["db"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto bus = p["bus"].get<std::size_t>();
    const auto db = p["db"].get<float>();
    const auto err = state_.policy.setBusGainDb(bus, db);
    if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetBusConfig") {
    if (!p.contains("bus") || !p["bus"].is_number_unsigned()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto bus = p["bus"].get<std::size_t>();
    if (bus >= graph::kMaxBuses) return makeResponse(false, reqId, "invalid_bus");

    if (p.contains("mirror_source_bus")) {
      if (!p["mirror_source_bus"].is_number_integer()) {
        return makeResponse(false, reqId, "invalid_args");
      }
      const int msb = p["mirror_source_bus"].get<int>();
      if (msb < -1 || msb >= static_cast<int>(graph::kMaxBuses)) {
        return makeResponse(false, reqId, "invalid_bus");
      }
      const auto err = state_.policy.setBusMirrorSource(bus, static_cast<std::int8_t>(msb));
      if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    }
    if (p.contains("linked_to_master")) {
      if (!p["linked_to_master"].is_boolean()) {
        return makeResponse(false, reqId, "invalid_args");
      }
      const auto err = state_.policy.setBusLinkedToMaster(bus, p["linked_to_master"].get<bool>());
      if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    }
    if (p.contains("active")) {
      if (!p["active"].is_boolean()) {
        return makeResponse(false, reqId, "invalid_args");
      }
      const auto err = state_.policy.setBusActive(bus, p["active"].get<bool>());
      if (err != graph::RouteError::Ok) return makeResponse(false, reqId, routeErrorStr(err));
    }
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetPhysicalMaster") {
    const bool hasDb = p.contains("db");
    const bool hasMuted = p.contains("muted");
    if ((!hasDb && !hasMuted) || (hasDb && !p["db"].is_number()) ||
        (hasMuted && !p["muted"].is_boolean())) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (hasDb) {
      state_.policy.setPhysicalMasterGainDb(p["db"].get<float>());
    }
    if (hasMuted) {
      state_.policy.setPhysicalMasterMuted(p["muted"].get<bool>());
    }
    publish();
    const auto& snap = state_.policy.snapshot();
    return makeResponse(true, reqId, {},
                        {{"gain_db", snap.physicalMasterGainDb},
                         {"muted", snap.physicalMasterMuted}});
  }

  if (cmd == "AddPhysicalOutput") {
    if (!p.contains("device_id") || !p["device_id"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const std::string devId = p["device_id"].get<std::string>();
    if (devId.empty() || devId == "none") {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("gain_db") && !p["gain_db"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("delay_ms") && !p["delay_ms"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("linked_to_master") && !p["linked_to_master"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("mirror_system") && !p["mirror_system"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("mirror_source_bus") && !p["mirror_source_bus"].is_number_integer()) {
      return makeResponse(false, reqId, "invalid_args");
    }

    const auto& snap = state_.policy.snapshot();
    std::size_t targetBus = graph::kMaxBuses;
    bool reused = false;
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      if (!graph::isPhysicalBus(b)) continue;
      if (snap.buses[b].active && state_.busDevices[b] == devId) {
        targetBus = b;
        reused = true;
        break;
      }
    }

    if (targetBus >= graph::kMaxBuses) {
      auto isSlotEmpty = [&](std::size_t b) {
        return state_.busDevices[b].empty() || state_.busDevices[b] == "none";
      };
      if (isSlotEmpty(0)) {
        targetBus = 0;
      } else {
        for (std::size_t b = 1; b < graph::kMaxBuses; ++b) {
          if (!graph::isPhysicalBus(b)) continue;
          if (isSlotEmpty(b)) {
            targetBus = b;
            break;
          }
        }
      }
      if (targetBus >= graph::kMaxBuses) {
        for (std::size_t b = 1; b < graph::kMaxBuses; ++b) {
          if (!graph::isPhysicalBus(b)) continue;
          if (!snap.buses[b].active) {
            targetBus = b;
            break;
          }
        }
      }
    }

    if (targetBus >= graph::kMaxBuses) {
      return makeResponse(false, reqId, "no_free_output_slot");
    }

    if (p.contains("mirror_source_bus")) {
      const int msb = p["mirror_source_bus"].get<int>();
      if (msb < -1 || msb >= static_cast<int>(graph::kMaxBuses) ||
          msb == static_cast<int>(targetBus)) {
        return makeResponse(false, reqId, "invalid_bus");
      }
    }

    const std::string prevDev = state_.busDevices[targetBus];
    state_.busDevices[targetBus] = devId;
    if (!reused && callbacks_.setBusDevice) {
      const auto [ok, err] = callbacks_.setBusDevice(targetBus, devId);
      if (!ok) {
        state_.busDevices[targetBus] = prevDev;
        return makeResponse(false, reqId, err);
      }
    }

    state_.policy.setBusActive(targetBus, true);
    if (p.contains("gain_db")) {
      state_.policy.setBusGainDb(targetBus, p["gain_db"].get<float>());
    }
    if (p.contains("delay_ms")) {
      state_.policy.setBusDelayMs(targetBus, p["delay_ms"].get<float>());
    }
    if (p.contains("linked_to_master")) {
      state_.policy.setBusLinkedToMaster(targetBus, p["linked_to_master"].get<bool>());
    } else if (!reused) {
      state_.policy.setBusLinkedToMaster(targetBus, true);
    }
    if (p.contains("mirror_source_bus")) {
      const int msb = p["mirror_source_bus"].get<int>();
      const auto err = state_.policy.setBusMirrorSource(targetBus, static_cast<std::int8_t>(msb));
      if (err != graph::RouteError::Ok) {
        return makeResponse(false, reqId, routeErrorStr(err));
      }
    }
    if (p.contains("mirror_system") && p["mirror_system"].get<bool>()) {
      constexpr std::size_t kSysIdx = static_cast<std::size_t>(graph::SourceRole::System);
      if (!state_.policy.snapshot().matrix[kSysIdx][targetBus].enabled) {
        const auto err = state_.policy.setRoute(kSysIdx, targetBus, 0.0f, true);
        if (err != graph::RouteError::Ok) {
          return makeResponse(false, reqId, routeErrorStr(err));
        }
      }
    }

    publish();
    saveActivePreset();
    return makeResponse(true, reqId, {},
                        {{"bus", targetBus}, {"device_id", state_.busDevices[targetBus]}});
  }

  if (cmd == "RemovePhysicalOutput") {
    std::size_t targetBus = graph::kMaxBuses;
    if (p.contains("bus")) {
      if (!p["bus"].is_number_unsigned()) {
        return makeResponse(false, reqId, "invalid_args");
      }
      targetBus = p["bus"].get<std::size_t>();
      if (!graph::isPhysicalBus(targetBus)) {
        return makeResponse(false, reqId, "invalid_bus");
      }
    } else if (p.contains("device_id")) {
      if (!p["device_id"].is_string()) {
        return makeResponse(false, reqId, "invalid_args");
      }
      const std::string devId = p["device_id"].get<std::string>();
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        if (graph::isPhysicalBus(b) && state_.busDevices[b] == devId) {
          targetBus = b;
          break;
        }
      }
      if (targetBus >= graph::kMaxBuses) {
        return makeResponse(false, reqId, "output_not_found");
      }
    } else {
      return makeResponse(false, reqId, "invalid_args");
    }

    if (callbacks_.setBusDevice) {
      callbacks_.setBusDevice(targetBus, "");
    }
    state_.busDevices[targetBus].clear();
    state_.policy.setBusActive(targetBus, false);
    state_.policy.setBusMirrorSource(targetBus, -1);
    if (targetBus != 0) {
      state_.policy.setRoute(static_cast<std::size_t>(graph::SourceRole::System), targetBus, 0.0f,
                             false);
    }
    publish();
    saveActivePreset();
    return makeResponse(true, reqId, {}, {{"bus", targetBus}});
  }

  if (cmd == "SetBusDevice") {
    if (!p.contains("bus") || !p["bus"].is_number_unsigned() || !p.contains("device_id") ||
        !p["device_id"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto bus = p["bus"].get<std::size_t>();
    if (bus >= graph::kMaxBuses) return makeResponse(false, reqId, "invalid_bus");
    const auto devId = p["device_id"].get<std::string>();
    const auto prevDev = state_.busDevices[bus];
    state_.busDevices[bus] = devId;
    if (callbacks_.setBusDevice) {
      const auto [ok, err] = callbacks_.setBusDevice(bus, devId);
      if (!ok) {
        state_.busDevices[bus] = prevDev;
        return makeResponse(false, reqId, err);
      }
    }
    if (p.contains("mirror_system") && p["mirror_system"].is_boolean() &&
        p["mirror_system"].get<bool>() && graph::isPhysicalBus(bus) && !devId.empty() &&
        devId != "none") {
      constexpr std::size_t kSysIdx = static_cast<std::size_t>(graph::SourceRole::System);
      if (!state_.policy.snapshot().matrix[kSysIdx][bus].enabled) {
        state_.policy.setRoute(kSysIdx, bus, 0.0f, true);
      }
      publish();
    } else {
      ++state_.stateGen;
    }
    return makeResponse(true, reqId);
  }

  if (cmd == "SetSourceDevice") {
    if (!p.contains("ch") || !p["ch"].is_number_unsigned()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto ch = p["ch"].get<std::size_t>();
    if (ch >= graph::kMaxSources) return makeResponse(false, reqId, "invalid_source");
    const std::string kind =
        (p.contains("kind") && p["kind"].is_string()) ? p["kind"].get<std::string>() : "capture";
    const std::string devId = (p.contains("device_id") && p["device_id"].is_string())
                                  ? p["device_id"].get<std::string>()
                                  : std::string{};
    const std::uint32_t pid =
        (p.contains("pid") && p["pid"].is_number_unsigned()) ? p["pid"].get<std::uint32_t>() : 0u;
    if (!callbacks_.setSourceDevice) return makeResponse(false, reqId, "feature_unavailable");
    const auto [ok, err] = callbacks_.setSourceDevice(ch, kind, devId, pid);
    if (ok) {
      state_.sourceDevices[ch] = devId;
      ++state_.stateGen;
      if (ch == 0) {
        saveActivePreset();
      }
    }
    return makeResponse(ok, reqId, err);
  }

  if (cmd == "AssignApp") {
    if (!p.contains("pid") || !p["pid"].is_number_unsigned() || !p.contains("channel") ||
        !p["channel"].is_number_unsigned()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto pid = p["pid"].get<std::uint32_t>();
    const auto ch = p["channel"].get<std::size_t>();
    if (ch >= graph::kMaxSources) {
      return makeResponse(false, reqId, "invalid_source");
    }
    const std::string mode = (p.contains("mode") && p["mode"].is_string())
                                 ? p["mode"].get<std::string>()
                                 : "process_loopback";
    std::pair<bool, std::string> res{false, "feature_unavailable"};
    if (callbacks_.assignAppWithMode) {
      res = callbacks_.assignAppWithMode(pid, ch, mode);
    } else if (callbacks_.assignApp) {
      res = callbacks_.assignApp(pid, ch);
    } else {
      return makeResponse(false, reqId, "feature_unavailable");
    }
    if (res.first) {
      auto& app = state_.assignedApps[ch];
      app.pid = pid;
      if (p.contains("exe") && p["exe"].is_string()) {
        app.exe = p["exe"].get<std::string>();
      }
      if (p.contains("display_name") && p["display_name"].is_string()) {
        app.displayName = p["display_name"].get<std::string>();
      }
      app.toMic = state_.policy.snapshot().matrix[ch][graph::kBusB1].enabled;
      ++state_.stateGen;
    }
    return makeResponse(res.first, reqId, res.second);
  }

  if (cmd == "SendAppToMic") {
    if (!p.contains("enabled") || !p["enabled"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const bool enabled = p["enabled"].get<bool>();
    if (p.contains("pid") && !p["pid"].is_number_unsigned()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("gain_db") && !p["gain_db"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("exe") && !p["exe"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("display_name") && !p["display_name"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (p.contains("slot") && !p["slot"].is_number_unsigned()) {
      return makeResponse(false, reqId, "invalid_args");
    }

    constexpr std::size_t kFirstAppSlot = 4;
    const std::uint32_t pid = p.contains("pid") ? p["pid"].get<std::uint32_t>() : 0u;

    if (enabled) {
      if (pid == 0) {
        return makeResponse(false, reqId, "invalid_args");
      }

      std::size_t slot = graph::kMaxSources;
      bool reused = false;
      for (std::size_t s = kFirstAppSlot; s < graph::kMaxSources; ++s) {
        if (state_.assignedApps[s].pid == pid) {
          slot = s;
          reused = true;
          break;
        }
      }
      if (slot >= graph::kMaxSources) {
        for (std::size_t s = kFirstAppSlot; s < graph::kMaxSources; ++s) {
          if (state_.assignedApps[s].pid == 0) {
            slot = s;
            break;
          }
        }
      }
      if (slot >= graph::kMaxSources) {
        return makeResponse(false, reqId, "all app-to-mic slots in use");
      }

      if (callbacks_.assignAppWithMode) {
        const auto [ok, err] = callbacks_.assignAppWithMode(pid, slot, "process_loopback");
        if (!ok) {
          return makeResponse(false, reqId, err.empty() ? "assign_app_failed" : err);
        }
      } else if (callbacks_.assignApp) {
        const auto [ok, err] = callbacks_.assignApp(pid, slot);
        if (!ok) {
          return makeResponse(false, reqId, err.empty() ? "assign_app_failed" : err);
        }
      }

      const auto routeErr = state_.policy.setRoute(slot, graph::kBusB1, 0.0f, true);
      if (routeErr != graph::RouteError::Ok) {
        return makeResponse(false, reqId, routeErrorStr(routeErr));
      }
      state_.policy.setSourceMuted(slot, false);
      if (p.contains("gain_db")) {
        state_.policy.setSourceGainDb(slot, p["gain_db"].get<float>());
      }
      // Explicitly keep A1 route OFF so process-loopback audio never double-plays into headphones.
      state_.policy.setRoute(slot, 0, 0.0f, false);
      state_.policy.setBusActive(graph::kBusB1, true);
      if (callbacks_.ensureVirtualMicReady &&
          (state_.busDevices[graph::kBusB1].empty() ||
           state_.busDevices[graph::kBusB1] == "none")) {
        callbacks_.ensureVirtualMicReady();
      }

      AssignedApp nextApp = reused ? state_.assignedApps[slot] : AssignedApp{};
      nextApp.pid = pid;
      if (p.contains("exe")) {
        nextApp.exe = p["exe"].get<std::string>();
      }
      if (p.contains("display_name")) {
        nextApp.displayName = p["display_name"].get<std::string>();
      }
      nextApp.toMic = true;
      state_.assignedApps[slot] = std::move(nextApp);

      publish();
      saveActivePreset();
      return makeResponse(true, reqId, {},
                          {{"slot", slot}, {"pid", pid}, {"enabled", true}, {"bus", graph::kBusB1}});
    }

    // enabled == false: idempotent release
    std::size_t slot = graph::kMaxSources;
    if (pid > 0) {
      for (std::size_t s = kFirstAppSlot; s < graph::kMaxSources; ++s) {
        if (state_.assignedApps[s].pid == pid) {
          slot = s;
          break;
        }
      }
    }
    if (slot >= graph::kMaxSources && p.contains("slot")) {
      const auto cand = p["slot"].get<std::size_t>();
      if (cand >= kFirstAppSlot && cand < graph::kMaxSources &&
          state_.assignedApps[cand].pid != 0) {
        slot = cand;
      }
    }
    if (slot >= graph::kMaxSources) {
      return makeResponse(true, reqId, {}, {{"enabled", false}, {"pid", pid}, {"slot", -1}});
    }

    const std::uint32_t clearedPid = pid > 0 ? pid : state_.assignedApps[slot].pid;
    state_.policy.setRoute(slot, graph::kBusB1, 0.0f, false);
    if (callbacks_.unassignApp) {
      callbacks_.unassignApp(slot);
    }
    state_.assignedApps[slot] = {};
    publish();
    saveActivePreset();
    return makeResponse(true, reqId, {},
                        {{"slot", slot}, {"pid", clearedPid}, {"enabled", false}});
  }

  if (cmd == "UnassignApp") {
    const bool hasPid = p.contains("pid");
    const bool hasChannel = p.contains("channel");
    if ((!hasPid && !hasChannel) || (hasPid && !p["pid"].is_number_unsigned()) ||
        (hasChannel && !p["channel"].is_number_unsigned())) {
      return makeResponse(false, reqId, "invalid_args");
    }
    if (hasChannel) {
      const auto ch = p["channel"].get<std::size_t>();
      if (ch == 0 || ch >= graph::kMaxSources) {
        return makeResponse(false, reqId, "invalid_source");
      }
      const std::uint32_t oldPid = state_.assignedApps[ch].pid;
      state_.policy.setRoute(ch, graph::kBusB1, 0.0f, false);
      if (callbacks_.unassignApp) {
        callbacks_.unassignApp(ch);
      }
      state_.assignedApps[ch] = {};
      publish();
      saveActivePreset();
      return makeResponse(true, reqId, {},
                          {{"channel", ch}, {"pid", oldPid}, {"unassigned", true}});
    }

    const auto pid = p["pid"].get<std::uint32_t>();
    int firstSlot = -1;
    std::size_t count = 0;
    if (pid != 0) {
      for (std::size_t s = 1; s < graph::kMaxSources; ++s) {
        if (state_.assignedApps[s].pid == pid) {
          state_.policy.setRoute(s, graph::kBusB1, 0.0f, false);
          if (callbacks_.unassignApp) {
            callbacks_.unassignApp(s);
          }
          state_.assignedApps[s] = {};
          if (firstSlot < 0) firstSlot = static_cast<int>(s);
          ++count;
        }
      }
    }
    if (count > 0) {
      publish();
      saveActivePreset();
    }
    return makeResponse(
        true, reqId, {},
        {{"pid", pid}, {"channel", firstSlot}, {"unassigned", count > 0}, {"unassigned_count", count}});
  }

  if (cmd == "StopAllAppToMic") {
    constexpr std::size_t kFirstAppSlot = 4;
    std::size_t stoppedCount = 0;
    const auto snap = state_.policy.snapshot();
    for (std::size_t s = kFirstAppSlot; s < graph::kMaxSources; ++s) {
      if (state_.assignedApps[s].toMic ||
          (state_.assignedApps[s].pid != 0 && snap.matrix[s][graph::kBusB1].enabled)) {
        state_.policy.setRoute(s, graph::kBusB1, 0.0f, false);
        if (callbacks_.unassignApp) {
          callbacks_.unassignApp(s);
        }
        state_.assignedApps[s] = {};
        ++stoppedCount;
      }
    }
    if (stoppedCount > 0) {
      publish();
      saveActivePreset();
    }
    return makeResponse(true, reqId, {}, {{"stopped_count", stoppedCount}});
  }

  if (cmd == "SetMicChain") {
    auto& mc = state_.micChain;
    if (p.contains("hpf_enabled") && p["hpf_enabled"].is_boolean())
      mc.hpf.enabled = p["hpf_enabled"].get<bool>();
    if (p.contains("hpf_hz") && p["hpf_hz"].is_number())
      mc.hpf.cutoffHz = p["hpf_hz"].get<float>();
    if (p.contains("rnnoise_enabled") && p["rnnoise_enabled"].is_boolean())
      mc.rnnoise.enabled = p["rnnoise_enabled"].get<bool>();
    if (p.contains("gate_enabled") && p["gate_enabled"].is_boolean())
      mc.gate.enabled = p["gate_enabled"].get<bool>();
    if (p.contains("gate_open_db") && p["gate_open_db"].is_number())
      mc.gate.openThresholdDb = p["gate_open_db"].get<float>();
    if (p.contains("gate_close_db") && p["gate_close_db"].is_number())
      mc.gate.closeThresholdDb = p["gate_close_db"].get<float>();
    if (p.contains("comp_enabled") && p["comp_enabled"].is_boolean())
      mc.compressor.enabled = p["comp_enabled"].get<bool>();
    if (p.contains("comp_threshold_db") && p["comp_threshold_db"].is_number())
      mc.compressor.thresholdDb = p["comp_threshold_db"].get<float>();
    if (p.contains("comp_ratio") && p["comp_ratio"].is_number())
      mc.compressor.ratio = p["comp_ratio"].get<float>();
    if (p.contains("comp_makeup_db") && p["comp_makeup_db"].is_number())
      mc.compressor.makeupDb = p["comp_makeup_db"].get<float>();
    if (p.contains("limiter_enabled") && p["limiter_enabled"].is_boolean())
      mc.limiter.enabled = p["limiter_enabled"].get<bool>();
    if (p.contains("limiter_ceiling_db") && p["limiter_ceiling_db"].is_number())
      mc.limiter.ceilingDb = p["limiter_ceiling_db"].get<float>();
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SavePreset") {
    if (!p.contains("name") || !p["name"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    std::string err;
    if (!PresetStore::save(presetsDir_, p["name"].get<std::string>(), state_, err)) {
      return makeResponse(false, reqId, err);
    }
    state_.activePreset = p["name"].get<std::string>();
    return makeResponse(true, reqId, {}, {{"name", state_.activePreset}});
  }

  if (cmd == "LoadPreset") {
    if (!p.contains("name") || !p["name"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const auto prevBusDevices = state_.busDevices;
    std::string err;
    if (!PresetStore::load(presetsDir_, p["name"].get<std::string>(), state_, err)) {
      return makeResponse(false, reqId, err);
    }
    if (callbacks_.setBusDevice) {
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        if (state_.busDevices[b] != prevBusDevices[b]) {
          callbacks_.setBusDevice(b, state_.busDevices[b]);
        }
      }
    }
    publish();
    return makeResponse(true, reqId, {}, exportStateJson());
  }

  if (cmd == "ListPresets") {
    return makeResponse(true, reqId, {}, {{"presets", PresetStore::list(presetsDir_)}});
  }

  if (cmd == "Subscribe") {
    return makeResponse(true, reqId, {}, {{"subscribed", true}});
  }

  if (cmd == "BackToNormal") {
    if (!state_.standby) {
      state_.savedSnapshot = state_.policy.snapshot();
      state_.savedBusDevices = state_.busDevices;
      state_.savedSourceDevices = state_.sourceDevices;
      state_.hasSavedStandby = true;
    }
    for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
      state_.policy.setSourceMuted(s, false);
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        state_.policy.setRoute(s, b, 0.0f, false);
      }
    }
    for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
      state_.policy.setBusMuted(b, false);
    }
    state_.standby = true;
    publish();
    if (callbacks_.backToNormal) {
      const auto [ok, err] = callbacks_.backToNormal();
      if (!ok) return makeResponse(false, reqId, err);
    }
    return makeResponse(true, reqId, {}, {{"standby", true}});
  }

  if (cmd == "TurnBanixOn") {
    if (state_.hasSavedStandby) {
      for (std::size_t s = 0; s < graph::kMaxSources; ++s) {
        state_.policy.setSourceMuted(s, state_.savedSnapshot.sources[s].muted);
        state_.policy.setSourceGainDb(s, state_.savedSnapshot.sources[s].gainDb);
        for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
          const auto& cp = state_.savedSnapshot.matrix[s][b];
          state_.policy.setRoute(s, b, cp.gainDb, cp.enabled);
        }
      }
      for (std::size_t b = 0; b < graph::kMaxBuses; ++b) {
        state_.policy.setBusMuted(b, state_.savedSnapshot.buses[b].muted);
        state_.policy.setBusGainDb(b, state_.savedSnapshot.buses[b].gainDb);
        state_.policy.setBusDelayMs(b, state_.savedSnapshot.buses[b].delayMs);
        state_.policy.setBusActive(b, state_.savedSnapshot.buses[b].active);
        state_.policy.setBusMirrorSource(b, state_.savedSnapshot.buses[b].mirrorSourceBus);
        state_.policy.setBusLinkedToMaster(b, state_.savedSnapshot.buses[b].linkedToMaster);
      }
      state_.policy.setPhysicalMasterGainDb(state_.savedSnapshot.physicalMasterGainDb);
      state_.policy.setPhysicalMasterMuted(state_.savedSnapshot.physicalMasterMuted);
      state_.busDevices = state_.savedBusDevices;
      state_.sourceDevices = state_.savedSourceDevices;
    }
    state_.standby = false;
    publish();
    if (callbacks_.turnBanixOn) {
      const auto [ok, err] = callbacks_.turnBanixOn();
      if (!ok) return makeResponse(false, reqId, err);
    }
    return makeResponse(true, reqId, {}, {{"standby", false}});
  }

  if (cmd == "RecheckMic") {
    if (callbacks_.recheckMic) {
      const auto [ok, err] = callbacks_.recheckMic();
      ++state_.stateGen;
      return makeResponse(ok, reqId, err);
    }
    return makeResponse(true, reqId);
  }

  if (cmd == "SetDeviceOsVolume") {
    if (!p.contains("device_id") || !p["device_id"].is_string()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const std::string devId = p["device_id"].get<std::string>();
    if (devId.empty()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const bool hasVol = p.contains("volume");
    const bool hasMuted = p.contains("muted");
    if ((!hasVol && !hasMuted) || (hasVol && !p["volume"].is_number()) ||
        (hasMuted && !p["muted"].is_boolean())) {
      return makeResponse(false, reqId, "invalid_args");
    }
    float vol = 1.0f;
    if (hasVol) {
      const double rawVol = p["volume"].get<double>();
      if (!std::isfinite(rawVol)) {
        return makeResponse(false, reqId, "invalid_args");
      }
      vol = static_cast<float>(std::clamp(rawVol, 0.0, 1.0));
    }
    const bool muted = hasMuted ? p["muted"].get<bool>() : false;
    if (!callbacks_.setDeviceOsVolume) {
      return makeResponse(false, reqId, "feature_unavailable");
    }
    const auto [ok, err] = callbacks_.setDeviceOsVolume(devId, hasVol, vol, hasMuted, muted);
    if (!ok) {
      return makeResponse(false, reqId, err);
    }
    ++state_.stateGen;
    nlohmann::json respData{{"device_id", devId}};
    if (hasVol) respData["volume"] = vol;
    if (hasMuted) respData["muted"] = muted;
    return makeResponse(true, reqId, {}, std::move(respData));
  }

  if (cmd == "SetDucking") {
    if (!p.contains("enabled") || !p["enabled"].is_boolean()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    const bool enabled = p["enabled"].get<bool>();
    const float depthDb = (p.contains("depth_db") && p["depth_db"].is_number())
                              ? p["depth_db"].get<float>()
                              : state_.policy.snapshot().autoDuckDb;
    state_.policy.setAutoDucking(enabled, depthDb);
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "SetMusicBalance") {
    if (!p.contains("balance") || !p["balance"].is_number()) {
      return makeResponse(false, reqId, "invalid_args");
    }
    state_.policy.setMusicBalance(p["balance"].get<float>());
    publish();
    return makeResponse(true, reqId);
  }

  if (cmd == "PlayTestTone") {
    if (callbacks_.playTestTone) {
      const auto [ok, err] = callbacks_.playTestTone();
      return makeResponse(ok, reqId, err);
    }
    return makeResponse(true, reqId);
  }

  if (cmd == "RunSetupMusicTest") {
    if (callbacks_.runSetupMusicTest) {
      nlohmann::json res = callbacks_.runSetupMusicTest();
      const bool ok = res.value("passed", true);
      return makeResponse(ok, reqId, ok ? std::string{} : res.value("error", "music_test_failed"),
                          std::move(res));
    }
    return makeResponse(false, reqId, "feature_unavailable");
  }

  if (cmd == "CheckCableStatus") {
    nlohmann::json res =
        callbacks_.checkCableStatus ? callbacks_.checkCableStatus() : nlohmann::json::object();
    return makeResponse(true, reqId, {}, std::move(res));
  }

  if (cmd == "Shutdown") {
    if (callbacks_.requestShutdown) callbacks_.requestShutdown();
    return makeResponse(true, reqId, {}, {{"shutting_down", true}});
  }

  return makeResponse(false, reqId, "unknown_command");
}

}  // namespace banix::ipc
