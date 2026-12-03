#include "banix/graph/m1_mixer.hpp"
#include "banix/ipc/file_logger.hpp"
#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/protocol.hpp"
#include "banix/ipc/shm_meters.hpp"
#include "banix/platform/policy_config.hpp"
#include "banix/platform/supervisor.hpp"
#include "banix/rt/spsc_ring.hpp"
#include "banix/wasapi/device_enum.hpp"
#include "banix/wasapi/driver_endpoints.hpp"
#include "banix/wasapi/process_loopback.hpp"
#include "banix/wasapi/streams.hpp"
#include "shm_layout.h"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <atomic>
#include <memory>
#include <thread>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

HANDLE gStopEvent = nullptr;

BOOL WINAPI consoleCtrlHandler(DWORD ctrlType) {
  if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
    if (gStopEvent) {
      SetEvent(gStopEvent);
    }
    return TRUE;
  }
  return FALSE;
}

std::wstring utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  if (len <= 0) return {};
  std::wstring out(static_cast<std::size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
  return out;
}

std::string wideToUtf8(const std::wstring& s) {
  if (s.empty()) return {};
  const int len =
      WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
  if (len <= 0) return {};
  std::string out(static_cast<std::size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
  return out;
}

float linearToDb(float peak) {
  if (peak <= 1e-6f) return -120.0f;
  return 20.0f * std::log10(peak);
}

void printUsage() {
  std::cout << "banixctl - Banix audio engine CLI & diagnostics\n"
               "Usage:\n"
               "  banixctl doctor [--json]\n"
               "  banixctl list-devices\n"
               "  banixctl run --mic <id|name|none> --app-endpoint <id|name> --out <id|name>\n"
               "               [--mic-gain-db <f>] [--app-gain-db <f>] [--duration-sec <n>]\n"
               "               [--dump-wav <path>]\n";
}

int cmdListDevices() {
  const auto endpoints = banix::wasapi::enumerateActiveEndpoints();
  if (endpoints.empty()) {
    std::cout << "No active WASAPI audio endpoints found.\n";
    return 0;
  }
  for (std::size_t i = 0; i < endpoints.size(); ++i) {
    const auto& ep = endpoints[i];
    std::cout << "[" << i << "] "
              << (ep.flow == banix::wasapi::EndpointFlow::Render ? "RENDER  " : "CAPTURE ")
              << wideToUtf8(ep.friendlyName);
    if (ep.isDefaultConsole) std::cout << " (default-console)";
    if (ep.isDefaultCommunications) std::cout << " (default-comm)";
    if (ep.enhancementsActive()) std::cout << " [APO/Enhancements ON]";
    std::cout << "\n    ID: " << wideToUtf8(ep.id) << "\n    Format: " << ep.mixFormat.sampleRate
              << " Hz, " << ep.mixFormat.channels << " ch, " << ep.mixFormat.bitsPerSample
              << "-bit " << (ep.mixFormat.isFloat ? "float" : (ep.mixFormat.isPcm ? "pcm" : "other"))
              << "\n";
  }
  return 0;
}

struct WavHeaderFloat32 {
  char riff[4] = {'R', 'I', 'F', 'F'};
  std::uint32_t riffSize = 0;
  char wave[4] = {'W', 'A', 'V', 'E'};
  char fmt[4] = {'f', 'm', 't', ' '};
  std::uint32_t fmtSize = 16;
  std::uint16_t audioFormat = 3;  // IEEE float
  std::uint16_t channels = 2;
  std::uint32_t sampleRate = 48000;
  std::uint32_t byteRate = 0;
  std::uint16_t blockAlign = 0;
  std::uint16_t bitsPerSample = 32;
  char data[4] = {'d', 'a', 't', 'a'};
  std::uint32_t dataSize = 0;
};

void wavWriterThread(const std::string& path, banix::rt::SpscFrameRing& tapRing,
                     std::uint32_t sampleRate, std::uint32_t channels,
                     std::atomic<bool>& stopFlag) {
  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    std::cerr << "[wav] Failed to open output file: " << path << "\n";
    return;
  }

  WavHeaderFloat32 hdr{};
  hdr.channels = static_cast<std::uint16_t>(channels);
  hdr.sampleRate = sampleRate;
  hdr.blockAlign = static_cast<std::uint16_t>(channels * sizeof(float));
  hdr.byteRate = sampleRate * hdr.blockAlign;
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

  std::vector<float> buf(4096 * channels);
  std::uint64_t bytesWritten = 0;

  auto drain = [&]() {
    for (;;) {
      const std::size_t got = tapRing.read(buf.data(), 4096);
      if (got == 0) break;
      const std::size_t bytes = got * channels * sizeof(float);
      ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(bytes));
      bytesWritten += bytes;
    }
  };

  while (!stopFlag.load(std::memory_order_acquire)) {
    drain();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  drain();

  hdr.dataSize = static_cast<std::uint32_t>(
      std::min<std::uint64_t>(bytesWritten, 0xFFFFFFFFu - sizeof(WavHeaderFloat32)));
  hdr.riffSize = hdr.dataSize + sizeof(WavHeaderFloat32) - 8;
  ofs.seekp(0, std::ios::beg);
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
}

