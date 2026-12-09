/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI firmware definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <bl.h>

#include <Uefi.h>
#include <DevicePath.h>
#include <LoadedImage.h>
#include <SimpleFileSystem.h>
#include <GraphicsOutput.h>
#include <BlockIo.h>
#include <SerialIo.h>
#include <Acpi.h>
#include <GlobalVariable.h>

extern EFI_HANDLE GlobalImageHandle;
extern EFI_SYSTEM_TABLE* GlobalSystemTable;
extern volatile BOOLEAN BootServicesExitedFlag;

EFI_HANDLE
FwGetBootDeviceHandle(VOID);

VOID
UefiExitBootServices(VOID);

EFI_DEVICE_PATH_PROTOCOL*
UefiFileDevicePath(
    _In_ EFI_HANDLE Device,
    _In_z_ PCWSTR Path);

EFI_STATUS
UefiLoadImage(
    _In_opt_ EFI_DEVICE_PATH_PROTOCOL* DevicePath,
    _In_reads_bytes_opt_(Size) PVOID Image,
    _In_ UINTN Size,
    _Out_ EFI_HANDLE* Handle);

VOID
UefiLeaveBootServices(VOID);

VOID
UefiSerialPutChar(
    _In_ UCHAR Character);

/*
 * Opts the boot log into writes through the firmware SerialIo protocol.
 * Off by default where a direct architecture port write exists: a firmware
 * write polls inside the firmware serial driver and can crawl for seconds
 * per character on a phantom UART. Architectures without a direct write
 * mechanism enable it automatically in the serial probe.
 */
VOID
UefiSerialEnableFirmwareWrites(VOID);

ULONG
UdpLogOpen(VOID);

VOID
UdpLogClose(VOID);

VOID
UdpLogWrite(
    _In_ PCSTR Text);

VOID
BootLogStart(
    _In_ BOOLEAN NewLog);

VOID
BootLogWrite(
    _In_ PCSTR Text);

VOID
BootLogClose(VOID);

VOID
UefiSerialMirror(
    _In_z_ PCWSTR Text);
