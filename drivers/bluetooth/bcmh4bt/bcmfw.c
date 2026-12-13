/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broadcom controller identification and patch RAM download
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "bcmh4bt.h"

#define NDEBUG
#include <debug.h>

static
NTSTATUS
BcmH4LoadFile(
    _In_ PCWSTR FileName,
    _Out_ PUCHAR *Data,
    _Out_ PULONG Length)
{
    FILE_STANDARD_INFORMATION FileInfo;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    HANDLE Handle;
    PUCHAR Buffer;
    ULONG Size;
    NTSTATUS Status;

    *Data = NULL;
    *Length = 0;
    RtlInitUnicodeString(&Path, FileName);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle, GENERIC_READ | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationFile(Handle, &IoStatus, &FileInfo, sizeof(FileInfo), FileStandardInformation);
    if (!NT_SUCCESS(Status) || FileInfo.EndOfFile.QuadPart == 0 ||
        FileInfo.EndOfFile.QuadPart > BCMH4_FIRMWARE_MAX_SIZE)
    {
        ZwClose(Handle);
        return NT_SUCCESS(Status) ? STATUS_INVALID_IMAGE_FORMAT : Status;
    }

    Size = (ULONG)FileInfo.EndOfFile.QuadPart;
    Buffer = ExAllocatePoolWithTag(PagedPool, Size, BCMH4_TAG);
    if (!Buffer)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, Size, NULL, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status) || IoStatus.Information != Size)
    {
        ExFreePoolWithTag(Buffer, BCMH4_TAG);
        return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;
    }

    *Data = Buffer;
    *Length = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmH4ReadVersion(
    _In_ PBCMH4_DEVICE Dev)
{
    UCHAR Version[9];
    ULONG Length;
    NTSTATUS Status;

    Status = BcmH4HciCommand(Dev, BCMH4_OP_READ_LOCAL_VERSION, NULL, 0, Version, sizeof(Version), &Length);
    if (!NT_SUCCESS(Status) || Length < sizeof(Version))
        return NT_SUCCESS(Status) ? STATUS_DEVICE_PROTOCOL_ERROR : Status;
    Dev->HciRevision = (USHORT)(Version[2] | (Version[3] << 8));
    Dev->LmpSubversion = (USHORT)(Version[7] | (Version[8] << 8));
    DPRINT("BCMH4BT: HCI %u revision 0x%04x, LMP %u subversion 0x%04x\n",
            Version[1], Dev->HciRevision, Version[4], Dev->LmpSubversion);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmH4DownloadPatch(
    _In_ PBCMH4_DEVICE Dev,
    _In_reads_bytes_(Length) const UCHAR *Patch,
    _In_ ULONG Length)
{
    ULONG Offset = 0;
    ULONG Records = 0;
    NTSTATUS Status;

    Status = BcmH4HciCommand(Dev, BCMH4_OP_DOWNLOAD_MINIDRV, NULL, 0, NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    BcmH4Sleep(BCMH4_MINIDRIVER_DELAY_MS);

    while (Offset < Length)
    {
        USHORT Opcode;
        UCHAR ParameterLength;

        if (Length - Offset < 3)
            return STATUS_INVALID_IMAGE_FORMAT;
        Opcode = (USHORT)(Patch[Offset] | (Patch[Offset + 1] << 8));
        ParameterLength = Patch[Offset + 2];
        if (Length - Offset - 3 < ParameterLength)
            return STATUS_INVALID_IMAGE_FORMAT;

        Status = BcmH4HciCommand(Dev, Opcode, Patch + Offset + 3, ParameterLength, NULL, 0, NULL);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("BCMH4BT: patch record %lu (opcode 0x%04x) failed 0x%08lx\n", Records, Opcode, Status);
            return Status;
        }
        Offset += 3 + ParameterLength;
        Records++;
    }

    ASSERT(Offset == Length);
    DPRINT("BCMH4BT: patch RAM loaded, %lu records\n", Records);
    BcmH4Sleep(BCMH4_PATCH_BOOT_DELAY_MS);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmH4RaiseBaudRate(
    _In_ PBCMH4_DEVICE Dev)
{
    /* A mini UART divides its core clock and cannot reach every rate the controller can */
    static const ULONG Rates[] = { BCMH4_UART_OPER_BAUD, 921600, 460800 };
    UCHAR Parameters[6];
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Rates); Index++)
    {
        if (NT_SUCCESS(BcmH4SetHostBaudRate(Dev, Rates[Index])))
            break;
    }
    Status = BcmH4SetHostBaudRate(Dev, BCMH4_UART_BAUD);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Index == RTL_NUMBER_OF(Rates))
    {
        DPRINT1("BCMH4BT: staying at %u baud, the UART takes no faster rate\n", BCMH4_UART_BAUD);
        return STATUS_SUCCESS;
    }

    Parameters[0] = 0;
    Parameters[1] = 0;
    Parameters[2] = (UCHAR)Rates[Index];
    Parameters[3] = (UCHAR)(Rates[Index] >> 8);
    Parameters[4] = (UCHAR)(Rates[Index] >> 16);
    Parameters[5] = (UCHAR)(Rates[Index] >> 24);
    Status = BcmH4HciCommand(Dev, BCMH4_OP_UPDATE_BAUDRATE, Parameters, sizeof(Parameters), NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BCMH4BT: staying at %u baud, speed change failed 0x%08lx\n", BCMH4_UART_BAUD, Status);
        return STATUS_SUCCESS;
    }
    Dev->ControllerBaudRate = Rates[Index];
    Status = BcmH4SetHostBaudRate(Dev, Rates[Index]);
    if (!NT_SUCCESS(Status))
        DPRINT1("BCMH4BT: host UART not switched to %lu baud: 0x%08lx\n", Rates[Index], Status);
    else
        DPRINT("BCMH4BT: UART at %lu baud\n", Rates[Index]);
    return Status;
}

