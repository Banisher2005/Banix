#include "banix/ipc/preset_store.hpp"
#include "banix/ipc/protocol.hpp"
#include "shm_layout.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

TEST(IpcProtocolTest, RoundTripsCommandsAndRejectsVersionMismatch) {
  banix::ipc::EngineStateModel state;
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_ipc_proto_test";
  std::filesystem::remove_all(tmpDir);

  banix::ipc::CommandRouter router(state, tmpDir);

  // Ping
  {
    const auto frame = banix::ipc::encodeFrame({{"v", 1}, {"id", "1"}, {"cmd", "Ping"}});
    const auto resp = router.handleRawPayload(frame.data() + 4, frame.size() - 4);
    EXPECT_TRUE(resp.value("ok", false));
    EXPECT_EQ(resp["id"], "1");
    EXPECT_TRUE(resp["data"]["pong"].get<bool>());
  }

  // Version mismatch
  {
    const auto frame = banix::ipc::encodeFrame({{"v", 99}, {"id", "2"}, {"cmd", "Ping"}});
    const auto resp = router.handleRawPayload(frame.data() + 4, frame.size() - 4);
    EXPECT_FALSE(resp.value("ok", true));
    EXPECT_EQ(resp["error"], "version_mismatch");
  }

  // P1 Mix-minus rejection over IPC
  {
    const auto frame = banix::ipc::encodeFrame({
        {"v", 1},
        {"id", "3"},
        {"cmd", "SetRoute"},
        {"src", 3},
        {"bus", 2},
        {"gain_db", 0.0},
        {"enabled", true},
    });
    const auto resp = router.handleRawPayload(frame.data() + 4, frame.size() - 4);
    EXPECT_FALSE(resp.value("ok", true));
    EXPECT_EQ(resp["error"], "mix_minus_violation");
  }

  // P1 Cycle rejection over IPC
  {
    const auto f1 = banix::ipc::encodeFrame({
        {"v", 1}, {"id", "4"}, {"cmd", "SetRoute"}, {"src", 2}, {"bus", 0}, {"gain_db", 0.0}, {"enabled", true},
    });
    EXPECT_TRUE(router.handleRawPayload(f1.data() + 4, f1.size() - 4).value("ok", false));

    const auto f2 = banix::ipc::encodeFrame({
        {"v", 1}, {"id", "5"}, {"cmd", "SetExternalFeedbackLink"}, {"bus", 0}, {"src", 2}, {"linked", true},
    });
    const auto resp = router.handleRawPayload(f2.data() + 4, f2.size() - 4);
    EXPECT_FALSE(resp.value("ok", true));
    EXPECT_EQ(resp["error"], "cycle_detected");
  }

  // Preset save & load round-trip + invalid preset name rejection
  {
    const auto fDelay = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "6"}, {"cmd", "SetBusDelay"}, {"bus", 0}, {"ms", 12.5}});
    EXPECT_TRUE(router.handleRawPayload(fDelay.data() + 4, fDelay.size() - 4).value("ok", false));

    const auto fSave = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "7"}, {"cmd", "SavePreset"}, {"name", "gaming"}});
    EXPECT_TRUE(router.handleRawPayload(fSave.data() + 4, fSave.size() - 4).value("ok", false));

    const auto fBadSave = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "8"}, {"cmd", "SavePreset"}, {"name", "../escape"}});
    EXPECT_FALSE(
        router.handleRawPayload(fBadSave.data() + 4, fBadSave.size() - 4).value("ok", true));

    const auto fDelayReset = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "9"}, {"cmd", "SetBusDelay"}, {"bus", 0}, {"ms", 0.0}});
    EXPECT_TRUE(
        router.handleRawPayload(fDelayReset.data() + 4, fDelayReset.size() - 4).value("ok", false));

    const auto fLoad = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "10"}, {"cmd", "LoadPreset"}, {"name", "gaming"}});
    const auto resp = router.handleRawPayload(fLoad.data() + 4, fLoad.size() - 4);
    EXPECT_TRUE(resp.value("ok", false));
    EXPECT_NEAR(resp["data"]["buses"][0]["delay_ms"].get<double>(), 12.5, 0.01);
  }

  std::filesystem::remove_all(tmpDir);
}

TEST(IpcProtocolTest, FuzzDecoderNeverCrashesOnMalformedOrRandomPayloads) {
  banix::ipc::EngineStateModel state;
  banix::ipc::CommandRouter router(state, std::filesystem::temp_directory_path());

  // Empty & oversized payloads
  EXPECT_FALSE(banix::ipc::decodePayload(nullptr, 0).ok);
  const std::uint8_t oneByte = 0x80;
  EXPECT_FALSE(banix::ipc::decodePayload(&oneByte, banix::ipc::kMaxFrameBytes + 1).ok);

  // Deterministic seeded PRNG fuzzing across 20000 corrupted/random MsgPack payloads
  std::uint32_t rng = 0xDEADBEEFu;
  for (int iter = 0; iter < 20000; ++iter) {
    const std::size_t len = (rng % 160) + 1;
    std::vector<std::uint8_t> buf(len);
    for (std::size_t i = 0; i < len; ++i) {
      rng = rng * 1664525u + 1013904223u;
      buf[i] = static_cast<std::uint8_t>((rng >> 24) & 0xFFu);
    }
    const auto resp = router.handleRawPayload(buf.data(), buf.size());
    EXPECT_TRUE(resp.is_object());
    EXPECT_EQ(resp["v"], banix::ipc::kProtocolVersion);
  }
}

