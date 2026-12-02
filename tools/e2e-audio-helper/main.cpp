#include "banix/ipc/pipe_server.hpp"
#include "banix/ipc/protocol.hpp"
#include "banix/ipc/shm_meters.hpp"
#include "banix/platform/default_device_guard.hpp"
#include "banix/rt/spsc_ring.hpp"
#include "banix/wasapi/device_enum.hpp"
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
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
constexpr double kTwoPi = 2.0 * 3.14159265358979323846;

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

struct ToneState {
  double phase{0.0};
  double dPhase{0.0};
  float amp{0.0316f};  // ~ -30 dBFS
  std::uint32_t channels{2};
  bool chirp{false};
  double sampleRate{48000.0};
  std::uint64_t sampleIdx{0};
  double durationSec{2.0};
};

void pullSine(void* ctx, float* out, std::uint32_t frames) noexcept {
  auto* st = static_cast<ToneState*>(ctx);
  for (std::uint32_t f = 0; f < frames; ++f) {
    float v = 0.0f;
    if (st->chirp) {
      const double t = std::fmod(static_cast<double>(st->sampleIdx) / st->sampleRate,
                                 std::max(0.5, st->durationSec));
      const double freq = 200.0 * std::pow(4000.0 / 200.0, t / std::max(0.5, st->durationSec));
      st->phase += kTwoPi * freq / st->sampleRate;
      if (st->phase >= kTwoPi) st->phase -= kTwoPi;
      v = st->amp * static_cast<float>(std::sin(st->phase));
      ++st->sampleIdx;
    } else {
      v = st->amp * static_cast<float>(std::sin(st->phase));
      st->phase += st->dPhase;
      if (st->phase >= kTwoPi) st->phase -= kTwoPi;
    }
    for (std::uint32_t c = 0; c < st->channels; ++c) {
      out[f * st->channels + c] = v;
    }
  }
}

struct WavHeaderF32 {
  char riff[4] = {'R', 'I', 'F', 'F'};
  std::uint32_t riffSize = 0;
  char wave[4] = {'W', 'A', 'V', 'E'};
  char fmt[4] = {'f', 'm', 't', ' '};
  std::uint32_t fmtSize = 16;
  std::uint16_t format = 3;
  std::uint16_t channels = 2;
  std::uint32_t sampleRate = 48000;
  std::uint32_t byteRate = 0;
  std::uint16_t blockAlign = 0;
  std::uint16_t bitsPerSample = 32;
  char data[4] = {'d', 'a', 't', 'a'};
  std::uint32_t dataSize = 0;
};

int cmdPlay(const std::string& epQuery, double freq, float amp, int durationSec, bool chirp = false) {
  banix::wasapi::ComThreadScope com;
  const auto ep = banix::wasapi::findEndpointByIdOrName(utf8ToWide(epQuery),
                                                        banix::wasapi::EndpointFlow::Render);
  if (!ep) {
    std::cerr << "Render endpoint not found: " << epQuery << "\n";
    return 1;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                   __uuidof(IMMDeviceEnumerator),
                   reinterpret_cast<void**>(enumerator.GetAddressOf()));
  ComPtr<IMMDevice> dev;
  if (!enumerator || FAILED(enumerator->GetDevice(ep->id.c_str(), &dev)) || !dev) {
    return 1;
  }

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  ComPtr<IAudioClient> client;
  WAVEFORMATEX* mixFmt = nullptr;
  UINT32 bufFrames = 0, periodFrames = 0;
  HRESULT hr = banix::wasapi::InitLowLatencyShared(dev.Get(), false, ev, client, &mixFmt,
                                                   bufFrames, periodFrames);
  if (FAILED(hr) || !mixFmt) {
    std::cerr << "play InitLowLatencyShared failed hr=0x" << std::hex << hr << " ep=" << epQuery
              << "\n";
    return 1;
  }
  ComPtr<IAudioRenderClient> render;
  hr = client->GetService(__uuidof(IAudioRenderClient),
                          reinterpret_cast<void**>(render.GetAddressOf()));
  if (FAILED(hr)) {
    std::cerr << "play GetService failed hr=0x" << std::hex << hr << "\n";
    CoTaskMemFree(mixFmt);
    return 1;
  }

  ToneState st;
  st.channels = mixFmt->nChannels;
  st.amp = std::min(amp, 0.25f);  // Host safety cap: never play louder than -12 dBFS
  st.sampleRate = static_cast<double>(mixFmt->nSamplesPerSec);
  st.dPhase = kTwoPi * freq / st.sampleRate;
  st.chirp = chirp;
  st.durationSec = static_cast<double>(std::max(1, durationSec));
  CoTaskMemFree(mixFmt);

  banix::wasapi::StreamHealth health;
  std::thread t([&]() {
    banix::wasapi::RenderLoop(client.Get(), render.Get(), ev, stop, bufFrames, &pullSine, &st,
                              health);
  });

  std::this_thread::sleep_for(std::chrono::seconds(durationSec));
  SetEvent(stop);
  t.join();
  CloseHandle(ev);
  CloseHandle(stop);
  return 0;
}

