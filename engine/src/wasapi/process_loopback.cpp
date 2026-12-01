#ifndef NTDDI_VERSION
#  define NTDDI_VERSION 0x0A00000A  // NTDDI_WIN10_FE (20348)
#elif NTDDI_VERSION < 0x0A00000A
#  undef NTDDI_VERSION
#  define NTDDI_VERSION 0x0A00000A
#endif

#include "banix/wasapi/process_loopback.hpp"

#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <wrl/implements.h>

#include <atomic>
#include <cstdio>

#if defined(_MSC_VER)
#  pragma comment(lib, "mmdevapi.lib")
#endif

namespace banix::wasapi {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::FtmBase;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::ClassicCom;

class ActivationCompletionHandler final
    : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IActivateAudioInterfaceCompletionHandler,
                          FtmBase> {
public:
  ActivationCompletionHandler() : doneEvent_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
  ~ActivationCompletionHandler() override {
    if (doneEvent_) {
      CloseHandle(doneEvent_);
    }
  }

  HRESULT STDMETHODCALLTYPE
  ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
    if (operation) {
      HRESULT activateHr = E_FAIL;
      ComPtr<IUnknown> unk;
      const HRESULT getHr = operation->GetActivateResult(&activateHr, &unk);
      if (SUCCEEDED(getHr) && SUCCEEDED(activateHr) && unk) {
        resultHr_ = unk.As(&client_);
      } else {
        resultHr_ = FAILED(getHr) ? getHr : activateHr;
      }
    }
    if (doneEvent_) {
      SetEvent(doneEvent_);
    }
    return S_OK;
  }

  bool wait(DWORD timeoutMs) const noexcept {
    return doneEvent_ && WaitForSingleObject(doneEvent_, timeoutMs) == WAIT_OBJECT_0;
  }

  HRESULT resultHr() const noexcept { return resultHr_; }
  ComPtr<IAudioClient> client() const noexcept { return client_; }

private:
  HANDLE doneEvent_{nullptr};
  HRESULT resultHr_{E_FAIL};
  ComPtr<IAudioClient> client_;
};

WAVEFORMATEXTENSIBLE makeFloatStereoFormat(std::uint32_t sampleRate, std::uint16_t channels) {
  WAVEFORMATEXTENSIBLE wf{};
  wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
  wf.Format.nChannels = channels;
  wf.Format.nSamplesPerSec = sampleRate;
  wf.Format.wBitsPerSample = 32;
  wf.Format.nBlockAlign = static_cast<WORD>(channels * sizeof(float));
  wf.Format.nAvgBytesPerSec = sampleRate * wf.Format.nBlockAlign;
  wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
  wf.Samples.wValidBitsPerSample = 32;
  wf.dwChannelMask = (channels == 1) ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
  wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
  return wf;
}

}  // namespace

OsBuildInfo queryOsBuildInfo() noexcept {
  OsBuildInfo info{};
  using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  if (!ntdll) return info;
  auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
  if (!fn) return info;
  OSVERSIONINFOW osv{};
  osv.dwOSVersionInfoSize = sizeof(osv);
  if (fn(&osv) == 0) {
    info.major = osv.dwMajorVersion;
    info.minor = osv.dwMinorVersion;
    info.build = osv.dwBuildNumber;
  }
  return info;
}

bool isProcessLoopbackOsSupported() noexcept {
  const auto os = queryOsBuildInfo();
  // Documented Win10 build 20348+ / Win11; also allow runtime test on 19041+ with graceful fallback.
  return os.major > 10 || (os.major == 10 && os.build >= 19041);
}

ProcessLoopbackInitResult initProcessLoopback(DWORD targetPid, ProcessLoopbackMode mode,
                                              HANDLE eventHandle, std::uint32_t sampleRate,
                                              std::uint16_t channels) {
  ProcessLoopbackInitResult res{};
  const auto os = queryOsBuildInfo();
  res.osBuild = os.build;
  res.osSupported = isProcessLoopbackOsSupported();
  res.sampleRate = sampleRate;
  res.channels = channels;

  if (!eventHandle) {
    res.hr = E_INVALIDARG;
    res.diagnostic = "Null eventHandle";
    return res;
  }
  if (!res.osSupported) {
    res.hr = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    res.diagnostic = "Process loopback requires Windows 10 build 20348+ / Windows 11";
    return res;
  }

  if (mode == ProcessLoopbackMode::ExcludeTree && targetPid == 0) {
    targetPid = GetCurrentProcessId();
  }
  if (targetPid == 0) {
    res.hr = E_INVALIDARG;
    res.diagnostic = "Target PID cannot be 0 for IncludeTree mode";
    return res;
  }

  AUDIOCLIENT_ACTIVATION_PARAMS params{};
  params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  params.ProcessLoopbackParams.TargetProcessId = targetPid;
  params.ProcessLoopbackParams.ProcessLoopbackMode =
      (mode == ProcessLoopbackMode::ExcludeTree)
          ? PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE
          : PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;

  PROPVARIANT prop{};
  PropVariantInit(&prop);
  prop.vt = VT_BLOB;
  prop.blob.cbSize = sizeof(params);
  prop.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

  auto handler = Microsoft::WRL::Make<ActivationCompletionHandler>();
  ComPtr<IActivateAudioInterfaceAsyncOperation> asyncOp;

  HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                           __uuidof(IAudioClient), &prop, handler.Get(), &asyncOp);
  if (FAILED(hr)) {
    res.hr = hr;
    res.diagnostic = "ActivateAudioInterfaceAsync failed (graceful fallback available)";
    return res;
  }

  if (!handler->wait(5000)) {
    res.hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    res.diagnostic = "ActivateAudioInterfaceAsync timed out";
    return res;
  }

  hr = handler->resultHr();
  if (FAILED(hr) || !handler->client()) {
    res.hr = FAILED(hr) ? hr : E_FAIL;
    res.diagnostic = "ActivateAudioInterfaceAsync completion returned failure";
    return res;
  }

  ComPtr<IAudioClient> client = handler->client();
  auto wf = makeFloatStereoFormat(sampleRate, channels);
  const DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
  hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, &wf.Format, nullptr);
  if (FAILED(hr)) {
    res.hr = hr;
    res.diagnostic = "IAudioClient::Initialize failed for process loopback";
    return res;
  }

  hr = client->SetEventHandle(eventHandle);
  if (FAILED(hr)) {
    res.hr = hr;
    res.diagnostic = "SetEventHandle failed for process loopback";
    return res;
  }

  UINT32 bufFrames = 0;
  hr = client->GetBufferSize(&bufFrames);
  if (FAILED(hr)) {
    res.hr = hr;
    res.diagnostic = "GetBufferSize failed for process loopback";
    return res;
  }

  ComPtr<IAudioCaptureClient> cap;
  hr = client->GetService(__uuidof(IAudioCaptureClient),
                          reinterpret_cast<void**>(cap.GetAddressOf()));
  if (FAILED(hr) || !cap) {
    res.hr = FAILED(hr) ? hr : E_FAIL;
    res.diagnostic = "GetService(IAudioCaptureClient) failed for process loopback";
    return res;
  }

  res.hr = S_OK;
  res.client = client;
  res.captureClient = cap;
  res.bufferFrames = bufFrames;
  res.diagnostic = "OK";
  return res;
}

}  // namespace banix::wasapi
