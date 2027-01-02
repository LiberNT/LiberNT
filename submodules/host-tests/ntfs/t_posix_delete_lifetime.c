/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     POSIX deletion must defer destructive teardown only while live sections use the backing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include <hostrt.h>

#define REFERENCE 42

static VolumeContextBlock Volume;
static FileContextBlock File;
static StreamContextBlock Stream, Named, Other;
static FILE_OBJECT Object;
static NTFS_LCB_ENTRY Link;
static LIST_ENTRY Parent, LinkHash;
static FileRecordHeader Header;
static int Disk, Mft, Record;
static BOOLEAN DataView, Recurse, UnlinkWhileWaiting;
static ULONG Probes, Unlinks, Purges, Deletes, UnlinkedDeletes, Recursions, Gate, LinkCount;
static NTSTATUS UnlinkStatus, DeleteStatus;

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate && !Gate); Gate++; }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate && Gate); Gate--; }

/* The other handle removes the name while this one waits for the lock of the bucket */
VOID FASTCALL ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql = KfRaiseIrql(APC_LEVEL);

    if (UnlinkWhileWaiting && Mutex == NtfsStreamBucketLock(&Volume, REFERENCE) && Stream.FinalizingDelete)
    {
        UnlinkWhileWaiting = FALSE;
        Stream.Unlinked = Named.Unlinked = TRUE;
    }
    ExAcquireFastMutexUnsafe(Mutex);
    Mutex->OldIrql = OldIrql;
}

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Rec) { return &Header; }
ULONGLONG NtfsFileRecordGetReference(PNtfsFileRecord Rec) { return REFERENCE; }
USHORT NtfsFileRecordGetLinkCount(PNtfsFileRecord Rec) { return (USHORT)LinkCount; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Vol) { HOST_CHECK(Vol == (PVOID)&Disk); return (PVOID)&Mft; }
NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN Last) { return STATUS_SUCCESS; }

PStreamContextBlock NtfsReferenceStreamContext(PVolumeContextBlock VolCB, PNtfsFileRecord Rec, AttributeType Type,
                                               PWSTR Name)
{
    HOST_CHECK(Rec == (PVOID)&Record && Type == TypeData && Name == NULL);
    Stream.ReferenceCount++;
    return &Stream;
}

VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock StreamCB)
{
    HOST_CHECK(StreamCB->ReferenceCount > 1);
    StreamCB->ReferenceCount--;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER NewSize)
{
    HOST_CHECK(Sections == &Stream.SectionObjectPointers || Sections == &Named.SectionObjectPointers);
    Probes++;
    if (Recurse)
    {
        Recurse = FALSE;
        Recursions++;
        NtfsFinalizePendingDelete(&Volume, &File, &Object, FALSE);
    }
    return !DataView;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Offset == NULL && Length == 0 && Gate == 0);
    HOST_CHECK(CONTAINING_RECORD(Sections, StreamContextBlock, SectionObjectPointers)->Deleted);
    Purges++;
    return TRUE;
}

static VOID CheckName(PWCHAR Path, ULONG Length)
{
    HOST_CHECK(Path == File.FileName.Buffer && Length == 1 && Gate == 1);
}

NTSTATUS NtfsMasterFileTableUnlinkFile(PNtfsMasterFileTable Table, PWCHAR Path, ULONG Length, BOOLEAN Directory,
                                       PNtfsFileRecord Rec)
{
    CheckName(Path, Length);
    HOST_CHECK(!Directory && Purges == 0);
    Unlinks++;
    return UnlinkStatus;
}

NTSTATUS NtfsMasterFileTableDeleteFileEx(PNtfsMasterFileTable Table, PWCHAR Path, ULONG Length, BOOLEAN Directory,
                                         PNtfsFileRecord Rec, BOOLEAN Last, PBOOLEAN RecordDeleted)
{
    CheckName(Path, Length);
    HOST_CHECK(Last == (LinkCount <= 1));
    Deletes++;
    *RecordDeleted = NT_SUCCESS(DeleteStatus) && Last;
    return DeleteStatus;
}

