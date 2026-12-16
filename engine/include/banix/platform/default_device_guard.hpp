#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <filesystem>
#include <string>

namespace banix::platform {

enum class AudioRole {
  Console = 0,
  Multimedia = 1,
  Communications = 2,
};

class IDefaultDeviceBackend {
public:
  virtual ~IDefaultDeviceBackend() = default;
  virtual bool getDefaultRenderEndpoint(AudioRole role, std::wstring& outDeviceId) = 0;
  virtual bool setDefaultRenderEndpoint(const std::wstring& deviceId, AudioRole role) = 0;
  virtual bool getDefaultCaptureEndpoint(AudioRole role, std::wstring& outDeviceId) = 0;
  virtual bool setDefaultCaptureEndpoint(const std::wstring& deviceId, AudioRole role) = 0;
};

// Production Win32 backend using IMMDeviceEnumerator + IPolicyConfig.
class Win32DefaultDeviceBackend final : public IDefaultDeviceBackend {
public:
  bool getDefaultRenderEndpoint(AudioRole role, std::wstring& outDeviceId) override;
  bool setDefaultRenderEndpoint(const std::wstring& deviceId, AudioRole role) override;
  bool getDefaultCaptureEndpoint(AudioRole role, std::wstring& outDeviceId) override;
  bool setDefaultCaptureEndpoint(const std::wstring& deviceId, AudioRole role) override;
};

// Pitfall P2 fail-safe: records previous Windows default render endpoint(s) to memory & disk
// before switching default to Banix, and restores them on disarm, destructor, or crash recovery.
class DefaultDeviceGuard {
public:
  DefaultDeviceGuard(IDefaultDeviceBackend& backend, std::filesystem::path backupJsonPath);
  ~DefaultDeviceGuard();

  DefaultDeviceGuard(const DefaultDeviceGuard&) = delete;
  DefaultDeviceGuard& operator=(const DefaultDeviceGuard&) = delete;

  bool arm(const std::wstring& banixRenderDeviceId);
  bool restore();
  bool isArmed() const noexcept { return armed_; }

  const std::wstring& previousConsoleId() const noexcept { return prevConsole_; }
  const std::wstring& previousCommId() const noexcept { return prevComm_; }

  // Called at startup or by uninstaller/tray supervisor to recover if a previous banixd crashed.
  static bool recoverFromCrashBackup(IDefaultDeviceBackend& backend,
                                     const std::filesystem::path& backupJsonPath);
  // Safe startup/watchdog recovery: ONLY restores Windows defaults if Banix actually armed a
  // virtual default device (non-empty banix_id). Cleans up stale unarmed snapshot files without
  // overwriting the user's current Windows playback/recording defaults.
  static bool recoverArmedBackupOnly(IDefaultDeviceBackend& backend,
                                     const std::filesystem::path& backupJsonPath);
  static bool snapshotDefaultsIfMissing(IDefaultDeviceBackend& backend,
                                        const std::filesystem::path& backupJsonPath);
  static bool restoreFromBackup(IDefaultDeviceBackend& backend,
                                const std::filesystem::path& backupJsonPath, bool removeFile);

private:
  bool writeBackupFile() const;
  void removeBackupFile() const;

  IDefaultDeviceBackend& backend_;
  std::filesystem::path backupPath_;
  bool armed_{false};
  std::wstring banixId_;
  std::wstring prevConsole_;
  std::wstring prevComm_;
};

}  // namespace banix::platform
