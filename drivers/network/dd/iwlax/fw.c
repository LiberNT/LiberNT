/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Firmware file selection, loading and TLV parsing
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

#define IWL_FW_DIRECTORY        L"\\SystemRoot\\System32\\drivers\\intel\\"
#define IWL_FW_MAX_SIZE         (8 * 1024 * 1024)

static
NTSTATUS
IwlReadFile(
    _In_ PCWSTR Path,
    _Out_ PUCHAR *Buffer,
    _Out_ PULONG Size)
{
    UNICODE_STRING FileName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    FILE_STANDARD_INFORMATION FileInfo;
    HANDLE Handle;
    NTSTATUS Status;
    PUCHAR Data;
    ULONG Length;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *Buffer = NULL;
    *Size = 0;

    RtlInitUnicodeString(&FileName, Path);
    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle, GENERIC_READ | SYNCHRONIZE, &ObjectAttributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationFile(Handle, &IoStatus, &FileInfo, sizeof(FileInfo), FileStandardInformation);
    if (!NT_SUCCESS(Status) || FileInfo.EndOfFile.QuadPart <= 0 || FileInfo.EndOfFile.QuadPart > IWL_FW_MAX_SIZE)
    {
        ZwClose(Handle);
        return NT_SUCCESS(Status) ? STATUS_FILE_INVALID : Status;
    }

    Length = FileInfo.EndOfFile.LowPart;
    Data = IwlAllocate(Length);
    if (Data == NULL)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Data, Length, NULL, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status) || IoStatus.Information != Length)
    {
        IwlFree(Data);
        return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;
    }

    *Buffer = Data;
    *Size = Length;
    return STATUS_SUCCESS;
}

static
PCWSTR
IwlFirmwareName(
    _In_ PIWL_ADAPTER Adapter)
{
    if (CSR_HW_REV_TYPE(Adapter->HwRev) != IWL_CFG_MAC_TYPE_QU)
        return NULL;
    if (CSR_HW_RFID_TYPE(Adapter->HwRfId) != CSR_HW_RF_ID_TYPE_HR)
        return NULL;

    switch (CSR_HW_REV_STEP(Adapter->HwRev))
    {
        case 1:
            return L"iwlwifi-Qu-b0-hr-b0-77.ucode";
        case 2:
            return L"iwlwifi-Qu-c0-hr-b0-77.ucode";
        default:
            return NULL;
    }
}

static
NTSTATUS
IwlParseFirmware(
    _Inout_ PIWL_FIRMWARE Firmware)
{
    const IWL_UCODE_HEADER *Header;
    ULONG Offset;

    if (Firmware->FileLength < sizeof(IWL_UCODE_HEADER))
        return STATUS_INVALID_IMAGE_FORMAT;

    Header = (const IWL_UCODE_HEADER *)Firmware->File;
    if (Header->Zero != 0 || Header->Magic != IWL_UCODE_MAGIC)
        return STATUS_INVALID_IMAGE_FORMAT;
    Firmware->Version = Header->Version;
    Firmware->Build = Header->Build;

    Offset = sizeof(IWL_UCODE_HEADER);
    while (Offset + sizeof(IWL_UCODE_TLV) <= Firmware->FileLength)
    {
        const IWL_UCODE_TLV *Tlv = (const IWL_UCODE_TLV *)(Firmware->File + Offset);
        const UCHAR *Data = (const UCHAR *)(Tlv + 1);
        ULONG Length = Tlv->Length;
        ULONG PaddedLength = ALIGN_UP_BY(Length, sizeof(ULONG));

        if (PaddedLength < Length || PaddedLength > Firmware->FileLength - Offset - sizeof(IWL_UCODE_TLV))
            return STATUS_INVALID_IMAGE_FORMAT;

        switch (Tlv->Type)
        {
            case IWL_UCODE_TLV_SEC_RT:
                if (Length < sizeof(ULONG) || Firmware->SectionCount >= RTL_NUMBER_OF(Firmware->Sections))
                    return STATUS_INVALID_IMAGE_FORMAT;
                Firmware->Sections[Firmware->SectionCount].Offset = *(const ULONG UNALIGNED *)Data;
                Firmware->Sections[Firmware->SectionCount].Data = Data + sizeof(ULONG);
                Firmware->Sections[Firmware->SectionCount].Length = Length - sizeof(ULONG);
                Firmware->SectionCount++;
                break;

            case IWL_UCODE_TLV_PAGING:
                if (Length != sizeof(ULONG))
                    return STATUS_INVALID_IMAGE_FORMAT;
                Firmware->PagingSize = *(const ULONG UNALIGNED *)Data;
                if (Firmware->PagingSize & (IWL_PAGING_BLOCK_SIZE - 1))
                    return STATUS_INVALID_IMAGE_FORMAT;
                break;

            case IWL_UCODE_TLV_PHY_SKU:
                if (Length != sizeof(ULONG))
                    return STATUS_INVALID_IMAGE_FORMAT;
                Firmware->PhySku = *(const ULONG UNALIGNED *)Data;
                break;

            case IWL_UCODE_TLV_FW_VERSION:
                if (Length != sizeof(Firmware->FwVersion))
                    return STATUS_INVALID_IMAGE_FORMAT;
                RtlCopyMemory(Firmware->FwVersion, Data, sizeof(Firmware->FwVersion));
                break;

            case IWL_UCODE_TLV_API_CHANGES_SET:
            case IWL_UCODE_TLV_ENABLED_CAPABILITIES:
            {
                const IWL_UCODE_API UNALIGNED *Api = (const IWL_UCODE_API UNALIGNED *)Data;
                PULONG Bits = Tlv->Type == IWL_UCODE_TLV_API_CHANGES_SET ? Firmware->Api : Firmware->Capabilities;

                if (Length != sizeof(IWL_UCODE_API))
                    return STATUS_INVALID_IMAGE_FORMAT;
                if (Api->Index < IWL_UCODE_CAPA_WORDS)
                    Bits[Api->Index] |= Api->Flags;
                break;
            }

            case IWL_UCODE_TLV_CMD_VERSIONS:
            {
                ULONG Count = Length / sizeof(IWL_FW_CMD_VERSION);

                if (Length % sizeof(IWL_FW_CMD_VERSION) != 0 ||
                    Count > RTL_NUMBER_OF(Firmware->CmdVersions) - Firmware->CmdVersionCount)
                {
                    return STATUS_INVALID_IMAGE_FORMAT;
                }
                if (Count != 0)
                {
                    RtlCopyMemory(&Firmware->CmdVersions[Firmware->CmdVersionCount], Data, Length);
                    Firmware->CmdVersionCount += Count;
                }
                break;
            }

            default:
                break;
        }

        Offset += sizeof(IWL_UCODE_TLV) + PaddedLength;
    }

    if (Offset != Firmware->FileLength || Firmware->SectionCount == 0)
        return STATUS_INVALID_IMAGE_FORMAT;
    return STATUS_SUCCESS;
}

