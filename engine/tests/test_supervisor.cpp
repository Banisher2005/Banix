#include "banix/platform/default_device_guard.hpp"
#include "banix/platform/supervisor.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {

class MockDefaultDeviceBackend final : public banix::platform::IDefaultDeviceBackend {
public:
  std::wstring consoleId = L"{real-speakers}";
  std::wstring commId = L"{real-headset}";
  std::wstring captureConsoleId = L"{real-mic}";
  std::wstring captureCommId = L"{real-mic-comm}";

  bool getDefaultRenderEndpoint(banix::platform::AudioRole role,
                                std::wstring& outDeviceId) override {
    switch (role) {
      case banix::platform::AudioRole::Console:
      case banix::platform::AudioRole::Multimedia:
        outDeviceId = consoleId;
        return true;
      case banix::platform::AudioRole::Communications:
        outDeviceId = commId;
        return true;
    }
    return false;
  }

  bool setDefaultRenderEndpoint(const std::wstring& deviceId,
                                banix::platform::AudioRole role) override {
    switch (role) {
      case banix::platform::AudioRole::Console:
      case banix::platform::AudioRole::Multimedia:
        consoleId = deviceId;
        return true;
      case banix::platform::AudioRole::Communications:
        commId = deviceId;
        return true;
    }
    return false;
  }

  bool getDefaultCaptureEndpoint(banix::platform::AudioRole role,
                                 std::wstring& outDeviceId) override {
    switch (role) {
      case banix::platform::AudioRole::Console:
      case banix::platform::AudioRole::Multimedia:
        outDeviceId = captureConsoleId;
        return true;
      case banix::platform::AudioRole::Communications:
        outDeviceId = captureCommId;
        return true;
    }
    return false;
  }

  bool setDefaultCaptureEndpoint(const std::wstring& deviceId,
                                 banix::platform::AudioRole role) override {
    switch (role) {
      case banix::platform::AudioRole::Console:
      case banix::platform::AudioRole::Multimedia:
        captureConsoleId = deviceId;
        return true;
      case banix::platform::AudioRole::Communications:
        captureCommId = deviceId;
        return true;
    }
    return false;
  }
};

TEST(DefaultDeviceGuardTest, RestoresPreviousDefaultsOnExitAndCrashBackup) {
  const auto tempFile =
      std::filesystem::temp_directory_path() / "banix_test_default_device_backup.json";
  std::filesystem::remove(tempFile);

  MockDefaultDeviceBackend backend;
  {
    banix::platform::DefaultDeviceGuard guard(backend, tempFile);
    ASSERT_TRUE(guard.arm(L"{banix-system}"));
    EXPECT_TRUE(guard.isArmed());
    EXPECT_EQ(backend.consoleId, L"{banix-system}");
    EXPECT_EQ(backend.commId, L"{banix-system}");
    EXPECT_TRUE(std::filesystem::exists(tempFile));
  }
  // Destructor must restore previous default endpoints and clean backup file
  EXPECT_EQ(backend.consoleId, L"{real-speakers}");
  EXPECT_EQ(backend.commId, L"{real-headset}");
  EXPECT_FALSE(std::filesystem::exists(tempFile));

  // Simulate crash recovery where guard never ran destructor
  {
    banix::platform::DefaultDeviceGuard guard(backend, tempFile);
    ASSERT_TRUE(guard.arm(L"{banix-system}"));
    // Simulate crash leaving backup file behind without calling restore()
    std::filesystem::copy_file(tempFile,
                               std::filesystem::temp_directory_path() / "banix_crash_copy.json",
                               std::filesystem::copy_options::overwrite_existing);
  }
  backend.consoleId = L"{banix-system}";
  backend.commId = L"{banix-system}";
  const auto crashCopy = std::filesystem::temp_directory_path() / "banix_crash_copy.json";
  EXPECT_TRUE(banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, crashCopy));
  EXPECT_EQ(backend.consoleId, L"{real-speakers}");
  EXPECT_EQ(backend.commId, L"{real-headset}");
  EXPECT_FALSE(std::filesystem::exists(crashCopy));
}

