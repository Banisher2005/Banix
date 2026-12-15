#include "banix/wasapi/device_enum.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <initguid.h>
#include <propsys.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace banix::wasapi {
namespace {

using Microsoft::WRL::ComPtr;

struct ComApartment {
  HRESULT hr{E_FAIL};
  ComApartment() noexcept : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ComApartment() noexcept {
    if (SUCCEEDED(hr)) {
      CoUninitialize();
    }
  }
  ComApartment(const ComApartment&) = delete;
  ComApartment& operator=(const ComApartment&) = delete;
};

struct CoTaskMemWaveFormatGuard {
  WAVEFORMATEX* ptr{nullptr};
  ~CoTaskMemWaveFormatGuard() noexcept {
    if (ptr) {
      CoTaskMemFree(ptr);
    }
  }
};

std::wstring getDefaultDeviceId(IMMDeviceEnumerator* enumerator, EDataFlow flow, ERole role) {
  ComPtr<IMMDevice> dev;
  if (FAILED(enumerator->GetDefaultAudioEndpoint(flow, role, &dev)) || !dev) {
    return {};
  }
  LPWSTR rawId = nullptr;
  if (FAILED(dev->GetId(&rawId)) || !rawId) {
    return {};
  }
  std::wstring id(rawId);
  CoTaskMemFree(rawId);
  return id;
}

MixFormatInfo parseMixFormat(const WAVEFORMATEX* fmt) {
  MixFormatInfo info{};
  if (!fmt) {
    return info;
  }
  info.sampleRate = fmt->nSamplesPerSec;
  info.channels = fmt->nChannels;
  info.bitsPerSample = fmt->wBitsPerSample;
  info.formatTag = fmt->wFormatTag;

  if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
    info.isFloat = true;
  } else if (fmt->wFormatTag == WAVE_FORMAT_PCM) {
    info.isPcm = true;
  } else if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
             fmt->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
    if (IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
      info.isFloat = true;
    } else if (IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
      info.isPcm = true;
    }
  }
  return info;
}

std::wstring toLower(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
  return s;
}

void appendFlowEndpoints(IMMDeviceEnumerator* enumerator, EDataFlow dataFlow, EndpointFlow flow,
                         std::vector<EndpointInfo>& out) {
  const std::wstring defConsole = getDefaultDeviceId(enumerator, dataFlow, eConsole);
  const std::wstring defComm = getDefaultDeviceId(enumerator, dataFlow, eCommunications);

  ComPtr<IMMDeviceCollection> coll;
  if (FAILED(enumerator->EnumAudioEndpoints(dataFlow, DEVICE_STATE_ACTIVE, &coll)) || !coll) {
    return;
  }

  UINT count = 0;
  if (FAILED(coll->GetCount(&count))) {
    return;
  }

  for (UINT i = 0; i < count; ++i) {
    ComPtr<IMMDevice> dev;
    if (FAILED(coll->Item(i, &dev)) || !dev) {
      continue;
    }

    EndpointInfo ep{};
    ep.flow = flow;

    LPWSTR rawId = nullptr;
    if (SUCCEEDED(dev->GetId(&rawId)) && rawId) {
      ep.id = rawId;
      CoTaskMemFree(rawId);
    }

    ep.isDefaultConsole = !ep.id.empty() && ep.id == defConsole;
    ep.isDefaultCommunications = !ep.id.empty() && ep.id == defComm;

    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
      PROPVARIANT varName;
      PropVariantInit(&varName);
      if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName)) &&
          varName.vt == VT_LPWSTR && varName.pwszVal) {
        ep.friendlyName = varName.pwszVal;
      }
      PropVariantClear(&varName);

      // Read-only PKEY_AudioEndpoint_Disable_SysFx inspection (Pitfall P6: detect APOs without mutating).
      PROPVARIANT varSysFx;
      PropVariantInit(&varSysFx);
      if (SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_Disable_SysFx, &varSysFx)) &&
          varSysFx.vt == VT_UI4) {
        ep.enhancementsKnown = true;
        ep.enhancementsDisabled = (varSysFx.ulVal != ENDPOINT_SYSFX_ENABLED);
      }
      PropVariantClear(&varSysFx);

      PROPVARIANT varForm;
      PropVariantInit(&varForm);
      if (SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_FormFactor, &varForm)) &&
          varForm.vt == VT_UI4) {
        ep.formFactor = varForm.ulVal;
      }
      PropVariantClear(&varForm);

      PROPVARIANT varEnum;
      PropVariantInit(&varEnum);
      if (SUCCEEDED(props->GetValue(PKEY_Device_EnumeratorName, &varEnum)) &&
          varEnum.vt == VT_LPWSTR && varEnum.pwszVal) {
        const std::wstring enumLower = toLower(varEnum.pwszVal);
        if (enumLower.find(L"bth") != std::wstring::npos) {
          ep.isBluetooth = true;
        }
      }
      PropVariantClear(&varEnum);

      // Read user-configured Windows Default Format (e.g. 2 ch, 24-bit, 48000 Hz)
      PROPVARIANT varDevFmt;
      PropVariantInit(&varDevFmt);
      if (SUCCEEDED(props->GetValue(PKEY_AudioEngine_DeviceFormat, &varDevFmt)) &&
          varDevFmt.vt == VT_BLOB && varDevFmt.blob.cbSize >= sizeof(WAVEFORMATEX) &&
          varDevFmt.blob.pBlobData) {
        const auto* wf = reinterpret_cast<const WAVEFORMATEX*>(varDevFmt.blob.pBlobData);
        ep.deviceSampleRate = wf->nSamplesPerSec;
        ep.deviceChannels = wf->nChannels;
        ep.deviceBitsPerSample = wf->wBitsPerSample;
        if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
            varDevFmt.blob.cbSize >= sizeof(WAVEFORMATEXTENSIBLE)) {
          ep.deviceBitsPerSample =
              reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf)->Samples.wValidBitsPerSample;
        }
      }
      PropVariantClear(&varDevFmt);
    }

    if (!ep.isBluetooth) {
      const std::wstring nameLower = toLower(ep.friendlyName);
      for (const wchar_t* kw : {L"buds", L"airpods", L"bluetooth", L"hands-free", L"bth"}) {
        if (nameLower.find(kw) != std::wstring::npos) {
          ep.isBluetooth = true;
          break;
        }
      }
    }

    ComPtr<IAudioClient> client;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(client.GetAddressOf()))) &&
        client) {
      CoTaskMemWaveFormatGuard fmtGuard;
      if (SUCCEEDED(client->GetMixFormat(&fmtGuard.ptr)) && fmtGuard.ptr) {
        ep.mixFormat = parseMixFormat(fmtGuard.ptr);
      }
    }

    out.push_back(std::move(ep));
  }
}

}  // namespace

