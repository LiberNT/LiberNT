/*
 * PROJECT:     LiberNT Boot Video Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot display that is drawn in memory when the firmware left no screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static PVOID VidpMemorySurface;

NTSTATUS
VidpFindDisplay(
    _Out_ PPHYSICAL_ADDRESS VideoRamAddress,
    _Out_ PULONG VideoRamSize,
    _Out_ PCM_FRAMEBUF_DEVICE_DATA VideoConfigData,
    _Out_ PCM_MONITOR_DEVICE_DATA MonitorConfigData,
    _Out_ PINTERFACE_TYPE Interface,
    _Out_ PULONG BusNumber)
{
    if (VidpMemorySurface == NULL)
        return FindBootDisplay(VideoRamAddress, VideoRamSize, VideoConfigData, MonitorConfigData, Interface, BusNumber);

    RtlZeroMemory(VideoConfigData, sizeof(*VideoConfigData));
    RtlZeroMemory(MonitorConfigData, sizeof(*MonitorConfigData));
    VideoConfigData->ScreenWidth = VID_MEMORY_DISPLAY_WIDTH;
    VideoConfigData->ScreenHeight = VID_MEMORY_DISPLAY_HEIGHT;
    VideoConfigData->LogicalWidth = VID_MEMORY_DISPLAY_WIDTH;
    VideoConfigData->LogicalHeight = VID_MEMORY_DISPLAY_HEIGHT;
    VideoConfigData->PixelsPerScanLine = VID_MEMORY_DISPLAY_WIDTH;
    VideoConfigData->BitsPerPixel = 32;
    VideoConfigData->Rotation = LoaderFramebufferRotationIdentity;
    VideoRamAddress->QuadPart = (LONGLONG)(ULONG_PTR)VidpMemorySurface;
    *VideoRamSize = VID_MEMORY_DISPLAY_SIZE;
    *Interface = Internal;
    *BusNumber = 0;
    return STATUS_SUCCESS;
}

BOOLEAN
VidpTranslateDisplayAddress(
    _In_ INTERFACE_TYPE Interface,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    if (VidpMemorySurface == NULL)
        return BootTranslateBusAddress(Interface, BusNumber, BusAddress, AddressSpace, TranslatedAddress);

    ASSERT(BusAddress.QuadPart == (LONGLONG)(ULONG_PTR)VidpMemorySurface);
    *AddressSpace = 1;
    *TranslatedAddress = BusAddress;
    return TRUE;
}

NTSTATUS
VidpStartMemoryDisplay(
    _In_opt_ PVOID Surface)
{
    BOOLEAN Started;

    if (Surface == NULL)
        return STATUS_INVALID_PARAMETER;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(VidpMemorySurface == NULL);
    VidpMemorySurface = Surface;
    Started = VidInitialize(FALSE);
    RtlZeroMemory(&VidpFrameBufferInfo, sizeof(VidpFrameBufferInfo));
    if (!Started)
    {
        VidpMemorySurface = NULL;
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}
