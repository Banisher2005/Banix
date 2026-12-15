#include "banix/wasapi/session_enum.hpp"
#include "banix/wasapi/device_enum.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <filesystem>
#include <unordered_map>

namespace banix::wasapi {
namespace {

using Microsoft::WRL::ComPtr;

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

std::string queryProcessExeName(DWORD pid) {
  if (pid == 0) return "System Audio";
  HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!hProc) {
    return "pid-" + std::to_string(pid);
  }
  wchar_t buf[MAX_PATH * 2]{};
  DWORD sz = static_cast<DWORD>(sizeof(buf) / sizeof(wchar_t));
  std::string name;
  if (QueryFullProcessImageNameW(hProc, 0, buf, &sz) && sz > 0) {
    name = std::filesystem::path(std::wstring(buf, sz)).filename().string();
  }
  CloseHandle(hProc);
  return name.empty() ? ("pid-" + std::to_string(pid)) : name;
}

}  // namespace

std::vector<AudioSessionInfo> enumerateAudioSessions() {
  std::vector<AudioSessionInfo> out;
  const DWORD selfPid = GetCurrentProcessId();

  const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const auto renderEps = enumerateActiveEndpoints(EndpointFlow::Render);
  if (renderEps.empty()) {
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return out;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
      !enumerator) {
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return out;
  }

  std::unordered_map<std::uint32_t, std::size_t> pidToIndex;
  for (const auto& ep : renderEps) {
    ComPtr<IMMDevice> dev;
    if (FAILED(enumerator->GetDevice(ep.id.c_str(), &dev)) || !dev) continue;

    ComPtr<IAudioSessionManager2> mgr;
    if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                             reinterpret_cast<void**>(mgr.GetAddressOf()))) ||
        !mgr) {
      continue;
    }

    ComPtr<IAudioSessionEnumerator> sessionEnum;
    if (FAILED(mgr->GetSessionEnumerator(&sessionEnum)) || !sessionEnum) continue;

    int count = 0;
    if (FAILED(sessionEnum->GetCount(&count))) continue;

    const std::string epIdUtf8 = wideToUtf8(ep.id);

    for (int i = 0; i < count; ++i) {
      ComPtr<IAudioSessionControl> ctrl;
      if (FAILED(sessionEnum->GetSession(i, &ctrl)) || !ctrl) continue;

      ComPtr<IAudioSessionControl2> ctrl2;
      if (FAILED(ctrl.As(&ctrl2)) || !ctrl2) continue;

      DWORD pid = 0;
      if (FAILED(ctrl2->GetProcessId(&pid))) continue;
      if (pid == selfPid) continue;

      AudioSessionState st = AudioSessionStateInactive;
      ctrl->GetState(&st);
      if (st == AudioSessionStateExpired) continue;
      if (pid == 0 && st != AudioSessionStateActive) continue;

      const bool isActive = (st == AudioSessionStateActive);

      std::string rawDisp;
      LPWSTR disp = nullptr;
      if (SUCCEEDED(ctrl->GetDisplayName(&disp)) && disp) {
        std::string candidate = wideToUtf8(disp);
        CoTaskMemFree(disp);
        if (!candidate.empty() && candidate[0] != '@') {
          rawDisp = std::move(candidate);
        }
      }

      const auto it = pidToIndex.find(pid);
      if (it != pidToIndex.end()) {
        auto& existing = out[it->second];
        const bool wasActive = existing.active;
        existing.active = existing.active || isActive;
        if (!wasActive && isActive && !epIdUtf8.empty()) {
          existing.endpointId = epIdUtf8;
        }
        if (existing.processName.empty() || existing.processName.rfind("pid-", 0) == 0) {
          std::string queried = queryProcessExeName(pid);
          if (!queried.empty() && queried.rfind("pid-", 0) != 0) {
            existing.processName = std::move(queried);
          }
        }
        if (!rawDisp.empty() &&
            (existing.displayName.empty() || existing.displayName[0] == '@' ||
             existing.displayName == existing.processName ||
             existing.displayName.rfind("pid-", 0) == 0)) {
          existing.displayName = std::move(rawDisp);
        }
        if (existing.displayName.empty()) {
          existing.displayName = existing.processName;
        }
        continue;
      }

      AudioSessionInfo info;
      info.pid = pid;
      info.active = isActive;
      info.endpointId = epIdUtf8;
      info.processName = queryProcessExeName(pid);
      info.displayName = !rawDisp.empty() ? std::move(rawDisp) : info.processName;

      pidToIndex.emplace(pid, out.size());
      out.push_back(std::move(info));
    }
  }

  enumerator.Reset();
  if (SUCCEEDED(hrCom)) {
    CoUninitialize();
  }
  return out;
}

}  // namespace banix::wasapi