TEST(IpcProtocolTest, RejectsPresetPathTraversalAndCorruptedPresetFiles) {
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_preset_security_test";
  std::filesystem::remove_all(tmpDir);
  std::filesystem::create_directories(tmpDir);

  banix::ipc::EngineStateModel state;
  banix::ipc::CommandRouter router(state, tmpDir);

  // Path traversal & reserved Windows device names
  const std::vector<std::string> badNames = {
      "",
      "../escape",
      "..\\..\\windows\\system32\\cmd",
      "sub/name",
      "sub\\name",
      "C:evil",
      "CON",
      "nul",
      "COM1",
      "LPT3",
      "   ",
      " leading",
      "trailing ",
  };
  for (const auto& name : badNames) {
    std::string err;
    EXPECT_FALSE(banix::ipc::PresetStore::save(tmpDir, name, state, err)) << "name=" << name;
    EXPECT_FALSE(banix::ipc::PresetStore::load(tmpDir, name, state, err)) << "name=" << name;

    const auto fSave = banix::ipc::encodeFrame({{"v", 1}, {"id", "p"}, {"cmd", "SavePreset"}, {"name", name}});
    EXPECT_FALSE(router.handleRawPayload(fSave.data() + 4, fSave.size() - 4).value("ok", true));
  }

  // Corrupted preset payloads (syntax errors, wrong field types, non-finite numbers, mix-minus route)
  const std::vector<std::string> corruptJsons = {
      "{truncated_json",
      "[]",
      R"({"version": 99})",
      R"({"version": "1"})",
      R"({"version": 1, "sources": "not_an_array"})",
      R"({"version": 1, "sources": [{"index": 0, "gain_db": "not_float"}]})",
      R"({"version": 1, "buses": [{"index": 0, "delay_ms": 1e309}]})",
      R"({"version": 1, "mic_chain": {"hpf_hz": "bad"}})",
      R"({"version": 1, "routes": [{"src": 3, "bus": 2, "gain_db": 0.0, "enabled": true}]})",
  };
  state.policy.setBusDelayMs(0, 7.5f);
  for (std::size_t i = 0; i < corruptJsons.size(); ++i) {
    const auto path = tmpDir / "corrupt.json";
    {
      std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
      ofs << corruptJsons[i];
    }
    std::string err;
    EXPECT_FALSE(banix::ipc::PresetStore::load(tmpDir, "corrupt", state, err)) << "case=" << i;
    EXPECT_FLOAT_EQ(state.policy.snapshot().buses[0].delayMs, 7.5f);
  }

  std::filesystem::remove_all(tmpDir);
}

TEST(IpcProtocolTest, RejectsVirtualCableFeedbackLoopAndHandlesBackToNormal) {
  banix::ipc::EngineStateModel state;
  bool backToNormalCalled = false;
  bool turnOnCalled = false;
  banix::ipc::RuntimeCallbacks cbs;
  cbs.setBusDevice = [&](std::size_t bus, const std::string& dev) -> std::pair<bool, std::string> {
    if (bus == 2 && dev.find("CABLE Input") != std::string::npos &&
        state.sourceDevices[0].find("CABLE Output") != std::string::npos) {
      return {false, "loop_detected"};
    }
    return {true, ""};
  };
  cbs.setSourceDevice = [&](std::size_t ch, const std::string&, const std::string& dev,
                            std::uint32_t) -> std::pair<bool, std::string> {
    if (dev.find("CABLE Output") != std::string::npos &&
        state.busDevices[2].find("CABLE Input") != std::string::npos) {
      return {false, "loop_detected"};
    }
    if (ch < state.sourceDevices.size()) {
      state.sourceDevices[ch] = dev;
    }
    return {true, ""};
  };
  cbs.backToNormal = [&]() -> std::pair<bool, std::string> {
    backToNormalCalled = true;
    return {true, ""};
  };
  cbs.turnBanixOn = [&]() -> std::pair<bool, std::string> {
    turnOnCalled = true;
    return {true, ""};
  };

  banix::ipc::CommandRouter router(state, std::filesystem::temp_directory_path(), cbs);

  const auto fB1 = banix::ipc::encodeFrame(
      {{"v", 1}, {"id", "b1"}, {"cmd", "SetBusDevice"}, {"bus", 2}, {"device_id", "CABLE Input (VB-Audio Virtual Cable)"}});
  EXPECT_TRUE(router.handleRawPayload(fB1.data() + 4, fB1.size() - 4).value("ok", false));

  // Selecting CABLE Output as Mic while B1 is CABLE Input would feed B1 back into B1 -> loop_detected!
  const auto fMicLoop = banix::ipc::encodeFrame(
      {{"v", 1}, {"id", "ml"}, {"cmd", "SetSourceDevice"}, {"ch", 0}, {"kind", "capture"}, {"device_id", "CABLE Output (VB-Audio Virtual Cable)"}});
  const auto rLoop = router.handleRawPayload(fMicLoop.data() + 4, fMicLoop.size() - 4);
  EXPECT_FALSE(rLoop.value("ok", true));
  EXPECT_EQ(rLoop.value("error", ""), "loop_detected");

  state.policy.setSourceMuted(0, true);
  state.policy.setBusMuted(0, true);
  const auto fBtn = banix::ipc::encodeFrame({{"v", 1}, {"id", "rtn"}, {"cmd", "BackToNormal"}});
  const auto rBtn = router.handleRawPayload(fBtn.data() + 4, fBtn.size() - 4);
  EXPECT_TRUE(rBtn.value("ok", false));
  EXPECT_TRUE(backToNormalCalled);
  EXPECT_TRUE(state.standby);
  EXPECT_FALSE(state.policy.snapshot().sources[0].muted);
  EXPECT_FALSE(state.policy.snapshot().buses[0].muted);
  EXPECT_FALSE(state.policy.snapshot().matrix[0][0].enabled);

  const auto fOn = banix::ipc::encodeFrame({{"v", 1}, {"id", "on"}, {"cmd", "TurnBanixOn"}});
  const auto rOn = router.handleRawPayload(fOn.data() + 4, fOn.size() - 4);
  EXPECT_TRUE(rOn.value("ok", false));
  EXPECT_TRUE(turnOnCalled);
  EXPECT_FALSE(state.standby);
}

