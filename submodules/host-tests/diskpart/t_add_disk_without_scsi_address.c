/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     diskpart lists a disk whose class driver does not answer IOCTL_SCSI_GET_ADDRESS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>
#include <wctype.h>   /* partlist.c calls iswalpha; the host C library does not pull it in on its own */
#include "base/system/diskpart/diskpart.h"

/* diskpart reads the process heap through RtlGetProcessHeap(), a macro over NtCurrentPeb().
   The test gives it a process environment block of its own, the way mscoree.runtime_choice does. */
static struct _TEST_PEB { HANDLE ProcessHeap; } TestPeb = { (HANDLE)(ULONG_PTR)0x1234 };
#undef NtCurrentPeb
#define NtCurrentPeb() (&TestPeb)

#include "base/system/diskpart/partlist.c"

#include <hostcheck.h>

/* What the class driver of the disk under test answers, and what GetDriverName asked for */
static BOOLEAN ScsiAddressAnswered;
static ULONG ScsiPortQueries;
static WCHAR LastScsiPortKey[64];
static ULONG SectorReads;

/* AddDiskToList hands the disk entry and its layout buffer to DiskListHead, so those two stay
   allocated. Anything else still live when the call returns is a leak. */
#define MAX_LIVE_BLOCKS 8
static PVOID LivePointers[MAX_LIVE_BLOCKS];
static ULONG LiveCount;

static VOID TrackAlloc(PVOID Memory)
{
    HOST_CHECK(LiveCount < MAX_LIVE_BLOCKS);
    LivePointers[LiveCount++] = Memory;
}

static VOID TrackFree(PVOID Memory)
{
    ULONG Index;

    for (Index = 0; Index < LiveCount; Index++)
    {
        if (LivePointers[Index] == Memory)
        {
            LivePointers[Index] = LivePointers[--LiveCount];
            return;
        }
    }

    HOST_CHECK_MSG(FALSE, "freed %p, which nothing allocated", Memory);
}

PVOID NTAPI RtlAllocateHeap(HANDLE HeapHandle, ULONG Flags, SIZE_T Size)
{
    PVOID Memory = calloc(1, Size);

    HOST_CHECK(Memory != NULL);
    TrackAlloc(Memory);
    return Memory;
}

ULONG NTAPI RtlFreeHeap(HANDLE HeapHandle, ULONG Flags, PVOID Memory)
{
    TrackFree(Memory);
    free(Memory);
    return TRUE;
}

