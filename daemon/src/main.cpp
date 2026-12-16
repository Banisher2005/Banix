#include "banix/graph/matrix_mixer.hpp"
#include "banix/ipc/file_logger.hpp"
#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/preset_store.hpp"
#include "banix/ipc/protocol.hpp"
#include "banix/ipc/shm_meters.hpp"
#include "banix/platform/default_device_guard.hpp"
#include "banix/platform/policy_config.hpp"
#include "banix/platform/supervisor.hpp"
#include "banix/runtime/audio_engine.hpp"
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
constexpr UINT kMenuMuteAll = 1002;
constexpr UINT kMenuMuteMic = 1003;
constexpr UINT kMenuOpenLogs = 1004;
constexpr UINT kMenuRestoreDefault = 1005;
constexpr UINT kMenuExit = 1006;
constexpr UINT kMenuPresetBase = 2000;

struct TrayContext {
  banix::ipc::CommandRouter* router{nullptr};
  std::mutex* routerMutex{nullptr};
  banix::ipc::EngineStateModel* state{nullptr};
  std::filesystem::path presetDir;
  HANDLE stopEv{nullptr};
  std::vector<std::string> lastPresets;
};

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

void focusOrLaunchUiSibling() {
  if (HWND existing = FindWindowW(nullptr, L"Banix Audio Console")) {
    if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
    SetForegroundWindow(existing);
    return;
  }
  wchar_t exePath[MAX_PATH]{};
  const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) return;
  const std::filesystem::path dir = std::filesystem::path(exePath).parent_path();
  const std::filesystem::path uiExe = dir / "banix-ui.exe";
  if (std::filesystem::exists(uiExe)) {
    ShellExecuteW(nullptr, L"open", uiExe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
  }
}