TEST(SupervisorTest, DisablesEcoQosAndDeliversEventsCleanly) {
  EXPECT_TRUE(banix::platform::disableEcoQos());

  banix::platform::Supervisor sup;
  std::atomic<int> received{0};
  ASSERT_TRUE(sup.start([&](const banix::platform::SupervisorEvent& ev) {
    if (ev.kind == banix::platform::SupervisorEventKind::StreamDeviceLost) {
      received.fetch_add(1, std::memory_order_relaxed);
    }
  }));

  sup.notifyStreamLost(L"test-mic");
  for (int i = 0; i < 30 && received.load() == 0; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  EXPECT_EQ(received.load(), 1);
  sup.stop();
}

TEST(SupervisorTest, HandlesCorruptedCrashBackupAndChurnAndPowerResumeEvents) {
  // Corrupted crash backup JSON must never throw or corrupt defaults
  const auto badBackup =
      std::filesystem::temp_directory_path() / "banix_corrupt_backup_test.json";
  {
    std::ofstream ofs(badBackup, std::ios::binary | std::ios::trunc);
    ofs << "{broken_json";
  }
  MockDefaultDeviceBackend backend;
  EXPECT_FALSE(banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, badBackup));

  {
    std::ofstream ofs(badBackup, std::ios::binary | std::ios::trunc);
    ofs << R"({"banix_id": 123, "prev_console": []})";
  }
  EXPECT_FALSE(banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, badBackup));
  std::filesystem::remove(badBackup);

  banix::platform::Supervisor sup;
  std::atomic<int> removedCount{0};
  std::atomic<int> defaultChangedCount{0};
  std::atomic<int> resumeCount{0};
  ASSERT_TRUE(sup.start([&](const banix::platform::SupervisorEvent& ev) {
    using K = banix::platform::SupervisorEventKind;
    if (ev.kind == K::DeviceRemoved) removedCount.fetch_add(1);
    if (ev.kind == K::DefaultDeviceChanged) defaultChangedCount.fetch_add(1);
    if (ev.kind == K::PowerResume) resumeCount.fetch_add(1);
  }));

  sup.notifyEventForTest({banix::platform::SupervisorEventKind::DeviceRemoved, L"{usb-mic}"});
  sup.notifyEventForTest(
      {banix::platform::SupervisorEventKind::DefaultDeviceChanged, L"{new-speakers}"});
  sup.notifyEventForTest({banix::platform::SupervisorEventKind::PowerResume, L""});

  for (int i = 0; i < 40 &&
                  (removedCount.load() == 0 || defaultChangedCount.load() == 0 ||
                   resumeCount.load() == 0);
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  EXPECT_EQ(removedCount.load(), 1);
  EXPECT_EQ(defaultChangedCount.load(), 1);
  EXPECT_EQ(resumeCount.load(), 1);
  sup.stop();
}

TEST(DefaultDeviceGuardTest, SnapshotsAndRestoresBothRenderAndCaptureEndpoints) {
  const auto backupFile =
      std::filesystem::temp_directory_path() / "banix_v2_render_capture_backup.json";
  std::filesystem::remove(backupFile);

  MockDefaultDeviceBackend backend;
  EXPECT_TRUE(banix::platform::DefaultDeviceGuard::snapshotDefaultsIfMissing(backend, backupFile));
  EXPECT_TRUE(std::filesystem::exists(backupFile));

  // Mutate both playback and recording defaults as if Banix or user switched them
  backend.consoleId = L"{cable-in}";
  backend.commId = L"{cable-in}";
  backend.captureConsoleId = L"{cable-out}";
  backend.captureCommId = L"{cable-out}";

  // Back-to-normal / crash restore must restore BOTH playback and recording endpoints
  EXPECT_TRUE(banix::platform::DefaultDeviceGuard::restoreFromBackup(backend, backupFile, false));
  EXPECT_EQ(backend.consoleId, L"{real-speakers}");
  EXPECT_EQ(backend.commId, L"{real-headset}");
  EXPECT_EQ(backend.captureConsoleId, L"{real-mic}");
  EXPECT_EQ(backend.captureCommId, L"{real-mic-comm}");

  // Hard-kill cleanup also restores and removes on final teardown when requested
  backend.consoleId = L"{cable-in}";
  backend.captureConsoleId = L"{cable-out}";
  EXPECT_TRUE(banix::platform::DefaultDeviceGuard::restoreFromBackup(backend, backupFile, true));
  EXPECT_EQ(backend.consoleId, L"{real-speakers}");
  EXPECT_EQ(backend.captureConsoleId, L"{real-mic}");
  EXPECT_FALSE(std::filesystem::exists(backupFile));
}

