/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two uncached reads and a size query meet while the size of a grown file goes into its record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include "drivers/filesystems/ntfs_new/queryinfo.c"
#include <hostrt.h>

#define OLD_BYTES 0x3000
#define NEW_BYTES 0x5234
#define ALLOCATED 0x8000

static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static union { Attribute Attribute; UCHAR Bytes[256]; } Data;
static FileRecordHeader RecordHeader;
static ULONG Writes, Refreshes;
static NTSTATUS WriteResult, OtherResult;
static PERESOURCE RaceAt;
static BOOLEAN RaceOnRelease;
static VOID (*Race)(VOID);

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { Refreshes++; return STATUS_SUCCESS; }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &RecordHeader; }
USHORT NtfsFileRecordGetLinkCount(PNtfsFileRecord Fr) { return 1; }
NTSTATUS NtfsFileRecordCheckDurableState(NtfsFileRecord *FileRecord) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }
PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name) { return Type == TypeData ? &Data.Attribute : NULL; }
ULONGLONG NtfsAttributeGetPhysicalAllocationSize(PAttribute Attribute) { return Attribute->NonResident.AllocatedSize; }

static VOID RunRace(PERESOURCE Resource, BOOLEAN Release)
{
    VOID (*Routine)(VOID) = Race;

    if (!Routine || Resource != RaceAt || Release != RaceOnRelease)
        return;
    Race = NULL;
    Routine();
}

/* what another thread does before the lock is taken or after it is free */
BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    RunRace(Resource, FALSE);
    HOST_CHECK(!(Resource == &Stream.PagingIoResource && ExIsResourceAcquiredSharedLite(&Volume.MetadataResource)));
    HOST_CHECK(!Resource->ActiveCount);
    Resource->ActiveCount = 1;
    Resource->Flag |= 0x80;
    Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)KeGetCurrentThread();
    return TRUE;
}

VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource)
{
    HOST_CHECK(Resource->ActiveCount);
    if (!--Resource->ActiveCount)
    {
        Resource->Flag &= ~0x80;
        Resource->OwnerEntry.OwnerThread = 0;
        Resource->ActiveEntries = 0;
    }
    RunRace(Resource, TRUE);
}

NTSTATUS NtfsFileRecordSetWriteSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG DataSize, ULONGLONG Allocation)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.PagingIoResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(DataSize == NEW_BYTES && Allocation == ALLOCATED);
    Writes++;
    if (NT_SUCCESS(WriteResult))
        Data.Attribute.NonResident.DataSize = DataSize;
    return WriteResult;
}

static VOID Reset(VOID)
{
    HOST_CHECK(!Race);
    Data.Attribute.IsNonResident = TRUE;
    Data.Attribute.NonResident.DataSize = OLD_BYTES;
    Data.Attribute.NonResident.InitalizedDataSize = OLD_BYTES;
    Data.Attribute.NonResident.AllocatedSize = ALLOCATED;
    Stream.CommonFCBHeader.FileSize.QuadPart = NEW_BYTES;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = NEW_BYTES;
    Stream.CommonFCBHeader.AllocationSize.QuadPart = ALLOCATED;
    Stream.SizePending = TRUE;
    Writes = Refreshes = 0;
    WriteResult = OtherResult = STATUS_SUCCESS;
}

static VOID Settled(ULONG WantedWrites)
{
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == NEW_BYTES);
    HOST_CHECK(Stream.CommonFCBHeader.AllocationSize.QuadPart == ALLOCATED);
    HOST_CHECK(Data.Attribute.NonResident.DataSize == NEW_BYTES);
    HOST_CHECK(!Stream.SizePending);
    HOST_CHECK_MSG(Writes == WantedWrites, "the size was written %u times", (unsigned)Writes);
    HOST_CHECK(!Stream.PagingIoResource.ActiveCount && !Volume.MetadataResource.ActiveCount);
}

static VOID OtherReader(VOID) { OtherResult = NtfsPersistPendingSize(&Volume, &File, FALSE); }

static VOID SizeQuery(VOID)
{
    FILE_STANDARD_INFORMATION Standard = { 0 };
    NTFS_QUERY Query = { .VolCB = &Volume, .FileCB = &File, .Buffer = &Standard, .Length = sizeof(Standard) };

    NtfsAcquireMetadata(&Volume);
    OtherResult = NtfsQueryStandard(&Query);
    NtfsReleaseMetadata(&Volume);
    HOST_CHECK_MSG(Standard.EndOfFile.QuadPart == NEW_BYTES, "a query saw %llx bytes", (unsigned long long)Standard.EndOfFile.QuadPart);
    HOST_CHECK_MSG(Standard.AllocationSize.QuadPart == ALLOCATED, "a query saw %llx allocated", (unsigned long long)Standard.AllocationSize.QuadPart);
}

int main(void)
{
    static int Record;
    static const struct { PERESOURCE At; BOOLEAN Release; } Points[] =
    {
        { &Stream.PagingIoResource, FALSE }, { &Volume.MetadataResource, FALSE },
        { &Volume.MetadataResource, TRUE }, { &Stream.PagingIoResource, TRUE },
    };
    ULONG i;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    InitializeListHead(NtfsStreamHashBucket(&Volume, Stream.FileReference));
    ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Stream.FileReference));
    InitializeListHead(&Stream.NativeScb.CcbList);
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.RequestedType = TypeData;
    ExAcquireResourceSharedLite(&Stream.MainResource, TRUE);

    Reset();
    HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_SUCCESS);
    Settled(1);
    HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_SUCCESS);
    Settled(1);

    /* the second reader has seen the mark and arrives at the lock first, or right after it is free */
    for (i = 0; i < ARRAYSIZE(Points); i += 3)
    {
        Reset();
        RaceAt = Points[i].At;
        RaceOnRelease = Points[i].Release;
        Race = OtherReader;
        HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(!Race && OtherResult == STATUS_SUCCESS);
        Settled(1);
        HOST_CHECK_MSG(Refreshes == 1, "two readers updated the record %u times", (unsigned)Refreshes);
    }

    /* the first one could not write it, the second one does */
    Reset();
    WriteResult = STATUS_DISK_FULL;
    HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_DISK_FULL);
    HOST_CHECK(Stream.SizePending && Data.Attribute.NonResident.DataSize == OLD_BYTES);
    WriteResult = STATUS_SUCCESS;
    HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_SUCCESS);
    Settled(2);

    /* a query of the size needs the metadata lock alone: it runs whenever that one is free */
    for (i = 0; i < ARRAYSIZE(Points); i++)
    {
        Reset();
        RaceAt = Points[i].At;
        RaceOnRelease = Points[i].Release;
        Race = SizeQuery;
        HOST_CHECK(NtfsPersistPendingSize(&Volume, &File, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(!Race && OtherResult == STATUS_SUCCESS);
        Settled(1);
    }

    ExReleaseResourceLite(&Stream.MainResource);
    return HOST_CHECK_DONE();
}
