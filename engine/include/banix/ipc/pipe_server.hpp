#pragma once

#include "banix/ipc/protocol.hpp"
#include "shm_layout.h"

#include <functional>
#include <string>
#include <thread>

namespace banix::ipc {

// Overlapped named-pipe server (\\.\pipe\banix-control) ACL'd to the current user (owner).
class PipeServer {
public:
  using RequestHandler =
      std::function<nlohmann::json(const std::uint8_t* payload, std::size_t size)>;

  explicit PipeServer(std::wstring pipeName = BANIX_PIPE_DEFAULT_NAME);
  ~PipeServer();

  PipeServer(const PipeServer&) = delete;
  PipeServer& operator=(const PipeServer&) = delete;

  bool start(RequestHandler handler);
  void stop();
  bool isRunning() const noexcept { return running_; }

  // Helper client for tests/CLI: sends one length-prefixed MessagePack request and reads reply.
  static bool sendRequest(const std::wstring& pipeName, const nlohmann::json& req,
                          nlohmann::json& outResp, std::uint32_t timeoutMs = 2000);

private:
  void runLoop();

  std::wstring pipeName_;
  RequestHandler handler_;
  void* stopEvent_{nullptr};
  std::thread thread_;
  bool running_{false};
};

}  // namespace banix::ipc
