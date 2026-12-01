#pragma once

// Banix Virtual Audio Cable Driver (SysVAD / WaveRT architecture, MS-PL).
// Requires Windows Driver Kit (WDK) 10.0.26100.0+ to compile into banixdrv.sys.

#define BANIX_SAMPLE_RATE       48000u
#define BANIX_CHANNELS          2u
#define BANIX_BITS_PER_SAMPLE   32u
#define BANIX_POOL_TAG          'xnaB'

// Shared cyclic ring size for Mic Feed (render) -> Banix Mic (capture) forwarding (~40 ms @ 48 kHz stereo f32)
#define BANIX_MIC_RING_FRAMES   1920u
#define BANIX_MIC_RING_BYTES    (BANIX_MIC_RING_FRAMES * BANIX_CHANNELS * sizeof(float))

typedef enum _BANIX_ENDPOINT_ID {
    BanixEpSystem = 0,
    BanixEpGame = 1,
    BanixEpChat = 2,
    BanixEpMedia = 3,
    BanixEpAux = 4,
    BanixEpMicFeed = 5,
    BanixEpMicCapture = 6,
    BanixEpCount = 7
} BANIX_ENDPOINT_ID;

typedef struct _BANIX_CABLE_RING {
    volatile unsigned long long WriteFrames;
    volatile unsigned long long ReadFrames;
    unsigned char* Buffer; /* Allocated with ExAllocatePool2(POOL_FLAG_NON_PAGED, BANIX_MIC_RING_BYTES, BANIX_POOL_TAG) */
} BANIX_CABLE_RING;
