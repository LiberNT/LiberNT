/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FileFsFullSizeInformationEx on the NTFS system volume, queried from kernel mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

static
NTSTATUS
OpenSystemRoot(
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwOpenFile(Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &IoStatus,
                      FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
}

static
BOOLEAN
IsNtfs(
    _In_ HANDLE Handle)
{
    UCHAR Storage[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + 32 * sizeof(WCHAR)];
    PFILE_FS_ATTRIBUTE_INFORMATION Attribute = (PFILE_FS_ATTRIBUTE_INFORMATION)Storage;
    UNICODE_STRING Name;
    UNICODE_STRING Ntfs = RTL_CONSTANT_STRING(L"NTFS");
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, Attribute, sizeof(Storage), FileFsAttributeInformation);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Name.Buffer = Attribute->FileSystemName;
    Name.Length = (USHORT)min(Attribute->FileSystemNameLength, sizeof(Storage) - FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName));
    Name.MaximumLength = Name.Length;
    return RtlEqualUnicodeString(&Name, &Ntfs, TRUE);
}

static
VOID
CheckLength(
    _In_ HANDLE Handle,
    _In_ ULONG Length,
    _In_ PFILE_FS_FULL_SIZE_INFORMATION FullSize)
{
    const ULONGLONG Sentinel = 0xccccccccccccccccULL;
    struct
    {
        FILE_FS_FULL_SIZE_INFORMATION_EX Information;
        ULONGLONG Tail;
    } Buffer;
    const FILE_FS_FULL_SIZE_INFORMATION_EX *Information = &Buffer.Information;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    RtlFillMemory(&Buffer, sizeof(Buffer), 0xcc);
    RtlFillMemory(&IoStatus, sizeof(IoStatus), 0xcc);
    Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, &Buffer, Length, FileFsFullSizeInformationEx);
    ok_eq_ulonglong(Buffer.Tail, Sentinel);
    if (Length < sizeof(*Information))
    {
        ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
        ok_eq_hex(IoStatus.Status, STATUS_BUFFER_OVERFLOW);
        ok_eq_size(IoStatus.Information, Length);
        ok_eq_uint(((PUCHAR)&Buffer)[Length], 0xcc);
        if (Length >= sizeof(ULONGLONG))
            ok(Information->ActualTotalAllocationUnits != Sentinel, "Length %lu wrote nothing\n", Length);
        else
            ok_eq_ulonglong(Information->ActualTotalAllocationUnits, Sentinel);
        return;
    }
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_size(IoStatus.Information, sizeof(*Information));
    ok_eq_ulonglong(Information->CallerTotalAllocationUnits, (ULONGLONG)FullSize->TotalAllocationUnits.QuadPart);
    ok_eq_ulong(Information->SectorsPerAllocationUnit, FullSize->SectorsPerAllocationUnit);
    ok_eq_ulong(Information->BytesPerSector, FullSize->BytesPerSector);
    ok(Information->ActualAvailableAllocationUnits <= Information->ActualTotalAllocationUnits, "Actual available units exceed the actual total\n");
    ok(Information->CallerAvailableAllocationUnits <= Information->CallerTotalAllocationUnits, "Caller available units exceed the caller total\n");
    ok(Information->VolumeStorageReserveAllocationUnits <= Information->TotalReservedAllocationUnits, "The storage reserve exceeds the total reserve\n");
    ok_eq_ulonglong(Information->UsedAllocationUnits + Information->TotalReservedAllocationUnits + Information->ActualAvailableAllocationUnits,
                    Information->ActualTotalAllocationUnits);
}

START_TEST(IoVolumeFullSizeEx)
{
    ULONG Lengths[4];
    FILE_FS_FULL_SIZE_INFORMATION FullSize;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    Lengths[0] = 0;
    Lengths[1] = sizeof(FILE_FS_FULL_SIZE_INFORMATION_EX) - 1;
    Lengths[2] = sizeof(FILE_FS_FULL_SIZE_INFORMATION_EX);
    Lengths[3] = sizeof(FILE_FS_FULL_SIZE_INFORMATION_EX) + sizeof(ULONGLONG);

    Status = OpenSystemRoot(&Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    if (!IsNtfs(Handle))
    {
        skip(FALSE, "The system volume does not use NTFS\n");
        ZwClose(Handle);
        return;
    }

    Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, &FullSize, sizeof(FullSize), FileFsFullSizeInformation);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Lengths); ++Index)
            CheckLength(Handle, Lengths[Index], &FullSize);
    }
    ZwClose(Handle);
}