TEST(IpcProtocolTest, HandlesDuckingMusicBalanceAndSetupTestCommands) {
  banix::ipc::EngineStateModel state;
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_ipc_duck_test";
  std::filesystem::remove_all(tmpDir);

  banix::ipc::RuntimeCallbacks cbs;
  cbs.playTestTone = []() -> std::pair<bool, std::string> { return {true, ""}; };
  cbs.checkCableStatus = []() -> nlohmann::json {
    return {{"has_cable_input", true}, {"format_ok", true}};
  };
  cbs.runSetupMusicTest = []() -> nlohmann::json {
    return {{"passed", true}, {"stereo_ok", true}, {"clipped", false}};
  };

  banix::ipc::CommandRouter router(state, tmpDir, cbs);

  const auto fDuck = banix::ipc::encodeFrame(
      {{"v", 1}, {"id", "d1"}, {"cmd", "SetDucking"}, {"enabled", false}, {"depth_db", -12.0}});
  EXPECT_TRUE(router.handleRawPayload(fDuck.data() + 4, fDuck.size() - 4).value("ok", false));

  const auto fBal = banix::ipc::encodeFrame(
      {{"v", 1}, {"id", "b1"}, {"cmd", "SetMusicBalance"}, {"balance", 0.25}});
  EXPECT_TRUE(router.handleRawPayload(fBal.data() + 4, fBal.size() - 4).value("ok", false));

  const auto fTone = banix::ipc::encodeFrame({{"v", 1}, {"id", "t1"}, {"cmd", "PlayTestTone"}});
  EXPECT_TRUE(router.handleRawPayload(fTone.data() + 4, fTone.size() - 4).value("ok", false));

  const auto fCable = banix::ipc::encodeFrame({{"v", 1}, {"id", "c1"}, {"cmd", "CheckCableStatus"}});
  const auto rCable = router.handleRawPayload(fCable.data() + 4, fCable.size() - 4);
  EXPECT_TRUE(rCable.value("ok", false));
  EXPECT_TRUE(rCable["data"].value("format_ok", false));

  const auto fMus = banix::ipc::encodeFrame({{"v", 1}, {"id", "m1"}, {"cmd", "RunSetupMusicTest"}});
  const auto rMus = router.handleRawPayload(fMus.data() + 4, fMus.size() - 4);
  EXPECT_TRUE(rMus.value("ok", false));
  EXPECT_TRUE(rMus["data"].value("stereo_ok", false));

  // SavePreset & reload verifies ducking + balance persist cleanly
  const auto fSave = banix::ipc::encodeFrame({{"v", 1}, {"id", "sv"}, {"cmd", "SavePreset"}, {"name", "ducked"}});
  EXPECT_TRUE(router.handleRawPayload(fSave.data() + 4, fSave.size() - 4).value("ok", false));

  const auto fDuckReset = banix::ipc::encodeFrame(
      {{"v", 1}, {"id", "dr"}, {"cmd", "SetDucking"}, {"enabled", true}, {"depth_db", -10.0}});
  EXPECT_TRUE(router.handleRawPayload(fDuckReset.data() + 4, fDuckReset.size() - 4).value("ok", false));

  const auto fLoad = banix::ipc::encodeFrame({{"v", 1}, {"id", "ld"}, {"cmd", "LoadPreset"}, {"name", "ducked"}});
  const auto rLoad = router.handleRawPayload(fLoad.data() + 4, fLoad.size() - 4);
  EXPECT_TRUE(rLoad.value("ok", false));
  EXPECT_FALSE(rLoad["data"].value("auto_duck_enabled", true));
  EXPECT_NEAR(rLoad["data"].value("music_balance", 0.5), 0.25, 0.01);

  std::filesystem::remove_all(tmpDir);
}

