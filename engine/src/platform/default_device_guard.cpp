#include "banix/platform/default_device_guard.hpp"

#include <mmreg.h>
#include <mmdeviceapi.h>
#include <nlohmann/json.hpp>
#include <wrl/client.h>

#include <fstream>
#include <guiddef.h>

namespace banix::platform {
namespace {

using Microsoft::WRL::ComPtr;

// Undocumented IPolicyConfig (Vista+ through Win11) used by audio switchers for default endpoint.
constexpr CLSID kClsidPolicyConfigClient = {
    0x870AF99C, 0x171D, 0x4F9E, {0xAF, 0x0D, 0xE6, 0x3D, 0xF4, 0x0C, 0x2B, 0xC9}};
constexpr IID kIidIPolicyConfig = {
    0xF8679F50, 0x850A, 0x41CF, {0x9C, 0x72, 0x43, 0x0F, 0x29, 0x02, 0x90, 0xC8}};

interface IPolicyConfig : public IUnknown {
public:
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR wszDeviceId, ERole eRole) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

ERole toERole(AudioRole r) noexcept {
  switch (r) {
    case AudioRole::Console: return eConsole;
    case AudioRole::Multimedia: return eMultimedia;
    case AudioRole::Communications: return eCommunications;
  }
  return eConsole;
}

std::string wideToUtf8(const std::wstring& s) {
  if (s.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0,
                                    nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<std::size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n, nullptr,
                      nullptr);
  return out;
}

std::wstring utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
  return out;
}

}  // namespace

bool Win32DefaultDeviceBackend::getDefaultRenderEndpoint(AudioRole role, std::wstring& outDeviceId) {
  outDeviceId.clear();
  const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IMMDeviceEnumerator> enumerator;
  HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.GetAddressOf()));
  if (SUCCEEDED(hr) && enumerator) {
    ComPtr<IMMDevice> dev;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, toERole(role), &dev);
    if (SUCCEEDED(hr) && dev) {
      LPWSTR raw = nullptr;
      if (SUCCEEDED(dev->GetId(&raw)) && raw) {
        outDeviceId = raw;
        CoTaskMemFree(raw);
      }
    }
  }
  enumerator.Reset();
  if (SUCCEEDED(hrCom)) {
    CoUninitialize();
  }
  return !outDeviceId.empty();
}

bool Win32DefaultDeviceBackend::setDefaultRenderEndpoint(const std::wstring& deviceId,
                                                         AudioRole role) {
  if (deviceId.empty()) return false;
  const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IPolicyConfig> cfg;
  HRESULT hr = CoCreateInstance(kClsidPolicyConfigClient, nullptr, CLSCTX_ALL, kIidIPolicyConfig,
                                reinterpret_cast<void**>(cfg.GetAddressOf()));
  bool ok = false;
  if (SUCCEEDED(hr) && cfg) {
    ok = SUCCEEDED(cfg->SetDefaultEndpoint(deviceId.c_str(), toERole(role)));
  }
  cfg.Reset();
  if (SUCCEEDED(hrCom)) {
    CoUninitialize();
  }
  return ok;
}

bool Win32DefaultDeviceBackend::getDefaultCaptureEndpoint(AudioRole role,
                                                          std::wstring& outDeviceId) {
  outDeviceId.clear();
  const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IMMDeviceEnumerator> enumerator;
  HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.GetAddressOf()));
  if (SUCCEEDED(hr) && enumerator) {
    ComPtr<IMMDevice> dev;
    hr = enumerator->GetDefaultAudioEndpoint(eCapture, toERole(role), &dev);
    if (SUCCEEDED(hr) && dev) {
      LPWSTR raw = nullptr;
      if (SUCCEEDED(dev->GetId(&raw)) && raw) {
        outDeviceId = raw;
        CoTaskMemFree(raw);
      }
    }
  }
  enumerator.Reset();
  if (SUCCEEDED(hrCom)) {
    CoUninitialize();
  }
  return !outDeviceId.empty();
}

bool Win32DefaultDeviceBackend::setDefaultCaptureEndpoint(const std::wstring& deviceId,
                                                          AudioRole role) {
  return setDefaultRenderEndpoint(deviceId, role);
}

DefaultDeviceGuard::DefaultDeviceGuard(IDefaultDeviceBackend& backend,
                                       std::filesystem::path backupJsonPath)
    : backend_(backend), backupPath_(std::move(backupJsonPath)) {}

