/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count rename visits and force changes to the open lists between passes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfspch.h"
#include <hostrt.h>
#include <pthread.h>

static VolumeContextBlock Volume;
static FileContextBlock Opens[10000], Source, Next;
static StreamContextBlock Streams[10000], Parent;
static FILE_OBJECT Object, NextObject;
static UNICODE_STRING Prefix;
static FileRecordHeader Header;
static ULONG Stripes, StreamsSeen, OpensSeen;
static pthread_barrier_t Barrier;
static BOOLEAN Race, Blocked;

static PVOID Visit(PVOID Address, SIZE_T Offset, PCSTR Member)
{
    if (!strcmp(Member, "HashEntry"))
        StreamsSeen++;
    if (!strcmp(Member, "StreamEntry") || !strcmp(Member, "LcbEntry"))
        OpensSeen++;
    return (PUCHAR)Address - Offset;
}

VOID NTAPI ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL Old = KfRaiseIrql(APC_LEVEL);
    if ((ULONG_PTR)Mutex - (ULONG_PTR)Volume.StreamBucketMutex < sizeof(Volume.StreamBucketMutex))
        Stripes++;
    ExAcquireFastMutexUnsafe(Mutex);
    Mutex->OldIrql = Old;
}

static PVOID Allocate(POOL_TYPE Pool, SIZE_T Bytes, ULONG Tag)
{
    if (Race)
    {
        Race = FALSE;
        pthread_barrier_wait(&Barrier);
        pthread_barrier_wait(&Barrier);
    }
    return ExAllocatePoolWithTag(Pool, Bytes, Tag);
}

#undef CONTAINING_RECORD
#define CONTAINING_RECORD(p,t,m) ((t *)Visit((p), FIELD_OFFSET(t, m), #m))
#define ExAllocatePoolWithTag Allocate
#include "drivers/filesystems/ntfs_new/openindex.c"
#include "drivers/filesystems/ntfs_new/createlookup.c"
#include "drivers/filesystems/ntfs_new/createname.c"
#include "drivers/filesystems/ntfs_new/openlink.c"
#include "drivers/filesystems/ntfs_new/streamcontext.c"
#include "drivers/filesystems/ntfs_new/fileinfo.c"
#undef ExAllocatePoolWithTag
#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include "drivers/filesystems/ntfs_new/close.c"

VOID NtfsTxfCleanup(PVolumeContextBlock V, PFileContextBlock F) { }
VOID NtfsTxfReleaseFileContext(PVolumeContextBlock V, PFileContextBlock F) { }
VOID NtfsPagingFileClose(PFileContextBlock F) { }
VOID NtfsReleaseDismountedVolume(PDEVICE_OBJECT Device) { }
PVOID NtfsUsnCaptureClose(PVolumeContextBlock V, PFileContextBlock F) { return NULL; }
VOID NtfsUsnFinishClose(PVolumeContextBlock V, PFileContextBlock F, PVOID Close) { }
PEPROCESS NTAPI IoGetRequestorProcess(PIRP Irp) { return NULL; }
NTSTATUS NTAPI FsRtlFastUnlockAll(PFILE_LOCK Lock, PFILE_OBJECT File, PEPROCESS P, PVOID C) { return STATUS_SUCCESS; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Lock, PIRP Irp, PVOID C, POPLOCK_WAIT_COMPLETE_ROUTINE Done, POPLOCK_FS_PREPOST_IRP Post)
{
    return STATUS_SUCCESS;
}

static VOID Send(UCHAR Major)
{
    static DEVICE_OBJECT Device;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Device.DeviceExtension = &Volume;
    Stack->MajorFunction = Major;
    Stack->FileObject = &Object;
    Stack->DeviceObject = &Device;
    if (Major == IRP_MJ_CLEANUP)
        HOST_CHECK(NtfsFsdCleanup(&Device, Irp) == STATUS_SUCCESS);
    else
        HOST_CHECK(NtfsFsdClose(&Device, Irp) == STATUS_SUCCESS);
    free(Irp);
}

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord File) { return &Header; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource)
{
    if (Resource->Flag & 0x80)
        return ExIsResourceAcquiredExclusiveLite(Resource);
    return Resource->ActiveCount;
}

VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock)
{
    if (Lock == &Volume.MetadataGate && Volume.MetadataResource.ActiveCount)
    {
        BOOLEAN Acquired = ExAcquireResourceSharedLite(&Volume.MetadataResource, FALSE);

        Blocked = TRUE;
        HOST_CHECK(!Acquired);
        if (Acquired)
            ExReleaseResourceLite(&Volume.MetadataResource);
        pthread_barrier_wait(&Barrier);
        pthread_barrier_wait(&Barrier);
    }
}

VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }

static VOID OpenId(PFileContextBlock File, PStreamContextBlock Stream, PCWSTR Name)
{
    File->StreamCB = Stream;
    File->CreateOptions = FILE_OPEN_BY_FILE_ID;
    RtlInitUnicodeString(&File->FileName, Name);
    HOST_CHECK(NtfsRegisterOpenLink(&Volume, File, File == &Next ? &NextObject : &Object) == STATUS_SUCCESS);
}

static VOID Measure(ULONG Number, BOOLEAN Directory)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\new");
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"\\new\\child");
    PFileContextBlock *Files;
    PUNICODE_STRING Names;
    SIZE_T Count;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    for (Index = 0; Index < Number; Index++)
    {
        PStreamContextBlock Stream = &Streams[Index];

        Stream->FileReference = 100 + Index;
        InitializeListHead(&Stream->NativeScb.CcbList);
        InitializeListHead(&Stream->NativeScb.ChildLcbList);
        InsertTailList(NtfsStreamHashBucket(&Volume, Stream->FileReference), &Stream->HashEntry);
        if (Index)
        {
            Opens[Index].StreamCB = Stream;
            InsertTailList(&Stream->NativeScb.CcbList, &Opens[Index].NativeCcb.StreamEntry);
        }
    }

    Source.StreamCB = Directory ? &Parent : &Streams[0];
    Header.Flags = Directory ? FR_IS_DIRECTORY : 0;
    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    OpenId(&Opens[0], Streams, Directory ? L"\\old\\child" : L"\\old");
    Stripes = StreamsSeen = OpensSeen = 0;
    if (Directory)
        HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, Parent.FileReference) == STATUS_SUCCESS);
    Status = NtfsPrepareRenameNames(&Volume, &Source, NULL, &Name, &Prefix, &Files, &Names, &Count);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Count == 2 && Files[0] == &Source && Files[1] == &Opens[0]);
    HOST_CHECK(Count == 2 && RtlEqualUnicodeString(&Names[1], Directory ? &Expected : &Name, FALSE));
    printf("%s %u files, %u streams, %u stripe acquisitions, %u opens\n",
           Directory ? "directory" : "file", Number, StreamsSeen, Stripes, OpensSeen);
    HOST_CHECK(!Stripes && !StreamsSeen && OpensSeen == 2);
    NtfsFreeRenameNames(Files, Names, Count);
    NtfsRemoveOpenLink(&Volume, &Opens[0]);
    HOST_CHECK(!NtfsCollectOpenByIdBelow(&Volume, &Source, &Prefix, NULL, 0));
    ExReleaseResourceLite(&Volume.MetadataResource);
}

static VOID *ChangeOpens(PVOID Context)
{
    UCHAR Major = *(PUCHAR)Context;

    pthread_barrier_wait(&Barrier);
    if (Major == IRP_MJ_CREATE)
    {
        KeEnterCriticalRegion();
        NtfsAcquireMetadataShared(&Volume);
        OpenId(&Next, Streams, L"\\old\\next");
        NtfsReleaseMetadataShared(&Volume);
        KeLeaveCriticalRegion();
    }
    else
        Send(Major);
    if (!Blocked)
        HostFail("operation bypassed the metadata resource");
    return NULL;
}

