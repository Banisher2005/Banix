#pragma once

#include <cstddef>
#include <filesystem>
#include <mutex>
#include <string>

namespace banix::ipc {

// Non-RT structured rotating file logger writing to %LOCALAPPDATA%\Banix\logs\<app>.log.
// NEVER call FileLogger methods from RT audio threads; RT threads must emit atomic/POD flags.
class FileLogger {
public:
  static FileLogger& instance();

  void init(const std::string& appName, std::size_t maxFileBytes = 2u * 1024u * 1024u,
            std::size_t maxBackups = 4);

  void log(const char* level, const char* component, const std::string& message);

  void info(const char* component, const std::string& message) { log("INFO", component, message); }
  void warn(const char* component, const std::string& message) { log("WARN", component, message); }
  void error(const char* component, const std::string& message) {
    log("ERROR", component, message);
  }

  std::filesystem::path logFilePath() const;
  static std::filesystem::path defaultLogsDir();

private:
  FileLogger() = default;
  void rotateIfNeededLocked();

  mutable std::mutex mutex_;
  bool initialized_{false};
  std::string appName_{"banix"};
  std::filesystem::path filePath_;
  std::size_t maxFileBytes_{2u * 1024u * 1024u};
  std::size_t maxBackups_{4};
};

}  // namespace banix::ipc