TEST(IpcProtocolTest, MultiOutputCommandsPhysicalMasterAndV1PresetBackwardCompatibility) {
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_ipc_multi_out_test";
  std::filesystem::remove_all(tmpDir);
  std::filesystem::create_directories(tmpDir);

  banix::ipc::EngineStateModel state;
  std::vector<std::pair<std::size_t, std::string>> boundDevices;
  banix::ipc::RuntimeCallbacks cbs;
  cbs.setBusDevice = [&](std::size_t bus, const std::string& dev) -> std::pair<bool, std::string> {
    boundDevices.emplace_back(bus, dev);
    return {true, ""};
  };

  banix::ipc::CommandRouter router(state, tmpDir, cbs);
  auto send = [&](const nlohmann::json& obj) {
    const auto frame = banix::ipc::encodeFrame(obj);
    return router.handleRawPayload(frame.data() + 4, frame.size() - 4);
  };

  // 1. AddPhysicalOutput fills slot 0 when empty, then 1, then 4..15
  const auto rAdd0 = send({{"v", 1}, {"id", "a0"}, {"cmd", "AddPhysicalOutput"}, {"device_id", "hp-a1"}});
  ASSERT_TRUE(rAdd0.value("ok", false));
  EXPECT_EQ(rAdd0["data"]["bus"].get<std::size_t>(), 0u);

  const auto rAdd1 = send({
      {"v", 1},
      {"id", "a1"},
      {"cmd", "AddPhysicalOutput"},
      {"device_id", "bt-buds"},
      {"gain_db", -3.5},
      {"delay_ms", 350.0},
      {"linked_to_master", true},
      {"mirror_system", true},
  });
  ASSERT_TRUE(rAdd1.value("ok", false));
  EXPECT_EQ(rAdd1["data"]["bus"].get<std::size_t>(), 1u);
  EXPECT_TRUE(state.policy.snapshot().matrix[1][1].enabled);  // System -> bus 1
  EXPECT_NEAR(state.policy.snapshot().buses[1].delayMs, 350.0f, 0.01f);

  const auto rAdd2 = send({
      {"v", 1},
      {"id", "a2"},
      {"cmd", "AddPhysicalOutput"},
      {"device_id", "desk-speakers"},
      {"mirror_source_bus", 0},
      {"linked_to_master", false},
  });
  ASSERT_TRUE(rAdd2.value("ok", false));
  EXPECT_EQ(rAdd2["data"]["bus"].get<std::size_t>(), 4u);  // Skips B1 (2) and B2 (3)

  // Re-adding an already active device updates in-place and returns the same bus
  const auto rAdd1Dup = send({
      {"v", 1},
      {"id", "a1d"},
      {"cmd", "AddPhysicalOutput"},
      {"device_id", "bt-buds"},
      {"delay_ms", 420.0},
  });
  ASSERT_TRUE(rAdd1Dup.value("ok", false));
  EXPECT_EQ(rAdd1Dup["data"]["bus"].get<std::size_t>(), 1u);
  EXPECT_NEAR(state.policy.snapshot().buses[1].delayMs, 420.0f, 0.01f);

  // 2. SetBusGain, SetBusConfig, SetPhysicalMaster
  EXPECT_TRUE(send({{"v", 1}, {"id", "bg"}, {"cmd", "SetBusGain"}, {"bus", 4}, {"db", -6.0}}).value("ok", false));
  EXPECT_NEAR(state.policy.snapshot().buses[4].gainDb, -6.0f, 0.01f);
  EXPECT_FALSE(send({{"v", 1}, {"id", "bgbad"}, {"cmd", "SetBusGain"}, {"bus", 99}, {"db", 0.0}}).value("ok", true));

  EXPECT_TRUE(send({{"v", 1}, {"id", "bc"}, {"cmd", "SetBusConfig"}, {"bus", 4}, {"mirror_source_bus", 0}, {"linked_to_master", true}, {"active", true}}).value("ok", false));
  EXPECT_EQ(state.policy.snapshot().buses[4].mirrorSourceBus, 0);
  EXPECT_TRUE(state.policy.snapshot().buses[4].linkedToMaster);
  // Mirror into B1 must be rejected for P1 mix-minus
  EXPECT_EQ(send({{"v", 1}, {"id", "bcb1"}, {"cmd", "SetBusConfig"}, {"bus", 2}, {"mirror_source_bus", 0}}).value("error", ""), "mix_minus_violation");

  const auto rPm = send({{"v", 1}, {"id", "pm"}, {"cmd", "SetPhysicalMaster"}, {"db", -9.0}, {"muted", true}});
  ASSERT_TRUE(rPm.value("ok", false));
  EXPECT_NEAR(rPm["data"]["gain_db"].get<double>(), -9.0, 0.01);
  EXPECT_TRUE(rPm["data"]["muted"].get<bool>());

  // Clamp check on SetPhysicalMaster
  const auto rPmClamp = send({{"v", 1}, {"id", "pmc"}, {"cmd", "SetPhysicalMaster"}, {"db", 40.0}, {"muted", false}});
  ASSERT_TRUE(rPmClamp.value("ok", false));
  EXPECT_NEAR(rPmClamp["data"]["gain_db"].get<double>(), 12.0, 0.01);

  // 3. GetState exposes physical_master + 16 buses with role/mirror_source_bus/linked_to_master/is_physical
  const auto rState = send({{"v", 1}, {"id", "gs"}, {"cmd", "GetState"}});
  ASSERT_TRUE(rState.value("ok", false));
  ASSERT_EQ(rState["data"]["buses"].size(), 16u);
  EXPECT_NEAR(rState["data"]["physical_master"]["gain_db"].get<double>(), 12.0, 0.01);
  EXPECT_FALSE(rState["data"]["physical_master"]["muted"].get<bool>());
  EXPECT_EQ(rState["data"]["buses"][4]["role"].get<int>(), 4);
  EXPECT_EQ(rState["data"]["buses"][4]["mirror_source_bus"].get<int>(), 0);
  EXPECT_TRUE(rState["data"]["buses"][4]["linked_to_master"].get<bool>());
  EXPECT_TRUE(rState["data"]["buses"][4]["is_physical"].get<bool>());
  EXPECT_FALSE(rState["data"]["buses"][2]["is_physical"].get<bool>());
  EXPECT_FALSE(rState["data"]["buses"][3]["is_physical"].get<bool>());

  // 4. SavePreset round-trips new fields and LoadPreset invokes setBusDevice on device changes
  EXPECT_TRUE(send({{"v", 1}, {"id", "sv"}, {"cmd", "SavePreset"}, {"name", "multi"}}).value("ok", false));

  // RemovePhysicalOutput by device_id and by bus
  const auto rRem1 = send({{"v", 1}, {"id", "rm1"}, {"cmd", "RemovePhysicalOutput"}, {"device_id", "bt-buds"}});
  ASSERT_TRUE(rRem1.value("ok", false));
  EXPECT_EQ(rRem1["data"]["bus"].get<std::size_t>(), 1u);
  EXPECT_FALSE(state.policy.snapshot().buses[1].active);
  EXPECT_TRUE(state.busDevices[1].empty());
  EXPECT_FALSE(state.policy.snapshot().matrix[1][1].enabled);

  const auto rRem4 = send({{"v", 1}, {"id", "rm4"}, {"cmd", "RemovePhysicalOutput"}, {"bus", 4}});
  ASSERT_TRUE(rRem4.value("ok", false));
  EXPECT_FALSE(state.policy.snapshot().buses[4].active);
  EXPECT_EQ(state.policy.snapshot().buses[4].mirrorSourceBus, -1);

  boundDevices.clear();
  const auto rReload = send({{"v", 1}, {"id", "ld"}, {"cmd", "LoadPreset"}, {"name", "multi"}});
  ASSERT_TRUE(rReload.value("ok", false));
  EXPECT_EQ(state.busDevices[1], "bt-buds");
  EXPECT_EQ(state.busDevices[4], "desk-speakers");
  EXPECT_EQ(state.policy.snapshot().buses[4].mirrorSourceBus, 0);
  EXPECT_NEAR(state.policy.snapshot().physicalMasterGainDb, 12.0f, 0.01f);
  EXPECT_GE(boundDevices.size(), 2u);

  // 5. Legacy v1 preset (only 8 sources, 4 buses, no mirror/link/physical_master) loads cleanly
  {
    std::ofstream ofs(tmpDir / "legacy_v1.json", std::ios::binary | std::ios::trunc);
    ofs << R"({
      "version": 1,
      "name": "legacy_v1",
      "auto_duck_enabled": true,
      "auto_duck_db": -10.0,
      "music_balance": 0.5,
      "sources": [
        {"index": 0, "role": 0, "gain_db": 0.0, "muted": false, "active": true},
        {"index": 1, "role": 1, "gain_db": 0.0, "muted": false, "active": false}
      ],
      "buses": [
        {"index": 0, "gain_db": -2.0, "muted": false, "active": true, "delay_ms": 15.0, "device_id": "legacy-hp"},
        {"index": 1, "gain_db": 0.0, "muted": false, "active": false, "delay_ms": 0.0, "device_id": ""},
        {"index": 2, "gain_db": 0.0, "muted": false, "active": true, "delay_ms": 0.0, "device_id": "legacy-cable"},
        {"index": 3, "gain_db": 0.0, "muted": false, "active": false, "delay_ms": 0.0, "device_id": ""}
      ],
      "routes": [
        {"src": 0, "bus": 2, "gain_db": 0.0, "enabled": true}
      ]
    })";
  }
  const auto rLegacy = send({{"v", 1}, {"id", "leg"}, {"cmd", "LoadPreset"}, {"name", "legacy_v1"}});
  ASSERT_TRUE(rLegacy.value("ok", false));
  EXPECT_EQ(state.busDevices[0], "legacy-hp");
  EXPECT_TRUE(state.busDevices[4].empty());
  EXPECT_FALSE(state.policy.snapshot().buses[4].active);
  EXPECT_EQ(state.policy.snapshot().buses[4].mirrorSourceBus, -1);
  EXPECT_TRUE(state.policy.snapshot().buses[4].linkedToMaster);
  EXPECT_FALSE(state.policy.snapshot().buses[2].linkedToMaster);
  EXPECT_NEAR(state.policy.snapshot().physicalMasterGainDb, 0.0f, 0.01f);
  EXPECT_FALSE(state.policy.snapshot().physicalMasterMuted);

  std::filesystem::remove_all(tmpDir);
}

