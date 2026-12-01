#include "banix/graph/matrix_mixer.hpp"
#include "banix/ipc/file_logger.hpp"
#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/preset_store.hpp"
#include "banix/ipc/protocol.hpp"
#include "banix/ipc/shm_meters.hpp"
#include "banix/platform/default_device_guard.hpp"
#include "banix/platform/policy_config.hpp"
#include "banix/platform/supervisor.hpp"
#include "banix/wasapi/device_enum.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr UINT kTrayMsg = WM_APP + 1;
constexpr UINT kTrayIconId = 1;
constexpr UINT kMenuOpenUi = 1001;
constexpr UINT kMenuRestoreDefault = 1002;
constexpr UINT kMenuExit = 1003;

std::atomic<bool> gQuit{false};
HANDLE gStopEvent = nullptr;

BOOL WINAPI ctrlHandler(DWORD type) {
  if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
    gQuit.store(true, std::memory_order_release);
    if (gStopEvent) SetEvent(gStopEvent);
    return TRUE;
  }
  return FALSE;
}

std::wstring utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
  return out;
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

std::filesystem::path defaultBackupPath() {
  if (const char* appData = std::getenv("APPDATA"); appData && *appData) {
    return std::filesystem::path(appData) / "Banix" / "default_device_backup.json";
  }
  return std::filesystem::current_path() / "default_device_backup.json";
}

bool setAutostart(bool enable) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                      nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
    return false;
  }
  bool ok = false;
  if (enable) {
    wchar_t exePath[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
      std::wstring cmd = std::wstring(L"\"") + exePath + L"\"";
      ok = RegSetValueExW(key, L"Banix", 0, REG_SZ,
                          reinterpret_cast<const BYTE*>(cmd.c_str()),
                          static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
  } else {
    const LONG rc = RegDeleteValueW(key, L"Banix");
    ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
  }
  RegCloseKey(key);
  return ok;
}

void launchUiSibling() {
  wchar_t exePath[MAX_PATH]{};
  const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) return;
  const std::filesystem::path dir = std::filesystem::path(exePath).parent_path();
  const std::filesystem::path uiExe = dir / "banix-ui.exe";
  if (std::filesystem::exists(uiExe)) {
    ShellExecuteW(nullptr, L"open", uiExe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
  }
}

LRESULT CALLBACK trayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == kTrayMsg && (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_LBUTTONDBLCLK)) {
    if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
      launchUiSibling();
      return 0;
    }
    POINT pt{};
    GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kMenuOpenUi, L"Open Banix UI");
    AppendMenuW(menu, MF_STRING, kMenuRestoreDefault, L"Restore Default Audio Device");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit Banix");
    SetForegroundWindow(hwnd);
    const UINT cmd =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (cmd == kMenuOpenUi) {
      launchUiSibling();
    } else if (cmd == kMenuRestoreDefault) {
      banix::platform::Win32DefaultDeviceBackend backend;
      banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, defaultBackupPath());
    } else if (cmd == kMenuExit) {
      gQuit.store(true, std::memory_order_release);
      if (gStopEvent) SetEvent(gStopEvent);
      PostQuitMessage(0);
    }
    return 0;
  }
  if (msg == WM_DESTROY) {
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void runTrayThread(HANDLE stopEv) {
  HINSTANCE hInst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = trayWndProc;
  wc.hInstance = hInst;
  wc.lpszClassName = L"BanixTrayWindowClass";
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Banix", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                              hInst, nullptr);
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd;
  nid.uID = kTrayIconId;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  nid.uCallbackMessage = kTrayMsg;
  nid.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
  wcscpy_s(nid.szTip, L"Banix Audio Engine");
  Shell_NotifyIconW(NIM_ADD, &nid);

  MSG msg{};
  while (!gQuit.load(std::memory_order_acquire) && WaitForSingleObject(stopEv, 0) == WAIT_TIMEOUT) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        gQuit.store(true, std::memory_order_release);
        break;
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }

  Shell_NotifyIconW(NIM_DELETE, &nid);
  if (hwnd) DestroyWindow(hwnd);
  UnregisterClassW(wc.lpszClassName, hInst);
}

}  // namespace