DefaultDeviceGuard::~DefaultDeviceGuard() {
  if (armed_) {
    restore();
  }
}

bool DefaultDeviceGuard::arm(const std::wstring& banixRenderDeviceId) {
  if (banixRenderDeviceId.empty()) {
    return false;
  }
  if (armed_) {
    return true;
  }

  std::wstring curConsole;
  std::wstring curComm;
  if (!backend_.getDefaultRenderEndpoint(AudioRole::Console, curConsole)) {
    return false;
  }
  backend_.getDefaultRenderEndpoint(AudioRole::Communications, curComm);
  if (curComm.empty()) {
    curComm = curConsole;
  }

  prevConsole_ = curConsole;
  prevComm_ = curComm;
  banixId_ = banixRenderDeviceId;

  if (!writeBackupFile()) {
    return false;
  }

  if (curConsole != banixRenderDeviceId) {
    if (!backend_.setDefaultRenderEndpoint(banixRenderDeviceId, AudioRole::Console)) {
      removeBackupFile();
      return false;
    }
    backend_.setDefaultRenderEndpoint(banixRenderDeviceId, AudioRole::Multimedia);
    backend_.setDefaultRenderEndpoint(banixRenderDeviceId, AudioRole::Communications);
  }

  armed_ = true;
  return true;
}

bool DefaultDeviceGuard::restore() {
  if (!armed_) {
    return recoverFromCrashBackup(backend_, backupPath_);
  }

  bool ok = true;
  std::wstring curConsole;
  backend_.getDefaultRenderEndpoint(AudioRole::Console, curConsole);
  if (!prevConsole_.empty() && prevConsole_ != banixId_ &&
      (curConsole.empty() || curConsole == banixId_)) {
    ok &= backend_.setDefaultRenderEndpoint(prevConsole_, AudioRole::Console);
    backend_.setDefaultRenderEndpoint(prevConsole_, AudioRole::Multimedia);
  }

  std::wstring curComm;
  backend_.getDefaultRenderEndpoint(AudioRole::Communications, curComm);
  if (!prevComm_.empty() && prevComm_ != banixId_ && (curComm.empty() || curComm == banixId_)) {
    ok &= backend_.setDefaultRenderEndpoint(prevComm_, AudioRole::Communications);
  }

  armed_ = false;
  removeBackupFile();
  return ok;
}

bool DefaultDeviceGuard::writeBackupFile() const {
  std::error_code ec;
  if (backupPath_.has_parent_path()) {
    std::filesystem::create_directories(backupPath_.parent_path(), ec);
  }
  nlohmann::json j{
      {"version", 1},
      {"banix_id", wideToUtf8(banixId_)},
      {"prev_console", wideToUtf8(prevConsole_)},
      {"prev_comm", wideToUtf8(prevComm_)},
  };
  std::ofstream ofs(backupPath_, std::ios::trunc);
  if (!ofs) return false;
  ofs << j.dump(2);
  return ofs.good();
}

void DefaultDeviceGuard::removeBackupFile() const {
  std::error_code ec;
  std::filesystem::remove(backupPath_, ec);
}

bool DefaultDeviceGuard::snapshotDefaultsIfMissing(IDefaultDeviceBackend& backend,
                                                   const std::filesystem::path& backupJsonPath) {
  std::error_code ec;
  if (std::filesystem::exists(backupJsonPath, ec) && std::filesystem::file_size(backupJsonPath, ec) > 0) {
    return true;
  }
  std::wstring rCons, rComm, cCons, cComm;
  if (!backend.getDefaultRenderEndpoint(AudioRole::Console, rCons)) {
    return false;
  }
  backend.getDefaultRenderEndpoint(AudioRole::Communications, rComm);
  if (rComm.empty()) rComm = rCons;
  backend.getDefaultCaptureEndpoint(AudioRole::Console, cCons);
  backend.getDefaultCaptureEndpoint(AudioRole::Communications, cComm);
  if (cComm.empty()) cComm = cCons;

  if (backupJsonPath.has_parent_path()) {
    std::filesystem::create_directories(backupJsonPath.parent_path(), ec);
  }
  nlohmann::json j{
      {"version", 2},
      {"banix_id", ""},
      {"prev_console", wideToUtf8(rCons)},
      {"prev_comm", wideToUtf8(rComm)},
      {"prev_capture_console", wideToUtf8(cCons)},
      {"prev_capture_comm", wideToUtf8(cComm)},
  };
  std::ofstream ofs(backupJsonPath, std::ios::trunc);
  if (!ofs) return false;
  ofs << j.dump(2);
  return ofs.good();
}

