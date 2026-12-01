#include "banix/platform/default_device_guard.hpp"
#include "banix/platform/supervisor.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <thread>

namespace {

class MockDefaultDeviceBackend final : public banix::platform::IDefaultDeviceBackend {
public:
  std::wstring consoleId = L"{real-speakers}";
  std::wstring commId = L"{real-headset}";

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

}  // namespace
