#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace banix::platform {

// Disables Windows 11 EcoQoS throttling for the current process (Pitfall P8).
bool disableEcoQos() noexcept;

enum class SupervisorEventKind : std::uint8_t {
  DeviceAdded = 0,
  DeviceRemoved,
  DeviceStateChanged,
  DefaultDeviceChanged,
  StreamDeviceLost,
  PowerResume,
};

enum class SupervisorDataFlow : std::uint8_t {
  All = 0,
  Render,
  Capture,
};

enum class SupervisorRole : std::uint8_t {
  Console = 0,
  Multimedia,
  Communications,
};

struct SupervisorEvent {
  SupervisorEventKind kind{SupervisorEventKind::DeviceStateChanged};
  std::wstring deviceId;
  SupervisorDataFlow flow{SupervisorDataFlow::All};
  SupervisorRole role{SupervisorRole::Console};
};

// Monitors IMMDeviceEnumerator notifications (Pitfall P4), power suspend/resume (Pitfall P8),
// and stream device-loss signals, coalescing them onto a non-RT supervisor thread.
class Supervisor {
public:
  using EventCallback = std::function<void(const SupervisorEvent&)>;

  Supervisor();
  ~Supervisor();

  Supervisor(const Supervisor&) = delete;
  Supervisor& operator=(const Supervisor&) = delete;

  bool start(EventCallback onEvent);
  void stop();

  // Safe to call from any thread (e.g. when polling StreamHealth::deviceLost).
  void notifyStreamLost(const std::wstring& deviceId = {});

  // Test helper: injects a synthetic SupervisorEvent onto the coalesce queue.
  void notifyEventForTest(const SupervisorEvent& ev);

  std::uint64_t eventCount() const noexcept { return eventCount_.load(std::memory_order_relaxed); }

private:
  struct Impl;
  Impl* impl_{nullptr};
  std::atomic<std::uint64_t> eventCount_{0};
};

}  // namespace banix::platform