int cmdRecordLoopback(const std::string& epQuery, const std::string& wavPath, int durationSec) {
  banix::wasapi::ComThreadScope com;
  const auto ep = banix::wasapi::findEndpointByIdOrName(utf8ToWide(epQuery),
                                                        banix::wasapi::EndpointFlow::Render);
  if (!ep) {
    std::cerr << "Render endpoint not found: " << epQuery << "\n";
    return 1;
  }

  ComPtr<IMMDeviceEnumerator> enumerator;
  CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                   __uuidof(IMMDeviceEnumerator),
                   reinterpret_cast<void**>(enumerator.GetAddressOf()));
  ComPtr<IMMDevice> dev;
  if (!enumerator || FAILED(enumerator->GetDevice(ep->id.c_str(), &dev)) || !dev) {
    return 1;
  }

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  ComPtr<IAudioClient> client;
  WAVEFORMATEX* mixFmt = nullptr;
  UINT32 bufFrames = 0, periodFrames = 0;
  HRESULT hr = banix::wasapi::InitLowLatencyShared(dev.Get(), true, ev, client, &mixFmt, bufFrames,
                                                   periodFrames);
  if (FAILED(hr) || !mixFmt) {
    std::cerr << "record InitLowLatencyShared failed hr=0x" << std::hex << hr << " ep=" << epQuery
              << "\n";
    return 1;
  }
  ComPtr<IAudioCaptureClient> cap;
  hr = client->GetService(__uuidof(IAudioCaptureClient),
                          reinterpret_cast<void**>(cap.GetAddressOf()));
  if (FAILED(hr)) {
    std::cerr << "record GetService failed hr=0x" << std::hex << hr << "\n";
    CoTaskMemFree(mixFmt);
    return 1;
  }

  const std::uint32_t rate = mixFmt->nSamplesPerSec;
  const std::uint16_t ch = mixFmt->nChannels;
  CoTaskMemFree(mixFmt);

  banix::rt::SpscFrameRing ring(ch, rate * 4);
  banix::wasapi::StreamHealth health;
  std::thread t([&]() {
    banix::wasapi::CaptureLoop(client.Get(), cap.Get(), ev, stop, ch, ring, health);
  });

  std::ofstream ofs(wavPath, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    SetEvent(stop);
    t.join();
    return 1;
  }
  WavHeaderF32 hdr{};
  hdr.sampleRate = rate;
  hdr.channels = ch;
  hdr.blockAlign = ch * sizeof(float);
  hdr.byteRate = rate * hdr.blockAlign;
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

  std::vector<float> buf(4096 * ch);
  std::uint64_t bytesWritten = 0;
  const auto endAt = std::chrono::steady_clock::now() + std::chrono::seconds(durationSec);
  while (std::chrono::steady_clock::now() < endAt) {
    const std::size_t got = ring.read(buf.data(), 4096);
    if (got > 0) {
      const std::size_t b = got * ch * sizeof(float);
      ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(b));
      bytesWritten += b;
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  SetEvent(stop);
  t.join();
  for (;;) {
    const std::size_t got = ring.read(buf.data(), 4096);
    if (got == 0) break;
    const std::size_t b = got * ch * sizeof(float);
    ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(b));
    bytesWritten += b;
  }

  hdr.dataSize = static_cast<std::uint32_t>(
      std::min<std::uint64_t>(bytesWritten, 0xFFFFFFFFu - sizeof(WavHeaderF32)));
  hdr.riffSize = hdr.dataSize + sizeof(WavHeaderF32) - 8;
  ofs.seekp(0, std::ios::beg);
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

  CloseHandle(ev);
  CloseHandle(stop);
  return 0;
}