VOID
BcmH4RestoreBaudRate(
    _In_ PBCMH4_DEVICE Dev)
{
    UCHAR Parameters[6];
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Dev->Ready);
    if (Dev->Uart == NULL || Dev->ControllerBaudRate == BCMH4_UART_BAUD)
        return;

    /* Without a power line the controller keeps its rate, so the next bring-up must find it at the initial one */
    Parameters[0] = 0;
    Parameters[1] = 0;
    Parameters[2] = (UCHAR)BCMH4_UART_BAUD;
    Parameters[3] = (UCHAR)(BCMH4_UART_BAUD >> 8);
    Parameters[4] = (UCHAR)(BCMH4_UART_BAUD >> 16);
    Parameters[5] = (UCHAR)(BCMH4_UART_BAUD >> 24);
    Status = BcmH4HciCommand(Dev, BCMH4_OP_UPDATE_BAUDRATE, Parameters, sizeof(Parameters), NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BCMH4BT: controller left at %lu baud, speed change failed 0x%08lx\n", Dev->ControllerBaudRate, Status);
        return;
    }
    Dev->ControllerBaudRate = BCMH4_UART_BAUD;
    BcmH4SetHostBaudRate(Dev, BCMH4_UART_BAUD);
}

static
VOID
BcmH4ProgramAddress(
    _In_ PBCMH4_DEVICE Dev)
{
    const BCMH4_CHIP *Chip;
    UCHAR Result[1 + BCMH4_BD_ADDR_LENGTH];
    ULONG Length;
    NTSTATUS Status;

    if (!Dev->HavePlatformAddress)
        return;
    Chip = BcmH4FindChip(Dev->LmpSubversion);
    if (!Chip)
        return;
    Status = BcmH4HciCommand(Dev, BCMH4_OP_READ_BD_ADDR, NULL, 0, Result, sizeof(Result), &Length);
    if (!NT_SUCCESS(Status) || Length < sizeof(Result) ||
        RtlCompareMemory(Result + 1, Chip->DefaultAddress, sizeof(Chip->DefaultAddress)) != sizeof(Chip->DefaultAddress))
    {
        return;
    }
    Status = BcmH4HciCommand(Dev, BCMH4_OP_WRITE_BD_ADDR, Dev->PlatformAddress, BCMH4_BD_ADDR_LENGTH, NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BCMH4BT: platform address %02x:%02x:%02x:%02x:%02x:%02x not programmed: 0x%08lx\n",
                Dev->PlatformAddress[5], Dev->PlatformAddress[4], Dev->PlatformAddress[3],
                Dev->PlatformAddress[2], Dev->PlatformAddress[1], Dev->PlatformAddress[0], Status);
        return;
    }
    DPRINT("BCMH4BT: platform address %02x:%02x:%02x:%02x:%02x:%02x programmed\n",
            Dev->PlatformAddress[5], Dev->PlatformAddress[4], Dev->PlatformAddress[3],
            Dev->PlatformAddress[2], Dev->PlatformAddress[1], Dev->PlatformAddress[0]);
}