TEST(DefaultDeviceGuardTest, RecoverArmedBackupOnlyNeverClobbersLiveDefaultsWhenUnarmed) {
  const auto backupFile =
      std::filesystem::temp_directory_path() / "banix_unarmed_v2_backup_test.json";
  std::filesystem::remove(backupFile);

  MockDefaultDeviceBackend backend;
  ASSERT_TRUE(banix::platform::DefaultDeviceGuard::snapshotDefaultsIfMissing(backend, backupFile));

  // User later puts on Bluetooth headphones and keeps laptop Microphone Array.
  backend.consoleId = L"{bt-headphones}";
  backend.commId = L"{bt-headphones}";
  backend.captureConsoleId = L"{laptop-mic-array}";
  backend.captureCommId = L"{laptop-mic-array}";

  // Opening Banix must NOT revert Windows defaults back to the stale previous-session snapshot!
  EXPECT_FALSE(
      banix::platform::DefaultDeviceGuard::recoverArmedBackupOnly(backend, backupFile));
  EXPECT_EQ(backend.consoleId, L"{bt-headphones}");
  EXPECT_EQ(backend.commId, L"{bt-headphones}");
  EXPECT_EQ(backend.captureConsoleId, L"{laptop-mic-array}");
  EXPECT_EQ(backend.captureCommId, L"{laptop-mic-array}");
  EXPECT_FALSE(std::filesystem::exists(backupFile));

  // However, if Banix actually armed DefaultDeviceGuard (non-empty banix_id), recovery still works!
  {
    banix::platform::DefaultDeviceGuard guard(backend, backupFile);
    ASSERT_TRUE(guard.arm(L"{banix-system}"));
    std::filesystem::copy_file(
        backupFile, std::filesystem::temp_directory_path() / "banix_armed_crash_copy.json",
        std::filesystem::copy_options::overwrite_existing);
  }
  const auto armedCopy = std::filesystem::temp_directory_path() / "banix_armed_crash_copy.json";
  backend.consoleId = L"{banix-system}";
  backend.commId = L"{banix-system}";
  EXPECT_TRUE(banix::platform::DefaultDeviceGuard::recoverArmedBackupOnly(backend, armedCopy));
  EXPECT_EQ(backend.consoleId, L"{bt-headphones}");
  EXPECT_EQ(backend.commId, L"{bt-headphones}");
  EXPECT_FALSE(std::filesystem::exists(armedCopy));
}

TEST(SupervisorTest, PreservesFlowAndRoleAndDeduplicatesDefaultChangedBursts) {
  banix::platform::Supervisor sup;
  std::atomic<int> renderConsoleCount{0};
  std::atomic<int> captureConsoleCount{0};
  ASSERT_TRUE(sup.start([&](const banix::platform::SupervisorEvent& ev) {
    if (ev.kind == banix::platform::SupervisorEventKind::DefaultDeviceChanged &&
        ev.role == banix::platform::SupervisorRole::Console) {
      if (ev.flow == banix::platform::SupervisorDataFlow::Render) {
        renderConsoleCount.fetch_add(1);
      } else if (ev.flow == banix::platform::SupervisorDataFlow::Capture) {
        captureConsoleCount.fetch_add(1);
      }
    }
  }));

  // Burst of duplicate Render/Console notifications should coalesce to 1 callback
  sup.notifyEventForTest({banix::platform::SupervisorEventKind::DefaultDeviceChanged, L"{buds}",
                          banix::platform::SupervisorDataFlow::Render,
                          banix::platform::SupervisorRole::Console});
  sup.notifyEventForTest({banix::platform::SupervisorEventKind::DefaultDeviceChanged, L"{buds}",
                          banix::platform::SupervisorDataFlow::Render,
                          banix::platform::SupervisorRole::Console});
  sup.notifyEventForTest({banix::platform::SupervisorEventKind::DefaultDeviceChanged, L"{mic}",
                          banix::platform::SupervisorDataFlow::Capture,
                          banix::platform::SupervisorRole::Console});

  for (int i = 0; i < 40 && (renderConsoleCount.load() == 0 || captureConsoleCount.load() == 0);
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  EXPECT_EQ(renderConsoleCount.load(), 1);
  EXPECT_EQ(captureConsoleCount.load(), 1);
  sup.stop();
}

}  // namespace