PVOID NTAPI RtlReAllocateHeap(HANDLE HeapHandle, ULONG Flags, PVOID Memory, SIZE_T Size)
{
    PVOID Reallocated;

    TrackFree(Memory);
    Reallocated = realloc(Memory, Size);
    HOST_CHECK(Reallocated != NULL);
    TrackAlloc(Reallocated);
    return Reallocated;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE FileHandle,
                                     HANDLE Event,
                                     PIO_APC_ROUTINE ApcRoutine,
                                     PVOID ApcContext,
                                     PIO_STATUS_BLOCK IoStatusBlock,
                                     ULONG IoControlCode,
                                     PVOID InputBuffer,
                                     ULONG InputBufferLength,
                                     PVOID OutputBuffer,
                                     ULONG OutputBufferLength)
{
    switch (IoControlCode)
    {
        case IOCTL_DISK_GET_DRIVE_GEOMETRY:
        {
            PDISK_GEOMETRY Geometry = OutputBuffer;
            HOST_CHECK(OutputBufferLength >= sizeof(*Geometry));
            Geometry->Cylinders.QuadPart = 256;
            Geometry->MediaType = RemovableMedia;
            Geometry->TracksPerCylinder = 64;
            Geometry->SectorsPerTrack = 32;
            Geometry->BytesPerSector = 512;
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = sizeof(*Geometry);
            return STATUS_SUCCESS;
        }
        case IOCTL_SCSI_GET_ADDRESS:
        {
            PSCSI_ADDRESS Address = OutputBuffer;
            if (!ScsiAddressAnswered)
            {
                /* The class driver of an SD or eMMC disk does not implement it */
                IoStatusBlock->Status = STATUS_INVALID_DEVICE_REQUEST;
                return STATUS_INVALID_DEVICE_REQUEST;
            }
            HOST_CHECK(OutputBufferLength >= sizeof(*Address));
            Address->PortNumber = 1;
            Address->PathId = 0;
            Address->TargetId = 0;
            Address->Lun = 0;
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = sizeof(*Address);
            return STATUS_SUCCESS;
        }
        case IOCTL_DISK_GET_LENGTH_INFO:
        {
            PGET_LENGTH_INFORMATION LengthInfo = OutputBuffer;
            HOST_CHECK(OutputBufferLength >= sizeof(*LengthInfo));
            LengthInfo->Length.QuadPart = 128 * 1024 * 1024;
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = sizeof(*LengthInfo);
            return STATUS_SUCCESS;
        }
        case IOCTL_DISK_GET_DRIVE_LAYOUT_EX:
        {
            PDRIVE_LAYOUT_INFORMATION_EX Layout = OutputBuffer;
            HOST_CHECK(OutputBufferLength >= sizeof(*Layout));
            Layout->PartitionStyle = PARTITION_STYLE_RAW;
            Layout->PartitionCount = 0;
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = sizeof(*Layout);
            return STATUS_SUCCESS;
        }
        default:
            /* The SD class driver does not answer IOCTL_STORAGE_QUERY_PROPERTY either */
            IoStatusBlock->Status = STATUS_NOT_SUPPORTED;
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS NTAPI NtReadFile(HANDLE FileHandle,
                          HANDLE Event,
                          PIO_APC_ROUTINE ApcRoutine,
                          PVOID ApcContext,
                          PIO_STATUS_BLOCK IoStatusBlock,
                          PVOID Buffer,
                          ULONG Length,
                          PLARGE_INTEGER ByteOffset,
                          PULONG Key)
{
    SectorReads++;
    /* No partition table: an all-zero first sector leaves the partition style RAW */
    memset(Buffer, 0, Length);
    IoStatusBlock->Status = STATUS_SUCCESS;
    IoStatusBlock->Information = Length;
    return STATUS_SUCCESS;
}

BOOL WINAPI GetFirmwareType(PFIRMWARE_TYPE FirmwareType)
{
    *FirmwareType = FirmwareTypeUefi;
    return TRUE;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo,
                                      PCWSTR Path,
                                      PRTL_QUERY_REGISTRY_TABLE QueryTable,
                                      PVOID Context,
                                      PVOID Environment)
{
    ScsiPortQueries++;
    HOST_CHECK(wcslen(Path) < ARRAYSIZE(LastScsiPortKey));
    wcscpy(LastScsiPortKey, Path);
    /* A disk without a SCSI address has no \Scsi\Scsi Port key to find */
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static VOID RunDisk(ULONG DiskNumber, BOOLEAN Scsi)
{
    ScsiAddressAnswered = Scsi;
    ScsiPortQueries = 0;
    LastScsiPortKey[0] = L'\0';
    LiveCount = 0;
    SectorReads = 0;

    /* The two list heads the real caller initializes before enumerating */
    InitializeListHead(&DiskListHead);
    InitializeListHead(&BiosDiskListHead);

    AddDiskToList((HANDLE)(ULONG_PTR)0x100, DiskNumber);
}

/* The entry AddDiskToList put first in the list, or NULL when it put none. The empty list is
   reported here and the caller must return: CONTAINING_RECORD of the list head itself would
   inspect a disk entry that does not exist. */
static PDISKENTRY ListedDisk(VOID)
{
    HOST_CHECK(DiskListHead.Flink != &DiskListHead);
    if (DiskListHead.Flink == &DiskListHead)
    {
        return NULL;
    }
    return CONTAINING_RECORD(DiskListHead.Flink, DISKENTRY, ListEntry);
}

/* The SD card case: the disk stays in the list, and no SCSI address is invented for it */
static VOID CheckDiskWithoutAddress(VOID)
{
    PDISKENTRY DiskEntry;
    ULONG Index;

    HOST_CHECK(SectorReads == 1);
    DiskEntry = ListedDisk();
    if (DiskEntry == NULL)
    {
        return;
    }

    HOST_CHECK(DiskEntry->DiskNumber == 1);
    HOST_CHECK(DiskEntry->HasScsiAddress == FALSE);
    HOST_CHECK(DiskEntry->Port == 0);
    HOST_CHECK(DiskEntry->PathId == 0);
    HOST_CHECK(DiskEntry->TargetId == 0);
    HOST_CHECK(DiskEntry->Lun == 0);
    HOST_CHECK(DiskEntry->DriverName.Buffer == NULL);
    HOST_CHECK(DiskEntry->BytesPerSector == 512);
    HOST_CHECK(DiskEntry->SectorCount.QuadPart == 128 * 1024 * 1024 / 512);
    HOST_CHECK(DiskEntry->PartitionStyle == PARTITION_STYLE_RAW);
    HOST_CHECK(ScsiPortQueries == 0);
    HOST_CHECK(LiveCount == 2);
    for (Index = 0; Index < LiveCount; Index++)
        HOST_CHECK(LivePointers[Index] == DiskEntry || LivePointers[Index] == DiskEntry->LayoutBuffer);
}

/* The SCSI disk case: the same call keeps the address it was given */
static VOID CheckScsiDisk(VOID)
{
    PDISKENTRY DiskEntry;
    ULONG Index;

    DiskEntry = ListedDisk();
    if (DiskEntry == NULL)
    {
        return;
    }

    HOST_CHECK(DiskEntry->HasScsiAddress == TRUE);
    HOST_CHECK(DiskEntry->Port == 1);
    HOST_CHECK(ScsiPortQueries == 1);
    HOST_CHECK(wcscmp(LastScsiPortKey, L"\\Scsi\\Scsi Port 1") == 0);
    HOST_CHECK(LiveCount == 2);
    for (Index = 0; Index < LiveCount; Index++)
        HOST_CHECK(LivePointers[Index] == DiskEntry || LivePointers[Index] == DiskEntry->LayoutBuffer);
}

int main(void)
{
    RunDisk(1, FALSE);
    CheckDiskWithoutAddress();

    RunDisk(0, TRUE);
    CheckScsiDisk();

    return HOST_CHECK_DONE();
}
