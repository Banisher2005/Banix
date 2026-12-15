#include "banix/ipc/shm_meters.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>

#include <chrono>
#include <cstring>

#if defined(_MSC_VER)
#  pragma comment(lib, "advapi32.lib")
#endif

namespace banix::ipc {

static_assert(BANIX_SHM_MAX_SOURCES == graph::kMaxSources,
              "BANIX_SHM_MAX_SOURCES must match graph::kMaxSources");
static_assert(BANIX_SHM_MAX_BUSES == graph::kMaxBuses,
              "BANIX_SHM_MAX_BUSES must match graph::kMaxBuses");
static_assert(BANIX_SHM_MIC_BANDS == graph::kMicSpectrumBands,
              "BANIX_SHM_MIC_BANDS must match graph::kMicSpectrumBands");

ShmMetersWriter::ShmMetersWriter(std::wstring shmName) : name_(std::move(shmName)) {}

ShmMetersWriter::~ShmMetersWriter() { close(); }

bool ShmMetersWriter::open() {
  if (view_) return true;

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = FALSE;
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;OW)", SDDL_REVISION_1, &sd,
                                                         nullptr)) {
    sa.lpSecurityDescriptor = sd;
  }

  SetLastError(ERROR_SUCCESS);
  HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, sd ? &sa : nullptr, PAGE_READWRITE, 0,
                                   sizeof(BanixShmMeters), name_.c_str());
  const DWORD createErr = GetLastError();
  if (sd) {
    LocalFree(sd);
  }
  if (!hMap) {
    return false;
  }
  // Single-writer safety: refuse opening an existing shared-memory mapping as a second writer.
  if (createErr == ERROR_ALREADY_EXISTS) {
    CloseHandle(hMap);
    return false;
  }
  void* ptr = MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(BanixShmMeters));
  if (!ptr) {
    CloseHandle(hMap);
    return false;
  }
  mapping_ = hMap;
  view_ = static_cast<BanixShmMeters*>(ptr);
  std::memset(view_, 0, sizeof(BanixShmMeters));
  view_->magic = BANIX_SHM_MAGIC;
  view_->version = BANIX_SHM_VERSION;
  view_->sourceCount = BANIX_SHM_MAX_SOURCES;
  view_->busCount = BANIX_SHM_MAX_BUSES;
  view_->micBandsCount = BANIX_SHM_MIC_BANDS;
  return true;
}

void ShmMetersWriter::close() {
  if (view_) {
    UnmapViewOfFile(view_);
    view_ = nullptr;
  }
  if (mapping_) {
    CloseHandle(static_cast<HANDLE>(mapping_));
    mapping_ = nullptr;
  }
}

void ShmMetersWriter::writeSnapshot(const graph::MatrixMetersSnapshot& meters, float vadProb,
                                    float gateGain, float compGrDb, std::uint64_t stateGen) noexcept {
  if (!view_) return;
  const auto nowMs = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());

  view_->magic = BANIX_SHM_MAGIC;
  view_->version = BANIX_SHM_VERSION;
  view_->sourceCount = BANIX_SHM_MAX_SOURCES;
  view_->busCount = BANIX_SHM_MAX_BUSES;
  view_->callbacks = meters.callbacks;
  view_->totalFrames = meters.totalFrames;

  std::uint64_t totalXruns = 0;
  for (std::size_t s = 0; s < BANIX_SHM_MAX_SOURCES; ++s) {
    view_->sourcePeak[s] = meters.sourcePeak[s];
    view_->sourceRms[s] = meters.sourceRms[s];
    view_->sourceDriftPpm[s] = meters.sourceDriftPpm[s];
    view_->sourceUnderruns[s] = meters.sourceUnderruns[s];
    totalXruns += meters.sourceUnderruns[s];
  }
  for (std::size_t b = 0; b < BANIX_SHM_MAX_BUSES; ++b) {
    view_->busPeak[b] = meters.busPeak[b];
    view_->busRms[b] = meters.busRms[b];
  }
  view_->xruns = totalXruns;
  view_->vadProb = vadProb;
  view_->micGateGain = gateGain;
  view_->micGrDb = compGrDb;
  view_->busClipMask = meters.busClipMask;
  view_->updatedUnixMs = nowMs;
  view_->stateGen = stateGen;
  view_->micRawLevel = meters.micRawLevel;
  view_->micBandsCount = BANIX_SHM_MIC_BANDS;
  for (std::size_t k = 0; k < BANIX_SHM_MIC_BANDS; ++k) {
    view_->micBands[k] = meters.micBands[k];
  }
  view_->autoDuckGain = meters.autoDuckGain;

  MemoryBarrier();
  view_->seq = ++seq_;
}

ShmMetersReader::ShmMetersReader(std::wstring shmName) : name_(std::move(shmName)) {}

ShmMetersReader::~ShmMetersReader() { close(); }

bool ShmMetersReader::open() {
  if (view_) return true;
  HANDLE hMap = OpenFileMappingW(FILE_MAP_READ, FALSE, name_.c_str());
  if (!hMap) return false;
  const void* ptr = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, sizeof(BanixShmMeters));
  if (!ptr) {
    CloseHandle(hMap);
    return false;
  }
  mapping_ = hMap;
  view_ = static_cast<const BanixShmMeters*>(ptr);
  return true;
}

void ShmMetersReader::close() {
  if (view_) {
    UnmapViewOfFile(view_);
    view_ = nullptr;
  }
  if (mapping_) {
    CloseHandle(static_cast<HANDLE>(mapping_));
    mapping_ = nullptr;
  }
}

bool ShmMetersReader::read(BanixShmMeters& out) const noexcept {
  if (!view_) return false;
  std::memcpy(&out, view_, sizeof(BanixShmMeters));
  return out.magic == BANIX_SHM_MAGIC && out.version == BANIX_SHM_VERSION;
}

}  // namespace banix::ipc
