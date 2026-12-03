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
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <wrl/client.h>

#include <cstdio>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {

// PKEY for "Allow applications to take exclusive control of this device" (FX/Exclusive property page)
constexpr PROPERTYKEY kPkeyAllowExclusive = {
    {0xB3F8FA53, 0x0004, 0x438E, {0x90, 0x03, 0x51, 0xA4, 0x6E, 0x13, 0x9B, 0xFC}},
    3};

void probeEndpointClient(IMMDeviceEnumerator* enumerator, const banix::wasapi::EndpointInfo& ep) {
  ComPtr<IMMDevice> dev;
  HRESULT hr = enumerator->GetDevice(ep.id.c_str(), &dev);
  if (FAILED(hr) || !dev) {
    std::printf("  GetDevice failed: 0x%08lX\n", static_cast<unsigned long>(hr));
    return;
  }

  ComPtr<IPropertyStore> props;
  if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
    PROPVARIANT vFmt;
    PropVariantInit(&vFmt);
    if (SUCCEEDED(props->GetValue(PKEY_AudioEngine_DeviceFormat, &vFmt)) &&
        vFmt.vt == VT_BLOB && vFmt.blob.cbSize >= sizeof(WAVEFORMATEX)) {
      const auto* wf = reinterpret_cast<const WAVEFORMATEX*>(vFmt.blob.pBlobData);
      WORD validBits = wf->wBitsPerSample;
      if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && vFmt.blob.cbSize >= sizeof(WAVEFORMATEXTENSIBLE)) {
        validBits = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf)->Samples.wValidBitsPerSample;
      }
      std::printf("  DeviceFormat: %u Hz, %u ch, %u-bit (container %u), tag=0x%04X\n",
                  wf->nSamplesPerSec, wf->nChannels, validBits, wf->wBitsPerSample, wf->wFormatTag);
    } else {
      std::printf("  DeviceFormat: unavailable (vt=%u)\n", vFmt.vt);
    }
    PropVariantClear(&vFmt);

    PROPVARIANT vExcl;
    PropVariantInit(&vExcl);
    const HRESULT hrExcl = props->GetValue(kPkeyAllowExclusive, &vExcl);
    std::printf("  AllowExclusive({B3F8FA53...,3}): hr=0x%08lX vt=%u val=%u\n",
                static_cast<unsigned long>(hrExcl), vExcl.vt, vExcl.vt == VT_UI4 ? vExcl.ulVal : 999u);
    PropVariantClear(&vExcl);
  }

  // Probe IAudioClient3 low-latency period + initialization
  ComPtr<IAudioClient3> client3;
  hr = dev->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr,
                     reinterpret_cast<void**>(client3.GetAddressOf()));
  if (FAILED(hr) || !client3) {
    std::printf("  IAudioClient3 Activate failed: 0x%08lX\n", static_cast<unsigned long>(hr));
    return;
  }

  WAVEFORMATEX* mixFmt = nullptr;
  hr = client3->GetMixFormat(&mixFmt);
  if (FAILED(hr) || !mixFmt) {
    std::printf("  GetMixFormat failed: 0x%08lX\n", static_cast<unsigned long>(hr));
    return;
  }

  UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
  HRESULT hrPeriod = client3->GetSharedModeEnginePeriod(mixFmt, &defP, &fundP, &minP, &maxP);
  std::printf("  GetSharedModeEnginePeriod: hr=0x%08lX def=%u fund=%u min=%u max=%u\n",
              static_cast<unsigned long>(hrPeriod), defP, fundP, minP, maxP);

  REFERENCE_TIME defRt = 0, minRt = 0;
  HRESULT hrDevP = client3->GetDevicePeriod(&defRt, &minRt);
  std::printf("  GetDevicePeriod: hr=0x%08lX def=%.2fms min=%.2fms\n",
              static_cast<unsigned long>(hrDevP), defRt / 10000.0, minRt / 10000.0);

  // Test InitializeSharedAudioStream (minP) without starting the stream
  const bool isRender = (ep.flow == banix::wasapi::EndpointFlow::Render);
  const DWORD flags =
      AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (isRender ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);

  if (SUCCEEDED(hrPeriod)) {
    HRESULT hrInit3 = client3->InitializeSharedAudioStream(flags, minP, mixFmt, nullptr);
    std::printf("  IAudioClient3::InitializeSharedAudioStream(flags=0x%lX, minP=%u): hr=0x%08lX\n",
                static_cast<unsigned long>(flags), minP, static_cast<unsigned long>(hrInit3));
  }

  // Test fresh IAudioClient::Initialize fallback
  ComPtr<IAudioClient> client1;
  if (SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(client1.GetAddressOf())))) {
    const HRESULT hrInit1 =
        client1->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, defRt, 0, mixFmt, nullptr);
    UINT32 bufFrames = 0;
    if (SUCCEEDED(hrInit1)) {
      client1->GetBufferSize(&bufFrames);
    }
    std::printf("  IAudioClient::Initialize(flags=0x%lX): hr=0x%08lX bufFrames=%u\n",
                static_cast<unsigned long>(flags), static_cast<unsigned long>(hrInit1), bufFrames);
  }

  CoTaskMemFree(mixFmt);
}

}  // namespace

int main() {
  const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(hrCom) && hrCom != RPC_E_CHANGED_MODE) {
    std::printf("CoInitializeEx failed: 0x%08lX\n", static_cast<unsigned long>(hrCom));
    return 1;
  }

  const auto endpoints = banix::wasapi::enumerateActiveEndpoints();
  std::printf("Active WASAPI endpoints found: %zu\n", endpoints.size());
  std::fflush(stdout);

  ComPtr<IMMDeviceEnumerator> enumerator;
  const HRESULT hrEnum = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                          __uuidof(IMMDeviceEnumerator),
                                          reinterpret_cast<void**>(enumerator.GetAddressOf()));
  if (FAILED(hrEnum) || !enumerator) {
    std::printf("CoCreateInstance(MMDeviceEnumerator) failed: 0x%08lX\n",
                static_cast<unsigned long>(hrEnum));
    CoUninitialize();
    return 1;
  }

  for (std::size_t i = 0; i < endpoints.size(); ++i) {
    const auto& ep = endpoints[i];
    std::printf("\n[%zu] %s %ls\n", i,
                ep.flow == banix::wasapi::EndpointFlow::Render ? "[RENDER ]" : "[CAPTURE]",
                ep.friendlyName.c_str());
    std::printf("  ID: %ls\n", ep.id.c_str());
    std::printf("  Default: console=%s comm=%s\n", ep.isDefaultConsole ? "yes" : "no",
                ep.isDefaultCommunications ? "yes" : "no");
    std::printf("  MixFormat: %u Hz, %u ch, %u-bit, float=%s, pcm=%s\n", ep.mixFormat.sampleRate,
                ep.mixFormat.channels, ep.mixFormat.bitsPerSample,
                ep.mixFormat.isFloat ? "yes" : "no", ep.mixFormat.isPcm ? "yes" : "no");
    std::fflush(stdout);
    probeEndpointClient(enumerator.Get(), ep);
    std::fflush(stdout);
  }

  CoUninitialize();
  return 0;
}