struct CpuSampler {
  std::uint64_t prevWall = 0;
  std::uint64_t prevProc = 0;
  DWORD numCpus = 1;

  CpuSampler() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    numCpus = std::max<DWORD>(1, si.dwNumberOfProcessors);
    sample();
  }

  static std::uint64_t ftToU64(const FILETIME& ft) {
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
  }

  double sample() {
    FILETIME nowFt{}, createFt{}, exitFt{}, kernelFt{}, userFt{};
    GetSystemTimeAsFileTime(&nowFt);
    GetProcessTimes(GetCurrentProcess(), &createFt, &exitFt, &kernelFt, &userFt);
    const std::uint64_t wall = ftToU64(nowFt);
    const std::uint64_t proc = ftToU64(kernelFt) + ftToU64(userFt);
    double pct = 0.0;
    if (prevWall > 0 && wall > prevWall) {
      pct = 100.0 * static_cast<double>(proc - prevProc) /
            (static_cast<double>(wall - prevWall) * static_cast<double>(numCpus));
    }
    prevWall = wall;
    prevProc = proc;
    return pct;
  }
};

struct RunArgs {
  std::string mic;
  std::string appEndpoint;
  std::string outEndpoint;
  float micGainDb{0.0f};
  float appGainDb{0.0f};
  int durationSec{0};
  std::string dumpWav;
};

