#include "banix/ipc/pipe_server.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#if defined(_MSC_VER)
#  pragma comment(lib, "advapi32.lib")
#endif

namespace banix::ipc {
namespace {

bool readExactOverlapped(HANDLE pipe, HANDLE stopEv, void* dst, std::size_t bytes) {
  std::size_t off = 0;
  HANDLE ovEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ovEv) return false;

  while (off < bytes) {
    ResetEvent(ovEv);
    OVERLAPPED ov{};
    ov.hEvent = ovEv;
    DWORD readBytes = 0;
    const BOOL ok = ReadFile(pipe, static_cast<std::uint8_t*>(dst) + off,
                             static_cast<DWORD>(bytes - off), &readBytes, &ov);
    if (!ok) {
      const DWORD err = GetLastError();
      if (err != ERROR_IO_PENDING) {
        CloseHandle(ovEv);
        return false;
      }
      HANDLE waits[2] = {ovEv, stopEv};
      const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
      if (w != WAIT_OBJECT_0) {
        CancelIo(pipe);
        CloseHandle(ovEv);
        return false;
      }
      if (!GetOverlappedResult(pipe, &ov, &readBytes, FALSE)) {
        CloseHandle(ovEv);
        return false;
      }
    }
    if (readBytes == 0) {
      CloseHandle(ovEv);
      return false;
    }
    off += readBytes;
  }
  CloseHandle(ovEv);
  return true;
}

bool writeExactOverlapped(HANDLE pipe, HANDLE stopEv, const void* src, std::size_t bytes) {
  std::size_t off = 0;
  HANDLE ovEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ovEv) return false;

  while (off < bytes) {
    ResetEvent(ovEv);
    OVERLAPPED ov{};
    ov.hEvent = ovEv;
    DWORD written = 0;
    const BOOL ok = WriteFile(pipe, static_cast<const std::uint8_t*>(src) + off,
                              static_cast<DWORD>(bytes - off), &written, &ov);
    if (!ok) {
      const DWORD err = GetLastError();
      if (err != ERROR_IO_PENDING) {
        CloseHandle(ovEv);
        return false;
      }
      HANDLE waits[2] = {ovEv, stopEv};
      const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
      if (w != WAIT_OBJECT_0) {
        CancelIo(pipe);
        CloseHandle(ovEv);
        return false;
      }
      if (!GetOverlappedResult(pipe, &ov, &written, FALSE)) {
        CloseHandle(ovEv);
        return false;
      }
    }
    off += written;
  }
  CloseHandle(ovEv);
  return true;
}

bool readExactSync(HANDLE pipe, void* dst, std::size_t bytes) {
  std::size_t off = 0;
  while (off < bytes) {
    DWORD got = 0;
    if (!ReadFile(pipe, static_cast<std::uint8_t*>(dst) + off, static_cast<DWORD>(bytes - off),
                  &got, nullptr) ||
        got == 0) {
      return false;
    }
    off += got;
  }
  return true;
}

bool writeExactSync(HANDLE pipe, const void* src, std::size_t bytes) {
  std::size_t off = 0;
  while (off < bytes) {
    DWORD sent = 0;
    if (!WriteFile(pipe, static_cast<const std::uint8_t*>(src) + off,
                   static_cast<DWORD>(bytes - off), &sent, nullptr) ||
        sent == 0) {
      return false;
    }
    off += sent;
  }
  return true;
}

}  // namespace

PipeServer::PipeServer(std::wstring pipeName) : pipeName_(std::move(pipeName)) {}

PipeServer::~PipeServer() { stop(); }

bool PipeServer::start(RequestHandler handler) {
  if (running_ || !handler) return false;
  handler_ = std::move(handler);
  HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ev) return false;
  stopEvent_ = ev;
  running_ = true;
  thread_ = std::thread([this]() { runLoop(); });
  return true;
}

void PipeServer::stop() {
  if (!running_) return;
  if (stopEvent_) {
    SetEvent(static_cast<HANDLE>(stopEvent_));
  }
  if (thread_.joinable()) {
    thread_.join();
  }
  if (stopEvent_) {
    CloseHandle(static_cast<HANDLE>(stopEvent_));
    stopEvent_ = nullptr;
  }
  running_ = false;
}