static VOID RaceRename(UCHAR Major, SIZE_T Expected)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\new");
    PFileContextBlock *Files;
    PUNICODE_STRING Names;
    SIZE_T Count;
    pthread_t Thread;
    NTSTATUS Status;

    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    pthread_barrier_init(&Barrier, NULL, 2);
    if (pthread_create(&Thread, NULL, ChangeOpens, &Major))
        HostFail("cannot create open worker");
    Blocked = FALSE;
    Race = TRUE;
    Status = NtfsPrepareRenameNames(&Volume, &Source, NULL, &Name, &Prefix, &Files, &Names, &Count);
    if (Race)
        HostFail("rename bypassed the allocation hook");
    HOST_CHECK(Status == STATUS_SUCCESS && Count == Expected && Files[1] == Opens);
    if (Count == 3)
        HOST_CHECK(Files[2] == &Next);
    NtfsFreeRenameNames(Files, Names, Count);
    ExReleaseResourceLite(&Volume.MetadataResource);
    pthread_barrier_wait(&Barrier);
    pthread_join(Thread, NULL);
    pthread_barrier_destroy(&Barrier);
}

static VOID Interleave(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\new");
    PFileContextBlock *Files, Item;
    PUNICODE_STRING Names;
    SIZE_T Count;
    NTSTATUS Status;
    LONG Fail;

    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    OpenId(Opens, Streams, L"\\old\\child");
    Volume.OpenHandleCount = 1;
    Streams[0].ReferenceCount = 2;
    Object.FsContext2 = Opens;
    RtlCopyMemory(Opens->InlineFileName, Opens->FileName.Buffer, Opens->FileName.Length);
    Opens->FileName.Buffer = Opens->InlineFileName;
    ExReleaseResourceLite(&Volume.MetadataResource);
    RaceRename(IRP_MJ_CLEANUP, 2);
    HOST_CHECK(Opens->CleanupComplete && !Volume.OpenHandleCount);
    RaceRename(IRP_MJ_CREATE, 2);
    RaceRename(IRP_MJ_CLOSE, 3);
    HOST_CHECK(!Object.FsContext2 && Streams[0].ReferenceCount == 1);

    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    HOST_CHECK(NtfsCollectOpenByIdBelow(&Volume, &Source, &Prefix, &Item, 1) == 1 && Item == &Next);
    HOST_CHECK(InterlockedPopEntrySList(&Volume.IdleFcbList) == &Opens->IdleLink);
    for (Fail = 0; Fail < 4; Fail++)
    {
        HostPoolFailAfter = Fail;
        Status = NtfsPrepareRenameNames(&Volume, &Source, NULL, &Name, &Prefix, &Files, &Names, &Count);
        HostPoolFailAfter = -1;
        HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !Files && !Names && !Count);
    }
    NtfsRemoveOpenLink(&Volume, &Next);
    HOST_CHECK(!NtfsCollectOpenByIdBelow(&Volume, &Source, &Prefix, NULL, 0));
    ExReleaseResourceLite(&Volume.MetadataResource);
}

static VOID CheckAlias(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\new");
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"\\new\\data");
    PFileContextBlock *Files;
    PUNICODE_STRING Names;
    SIZE_T Count;

    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    RtlInitUnicodeString(&Prefix, L"\\old directory");
    RtlInitUnicodeString(&Source.FileName, L"\\OLDDIR~1");
    OpenId(&Next, Streams, L"\\old directory\\data");
    HOST_CHECK(NtfsPrepareRenameNames(&Volume, &Source, NULL, &Name, &Prefix, &Files, &Names, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 2 && Files[1] == &Next && RtlEqualUnicodeString(&Names[1], &Expected, FALSE));
    NtfsFreeRenameNames(Files, Names, Count);
    NtfsRemoveOpenLink(&Volume, &Next);
    OpenId(&Next, Streams, L"\\old directory2\\data");
    HOST_CHECK(!NtfsCollectOpenByIdBelow(&Volume, &Source, &Prefix, NULL, 0));
    NtfsRemoveOpenLink(&Volume, &Next);
    ExReleaseResourceLite(&Volume.MetadataResource);
}

static ULONG Reads;
static ULONGLONG Ancestor;
static BOOLEAN FailRead, Compete;
static PNTFS_OPEN_PARENT Competitor;

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk) { return (PNtfsMasterFileTable)Disk; }