void openLogsFolder() {
  const auto logDir = banix::ipc::FileLogger::defaultLogsDir();
  if (!logDir.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(logDir, ec);
    ShellExecuteW(nullptr, L"open", logDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}

void sendTrayMuteCmd(TrayContext* ctx, const char* target, std::size_t idx, bool muted) {
  if (!ctx || !ctx->router || !ctx->routerMutex) return;
  banix::ipc::DecodedMessage msg{};
  msg.ok = true;
  msg.version = 1;
  msg.cmd = "SetMute";
  msg.payload = {{"v", 1}, {"id", "tray"}, {"cmd", "SetMute"}, {"target", target}, {"index", idx}, {"muted", muted}};
  std::lock_guard<std::mutex> lock(*ctx->routerMutex);
  ctx->router->handle(msg);
}

LRESULT CALLBACK trayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* ctx = reinterpret_cast<TrayContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == kTrayMsg) {
    const UINT mouseEv = LOWORD(lParam);
    if (mouseEv == WM_LBUTTONUP || mouseEv == WM_LBUTTONDBLCLK) {
      focusOrLaunchUiSibling();
      return 0;
    }
    if (mouseEv == WM_RBUTTONUP || mouseEv == WM_CONTEXTMENU) {
      POINT pt{};
      GetCursorPos(&pt);
      HMENU menu = CreatePopupMenu();
      AppendMenuW(menu, MF_STRING, kMenuOpenUi, L"Open Banix Mixer");
      SetMenuDefaultItem(menu, kMenuOpenUi, FALSE);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

      bool allBusesMuted = false;
      bool micMuted = false;
      std::string activePreset = "default";
      if (ctx && ctx->state && ctx->routerMutex) {
        std::lock_guard<std::mutex> lock(*ctx->routerMutex);
        const auto snap = ctx->state->policy.snapshot();
        micMuted = snap.sources[0].muted;
        allBusesMuted = true;
        for (std::size_t b = 0; b < banix::graph::kMaxBuses; ++b) {
          if (!snap.buses[b].muted) {
            allBusesMuted = false;
            break;
          }
        }
        activePreset = ctx->state->activePreset;
        ctx->lastPresets = banix::ipc::PresetStore::list(ctx->presetDir);
      }

      AppendMenuW(menu, MF_STRING | (allBusesMuted ? MF_CHECKED : 0), kMenuMuteAll,
                  L"Mute All Outputs");
      AppendMenuW(menu, MF_STRING | (micMuted ? MF_CHECKED : 0), kMenuMuteMic, L"Mute Mic");

      HMENU presetSub = CreatePopupMenu();
      if (ctx && !ctx->lastPresets.empty()) {
        for (std::size_t i = 0; i < ctx->lastPresets.size() && i < 20; ++i) {
          const UINT flags = MF_STRING | (ctx->lastPresets[i] == activePreset ? MF_CHECKED : 0);
          AppendMenuW(presetSub, flags, kMenuPresetBase + static_cast<UINT>(i),
                      utf8ToWide(ctx->lastPresets[i]).c_str());
        }
      } else {
        AppendMenuW(presetSub, MF_STRING | MF_GRAYED, 0, L"(No saved presets)");
      }
      AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(presetSub), L"Switch Preset");

      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(menu, MF_STRING, kMenuOpenLogs, L"Open Logs Folder");
      AppendMenuW(menu, MF_STRING, kMenuRestoreDefault, L"Restore Default Audio Device");
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit Banix");

      SetForegroundWindow(hwnd);
      const UINT cmd =
          TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
      DestroyMenu(menu);

      if (cmd == kMenuOpenUi) {
        focusOrLaunchUiSibling();
      } else if (cmd == kMenuMuteAll && ctx && ctx->state) {
        const bool nextMuted = !allBusesMuted;
        for (std::size_t b = 0; b < banix::graph::kMaxBuses; ++b) {
          sendTrayMuteCmd(ctx, "bus", b, nextMuted);
        }
      } else if (cmd == kMenuMuteMic && ctx && ctx->state) {
        sendTrayMuteCmd(ctx, "source", 0, !micMuted);
      } else if (cmd >= kMenuPresetBase && ctx &&
                 (cmd - kMenuPresetBase) < ctx->lastPresets.size()) {
        const std::string pName = ctx->lastPresets[cmd - kMenuPresetBase];
        banix::ipc::DecodedMessage pMsg{};
        pMsg.ok = true;
        pMsg.version = 1;
        pMsg.cmd = "LoadPreset";
        pMsg.payload = {{"v", 1}, {"id", "tray"}, {"cmd", "LoadPreset"}, {"name", pName}};
        std::lock_guard<std::mutex> lock(*ctx->routerMutex);
        ctx->router->handle(pMsg);
      } else if (cmd == kMenuOpenLogs) {
        openLogsFolder();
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
  }
  if (msg == WM_DESTROY) {
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void runTrayThread(TrayContext* ctx) {
  HINSTANCE hInst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = trayWndProc;
  wc.hInstance = hInst;
  wc.lpszClassName = L"BanixTrayWindowClass";
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Banix", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                              hInst, nullptr);
  SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd;
  nid.uID = kTrayIconId;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  nid.uCallbackMessage = kTrayMsg;
  HICON trayIcon = nullptr;
  {
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
      auto uiExe = std::filesystem::path(exePath).parent_path() / L"banix-ui.exe";
      if (std::filesystem::exists(uiExe)) {
        HICON smallIcon = nullptr;
        if (ExtractIconExW(uiExe.c_str(), 0, nullptr, &smallIcon, 1) > 0 && smallIcon) {
          trayIcon = smallIcon;
        }
      }
    }
  }
  nid.hIcon = trayIcon ? trayIcon : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
  wcscpy_s(nid.szTip, L"Banix Audio Engine (Click to open)");
  Shell_NotifyIconW(NIM_ADD, &nid);

  MSG msg{};
  HANDLE stopEv = ctx ? ctx->stopEv : gStopEvent;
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
  if (trayIcon) DestroyIcon(trayIcon);
  if (hwnd) DestroyWindow(hwnd);
  UnregisterClassW(wc.lpszClassName, hInst);
}

int runWatchdog(int argc, char** argv) {
  banix::ipc::FileLogger::instance().init("banix-watchdog");
  banix::ipc::FileLogger::instance().info("watchdog", "Banix crash watchdog started");

  wchar_t exePath[MAX_PATH]{};
  if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) {
    return 1;
  }

  std::wstring baseCmd = std::wstring(L"\"") + exePath + L"\"";
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--watchdog") continue;
    baseCmd += L" \"";
    baseCmd += utf8ToWide(arg);
    baseCmd += L"\"";
  }

  int rapidCrashes = 0;
  auto windowStart = std::chrono::steady_clock::now();
  while (true) {
    std::wstring cmdCopy = baseCmd;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmdCopy.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi)) {
      banix::ipc::FileLogger::instance().error("watchdog", "Failed to spawn banixd child");
      return 1;
    }

    banix::ipc::FileLogger::instance().info("watchdog",
                                            "Monitoring child pid=" + std::to_string(pi.dwProcessId));
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    // Always verify default audio endpoints are safe after child exit (only if Banix armed them)
    {
      banix::platform::Win32DefaultDeviceBackend backend;
      banix::platform::DefaultDeviceGuard::recoverArmedBackupOnly(backend, defaultBackupPath());
    }

    if (exitCode == 0) {
      banix::ipc::FileLogger::instance().info("watchdog", "Child exited cleanly (code 0); stopping watchdog");
      return 0;
    }

    const auto now = std::chrono::steady_clock::now();
    if (now - windowStart > std::chrono::seconds(30)) {
      windowStart = now;
      rapidCrashes = 0;
    }
    ++rapidCrashes;
    banix::ipc::FileLogger::instance().warn(
        "watchdog", "Child terminated abnormally exit=" + std::to_string(exitCode) +
                        " crashCount=" + std::to_string(rapidCrashes));
    if (rapidCrashes > 5) {
      banix::ipc::FileLogger::instance().error("watchdog", "Too many rapid crashes; halting respawn");
      return 1;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
  }
}

}  // namespace