std::vector<EndpointInfo> enumerateActiveEndpoints(std::optional<EndpointFlow> filter) {
  ComApartment com;
  std::vector<EndpointInfo> out;
  if (FAILED(com.hr) && com.hr != RPC_E_CHANGED_MODE) {
    return out;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
      !enumerator) {
    return out;
  }

  if (!filter.has_value() || *filter == EndpointFlow::Render) {
    appendFlowEndpoints(enumerator.Get(), eRender, EndpointFlow::Render, out);
  }
  if (!filter.has_value() || *filter == EndpointFlow::Capture) {
    appendFlowEndpoints(enumerator.Get(), eCapture, EndpointFlow::Capture, out);
  }
  return out;
}

std::optional<EndpointInfo> findEndpointByIdOrName(const std::wstring& query,
                                                   std::optional<EndpointFlow> filter) {
  if (query.empty()) {
    return std::nullopt;
  }
  const auto endpoints = enumerateActiveEndpoints(filter);
  for (const auto& ep : endpoints) {
    if (ep.id == query) {
      return ep;
    }
  }
  const std::wstring qLower = toLower(query);
  for (const auto& ep : endpoints) {
    if (toLower(ep.friendlyName).find(qLower) != std::wstring::npos) {
      return ep;
    }
  }
  return std::nullopt;
}

bool queryEndpointOsMuted(const std::wstring& endpointId, bool& outMuted, float& outScalar) {
  outMuted = false;
  outScalar = 1.0f;
  if (endpointId.empty()) return false;
  ComApartment com;
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
      !enumerator) {
    return false;
  }
  ComPtr<IMMDevice> dev;
  if (FAILED(enumerator->GetDevice(endpointId.c_str(), &dev)) || !dev) {
    return false;
  }
  ComPtr<IAudioEndpointVolume> vol;
  if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                           reinterpret_cast<void**>(vol.GetAddressOf()))) ||
      !vol) {
    return false;
  }
  BOOL muted = FALSE;
  float scalar = 1.0f;
  const HRESULT hrM = vol->GetMute(&muted);
  const HRESULT hrV = vol->GetMasterVolumeLevelScalar(&scalar);
  if (FAILED(hrM) && FAILED(hrV)) return false;
  outMuted = (muted != FALSE) || (scalar <= 0.001f);
  outScalar = scalar;
  return true;
}

bool setEndpointOsVolume(const std::wstring& deviceId, float scalar, bool applyVolume,
                         bool applyMute, bool muted) {
  if (deviceId.empty() || (!applyVolume && !applyMute)) return false;
  if (applyVolume && !std::isfinite(scalar)) return false;

  ComApartment com;
  if (FAILED(com.hr) && com.hr != RPC_E_CHANGED_MODE) {
    return false;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
      !enumerator) {
    return false;
  }

  ComPtr<IMMDevice> dev;
  if (FAILED(enumerator->GetDevice(deviceId.c_str(), &dev)) || !dev) {
    return false;
  }

  ComPtr<IAudioEndpointVolume> vol;
  if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                           reinterpret_cast<void**>(vol.GetAddressOf()))) ||
      !vol) {
    return false;
  }

  bool ok = true;
  if (applyVolume) {
    const float clamped = std::clamp(scalar, 0.0f, 1.0f);
    if (FAILED(vol->SetMasterVolumeLevelScalar(clamped, nullptr))) {
      ok = false;
    }
  }
  if (applyMute) {
    if (FAILED(vol->SetMute(muted ? TRUE : FALSE, nullptr))) {
      ok = false;
    }
  }
  return ok;
}

}  // namespace banix::wasapi