int cmdRun(const RunArgs& args) {
  if (args.appEndpoint.empty() || args.outEndpoint.empty() || args.mic.empty()) {
    printUsage();
    return 2;
  }

  const bool useMic = (args.mic != "none");
  std::optional<banix::wasapi::EndpointInfo> micEp;
  if (useMic) {
    micEp = banix::wasapi::findEndpointByIdOrName(utf8ToWide(args.mic),
                                                  banix::wasapi::EndpointFlow::Capture);
    if (!micEp) {
      std::cerr << "Capture endpoint not found for --mic: " << args.mic << "\n";
      return 1;
    }
  }

  const auto appEp = banix::wasapi::findEndpointByIdOrName(utf8ToWide(args.appEndpoint),
                                                           banix::wasapi::EndpointFlow::Render);
  if (!appEp) {
    std::cerr << "Render endpoint (for loopback) not found for --app-endpoint: "
              << args.appEndpoint << "\n";
    return 1;
  }

  const auto outEp = banix::wasapi::findEndpointByIdOrName(utf8ToWide(args.outEndpoint),
                                                           banix::wasapi::EndpointFlow::Render);
  if (!outEp) {
    std::cerr << "Render endpoint not found for --out: " << args.outEndpoint << "\n";
    return 1;
  }

  banix::wasapi::ComThreadScope com;
  ComPtr<IMMDeviceEnumerator> enumerator;
  HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(enumerator.GetAddressOf()));
  if (FAILED(hr) || !enumerator) {
    std::cerr << "Failed to create IMMDeviceEnumerator (hr=0x" << std::hex << hr << ")\n";
    return 1;
  }

  HANDLE stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!stopEv) return 1;
  gStopEvent = stopEv;
  SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);

  auto closeHandle = [](HANDLE h) {
    if (h) CloseHandle(h);
  };

  // Initialize Output Render stream
  ComPtr<IMMDevice> outDev;
  ComPtr<IAudioClient> outClient;
  ComPtr<IAudioRenderClient> outRender;
  WAVEFORMATEX* outFmt = nullptr;
  UINT32 outBufFrames = 0, outPeriodFrames = 0;
  HANDLE outEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  hr = enumerator->GetDevice(outEp->id.c_str(), &outDev);
  if (SUCCEEDED(hr)) {
    hr = banix::wasapi::InitLowLatencyShared(outDev.Get(), false, outEv, outClient, &outFmt,
                                             outBufFrames, outPeriodFrames);
  }
  if (SUCCEEDED(hr)) {
    hr = outClient->GetService(__uuidof(IAudioRenderClient),
                               reinterpret_cast<void**>(outRender.GetAddressOf()));
  }
  if (FAILED(hr) || !outFmt || !outRender) {
    std::cerr << "Failed to initialize output endpoint '" << wideToUtf8(outEp->friendlyName)
              << "' (hr=0x" << std::hex << hr << ")\n";
    if (outFmt) CoTaskMemFree(outFmt);
    closeHandle(outEv);
    closeHandle(stopEv);
    return 1;
  }

  // Initialize App Loopback stream
  ComPtr<IMMDevice> appDev;
  ComPtr<IAudioClient> appClient;
  ComPtr<IAudioCaptureClient> appCap;
  WAVEFORMATEX* appFmt = nullptr;
  UINT32 appBufFrames = 0, appPeriodFrames = 0;
  HANDLE appEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  hr = enumerator->GetDevice(appEp->id.c_str(), &appDev);
  if (SUCCEEDED(hr)) {
    hr = banix::wasapi::InitLowLatencyShared(appDev.Get(), true, appEv, appClient, &appFmt,
                                             appBufFrames, appPeriodFrames);
  }
  if (SUCCEEDED(hr)) {
    hr = appClient->GetService(__uuidof(IAudioCaptureClient),
                               reinterpret_cast<void**>(appCap.GetAddressOf()));
  }
  if (FAILED(hr) || !appFmt || !appCap) {
    std::cerr << "Failed to initialize loopback endpoint '" << wideToUtf8(appEp->friendlyName)
              << "' (hr=0x" << std::hex << hr << ")\n";
    if (appFmt) CoTaskMemFree(appFmt);
    CoTaskMemFree(outFmt);
    closeHandle(appEv);
    closeHandle(outEv);
    closeHandle(stopEv);
    return 1;
  }

  // Initialize Mic Capture stream (optional if --mic none)
  ComPtr<IMMDevice> micDev;
  ComPtr<IAudioClient> micClient;
  ComPtr<IAudioCaptureClient> micCap;
  WAVEFORMATEX* micFmt = nullptr;
  UINT32 micBufFrames = 0, micPeriodFrames = 0;
  HANDLE micEv = nullptr;

  if (useMic) {
    micEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    hr = enumerator->GetDevice(micEp->id.c_str(), &micDev);
    if (SUCCEEDED(hr)) {
      hr = banix::wasapi::InitLowLatencyShared(micDev.Get(), false, micEv, micClient, &micFmt,
                                               micBufFrames, micPeriodFrames);
    }
    if (SUCCEEDED(hr)) {
      hr = micClient->GetService(__uuidof(IAudioCaptureClient),
                                 reinterpret_cast<void**>(micCap.GetAddressOf()));
    }
    if (FAILED(hr) || !micFmt || !micCap) {
      std::cerr << "Failed to initialize mic endpoint '" << wideToUtf8(micEp->friendlyName)
                << "' (hr=0x" << std::hex << hr << ")\n";
      if (hr == E_ACCESSDENIED) {
        std::cerr << "Microphone access denied (P5). Enable 'Let desktop apps access your "
                     "microphone' in Windows Privacy settings (ms-settings:privacy-microphone).\n";
      }
      if (micFmt) CoTaskMemFree(micFmt);
      CoTaskMemFree(appFmt);
      CoTaskMemFree(outFmt);
      closeHandle(micEv);
      closeHandle(appEv);
      closeHandle(outEv);
      closeHandle(stopEv);
      return 1;
    }
  }

  const double outRate = static_cast<double>(outFmt->nSamplesPerSec);
  const std::uint32_t outCh = outFmt->nChannels;
  const double appRate = static_cast<double>(appFmt->nSamplesPerSec);
  const std::uint32_t appCh = appFmt->nChannels;
  const double micRate = useMic ? static_cast<double>(micFmt->nSamplesPerSec) : outRate;
  const std::uint32_t micCh = useMic ? micFmt->nChannels : 1;

  const double appTarget = std::max<double>(960.0, 2.0 * appPeriodFrames);
  const double micTarget =
      useMic ? std::max<double>(960.0, 2.0 * micPeriodFrames) : 960.0;

  banix::rt::SpscFrameRing micRing(micCh, 16384);
  banix::rt::SpscFrameRing appRing(appCh, 16384);
  micRing.writeSilence(static_cast<std::size_t>(micTarget));
  appRing.writeSilence(static_cast<std::size_t>(appTarget));

  std::unique_ptr<banix::rt::SpscFrameRing> wavTapRing;
  std::atomic<bool> wavStop{false};
  std::thread wavThread;
  if (!args.dumpWav.empty()) {
    wavTapRing = std::make_unique<banix::rt::SpscFrameRing>(outCh, 65536);
    wavThread = std::thread(wavWriterThread, args.dumpWav, std::ref(*wavTapRing), outFmt->nSamplesPerSec,
                            outCh, std::ref(wavStop));
  }

  banix::graph::MixerInputSpec micSpec{useMic ? &micRing : nullptr, micRate, micCh, micTarget, useMic};
  banix::graph::MixerInputSpec appSpec{&appRing, appRate, appCh, appTarget, true};
  const std::size_t maxBlock = std::max<std::size_t>(outBufFrames, 4096);
  banix::graph::M1Mixer mixer(micSpec, appSpec, outRate, outCh, maxBlock, wavTapRing.get());

  if (!mixer.valid()) {
    std::cerr << "Failed to initialize SoxrResampler inside M1Mixer.\n";
    wavStop.store(true);
    if (wavThread.joinable()) wavThread.join();
    if (micFmt) CoTaskMemFree(micFmt);
    CoTaskMemFree(appFmt);
    CoTaskMemFree(outFmt);
    closeHandle(micEv);
    closeHandle(appEv);
    closeHandle(outEv);
    closeHandle(stopEv);
    return 1;
  }

  mixer.setGainDb(0, args.micGainDb);
  mixer.setGainDb(1, args.appGainDb);

  std::cout << "Running banixctl M1:\n"
            << "  Mic : " << (useMic ? wideToUtf8(micEp->friendlyName) : "<none>") << " ("
            << micRate << " Hz, " << micCh << " ch)\n"
            << "  App : " << wideToUtf8(appEp->friendlyName) << " (" << appRate << " Hz, " << appCh
            << " ch loopback)\n"
            << "  Out : " << wideToUtf8(outEp->friendlyName) << " (" << outRate << " Hz, " << outCh
            << " ch, buf=" << outBufFrames << ")\n";

  banix::wasapi::StreamHealth micHealth{}, appHealth{}, outHealth{};
  std::thread micThread;
  if (useMic) {
    micThread = std::thread(banix::wasapi::CaptureLoop, micClient.Get(), micCap.Get(), micEv,
                            stopEv, micCh, std::ref(micRing), std::ref(micHealth));
  }
  std::thread appThread(banix::wasapi::CaptureLoop, appClient.Get(), appCap.Get(), appEv, stopEv,
                        appCh, std::ref(appRing), std::ref(appHealth));
  std::thread outThread(banix::wasapi::RenderLoop, outClient.Get(), outRender.Get(), outEv, stopEv,
                        outBufFrames, &banix::graph::M1Mixer::pullCallback, &mixer,
                        std::ref(outHealth));

  CpuSampler cpu;
  bool micLossLogged = false;
  bool appLossLogged = false;
  const auto startTime = std::chrono::steady_clock::now();

  while (WaitForSingleObject(stopEv, 1000) == WAIT_TIMEOUT) {
    if (useMic && !micLossLogged && micHealth.deviceLost.load(std::memory_order_acquire)) {
      micLossLogged = true;
      mixer.setActive(0, false);
      std::cerr << "\n[supervisor] Mic device lost (hr=0x" << std::hex
                << micHealth.lastHr.load(std::memory_order_relaxed) << std::dec
                << "); continuing with app audio only.\n";
    }
    if (!appLossLogged && appHealth.deviceLost.load(std::memory_order_acquire)) {
      appLossLogged = true;
      mixer.setActive(1, false);
      std::cerr << "\n[supervisor] App loopback device lost (hr=0x" << std::hex
                << appHealth.lastHr.load(std::memory_order_relaxed) << std::dec << ").\n";
    }
    if (outHealth.deviceLost.load(std::memory_order_acquire)) {
      std::cerr << "\n[supervisor] Output device lost (hr=0x" << std::hex
                << outHealth.lastHr.load(std::memory_order_relaxed) << std::dec << "); stopping.\n";
      SetEvent(stopEv);
      break;
    }

    const double cpuPct = cpu.sample();
    std::printf(
        "cpu=%.2f%% out=%.1fdB | mic[fill=%zu drift=%.1fppm ur=%llu or=%llu] | "
        "app[fill=%zu drift=%.1fppm ur=%llu or=%llu]\n",
        cpuPct, linearToDb(mixer.outputPeak()), micRing.sizeFrames(), mixer.driftPpm(0),
        static_cast<unsigned long long>(micRing.underruns() + mixer.resamplerUnderruns(0)),
        static_cast<unsigned long long>(micRing.overruns()), appRing.sizeFrames(),
        mixer.driftPpm(1),
        static_cast<unsigned long long>(appRing.underruns() + mixer.resamplerUnderruns(1)),
        static_cast<unsigned long long>(appRing.overruns()));
    std::fflush(stdout);

    if (args.durationSec > 0) {
      const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::steady_clock::now() - startTime)
                               .count();
      if (elapsed >= args.durationSec) {
        SetEvent(stopEv);
        break;
      }
    }
  }

  SetEvent(stopEv);
  if (outThread.joinable()) outThread.join();
  if (appThread.joinable()) appThread.join();
  if (micThread.joinable()) micThread.join();

  wavStop.store(true, std::memory_order_release);
  if (wavThread.joinable()) wavThread.join();

  SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
  gStopEvent = nullptr;

  if (micFmt) CoTaskMemFree(micFmt);
  CoTaskMemFree(appFmt);
  CoTaskMemFree(outFmt);
  closeHandle(micEv);
  closeHandle(appEv);
  closeHandle(outEv);
  closeHandle(stopEv);

  std::cout << "Stopped cleanly. Total callbacks=" << mixer.callbacks()
            << ", frames=" << mixer.outputFrames() << "\n";
  return outHealth.deviceLost.load() ? 1 : 0;
}

