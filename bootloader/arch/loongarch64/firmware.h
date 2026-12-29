/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 firmware entry and console services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntdef.h>
#include <Uefi.h>
#include <LoadedImage.h>

_Static_assert(sizeof(UINTN) == 8, "LoongArch64 requires 64-bit firmware");
_Static_assert(sizeof(CHAR16) == 2, "UEFI requires 16-bit characters");
_Static_assert(EFI_IMAGE_MACHINE_TYPE_SUPPORTED(EFI_IMAGE_MACHINE_LOONGARCH64), "Wrong UEFI target");

extern const UINT8 __ImageBase;
static const UINT8 *volatile ImageBase = &__ImageBase;
static EFI_GUID LoadedImageGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;

static inline VOID
BlPrint(EFI_SYSTEM_TABLE *System, CHAR16 *Message)
{
    System->ConOut->OutputString(System->ConOut, Message);
}

static inline VOID
BlPrintHex(EFI_SYSTEM_TABLE *System, UINT64 Value)
{
    CHAR16 Buffer[19];
    UINTN Index;

    Buffer[0] = L'0';
    Buffer[1] = L'x';
    Buffer[18] = 0;
    for (Index = 18; Index > 2; --Index)
    {
        Buffer[Index - 1] = L"0123456789ABCDEF"[Value & 15];
        Value >>= 4;
    }
    BlPrint(System, Buffer);
}

static inline EFI_STATUS
BlCheckImage(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System, EFI_LOADED_IMAGE_PROTOCOL **Image)
{
    EFI_STATUS Status;

    if (!Handle || !System || System->Hdr.Signature != EFI_SYSTEM_TABLE_SIGNATURE ||
        !System->BootServices || System->BootServices->Hdr.Signature != EFI_BOOT_SERVICES_SIGNATURE ||
        !System->ConOut || !System->ConOut->OutputString)
    {
        return EFI_INVALID_PARAMETER;
    }

    Status = System->BootServices->HandleProtocol(Handle, &LoadedImageGuid, (VOID **)Image);
    if (EFI_ERROR(Status))
        return Status;

    if (!*Image || (*Image)->ImageBase != ImageBase || !(*Image)->ImageSize ||
        (*Image)->SystemTable != System || !(*Image)->DeviceHandle)
    {
        return EFI_LOAD_ERROR;
    }

    return EFI_SUCCESS;
}

EFI_STATUS
OslStart(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System);

VOID *
OslFindAcpiTable(UINT32 Signature);

EFI_STATUS
OslLoadKernel(UINT8 *Uart);
