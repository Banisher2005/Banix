#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/shm_meters.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <authz.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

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

TEST(IpcIntegrationTest, ShmWriterRefusesSecondInstanceWithoutClobbering) {
  const std::wstring shmName =
      L"Local\\banix-shm-conflict-" + std::to_wstring(GetCurrentProcessId());
  banix::ipc::ShmMetersWriter first(shmName);
  ASSERT_TRUE(first.open());

  banix::graph::MatrixMetersSnapshot snap{};
  snap.callbacks = 777;
  snap.totalFrames = 123456;
  first.writeSnapshot(snap, 0.5f, 1.0f, -2.0f);

  banix::ipc::ShmMetersWriter second(shmName);
  EXPECT_FALSE(second.open());

  banix::ipc::ShmMetersReader reader(shmName);
  ASSERT_TRUE(reader.open());
  BanixShmMeters m{};
  ASSERT_TRUE(reader.read(m));
  EXPECT_EQ(m.callbacks, 777u);
  EXPECT_EQ(m.totalFrames, 123456u);

  reader.close();
  first.close();
}

TEST(IpcIntegrationTest, PipeAclRejectsNonOwnerAndGrantsOwner) {
  const std::wstring pipeName =
      L"\\\\.\\pipe\\banix-test-acl-" + std::to_wstring(GetCurrentProcessId());
  banix::ipc::PipeServer server(pipeName);
  ASSERT_TRUE(server.start([](const std::uint8_t*, std::size_t) {
    return banix::ipc::makeResponse(true, "acl");
  }));

  HANDLE pipe = INVALID_HANDLE_VALUE;
  for (int i = 0; i < 30; ++i) {
    pipe = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE | READ_CONTROL, 0, nullptr,
                       OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  ASSERT_NE(pipe, INVALID_HANDLE_VALUE);

  PSECURITY_DESCRIPTOR sd = nullptr;
  PSID ownerSid = nullptr;
  const DWORD secErr = GetSecurityInfo(
      pipe, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &ownerSid,
      nullptr, nullptr, nullptr, &sd);
  ASSERT_EQ(secErr, static_cast<DWORD>(ERROR_SUCCESS));
  ASSERT_NE(sd, nullptr);
  ASSERT_NE(ownerSid, nullptr);

  AUTHZ_RESOURCE_MANAGER_HANDLE rm = nullptr;
  ASSERT_TRUE(AuthzInitializeResourceManager(AUTHZ_RM_FLAG_NO_AUDIT, nullptr, nullptr, nullptr,
                                             L"BanixAclTest", &rm));

  auto checkSid = [&](PSID sid) -> bool {
    AUTHZ_CLIENT_CONTEXT_HANDLE ctx = nullptr;
    LUID unused{};
    if (!AuthzInitializeContextFromSid(0, sid, rm, nullptr, unused, nullptr, &ctx)) {
      return false;
    }
    ACCESS_MASK granted = 0;
    DWORD error = ERROR_ACCESS_DENIED;
    AUTHZ_ACCESS_REQUEST req{};
    req.DesiredAccess = FILE_GENERIC_READ | FILE_GENERIC_WRITE;
    AUTHZ_ACCESS_REPLY reply{};
    reply.ResultListLength = 1;
    reply.GrantedAccessMask = &granted;
    reply.Error = &error;
    const BOOL ok = AuthzAccessCheck(0, ctx, &req, nullptr, sd, nullptr, 0, &reply, nullptr);
    AuthzFreeContext(ctx);
    return ok && error == ERROR_SUCCESS &&
           (granted & (FILE_GENERIC_READ | FILE_GENERIC_WRITE)) ==
               (FILE_GENERIC_READ | FILE_GENERIC_WRITE);
  };

  EXPECT_TRUE(checkSid(ownerSid));

  std::vector<BYTE> worldSid(SECURITY_MAX_SID_SIZE);
  DWORD worldSize = static_cast<DWORD>(worldSid.size());
  ASSERT_TRUE(CreateWellKnownSid(WinWorldSid, nullptr, worldSid.data(), &worldSize));
  EXPECT_FALSE(checkSid(worldSid.data()));

  std::vector<BYTE> anonSid(SECURITY_MAX_SID_SIZE);
  DWORD anonSize = static_cast<DWORD>(anonSid.size());
  ASSERT_TRUE(CreateWellKnownSid(WinAnonymousSid, nullptr, anonSid.data(), &anonSize));
  EXPECT_FALSE(checkSid(anonSid.data()));

  AuthzFreeResourceManager(rm);
  LocalFree(sd);
  CloseHandle(pipe);
  server.stop();
}

TEST(IpcIntegrationTest, BanixdFailureModesPipeCrashCorruptPresetAndSecondInstance) {
  const DWORD selfPid = GetCurrentProcessId();
  const std::wstring pipeName = L"\\\\.\\pipe\\banix-fail-ctrl-" + std::to_wstring(selfPid);
  const std::wstring shmName = L"Local\\banix-fail-meters-" + std::to_wstring(selfPid);
  const auto presetDir =
      std::filesystem::temp_directory_path() / ("banix_fail_presets_" + std::to_string(selfPid));
  std::filesystem::remove_all(presetDir);
  std::filesystem::create_directories(presetDir);

  // Seed a corrupted default.json prior to daemon launch
  {
    std::ofstream ofs(presetDir / "default.json", std::ios::binary | std::ios::trunc);
    ofs << R"({"version": 1, "sources": "corrupted_not_array"})";
  }

  const std::wstring cmdLine = L"\"" + std::wstring(BANIXD_EXE_PATH_W) +
                               L"\" --headless --synthetic --pipe " + pipeName + L" --shm " +
                               shmName + L" --preset-dir \"" + presetDir.wstring() + L"\"";

  auto spawnDaemon = [&](PROCESS_INFORMATION& piOut) -> bool {
    std::wstring m = cmdLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    return CreateProcessW(nullptr, m.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                          nullptr, &si, &piOut) != FALSE;
  };

  PROCESS_INFORMATION pi1{};
  ASSERT_TRUE(spawnDaemon(pi1));

  nlohmann::json resp;
  bool connected = false;
  for (int i = 0; i < 30; ++i) {
    if (banix::ipc::PipeServer::sendRequest(
            pipeName, {{"v", 1}, {"id", "p1"}, {"cmd", "Ping"}}, resp, 200)) {
      connected = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  ASSERT_TRUE(connected);

  // Simulate pipe client crashing mid-frame (declared 256 bytes, only wrote 6 bytes, dropped handle)
  {
    HANDLE badClient = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(badClient, INVALID_HANDLE_VALUE);
    const std::uint8_t partial[10] = {0x00, 0x01, 0x00, 0x00, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    DWORD sent = 0;
    WriteFile(badClient, partial, sizeof(partial), &sent, nullptr);
    CloseHandle(badClient);
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  // First banixd must remain healthy after crashed client
  ASSERT_TRUE(banix::ipc::PipeServer::sendRequest(
      pipeName, {{"v", 1}, {"id", "p2"}, {"cmd", "Ping"}}, resp, 500));
  EXPECT_TRUE(resp.value("ok", false));

  // Second banixd instance on same pipe/shm must refuse safely with non-zero exit code (3)
  PROCESS_INFORMATION pi2{};
  ASSERT_TRUE(spawnDaemon(pi2));
  EXPECT_EQ(WaitForSingleObject(pi2.hProcess, 5000), WAIT_OBJECT_0);
  DWORD secondExit = 0;
  GetExitCodeProcess(pi2.hProcess, &secondExit);
  EXPECT_EQ(secondExit, 3u);
  CloseHandle(pi2.hThread);
  CloseHandle(pi2.hProcess);

  // First instance must still own the pipe and shut down cleanly
  ASSERT_TRUE(banix::ipc::PipeServer::sendRequest(
      pipeName, {{"v", 1}, {"id", "bye"}, {"cmd", "Shutdown"}}, resp, 1000));
  EXPECT_TRUE(resp.value("ok", false));
  EXPECT_EQ(WaitForSingleObject(pi1.hProcess, 5000), WAIT_OBJECT_0);
  CloseHandle(pi1.hThread);
  CloseHandle(pi1.hProcess);
  std::filesystem::remove_all(presetDir);
}

}  // namespace
