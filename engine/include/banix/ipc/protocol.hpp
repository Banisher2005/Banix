#pragma once

#include "banix/dsp/mic_chain.hpp"
#include "banix/graph/matrix_mixer.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace banix::ipc {

inline constexpr std::uint32_t kProtocolVersion = 1;
inline constexpr std::uint32_t kMaxFrameBytes = 1024u * 1024u;  // 1 MiB safety limit

struct DecodedMessage {
  bool ok{false};
  std::uint32_t version{0};
  std::string cmd;
  nlohmann::json payload;
  std::string error;
};

// Encodes a MessagePack frame with a 4-byte little-endian length prefix.
std::vector<std::uint8_t> encodeFrame(const nlohmann::json& obj);

// Decodes a raw MessagePack payload (without the 4-byte length prefix).
// Validates object type, protocol version, and command string cleanly without throwing.
DecodedMessage decodePayload(const std::uint8_t* data, std::size_t size) noexcept;

// Builds a standard IPC response JSON object.
nlohmann::json makeResponse(bool ok, const std::string& id, const std::string& error = {},
                            nlohmann::json data = nlohmann::json::object());

struct AssignedApp {
  std::uint32_t pid{0};
  std::string exe;
  std::string displayName;
  bool toMic{false};
};

struct EngineStateModel {
  graph::RoutingPolicy policy;
  dsp::MicChainParams micChain;
  std::array<std::string, graph::kMaxBuses> busDevices{};
  std::array<std::string, graph::kMaxSources> sourceDevices{};
  std::array<AssignedApp, graph::kMaxSources> assignedApps{};
  std::string activePreset{"default"};
  bool standby{false};
  std::uint64_t stateGen{1};

  // Saved before entering BackToNormal standby so TurnBanixOn restores previous setup
  bool hasSavedStandby{false};
  graph::RoutingSnapshot savedSnapshot{};
  std::array<std::string, graph::kMaxBuses> savedBusDevices{};
  std::array<std::string, graph::kMaxSources> savedSourceDevices{};
};

struct RuntimeCallbacks {
  std::function<nlohmann::json()> listDevices;
  std::function<nlohmann::json()> listSessions;
  std::function<std::pair<bool, std::string>(std::uint32_t pid, std::size_t channel)> assignApp;
  std::function<std::pair<bool, std::string>(std::uint32_t pid, std::size_t channel,
                                             const std::string& mode)>
      assignAppWithMode;
  std::function<bool(std::size_t channel)> unassignApp;
  std::function<bool()> ensureVirtualMicReady;
  std::function<void(const graph::RoutingSnapshot&, const dsp::MicChainParams&)> applyEngineState;
  std::function<std::pair<bool, std::string>(std::size_t bus, const std::string& deviceId)>
      setBusDevice;
  std::function<std::pair<bool, std::string>(std::size_t ch, const std::string& kind,
                                             const std::string& deviceId, std::uint32_t pid)>
      setSourceDevice;
  std::function<std::pair<bool, std::string>()> backToNormal;
  std::function<std::pair<bool, std::string>()> turnBanixOn;
  std::function<std::pair<bool, std::string>()> recheckMic;
  std::function<std::pair<bool, std::string>(const std::string& deviceId, bool applyVol,
                                             float volume, bool applyMute, bool muted)>
      setDeviceOsVolume;
  std::function<std::pair<bool, std::string>()> playTestTone;
  std::function<nlohmann::json()> runSetupMusicTest;
  std::function<nlohmann::json()> checkCableStatus;
  std::function<nlohmann::json()> extraStateJson;
  std::function<void()> requestShutdown;
};

// Stateful command processor shared by banixd pipe server and protocol unit tests.
class CommandRouter {
public:
  CommandRouter(EngineStateModel& state, std::filesystem::path presetsDir,
                RuntimeCallbacks callbacks = {});

  nlohmann::json handle(const DecodedMessage& msg);
  nlohmann::json handleRawPayload(const std::uint8_t* data, std::size_t size);

  nlohmann::json exportStateJson() const;

private:
  EngineStateModel& state_;
  std::filesystem::path presetsDir_;
  RuntimeCallbacks callbacks_;
};

}  // namespace banix::ipc