NTSTATUS
IwlFirmwareLoad(
    _In_ PIWL_ADAPTER Adapter)
{
    PIWL_FIRMWARE Firmware = &Adapter->Firmware;
    WCHAR Path[128];
    PCWSTR Name;
    NTSTATUS Status;

    ASSERT(Firmware->File == NULL);

    Name = IwlFirmwareName(Adapter);
    if (Name == NULL)
    {
        DPRINT1("IWLAX: no firmware for HW_REV 0x%08lx RF_ID 0x%08lx\n", Adapter->HwRev, Adapter->HwRfId);
        return STATUS_NOT_SUPPORTED;
    }

    Status = RtlStringCbPrintfW(Path, sizeof(Path), L"%s%s", IWL_FW_DIRECTORY, Name);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlReadFile(Path, &Firmware->File, &Firmware->FileLength);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: reading %S failed 0x%08lx\n", Path, Status);
        return Status;
    }

    Status = IwlParseFirmware(Firmware);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("IWLAX: %S is malformed\n", Path);
        IwlFirmwareRelease(Adapter);
        return Status;
    }

    DPRINT1("IWLAX: loaded %S: version %lu.%08lx.%lu, %lu sections, paging %lu bytes, %lu command versions, PHY SKU 0x%08lx\n",
            Name, Firmware->FwVersion[0], Firmware->FwVersion[1], Firmware->FwVersion[2],
            Firmware->SectionCount, Firmware->PagingSize, Firmware->CmdVersionCount, Firmware->PhySku);
    return STATUS_SUCCESS;
}

VOID
IwlFirmwareRelease(
    _In_ PIWL_ADAPTER Adapter)
{
    IwlFree(Adapter->Firmware.File);
    RtlZeroMemory(&Adapter->Firmware, sizeof(Adapter->Firmware));
}

UCHAR
IwlFirmwareCommandVersion(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ BOOLEAN Notification,
    _In_ UCHAR Default)
{
    PIWL_FIRMWARE Firmware = &Adapter->Firmware;
    ULONG Index;

    for (Index = 0; Index < Firmware->CmdVersionCount; Index++)
    {
        if (Firmware->CmdVersions[Index].Group == Group && Firmware->CmdVersions[Index].Command == Command)
        {
            return Notification ? Firmware->CmdVersions[Index].NotificationVersion
                                : Firmware->CmdVersions[Index].CommandVersion;
        }
    }
    return Default;
}

static
BOOLEAN
IwlTestBit(
    _In_reads_(IWL_UCODE_CAPA_WORDS) const ULONG *Bits,
    _In_ ULONG Bit)
{
    if (Bit / 32 >= IWL_UCODE_CAPA_WORDS)
        return FALSE;
    return (Bits[Bit / 32] & (1UL << (Bit % 32))) != 0;
}

BOOLEAN
IwlFirmwareHasCapability(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Capability)
{
    return IwlTestBit(Adapter->Firmware.Capabilities, Capability);
}

BOOLEAN
IwlFirmwareHasApi(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Api)
{
    return IwlTestBit(Adapter->Firmware.Api, Api);
}
