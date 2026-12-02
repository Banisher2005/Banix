#pragma once

#include "banix/graph/matrix_mixer.hpp"
#include "shm_layout.h"

#include <string>

namespace banix::ipc {

// Shared-memory meter writer/reader (Local\banix-meters, 60 Hz writer).
class ShmMetersWriter {
public:
  explicit ShmMetersWriter(std::wstring shmName = BANIX_SHM_DEFAULT_NAME);
  ~ShmMetersWriter();

  ShmMetersWriter(const ShmMetersWriter&) = delete;
  ShmMetersWriter& operator=(const ShmMetersWriter&) = delete;

  bool open();
  void close();
  bool isOpen() const noexcept { return view_ != nullptr; }

  void writeSnapshot(const graph::MatrixMetersSnapshot& meters, float vadProb, float gateGain,
                     float compGrDb, std::uint64_t stateGen = 0) noexcept;

private:
  std::wstring name_;
  void* mapping_{nullptr};
  BanixShmMeters* view_{nullptr};
  std::uint64_t seq_{0};
};

class ShmMetersReader {
public:
  explicit ShmMetersReader(std::wstring shmName = BANIX_SHM_DEFAULT_NAME);
  ~ShmMetersReader();

  ShmMetersReader(const ShmMetersReader&) = delete;
  ShmMetersReader& operator=(const ShmMetersReader&) = delete;

  bool open();
  void close();
  bool read(BanixShmMeters& out) const noexcept;

private:
  std::wstring name_;
  void* mapping_{nullptr};
  const BanixShmMeters* view_{nullptr};
};

}  // namespace banix::ipc
