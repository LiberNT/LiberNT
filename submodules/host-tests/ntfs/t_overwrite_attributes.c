/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Recheck protected attributes under the NTFS overwrite lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/create.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static FileContextBlock File;
static StreamContextBlock Stream;
static ULONG Attributes, Reads, Listings, Truncations, Writes;
static NTSTATUS ReadStatus, BackingStatus;
static ULONGLONG Size;
static BOOLEAN Backed, Refreshed, Destroyed, InOverwrite;
static FileRecordHeader Original, Fresh;
static NtfsFileRecord *FreshRecord = (PNtfsFileRecord)&Fresh;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record)
{
    return (PFileRecordHeader)Record;
}

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return FALSE; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume DiskVolume) { return (PNtfsMasterFileTable)DiskVolume; }

NTSTATUS NtfsMasterFileTableGetFileRecordByReference(PNtfsMasterFileTable Mft, ULONGLONG Ref, PNtfsFileRecord *Record)
{
    HOST_CHECK(Ref == Stream.FileReference);
    *Record = FreshRecord;
    return STATUS_SUCCESS;
}

VOID NtfsFileRecordDestroy(PNtfsFileRecord Record)
{
    HOST_CHECK(Record == FreshRecord && !Destroyed);
    Destroyed = TRUE;
}

NTSTATUS NtfsFileRecordRefresh(PNtfsFileRecord Record, PNtfsFileRecord Source)
{
    HOST_CHECK(Record == File.FileRec && Source == FreshRecord && !Destroyed);
    Refreshed = TRUE;
    return STATUS_SUCCESS;
}

static VOID CheckLocks(VOID)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.PagingIoResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
}

NTSTATUS NtfsFileRecordDeleteExternalBacking(PNtfsFileRecord Record)
{
    HOST_CHECK(Record == File.FileRec);
    HOST_CHECK(Backed);
    if (InOverwrite)
    {
        CheckLocks();
        HOST_CHECK(Reads == 1 && Refreshed && Destroyed);
        HOST_CHECK(!Listings && !Truncations && !Writes);
        if (!NT_SUCCESS(BackingStatus))
            return BackingStatus;
    }
    Backed = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *Record, PNtfsFileBasicInformation Basic)
{
    CheckLocks();
    HOST_CHECK(Record == FreshRecord && !Destroyed);
    HOST_CHECK(!Truncations && !Writes);
    Reads++;
    RtlZeroMemory(Basic, sizeof(*Basic));
    Basic->FileAttributes = Attributes;
    return ReadStatus;
}

