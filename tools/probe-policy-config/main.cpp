#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <inspectable.h>
#include <mmdeviceapi.h>
#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>

#include <cstdio>
#include <guiddef.h>

using Microsoft::WRL::ComPtr;

namespace {

void printGuid(const char* label, const GUID& g) {
  std::printf("  %s: {%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\n", label, g.Data1,
              g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4],
              g.Data4[5], g.Data4[6], g.Data4[7]);
  std::fflush(stdout);
}

constexpr GUID kIidPolicyV1 = {0x2A59116D, 0x6C4F, 0x45E0, {0xA7, 0x4F, 0x70, 0x7E, 0x3F, 0xEF, 0x92, 0x58}};
constexpr GUID kIidPolicyV2 = {0xAB3D4648, 0xE242, 0x459F, {0xB0, 0x2F, 0x54, 0x1C, 0x70, 0x30, 0x63, 0x24}};

// Undocumented WinRT IAudioPolicyConfigFactory (V2, Win10 21H2+ / Win11) vtable layout
struct IAudioPolicyConfigFactoryV2 : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Unused01() = 0;  // slot 6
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
  virtual HRESULT STDMETHODCALLTYPE Unused19() = 0;  // slot 24
  virtual HRESULT STDMETHODCALLTYPE SetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING deviceId) = 0;  // slot 25
  virtual HRESULT STDMETHODCALLTYPE GetPersistedDefaultAudioEndpoint(
      DWORD processId, EDataFlow flow, ERole role, HSTRING* deviceId) = 0;  // slot 26
  virtual HRESULT STDMETHODCALLTYPE ClearAllPersistedApplicationDefaultEndpoints() = 0;  // slot 27
};

}  // namespace

int main() {
  const HRESULT hrRo = RoInitialize(RO_INIT_MULTITHREADED);
  std::printf("RoInitialize: 0x%08lX\n", static_cast<unsigned long>(hrRo));
  std::fflush(stdout);
  if (FAILED(hrRo) && hrRo != RPC_E_CHANGED_MODE) {
    return 1;
  }

  {
    constexpr wchar_t kClassName[] = L"Windows.Media.Internal.AudioPolicyConfig";
    HSTRING hClass = nullptr;
    HSTRING_HEADER hHeader{};
    HRESULT hr = WindowsCreateStringReference(
        kClassName, static_cast<UINT32>(sizeof(kClassName) / sizeof(wchar_t) - 1), &hHeader,
        &hClass);
    if (SUCCEEDED(hr)) {
      ComPtr<IInspectable> insp;
      hr = RoGetActivationFactory(hClass, __uuidof(IInspectable),
                                  reinterpret_cast<void**>(insp.GetAddressOf()));
      std::printf("IInspectable: hr=0x%08lX\n", static_cast<unsigned long>(hr));
      if (SUCCEEDED(hr) && insp) {
        ULONG iidCount = 0;
        IID* iids = nullptr;
        if (SUCCEEDED(insp->GetIids(&iidCount, &iids)) && iids) {
          std::printf("Implemented IIDs (%lu):\n", iidCount);
          for (ULONG i = 0; i < iidCount; ++i) {
            printGuid("IID", iids[i]);
          }
          CoTaskMemFree(iids);
        }
      }

      ComPtr<IAudioPolicyConfigFactoryV2> cfgV2;
      hr = RoGetActivationFactory(hClass, kIidPolicyV2,
                                  reinterpret_cast<void**>(cfgV2.GetAddressOf()));
      std::printf("V2 {AB3D4648-...}: hr=0x%08lX\n", static_cast<unsigned long>(hr));
      std::fflush(stdout);
      if (SUCCEEDED(hr) && cfgV2) {
        HSTRING devId = nullptr;
        const HRESULT hrGet = cfgV2->GetPersistedDefaultAudioEndpoint(
            GetCurrentProcessId(), eRender, eConsole, &devId);
        std::printf("GetPersistedDefaultAudioEndpoint(self, eRender, eConsole): hr=0x%08lX val=%ls\n",
                    static_cast<unsigned long>(hrGet),
                    devId ? WindowsGetStringRawBuffer(devId, nullptr) : L"<empty>");
        if (devId) {
          WindowsDeleteString(devId);
        }
      }

      ComPtr<IUnknown> cfgV1;
      hr = RoGetActivationFactory(hClass, kIidPolicyV1,
                                  reinterpret_cast<void**>(cfgV1.GetAddressOf()));
      std::printf("V1 {2A59116D-...}: hr=0x%08lX\n", static_cast<unsigned long>(hr));
      std::fflush(stdout);
    }
  }

  RoUninitialize();
  std::printf("Clean exit.\n");
  return 0;
}