TEST(IpcProtocolTest, SendAppToMicMultiAppSlotsStopAllAndUnassign) {
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_ipc_app_to_mic_test";
  std::filesystem::remove_all(tmpDir);
  std::filesystem::create_directories(tmpDir);

  banix::ipc::EngineStateModel state;
  std::vector<std::pair<std::uint32_t, std::size_t>> assignedCalls;
  std::vector<std::size_t> unassignedChannels;
  int ensureVirtualMicCalls = 0;

  banix::ipc::RuntimeCallbacks cbs;
  cbs.assignAppWithMode = [&](std::uint32_t pid, std::size_t ch,
                              const std::string& mode) -> std::pair<bool, std::string> {
    EXPECT_EQ(mode, "process_loopback");
    assignedCalls.emplace_back(pid, ch);
    return {true, ""};
  };
  cbs.unassignApp = [&](std::size_t ch) -> bool {
    unassignedChannels.push_back(ch);
    return true;
  };
  cbs.ensureVirtualMicReady = [&]() -> bool {
    ++ensureVirtualMicCalls;
    state.busDevices[banix::graph::kBusB1] = "{virtual-cable-b1}";
    return true;
  };

  banix::ipc::CommandRouter router(state, tmpDir, cbs);
  auto send = [&](const nlohmann::json& obj) {
    const auto frame = banix::ipc::encodeFrame(obj);
    return router.handleRawPayload(frame.data() + 4, frame.size() - 4);
  };

  // 1. Enable 3 simultaneous apps into B1 -> auto-allocates slots 4, 5, 6
  const auto r1 = send({
      {"v", 1},
      {"id", "s1"},
      {"cmd", "SendAppToMic"},
      {"pid", 1001},
      {"enabled", true},
      {"gain_db", -4.0},
      {"exe", "Spotify.exe"},
      {"display_name", "Spotify"},
  });
  ASSERT_TRUE(r1.value("ok", false));
  EXPECT_EQ(r1["data"]["slot"].get<std::size_t>(), 4u);
  EXPECT_EQ(r1["data"]["pid"].get<std::uint32_t>(), 1001u);
  EXPECT_TRUE(r1["data"]["enabled"].get<bool>());
  EXPECT_EQ(r1["data"]["bus"].get<std::size_t>(), 2u);
  EXPECT_EQ(ensureVirtualMicCalls, 1);

  const auto r2 = send({
      {"v", 1},
      {"id", "s2"},
      {"cmd", "SendAppToMic"},
      {"pid", 2002},
      {"enabled", true},
      {"gain_db", -8.5},
      {"exe", "chrome.exe"},
      {"display_name", "YouTube"},
  });
  ASSERT_TRUE(r2.value("ok", false));
  EXPECT_EQ(r2["data"]["slot"].get<std::size_t>(), 5u);

  const auto r3 = send({
      {"v", 1},
      {"id", "s3"},
      {"cmd", "SendAppToMic"},
      {"pid", 3003},
      {"enabled", true},
      {"gain_db", -2.0},
      {"exe", "soundpad.exe"},
      {"display_name", "Soundpad"},
  });
  ASSERT_TRUE(r3.value("ok", false));
  EXPECT_EQ(r3["data"]["slot"].get<std::size_t>(), 6u);
  // B1 already bound after first call -> ensureVirtualMicReady not called again
  EXPECT_EQ(ensureVirtualMicCalls, 1);

  // Verify B1 routes ON, A1 routes OFF (no double-play echo), and per-app gain applied
  const auto& snap = state.policy.snapshot();
  for (std::size_t s : {std::size_t{4}, std::size_t{5}, std::size_t{6}}) {
    EXPECT_TRUE(snap.matrix[s][banix::graph::kBusB1].enabled) << "slot=" << s;
    EXPECT_FALSE(snap.matrix[s][0].enabled) << "A1 must remain OFF for slot=" << s;
    EXPECT_FALSE(snap.sources[s].muted) << "slot=" << s;
  }
  EXPECT_NEAR(snap.sources[4].gainDb, -4.0f, 0.01f);
  EXPECT_NEAR(snap.sources[5].gainDb, -8.5f, 0.01f);
  EXPECT_NEAR(snap.sources[6].gainDb, -2.0f, 0.01f);

  // Verify GetState exposes app_to_mic entries accurately
  const auto rState = send({{"v", 1}, {"id", "gs"}, {"cmd", "GetState"}});
  ASSERT_TRUE(rState.value("ok", false));
  ASSERT_TRUE(rState["data"].contains("app_to_mic"));
  ASSERT_EQ(rState["data"]["app_to_mic"].size(), 3u);
  EXPECT_EQ(rState["data"]["app_to_mic"][0]["slot"].get<std::size_t>(), 4u);
  EXPECT_EQ(rState["data"]["app_to_mic"][0]["pid"].get<std::uint32_t>(), 1001u);
  EXPECT_EQ(rState["data"]["app_to_mic"][0]["exe"].get<std::string>(), "Spotify.exe");
  EXPECT_EQ(rState["data"]["app_to_mic"][0]["display_name"].get<std::string>(), "Spotify");
  EXPECT_NEAR(rState["data"]["app_to_mic"][0]["gain_db"].get<double>(), -4.0, 0.01);
  EXPECT_TRUE(rState["data"]["app_to_mic"][0]["to_mic"].get<bool>());

  // 2. Re-sending same PID reuses its slot cleanly without leaking slots
  const auto r2Reuse = send({
      {"v", 1},
      {"id", "s2r"},
      {"cmd", "SendAppToMic"},
      {"pid", 2002},
      {"enabled", true},
      {"gain_db", -1.5},
  });
  ASSERT_TRUE(r2Reuse.value("ok", false));
  EXPECT_EQ(r2Reuse["data"]["slot"].get<std::size_t>(), 5u);
  EXPECT_NEAR(state.policy.snapshot().sources[5].gainDb, -1.5f, 0.01f);
  EXPECT_EQ(state.assignedApps[5].exe, "chrome.exe");  // preserved on reuse
  EXPECT_EQ(state.assignedApps[7].pid, 0u);            // no slot leaked

  // 3. Disabling one app frees its slot & invokes unassignApp
  unassignedChannels.clear();
  const auto rDis = send({
      {"v", 1},
      {"id", "dis"},
      {"cmd", "SendAppToMic"},
      {"pid", 2002},
      {"enabled", false},
  });
  ASSERT_TRUE(rDis.value("ok", false));
  EXPECT_EQ(rDis["data"]["slot"].get<std::size_t>(), 5u);
  EXPECT_FALSE(rDis["data"]["enabled"].get<bool>());
  ASSERT_EQ(unassignedChannels.size(), 1u);
  EXPECT_EQ(unassignedChannels[0], 5u);
  EXPECT_EQ(state.assignedApps[5].pid, 0u);
  EXPECT_FALSE(state.policy.snapshot().matrix[5][banix::graph::kBusB1].enabled);

  // Disabling an already-disabled / unknown PID is idempotent
  const auto rDisIdem = send({
      {"v", 1},
      {"id", "dis2"},
      {"cmd", "SendAppToMic"},
      {"pid", 2002},
      {"enabled", false},
  });
  ASSERT_TRUE(rDisIdem.value("ok", false));
  EXPECT_EQ(rDisIdem["data"]["slot"].get<int>(), -1);
  EXPECT_FALSE(rDisIdem["data"]["enabled"].get<bool>());

  // 4. StopAllAppToMic kills all remaining active app-to-mic routes in one shot
  unassignedChannels.clear();
  const auto rStopAll = send({{"v", 1}, {"id", "panic"}, {"cmd", "StopAllAppToMic"}});
  ASSERT_TRUE(rStopAll.value("ok", false));
  EXPECT_EQ(rStopAll["data"]["stopped_count"].get<std::size_t>(), 2u);
  EXPECT_EQ(unassignedChannels.size(), 2u);
  EXPECT_FALSE(state.policy.snapshot().matrix[4][banix::graph::kBusB1].enabled);
  EXPECT_FALSE(state.policy.snapshot().matrix[6][banix::graph::kBusB1].enabled);
  EXPECT_EQ(state.assignedApps[4].pid, 0u);
  EXPECT_EQ(state.assignedApps[6].pid, 0u);

  const auto rStateAfterPanic = send({{"v", 1}, {"id", "gs2"}, {"cmd", "GetState"}});
  EXPECT_TRUE(rStateAfterPanic["data"]["app_to_mic"].empty());

  // 5. UnassignApp by pid and by channel (also verifies AssignApp updates assignedApps)
  EXPECT_TRUE(send({
      {"v", 1},
      {"id", "aa1"},
      {"cmd", "AssignApp"},
      {"pid", 4004},
      {"channel", 4},
      {"exe", "vlc.exe"},
      {"display_name", "VLC"},
  }).value("ok", false));
  EXPECT_EQ(state.assignedApps[4].pid, 4004u);

  EXPECT_TRUE(send({
      {"v", 1},
      {"id", "aa2"},
      {"cmd", "SendAppToMic"},
      {"pid", 5005},
      {"enabled", true},
      {"exe", "discord.exe"},
  }).value("ok", false));
  EXPECT_EQ(state.assignedApps[5].pid, 5005u);

  unassignedChannels.clear();
  const auto rUnPid = send({{"v", 1}, {"id", "up"}, {"cmd", "UnassignApp"}, {"pid", 5005}});
  ASSERT_TRUE(rUnPid.value("ok", false));
  EXPECT_TRUE(rUnPid["data"]["unassigned"].get<bool>());
  EXPECT_EQ(rUnPid["data"]["channel"].get<int>(), 5);
  EXPECT_EQ(state.assignedApps[5].pid, 0u);
  EXPECT_FALSE(state.policy.snapshot().matrix[5][banix::graph::kBusB1].enabled);
  ASSERT_EQ(unassignedChannels.size(), 1u);
  EXPECT_EQ(unassignedChannels[0], 5u);

  unassignedChannels.clear();
  const auto rUnCh = send({{"v", 1}, {"id", "uc"}, {"cmd", "UnassignApp"}, {"channel", 4}});
  ASSERT_TRUE(rUnCh.value("ok", false));
  EXPECT_TRUE(rUnCh["data"]["unassigned"].get<bool>());
  EXPECT_EQ(rUnCh["data"]["pid"].get<std::uint32_t>(), 4004u);
  EXPECT_EQ(state.assignedApps[4].pid, 0u);
  ASSERT_EQ(unassignedChannels.size(), 1u);
  EXPECT_EQ(unassignedChannels[0], 4u);

  // 6. Filling all 8 app slots (4..11) and requesting a 9th fails cleanly
  for (std::uint32_t i = 0; i < 8; ++i) {
    const auto rFill = send({
        {"v", 1},
        {"id", "fill"},
        {"cmd", "SendAppToMic"},
        {"pid", 9000u + i},
        {"enabled", true},
    });
    ASSERT_TRUE(rFill.value("ok", false)) << "slot fill i=" << i;
    EXPECT_EQ(rFill["data"]["slot"].get<std::size_t>(), 4u + i);
  }
  const auto rFull = send({
      {"v", 1},
      {"id", "full"},
      {"cmd", "SendAppToMic"},
      {"pid", 9999u},
      {"enabled", true},
  });
  EXPECT_FALSE(rFull.value("ok", true));
  EXPECT_EQ(rFull.value("error", ""), "all app-to-mic slots in use");

  std::filesystem::remove_all(tmpDir);
}