NTSTATUS NtfsMasterFileTableGetFileRecordByReference(PNtfsMasterFileTable Mft, ULONGLONG Ref, PNtfsFileRecord *File)
{
    HOST_CHECK(!Volume.OpenLinkMutex.Owner);
    Reads++;
    if (FailRead && Ref == 90)
        return STATUS_IO_DEVICE_ERROR;
    if (Compete)
    {
        Compete = FALSE;
        HOST_CHECK(NtfsReferenceOpenParent(&Volume, Ref, &Competitor) == STATUS_SUCCESS);
    }
    *File = (PNtfsFileRecord)(ULONG_PTR)Ref;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableEnumerateLinks(PNtfsMasterFileTable Mft, PNtfsFileRecord File, PULONG Context,
                                         PULONGLONG Ref, PUNICODE_STRING Name)
{
    *Ref = (ULONG_PTR)File == 80 ? Ancestor : _Root;
    return STATUS_SUCCESS;
}

VOID NtfsFileRecordDestroy(PNtfsFileRecord Record) { }

static VOID CheckParents(VOID)
{
    NTFS_LCB_ENTRY Link = {0};
    PNTFS_OPEN_PARENT Node;
    ULONG Before;

    Ancestor = 90;
    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    FailRead = TRUE;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_IO_DEVICE_ERROR && !Node);
    FailRead = FALSE;
    HostPoolFailAfter = 1;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_INSUFFICIENT_RESOURCES && !Node);
    HostPoolFailAfter = -1;
    NtfsForgetOpenParent(&Volume, 80);
    NtfsForgetOpenParent(&Volume, 90);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 80) == STATUS_SUCCESS);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 90) == STATUS_SUCCESS);
    ExReleaseResourceLite(&Volume.MetadataResource);

    ExAcquireResourceSharedLite(&Volume.MetadataResource, TRUE);
    Compete = TRUE;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_SUCCESS);
    HOST_CHECK(Node == Competitor && Node->Users == 2);
    ExReleaseResourceLite(&Volume.MetadataResource);
    ExAcquireResourceExclusiveLite(&Volume.MetadataResource, TRUE);
    NtfsReleaseOpenParent(Competitor);
    Link.Lcb.CleanupCount = 2;
    NtfsSetOpenParent(&Link.Lcb, Node);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 80) == STATUS_ACCESS_DENIED);
    NtfsCleanupOpenLink(&Volume, &Link.Lcb);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 90) == STATUS_ACCESS_DENIED);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 91) == STATUS_SUCCESS);
    NtfsCleanupOpenLink(&Volume, &Link.Lcb);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 90) == STATUS_SUCCESS);
    Before = Reads;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_SUCCESS);
    HOST_CHECK(Reads == Before);
    NtfsReleaseOpenParent(Node);
    NtfsForgetOpenParent(&Volume, 80);
    Ancestor = 91;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_SUCCESS);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 90) == STATUS_SUCCESS);
    HOST_CHECK(NtfsCheckDirectoryOpenChildren(&Volume, 91) == STATUS_ACCESS_DENIED);
    NtfsReleaseOpenParent(Node);
    NtfsForgetOpenParent(&Volume, 80);
    Ancestor = 80;
    HOST_CHECK(NtfsReferenceOpenParent(&Volume, 80, &Node) == STATUS_FILE_CORRUPT_ERROR && !Node);
    ExReleaseResourceLite(&Volume.MetadataResource);
}

int main(void)
{
    ULONG Index;
    ULONG Sizes[] = {1, 100, 10000};

    InitializeSListHead(&Volume.IdleFcbList);
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.OpenLinkMutex);
    InitializeListHead(&Volume.IdOpens);
    for (Index = 0; Index < RTL_NUMBER_OF(Volume.OpenParents); Index++)
        InitializeListHead(&Volume.OpenParents[Index].Active);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    RtlInitUnicodeString(&Source.FileName, L"\\old");
    Parent.FileReference = 42;
    InitializeListHead(&Parent.NativeScb.CcbList);
    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        Measure(Sizes[Index], FALSE);
        Measure(Sizes[Index], TRUE);
    }
    Interleave();
    CheckAlias();
    CheckParents();
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