NTSTATUS NtfsMasterFileTableDeleteUnlinkedFile(PNtfsMasterFileTable Table, ULONGLONG FileReference,
                                               PBOOLEAN RecordDeleted)
{
    HOST_CHECK(FileReference == REFERENCE && Gate == 1);
    UnlinkedDeletes++;
    *RecordDeleted = TRUE;
    return STATUS_SUCCESS;
}

VOID NtfsCaptureTunnelName(PVolumeContextBlock VolCB, PNtfsFileRecord Rec, PUNICODE_STRING Name, PNTFS_TUNNEL_NAME Tunnel) { }
VOID NtfsAddTunnelName(PVolumeContextBlock VolCB, PNTFS_TUNNEL_NAME Tunnel) { }
VOID NtfsEvictCachedRecord(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length, BOOLEAN Freed) { }
VOID NtfsEvictCachedRecordsOfFile(PVolumeContextBlock VolCB, ULONGLONG FileReference) { }
VOID NtfsRecordNameMissing(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length) { }
VOID NtfsReportFileChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Filter, ULONG Action) { }
VOID NtfsUsnNoteDelete(PVolumeContextBlock VolCB, ULONGLONG FileReference, BOOLEAN Last) { HOST_CHECK(FileReference == REFERENCE); }
VOID NtfsSetLinkDeletePending(PFileContextBlock FileCB, BOOLEAN DeletePending) { FileCB->DeletePending = DeletePending; }

static VOID AddStream(PStreamContextBlock StreamCB, ULONGLONG Reference, BOOLEAN Unlinked)
{
    RtlZeroMemory(StreamCB, sizeof(*StreamCB));
    ExInitializeResourceLite(&StreamCB->MainResource);
    ExInitializeResourceLite(&StreamCB->PagingIoResource);
    InitializeListHead(&StreamCB->NativeScb.CcbList);
    StreamCB->ReferenceCount = 1;
    StreamCB->FileReference = Reference;
    StreamCB->Unlinked = Unlinked;
    InsertTailList(NtfsStreamHashBucket(&Volume, Reference), &StreamCB->HashEntry);
}

static VOID Reset(BOOLEAN Posix, BOOLEAN Unlinked, BOOLEAN HasNamed)
{
    ULONG Index;

    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&File, sizeof(File));
    ExInitializeResourceLite(&Volume.MetadataResource);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    AddStream(&Stream, REFERENCE, Unlinked);
    AddStream(&Other, REFERENCE + NTFS_STREAM_HASH_BUCKETS, FALSE);
    if (HasNamed)
        AddStream(&Named, REFERENCE, Unlinked);
    Volume.DiskVolume = (PVOID)&Disk;
    Volume.DirGeneration = File.OpenGeneration = 7;
    LinkCount = 1;
    InitializeListHead(&Parent);
    InsertTailList(&Parent, &Link.Lcb.ParentEntry);
    InitializeListHead(&LinkHash);
    InsertTailList(&LinkHash, &Link.HashEntry);
    RtlZeroMemory(&Header, sizeof(Header));
    File.FileRec = (PVOID)&Record;
    File.StreamCB = &Stream;
    File.RequestedType = TypeData;
    File.InlineFileName[0] = L'f';
    File.FileName.Buffer = File.InlineFileName;
    File.FileName.Length = sizeof(WCHAR);
    File.FileName.MaximumLength = sizeof(File.InlineFileName);
    File.PosixDelete = Posix;
    File.DeletePending = TRUE;
    Object.SectionObjectPointer = &Stream.SectionObjectPointers;
    DataView = Recurse = UnlinkWhileWaiting = FALSE;
    UnlinkStatus = DeleteStatus = STATUS_SUCCESS;
}

