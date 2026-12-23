/*
 * PROJECT:     ReactOS Generic Framebuffer Boot Video Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 *              or MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Arch-specific header file
 * COPYRIGHT:   Copyright 2023-2026 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 */

#pragma once

#include <drivers/bootvid/framebuf.h>

NTSTATUS
FindBootDisplay(
    _Out_ PPHYSICAL_ADDRESS VideoRamAddress,
    _Out_ PULONG VideoRamSize,
    _Out_ PCM_FRAMEBUF_DEVICE_DATA VideoConfigData,
    _Out_opt_ PCM_MONITOR_DEVICE_DATA MonitorConfigData,
    _Out_opt_ PINTERFACE_TYPE Interface,
    _Out_opt_ PULONG BusNumber);

BOOLEAN
NTAPI
BootTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress);

NTSTATUS
VidpStartMemoryDisplay(
    _In_opt_ PVOID Surface);

NTSTATUS
VidpFindDisplay(
    _Out_ PPHYSICAL_ADDRESS VideoRamAddress,
    _Out_ PULONG VideoRamSize,
    _Out_ PCM_FRAMEBUF_DEVICE_DATA VideoConfigData,
    _Out_ PCM_MONITOR_DEVICE_DATA MonitorConfigData,
    _Out_ PINTERFACE_TYPE Interface,
    _Out_ PULONG BusNumber);

BOOLEAN
VidpTranslateDisplayAddress(
    _In_ INTERFACE_TYPE Interface,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress);

VOID
VidpInitializeFrameBufferFlush(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ PVOID VirtualAddress,
    _In_ ULONG Size);

VOID
VidpFlushFrameBuffer(
    _In_ PVOID Start,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG Stride);

VOID
InitPaletteWithTable(
    _In_reads_(Count) const ULONG* Table,
    _In_ ULONG Count);

#define PrepareForSetPixel()

VOID
SetPixel(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ UCHAR Color);

#define HAS_NATIVE_BUFFER_TO_SCREEN_BLT

#define HAS_TEXT_UPDATE_BATCH

VOID
BeginTextUpdate(VOID);

VOID
EndTextUpdate(VOID);

#define HAS_MULTI_ROW_SCROLL

VOID
RestoreRegionRow(
    _In_ ULONG CurrentTop,
    _In_ ULONG Height);

BOOLEAN
VidBufferToScreenBltNative(
    _In_reads_bytes_(Delta * Height) PUCHAR Buffer,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG Delta);
