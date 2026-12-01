#include "banix/wasapi/process_loopback.hpp"
#include "banix/wasapi/streams.hpp"

#include <cstdio>

int main() {
  banix::wasapi::ComThreadScope com;
  const auto os = banix::wasapi::queryOsBuildInfo();
  std::printf("OS version: %u.%u.%u (process_loopback_supported=%s)\n", os.major, os.minor,
              os.build, banix::wasapi::isProcessLoopbackOsSupported() ? "yes" : "no");

  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!ev) {
    std::printf("CreateEventW failed\n");
    return 1;
  }

  const auto res = banix::wasapi::initProcessLoopback(
      GetCurrentProcessId(), banix::wasapi::ProcessLoopbackMode::ExcludeTree, ev, 48000, 2);
  std::printf("initProcessLoopback(ExcludeTree self pid=%lu): hr=0x%08lX bufFrames=%u diag=%s\n",
              static_cast<unsigned long>(GetCurrentProcessId()), static_cast<unsigned long>(res.hr),
              res.bufferFrames, res.diagnostic.c_str());

  if (SUCCEEDED(res.hr) && res.client) {
    const HRESULT hrStart = res.client->Start();
    std::printf("  client->Start(): hr=0x%08lX\n", static_cast<unsigned long>(hrStart));
    if (SUCCEEDED(hrStart)) {
      const DWORD w = WaitForSingleObject(ev, 50);
      std::printf("  WaitForSingleObject(50ms): %lu (expected TIMEOUT when silent, P3)\n",
                  static_cast<unsigned long>(w));
      res.client->Stop();
    }
  }

  CloseHandle(ev);
  return SUCCEEDED(res.hr) ? 0 : 1;
}
