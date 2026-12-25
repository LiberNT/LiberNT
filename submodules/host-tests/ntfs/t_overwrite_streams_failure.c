/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check when an overwrite may retire an open data stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/create.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static StreamContextBlock Main, Named[3];
static FileContextBlock File;
static FileRecordHeader Original, Fresh;
static WCHAR Names[][2] = {L"s", L"t", L"u"};
static CHAR Content[3], Unnamed;

typedef enum
{
    Success,
    RejectDelete,
    AlreadyPending,
    RejectSecondDelete,
    RejectSize,
    RejectAttributes,
    CloseDuringOverwrite
} OVERWRITE_CASE;

static OVERWRITE_CASE Stage;
static ULONG Deletes, Sizes, Attributes;
static BOOLEAN Gate;

BOOLEAN NTAPI KeAreApcsDisabled(VOID)
{
    return TRUE;
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.MetadataGate && !Gate);
    Gate = TRUE;
}

VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.MetadataGate && Gate);
    Gate = FALSE;
}

static VOID CheckAccess(NtfsFileRecord *Record)
{
    HOST_CHECK(Record == File.FileRec);
    HOST_CHECK(Gate);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Main.MainResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Main.PagingIoResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
}

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume DiskVolume)
{
    return (PNtfsMasterFileTable)DiskVolume;
}