void PipeServer::runLoop() {
  // ACL pipe strictly to owner / current user (ADR-8)
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = FALSE;
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;OW)", SDDL_REVISION_1, &sd,
                                                         nullptr)) {
    sa.lpSecurityDescriptor = sd;
  }

  HANDLE stopEv = static_cast<HANDLE>(stopEvent_);
  HANDLE connectEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);

  auto createPipeInstance = [&]() -> HANDLE {
    return CreateNamedPipeW(
        pipeName_.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES, 64 * 1024, 64 * 1024, 0, sd ? &sa : nullptr);
  };

  struct ClientWorker {
    std::thread th;
    std::shared_ptr<std::atomic<bool>> done;
  };
  std::vector<ClientWorker> clients;
  auto reapFinishedClients = [&]() {
    clients.erase(std::remove_if(clients.begin(), clients.end(),
                                 [](ClientWorker& w) {
                                   if (w.done && w.done->load(std::memory_order_acquire)) {
                                     if (w.th.joinable()) w.th.join();
                                     return true;
                                   }
                                   return false;
                                 }),
                  clients.end());
  };
  HANDLE pipe = createPipeInstance();

  while (WaitForSingleObject(stopEv, 0) == WAIT_TIMEOUT) {
    reapFinishedClients();
    if (pipe == INVALID_HANDLE_VALUE) {
      if (WaitForSingleObject(stopEv, 20) == WAIT_OBJECT_0) break;
      pipe = createPipeInstance();
      continue;
    }

    ResetEvent(connectEv);
    OVERLAPPED ov{};
    ov.hEvent = connectEv;
    BOOL connected = ConnectNamedPipe(pipe, &ov);
    if (!connected) {
      const DWORD err = GetLastError();
      if (err == ERROR_PIPE_CONNECTED) {
        connected = TRUE;
      } else if (err == ERROR_IO_PENDING) {
        HANDLE waits[2] = {connectEv, stopEv};
        const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0) {
          DWORD dummy = 0;
          connected = GetOverlappedResult(pipe, &ov, &dummy, FALSE);
        } else {
          CancelIo(pipe);
          CloseHandle(pipe);
          pipe = INVALID_HANDLE_VALUE;
          break;
        }
      }
    }

    if (!connected) {
      CloseHandle(pipe);
      pipe = createPipeInstance();
      continue;
    }

    // Immediately create next listening instance before handling client so no gap exists.
    HANDLE clientPipe = pipe;
    pipe = createPipeInstance();

    auto doneFlag = std::make_shared<std::atomic<bool>>(false);
    clients.push_back(ClientWorker{
        std::thread([this, clientPipe, stopEv, doneFlag]() {
          while (WaitForSingleObject(stopEv, 0) == WAIT_TIMEOUT) {
            std::uint32_t len = 0;
            if (!readExactOverlapped(clientPipe, stopEv, &len, sizeof(len))) {
              break;
            }
            if (len == 0 || len > kMaxFrameBytes) {
              const auto errFrame = encodeFrame(makeResponse(false, "", "invalid_frame_size"));
              writeExactOverlapped(clientPipe, stopEv, errFrame.data(), errFrame.size());
              break;
            }

            std::vector<std::uint8_t> payload(len);
            if (!readExactOverlapped(clientPipe, stopEv, payload.data(), len)) {
              break;
            }

            const nlohmann::json resp = handler_(payload.data(), payload.size());
            const auto respFrame = encodeFrame(resp);
            if (!writeExactOverlapped(clientPipe, stopEv, respFrame.data(), respFrame.size())) {
              break;
            }
          }

          FlushFileBuffers(clientPipe);
          DisconnectNamedPipe(clientPipe);
          CloseHandle(clientPipe);
          doneFlag->store(true, std::memory_order_release);
        }),
        std::move(doneFlag)});
  }

  if (pipe != INVALID_HANDLE_VALUE) {
    CloseHandle(pipe);
  }
  for (auto& c : clients) {
    if (c.th.joinable()) c.th.join();
  }
  if (connectEv) CloseHandle(connectEv);
  if (sd) LocalFree(sd);
}

bool PipeServer::sendRequest(const std::wstring& pipeName, const nlohmann::json& req,
                             nlohmann::json& outResp, std::uint32_t timeoutMs) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  HANDLE pipe = INVALID_HANDLE_VALUE;
  for (;;) {
    pipe = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0,
                       nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
      break;
    }
    const DWORD err = GetLastError();
    if (std::chrono::steady_clock::now() >= deadline) {
      return false;
    }
    if (err == ERROR_PIPE_BUSY) {
      WaitNamedPipeW(pipeName.c_str(), 100);
    } else if (err == ERROR_FILE_NOT_FOUND) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    } else {
      return false;
    }
  }

  const auto frame = encodeFrame(req);
  bool ok = writeExactSync(pipe, frame.data(), frame.size());
  if (ok) {
    std::uint32_t respLen = 0;
    ok = readExactSync(pipe, &respLen, sizeof(respLen)) && respLen > 0 && respLen <= kMaxFrameBytes;
    if (ok) {
      std::vector<std::uint8_t> buf(respLen);
      ok = readExactSync(pipe, buf.data(), respLen);
      if (ok) {
        try {
          outResp = nlohmann::json::from_msgpack(buf.data(), buf.data() + buf.size(), true, false);
          ok = !outResp.is_discarded() && outResp.is_object();
        } catch (...) {
          ok = false;
        }
      }
    }
  }

  CloseHandle(pipe);
  return ok;
}

}  // namespace banix::ipc
