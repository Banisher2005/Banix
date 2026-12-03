#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <type_traits>
extern "C" {
#endif

#define BANIX_SHM_DEFAULT_NAME L"Local\\banix-meters"
#define BANIX_PIPE_DEFAULT_NAME L"\\\\.\\pipe\\banix-control"

#define BANIX_SHM_MAGIC 0x424E584Du  /* 'BNXM' */
#define BANIX_SHM_VERSION 2u
#define BANIX_SHM_MAX_SOURCES 8u
#define BANIX_SHM_MAX_BUSES 4u
#define BANIX_SHM_MIC_BANDS 32u

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

typedef struct BanixShmMeters {
  /* Cache line 0 (64 bytes): header & mic DSP telemetry */
  uint32_t magic;
  uint32_t version;
  uint64_t seq;
  uint32_t sourceCount;
  uint32_t busCount;
  uint64_t callbacks;
  uint64_t totalFrames;
  uint64_t xruns;
  float vadProb;
  float micGateGain;
  float micGrDb;
  uint32_t busClipMask;

  /* Cache lines 1..3: source meters & drift telemetry */
  float sourcePeak[BANIX_SHM_MAX_SOURCES];
  float sourceRms[BANIX_SHM_MAX_SOURCES];
  double sourceDriftPpm[BANIX_SHM_MAX_SOURCES];
  uint64_t sourceUnderruns[BANIX_SHM_MAX_SOURCES];

  /* Cache line 4..6: bus meters, UI sync gen, & real pre-DSP 32-band mic spectrum */
  float busPeak[BANIX_SHM_MAX_BUSES];
  float busRms[BANIX_SHM_MAX_BUSES];
  uint64_t updatedUnixMs;
  uint64_t stateGen;
  float micRawLevel;
  uint32_t micBandsCount;
  float micBands[BANIX_SHM_MIC_BANDS];
  float autoDuckGain;
  uint8_t pad1[4];
} BanixShmMeters;

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#ifdef __cplusplus
}

static_assert(sizeof(BanixShmMeters) == 448, "BanixShmMeters size must match Rust layout");
static_assert(offsetof(BanixShmMeters, magic) == 0);
static_assert(offsetof(BanixShmMeters, seq) == 8);
static_assert(offsetof(BanixShmMeters, callbacks) == 24);
static_assert(offsetof(BanixShmMeters, vadProb) == 48);
static_assert(offsetof(BanixShmMeters, sourcePeak) == 64);
static_assert(offsetof(BanixShmMeters, sourceRms) == 96);
static_assert(offsetof(BanixShmMeters, sourceDriftPpm) == 128);
static_assert(offsetof(BanixShmMeters, sourceUnderruns) == 192);
static_assert(offsetof(BanixShmMeters, busPeak) == 256);
static_assert(offsetof(BanixShmMeters, busRms) == 272);
static_assert(offsetof(BanixShmMeters, updatedUnixMs) == 288);
static_assert(offsetof(BanixShmMeters, stateGen) == 296);
static_assert(offsetof(BanixShmMeters, micRawLevel) == 304);
static_assert(offsetof(BanixShmMeters, micBands) == 312);
static_assert(std::is_standard_layout_v<BanixShmMeters>, "BanixShmMeters must be standard layout");
#endif