int main(int argc, char** argv) {
  bool headless = false;
  bool synthetic = false;
  std::wstring pipeName = BANIX_PIPE_DEFAULT_NAME;
  std::wstring shmName = BANIX_SHM_DEFAULT_NAME;
  std::filesystem::path presetDir = banix::ipc::PresetStore::defaultPresetsDir();

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto nextVal = [&](std::string& dst) -> bool {
      if (i + 1 >= argc) return false;
      dst = argv[++i];
      return true;
    };
    std::string v;
    if (arg == "--headless") {
      headless = true;
    } else if (arg == "--synthetic") {
      synthetic = true;
    } else if (arg == "--pipe" && nextVal(v)) {
      pipeName = utf8ToWide(v);
    } else if (arg == "--shm" && nextVal(v)) {
      shmName = utf8ToWide(v);
    } else if (arg == "--preset-dir" && nextVal(v)) {
      presetDir = std::filesystem::path(v);
    } else if (arg == "--install-autostart") {
      return setAutostart(true) ? 0 : 1;
    } else if (arg == "--uninstall-autostart") {
      return setAutostart(false) ? 0 : 1;
    } else if (arg == "--restore-default-device") {
      banix::platform::Win32DefaultDeviceBackend backend;
      banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, defaultBackupPath());
      return 0;
    } else {
      std::cerr << "Unknown argument: " << arg << "\n";
      return 2;
    }
  }

  banix::ipc::FileLogger::instance().init("banixd");
  banix::ipc::FileLogger::instance().info(
      "daemon", std::string("banixd starting headless=") + (headless ? "1" : "0") +
                    " synthetic=" + (synthetic ? "1" : "0"));

  banix::platform::disableEcoQos();
  {
    banix::platform::Win32DefaultDeviceBackend backend;
    banix::platform::DefaultDeviceGuard::recoverFromCrashBackup(backend, defaultBackupPath());
  }

  gStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!gStopEvent) return 1;
  SetConsoleCtrlHandler(ctrlHandler, TRUE);

  banix::rt::SpscFrameRing micRing(1, 8192);
  banix::rt::SpscFrameRing gameRing(2, 8192);
  banix::rt::SpscFrameRing b1Ring(2, 8192);

  std::vector<banix::graph::MatrixSourceConfig> srcCfg{
      {0, banix::graph::SourceRole::Mic, &micRing, 48000.0, 1, 960.0, synthetic},
      {2, banix::graph::SourceRole::Game, &gameRing, 48000.0, 2, 960.0, synthetic},
  };
  std::vector<banix::graph::MatrixBusConfig> busCfg{
      {0, banix::graph::BusRole::A1, nullptr, true},
      {2, banix::graph::BusRole::B1, &b1Ring, true},
  };

  banix::graph::MatrixMixer mixer(48000.0, 2, 480, srcCfg, busCfg);

  banix::ipc::EngineStateModel stateModel;
  if (synthetic) {
    stateModel.policy.setSourceActive(0, true);
    stateModel.policy.setSourceActive(2, true);
  }
  {
    std::string ignoredErr;
    banix::ipc::PresetStore::load(presetDir, "default", stateModel, ignoredErr);
  }
  mixer.publishRouting(stateModel.policy.snapshot());
  mixer.setMicChainParams(stateModel.micChain);

  banix::platform::PolicyConfig policyCfg;
  std::mutex routerMutex;

  banix::ipc::RuntimeCallbacks rtCb;
  rtCb.listDevices = []() {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& ep : banix::wasapi::enumerateActiveEndpoints()) {
      arr.push_back({
          {"id", wideToUtf8(ep.id)},
          {"name", wideToUtf8(ep.friendlyName)},
          {"flow", ep.flow == banix::wasapi::EndpointFlow::Render ? "render" : "capture"},
          {"sample_rate", ep.mixFormat.sampleRate},
          {"channels", ep.mixFormat.channels},
          {"default_console", ep.isDefaultConsole},
          {"enhancements_known", ep.enhancementsKnown},
          {"enhancements_enabled", ep.enhancementsActive()},
      });
    }
    return arr;
  };
  rtCb.listSessions = []() { return nlohmann::json::array(); };
  rtCb.assignApp = [&](std::uint32_t pid, std::size_t channel) -> std::pair<bool, std::string> {
    if (!policyCfg.available()) {
      return {false, policyCfg.status().reason};
    }
    if (channel >= banix::graph::kMaxBuses) {
      return {false, "invalid_channel"};
    }
    const std::string& devUtf8 = stateModel.busDevices[channel];
    const HRESULT hr = policyCfg.setPersistedRenderEndpoint(pid, utf8ToWide(devUtf8));
    return {SUCCEEDED(hr), SUCCEEDED(hr) ? "" : "policy_config_failed"};
  };
  rtCb.applyEngineState = [&](const banix::graph::RoutingSnapshot& snap,
                              const banix::dsp::MicChainParams& mic) {
    mixer.publishRouting(snap);
    mixer.setMicChainParams(mic);
  };
  rtCb.setBusDevice = [](std::size_t, const std::string&) -> std::pair<bool, std::string> {
    return {true, ""};
  };
  rtCb.requestShutdown = []() {
    gQuit.store(true, std::memory_order_release);
    if (gStopEvent) SetEvent(gStopEvent);
  };

  banix::ipc::CommandRouter router(stateModel, presetDir, rtCb);

  banix::ipc::ShmMetersWriter shmWriter(shmName);
  if (!shmWriter.open()) {
    banix::ipc::FileLogger::instance().error(
        "shm", "Another instance already owns " + wideToUtf8(shmName) + "; refusing to start.");
    std::cerr << "banixd: another instance already owns "
              << wideToUtf8(shmName) << "; refusing to start.\n";
    SetConsoleCtrlHandler(ctrlHandler, FALSE);
    CloseHandle(gStopEvent);
    gStopEvent = nullptr;
    return 3;
  }

  banix::ipc::PipeServer pipeServer(pipeName);
  if (!pipeServer.start([&](const std::uint8_t* data, std::size_t len) {
        std::lock_guard<std::mutex> lock(routerMutex);
        const auto resp = router.handleRawPayload(data, len);
        if (!resp.value("ok", false)) {
          banix::ipc::FileLogger::instance().warn(
              "pipe", "IPC error=" + resp.value("error", std::string("unknown")));
        }
        return resp;
      })) {
    banix::ipc::FileLogger::instance().error("pipe",
                                             "Failed to start PipeServer on " + wideToUtf8(pipeName));
  } else {
    banix::ipc::FileLogger::instance().info("pipe", "Listening on " + wideToUtf8(pipeName));
  }

  banix::platform::Supervisor supervisor;
  supervisor.start([](const banix::platform::SupervisorEvent& ev) {
    banix::ipc::FileLogger::instance().info(
        "supervisor", "event kind=" + std::to_string(static_cast<int>(ev.kind)) +
                          " dev=" + wideToUtf8(ev.deviceId));
  });

  std::thread synthThread;
  if (synthetic) {
    synthThread = std::thread([&]() {
      std::vector<float> micBuf(480, 0.0f);
      std::vector<float> gameBuf(480 * 2, 0.0f);
      std::vector<float> a1Out(480 * 2, 0.0f);
      double p0 = 0.0, p1 = 0.0;
      const double dp0 = 2.0 * 3.14159265358979323846 * 440.0 / 48000.0;
      const double dp1 = 2.0 * 3.14159265358979323846 * 1000.0 / 48000.0;
      while (!gQuit.load(std::memory_order_acquire)) {
        for (std::size_t i = 0; i < 480; ++i) {
          micBuf[i] = static_cast<float>(0.25 * std::sin(p0));
          const float g = static_cast<float>(0.35 * std::sin(p1));
          gameBuf[i * 2] = g;
          gameBuf[i * 2 + 1] = g;
          p0 += dp0;
          p1 += dp1;
        }
        micRing.write(micBuf.data(), 480);
        gameRing.write(gameBuf.data(), 480);
        mixer.processBlock(480, a1Out.data(), 0);
        b1Ring.discard(480);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
    });
  }

  std::thread trayThread;
  if (!headless) {
    trayThread = std::thread(runTrayThread, gStopEvent);
  }

  // 60 Hz shared-memory meter writer loop
  while (!gQuit.load(std::memory_order_acquire) &&
         WaitForSingleObject(gStopEvent, 16) == WAIT_TIMEOUT) {
    const auto m = mixer.readMeters();
    shmWriter.writeSnapshot(m, mixer.micVadProbability(), 1.0f, 0.0f);
  }

  gQuit.store(true, std::memory_order_release);
  SetEvent(gStopEvent);
  if (synthThread.joinable()) synthThread.join();
  if (trayThread.joinable()) trayThread.join();
  supervisor.stop();
  pipeServer.stop();
  shmWriter.close();
  banix::ipc::FileLogger::instance().info("daemon", "banixd shutdown complete");

  SetConsoleCtrlHandler(ctrlHandler, FALSE);
  CloseHandle(gStopEvent);
  gStopEvent = nullptr;
  return 0;
}