TEST(IpcProtocolTest, SetDeviceOsVolumeValidatesClampsAndDispatches) {
  banix::ipc::EngineStateModel state;
  const auto tmpDir = std::filesystem::temp_directory_path() / "banix_ipc_os_vol_test";

  // Without callback -> feature_unavailable
  {
    banix::ipc::CommandRouter routerNoCb(state, tmpDir);
    const auto f = banix::ipc::encodeFrame(
        {{"v", 1}, {"id", "no1"}, {"cmd", "SetDeviceOsVolume"}, {"device_id", "{dev-1}"}, {"volume", 0.5}});
    const auto resp = routerNoCb.handleRawPayload(f.data() + 4, f.size() - 4);
    EXPECT_FALSE(resp.value("ok", true));
    EXPECT_EQ(resp.value("error", ""), "feature_unavailable");
  }

  struct CallRecord {
    std::string deviceId;
    bool applyVol{false};
    float volume{0.0f};
    bool applyMute{false};
    bool muted{false};
  };
  std::vector<CallRecord> calls;
  bool failNext = false;

  banix::ipc::RuntimeCallbacks cbs;
  cbs.setDeviceOsVolume = [&](const std::string& devId, bool applyVol, float vol, bool applyMute,
                              bool muted) -> std::pair<bool, std::string> {
    if (failNext) {
      failNext = false;
      return {false, "os_volume_set_failed"};
    }
    calls.push_back({devId, applyVol, vol, applyMute, muted});
    return {true, ""};
  };

  banix::ipc::CommandRouter router(state, tmpDir, cbs);
  auto send = [&](const nlohmann::json& obj) {
    const auto frame = banix::ipc::encodeFrame(obj);
    return router.handleRawPayload(frame.data() + 4, frame.size() - 4);
  };

  // Validation errors
  EXPECT_EQ(send({{"v", 1}, {"id", "e1"}, {"cmd", "SetDeviceOsVolume"}, {"volume", 0.5}}).value("error", ""),
            "invalid_args");
  EXPECT_EQ(send({{"v", 1}, {"id", "e2"}, {"cmd", "SetDeviceOsVolume"}, {"device_id", ""}, {"volume", 0.5}})
                .value("error", ""),
            "invalid_args");
  EXPECT_EQ(send({{"v", 1}, {"id", "e3"}, {"cmd", "SetDeviceOsVolume"}, {"device_id", "{dev-1}"}})
                .value("error", ""),
            "invalid_args");
  EXPECT_EQ(send({{"v", 1}, {"id", "e4"}, {"cmd", "SetDeviceOsVolume"}, {"device_id", "{dev-1}"}, {"volume", "loud"}})
                .value("error", ""),
            "invalid_args");
  EXPECT_EQ(send({{"v", 1}, {"id", "e5"}, {"cmd", "SetDeviceOsVolume"}, {"device_id", "{dev-1}"}, {"muted", 1}})
                .value("error", ""),
            "invalid_args");
  EXPECT_TRUE(calls.empty());

  // Both volume and muted
  const auto r1 = send({
      {"v", 1},
      {"id", "ok1"},
      {"cmd", "SetDeviceOsVolume"},
      {"device_id", "{dev-spk}"},
      {"volume", 0.8},
      {"muted", false},
  });
  ASSERT_TRUE(r1.value("ok", false));
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].deviceId, "{dev-spk}");
  EXPECT_TRUE(calls[0].applyVol);
  EXPECT_NEAR(calls[0].volume, 0.8f, 1e-4f);
  EXPECT_TRUE(calls[0].applyMute);
  EXPECT_FALSE(calls[0].muted);
  EXPECT_NEAR(r1["data"]["volume"].get<double>(), 0.8, 1e-4);
  EXPECT_FALSE(r1["data"]["muted"].get<bool>());

  // Clamping above 1.0 and below 0.0
  const auto r2 = send({
      {"v", 1},
      {"id", "ok2"},
      {"cmd", "SetDeviceOsVolume"},
      {"device_id", "{dev-spk}"},
      {"volume", 1.75},
  });
  ASSERT_TRUE(r2.value("ok", false));
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_TRUE(calls[1].applyVol);
  EXPECT_FLOAT_EQ(calls[1].volume, 1.0f);
  EXPECT_FALSE(calls[1].applyMute);

  const auto r3 = send({
      {"v", 1},
      {"id", "ok3"},
      {"cmd", "SetDeviceOsVolume"},
      {"device_id", "{dev-spk}"},
      {"volume", -0.5},
  });
  ASSERT_TRUE(r3.value("ok", false));
  ASSERT_EQ(calls.size(), 3u);
  EXPECT_FLOAT_EQ(calls[2].volume, 0.0f);

  // Mute-only
  const auto r4 = send({
      {"v", 1},
      {"id", "ok4"},
      {"cmd", "SetDeviceOsVolume"},
      {"device_id", "{dev-bt}"},
      {"muted", true},
  });
  ASSERT_TRUE(r4.value("ok", false));
  ASSERT_EQ(calls.size(), 4u);
  EXPECT_FALSE(calls[3].applyVol);
  EXPECT_TRUE(calls[3].applyMute);
  EXPECT_TRUE(calls[3].muted);

  // Callback error propagation
  failNext = true;
  const auto rFail = send({
      {"v", 1},
      {"id", "f1"},
      {"cmd", "SetDeviceOsVolume"},
      {"device_id", "{dev-missing}"},
      {"muted", false},
  });
  EXPECT_FALSE(rFail.value("ok", true));
  EXPECT_EQ(rFail.value("error", ""), "os_volume_set_failed");
}

