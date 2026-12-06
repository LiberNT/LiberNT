/*
 * PROJECT:     LiberNT Boot Configuration Data Device Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encoding and decoding of BCD device elements
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <strsafe.h>
#include <bcddev.h>

#define DEV_TYPE            0x00
#define DEV_FLAGS           0x04
#define DEV_SIZE            0x08
#define DEV_DATA            0x10
#define DEV_PART_ID         (DEV_DATA + 0x00)
#define DEV_PART_STYLE      (DEV_DATA + 0x14)
#define DEV_PART_DISK       (DEV_DATA + 0x18)
#define DEV_PART_SIZE       0x48
#define DEV_DISK_TYPE       (DEV_DATA + 0x00)
#define DEV_FILE            (DEV_DATA + 0x18)
#define FILE_VERSION_OFS    0x00
#define FILE_LENGTH_OFS     0x04
#define FILE_TYPE_OFS       0x08
#define FILE_PARENT_OFS     0x0C

#define TYPE_DISK           0
#define TYPE_BOOT           5
#define TYPE_PARTITION      6
#define DISK_FLAGS_RAMDISK  1
#define DISK_RAMDISK        3
#define FILE_VERSION        1
#define FILE_PATH           5
#define STYLE_GPT           0
#define STYLE_MBR           1
#define LAYOUT_PARTITIONS   128

static ULONG
ReadUlong(
    _In_reads_bytes_(sizeof(ULONG)) const BYTE* Data)
{
    ULONG Value;

    CopyMemory(&Value, Data, sizeof(Value));
    return Value;
}

static VOID
WriteUlong(
    _Out_writes_bytes_(sizeof(ULONG)) PBYTE Data,
    _In_ ULONG Value)
{
    CopyMemory(Data, &Value, sizeof(Value));
}

DWORD
BcdDevBuildBoot(
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size)
{
    if (*Size < BCDDEV_PARTITION_SIZE)
        return ERROR_INSUFFICIENT_BUFFER;

    ZeroMemory(Element, BCDDEV_PARTITION_SIZE);
    WriteUlong(Element + BCDDEV_HEADER_SIZE + DEV_TYPE, TYPE_BOOT);
    WriteUlong(Element + BCDDEV_HEADER_SIZE + DEV_SIZE, DEV_PART_SIZE);
    *Size = BCDDEV_PARTITION_SIZE;
    return ERROR_SUCCESS;
}

DWORD
BcdDevBuildPartition(
    _In_ const BCDDEV_PARTITION* Partition,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size)
{
    PBYTE Device = Element + BCDDEV_HEADER_SIZE;

    if (*Size < BCDDEV_PARTITION_SIZE)
        return ERROR_INSUFFICIENT_BUFFER;
    if (Partition->Style != PARTITION_STYLE_MBR && Partition->Style != PARTITION_STYLE_GPT)
        return ERROR_NOT_SUPPORTED;

    ZeroMemory(Element, BCDDEV_PARTITION_SIZE);
    WriteUlong(Device + DEV_TYPE, TYPE_PARTITION);
    WriteUlong(Device + DEV_SIZE, DEV_PART_SIZE);
    if (Partition->Style == PARTITION_STYLE_GPT)
    {
        CopyMemory(Device + DEV_PART_ID, &Partition->PartitionId, sizeof(GUID));
        WriteUlong(Device + DEV_PART_STYLE, STYLE_GPT);
        CopyMemory(Device + DEV_PART_DISK, &Partition->DiskId, sizeof(GUID));
    }
    else
    {
        CopyMemory(Device + DEV_PART_ID, &Partition->Offset, sizeof(ULONGLONG));
        WriteUlong(Device + DEV_PART_STYLE, STYLE_MBR);
        WriteUlong(Device + DEV_PART_DISK, Partition->Signature);
    }
    *Size = BCDDEV_PARTITION_SIZE;
    return ERROR_SUCCESS;
}

DWORD
BcdDevBuildRamdisk(
    _In_opt_ const GUID* Options,
    _In_reads_bytes_(ParentSize) const BYTE* Parent,
    _In_ DWORD ParentSize,
    _In_ PCWSTR Path,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size)
{
    PBYTE Device = Element + BCDDEV_HEADER_SIZE;
    SIZE_T PathChars;
    DWORD ParentDevice, PathBytes, FileLength, Total;

    if (ParentSize < BCDDEV_HEADER_SIZE + DEV_DATA)
        return ERROR_INVALID_PARAMETER;
    ParentDevice = ReadUlong(Parent + BCDDEV_HEADER_SIZE + DEV_SIZE);
    if (ParentDevice < DEV_DATA || BCDDEV_HEADER_SIZE + ParentDevice > ParentSize)
        return ERROR_INVALID_PARAMETER;
    if (FAILED(StringCchLengthW(Path, BCDDEV_ELEMENT_MAX / sizeof(WCHAR), &PathChars)))
        return ERROR_INVALID_PARAMETER;

    PathBytes = (DWORD)((PathChars + 1) * sizeof(WCHAR));
    FileLength = FILE_PARENT_OFS + ParentDevice + PathBytes;
    Total = BCDDEV_HEADER_SIZE + DEV_FILE + FileLength;
    if (*Size < Total)
        return ERROR_INSUFFICIENT_BUFFER;

    ZeroMemory(Element, Total);
    if (Options)
        CopyMemory(Element, Options, sizeof(GUID));
    WriteUlong(Device + DEV_TYPE, TYPE_DISK);
    WriteUlong(Device + DEV_FLAGS, DISK_FLAGS_RAMDISK);
    WriteUlong(Device + DEV_SIZE, Total - BCDDEV_HEADER_SIZE);
    WriteUlong(Device + DEV_DISK_TYPE, DISK_RAMDISK);
    WriteUlong(Device + DEV_FILE + FILE_VERSION_OFS, FILE_VERSION);
    WriteUlong(Device + DEV_FILE + FILE_LENGTH_OFS, FileLength);
    WriteUlong(Device + DEV_FILE + FILE_TYPE_OFS, FILE_PATH);
    CopyMemory(Device + DEV_FILE + FILE_PARENT_OFS, Parent + BCDDEV_HEADER_SIZE, ParentDevice);
    CopyMemory(Device + DEV_FILE + FILE_PARENT_OFS + ParentDevice, Path, PathBytes);
    *Size = Total;
    return ERROR_SUCCESS;
}

DWORD
BcdDevQueryVolume(
    _In_ PCWSTR VolumePath,
    _Out_ PBCDDEV_PARTITION Partition)
{
    PARTITION_INFORMATION_EX Info;
    STORAGE_DEVICE_NUMBER Number;
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    WCHAR Disk[64];
    DWORD Size = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[LAYOUT_PARTITIONS]), Returned, Error;
    HANDLE Handle;

    ZeroMemory(Partition, sizeof(*Partition));
    Handle = CreateFileW(VolumePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    Error = (DeviceIoControl(Handle, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, &Info, sizeof(Info), &Returned, NULL) &&
             DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned,
                             NULL)) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(Handle);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Info.PartitionStyle != PARTITION_STYLE_MBR && Info.PartitionStyle != PARTITION_STYLE_GPT)
        return ERROR_NOT_SUPPORTED;
    if (FAILED(StringCchPrintfW(Disk, ARRAYSIZE(Disk), L"\\\\.\\PhysicalDrive%lu", Number.DeviceNumber)))
        return ERROR_BUFFER_OVERFLOW;

    Layout = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Layout)
        return ERROR_NOT_ENOUGH_MEMORY;
    Handle = CreateFileW(Disk, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
    }
    else
    {
        Error = DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, Layout, Size, &Returned, NULL)
            ? ERROR_SUCCESS : GetLastError();
        CloseHandle(Handle);
    }
    if (Error == ERROR_SUCCESS && Layout->PartitionStyle != Info.PartitionStyle)
        Error = ERROR_INVALID_DATA;
    if (Error == ERROR_SUCCESS)
    {
        Partition->Style = Info.PartitionStyle;
        if (Info.PartitionStyle == PARTITION_STYLE_GPT)
        {
            Partition->PartitionId = Info.Gpt.PartitionId;
            Partition->DiskId = Layout->Gpt.DiskId;
        }
        else
        {
            Partition->Offset = (ULONGLONG)Info.StartingOffset.QuadPart;
            Partition->Signature = Layout->Mbr.Signature;
        }
    }
    HeapFree(GetProcessHeap(), 0, Layout);
    return Error;
}

static BOOL
ParseDevice(
    _In_reads_bytes_(Size) const BYTE* Device,
    _In_ DWORD Size,
    _In_ BOOL Nested,
    _Inout_ PBCDDEV_INFO Info,
    _Out_ PBCDDEV_KIND Kind)
{
    const BYTE* File;
    DWORD DeviceSize, FileLength, ParentSize;
    BCDDEV_KIND ParentKind;

    *Kind = BcdDevUnknown;
    if (Size < DEV_DATA)
        return FALSE;
    DeviceSize = ReadUlong(Device + DEV_SIZE);
    if (DeviceSize < DEV_DATA || DeviceSize > Size)
        return FALSE;

    switch (ReadUlong(Device + DEV_TYPE))
    {
        case TYPE_BOOT:
            *Kind = BcdDevBoot;
            return TRUE;

        case TYPE_PARTITION:
            if (DeviceSize < DEV_PART_SIZE)
                return FALSE;
            switch (ReadUlong(Device + DEV_PART_STYLE))
            {
                case STYLE_GPT:
                    Info->Partition.Style = PARTITION_STYLE_GPT;
                    CopyMemory(&Info->Partition.PartitionId, Device + DEV_PART_ID, sizeof(GUID));
                    CopyMemory(&Info->Partition.DiskId, Device + DEV_PART_DISK, sizeof(GUID));
                    break;
                case STYLE_MBR:
                    Info->Partition.Style = PARTITION_STYLE_MBR;
                    CopyMemory(&Info->Partition.Offset, Device + DEV_PART_ID, sizeof(ULONGLONG));
                    Info->Partition.Signature = ReadUlong(Device + DEV_PART_DISK);
                    break;
                default:
                    return FALSE;
            }
            *Kind = BcdDevPartition;
            return TRUE;

        case TYPE_DISK:
            if (Nested || DeviceSize < DEV_FILE + FILE_PARENT_OFS + DEV_DATA ||
                ReadUlong(Device + DEV_DISK_TYPE) != DISK_RAMDISK)
            {
                return FALSE;
            }
            File = Device + DEV_FILE;
            FileLength = ReadUlong(File + FILE_LENGTH_OFS);
            if (ReadUlong(File + FILE_VERSION_OFS) != FILE_VERSION || ReadUlong(File + FILE_TYPE_OFS) != FILE_PATH ||
                FileLength < FILE_PARENT_OFS + DEV_DATA || FileLength > DeviceSize - DEV_FILE)
            {
                return FALSE;
            }
            if (!ParseDevice(File + FILE_PARENT_OFS, FileLength - FILE_PARENT_OFS, TRUE, Info, &ParentKind))
                return FALSE;
            ParentSize = ReadUlong(File + FILE_PARENT_OFS + DEV_SIZE);
            Info->ParentKind = ParentKind;
            Info->Path = (PCWSTR)(File + FILE_PARENT_OFS + ParentSize);
            Info->PathChars = (FileLength - FILE_PARENT_OFS - ParentSize) / sizeof(WCHAR);
            while (Info->PathChars != 0 && Info->Path[Info->PathChars - 1] == UNICODE_NULL)
                Info->PathChars--;
            *Kind = BcdDevRamdisk;
            return TRUE;
    }
    return FALSE;
}

BOOL
BcdDevParse(
    _In_reads_bytes_(Size) const BYTE* Element,
    _In_ DWORD Size,
    _Out_ PBCDDEV_INFO Info)
{
    ZeroMemory(Info, sizeof(*Info));
    if (Size < BCDDEV_HEADER_SIZE)
        return FALSE;
    CopyMemory(&Info->Options, Element, sizeof(GUID));
    return ParseDevice(Element + BCDDEV_HEADER_SIZE, Size - BCDDEV_HEADER_SIZE, FALSE, Info, &Info->Kind);
}

BOOL
BcdDevSamePartition(
    _In_ const BCDDEV_PARTITION* First,
    _In_ const BCDDEV_PARTITION* Second)
{
    if (First->Style != Second->Style)
        return FALSE;
    if (First->Style == PARTITION_STYLE_GPT)
    {
        return IsEqualGUID(&First->PartitionId, &Second->PartitionId) &&
               IsEqualGUID(&First->DiskId, &Second->DiskId);
    }
    return First->Offset == Second->Offset && First->Signature == Second->Signature;
}
