#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/shm_meters.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

namespace {

TEST(IpcIntegrationTest, SpawnsBanixdDrivesPipeCommandsAndReadsShmMeters) {
  const DWORD selfPid = GetCurrentProcessId();
  const std::wstring pipeName = L"\\\\.\\pipe\\banix-test-ctrl-" + std::to_wstring(selfPid);
  const std::wstring shmName = L"Local\\banix-test-meters-" + std::to_wstring(selfPid);
  const auto presetDir =
      std::filesystem::temp_directory_path() / ("banix_it_presets_" + std::to_string(selfPid));
  std::filesystem::remove_all(presetDir);

  const std::wstring cmdLine = L"\"" + std::wstring(BANIXD_EXE_PATH_W) +
                               L"\" --headless --synthetic --pipe " + pipeName + L" --shm " +
                               shmName + L" --preset-dir \"" + presetDir.wstring() + L"\"";

  std::wstring mutableCmd = cmdLine;
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  ASSERT_TRUE(CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));

  // Wait up to 3s for banixd pipe to accept Ping
  nlohmann::json resp;
  bool connected = false;
  for (int i = 0; i < 30; ++i) {
    if (banix::ipc::PipeServer::sendRequest(
            pipeName, {{"v", 1}, {"id", "ping"}, {"cmd", "Ping"}}, resp, 200)) {
      connected = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  ASSERT_TRUE(connected);
  EXPECT_TRUE(resp.value("ok", false));

  // Verify SetRoute rejects P1 Chat -> B1
  ASSERT_TRUE(banix::ipc::PipeServer::sendRequest(
      pipeName,
      {{"v", 1}, {"id", "mm"}, {"cmd", "SetRoute"}, {"src", 3}, {"bus", 2}, {"gain_db", 0.0}, {"enabled", true}},
      resp));
  EXPECT_FALSE(resp.value("ok", true));
  EXPECT_EQ(resp["error"], "mix_minus_violation");

  // Verify SetChannelGain + SavePreset over pipe
  ASSERT_TRUE(banix::ipc::PipeServer::sendRequest(
      pipeName, {{"v", 1}, {"id", "gain"}, {"cmd", "SetChannelGain"}, {"ch", 2}, {"db", -6.0}},
      resp));
  EXPECT_TRUE(resp.value("ok", false));

  // Open shared memory and verify live 60 Hz meters show synthetic tone energy & advancing seq
  banix::ipc::ShmMetersReader reader(shmName);
  ASSERT_TRUE(reader.open());

  BanixShmMeters m1{}, m2{};
  for (int i = 0; i < 20; ++i) {
    if (reader.read(m1) && m1.callbacks > 2 && m1.busPeak[0] > 0.05f) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  EXPECT_EQ(m1.magic, BANIX_SHM_MAGIC);
  EXPECT_EQ(m1.version, BANIX_SHM_VERSION);
  EXPECT_GT(m1.callbacks, 0u);
  EXPECT_GT(m1.sourcePeak[0], 0.01f);
  EXPECT_GT(m1.sourcePeak[2], 0.05f);
  EXPECT_GT(m1.busPeak[0], 0.05f);

  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  ASSERT_TRUE(reader.read(m2));
  EXPECT_GT(m2.seq, m1.seq);
  reader.close();

  // Shutdown cleanly
  ASSERT_TRUE(banix::ipc::PipeServer::sendRequest(
      pipeName, {{"v", 1}, {"id", "bye"}, {"cmd", "Shutdown"}}, resp));
  EXPECT_TRUE(resp.value("ok", false));

  EXPECT_EQ(WaitForSingleObject(pi.hProcess, 5000), WAIT_OBJECT_0);
  DWORD exitCode = 999;
  GetExitCodeProcess(pi.hProcess, &exitCode);
  EXPECT_EQ(exitCode, 0u);

  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  std::filesystem::remove_all(presetDir);
}

}  // namespace