int main(int argc, char** argv) {
  bool headless = false;
  bool synthetic = false;
  bool noAutoDevices = false;
  bool watchdog = false;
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
    if (arg == "--watchdog") {
      watchdog = true;
    } else if (arg == "--headless") {
      headless = true;
    } else if (arg == "--synthetic") {
      synthetic = true;
    } else if (arg == "--no-auto-devices") {
      noAutoDevices = true;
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

  if (watchdog) {
    return runWatchdog(argc, argv);
  }

  banix::ipc::FileLogger::instance().init("banixd");
  banix::ipc::FileLogger::instance().info(
      "daemon", std::string("banixd starting headless=") + (headless ? "1" : "0") +
                    " synthetic=" + (synthetic ? "1" : "0"));

  banix::platform::disableEcoQos();
  {
    banix::platform::Win32DefaultDeviceBackend backend;
    banix::platform::DefaultDeviceGuard::recoverArmedBackupOnly(backend, defaultBackupPath());
  }

  gStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!gStopEvent) return 1;
  SetConsoleCtrlHandler(ctrlHandler, TRUE);

  banix::ipc::EngineStateModel stateModel;
  {
    std::string ignoredErr;
    banix::ipc::PresetStore::load(presetDir, "default", stateModel, ignoredErr);
  }

  banix::runtime::AudioEngine engine;
  std::mutex routerMutex;
  std::atomic<std::uint64_t> cachedStateGen{1};

  banix::ipc::RuntimeCallbacks rtCb;
  rtCb.listDevices = [&]() { return engine.listDevicesJson(); };
  rtCb.listSessions = [&]() { return engine.listSessionsJson(); };
  rtCb.assignApp = [&](std::uint32_t pid, std::size_t channel) {
    return engine.assignApp(pid, channel, "process_loopback");
  };
  rtCb.assignAppWithMode = [&](std::uint32_t pid, std::size_t channel, const std::string& mode) {
    return engine.assignApp(pid, channel, mode);
  };
  rtCb.unassignApp = [&](std::size_t channel) { return engine.unassignApp(channel); };
  rtCb.ensureVirtualMicReady = [&]() { return engine.ensureVirtualMicReady(); };
  rtCb.applyEngineState = [&](const banix::graph::RoutingSnapshot& snap,
                              const banix::dsp::MicChainParams& mic) {
    engine.applyState(snap, mic);
  };
  rtCb.setBusDevice = [&](std::size_t bus, const std::string& deviceId) {
    return engine.setBusDevice(bus, deviceId);
  };
  rtCb.setSourceDevice = [&](std::size_t ch, const std::string& kindStr,
                             const std::string& devId, std::uint32_t pid) {
    banix::runtime::SourceBinding b{};
    if (kindStr == "none") b.kind = banix::runtime::SourceBindingKind::None;
    else if (kindStr == "loopback") b.kind = banix::runtime::SourceBindingKind::LoopbackDevice;
    else if (kindStr == "process_include") b.kind = banix::runtime::SourceBindingKind::ProcessInclude;
    else if (kindStr == "process_exclude") b.kind = banix::runtime::SourceBindingKind::ProcessExclude;
    else b.kind = banix::runtime::SourceBindingKind::CaptureDevice;
    b.deviceId = devId;
    b.pid = pid;
    return engine.setSourceBinding(ch, b);
  };
  rtCb.backToNormal = [&]() { return engine.enterBackToNormal(); };
  rtCb.turnBanixOn = [&]() { return engine.leaveBackToNormal(); };
  rtCb.recheckMic = [&]() { return engine.recheckMic(); };
  rtCb.setDeviceOsVolume = [&](const std::string& deviceId, bool applyVol, float volume,
                               bool applyMute, bool muted) {
    return engine.setDeviceOsVolume(deviceId, applyVol, volume, applyMute, muted);
  };
  rtCb.playTestTone = [&]() { return engine.playHeadphoneTestTone(); };
  rtCb.runSetupMusicTest = [&]() { return engine.runSetupMusicTest(); };
  rtCb.checkCableStatus = [&]() { return engine.checkCableStatusJson(); };
  rtCb.extraStateJson = [&]() { return engine.engineTelemetryJson(); };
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

  banix::runtime::AudioEngine::Options engineOpts{};
  engineOpts.synthetic = synthetic;
  engineOpts.noDefaultAutoBind = noAutoDevices;
  engineOpts.crashBackupPath = defaultBackupPath();
  engineOpts.stateMutex = &routerMutex;
  engineOpts.onStateGenChanged = [&](std::uint64_t nextGen) {
    cachedStateGen.store(nextGen, std::memory_order_release);
  };
  engine.start(stateModel, engineOpts);
  cachedStateGen.store(stateModel.stateGen, std::memory_order_release);

  banix::ipc::PipeServer pipeServer(pipeName);
  if (!pipeServer.start([&](const std::uint8_t* data, std::size_t len) {
        std::lock_guard<std::mutex> lock(routerMutex);
        const auto resp = router.handleRawPayload(data, len);
        cachedStateGen.store(stateModel.stateGen, std::memory_order_release);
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

  TrayContext trayCtx{};
  trayCtx.router = &router;
  trayCtx.routerMutex = &routerMutex;
  trayCtx.state = &stateModel;
  trayCtx.presetDir = presetDir;
  trayCtx.stopEv = gStopEvent;

  std::thread trayThread;
  if (!headless) {
    trayThread = std::thread(runTrayThread, &trayCtx);
  }

  // 60 Hz shared-memory meter writer loop + periodic dead-PID cleanup (~2s)
  std::uint32_t meterTicks = 0;
  while (!gQuit.load(std::memory_order_acquire) &&
         WaitForSingleObject(gStopEvent, 16) == WAIT_TIMEOUT) {
    if (++meterTicks >= 125u) {
      meterTicks = 0;
      if (routerMutex.try_lock()) {
        std::lock_guard<std::mutex> lk(routerMutex, std::adopt_lock);
        if (engine.pruneDeadAppPids() > 0) {
          cachedStateGen.store(stateModel.stateGen, std::memory_order_release);
        }
      }
    }
    const auto m = engine.readMeters();
    shmWriter.writeSnapshot(m, engine.micVadProbability(), engine.micGateGain(), engine.micGrDb(),
                            cachedStateGen.load(std::memory_order_acquire));
  }

  gQuit.store(true, std::memory_order_release);
  SetEvent(gStopEvent);
  if (trayThread.joinable()) trayThread.join();
  pipeServer.stop();
  if (!synthetic) {
    engine.enterBackToNormal();
  }
  engine.stop();
  shmWriter.close();
  banix::ipc::FileLogger::instance().info("daemon", "banixd shutdown complete");

  SetConsoleCtrlHandler(ctrlHandler, FALSE);
  CloseHandle(gStopEvent);
  gStopEvent = nullptr;
  return 0;
}
