/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UEFI environment for boot serial writer tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#include <bl.h>

typedef struct
{
    UINT32 Data1;
    UINT16 Data2;
    UINT16 Data3;
    UINT8 Data4[8];
} GUID;

typedef GUID EFI_GUID;
typedef UINTN EFI_STATUS;
typedef UINTN RETURN_STATUS;
typedef VOID* EFI_HANDLE;
typedef UINT64 EFI_PHYSICAL_ADDRESS;
typedef CHAR CHAR8;
typedef struct { UINT8 Addr[4]; } EFI_IPv4_ADDRESS;
typedef struct { UINT8 Addr[16]; } EFI_IPv6_ADDRESS;
typedef struct { UINT8 Addr[32]; } EFI_MAC_ADDRESS;

#define IN
#define OUT
#define OPTIONAL
#define CONST const
#define STATIC static
#define FORCEINLINE static inline
#define EFIAPI

#include <DevicePath.h>
#include <SerialIo.h>
#include <SimpleTextOut.h>

#define EFI_SUCCESS ((EFI_STATUS)0)
#define EFI_NOT_FOUND ((EFI_STATUS)1)
#define EFI_UNSUPPORTED ((EFI_STATUS)2)
#define EFI_ERROR(Status) ((Status) != EFI_SUCCESS)

#define EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID \
    {0x9042A9DE, 0x23DC, 0x4A38, {0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A}}

#define ByProtocol 1

typedef struct
{
    UINT64 Signature;
    UINT32 Revision;
    UINT32 HeaderSize;
    UINT32 CRC32;
    UINT32 Reserved;
} EFI_TABLE_HEADER;

typedef struct _EFI_BOOT_SERVICES EFI_BOOT_SERVICES;

struct _EFI_BOOT_SERVICES
{
    EFI_STATUS (EFIAPI *LocateHandleBuffer)(
        UINTN SearchType,
        EFI_GUID* Protocol,
        VOID* SearchKey,
        UINTN* NoHandles,
        EFI_HANDLE** Buffer);
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID* Protocol, VOID** Interface);
    EFI_STATUS (EFIAPI *FreePool)(VOID* Buffer);
    EFI_STATUS (EFIAPI *LocateProtocol)(EFI_GUID* Protocol, VOID* Registration, VOID** Interface);
};

typedef struct
{
    EFI_TABLE_HEADER Hdr;
    CHAR16* FirmwareVendor;
    UINT32 FirmwareRevision;
    VOID* ConIn;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* ConOut;
    VOID* StandardErrorHandle;
    VOID* StdErr;
    VOID* RuntimeServices;
    EFI_BOOT_SERVICES* BootServices;
} EFI_SYSTEM_TABLE;

extern EFI_HANDLE GlobalImageHandle;
extern EFI_SYSTEM_TABLE* GlobalSystemTable;
extern volatile BOOLEAN BootServicesExitedFlag;

VOID
UefiSerialPutChar(
    _In_ UCHAR Character);

VOID
UefiSerialEnableFirmwareWrites(VOID);

VOID
UefiSerialMirror(
    _In_z_ PCWSTR Text);

VOID
FwDebugPrint(
    _In_ PCSTR Text);

VOID
FwDebugAnnounce(
    _In_ PCSTR Application,
    _In_ BOOLEAN NewLog);

ULONG
UdpLogOpen(VOID);

VOID
UdpLogWrite(
    _In_ PCSTR Text);

VOID
BootLogStart(
    _In_ BOOLEAN NewLog);

VOID
BootLogWrite(
    _In_ PCSTR Text);