TEST(IpcProtocolTest, SetSourceDevicePersistsMicSelectionInDefaultPreset) {
  const auto tmpDir =
      std::filesystem::temp_directory_path() / "banix_source_device_preset_roundtrip";
  std::error_code ec;
  std::filesystem::remove_all(tmpDir, ec);
  std::filesystem::create_directories(tmpDir, ec);

  banix::ipc::EngineStateModel state;
  banix::ipc::RuntimeCallbacks cb;
  cb.setSourceDevice = [](std::size_t, const std::string&, const std::string&,
                          std::uint32_t) -> std::pair<bool, std::string> { return {true, ""}; };
  banix::ipc::CommandRouter router(state, tmpDir, cb);

  auto send = [&](const nlohmann::json& obj) {
    const auto frame = banix::ipc::encodeFrame(obj);
    return router.handleRawPayload(frame.data() + 4, frame.size() - 4);
  };

  // Pinning Microphone Array on source 0 auto-saves default.json
  const auto rPin = send({
      {"v", 1},
      {"id", "mic1"},
      {"cmd", "SetSourceDevice"},
      {"ch", 0},
      {"kind", "capture"},
      {"device_id", "{mic-array-48k}"},
  });
  ASSERT_TRUE(rPin.value("ok", false));
  EXPECT_EQ(state.sourceDevices[0], "{mic-array-48k}");

  banix::ipc::EngineStateModel reloaded;
  std::string err;
  ASSERT_TRUE(banix::ipc::PresetStore::load(tmpDir, "default", reloaded, err)) << err;
  EXPECT_EQ(reloaded.sourceDevices[0], "{mic-array-48k}");

  // Clearing back to smart default ("") persists empty preference cleanly
  const auto rAuto = send({
      {"v", 1},
      {"id", "mic2"},
      {"cmd", "SetSourceDevice"},
      {"ch", 0},
      {"kind", "capture"},
      {"device_id", ""},
  });
  ASSERT_TRUE(rAuto.value("ok", false));
  banix::ipc::EngineStateModel reloadedAuto;
  ASSERT_TRUE(banix::ipc::PresetStore::load(tmpDir, "default", reloadedAuto, err)) << err;
  EXPECT_TRUE(reloadedAuto.sourceDevices[0].empty());

  std::filesystem::remove_all(tmpDir, ec);
}

}  // namespace
