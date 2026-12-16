#include "banix/platform/supervisor.hpp"

#include <mmdeviceapi.h>
#include <powrprof.h>
#include <wrl/client.h>

#include <deque>
#include <mutex>

#if defined(_MSC_VER)
#  pragma comment(lib, "powrprof.lib")
#endif

namespace banix::platform {
namespace {

using Microsoft::WRL::ComPtr;

class NotificationClient final : public IMMNotificationClient {
public:
  using PushFn = std::function<void(SupervisorEvent)>;

  explicit NotificationClient(PushFn pushFn) : pushFn_(std::move(pushFn)) {}
  virtual ~NotificationClient() = default;

  ULONG STDMETHODCALLTYPE AddRef() override {
    return InterlockedIncrement(&refCount_);
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG rc = InterlockedDecrement(&refCount_);
    if (rc == 0) {
      delete this;
    }
    return rc;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
      *ppvObject = static_cast<IMMNotificationClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD /*dwNewState*/) override {
    if (pushFn_) {
      pushFn_(SupervisorEvent{SupervisorEventKind::DeviceStateChanged,
                              pwstrDeviceId ? pwstrDeviceId : L""});
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
    if (pushFn_) {
      pushFn_(SupervisorEvent{SupervisorEventKind::DeviceAdded,
                              pwstrDeviceId ? pwstrDeviceId : L""});
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
    if (pushFn_) {
      pushFn_(SupervisorEvent{SupervisorEventKind::DeviceRemoved,
                              pwstrDeviceId ? pwstrDeviceId : L""});
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role,
                                                   LPCWSTR pwstrDefaultDeviceId) override {
    if (pushFn_) {
      SupervisorDataFlow mappedFlow = SupervisorDataFlow::All;
      if (flow == eRender) mappedFlow = SupervisorDataFlow::Render;
      else if (flow == eCapture) mappedFlow = SupervisorDataFlow::Capture;

      SupervisorRole mappedRole = SupervisorRole::Console;
      if (role == eMultimedia) mappedRole = SupervisorRole::Multimedia;
      else if (role == eCommunications) mappedRole = SupervisorRole::Communications;

      pushFn_(SupervisorEvent{SupervisorEventKind::DefaultDeviceChanged,
                              pwstrDefaultDeviceId ? pwstrDefaultDeviceId : L"", mappedFlow,
                              mappedRole});
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR /*pwstrDeviceId*/,
                                                   const PROPERTYKEY /*key*/) override {
    return S_OK;
  }

private:
  ULONG refCount_{1};
  PushFn pushFn_;
};

}  // namespace

bool disableEcoQos() noexcept {
  PROCESS_POWER_THROTTLING_STATE throttling{};
  throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  throttling.StateMask = 0;  // Explicitly disable EcoQoS throttling

  const BOOL okThrottle = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling,
                                                &throttling, sizeof(throttling));
  SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
  return okThrottle != FALSE;
}

struct Supervisor::Impl {
  EventCallback callback;
  std::atomic<std::uint64_t>* countPtr{nullptr};
  HANDLE wakeEvent{nullptr};
  HANDLE stopEvent{nullptr};
  std::thread worker;

  std::mutex queueMutex;
  std::deque<SupervisorEvent> queue;

  HPOWERNOTIFY powerNotify{nullptr};
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<NotificationClient> notifyClient;

  static ULONG CALLBACK powerCallback(PVOID context, ULONG type, PVOID /*setting*/) {
    auto* self = static_cast<Impl*>(context);
    if (self && (type == PBT_APMRESUMEAUTOMATIC || type == PBT_APMRESUMESUSPEND)) {
      self->pushEvent(SupervisorEvent{SupervisorEventKind::PowerResume, L""});
    }
    return 0;
  }

  void pushEvent(SupervisorEvent ev) {
    {
      std::lock_guard<std::mutex> lock(queueMutex);
      queue.push_back(std::move(ev));
    }
    if (countPtr) {
      countPtr->fetch_add(1, std::memory_order_relaxed);
    }
    if (wakeEvent) {
      SetEvent(wakeEvent);
    }
  }

  void run() {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(enumerator.GetAddressOf()))) &&
        enumerator) {
      notifyClient.Attach(new NotificationClient([this](SupervisorEvent ev) {
        pushEvent(std::move(ev));
      }));
      enumerator->RegisterEndpointNotificationCallback(notifyClient.Get());
    }

    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS params{};
    params.Callback = &Impl::powerCallback;
    params.Context = this;
    PowerRegisterSuspendResumeNotification(DEVICE_NOTIFY_CALLBACK, &params, &powerNotify);

    HANDLE waits[2] = {wakeEvent, stopEvent};
    for (;;) {
      const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
      if (w == WAIT_OBJECT_0 + 1 || w == WAIT_FAILED) {
        break;
      }

      // Coalesce bursty PnP events with a short 100 ms debounce unless stopping
      if (WaitForSingleObject(stopEvent, 100) == WAIT_OBJECT_0) {
        break;
      }

      std::deque<SupervisorEvent> batch;
      {
        std::lock_guard<std::mutex> lock(queueMutex);
        batch.swap(queue);
      }
      // Deduplicate identical consecutive events within a coalesced PnP burst.
      std::deque<SupervisorEvent> deduped;
      for (auto& ev : batch) {
        if (!deduped.empty()) {
          const auto& prev = deduped.back();
          if (prev.kind == ev.kind && prev.deviceId == ev.deviceId && prev.flow == ev.flow &&
              prev.role == ev.role) {
            continue;
          }
        }
        deduped.push_back(std::move(ev));
      }
      for (const auto& ev : deduped) {
        if (callback) {
          callback(ev);
        }
      }
    }

    if (powerNotify) {
      PowerUnregisterSuspendResumeNotification(powerNotify);
      powerNotify = nullptr;
    }
    if (enumerator && notifyClient) {
      enumerator->UnregisterEndpointNotificationCallback(notifyClient.Get());
    }
    notifyClient.Reset();
    enumerator.Reset();

    if (SUCCEEDED(hrCom)) {
      CoUninitialize();
    }
  }
};

Supervisor::Supervisor() = default;

Supervisor::~Supervisor() { stop(); }

bool Supervisor::start(EventCallback onEvent) {
  if (impl_) {
    return false;
  }
  auto* impl = new Impl();
  impl->callback = std::move(onEvent);
  impl->countPtr = &eventCount_;
  impl->wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  impl->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!impl->wakeEvent || !impl->stopEvent) {
    if (impl->wakeEvent) CloseHandle(impl->wakeEvent);
    if (impl->stopEvent) CloseHandle(impl->stopEvent);
    delete impl;
    return false;
  }
  impl_ = impl;
  impl_->worker = std::thread([impl]() { impl->run(); });
  return true;
}

void Supervisor::stop() {
  if (!impl_) return;
  if (impl_->stopEvent) {
    SetEvent(impl_->stopEvent);
  }
  if (impl_->worker.joinable()) {
    impl_->worker.join();
  }
  if (impl_->wakeEvent) CloseHandle(impl_->wakeEvent);
  if (impl_->stopEvent) CloseHandle(impl_->stopEvent);
  delete impl_;
  impl_ = nullptr;
}

void Supervisor::notifyStreamLost(const std::wstring& deviceId) {
  if (impl_) {
    impl_->pushEvent(SupervisorEvent{SupervisorEventKind::StreamDeviceLost, deviceId});
  }
}

void Supervisor::notifyEventForTest(const SupervisorEvent& ev) {
  if (impl_) {
    impl_->pushEvent(ev);
  }
}

}  // namespace banix::platform
