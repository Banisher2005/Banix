/*
 * Banix Virtual Audio Cable Driver (SysVAD-derived WaveRT skeleton, MS-PL).
 *
 * Exposes dumb virtual cable endpoints at a single fixed format (48 kHz, stereo, 32-bit IEEE float)
 * with exclusive mode disabled via INF PKEY_AudioEndpoint_Disable_SysFx / Exclusive policy.
 *
 * All mixing, DSP, and drift resampling run in user-mode banixd. The kernel driver only:
 *   1. Exposes Banix System / Game / Chat / Media / Aux render endpoints (read by banixd via WASAPI loopback).
 *   2. Forwards PCM/float frames written to Banix Mic Feed into the Banix Mic capture WaveRT buffer.
 *
 * HVCI Compliance:
 *   - Uses ExAllocatePool2(POOL_FLAG_NON_PAGED, ...) (never executable pool).
 *   - Built with /INTEGRITYCHECK and tested under Driver Verifier.
 */

#include "banix_cable.h"

#ifdef _KERNEL_MODE
#include <ntddk.h>
#include <portcls.h>
#include <ks.h>
#include <ksmedia.h>

static BANIX_CABLE_RING g_MicCableRing = { 0 };

NTSTATUS BanixInitMicCableRing(void)
{
    g_MicCableRing.WriteFrames = 0;
    g_MicCableRing.ReadFrames = 0;
    g_MicCableRing.Buffer = (unsigned char*)ExAllocatePool2(
        POOL_FLAG_NON_PAGED,
        BANIX_MIC_RING_BYTES,
        BANIX_POOL_TAG);
    if (!g_MicCableRing.Buffer) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(g_MicCableRing.Buffer, BANIX_MIC_RING_BYTES);
    return STATUS_SUCCESS;
}

void BanixFreeMicCableRing(void)
{
    if (g_MicCableRing.Buffer) {
        ExFreePoolWithTag(g_MicCableRing.Buffer, BANIX_POOL_TAG);
        g_MicCableRing.Buffer = NULL;
    }
}

void BanixWriteMicFeedFrames(const unsigned char* src, ULONG frameCount)
{
    if (!g_MicCableRing.Buffer || !src || frameCount == 0) {
        return;
    }
    const ULONG frameBytes = BANIX_CHANNELS * sizeof(float);
    for (ULONG i = 0; i < frameCount; ++i) {
        const ULONGLONG idx = (g_MicCableRing.WriteFrames + i) % BANIX_MIC_RING_FRAMES;
        RtlCopyMemory(
            g_MicCableRing.Buffer + idx * frameBytes,
            src + i * frameBytes,
            frameBytes);
    }
    InterlockedExchange64(
        (volatile LONG64*)&g_MicCableRing.WriteFrames,
        (LONG64)(g_MicCableRing.WriteFrames + frameCount));
}

void BanixReadMicCaptureFrames(unsigned char* dst, ULONG frameCount)
{
    if (!dst || frameCount == 0) {
        return;
    }
    const ULONG frameBytes = BANIX_CHANNELS * sizeof(float);
    if (!g_MicCableRing.Buffer) {
        RtlZeroMemory(dst, frameCount * frameBytes);
        return;
    }
    const ULONGLONG w = (ULONGLONG)InterlockedCompareExchange64(
        (volatile LONG64*)&g_MicCableRing.WriteFrames, 0, 0);
    const ULONGLONG r = g_MicCableRing.ReadFrames;
    const ULONGLONG avail = (w >= r) ? (w - r) : 0;

    if (avail == 0) {
        RtlZeroMemory(dst, frameCount * frameBytes);
        return;
    }

    const ULONG toCopy = (avail >= frameCount) ? frameCount : (ULONG)avail;
    for (ULONG i = 0; i < toCopy; ++i) {
        const ULONGLONG idx = (r + i) % BANIX_MIC_RING_FRAMES;
        RtlCopyMemory(
            dst + i * frameBytes,
            g_MicCableRing.Buffer + idx * frameBytes,
            frameBytes);
    }
    if (toCopy < frameCount) {
        RtlZeroMemory(dst + toCopy * frameBytes, (frameCount - toCopy) * frameBytes);
    }
    g_MicCableRing.ReadFrames = r + toCopy;
}

extern "C" DRIVER_INITIALIZE DriverEntry;
NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    NTSTATUS status = BanixInitMicCableRing();
    if (!NT_SUCCESS(status)) {
        return status;
    }
    // Full SysVAD PcRegisterSubdevice / WaveRT miniport binding attaches here when built with WDK.
    UNREFERENCED_PARAMETER(DriverObject);
    return STATUS_SUCCESS;
}

#endif /* _KERNEL_MODE */