double goertzelMag(const std::vector<float>& mono, std::uint32_t sr, double freqHz) {
  if (mono.empty()) return 0.0;
  // Scan small +/- 2 Hz window (0.25 Hz step) to handle +/- 200 ppm real hardware clock drift.
  double best = 0.0;
  for (int step = -8; step <= 8; ++step) {
    const double f = freqHz + static_cast<double>(step) * 0.25;
    const double w = kTwoPi * f / static_cast<double>(sr);
    const double coeff = 2.0 * std::cos(w);
    double q0 = 0.0, q1 = 0.0, q2 = 0.0;
    for (float x : mono) {
      q0 = coeff * q1 - q2 + static_cast<double>(x);
      q2 = q1;
      q1 = q0;
    }
    const double power = q1 * q1 + q2 * q2 - coeff * q1 * q2;
    const double mag = 2.0 * std::sqrt(std::max(0.0, power)) / static_cast<double>(mono.size());
    best = std::max(best, mag);
  }
  return best;
}

int cmdAnalyzeWav(const std::string& path, double freqA, double freqB) {
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs) return 1;
  WavHeaderF32 hdr{};
  ifs.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
  if (!ifs || hdr.channels == 0 || hdr.sampleRate == 0) return 1;

  const std::size_t numFloats = hdr.dataSize / sizeof(float);
  std::vector<float> interleaved(numFloats);
  ifs.read(reinterpret_cast<char*>(interleaved.data()),
           static_cast<std::streamsize>(numFloats * sizeof(float)));

  const std::size_t frames = interleaved.size() / hdr.channels;
  // Skip first 0.5 s startup transient, analyze middle window up to 4 s
  const std::size_t startFrame = std::min(frames, static_cast<std::size_t>(hdr.sampleRate / 2));
  const std::size_t maxWindow = std::min(frames - startFrame, static_cast<std::size_t>(hdr.sampleRate * 4));
  std::vector<float> mono;
  mono.reserve(maxWindow);
  double sumSq = 0.0;
  float peak = 0.0f;
  for (std::size_t f = startFrame; f < startFrame + maxWindow; ++f) {
    const float v = interleaved[f * hdr.channels];
    mono.push_back(v);
    peak = std::max(peak, std::abs(v));
    sumSq += static_cast<double>(v) * static_cast<double>(v);
  }
  const double rms = mono.empty() ? 0.0 : std::sqrt(sumSq / static_cast<double>(mono.size()));
  const double rmsDb = rms > 1e-7 ? 20.0 * std::log10(rms) : -140.0;
  const double magA = goertzelMag(mono, hdr.sampleRate, freqA);
  const double magB = goertzelMag(mono, hdr.sampleRate, freqB);
  const nlohmann::json res{
      {"sample_rate", hdr.sampleRate},
      {"channels", hdr.channels},
      {"frames", frames},
      {"peak", peak},
      {"rms", rms},
      {"rms_dbfs", rmsDb},
      {"freq_a_hz", freqA},
      {"mag_a", magA},
      {"freq_b_hz", freqB},
      {"mag_b", magB},
  };
  std::cout << res.dump() << "\n";
  return 0;
}

int cmdDefaults() {
  banix::platform::Win32DefaultDeviceBackend b;
  std::wstring rCons, rComm, cCons, cComm;
  b.getDefaultRenderEndpoint(banix::platform::AudioRole::Console, rCons);
  b.getDefaultRenderEndpoint(banix::platform::AudioRole::Communications, rComm);

  banix::wasapi::ComThreadScope com;
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                 __uuidof(IMMDeviceEnumerator),
                                 reinterpret_cast<void**>(enumerator.GetAddressOf()))) &&
      enumerator) {
    auto getCap = [&](ERole role, std::wstring& out) {
      ComPtr<IMMDevice> d;
      if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, role, &d)) && d) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(d->GetId(&id)) && id) {
          out = id;
          CoTaskMemFree(id);
        }
      }
    };
    getCap(eConsole, cCons);
    getCap(eCommunications, cComm);
  }
  nlohmann::json j{
      {"render_console", wideToUtf8(rCons)},
      {"render_comm", wideToUtf8(rComm)},
      {"capture_console", wideToUtf8(cCons)},
      {"capture_comm", wideToUtf8(cComm)},
  };
  std::cout << j.dump() << "\n";
  return 0;
}