bool DefaultDeviceGuard::restoreFromBackup(IDefaultDeviceBackend& backend,
                                           const std::filesystem::path& backupJsonPath,
                                           bool removeFile) {
  std::error_code ec;
  if (!std::filesystem::exists(backupJsonPath, ec)) {
    return false;
  }
  nlohmann::json j;
  {
    std::ifstream ifs(backupJsonPath);
    if (!ifs) return false;
    j = nlohmann::json::parse(ifs, nullptr, false);
  }
  if (j.is_discarded() || !j.is_object()) {
    std::filesystem::remove(backupJsonPath, ec);
    return false;
  }

  auto strField = [&](const char* key) -> std::string {
    const auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : std::string{};
  };
  const int ver = j.contains("version") && j["version"].is_number_integer() ? j["version"].get<int>() : 1;
  const std::wstring banixId = utf8ToWide(strField("banix_id"));
  const std::wstring prevConsole = utf8ToWide(strField("prev_console"));
  const std::wstring prevComm = utf8ToWide(strField("prev_comm"));
  const std::wstring prevCapConsole = utf8ToWide(strField("prev_capture_console"));
  const std::wstring prevCapComm = utf8ToWide(strField("prev_capture_comm"));

  bool restored = false;
  std::wstring curConsole;
  if (backend.getDefaultRenderEndpoint(AudioRole::Console, curConsole) && !prevConsole.empty() &&
      prevConsole != banixId && (ver >= 2 || curConsole == banixId)) {
    if (curConsole != prevConsole || ver >= 2) {
      restored |= backend.setDefaultRenderEndpoint(prevConsole, AudioRole::Console);
      backend.setDefaultRenderEndpoint(prevConsole, AudioRole::Multimedia);
    }
  }
  std::wstring curComm;
  if (backend.getDefaultRenderEndpoint(AudioRole::Communications, curComm) && !prevComm.empty() &&
      prevComm != banixId && (ver >= 2 || curComm == banixId)) {
    if (curComm != prevComm || ver >= 2) {
      restored |= backend.setDefaultRenderEndpoint(prevComm, AudioRole::Communications);
    }
  }
  std::wstring curCapConsole;
  if (!prevCapConsole.empty() && backend.getDefaultCaptureEndpoint(AudioRole::Console, curCapConsole)) {
    restored |= backend.setDefaultCaptureEndpoint(prevCapConsole, AudioRole::Console);
    backend.setDefaultCaptureEndpoint(prevCapConsole, AudioRole::Multimedia);
  }
  std::wstring curCapComm;
  if (!prevCapComm.empty() && backend.getDefaultCaptureEndpoint(AudioRole::Communications, curCapComm)) {
    restored |= backend.setDefaultCaptureEndpoint(prevCapComm, AudioRole::Communications);
  }

  if (removeFile) {
    std::filesystem::remove(backupJsonPath, ec);
  }
  return restored;
}

bool DefaultDeviceGuard::recoverFromCrashBackup(IDefaultDeviceBackend& backend,
                                                  const std::filesystem::path& backupJsonPath) {
  return restoreFromBackup(backend, backupJsonPath, true);
}

bool DefaultDeviceGuard::recoverArmedBackupOnly(IDefaultDeviceBackend& backend,
                                                  const std::filesystem::path& backupJsonPath) {
  std::error_code ec;
  if (!std::filesystem::exists(backupJsonPath, ec)) {
    return false;
  }
  nlohmann::json j;
  {
    std::ifstream ifs(backupJsonPath);
    if (!ifs) return false;
    j = nlohmann::json::parse(ifs, nullptr, false);
  }
  if (j.is_discarded() || !j.is_object()) {
    std::filesystem::remove(backupJsonPath, ec);
    return false;
  }
  const auto it = j.find("banix_id");
  const std::string banixId = (it != j.end() && it->is_string()) ? it->get<std::string>() : "";
  if (banixId.empty()) {
    // Unarmed snapshot (e.g., from No-Driver Edition): remove stale file without clobbering
    // the user's live Windows default playback/recording endpoints.
    std::filesystem::remove(backupJsonPath, ec);
    return false;
  }
  return restoreFromBackup(backend, backupJsonPath, true);
}

}  // namespace banix::platform
