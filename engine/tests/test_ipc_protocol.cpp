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

}  // namespace