NTSTATUS NtfsMasterFileTableGetFileRecordByReference(PNtfsMasterFileTable Mft, ULONGLONG Ref, PNtfsFileRecord *Record)
{
    HOST_CHECK(Ref == Main.FileReference);
    *Record = (PNtfsFileRecord)&Fresh;
    return STATUS_SUCCESS;
}

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record)
{
    return (PFileRecordHeader)Record;
}

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *Record, PNtfsFileBasicInformation Basic)
{
    HOST_CHECK(Record == (PNtfsFileRecord)&Fresh);
    RtlZeroMemory(Basic, sizeof(*Basic));
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordRefresh(PNtfsFileRecord Record, PNtfsFileRecord Source)
{
    CheckAccess(Record);
    HOST_CHECK(Source == (PNtfsFileRecord)&Fresh);
    return STATUS_SUCCESS;
}

VOID NtfsFileRecordDestroy(PNtfsFileRecord Record)
{
    HOST_CHECK(Record == (PNtfsFileRecord)&Fresh);
}

NTSTATUS NtfsFileRecordDeleteExternalBacking(PNtfsFileRecord Record)
{
    CheckAccess(Record);
    return STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
}

NTSTATUS NtfsFileRecordQueryDataStreams(NtfsFileRecord *Record, PNtfsDataStreamInformation Streams, PULONG Count)
{
    ULONG Index;

    CheckAccess(Record);
    HOST_CHECK(*Count >= 4);
    if (*Count < 4)
        return STATUS_BUFFER_TOO_SMALL;
    *Count = Stage == RejectSize || Stage == RejectAttributes ? 2 : 4;
    RtlZeroMemory(Streams, sizeof(*Streams) * 4);
    for (Index = 0; Index + 1 < *Count; Index++)
    {
        Streams[Index + 1].NameLength = 1;
        Streams[Index + 1].Name[0] = Names[Index][0];
    }
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordDeleteNamedDataStream(NtfsFileRecord *Record, PWSTR Name)
{
    ULONG Index = Name[0] - L's';

    CheckAccess(Record);
    HOST_CHECK(Index == 1 || Index == 2);
    if (Index != 1 && Index != 2)
        return STATUS_INVALID_PARAMETER;
    Deletes++;
    if (Stage == RejectDelete || Stage == AlreadyPending)
        return STATUS_NOT_IMPLEMENTED;
    if (Stage == RejectSecondDelete && Deletes == 2)
        return STATUS_IO_DEVICE_ERROR;
    Content[Index] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetFileDataSize(NtfsFileRecord *Record, AttributeType Type, PWSTR Name, ULONGLONG NewSize)
{
    LONG Remaining;

    CheckAccess(Record);
    HOST_CHECK(Type == TypeData && !Name && !NewSize);
    Sizes++;
    HOST_CHECK(!Named[0].DeletePending);
    if (Stage == RejectSize)
        return STATUS_IO_DEVICE_ERROR;
    if (Stage == CloseDuringOverwrite)
    {
        Remaining = InterlockedDecrement(&Named[0].UncleanCount);
        HOST_CHECK(Remaining == 0);
    }
    Unnamed = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetBasicInformation(NtfsFileRecord *Record, const NtfsFileBasicInformation *Basic)
{
    CheckAccess(Record);
    HOST_CHECK(Basic->Fields == NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    Attributes++;
    HOST_CHECK(!Named[0].DeletePending);
    if (Stage == RejectAttributes)
        return STATUS_IO_DEVICE_ERROR;
    return STATUS_SUCCESS;
}

static VOID Overwrite(OVERWRITE_CASE Case)
{
    PVolumeContextBlock VolCB = &Volume;
    PFileContextBlock FileCB = &File;
    IO_STACK_LOCATION Stack = { 0 };
    PIO_STACK_LOCATION IrpSp = &Stack;
    ULONG FileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    BOOLEAN StreamsDeleted = FALSE;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, Main.FileReference);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;
    BOOLEAN Completed = Case == Success || Case == CloseDuringOverwrite;
    BOOLEAN Rejected = Case == RejectDelete || Case == AlreadyPending;
    BOOLEAN HasClosedStreams = Completed || Rejected || Case == RejectSecondDelete;

    Stage = Case;
    Unnamed = 'x';
    Deletes = Sizes = Attributes = 0;
    Main.CommonFCBHeader.FileSize.QuadPart = Main.CommonFCBHeader.ValidDataLength.QuadPart = 1;
    InitializeListHead(Bucket);
    RtlZeroMemory(Named, sizeof(Named));
    for (i = 0; i < 3; ++i)
    {
        Content[i] = (CHAR)Names[i][0];
        Named[i].FileReference = Main.FileReference;
        Named[i].RequestedType = TypeData;
        RtlInitUnicodeString(&Named[i].RequestedStream, Names[i]);
        Named[i].ReferenceCount = 1;
        Named[i].UncleanCount = !i;
        if (HasClosedStreams || !i)
            InsertTailList(Bucket, &Named[i].HashEntry);
    }
    Named[0].DeletePending = Case == AlreadyPending;
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
#include "overwrite_streams.h"
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    HOST_CHECK(Status == (Completed ? STATUS_SUCCESS : Rejected ? STATUS_NOT_IMPLEMENTED : STATUS_IO_DEVICE_ERROR));
    HOST_CHECK(!Gate);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Main.PagingIoResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Main.MainResource));
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    HOST_CHECK(Deletes == (Rejected ? 1 : HasClosedStreams ? 2 : 0));
    HOST_CHECK(Sizes == (!Rejected && Case != RejectSecondDelete));
    HOST_CHECK(Attributes == (Completed || Case == RejectAttributes));
    HOST_CHECK(Content[0] == 's');
    HOST_CHECK(!Named[0].Deleted);
    HOST_CHECK(Named[0].DeletePending == (Completed || Case == AlreadyPending));
    HOST_CHECK(StreamsDeleted == (!Content[1] || !Content[2]));
    for (i = 1; i < 3; ++i)
    {
        if (Case != RejectSecondDelete || i == 2)
            HOST_CHECK(Content[i] == (Completed ? 0 : Names[i][0]));
        HOST_CHECK(Named[i].Deleted == !Content[i]);
        HOST_CHECK(Named[i].RequestedType == (Content[i] ? TypeData : TypeAttributeEndMarker));
    }
    HOST_CHECK(Named[0].UncleanCount == (Case != CloseDuringOverwrite));
    if (!Attributes || Completed)
        HOST_CHECK(Unnamed == (Completed ? 0 : 'x'));
    HOST_CHECK(Main.CommonFCBHeader.FileSize.QuadPart == !!Unnamed);
    HOST_CHECK(Main.CommonFCBHeader.ValidDataLength.QuadPart == !!Unnamed);
}

int main(void)
{
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Main.MainResource);
    ExInitializeResourceLite(&Main.PagingIoResource);
    Main.FileReference = 42;
    ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Main.FileReference));
    File.StreamCB = &Main;
    File.FileRec = (PNtfsFileRecord)&Original;
    File.RequestedType = TypeData;
    Overwrite(Success);
    Overwrite(RejectDelete);
    Overwrite(AlreadyPending);
    Overwrite(RejectSecondDelete);
    Overwrite(RejectSize);
    Overwrite(RejectAttributes);
    Overwrite(CloseDuringOverwrite);
    return HOST_CHECK_DONE();
}