bool isProcessRunning(const wchar_t* exeName) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  bool found = false;
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, exeName) == 0) {
        found = true;
        break;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return found;
}

int cmdDoctor(bool jsonOut) {
  banix::ipc::FileLogger::instance().init("banixctl");
  banix::ipc::FileLogger::instance().info("doctor", "Running banixctl doctor");

  banix::wasapi::ComThreadScope com;
  nlohmann::json report;
  nlohmann::json checks = nlohmann::json::array();

  auto addCheck = [&](const std::string& name, const std::string& status,
                      const std::string& detail) {
    checks.push_back({{"check", name}, {"status", status}, {"detail", detail}});
  };

  // 1. OS Build & Per-app PolicyConfig
  const auto os = banix::wasapi::queryOsBuildInfo();
  const bool loopbackOsOk = banix::wasapi::isProcessLoopbackOsSupported();
  banix::platform::PolicyConfig policyCfg;
  const auto pStat = policyCfg.status();
  addCheck("os_build", "PASS",
           std::to_string(os.major) + "." + std::to_string(os.minor) + "." +
               std::to_string(os.build) + " (process_loopback=" +
               (loopbackOsOk ? "yes" : "no") + ", policy_config=" + pStat.variant + ")");

  // 2. Process loopback probe
  {
    HANDLE plEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const auto pl = banix::wasapi::initProcessLoopback(
        0, banix::wasapi::ProcessLoopbackMode::ExcludeTree, plEv, 48000, 2);
    if (plEv) CloseHandle(plEv);
    if (SUCCEEDED(pl.hr)) {
      addCheck("process_loopback", "PASS",
               "ExcludeTree active bufferFrames=" + std::to_string(pl.bufferFrames));
    } else {
      addCheck("process_loopback", "FAIL", pl.diagnostic);
    }
  }

  // 3. Devices + IAudioClient3 + Mic Privacy + Defaults + APOs
  const auto endpoints = banix::wasapi::enumerateActiveEndpoints();
  ComPtr<IMMDeviceEnumerator> enumerator;
  CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                   __uuidof(IMMDeviceEnumerator),
                   reinterpret_cast<void**>(enumerator.GetAddressOf()));

  nlohmann::json devArr = nlohmann::json::array();
  std::string defaultRenderName = "(none)";
  std::string defaultCaptureName = "(none)";
  std::string micPermStatus = "WARN";
  std::string micPermDetail = "No active capture microphone found";
  int client3Supported = 0;

  bool hasDefaultConsoleCapture = false;
  for (const auto& ep : endpoints) {
    if (ep.flow == banix::wasapi::EndpointFlow::Capture && ep.isDefaultConsole) {
      hasDefaultConsoleCapture = true;
      break;
    }
  }

  for (const auto& ep : endpoints) {
    if (ep.flow == banix::wasapi::EndpointFlow::Render && ep.isDefaultConsole) {
      defaultRenderName = wideToUtf8(ep.friendlyName);
    }
    if (ep.flow == banix::wasapi::EndpointFlow::Capture && ep.isDefaultConsole) {
      defaultCaptureName = wideToUtf8(ep.friendlyName);
    }

    bool hasClient3 = false;
    UINT32 minP = 0, defP = 0;
    HRESULT micHr = S_OK;
    if (enumerator) {
      ComPtr<IMMDevice> dev;
      if (SUCCEEDED(enumerator->GetDevice(ep.id.c_str(), &dev)) && dev) {
        ComPtr<IAudioClient3> c3;
        HRESULT actHr = dev->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr,
                                      reinterpret_cast<void**>(c3.GetAddressOf()));
        if (actHr == E_ACCESSDENIED && ep.flow == banix::wasapi::EndpointFlow::Capture) {
          micHr = actHr;
        }
        if (SUCCEEDED(actHr) && c3) {
          WAVEFORMATEX* fmt = nullptr;
          if (SUCCEEDED(c3->GetMixFormat(&fmt)) && fmt) {
            UINT32 fundP = 0, maxP = 0;
            if (SUCCEEDED(c3->GetSharedModeEnginePeriod(fmt, &defP, &fundP, &minP, &maxP)) &&
                minP > 0) {
              hasClient3 = true;
              ++client3Supported;
            }
            CoTaskMemFree(fmt);
          }
        }
        const bool shouldProbeMic =
            ep.flow == banix::wasapi::EndpointFlow::Capture &&
            (ep.isDefaultConsole ||
             (!hasDefaultConsoleCapture && !ep.isBluetooth && micPermStatus == "WARN"));
        if (shouldProbeMic) {
          struct ProbeState {
            HANDLE done{nullptr};
            std::atomic<HRESULT> hr{E_PENDING};
            explicit ProbeState() : done(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
            ~ProbeState() {
              if (done) CloseHandle(done);
            }
          };
          auto st = std::make_shared<ProbeState>();
          const std::wstring epId = ep.id;
          std::thread probeThread([st, epId]() {
            banix::wasapi::ComThreadScope threadCom;
            ComPtr<IMMDeviceEnumerator> tEnum;
            HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                          __uuidof(IMMDeviceEnumerator),
                                          reinterpret_cast<void**>(tEnum.GetAddressOf()));
            if (SUCCEEDED(hr) && tEnum) {
              ComPtr<IMMDevice> tDev;
              hr = tEnum->GetDevice(epId.c_str(), &tDev);
              if (SUCCEEDED(hr) && tDev) {
                HANDLE tmpEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                ComPtr<IAudioClient> testClient;
                WAVEFORMATEX* testFmt = nullptr;
                UINT32 bF = 0, pF = 0;
                hr = banix::wasapi::InitLowLatencyShared(
                    tDev.Get(), false, tmpEv, testClient, &testFmt, bF, pF);
                if (testFmt) CoTaskMemFree(testFmt);
                if (tmpEv) CloseHandle(tmpEv);
              }
            }
            st->hr.store(hr, std::memory_order_release);
            if (st->done) SetEvent(st->done);
          });

          const bool finished =
              st->done && (WaitForSingleObject(st->done, 300) == WAIT_OBJECT_0);
          if (finished) {
            probeThread.join();
            const HRESULT initHr = st->hr.load(std::memory_order_acquire);
            if (initHr == E_ACCESSDENIED || micHr == E_ACCESSDENIED) {
              micPermStatus = "FAIL";
              micPermDetail = "E_ACCESSDENIED on '" + wideToUtf8(ep.friendlyName) +
                              "' (enable Desktop app mic access in ms-settings:privacy-microphone)";
            } else if (SUCCEEDED(initHr)) {
              micPermStatus = "PASS";
              micPermDetail = "Capture allowed on '" + wideToUtf8(ep.friendlyName) + "'";
            } else {
              micPermStatus = "WARN";
              char buf[64];
              std::snprintf(buf, sizeof(buf), "hr=0x%08X on '%s'",
                            static_cast<unsigned>(initHr), wideToUtf8(ep.friendlyName).c_str());
              micPermDetail = buf;
            }
          } else {
            // Do not block diagnostics forever if Windows Audio/privacy consent stalls.
            probeThread.detach();
            if (micHr == E_ACCESSDENIED) {
              micPermStatus = "FAIL";
              micPermDetail = "E_ACCESSDENIED on '" + wideToUtf8(ep.friendlyName) +
                              "' (enable Desktop app mic access in ms-settings:privacy-microphone)";
            } else {
              micPermStatus = "WARN";
              micPermDetail = "Capture probe timed out after 300ms on '" +
                              wideToUtf8(ep.friendlyName) +
                              "' (Windows mic privacy or driver init stalled)";
            }
          }
        }
      }
    }

    devArr.push_back({
        {"name", wideToUtf8(ep.friendlyName)},
        {"id", wideToUtf8(ep.id)},
        {"flow", ep.flow == banix::wasapi::EndpointFlow::Render ? "render" : "capture"},
        {"rate", ep.mixFormat.sampleRate},
        {"channels", ep.mixFormat.channels},
        {"iaudioclient3", hasClient3},
        {"min_period_frames", minP},
        {"default_period_frames", defP},
        {"enhancements_on", ep.enhancementsActive()},
        {"default_console", ep.isDefaultConsole},
    });
  }

  addCheck("iaudioclient3", client3Supported > 0 ? "PASS" : "WARN",
           std::to_string(client3Supported) + "/" + std::to_string(endpoints.size()) +
               " endpoints expose IAudioClient3 low-latency period");
  addCheck("mic_permission", micPermStatus, micPermDetail);
  addCheck("default_devices", endpoints.empty() ? "FAIL" : "PASS",
           "render='" + defaultRenderName + "' capture='" + defaultCaptureName + "'");

  // 4. Virtual cable / Banix driver detection
  const auto cables = banix::wasapi::resolveDriverCables(endpoints);
  addCheck("virtual_cable",
           cables.hasVirtualMicOutput() ? "PASS" : "WARN",
           cables.summary);

  // 5. EcoQoS opt-out
  const bool ecoDisabled = banix::platform::disableEcoQos();
  addCheck("eco_qos", ecoDisabled ? "PASS" : "WARN",
           ecoDisabled ? "ProcessPowerThrottling disabled + ABOVE_NORMAL_PRIORITY_CLASS"
                       : "SetProcessInformation(ProcessPowerThrottling) rejected");

  // 6. Daemon running + Pipe + SHM + Version match
  const bool daemonRunning = isProcessRunning(L"banixd.exe");
  addCheck("daemon_running", daemonRunning ? "PASS" : "FAIL",
           daemonRunning ? "banixd.exe process active" : "banixd.exe is NOT running");

  nlohmann::json pingResp;
  const bool pipeOk = banix::ipc::PipeServer::sendRequest(
      BANIX_PIPE_DEFAULT_NAME, {{"v", banix::ipc::kProtocolVersion}, {"id", "doc"}, {"cmd", "Ping"}},
      pingResp, 400);
  std::uint32_t daemonProtoVer = 0;
  if (pipeOk && pingResp.value("ok", false)) {
    daemonProtoVer = pingResp["data"].value("protocol_version", 0u);
    addCheck("pipe_reachable", "PASS",
             "\\\\.\\pipe\\banix-control responded (protocol v" + std::to_string(daemonProtoVer) + ")");
  } else {
    addCheck("pipe_reachable", "FAIL", "Cannot connect to \\\\.\\pipe\\banix-control");
  }

  banix::ipc::ShmMetersReader shm(BANIX_SHM_DEFAULT_NAME);
  BanixShmMeters shmData{};
  const bool shmOpened = shm.open() && shm.read(shmData);
  if (shmOpened) {
    addCheck("shm_present", "PASS",
             "Local\\banix-meters seq=" + std::to_string(shmData.seq) + " callbacks=" +
                 std::to_string(shmData.callbacks) + " xruns=" + std::to_string(shmData.xruns));
  } else {
    addCheck("shm_present", "FAIL", "Local\\banix-meters absent or version mismatch");
  }

  const bool verMatch =
      pipeOk && shmOpened && (daemonProtoVer == banix::ipc::kProtocolVersion) &&
      (shmData.version == BANIX_SHM_VERSION);
  addCheck("version_match", verMatch ? "PASS" : "FAIL",
           "expected proto v" + std::to_string(banix::ipc::kProtocolVersion) + " / shm v" +
               std::to_string(BANIX_SHM_VERSION));

  report["checks"] = checks;
  report["devices"] = devArr;
  report["log_dir"] = banix::ipc::FileLogger::defaultLogsDir().string();

  if (jsonOut) {
    std::cout << report.dump(2) << "\n";
  } else {
    std::cout << "=== Banix Doctor Report ===\n";
    for (const auto& c : checks) {
      std::cout << "[" << c["status"].get<std::string>() << "] " << c["check"].get<std::string>()
                << ": " << c["detail"].get<std::string>() << "\n";
    }
    std::cout << "\nAudio Endpoints (" << devArr.size() << "):\n";
    for (const auto& d : devArr) {
      std::cout << "  - [" << d["flow"].get<std::string>() << "] " << d["name"].get<std::string>()
                << " (" << d["rate"].get<std::uint32_t>() << " Hz, "
                << d["channels"].get<std::uint16_t>() << " ch, client3="
                << (d["iaudioclient3"].get<bool>()
                        ? (std::to_string(d["min_period_frames"].get<std::uint32_t>()) + "f")
                        : "no")
                << ", APO=" << (d["enhancements_on"].get<bool>() ? "ON" : "off") << ")\n";
    }
    std::cout << "Logs Dir: " << banix::ipc::FileLogger::defaultLogsDir().string() << "\n";
  }

  bool anyHardFail = false;
  for (const auto& c : checks) {
    const auto& n = c["check"].get<std::string>();
    if ((n == "os_build" || n == "default_devices") && c["status"] == "FAIL") {
      anyHardFail = true;
    }
  }
  return anyHardFail ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    printUsage();
    return 2;
  }

  const std::string cmd = argv[1];
  if (cmd == "doctor") {
    bool jsonOut = (argc >= 3 && std::string(argv[2]) == "--json");
    return cmdDoctor(jsonOut);
  }
  if (cmd == "list-devices") {
    return cmdListDevices();
  }
  if (cmd == "run") {
    RunArgs args{};
    for (int i = 2; i < argc; ++i) {
      const std::string flag = argv[i];
      auto nextVal = [&](std::string& dst) -> bool {
        if (i + 1 >= argc) return false;
        dst = argv[++i];
        return true;
      };
      if (flag == "--mic") {
        if (!nextVal(args.mic)) return 2;
      } else if (flag == "--app-endpoint") {
        if (!nextVal(args.appEndpoint)) return 2;
      } else if (flag == "--out") {
        if (!nextVal(args.outEndpoint)) return 2;
      } else if (flag == "--mic-gain-db") {
        std::string v;
        if (!nextVal(v)) return 2;
        args.micGainDb = std::stof(v);
      } else if (flag == "--app-gain-db") {
        std::string v;
        if (!nextVal(v)) return 2;
        args.appGainDb = std::stof(v);
      } else if (flag == "--duration-sec") {
        std::string v;
        if (!nextVal(v)) return 2;
        args.durationSec = std::stoi(v);
      } else if (flag == "--dump-wav") {
        if (!nextVal(args.dumpWav)) return 2;
      } else {
        std::cerr << "Unknown option: " << flag << "\n";
        printUsage();
        return 2;
      }
    }
    return cmdRun(args);
  }

  printUsage();
  return 2;
}