NTSTATUS NtfsFileRecordQueryDataStreams(NtfsFileRecord *Record, PNtfsDataStreamInformation Streams, PULONG Count)
{
    CheckLocks();
    HOST_CHECK(Record == File.FileRec && Refreshed && Destroyed);
    HOST_CHECK(Reads == 1 && !Truncations && !Writes);
    HOST_CHECK(!Backed);
    Listings++;
    if (*Count < 2)
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Streams, 2 * sizeof(*Streams));
    *Count = 1;
    if (Backed)
    {
        static const WCHAR Name[] = L"WofCompressedData";

        Streams[1].NameLength = ARRAYSIZE(Name) - 1;
        RtlCopyMemory(Streams[1].Name, Name, sizeof(Name));
        *Count = 2;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordDeleteNamedDataStream(PNtfsFileRecord Record, PWSTR Name)
{
    CheckLocks();
    HOST_CHECK_MSG(FALSE, "attempted to delete the backing stream");
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsFileRecordSetFileDataSize(NtfsFileRecord *Record, AttributeType Type, PWSTR Name, ULONGLONG NewSize)
{
    CheckLocks();
    HOST_CHECK(Record == File.FileRec);
    HOST_CHECK(Reads == 1 && Refreshed && !Writes);
    HOST_CHECK(!Backed && Listings == 1);
    HOST_CHECK(Type == TypeData && !Name && !NewSize);
    Truncations++;
    Size = NewSize;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetBasicInformation(NtfsFileRecord *Record, const NtfsFileBasicInformation *Basic)
{
    CheckLocks();
    HOST_CHECK(Record == File.FileRec);
    HOST_CHECK(Truncations == 1);
    HOST_CHECK(Basic->Fields == NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    Writes++;
    Attributes = Basic->FileAttributes;
    return STATUS_SUCCESS;
}

static NTSTATUS OpenForWrite(UCHAR Disposition)
{
    PVolumeContextBlock VolCB = &Volume;
    PFileContextBlock FileCB = &File;
    PNtfsFileRecord CurrentFile = File.FileRec;
    PNtfsVolume DiskVolume = Volume.DiskVolume;
    BOOLEAN FileExisted = TRUE, OpenTargetDirectory = FALSE;
    BOOLEAN ExternalBackingDeleted = FALSE;
    PNtfsCachedRecord CachedRecord = NULL;
    PDEVICE_OBJECT VolumeDeviceObject = NULL;
    PIRP Irp = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

#include "backing.h"
    HOST_CHECK(ExternalBackingDeleted == (Disposition == FILE_OPEN));
    return Status;
}

static VOID CheckOverwrite(UCHAR Disposition, ULONG Changed, ULONG Requested, NTSTATUS QueryStatus, NTSTATUS Expected)
{
    PVolumeContextBlock VolCB = &Volume;
    PFileContextBlock FileCB = &File;
    IO_STACK_LOCATION Stack = { 0 };
    PIO_STACK_LOCATION IrpSp = &Stack;
    ULONG FileAttributes = Requested | FILE_ATTRIBUTE_ARCHIVE;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Allowed = NT_SUCCESS(Expected);
    BOOLEAN StreamsDeleted = FALSE;

    IrpSp->Parameters.Create.FileAttributes = (USHORT)Requested;
    Backed = TRUE;
    Refreshed = Destroyed = FALSE;
    Reads = Listings = Truncations = Writes = 0;
    ReadStatus = QueryStatus;
    Size = 4096;
    Stream.CommonFCBHeader.FileSize.QuadPart = Size;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = 512;

    NtfsAcquireMetadata(VolCB);
    Attributes = FILE_ATTRIBUTE_ARCHIVE;
    Status = OpenForWrite(Disposition);
    HOST_CHECK(Status == STATUS_SUCCESS);
    NtfsReleaseMetadata(VolCB);

    NtfsAcquireMetadata(VolCB);
    Attributes |= Changed;
    NtfsReleaseMetadata(VolCB);

    InOverwrite = TRUE;
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
#include "overwrite.h"
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    InOverwrite = FALSE;

    HOST_CHECK(Status == Expected);
    HOST_CHECK(Reads == 1 && Destroyed);
    HOST_CHECK(Refreshed == (Allowed || !NT_SUCCESS(BackingStatus)));
    HOST_CHECK(Backed == !Allowed);
    HOST_CHECK(Listings == Allowed);
    HOST_CHECK(!StreamsDeleted);
    HOST_CHECK(Truncations == Allowed);
    HOST_CHECK(Writes == Allowed);
    HOST_CHECK(Attributes == (Allowed ? FileAttributes : (Changed | FILE_ATTRIBUTE_ARCHIVE)));
    HOST_CHECK(Size == (Allowed ? 0 : 4096));
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == (Allowed ? 0 : 4096));
    HOST_CHECK(Stream.CommonFCBHeader.ValidDataLength.QuadPart == (Allowed ? 0 : 512));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
}

int main(void)
{
    static int Disk;
    NTSTATUS Status;
    ULONG Both = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    File.StreamCB = &Stream;
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Stream.FileReference = 42;
    ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Stream.FileReference));
    InitializeListHead(NtfsStreamHashBucket(&Volume, Stream.FileReference));
    File.DesiredAccess = FILE_WRITE_DATA;
    File.FileRec = (PNtfsFileRecord)&Original;
    File.RequestedType = TypeData;

    CheckOverwrite(FILE_OVERWRITE, FILE_ATTRIBUTE_HIDDEN, 0, STATUS_SUCCESS, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE_IF, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_HIDDEN, STATUS_SUCCESS, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_SUPERSEDE, Both, FILE_ATTRIBUTE_SYSTEM, STATUS_SUCCESS, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE, FILE_ATTRIBUTE_READONLY, 0, STATUS_SUCCESS, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE_IF, Both, Both, STATUS_SUCCESS, STATUS_SUCCESS);
    CheckOverwrite(FILE_OVERWRITE, 0, 0, STATUS_SUCCESS, STATUS_SUCCESS);
    CheckOverwrite(FILE_SUPERSEDE, 0, Both, STATUS_IO_DEVICE_ERROR, STATUS_IO_DEVICE_ERROR);

    BackingStatus = STATUS_IO_DEVICE_ERROR;
    CheckOverwrite(FILE_SUPERSEDE, 0, Both, STATUS_SUCCESS, STATUS_IO_DEVICE_ERROR);
    BackingStatus = STATUS_SUCCESS;

    NtfsAcquireMetadata(&Volume);
    Status = OpenForWrite(FILE_OPEN);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(!Backed);
    NtfsReleaseMetadata(&Volume);

    ExDeleteResourceLite(&Stream.PagingIoResource);
    ExDeleteResourceLite(&Stream.MainResource);
    ExDeleteResourceLite(&Volume.MetadataResource);
    return HOST_CHECK_DONE();
}