static VOID Finalize(BOOLEAN DeleteLink)
{
    LONG Allocated = HostPoolAllocations - HostPoolFrees;

    Probes = Unlinks = Purges = Deletes = UnlinkedDeletes = Recursions = 0;
    NtfsFinalizePendingDelete(&Volume, &File, &Object, DeleteLink);
    HOST_CHECK(Stream.ReferenceCount == 1 && Named.ReferenceCount <= 1 && Other.ReferenceCount == 1);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocated && !Stream.FinalizingDelete);
    HOST_CHECK(!Other.Deleted && !Other.DeletePending && !Other.Unlinked);
    HOST_CHECK(Gate == 0 && !KeAreApcsDisabled() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(!ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
}

int main(void)
{
    /* A live view keeps the data: the name goes now, the rest when the last file object closes */
    Reset(TRUE, FALSE, FALSE);
    File.NativeCcb.Lcb = &Link.Lcb;
    DataView = TRUE;
    Finalize(TRUE);
    HOST_CHECK(Unlinks == 1 && Probes == 1 && Purges == 0 && Deletes == 0);
    HOST_CHECK(Stream.DeletePending && Stream.Unlinked && !Stream.Deleted && IsListEmpty(&Parent) && IsListEmpty(&LinkHash));
    Finalize(FALSE);
    HOST_CHECK(Unlinks == 0 && Probes == 1 && Purges == 0 && UnlinkedDeletes == 0);
    DataView = FALSE;
    Finalize(FALSE);
    HOST_CHECK(UnlinkedDeletes == 1 && Purges == 1 && Stream.Deleted);
    Finalize(FALSE);
    HOST_CHECK(UnlinkedDeletes == 0 && Purges == 0);

    Reset(TRUE, FALSE, FALSE);
    Finalize(TRUE);
    HOST_CHECK(Unlinks == 0 && Purges == 1 && Deletes == 1 && Stream.Deleted);

    /* A plain delete was refused earlier if a view existed */
    Reset(FALSE, FALSE, FALSE);
    DataView = TRUE;
    Finalize(TRUE);
    HOST_CHECK(Probes == 0 && Purges == 1 && Deletes == 1);

    /* So does another open handle, with no need to look at the views */
    Reset(TRUE, FALSE, FALSE);
    Stream.UncleanCount = 1;
    Finalize(TRUE);
    HOST_CHECK(Unlinks == 1 && Probes == 0 && Purges == 0 && Stream.DeletePending && Stream.Unlinked);

    /* The probe can close the last file object, which gets here again */
    Reset(FALSE, TRUE, FALSE);
    Recurse = TRUE;
    Finalize(FALSE);
    HOST_CHECK(Recursions == 1 && UnlinkedDeletes == 1 && Purges == 1);

    Reset(TRUE, FALSE, TRUE);
    DataView = TRUE;
    Finalize(TRUE);
    HOST_CHECK(Probes == 1 && Unlinks == 1 && Purges == 0 && Stream.Unlinked && Named.Unlinked);
    DataView = FALSE;
    Finalize(FALSE);
    HOST_CHECK(Probes == 2 && Purges == 2 && UnlinkedDeletes == 1 && Stream.Deleted && Named.Deleted);

    /* The state counts as it is once the lock is held */
    Reset(TRUE, FALSE, TRUE);
    UnlinkWhileWaiting = TRUE;
    Finalize(TRUE);
    HOST_CHECK(!UnlinkWhileWaiting && Unlinks == 0 && Deletes == 0 && UnlinkedDeletes == 1);

    /* A failure leaves the file as it was */
    Reset(TRUE, FALSE, FALSE);
    DataView = TRUE;
    UnlinkStatus = STATUS_DISK_FULL;
    Finalize(TRUE);
    HOST_CHECK(Unlinks == 1 && !Stream.Unlinked && Purges == 0);
    Reset(FALSE, FALSE, TRUE);
    DeleteStatus = STATUS_DISK_FULL;
    Finalize(TRUE);
    HOST_CHECK(Deletes == 1 && !Stream.Deleted && !Named.Deleted && !Stream.DeletePending && !File.DeletePending);

    /* Another name of the file keeps its data */
    Reset(FALSE, FALSE, FALSE);
    LinkCount = 2;
    Finalize(TRUE);
    HOST_CHECK(Deletes == 1 && Purges == 0 && !Stream.Deleted);
    Reset(TRUE, FALSE, FALSE);
    Volume.Dismounted = TRUE;
    Finalize(TRUE);
    HOST_CHECK(Deletes == 0 && Unlinks == 0 && Purges == 0);
    return HOST_CHECK_DONE();
}