#define BCMH4_CHIP_ENTRY(Subversion, Name, A0, A1, A2, A3, A4, A5) \
    { Subversion, BCMH4_FIRMWARE_DIRECTORY Name L".hcd", L"BCMH4BT\\" Name, L"Broadcom " Name L" Bluetooth Radio", { A0, A1, A2, A3, A4, A5 } }

/* The ROM firmware's LMP subversion names the chip, and the ROM reports its default address until one is programmed */
static const BCMH4_CHIP BcmH4Chips[] =
{
    BCMH4_CHIP_ENTRY(0x2209, L"BCM43430A1", 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA),
    BCMH4_CHIP_ENTRY(0x6119, L"BCM4345C0", 0xAC, 0x1F, 0x00, 0xC0, 0x45, 0x43),
};

const BCMH4_CHIP *
BcmH4FindChip(
    _In_ USHORT LmpSubversion)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(BcmH4Chips); Index++)
    {
        if (BcmH4Chips[Index].LmpSubversion == LmpSubversion)
            return &BcmH4Chips[Index];
    }

    return NULL;
}

NTSTATUS
BcmH4InitializeController(
    _In_ PBCMH4_DEVICE Dev)
{
    const BCMH4_CHIP *Chip;
    PUCHAR Patch;
    ULONG PatchLength;
    NTSTATUS Status;

    Dev->ControllerBaudRate = BCMH4_UART_BAUD;
    Status = BcmH4HciCommand(Dev, BCMH4_OP_RESET, NULL, 0, NULL, 0, NULL);
    if (NT_SUCCESS(Status))
        Status = BcmH4ReadVersion(Dev);
    if (!NT_SUCCESS(Status))
        return Status;

    Chip = BcmH4FindChip(Dev->LmpSubversion);
    Status = Chip ? BcmH4LoadFile(Chip->PatchPath, &Patch, &PatchLength) : STATUS_NOT_FOUND;
    if (!NT_SUCCESS(Status))
    {
        /* FIXME: without the patch RAM file the controller runs its ROM firmware */
        DPRINT1("BCMH4BT: patch file unavailable 0x%08lx, running the ROM firmware\n", Status);
        Status = BcmH4RaiseBaudRate(Dev);
        if (NT_SUCCESS(Status))
            BcmH4ProgramAddress(Dev);
        return Status;
    }

    Status = BcmH4RaiseBaudRate(Dev);
    if (NT_SUCCESS(Status))
        Status = BcmH4DownloadPatch(Dev, Patch, PatchLength);
    ExFreePoolWithTag(Patch, BCMH4_TAG);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The patched firmware restarts at the initial UART speed. */
    Dev->ControllerBaudRate = BCMH4_UART_BAUD;
    Status = BcmH4SetHostBaudRate(Dev, BCMH4_UART_BAUD);
    if (!NT_SUCCESS(Status))
        return Status;
    BcmH4ResetParser(Dev);
    Status = BcmH4HciCommand(Dev, BCMH4_OP_RESET, NULL, 0, NULL, 0, NULL);
    if (NT_SUCCESS(Status))
        Status = BcmH4ReadVersion(Dev);
    if (NT_SUCCESS(Status))
        Status = BcmH4RaiseBaudRate(Dev);
    if (NT_SUCCESS(Status))
        BcmH4ProgramAddress(Dev);
    return Status;
}
