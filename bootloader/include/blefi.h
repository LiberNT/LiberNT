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

/* The shim builds its protocol for the System V calling convention on x64 */
#if defined(_M_AMD64) && defined(__GNUC__)
#define FW_SHIM_API __attribute__((sysv_abi))
#define FW_SHIM_CALLABLE TRUE
#elif defined(_M_AMD64)
/* TODO: call the shim from MSVC x64 builds, which have no System V convention; every image is refused */
#define FW_SHIM_API
#define FW_SHIM_CALLABLE FALSE
#else
#define FW_SHIM_API
#define FW_SHIM_CALLABLE TRUE
#endif

typedef struct _FW_SHIM_LOCK
{
    EFI_STATUS (FW_SHIM_API *Verify)(VOID* Buffer, UINT32 Size);
    VOID* Hash;
    VOID* Context;
} FW_SHIM_LOCK, *PFW_SHIM_LOCK;

extern EFI_HANDLE GlobalImageHandle;
extern EFI_SYSTEM_TABLE* GlobalSystemTable;
extern volatile BOOLEAN BootServicesExitedFlag;

EFI_HANDLE
FwGetBootDeviceHandle(VOID);

VOID
UefiExitBootServices(VOID);

VOID
UefiLattePandaPrepareNic(VOID);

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

ULONG
UdpLogOpen(VOID);

VOID
UdpLogClose(VOID);

VOID
UdpLogSuspend(VOID);

VOID
UdpLogResume(VOID);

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