int cmdIpc(const std::string& jsonArg, const std::wstring& pipeName) {
  std::string payloadStr = jsonArg;
  if (jsonArg == "-") {
    std::string line, all;
    while (std::getline(std::cin, line)) {
      all += line;
    }
    payloadStr = std::move(all);
  }
  auto req = nlohmann::json::parse(payloadStr, nullptr, false);
  if (req.is_discarded() || !req.is_object()) {
    std::cerr << "Invalid JSON arg\n";
    return 2;
  }
  if (!req.contains("v")) req["v"] = 1;
  if (!req.contains("id")) req["id"] = "e2e";
  nlohmann::json resp;
  if (!banix::ipc::PipeServer::sendRequest(pipeName, req, resp, 2000)) {
    std::cerr << "Pipe request failed\n";
    return 1;
  }
  std::cout << resp.dump() << "\n";
  return resp.value("ok", false) ? 0 : 1;
}

int cmdShm(const std::wstring& shmName) {
  banix::ipc::ShmMetersReader r(shmName);
  BanixShmMeters m{};
  if (!r.open() || !r.read(m)) {
    std::cerr << "SHM open/read failed\n";
    return 1;
  }
  nlohmann::json sp = nlohmann::json::array(), bp = nlohmann::json::array();
  for (std::uint32_t i = 0; i < BANIX_SHM_MAX_SOURCES; ++i) sp.push_back(m.sourcePeak[i]);
  for (std::uint32_t i = 0; i < BANIX_SHM_MAX_BUSES; ++i) bp.push_back(m.busPeak[i]);
  nlohmann::json j{
      {"seq", m.seq},
      {"callbacks", m.callbacks},
      {"total_frames", m.totalFrames},
      {"xruns", m.xruns},
      {"source_peak", sp},
      {"bus_peak", bp},
  };
  std::cout << j.dump() << "\n";
  return 0;
}

int cmdVol(const std::string& epQuery) {
  banix::wasapi::ComThreadScope com;
  const auto ep = banix::wasapi::findEndpointByIdOrName(utf8ToWide(epQuery),
                                                        banix::wasapi::EndpointFlow::Render);
  if (!ep) return 1;
  ComPtr<IMMDeviceEnumerator> enumerator;
  CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                   __uuidof(IMMDeviceEnumerator),
                   reinterpret_cast<void**>(enumerator.GetAddressOf()));
  ComPtr<IMMDevice> dev;
  if (!enumerator || FAILED(enumerator->GetDevice(ep->id.c_str(), &dev)) || !dev) return 1;
  ComPtr<IAudioEndpointVolume> vol;
  if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                           reinterpret_cast<void**>(vol.GetAddressOf()))) ||
      !vol) {
    return 1;
  }
  BOOL muted = FALSE;
  float scalar = 0.0f;
  vol->GetMute(&muted);
  vol->GetMasterVolumeLevelScalar(&scalar);
  std::cout << nlohmann::json{{"name", wideToUtf8(ep->friendlyName)},
                              {"muted", muted != FALSE},
                              {"scalar", scalar}}
                   .dump()
            << "\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string cmd = argv[1];
  if (cmd == "defaults") return cmdDefaults();
  if (cmd == "shm") return cmdShm(BANIX_SHM_DEFAULT_NAME);
  if (cmd == "vol" && argc >= 3) return cmdVol(argv[2]);
  if (cmd == "ipc" && argc >= 3) {
    std::wstring pipe = BANIX_PIPE_DEFAULT_NAME;
    if (argc >= 5 && std::string(argv[3]) == "--pipe") pipe = utf8ToWide(argv[4]);
    return cmdIpc(argv[2], pipe);
  }
  if (cmd == "play" && argc >= 6) {
    std::string out = argv[2];
    double freq = std::stod(argv[3]);
    float amp = std::stof(argv[4]);
    int dur = std::stoi(argv[5]);
    return cmdPlay(out, freq, amp, dur);
  }
  if (cmd == "play-chirp" && argc >= 5) {
    return cmdPlay(argv[2], 200.0, std::stof(argv[4]), std::stoi(argv[3]), true);
  }
  if (cmd == "record" && argc >= 5) {
    return cmdRecordLoopback(argv[2], argv[3], std::stoi(argv[4]));
  }
  if (cmd == "analyze" && argc >= 5) {
    return cmdAnalyzeWav(argv[2], std::stod(argv[3]), std::stod(argv[4]));
  }
  return 2;
}
