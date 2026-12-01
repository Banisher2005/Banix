#include "banix/platform/policy_config.hpp"
#include "banix/wasapi/process_loopback.hpp"

#include <inspectable.h>
#include <mmdeviceapi.h>
#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>

#include <guiddef.h>

namespace banix::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr GUID kIidPolicyV1 = {0x2A59116D, 0x6C4F, 0x45E0, {0xA7, 0x4F, 0x70, 0x7E, 0x3F, 0xEF, 0x92, 0x58}};
constexpr GUID kIidPolicyV2 = {0xAB3D4648, 0xE242, 0x459F, {0xB0, 0x2F, 0x54, 0x1C, 0x70, 0x30, 0x63, 0x24}};

struct IAudioPolicyConfigFactoryV1 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Unused01() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused02() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused03() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused04() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused05() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused06() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused07() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused08() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused09() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused10() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused11() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused12() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused13() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused14() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused15() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused16() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused17() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused18() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused19() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING deviceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING* deviceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClearAllPersistedApplicationDefaultEndpoints() = 0;
};

struct IAudioPolicyConfigFactoryV2 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Unused01() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused02() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused03() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused04() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused05() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused06() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused07() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused08() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused09() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused10() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused11() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused12() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused13() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused14() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused15() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused16() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused17() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused18() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unused19() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING deviceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING* deviceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClearAllPersistedApplicationDefaultEndpoints() = 0;
};

}  // namespace

struct PolicyConfig::Impl {
  HRESULT roHr{E_FAIL};
  ComPtr<IAudioPolicyConfigFactoryV2> v2;
  ComPtr<IAudioPolicyConfigFactoryV1> v1;

  ~Impl() {
    v2.Reset();
    v1.Reset();
    if (SUCCEEDED(roHr)) {
      RoUninitialize();
    }
  }
};

PolicyConfig::PolicyConfig() : impl_(new Impl()) {
  const auto os = wasapi::queryOsBuildInfo();
  status_.osBuild = os.build;

  // Win10 1803 (17134) introduced per-app persisted default audio endpoints.
  if (os.major < 10 || (os.major == 10 && os.build < 17134)) {
    status_.available = false;
    status_.variant = "unavailable";
    status_.reason = "Per-app routing requires Windows 10 1803 (build 17134)+";
    return;
  }

  impl_->roHr = RoInitialize(RO_INIT_MULTITHREADED);
  if (FAILED(impl_->roHr) && impl_->roHr != RPC_E_CHANGED_MODE) {
    status_.available = false;
    status_.variant = "unavailable";
    status_.reason = "RoInitialize failed";
    return;
  }

  constexpr wchar_t kClassName[] = L"Windows.Media.Internal.AudioPolicyConfig";
  HSTRING hClass = nullptr;
  HSTRING_HEADER hHeader{};
  HRESULT hr = WindowsCreateStringReference(
      kClassName, static_cast<UINT32>(sizeof(kClassName) / sizeof(wchar_t) - 1), &hHeader,
      &hClass);
  if (FAILED(hr)) {
    status_.variant = "unavailable";
    status_.reason = "WindowsCreateStringReference failed";
    return;
  }

  if (SUCCEEDED(RoGetActivationFactory(
          hClass, kIidPolicyV2, reinterpret_cast<void**>(impl_->v2.GetAddressOf()))) &&
      impl_->v2) {
    status_.available = true;
    status_.variant = "v2";
    status_.reason = "OK";
    return;
  }

  if (SUCCEEDED(RoGetActivationFactory(
          hClass, kIidPolicyV1, reinterpret_cast<void**>(impl_->v1.GetAddressOf()))) &&
      impl_->v1) {
    status_.available = true;
    status_.variant = "v1";
    status_.reason = "OK";
    return;
  }

  status_.available = false;
  status_.variant = "unavailable";
  status_.reason = "feature unavailable: AudioPolicyConfig factory IID unsupported on this OS build";
}

PolicyConfig::~PolicyConfig() {
  delete impl_;
  impl_ = nullptr;
}

HRESULT PolicyConfig::getPersistedRenderEndpoint(DWORD pid, std::wstring& outDeviceId) const {
  outDeviceId.clear();
  if (!status_.available || !impl_) {
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
  }
  HSTRING hDev = nullptr;
  HRESULT hr = E_NOTIMPL;
  if (impl_->v2) {
    hr = impl_->v2->GetPersistedDefaultAudioEndpoint(pid, eRender, eMultimedia, &hDev);
  } else if (impl_->v1) {
    hr = impl_->v1->GetPersistedDefaultAudioEndpoint(pid, eRender, eMultimedia, &hDev);
  }
  if (SUCCEEDED(hr) && hDev) {
    outDeviceId = WindowsGetStringRawBuffer(hDev, nullptr);
    WindowsDeleteString(hDev);
  }
  return hr;
}

HRESULT PolicyConfig::setPersistedRenderEndpoint(DWORD pid, const std::wstring& deviceId) const {
  if (!status_.available || !impl_) {
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
  }
  HSTRING hDev = nullptr;
  if (!deviceId.empty()) {
    const HRESULT hrStr =
        WindowsCreateString(deviceId.c_str(), static_cast<UINT32>(deviceId.size()), &hDev);
    if (FAILED(hrStr)) {
      return hrStr;
    }
  }

  HRESULT hr = E_NOTIMPL;
  if (impl_->v2) {
    hr = impl_->v2->SetPersistedDefaultAudioEndpoint(pid, eRender, eMultimedia, hDev);
    if (SUCCEEDED(hr)) {
      impl_->v2->SetPersistedDefaultAudioEndpoint(pid, eRender, eConsole, hDev);
    }
  } else if (impl_->v1) {
    hr = impl_->v1->SetPersistedDefaultAudioEndpoint(pid, eRender, eMultimedia, hDev);
    if (SUCCEEDED(hr)) {
      impl_->v1->SetPersistedDefaultAudioEndpoint(pid, eRender, eConsole, hDev);
    }
  }
  if (hDev) {
    WindowsDeleteString(hDev);
  }
  return hr;
}

HRESULT PolicyConfig::clearAllPersistedEndpoints() const {
  if (!status_.available || !impl_) {
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
  }
  if (impl_->v2) {
    return impl_->v2->ClearAllPersistedApplicationDefaultEndpoints();
  }
  if (impl_->v1) {
    return impl_->v1->ClearAllPersistedApplicationDefaultEndpoints();
  }
  return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

}  // namespace banix::platform
