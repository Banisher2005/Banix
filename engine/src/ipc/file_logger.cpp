#include "banix/ipc/file_logger.hpp"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace banix::ipc {

FileLogger& FileLogger::instance() {
  static FileLogger gLogger;
  return gLogger;
}

std::filesystem::path FileLogger::defaultLogsDir() {
#if defined(_WIN32)
  if (const char* localAppData = std::getenv("LOCALAPPDATA"); localAppData && *localAppData) {
    return std::filesystem::path(localAppData) / "Banix" / "logs";
  }
  if (const char* appData = std::getenv("APPDATA"); appData && *appData) {
    return std::filesystem::path(appData) / "Banix" / "logs";
  }
#endif
  std::error_code ec;
  return std::filesystem::temp_directory_path(ec) / "Banix" / "logs";
}

void FileLogger::init(const std::string& appName, std::size_t maxFileBytes,
                      std::size_t maxBackups) {
  std::lock_guard<std::mutex> lock(mutex_);
  appName_ = appName.empty() ? "banix" : appName;
  maxFileBytes_ = maxFileBytes > 4096 ? maxFileBytes : 4096;
  maxBackups_ = maxBackups;

  const auto dir = defaultLogsDir();
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  filePath_ = dir / (appName_ + ".log");
  initialized_ = true;
}

std::filesystem::path FileLogger::logFilePath() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return filePath_;
}

void FileLogger::rotateIfNeededLocked() {
  if (filePath_.empty()) return;
  std::error_code ec;
  const auto sz = std::filesystem::file_size(filePath_, ec);
  if (ec || sz < maxFileBytes_) {
    return;
  }

  for (std::size_t i = maxBackups_; i >= 1; --i) {
    const auto dst = std::filesystem::path(filePath_.string() + "." + std::to_string(i));
    if (i == maxBackups_) {
      std::filesystem::remove(dst, ec);
    }
    const auto src =
        (i == 1) ? filePath_ : std::filesystem::path(filePath_.string() + "." + std::to_string(i - 1));
    if (std::filesystem::exists(src, ec)) {
      std::filesystem::rename(src, dst, ec);
    }
    if (i == 1) break;
  }
}

void FileLogger::log(const char* level, const char* component, const std::string& message) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_) {
    const auto dir = defaultLogsDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    filePath_ = dir / (appName_ + ".log");
    initialized_ = true;
  }

  rotateIfNeededLocked();

  const auto now = std::chrono::system_clock::now();
  const auto t = std::chrono::system_clock::to_time_t(now);
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;

  std::tm tmBuf{};
#if defined(_WIN32)
  localtime_s(&tmBuf, &t);
#else
  localtime_r(&t, &tmBuf);
#endif

  std::ostringstream line;
  line << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S") << '.' << std::setw(3) << std::setfill('0')
       << ms << " [" << (level ? level : "INFO") << "] [" << (component ? component : "banix")
       << "] " << message << '\n';

  std::ofstream ofs(filePath_, std::ios::app);
  if (ofs) {
    ofs << line.str();
  }
}

}  // namespace banix::ipc
